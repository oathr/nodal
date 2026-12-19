#pragma once

// MultiPitch: JIT-MPE (Yoshiyuki Kobayashi, 2026, MIT licence, github.com/Frieve-A/jit-mpe), system "S",
// ported to C++ for streaming use. Every 20 ms it says which of the 88 piano keys (MIDI 21-108) are sounding.
//
// The network is causal: each frame sees the audio up to its end and the two frames before it; five heads
// estimate the frame that ended 0, 20, 40, 80 or 160 ms earlier (a later head is more certain, and later).
//
//  - frontend: two asymmetric windows (85 ms with a 10 ms fall, 341 ms with a 20 ms fall) ending at the frame
//    end, magnitude spectra projected on 300 bands of a third of a semitone (MIDI 20 2/3 .. 120 1/3),
//    log(1 + 1e4 a), standardised;
//  - eight convolutions 3 frames x 7 bands (24 channels, frequency dilations 1..64, residual);
//  - for each key, its 18 harmonic bands gathered into 64 features, then the keys at 0, +-1, 2, 5, 7, 12, 19,
//    24 semitones mixed in (rank 16), LayerNorm;
//  - one GRU (64) per key, weights shared; presence logits per head, plus the released calibration biases.
//
// The windows are the same in milliseconds at any sample rate (their spectra are normalised by the window
// sum), so no resampling is needed. Nothing allocates after prepare(). The weights are the released
// safetensors file, read from memory (load).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "fft.h"
#include "simd.h"

#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE2__)
#include <xmmintrin.h>
#define NODAL_MPE_FTZ 1
#endif

namespace nodal {

class MultiPitch {
public:
    static constexpr int kNotes = 88, kLowMidi = 21, kBands = 300, kC = 24, kD = 64, kR = 16, kHeads = 5, kLayers = 8;
    static constexpr int kHarmonics = 18, kOffsets = 15;
    static constexpr int kDelays[kHeads] = {0, 1, 2, 4, 8};  // frames (20 ms)

    // The released safetensors bytes. False when a tensor is missing or has another size.
    bool load(const void* data, size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        if (size < 8) return false;
        uint64_t headerSize = 0;
        for (int i = 7; i >= 0; --i) headerSize = (headerSize << 8) | bytes[i];
        if (8 + headerSize > size) return false;
        const std::string header(reinterpret_cast<const char*>(bytes + 8), size_t(headerSize));
        const unsigned char* base = bytes + 8 + headerSize;
        const size_t dataSize = size - 8 - size_t(headerSize);
        bool ok = true;
        const auto get = [&](const char* name, float* dst, size_t count) {
            const std::string key = std::string("\"") + name + "\"";
            const size_t at = header.find(key);
            const size_t offs = at == std::string::npos ? at : header.find("\"data_offsets\"", at);
            if (offs == std::string::npos) { ok = false; return; }
            const size_t open = header.find('[', offs);
            char* end = nullptr;
            const unsigned long long a = std::strtoull(header.c_str() + open + 1, &end, 10);
            const unsigned long long b = std::strtoull(end + 1, nullptr, 10);
            if (b - a != count * 4 || b > dataSize) { ok = false; return; }
            std::memcpy(dst, base + a, count * 4);
        };
        get("encoder.affine.mean", &mean_[0][0], 2 * kBands);
        get("encoder.affine.std", &std_[0][0], 2 * kBands);
        // Layer 0: [24][2][3][7]; layers 1..7: depthwise [24][1][3][7] + pointwise [24][24].
        get("encoder.layers.0.weight", w0_.data(), w0_.size());
        get("encoder.layers.0.bias", b0_.data(), kC);
        for (int l = 1; l < kLayers; ++l) {
            const std::string p = "encoder.layers." + std::to_string(l);
            get((p + ".dw.weight").c_str(), &dw_[size_t(l)][0], kC * 21);
            get((p + ".dw.bias").c_str(), &dwb_[size_t(l)][0], kC);
            get((p + ".pw.weight").c_str(), &pw_[size_t(l)][0], kC * kC);
            get((p + ".pw.bias").c_str(), &pwb_[size_t(l)][0], kC);
        }
        get("encoder.gather_weight", gw_.data(), gw_.size());  // [18][24][64]
        get("encoder.gather_bias", gb_.data(), kD);
        get("encoder.note_bias", nb_.data(), nb_.size());      // [88][64]
        get("encoder.interval_weight", iw_.data(), iw_.size());  // [15][64][16]
        get("encoder.interval_bias", ib_.data(), kR);
        get("encoder.interval_out.weight", iow_.data(), iow_.size());  // [64][16]
        get("encoder.interval_out.bias", iob_.data(), kD);
        get("encoder.norm.weight", lnw_.data(), kD);
        get("encoder.norm.bias", lnb_.data(), kD);
        get("gru.weight_ih_l0", wih_.data(), wih_.size());  // [192][64], gates r z n
        get("gru.weight_hh_l0", whh_.data(), whh_.size());
        get("gru.bias_ih_l0", bih_.data(), bih_.size());
        get("gru.bias_hh_l0", bhh_.data(), bhh_.size());
        get("presence.weight", prw_.data(), prw_.size());   // [5][64]
        get("presence.bias", prb_.data(), kHeads);
        get("presence_bias", prnb_.data(), prnb_.size());   // [88][5]
        get("onset_weight", onw_.data(), onw_.size());      // [88][64][3]: onsets 1, 2, 4 frames ago
        get("onset_bias", onb_.data(), onb_.size());        // [88][3]
        loaded_ = ok;
        if (ok) {
            // Calibration of seed 1 (S-s1.calibration.json): one bias per head, by register.
            static constexpr float kGlobal[kHeads] = {0.15f, 0.25f, 0.25f, 0.2f, 0.25f};
            static constexpr float kLow[kHeads] = {0.6f, 0.4f, 0.25f, 0.35f, 0.3f};     // MIDI 21-47
            static constexpr float kMid[kHeads] = {0.15f, 0.25f, 0.2f, 0.2f, 0.25f};    // MIDI 48-71
            static constexpr float kHigh[kHeads] = {0.35f, 0.3f, 0.35f, 0.2f, 0.3f};    // MIDI 72-91
            for (int p = 0; p < kNotes; ++p)
                for (int k = 0; k < kHeads; ++k) {
                    const int m = p + kLowMidi;
                    const float* c = m <= 47 ? kLow : m <= 71 ? kMid : m <= 91 ? kHigh : kGlobal;
                    // The model's own per-note bias and the calibration folded together.
                    prnb_[size_t(p * kHeads + k)] += c[k] + prb_[size_t(k)];
                }
            // GRU weights transposed to [in][gate] (the products become contiguous multiply-adds over the gates).
            {
                std::array<float, 3 * kD * kD> ti{}, th{};
                for (int g = 0; g < 3 * kD; ++g)
                    for (int d = 0; d < kD; ++d) {
                        ti[size_t(d * 3 * kD + g)] = wih_[size_t(g * kD + d)];
                        th[size_t(d * 3 * kD + g)] = whh_[size_t(g * kD + d)];
                    }
                wih_ = ti;
                whh_ = th;
            }
            // Interval output transposed to [rank][out], onset weights to [note][head][in]: contiguous
            // multiply-adds over the 64 features.
            for (int d = 0; d < kD; ++d)
                for (int r = 0; r < kR; ++r) iowT_[size_t(r * kD + d)] = iow_[size_t(d * kR + r)];
            for (int p = 0; p < kNotes; ++p)
                for (int k = 0; k < 3; ++k)
                    for (int d = 0; d < kD; ++d) onwT_[size_t((p * 3 + k) * kD + d)] = onw_[size_t((p * kD + d) * 3 + k)];
            // Pointwise weights transposed to [in][out] for the inner loops.
            for (int l = 1; l < kLayers; ++l) {
                std::array<float, kC * kC> t{};
                for (int o = 0; o < kC; ++o)
                    for (int i = 0; i < kC; ++i) t[size_t(i * kC + o)] = pw_[size_t(l)][size_t(o * kC + i)];
                pw_[size_t(l)] = t;
            }
        }
        return ok;
    }
    bool loaded() const { return loaded_; }

    void prepare(double sampleRate) {
        sr_ = sampleRate;
        hop_ = int(std::lround(0.02 * sampleRate));
        const double ms[2] = {4096.0 / 48.0, 16384.0 / 48.0}, fallMs[2] = {10.0, 20.0};
        for (int w = 0; w < 2; ++w) {
            const int n = int(std::lround(ms[w] * sampleRate / 1000.0)), nf = int(std::lround(fallMs[w] * sampleRate / 1000.0)), nr = n - nf;
            int nfft = 1;
            while (nfft < n) nfft <<= 1;
            Window& W = win_[size_t(w)];
            W.length = n;
            W.nfft = nfft;
            W.shape.resize(size_t(n));
            double sum = 0.0;
            for (int i = 0; i < nr; ++i) W.shape[size_t(i)] = float(0.5 * (1.0 - std::cos(kPiD * (i + 0.5) / nr)));
            for (int i = 0; i < nf; ++i) W.shape[size_t(nr + i)] = float(0.5 * (1.0 + std::cos(kPiD * (i + 0.5) / nf)));
            for (float v : W.shape) sum += v;
            for (float& v : W.shape) v = float(v / sum);
            W.fft.prepare(nfft);
            W.buffer.assign(size_t(nfft), 0.0f);
            W.spectrum.assign(size_t(nfft / 2 + 1), {});
            W.mag.assign(size_t(nfft / 2 + 1), 0.0f);
            // Band k: centred at MIDI 20 2/3 + k / 3, +-1/3 semitone; a sum-normalised triangle over the FFT
            // bins where wider than the bin spacing, else interpolation between the two nearest bins.
            W.bandStart.assign(kBands + 1, 0);
            W.bins.clear();
            W.weights.clear();
            const double df = sampleRate / nfft;
            const auto hz = [](double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); };
            for (int k = 0; k < kBands; ++k) {
                W.bandStart[size_t(k)] = int(W.bins.size());
                const double c = kLowMidi + (k - 1.0) / 3.0, fc = hz(c), fl = hz(c - 1.0 / 3.0), fh = hz(c + 1.0 / 3.0);
                double total = 0.0;
                std::vector<std::pair<int, double>> tri;
                const int b0 = std::max(0, int(std::floor(fl / df))), b1 = std::min(nfft / 2, int(std::ceil(fh / df)));
                for (int b = b0; b <= b1; ++b) {
                    const double f = b * df, t = std::max(0.0, std::min((f - fl) / (fc - fl), (fh - f) / (fh - fc)));
                    if (t > 0.0) { tri.push_back({b, t}); total += t; }
                }
                if ((fh - fl) / 2.0 > df && total > 0.0) {
                    for (auto [b, t] : tri) { W.bins.push_back(b); W.weights.push_back(float(t / total)); }
                } else {
                    const double j = fc / df;
                    const int j0 = int(std::floor(j));
                    if (j0 + 1 <= nfft / 2) {
                        W.bins.push_back(j0); W.weights.push_back(float(1.0 - (j - j0)));
                        W.bins.push_back(j0 + 1); W.weights.push_back(float(j - j0));
                    }
                }
            }
            W.bandStart[kBands] = int(W.bins.size());
        }
        history_.assign(size_t(win_[1].length), 0.0f);
        snap_.assign(history_.size(), 0.0f);
        stride_ = std::max(1, hop_ / 40);
        // Note p reads band 3p + 1 + round(36 log2 h).
        static constexpr float kH[kHarmonics] = {0.5f, 1.0f, 1.5f, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
        for (int k = 0; k < kHarmonics; ++k) harmonicBand_[size_t(k)] = 1 + int(std::floor(36.0 * std::log2(double(kH[k])) + 0.5));
        reset();
    }

    void reset() {
        std::fill(history_.begin(), history_.end(), 0.0f);
        write_ = 0;
        sinceFrame_ = 0;
        for (auto& layer : cache_) for (auto& frame : layer) std::fill(frame.begin(), frame.end(), 0.0f);
        for (auto& h : gruState_) h = 0.0f;
        for (auto& l : logit_) l = -10.0f;
        silent_ = silentW_ = true;
        frames_ = 0;
        stage_ = -1;
        untilStage_ = 0;
    }

    int hop() const { return hop_; }
    // Latency of head h, in samples, from the end of the audio it describes (the frame end) to its output:
    // the head's delay in frames (the estimate of an earlier frame).
    int headDelaySamples(int head) const { return kDelays[head] * hop_; }

    // One input sample; true when a frame's results have just been published (every 20 ms).
    // The frame's audio is copied when it ends; its computation is spread over kStages stages, one every
    // stride_ samples (~6.5 ms in all), so no audio block carries the whole network (2 - 3 ms).
    bool push(float x) {
        history_[size_t(write_)] = x;
        if (++write_ == int(history_.size())) write_ = 0;
        if (++sinceFrame_ >= hop_) {
            sinceFrame_ = 0;
            const int total = int(history_.size());
            int read = write_;
            for (int i = 0; i < total; ++i) {
                snap_[size_t(i)] = history_[size_t(read)];
                if (++read == total) read = 0;
            }
            stage_ = 0;
            untilStage_ = 0;
        }
        if (stage_ < 0 || --untilStage_ > 0) return false;
        untilStage_ = stride_;
#ifdef NODAL_MPE_FTZ
        // Denormals flushed while the network runs (a decaying note's state would slow it ten times).
        const unsigned csr = _mm_getcsr();
        _mm_setcsr(csr | 0x8040);
        runStage(stage_);
        _mm_setcsr(csr);
#else
        runStage(stage_);
#endif
        if (++stage_ < kStages) return false;
        stage_ = -1;
        return true;
    }
    // Samples from a frame's end to its results.
    int computeDelaySamples() const { return stride_ * (kStages - 1) + 1; }

    // Presence of key p (0 = MIDI 21) by head h: >= 0 means sounding (calibrated). Silence: all off.
    float logit(int p, int head) const { return silent_ ? -10.0f : logit_[size_t(p * kHeads + head)]; }
    bool active(int p, int head) const { return logit(p, head) >= 0.0f; }
    bool silent() const { return silent_; }
    // Onset logit of key p for the frame k = 0, 1, 2 -> 20, 40, 80 ms ago (the onset heads of training).
    float onsetLogit(int p, int k) const { return silent_ ? -10.0f : onset_[size_t(p * 3 + k)]; }
    // Level of key p in dB (its three bands, the short window): what the key itself weighs now.
    float levelDb(int p) const { return level_[size_t(p)]; }
    long frames() const { return frames_; }

private:
    static constexpr double kPiD = 3.14159265358979323846;
    struct Window {
        int length = 0, nfft = 0;
        std::vector<float> shape, buffer, mag;
        std::vector<Complex> spectrum;
        RealFft fft;
        std::vector<int> bandStart, bins;
        std::vector<float> weights;
    };

    static constexpr int kStages = 13;
    void runStage(int stage) {
        switch (stage) {
            case 0: { NODAL_PROF(MpeFront); frontend(0); } break;
            case 1: { { NODAL_PROF(MpeFront); frontend(1); } NODAL_PROF(MpeConv); layer0(); } break;
            case 9: { NODAL_PROF(MpeGather); gather(); } break;
            case 10: { NODAL_PROF(MpeIntervals); intervals(); } break;
            case 11: { NODAL_PROF(MpeGru); gru(0, kNotes / 2); } break;
            case 12:
                { NODAL_PROF(MpeGru); gru(kNotes / 2, kNotes); }
                logit_ = logitW_;
                onset_ = onsetW_;
                level_ = levelW_;
                silent_ = silentW_;
                ++frames_;
                break;
            default: { NODAL_PROF(MpeConv); separable(stage - 1); } break;  // 2..8: layers 1..7
        }
    }

    // Features of window w, ending at the frame end (the snapshot's last sample).
    void frontend(int w) {
        const int total = int(snap_.size());
        {
            Window& W = win_[size_t(w)];
            const int n = W.length;
            for (int i = 0; i < n; ++i) W.buffer[size_t(i)] = snap_[size_t(total - n + i)] * W.shape[size_t(i)];
            std::fill(W.buffer.begin() + n, W.buffer.end(), 0.0f);
            W.fft.forward(W.buffer.data(), W.spectrum.data());
            for (size_t b = 0; b < W.mag.size(); ++b) W.mag[b] = std::abs(W.spectrum[b]);
            for (int k = 0; k < kBands; ++k) {
                float a = 0.0f;
                for (int j = W.bandStart[size_t(k)]; j < W.bandStart[size_t(k) + 1]; ++j) a += W.mag[size_t(W.bins[size_t(j)])] * W.weights[size_t(j)];
                feat_[w][k] = (std::log1p(1.0e4f * a) - mean_[size_t(w)][size_t(k)]) / std_[size_t(w)][size_t(k)];
                if (w == 0) band_[size_t(k)] = a;
            }
        }
        if (w != 0) return;
        for (int p = 0; p < kNotes; ++p) {
            const float a = std::max({band_[size_t(3 * p)], band_[size_t(3 * p + 1)], band_[size_t(3 * p + 2)]});
            levelW_[size_t(p)] = 20.0f * std::log10(a + 1.0e-9f);
        }
        // Silence: the short window's raw variance under -96 dBFS.
        const int n = win_[0].length;
        double s = 0.0, s2 = 0.0;
        for (int i = total - n; i < total; ++i) {
            const double v = snap_[size_t(i)];
            s += v; s2 += v * v;
        }
        const double m = s / n;
        silentW_ = s2 / n - m * m < 2.511886431509582e-10;
    }

    // The feature maps are rows of kRow floats: the 300 bands at kPad, zeros around them (as far as
    // the widest dilation reaches, 3 x 64 bands), so no tap needs a bounds test.
    static constexpr int kPad = 192, kOut = 304, kRow = kPad + kOut + kPad;  // kOut: 300 rounded up to 16
    static constexpr int kDil[kLayers] = {1, 1, 2, 4, 8, 16, 32, 64};
    float* row(std::array<float, kC * kRow>& a, int c) { return a.data() + size_t(c * kRow + kPad); }

    void layer0() {
        // Layer 0: conv 3 x 7 over (2 previous frames, this one), 2 -> 24 channels, ReLU.
        // cache_[l] holds the layer's input for frames t-2, t-1, t (channels rows each).
        auto& c0 = cache_[0];
        for (int ci = 0; ci < 2; ++ci) std::memcpy(row(c0[2], ci), feat_[ci], sizeof(float) * kBands);
#ifdef NODAL_X64
        if (simd::avx2()) layer0Avx();
        else
#endif
        for (int co = 0; co < kC; ++co) {
            float* out = row(h_, co);
            for (int f = 0; f < kBands; ++f) out[f] = b0_[size_t(co)];
            for (int ci = 0; ci < 2; ++ci)
                for (int kt = 0; kt < 3; ++kt) {
                    const float* in = row(c0[size_t(kt)], ci);
                    for (int kf = 0; kf < 7; ++kf) {
                        const float w = w0_[size_t(((co * 2 + ci) * 3 + kt) * 7 + kf)];
                        const float* src = in + (kf - 3);
                        for (int f = 0; f < kBands; ++f) out[f] += w * src[f];
                    }
                }
            for (int f = 0; f < kBands; ++f) out[f] = std::max(0.0f, out[f]);
        }
        clearTails(h_);
        shiftCache(0, 2);
    }

    // Layer l (1..7): h += ReLU(pointwise(depthwise 3 x 7, dilation d)).
    void separable(int l) {
        auto& c = cache_[size_t(l)];
        std::memcpy(c[2].data(), h_.data(), sizeof(float) * kC * kRow);
#ifdef NODAL_X64
        if (simd::avx2()) separableAvx(l);
        else
#endif
        {
            const int d = kDil[l];
            for (int ch = 0; ch < kC; ++ch) {
                float* out = &dwOut_[size_t(ch * kOut)];
                for (int f = 0; f < kBands; ++f) out[f] = dwb_[size_t(l)][size_t(ch)];
                for (int kt = 0; kt < 3; ++kt) {
                    const float* in = row(c[size_t(kt)], ch);
                    for (int kf = 0; kf < 7; ++kf) {
                        const float w = dw_[size_t(l)][size_t((ch * 3 + kt) * 7 + kf)];
                        const float* src = in + (kf - 3) * d;
                        for (int f = 0; f < kBands; ++f) out[f] += w * src[f];
                    }
                }
            }
            for (int co = 0; co < kC; ++co) {
                float* acc = &pwOut_[size_t(co * kOut)];
                for (int f = 0; f < kBands; ++f) acc[f] = pwb_[size_t(l)][size_t(co)];
            }
            for (int ci = 0; ci < kC; ++ci) {
                const float* in = &dwOut_[size_t(ci * kOut)];
                for (int co = 0; co < kC; ++co) {
                    const float w = pw_[size_t(l)][size_t(ci * kC + co)];
                    float* acc = &pwOut_[size_t(co * kOut)];
                    for (int f = 0; f < kBands; ++f) acc[f] += w * in[f];
                }
            }
            for (int co = 0; co < kC; ++co) {
                float* h = row(h_, co);
                const float* acc = &pwOut_[size_t(co * kOut)];
                for (int f = 0; f < kBands; ++f) h[f] += std::max(0.0f, acc[f]);
            }
        }
        shiftCache(l, kC);
    }
    // Bands 300..303 of each row back to 0 (the vector loops write 304).
    void clearTails(std::array<float, kC * kRow>& a) {
        for (int c = 0; c < kC; ++c) std::fill(row(a, c) + kBands, row(a, c) + kOut, 0.0f);
    }

#ifdef NODAL_X64
    // Each output vector of 8 bands accumulates all its taps in a register; the pointwise mix
    // keeps 6 output channels x 16 bands in registers while it reads the 24 inputs.
    NODAL_AVX2_FN void layer0Avx() {
        auto& c0 = cache_[0];
        const __m256 zero = _mm256_setzero_ps();
        for (int co = 0; co < kC; ++co) {
            float* out = row(h_, co);
            const float* w = &w0_[size_t(co * 2 * 3 * 7)];
            for (int f = 0; f < kOut; f += 8) {
                __m256 acc = _mm256_set1_ps(b0_[size_t(co)]);
                for (int ci = 0; ci < 2; ++ci)
                    for (int kt = 0; kt < 3; ++kt) {
                        const float* in = row(c0[size_t(kt)], ci) + f - 3;
                        const float* wk = w + (ci * 3 + kt) * 7;
                        for (int kf = 0; kf < 7; ++kf) acc = _mm256_fmadd_ps(_mm256_set1_ps(wk[kf]), _mm256_loadu_ps(in + kf), acc);
                    }
                _mm256_storeu_ps(out + f, _mm256_max_ps(acc, zero));
            }
        }
    }
    NODAL_AVX2_FN void separableAvx(int l) {
        auto& c = cache_[size_t(l)];
        const int d = kDil[l];
        for (int ch = 0; ch < kC; ++ch) {
            float* out = &dwOut_[size_t(ch * kOut)];
            const float* w = &dw_[size_t(l)][size_t(ch * 21)];
            __m256 wv[21];
            for (int i = 0; i < 21; ++i) wv[i] = _mm256_set1_ps(w[i]);
            const float* in0 = row(c[0], ch) - 3 * d;
            const float* in1 = row(c[1], ch) - 3 * d;
            const float* in2 = row(c[2], ch) - 3 * d;
            const __m256 bias = _mm256_set1_ps(dwb_[size_t(l)][size_t(ch)]);
            for (int f = 0; f < kOut; f += 8) {
                __m256 a = bias, b = _mm256_setzero_ps(), e = _mm256_setzero_ps();
                for (int kf = 0; kf < 7; ++kf) {
                    a = _mm256_fmadd_ps(wv[kf], _mm256_loadu_ps(in0 + f + kf * d), a);
                    b = _mm256_fmadd_ps(wv[7 + kf], _mm256_loadu_ps(in1 + f + kf * d), b);
                    e = _mm256_fmadd_ps(wv[14 + kf], _mm256_loadu_ps(in2 + f + kf * d), e);
                }
                _mm256_storeu_ps(out + f, _mm256_add_ps(_mm256_add_ps(a, b), e));
            }
        }
        const __m256 zero = _mm256_setzero_ps();
        const float* pw = pw_[size_t(l)].data();  // [in][out]
        for (int co = 0; co < kC; co += 6) {
            for (int f = 0; f < kOut; f += 16) {
                __m256 acc[6][2];
                for (int j = 0; j < 6; ++j) acc[j][0] = acc[j][1] = _mm256_set1_ps(pwb_[size_t(l)][size_t(co + j)]);
                for (int ci = 0; ci < kC; ++ci) {
                    const float* in = &dwOut_[size_t(ci * kOut + f)];
                    const __m256 x0 = _mm256_loadu_ps(in), x1 = _mm256_loadu_ps(in + 8);
                    const float* wr = pw + ci * kC + co;
                    for (int j = 0; j < 6; ++j) {
                        const __m256 wj = _mm256_set1_ps(wr[j]);
                        acc[j][0] = _mm256_fmadd_ps(wj, x0, acc[j][0]);
                        acc[j][1] = _mm256_fmadd_ps(wj, x1, acc[j][1]);
                    }
                }
                for (int j = 0; j < 6; ++j) {
                    float* h = row(h_, co + j) + f;
                    _mm256_storeu_ps(h, _mm256_add_ps(_mm256_loadu_ps(h), _mm256_max_ps(acc[j][0], zero)));
                    _mm256_storeu_ps(h + 8, _mm256_add_ps(_mm256_loadu_ps(h + 8), _mm256_max_ps(acc[j][1], zero)));
                }
            }
        }
        clearTails(h_);
    }
#endif

    void gather() {
        // Harmonic gather: v[p] = ReLU(sum_k u[3p + band_k] W_k + bias + note bias).
        for (int c = 0; c < kC; ++c)
            for (int f = 0; f < kBands; ++f) u_[size_t(f * kC + c)] = h_[size_t(c * kRow + kPad + f)];
#ifdef NODAL_X64
        if (simd::avx2()) return gatherAvx();
#endif
        for (int p = 0; p < kNotes; ++p) {
            float* v = &v_[size_t(p * kD)];
            for (int d = 0; d < kD; ++d) v[d] = gb_[size_t(d)] + nb_[size_t(p * kD + d)];
            for (int k = 0; k < kHarmonics; ++k) {
                const int band = 3 * p + harmonicBand_[size_t(k)];
                if (band < 0 || band >= kBands) continue;
                const float* u = &u_[size_t(band * kC)];
                for (int c = 0; c < kC; ++c) {
                    const float x = u[c];
                    if (x == 0.0f) continue;
                    const float* w = &gw_[size_t((k * kC + c) * kD)];
                    for (int d = 0; d < kD; ++d) v[d] += x * w[d];
                }
            }
            for (int d = 0; d < kD; ++d) v[d] = std::max(0.0f, v[d]);
        }
    }

    static constexpr int kOff[kOffsets] = {0, 1, -1, 2, -2, 5, -5, 7, -7, 12, -12, 19, -19, 24, -24};
    void intervals() {
        // Intervals: m[p] = ReLU(sum_o v[p + o] W_o + bias); v = LayerNorm(v + out(m)).
#ifdef NODAL_X64
        if (simd::avx2()) return intervalsAvx();
#endif
        for (int p = 0; p < kNotes; ++p) {
            float m[kR];
            for (int r = 0; r < kR; ++r) m[r] = ib_[size_t(r)];
            for (int o = 0; o < kOffsets; ++o) {
                const int q = p + kOff[o];
                if (q < 0 || q >= kNotes) continue;
                const float* v = &v_[size_t(q * kD)];
                for (int d = 0; d < kD; ++d) {
                    const float x = v[d];
                    if (x == 0.0f) continue;
                    const float* w = &iw_[size_t((o * kD + d) * kR)];
                    for (int r = 0; r < kR; ++r) m[r] += x * w[r];
                }
            }
            float* out = &z_[size_t(p * kD)];
            const float* v = &v_[size_t(p * kD)];
            for (int r = 0; r < kR; ++r) m[r] = std::max(0.0f, m[r]);
            float mean = 0.0f;
            for (int d = 0; d < kD; ++d) {
                float s = v[d] + iob_[size_t(d)];
                const float* w = &iow_[size_t(d * kR)];
                for (int r = 0; r < kR; ++r) s += w[r] * m[r];
                out[d] = s;
                mean += s;
            }
            mean /= float(kD);
            float var = 0.0f;
            for (int d = 0; d < kD; ++d) var += (out[d] - mean) * (out[d] - mean);
            const float inv = 1.0f / std::sqrt(var / float(kD) + 1.0e-5f);
            for (int d = 0; d < kD; ++d) out[d] = (out[d] - mean) * inv * lnw_[size_t(d)] + lnb_[size_t(d)];
        }
    }

    // GRU of keys [from, to) (PyTorch gates r, z, n), then their presence and onset heads.
    void gru(int from, int to) {
#ifdef NODAL_X64
        if (simd::avx2()) return gruAvx(from, to);
#endif
        for (int p = from; p < to; ++p) {
            const float* x = &z_[size_t(p * kD)];
            float* h = &gruState_[size_t(p * kD)];
            float gi[3 * kD], gh[3 * kD];
            std::memcpy(gi, bih_.data(), sizeof(gi));
            std::memcpy(gh, bhh_.data(), sizeof(gh));
            for (int d = 0; d < kD; ++d) {
                const float xd = x[d], hd = h[d];
                const float* wi = &wih_[size_t(d * 3 * kD)];
                const float* wh = &whh_[size_t(d * 3 * kD)];
                for (int g = 0; g < 3 * kD; ++g) gi[g] += wi[g] * xd;
                if (hd != 0.0f)
                    for (int g = 0; g < 3 * kD; ++g) gh[g] += wh[g] * hd;
            }
            for (int d = 0; d < kD; ++d) {
                const float r = sigmoid(gi[d] + gh[d]);
                const float zz = sigmoid(gi[kD + d] + gh[kD + d]);
                const float n = std::tanh(gi[2 * kD + d] + r * gh[2 * kD + d]);
                h[d] = (1.0f - zz) * n + zz * h[d];
            }
            for (int k = 0; k < kHeads; ++k) {
                float s = prnb_[size_t(p * kHeads + k)];
                const float* w = &prw_[size_t(k * kD)];
                for (int d = 0; d < kD; ++d) s += w[d] * h[d];
                logitW_[size_t(p * kHeads + k)] = s;
            }
            for (int k = 0; k < 3; ++k) {
                float s = onb_[size_t(p * 3 + k)];
                for (int d = 0; d < kD; ++d) s += onw_[size_t((p * kD + d) * 3 + k)] * h[d];
                onsetW_[size_t(p * 3 + k)] = s;
            }
        }
    }

#ifdef NODAL_X64
    // The same three stages with the features in registers (8 x 8 floats), AVX2 + FMA.
    NODAL_AVX2_FN void gatherAvx() {
        for (int p = 0; p < kNotes; ++p) {
            __m256 acc[8];
            for (int j = 0; j < 8; ++j) acc[j] = _mm256_add_ps(_mm256_loadu_ps(&gb_[size_t(8 * j)]), _mm256_loadu_ps(&nb_[size_t(p * kD + 8 * j)]));
            for (int k = 0; k < kHarmonics; ++k) {
                const int band = 3 * p + harmonicBand_[size_t(k)];
                if (band < 0 || band >= kBands) continue;
                const float* u = &u_[size_t(band * kC)];
                for (int c = 0; c < kC; ++c) {
                    const float x = u[c];
                    if (x == 0.0f) continue;
                    const __m256 vx = _mm256_set1_ps(x);
                    const float* w = &gw_[size_t((k * kC + c) * kD)];
                    for (int j = 0; j < 8; ++j) acc[j] = _mm256_fmadd_ps(vx, _mm256_loadu_ps(w + 8 * j), acc[j]);
                }
            }
            float* v = &v_[size_t(p * kD)];
            const __m256 zero = _mm256_setzero_ps();
            for (int j = 0; j < 8; ++j) _mm256_storeu_ps(v + 8 * j, _mm256_max_ps(acc[j], zero));
        }
    }
    NODAL_AVX2_FN void intervalsAvx() {
        const __m256 zero = _mm256_setzero_ps();
        for (int p = 0; p < kNotes; ++p) {
            __m256 m0 = _mm256_loadu_ps(&ib_[0]), m1 = _mm256_loadu_ps(&ib_[8]);
            for (int o = 0; o < kOffsets; ++o) {
                const int q = p + kOff[o];
                if (q < 0 || q >= kNotes) continue;
                const float* v = &v_[size_t(q * kD)];
                for (int d = 0; d < kD; ++d) {
                    const float x = v[d];
                    if (x == 0.0f) continue;
                    const __m256 vx = _mm256_set1_ps(x);
                    const float* w = &iw_[size_t((o * kD + d) * kR)];
                    m0 = _mm256_fmadd_ps(vx, _mm256_loadu_ps(w), m0);
                    m1 = _mm256_fmadd_ps(vx, _mm256_loadu_ps(w + 8), m1);
                }
            }
            alignas(32) float m[kR];
            _mm256_store_ps(m, _mm256_max_ps(m0, zero));
            _mm256_store_ps(m + 8, _mm256_max_ps(m1, zero));
            const float* v = &v_[size_t(p * kD)];
            __m256 acc[8];
            for (int j = 0; j < 8; ++j) acc[j] = _mm256_add_ps(_mm256_loadu_ps(v + 8 * j), _mm256_loadu_ps(&iob_[size_t(8 * j)]));
            for (int r = 0; r < kR; ++r) {
                const __m256 vm = _mm256_set1_ps(m[r]);
                const float* w = &iowT_[size_t(r * kD)];
                for (int j = 0; j < 8; ++j) acc[j] = _mm256_fmadd_ps(vm, _mm256_loadu_ps(w + 8 * j), acc[j]);
            }
            __m256 sum = acc[0];
            for (int j = 1; j < 8; ++j) sum = _mm256_add_ps(sum, acc[j]);
            const float mean = simd::hsum(sum) / float(kD);
            const __m256 vmean = _mm256_set1_ps(mean);
            __m256 var = _mm256_setzero_ps();
            for (int j = 0; j < 8; ++j) {
                acc[j] = _mm256_sub_ps(acc[j], vmean);
                var = _mm256_fmadd_ps(acc[j], acc[j], var);
            }
            const __m256 inv = _mm256_set1_ps(1.0f / std::sqrt(simd::hsum(var) / float(kD) + 1.0e-5f));
            float* out = &z_[size_t(p * kD)];
            for (int j = 0; j < 8; ++j)
                _mm256_storeu_ps(out + 8 * j, _mm256_fmadd_ps(_mm256_mul_ps(acc[j], inv), _mm256_loadu_ps(&lnw_[size_t(8 * j)]),
                                                              _mm256_loadu_ps(&lnb_[size_t(8 * j)])));
        }
    }
    // e^x for 8 floats (Cephes' expf: within 2 ulp), then 1 / (1 + e^-x).
    NODAL_AVX2_FN static __m256 expAvx(__m256 x) {
        x = _mm256_min_ps(_mm256_max_ps(x, _mm256_set1_ps(-87.0f)), _mm256_set1_ps(88.0f));
        __m256 fx = _mm256_floor_ps(_mm256_fmadd_ps(x, _mm256_set1_ps(1.44269504088896341f), _mm256_set1_ps(0.5f)));
        x = _mm256_fnmadd_ps(fx, _mm256_set1_ps(0.693359375f), x);
        x = _mm256_fnmadd_ps(fx, _mm256_set1_ps(-2.12194440e-4f), x);
        __m256 y = _mm256_set1_ps(1.9875691500e-4f);
        y = _mm256_fmadd_ps(y, x, _mm256_set1_ps(1.3981999507e-3f));
        y = _mm256_fmadd_ps(y, x, _mm256_set1_ps(8.3334519073e-3f));
        y = _mm256_fmadd_ps(y, x, _mm256_set1_ps(4.1665795894e-2f));
        y = _mm256_fmadd_ps(y, x, _mm256_set1_ps(1.6666665459e-1f));
        y = _mm256_fmadd_ps(y, x, _mm256_set1_ps(5.0000001201e-1f));
        y = _mm256_fmadd_ps(y, _mm256_mul_ps(x, x), _mm256_add_ps(x, _mm256_set1_ps(1.0f)));
        const __m256i e = _mm256_slli_epi32(_mm256_add_epi32(_mm256_cvtps_epi32(fx), _mm256_set1_epi32(127)), 23);
        return _mm256_mul_ps(y, _mm256_castsi256_ps(e));
    }
    NODAL_AVX2_FN static __m256 sigmoidAvx(__m256 x) {
        const __m256 one = _mm256_set1_ps(1.0f);
        return _mm256_div_ps(one, _mm256_add_ps(one, expAvx(_mm256_sub_ps(_mm256_setzero_ps(), x))));
    }
    NODAL_AVX2_FN void gruAvx(int from, int to) {
        for (int p = from; p < to; ++p) {
            const float* x = &z_[size_t(p * kD)];
            float* h = &gruState_[size_t(p * kD)];
            alignas(32) float gi[3 * kD], gh[3 * kD];
            for (int gb = 0; gb < 3 * kD; gb += 32) {
                __m256 ai[4], ah[4];
                for (int j = 0; j < 4; ++j) {
                    ai[j] = _mm256_loadu_ps(&bih_[size_t(gb + 8 * j)]);
                    ah[j] = _mm256_loadu_ps(&bhh_[size_t(gb + 8 * j)]);
                }
                for (int d = 0; d < kD; ++d) {
                    const __m256 vx = _mm256_set1_ps(x[d]), vh = _mm256_set1_ps(h[d]);
                    const float* wi = &wih_[size_t(d * 3 * kD + gb)];
                    const float* wh = &whh_[size_t(d * 3 * kD + gb)];
                    for (int j = 0; j < 4; ++j) {
                        ai[j] = _mm256_fmadd_ps(vx, _mm256_loadu_ps(wi + 8 * j), ai[j]);
                        ah[j] = _mm256_fmadd_ps(vh, _mm256_loadu_ps(wh + 8 * j), ah[j]);
                    }
                }
                for (int j = 0; j < 4; ++j) {
                    _mm256_store_ps(gi + gb + 8 * j, ai[j]);
                    _mm256_store_ps(gh + gb + 8 * j, ah[j]);
                }
            }
            const __m256 one = _mm256_set1_ps(1.0f), two = _mm256_set1_ps(2.0f);
            for (int d = 0; d < kD; d += 8) {
                const __m256 r = sigmoidAvx(_mm256_add_ps(_mm256_load_ps(gi + d), _mm256_load_ps(gh + d)));
                const __m256 zz = sigmoidAvx(_mm256_add_ps(_mm256_load_ps(gi + kD + d), _mm256_load_ps(gh + kD + d)));
                const __m256 pre = _mm256_fmadd_ps(r, _mm256_load_ps(gh + 2 * kD + d), _mm256_load_ps(gi + 2 * kD + d));
                const __m256 n = _mm256_sub_ps(_mm256_mul_ps(two, sigmoidAvx(_mm256_mul_ps(two, pre))), one);  // tanh
                const __m256 hd = _mm256_loadu_ps(h + d);
                _mm256_storeu_ps(h + d, _mm256_fmadd_ps(zz, _mm256_sub_ps(hd, n), n));  // (1 - z) n + z h
            }
            for (int k = 0; k < kHeads; ++k) logitW_[size_t(p * kHeads + k)] = prnb_[size_t(p * kHeads + k)] + simd::dotAvx(&prw_[size_t(k * kD)], h, kD);
            for (int k = 0; k < 3; ++k) onsetW_[size_t(p * 3 + k)] = onb_[size_t(p * 3 + k)] + simd::dotAvx(&onwT_[size_t((p * 3 + k) * kD)], h, kD);
        }
    }
#endif

    void shiftCache(int layer, int channels) {
        auto& c = cache_[size_t(layer)];
        std::memcpy(c[0].data(), c[1].data(), sizeof(float) * size_t(channels * kRow));
        std::memcpy(c[1].data(), c[2].data(), sizeof(float) * size_t(channels * kRow));
    }
    static float sigmoid(float x) { return 1.0f / (1.0f + std::exp(-x)); }

    bool loaded_ = false;
    double sr_ = 44100.0;
    int hop_ = 882, write_ = 0, sinceFrame_ = 0;
    long frames_ = 0;
    bool silent_ = true;
    std::array<Window, 2> win_;
    std::vector<float> history_;
    std::array<int, kHarmonics> harmonicBand_{};

    float mean_[2][kBands]{}, std_[2][kBands]{};
    std::array<float, kC * 2 * 3 * 7> w0_{};
    std::array<float, kC> b0_{};
    std::array<std::array<float, kC * 21>, kLayers> dw_{};
    std::array<std::array<float, kC>, kLayers> dwb_{}, pwb_{};
    std::array<std::array<float, kC * kC>, kLayers> pw_{};
    std::array<float, kHarmonics * kC * kD> gw_{};
    std::array<float, kD> gb_{}, iob_{}, lnw_{}, lnb_{};
    std::array<float, kNotes * kD> nb_{};
    std::array<float, kOffsets * kD * kR> iw_{};
    std::array<float, kR> ib_{};
    std::array<float, kD * kR> iow_{}, iowT_{};
    std::array<float, 3 * kD * kD> wih_{}, whh_{};
    std::array<float, 3 * kD> bih_{}, bhh_{};
    std::array<float, kHeads * kD> prw_{};
    std::array<float, kHeads> prb_{};
    std::array<float, kNotes * kHeads> prnb_{};

    // Per-layer input cache: frames t-2, t-1, t (channels x bands each; layer 0 uses 2 channels).
    std::array<std::array<std::array<float, kC * kRow>, 3>, kLayers> cache_{};
    std::array<float, kC * kRow> h_{};
    std::array<float, kC * kOut> dwOut_{}, pwOut_{};
    std::array<float, kC * kBands> u_{};
    std::array<float, kNotes * kD> v_{}, z_{}, gruState_{};
    std::array<float, kNotes * kHeads> logit_{}, logitW_{};
    std::vector<float> snap_;
    float feat_[2][kBands]{};
    int stage_ = -1, untilStage_ = 0, stride_ = 24;
    bool silentW_ = true;
    std::array<float, kNotes * kD * 3> onw_{}, onwT_{};
    std::array<float, kNotes * 3> onb_{}, onset_{}, onsetW_{};
    std::array<float, kBands> band_{};
    std::array<float, kNotes> level_{}, levelW_{};
};

}  // namespace nodal
