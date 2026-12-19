#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "analyzer.h"
#include "common.h"
#include "fft.h"
#include "wavetable.h"

namespace nodal {

// The SAMPLE and SPECTRAL sources: a recorded sound in place of the table.
//  - SAMPLE replays it, repitched from its own note (the analyser's YIN, median of its
//    periodic frames; C4 when it has none) to each voice's. Octave mip-maps keep it free of
//    aliasing up to four octaves up. It loops just after its loudest moment (up to 1.5 s, a
//    whole number of periods, crossfaded): a plucked or struck sound keeps its body.
//  - SPECTRAL plays it as a wavetable: up to 256 frames along its time, each one its harmonic
//    spectrum there (the energy around each harmonic of the local pitch, with the phases of its
//    loudest moment, so the frames morph without cancelling). Any pitch, perfectly steady, with
//    the sample's own timbre and how it moves; the formants of the input still apply.
// Built off the audio thread (allocates); the engine only reads it.

// Where a voice reads (samples of the original): from START to END, or looped between A and B
// (B's last X-FADE samples fading into what comes before A), faded in from START and out before END.
struct SampleRegion {
    double start = 0.0, end = 0.0, a = 0.0, b = 0.0;
    double xfade = 0.0, fadeIn = 0.0, fadeOut = 0.0;
    bool loop = false;
};

struct Sample {
    static constexpr int kMips = 5;
    static constexpr float kMaxSeconds = 30.0f;
    static constexpr int kOverview = 8000;  // the interface zooms in up to 64 x

    std::string name;
    float rate = 48000.0f;    // the file's
    float rootHz = 261.63f;   // its note
    bool pitched = false;
    int length = 0;           // samples, after the silence at both ends is cut
    int loopStart = 0, loopEnd = 0, fade = 0;
    std::array<std::vector<float>, kMips> mip;  // mip m: decimated by 2^m
    std::unique_ptr<Wavetable> spectral;
    std::vector<float> overview;  // the peaks, 0..1, for the interface

    float loopStartFraction() const { return length > 0 ? float(loopStart) / float(length) : 0.0f; }
    float loopEndFraction() const { return length > 0 ? float(loopEnd) / float(length) : 1.0f; }

    // The sample at position p (samples of the original) from mip m.
    float at(int m, double p) const {
        const auto& d = mip[size_t(m)];
        const double q = p / double(1 << m);
        const int i = int(std::floor(q));
        const float t = float(q - double(i));
        const int n = int(d.size());
        if (i >= 1 && i + 2 < n) return hermite(d[size_t(i - 1)], d[size_t(i)], d[size_t(i + 1)], d[size_t(i + 2)], t);
        const auto g = [&](int k) { return k >= 0 && k < n ? d[size_t(k)] : 0.0f; };
        return hermite(g(i - 1), g(i), g(i + 1), g(i + 2), t);
    }
    // In a region: the loop's end fades into what comes before its start, and the fade out before
    // END (the fade in counts the note's own time: the engine applies it).
    float read(int m, double p, const SampleRegion& r) const {
        float x = at(m, p);
        if (r.loop && r.xfade > 0.0 && p >= r.b - r.xfade && p < r.b) {
            const float a = float((p - (r.b - r.xfade)) / r.xfade);
            x += a * (at(m, p - (r.b - r.a)) - x);
        }
        if (!r.loop) {
            if (p >= r.end) return 0.0f;
            if (r.fadeOut > 0.0 && p > r.end - r.fadeOut) x *= float((r.end - p) / r.fadeOut);
        }
        return x;
    }
    // The region the settings ask for (fractions of the sound, seconds of it).
    SampleRegion region(float start, float end, float loopA, float loopB, bool loop, float xfade, float fadeInS, float fadeOutS) const {
        SampleRegion r;
        const double n = double(std::max(1, length));
        r.start = std::clamp(double(start), 0.0, 1.0) * (n - 1.0);
        r.end = std::max(r.start + 64.0, std::clamp(double(end), 0.0, 1.0) * n);
        r.a = std::clamp(double(std::min(loopA, loopB)), 0.0, 1.0) * n;
        r.b = std::clamp(double(std::max(loopA, loopB)), 0.0, 1.0) * n;
        r.loop = loop && r.b - r.a >= 64.0;
        if (r.loop) r.xfade = std::clamp(double(xfade), 0.0, 1.0) * std::min({0.5 * double(rate), 0.5 * (r.b - r.a), r.a});
        r.fadeIn = std::max(0.0, double(fadeInS) * double(rate));
        r.fadeOut = std::min(std::max(0.0, double(fadeOutS) * double(rate)), r.end - r.start);
        return r;
    }
    // The mip for reading `step` samples per output sample: the one whose content stays under
    // Nyquist once sped up.
    static int mipFor(double step) {
        if (step <= 1.0) return 0;
        return std::min(kMips - 1, int(std::ceil(std::log2(step) - 1.0e-6)));
    }

    static std::unique_ptr<Sample> analyse(std::vector<float> x, float rate, std::string name) {
        if (rate < 8000.0f || x.size() < 64) return nullptr;
        x.resize(std::min(x.size(), size_t(kMaxSeconds * rate)));
        // The silence at both ends goes (under -60 dB of the peak).
        float peak = 0.0f;
        for (const float v : x) peak = std::max(peak, std::abs(v));
        if (peak < 1.0e-6f) return nullptr;
        size_t a = 0, b = x.size();
        while (a < b && std::abs(x[a]) < 0.001f * peak) ++a;
        while (b > a && std::abs(x[b - 1]) < 0.001f * peak) --b;
        a = a > 32 ? a - 32 : 0;
        b = std::min(x.size(), b + 32);
        x = std::vector<float>(x.begin() + std::ptrdiff_t(a), x.begin() + std::ptrdiff_t(b));
        const int n = int(x.size());
        if (n < 64) return nullptr;

        auto s = std::make_unique<Sample>();
        s->name = std::move(name);
        s->rate = rate;
        s->length = n;

        // Level: its loudest 50 ms at an RMS of 1, as loud as a table's cycle.
        int loudestAt = 0;
        {
            const int w = std::max(16, int(0.05f * rate));
            double sum = 0.0, best = 0.0;
            for (int i = 0; i < n; ++i) {
                sum += double(x[size_t(i)]) * x[size_t(i)];
                if (i >= w) sum -= double(x[size_t(i - w)]) * x[size_t(i - w)];
                const double ms = sum / double(std::min(i + 1, w));
                if (ms > best) best = ms, loudestAt = std::max(0, i - w / 2);
            }
            const float g = best > 1.0e-12 ? float(1.0 / std::sqrt(best)) : 1.0f;
            for (auto& v : x) v *= g;
        }

        // Pitch, frame by frame.
        struct Pitch { int centre; float f0, confidence, levelDb; };
        std::vector<Pitch> pitches;
        {
            Analyzer an;
            an.prepare(rate);
            for (int i = 0; i < n + an.windowSize(); ++i)
                if (an.push(i < n ? x[size_t(i)] : 0.0f)) {
                    const Frame& f = an.frame(0);
                    pitches.push_back({i - an.windowSize() / 2, f.f0, f.confidence, f.levelDb});
                }
        }
        float loudest = -120.0f;
        for (const auto& p : pitches) loudest = std::max(loudest, p.levelDb);
        std::vector<float> notes;
        int loudFrames = 0;
        for (const auto& p : pitches) {
            if (p.levelDb < loudest - 30.0f) continue;
            ++loudFrames;
            if (p.confidence >= 0.6f) notes.push_back(hzToMidi(p.f0));
        }
        s->pitched = notes.size() >= 3 && float(notes.size()) >= 0.3f * float(loudFrames);
        if (s->pitched) {
            std::nth_element(notes.begin(), notes.begin() + std::ptrdiff_t(notes.size() / 2), notes.end());
            s->rootHz = midiToHz(notes[notes.size() / 2]);
        }

        // Loop: the middle, a whole number of periods long.
        if (n < int(0.1f * rate)) {
            s->loopStart = 0, s->loopEnd = n, s->fade = 0;
        } else {
            s->loopStart = std::min(int(0.6 * n), loudestAt + int(0.1f * rate));
            s->loopEnd = s->loopStart + std::clamp(int(0.35 * n), int(0.3f * rate), int(1.5f * rate));
            s->loopEnd = std::min(s->loopEnd, n - 1);
            if (s->pitched) {
                const double period = double(rate) / double(s->rootHz);
                const double periods = std::max(1.0, std::round(double(s->loopEnd - s->loopStart) / period));
                s->loopEnd = std::min(n, s->loopStart + int(std::lround(periods * period)));
            }
            s->fade = std::max(0, std::min({int(0.25f * rate), (s->loopEnd - s->loopStart) / 3, s->loopStart}));
        }

        // Mip-maps: each one low-passed (windowed sinc, 0.22 of its rate) and halved.
        s->mip[0] = x;
        {
            constexpr int kTaps = 31, kHalf = kTaps / 2;
            std::array<float, kTaps> h{};
            float sum = 0.0f;
            for (int k = 0; k < kTaps; ++k) {
                const float m = float(k - kHalf), fc = 0.22f;
                const float sinc = m == 0.0f ? 2.0f * fc : std::sin(kTwoPi * fc * m) / (kPi * m);
                const float win = 0.42f - 0.5f * std::cos(kTwoPi * float(k) / float(kTaps - 1)) + 0.08f * std::cos(2.0f * kTwoPi * float(k) / float(kTaps - 1));
                sum += (h[size_t(k)] = sinc * win);
            }
            for (auto& v : h) v /= sum;
            for (int m = 1; m < kMips; ++m) {
                const auto& in = s->mip[size_t(m - 1)];
                auto& out = s->mip[size_t(m)];
                const int len = int(in.size());
                out.assign(size_t((len + 1) / 2), 0.0f);
                for (int j = 0; j < int(out.size()); ++j) {
                    float acc = 0.0f;
                    for (int k = 0; k < kTaps; ++k) {
                        const int i = 2 * j + k - kHalf;
                        if (i >= 0 && i < len) acc += h[size_t(k)] * in[size_t(i)];
                    }
                    out[size_t(j)] = acc;
                }
            }
        }

        // Overview for the interface.
        s->overview.assign(kOverview, 0.0f);
        {
            float top = 1.0e-9f;
            for (int k = 0; k < kOverview; ++k) {
                const int i0 = int(int64_t(k) * n / kOverview), i1 = std::max(i0 + 1, int(int64_t(k + 1) * n / kOverview));
                float p = 0.0f;
                for (int i = i0; i < i1; ++i) p = std::max(p, std::abs(x[size_t(i)]));
                top = std::max(top, s->overview[size_t(k)] = p);
            }
            for (auto& v : s->overview) v /= top;
        }

        s->spectral = spectralTable(x, rate, s->rootHz, s->pitched, pitches, s->name);
        return s;
    }

private:
    template <typename Pitches>
    static std::unique_ptr<Wavetable> spectralTable(const std::vector<float>& x, float rate, float rootHz, bool pitched, const Pitches& pitches,
                                                    const std::string& name) {
        const int n = int(x.size());
        const int frames = std::clamp(int(std::lround(double(n) / (0.02 * rate))), 2, kMaxFrames);
        std::vector<float> mags(size_t(frames) * kHarmonics, 0.0f);
        std::vector<Complex> peaks(size_t(frames) * kHarmonics);
        std::vector<double> energy(size_t(frames), 0.0);
        RealFft fft;
        int fftSize = 0;
        std::vector<float> buf;
        std::vector<Complex> spec;
        size_t near = 0;
        for (int f = 0; f < frames; ++f) {
            const int centre = int((double(f) + 0.5) * double(n) / double(frames));
            while (near + 1 < pitches.size() && std::abs(pitches[near + 1].centre - centre) <= std::abs(pitches[near].centre - centre)) ++near;
            float f0 = rootHz;
            if (pitched && !pitches.empty() && pitches[near].confidence >= 0.5f) f0 = pitches[near].f0;
            // Four periods (peaks resolved); unpitched, 46 ms.
            const int w = pitched ? std::clamp(int(4.0f * rate / f0), 512, 16384) : std::max(512, int(0.046f * rate));
            int size = 1;
            while (size < 2 * w) size <<= 1;
            if (size != fftSize) {
                fftSize = size;
                fft.prepare(size);
                buf.assign(size_t(size), 0.0f);
                spec.assign(size_t(fft.bins()), Complex{});
            }
            std::fill(buf.begin(), buf.end(), 0.0f);
            for (int i = 0; i < w; ++i) {
                const int at = centre - w / 2 + i;
                if (at < 0 || at >= n) continue;
                const float hann = 0.5f - 0.5f * std::cos(kTwoPi * (float(i) + 0.5f) / float(w));
                buf[size_t(i)] = x[size_t(at)] * hann;
                energy[size_t(f)] += double(buf[size_t(i)]) * buf[size_t(i)];
            }
            fft.forward(buf.data(), spec.data());
            const int top = std::min(kHarmonics, int(0.5f * rate / f0));
            const float binHz = rate / float(size);
            for (int k = 1; k <= top; ++k) {
                const int lo = std::max(1, int(std::ceil((float(k) - 0.5f) * f0 / binHz)));
                const int hi = std::min(size / 2, int(std::floor((float(k) + 0.5f) * f0 / binHz)));
                float e = 0.0f, best = -1.0f;
                Complex peak{};
                for (int j = lo; j <= hi; ++j) {
                    const float p = std::norm(spec[size_t(j)]);
                    e += p;
                    if (p > best) best = p, peak = spec[size_t(j)];
                }
                mags[size_t(f) * kHarmonics + size_t(k - 1)] = std::sqrt(e);
                peaks[size_t(f) * kHarmonics + size_t(k - 1)] = peak;
            }
        }
        // The phases of the loudest moment for every frame.
        const int ref = int(std::max_element(energy.begin(), energy.end()) - energy.begin());
        auto t = std::make_unique<Wavetable>();
        t->name = name;
        t->allocate(frames);
        int lastGood = -1;
        for (int f = 0; f < frames; ++f) {
            float e = 0.0f;
            for (int k = 0; k < kHarmonics; ++k) e += mags[size_t(f) * kHarmonics + size_t(k)];
            const int from = e > 1.0e-9f ? f : lastGood;  // silence: the frame before
            if (e > 1.0e-9f) lastGood = f;
            if (from < 0) continue;
            Complex* c = t->harm.data() + size_t(f) * kHarmonics;
            for (int k = 0; k < kHarmonics; ++k) {
                const Complex p = peaks[size_t(ref) * kHarmonics + size_t(k)];
                const float a = std::abs(p);
                c[k] = mags[size_t(from) * kHarmonics + size_t(k)] * (a > 0.0f ? p / a : Complex(0.0f, -1.0f));
            }
        }
        // Leading silence: the first frame with sound.
        for (int f = 0; f < frames && lastGood >= 0; ++f) {
            float e = 0.0f;
            for (int k = 0; k < kHarmonics; ++k) e += std::norm(t->harm[size_t(f) * kHarmonics + size_t(k)]);
            if (e > 0.0f) {
                for (int g = 0; g < f; ++g) std::copy_n(t->harm.data() + size_t(f) * kHarmonics, kHarmonics, t->harm.data() + size_t(g) * kHarmonics);
                break;
            }
        }
        RealFft previewFft;
        previewFft.prepare(1024);
        std::vector<Complex> bins(1024 / 2 + 1);
        std::vector<float> wave(1024);
        for (int f = 0; f < frames; ++f) t->finishFrame(f, previewFft, bins, wave);
        return t;
    }
};

}  // namespace nodal
