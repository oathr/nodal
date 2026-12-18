#pragma once

#include <algorithm>
#include <array>
#include <vector>

#include "fft.h"

namespace nodal {

// POLY: the notes of a chord, on the semitone grid. A piano (a guitar, a harp, a cheap
// keyboard) plays tempered notes: what has to be found is WHICH keys sound, never a
// continuous pitch, so nothing can drift or jump between two notes.
//
// Two spectra per hop (Hann; 4096 and 2048 samples at 44.1 / 48 kHz): the long one for the
// notes under C4 (their harmonics are close together), the short one from C4 up.
//
// Notes start at ATTACKS. An attack (a jump of the spectral flux) keeps the spectrum heard
// just before it; for the next hops, only what is NEW (the spectrum now minus the one before)
// is searched for notes. The notes still ringing are not in that difference, so they cannot
// make ghosts; what is struck is found alone. The search: iterative estimation and
// cancellation (Klapuri 2006): the most salient key (weighted sum of its harmonics,
// stretched upwards as strings are) is taken, its harmonics removed (each capped by its
// neighbours: an octave played on top keeps the energy it adds to the shared harmonics), and
// the search starts again.
// A note LASTS while its own harmonics are there (those no other sounding note explains),
// down to 40 dB under its attack.
// Without attacks (a voice, a pad, a bow), a key found in the whole spectrum for 50 ms, once
// the sounding notes are taken out of it, starts too.
// The instrument's tuning (A = 440 Hz or not) is learnt slowly from the notes found.
class PolyTracker {
public:
    static constexpr int kLow = 28, kHigh = 108;  // E1 .. C8
    static constexpr int kKeys = kHigh - kLow + 1;
    static constexpr int kSplit = 60;             // below: the long spectrum
    static constexpr int kHarm = 12;              // harmonics looked at per note
    static constexpr int kAttackFrom = 5, kAttackSpan = 6;  // hops after an attack searched for its notes
    static constexpr int kMaxStruck = 8;                    // notes struck at once, at most (the loudest)

    struct Key {
        bool on = false;
        bool attack = false;    // started or struck again this hop
        float level = 0.0f;     // RMS of its own harmonics (linear), smoothed
        float velocity = 0.0f;  // its attack's level
        int age = 0, missed = 0, fresh = 0, slow = 0;
        int event = -1;         // the attack that started it
        float slowStart = 0.0f;
        std::array<float, 32> history{};  // its level, hop by hop (the last 32)
        std::array<float, 13> shape{};    // its harmonics at its attack, unit energy (kHarm + 1)
        float gain = 0.0f;                // how much of its shape sounds now
    };
    static constexpr int kHistory = 32;

    void prepare(float sampleRate, int hop) {
        sampleRate_ = sampleRate;
        const int scale = sampleRate <= 50000.0f ? 1 : sampleRate <= 100000.0f ? 2 : 4;
        sizes_ = {4096 * scale, 2048 * scale};
        hop_ = hop;
        for (int r = 0; r < 2; ++r) {
            const int n = sizes_[size_t(r)];
            fft_[size_t(r)].prepare(n);
            window_[size_t(r)].resize(size_t(n));
            float sum = 0.0f;
            for (int i = 0; i < n; ++i) sum += (window_[size_t(r)][size_t(i)] = 0.5f - 0.5f * std::cos(kTwoPi * (float(i) + 0.5f) / float(n)));
            windowGain_[size_t(r)] = 2.0f / sum;
            spectrum_[size_t(r)].assign(size_t(n / 2 + 1), Complex{});
            for (auto* v : {&mag_[size_t(r)], &prev1_[size_t(r)], &prev2_[size_t(r)], &before_[size_t(r)], &diff_[size_t(r)]})
                v->assign(size_t(n / 2 + 1), 0.0f);
        }
        ring_.assign(size_t(sizes_[0]), 0.0f);
        frame_.assign(size_t(sizes_[0]), 0.0f);
        scratch_.assign(size_t(sizes_[0]), 0.0f);
        for (int m = 0; m < kKeys; ++m) {
            const float hz = 440.0f * std::exp2(float(m + kLow - 69) / 12.0f);
            for (int h = 1; h <= kHarm; ++h) weight_[size_t(m)][size_t(h)] = (hz + 52.0f) / (float(h) * hz + 320.0f);
        }
        hopsPerSecond_ = sampleRate / float(hop);
        levelCoef_ = smoothingCoef(0.02f, hopsPerSecond_);
        tuneCoef_ = smoothingCoef(2.0f, hopsPerSecond_);
        fluxCoef_ = smoothingCoef(0.15f, hopsPerSecond_);
        holdoff_ = std::max(2, int(0.035f * hopsPerSecond_));
        slowHops_ = std::max(4, int(0.05f * hopsPerSecond_));
        reset();
    }
    void reset() {
        std::fill(ring_.begin(), ring_.end(), 0.0f);
        write_ = 0;
        for (auto& k : keys_) k = Key{};
        for (int r = 0; r < 2; ++r)
            for (auto* v : {&mag_[size_t(r)], &prev1_[size_t(r)], &prev2_[size_t(r)], &before_[size_t(r)]}) std::fill(v->begin(), v->end(), 0.0f);
        tuning_ = tuneSum_ = tuneW_ = 0.0f;
        inharm_ = 0.0003f;
        inharmSum_ = inharmW_ = 0.0f;
        fluxMean_ = 0.0f;
        lastFlux_ = 0.0f;
        sinceOnset_ = 1 << 20;
        event_ = 0;
        eventTop_ = 0.0f;
    }
    void push(float x) {
        ring_[size_t(write_)] = x;
        if (++write_ == int(ring_.size())) write_ = 0;
    }
    // The quietest note heard (dBFS), and how far under the loudest of an attack a note struck
    // with it may be (dB).
    void setThresholds(float floorDb, float rangeDb) {
        floor_ = dbToGain(floorDb);
        range_ = dbToGain(-std::max(6.0f, rangeDb));
    }

    // Once per hop.
    void analyse() {
        const int big = sizes_[0];
        for (int i = 0; i < big; ++i) {
            int at = write_ + i;
            if (at >= big) at -= big;
            frame_[size_t(i)] = ring_[size_t(at)];
        }
        for (int r = 0; r < 2; ++r) {
            std::swap(prev2_[size_t(r)], prev1_[size_t(r)]);
            std::swap(prev1_[size_t(r)], mag_[size_t(r)]);
            const int n = sizes_[size_t(r)];
            const float* x = frame_.data() + (big - n);  // the newest n samples
            const auto& w = window_[size_t(r)];
            for (int i = 0; i < n; ++i) scratch_[size_t(i)] = x[i] * w[size_t(i)];
            fft_[size_t(r)].forward(scratch_.data(), spectrum_[size_t(r)].data());
            auto& mag = mag_[size_t(r)];
            for (int k = 0; k <= n / 2; ++k) mag[size_t(k)] = std::abs(spectrum_[size_t(r)][size_t(k)]) * windowGain_[size_t(r)];
        }
        for (auto& k : keys_) {
            k.attack = false;
            if (!k.on && k.age < 0) ++k.age;
        }
        detectOnset();
        // The windows need a quarter of their length of the new sound before its notes can be
        // told apart (earlier, a short smear of the attack looks like neighbouring keys).
        const bool inAttack = sinceOnset_ >= kAttackFrom && sinceOnset_ <= kAttackFrom + kAttackSpan;
        if (inAttack) attackSearch();
        sustain();
        if (!inAttack) slowSearch();
    }

    const Key& key(int midi) const { return keys_[size_t(std::clamp(midi, kLow, kHigh) - kLow)]; }
    float tuningCents() const { return tuning_; }
    float inharmonicity() const { return inharm_; }
    bool onsetNow() const { return sinceOnset_ == 0; }

private:
    struct Peak {
        float log2hz, amp, res;
    };
    static constexpr int kMaxPeaks = 512;
    using PeakList = std::array<Peak, kMaxPeaks>;

    // Spectral flux of the short spectrum (log magnitudes, 2 hops apart), over its own average.
    void detectOnset() {
        const auto& now = mag_[1];
        const auto& then = prev2_[1];
        const int n = sizes_[1];
        const float binHz = sampleRate_ / float(n);
        const int k0 = std::max(1, int(40.0f / binHz)), k1 = std::min(n / 2 - 1, int(10000.0f / binHz));
        float flux = 0.0f, total = 0.0f;
        for (int k = k0; k <= k1; ++k) {
            const float a = std::log1p(3000.0f * now[size_t(k)]), b = std::log1p(3000.0f * then[size_t(k)]);
            if (a > b) flux += a - b;
            total += a;
        }
        flux /= float(k1 - k0 + 1);
        ++sinceOnset_;
        const bool loud = total / float(k1 - k0 + 1) > std::log1p(3000.0f * floor_ * 0.3f);
        if (sinceOnset_ > holdoff_ && loud && flux > 0.04f && flux > 2.0f * fluxMean_ && flux >= lastFlux_) {
            sinceOnset_ = 0;
            ++event_;
            eventTop_ = 0.0f;
            struck_ = 0;
            before_ = prev2_;  // the spectrum before the attack
            for (auto& k : keys_) k.fresh = 0;
        }
        fluxMean_ += fluxCoef_ * (flux - fluxMean_);
        lastFlux_ = flux;
    }

    void peaksOf(const std::vector<float>& mag, int r, PeakList& list, int& count) const {
        const int n = sizes_[size_t(r)];
        const float binHz = sampleRate_ / float(n);
        const float splitHz = 440.0f * std::exp2(float(kSplit - 69) / 12.0f);
        const float lo = r == 0 ? 35.0f : splitHz * 0.95f;
        const float hi = std::min(r == 0 ? splitHz * float(kHarm) : 10000.0f, 0.45f * sampleRate_);
        const int k0 = std::max(2, int(lo / binHz)), k1 = std::min(n / 2 - 3, int(hi / binHz));
        float top = 0.0f;
        for (int k = k0; k <= k1; ++k) top = std::max(top, mag[size_t(k)]);
        const float floor = std::max(floor_ * 0.1f, top * 0.0003f);  // -70 dB under the loudest
        count = 0;
        for (int k = k0; k <= k1 && count < kMaxPeaks; ++k) {
            const float b = mag[size_t(k)];
            if (b < floor || b <= mag[size_t(k - 1)] || b < mag[size_t(k + 1)] || b < mag[size_t(k - 2)] || b < mag[size_t(k + 2)]) continue;
            const float a = std::log(mag[size_t(k - 1)] + 1.0e-12f), bb = std::log(b + 1.0e-12f), c = std::log(mag[size_t(k + 1)] + 1.0e-12f);
            const float den = a - 2.0f * bb + c;
            const float d = den < 0.0f ? std::clamp(0.5f * (a - c) / den, -0.5f, 0.5f) : 0.0f;
            const float amp = std::exp(bb - 0.25f * (a - c) * d);
            list[size_t(count++)] = {std::log2((float(k) + d) * binHz), amp, amp};
        }
    }

    // Key m's harmonics among the peaks (index, -1 if none; amplitude left in `res`).
    // Window: -35 cents .. +35 + 0.35 h^2 cents (strings are stretched upwards).
    void harmonics(int m, const PeakList& list, int count, std::array<int, kHarm + 1>& at, std::array<float, kHarm + 1>& amp) const {
        const float base = std::log2(440.0f) + (float(m + kLow - 69) + tuning_ * 0.01f) / 12.0f;
        const float top = std::log2(0.45f * sampleRate_);
        int from = 0;
        for (int h = 1; h <= kHarm; ++h) {
            at[size_t(h)] = -1;
            amp[size_t(h)] = 0.0f;
            const float centre = base + log2h_[size_t(h)];
            if (centre > top) continue;
            // Strings are stiff: harmonic h sits 1200 log2(sqrt(1 + B h^2)) cents sharp (B learnt).
            const float stretch = 865.6f * inharm_ * float(h * h);
            const float lo = centre + (stretch - 25.0f - 0.1f * float(h * h)) / 1200.0f, hi = centre + (stretch + 25.0f + 0.15f * float(h * h)) / 1200.0f;
            int a = from, b = count;
            while (a < b) {
                const int mid = (a + b) / 2;
                if (list[size_t(mid)].log2hz < lo) a = mid + 1;
                else b = mid;
            }
            from = a;
            float best = 0.0f;
            for (int p = a; p < count && list[size_t(p)].log2hz <= hi; ++p)
                if (list[size_t(p)].res > best) best = list[size_t(p)].res, at[size_t(h)] = p;
            amp[size_t(h)] = best;
        }
    }
    const PeakList& listOf(int m, const std::array<PeakList, 2>& lists) const { return lists[size_t(m + kLow < kSplit ? 0 : 1)]; }
    int countOf(int m, const std::array<int, 2>& counts) const { return counts[size_t(m + kLow < kSplit ? 0 : 1)]; }

    // Salience of key m in the residue (0 if it cannot be a note).
    float salience(int m, std::array<int, kHarm + 1>& at, std::array<float, kHarm + 1>& amp) const {
        harmonics(m, listOf(m, lists_), countOf(m, counts_), at, amp);
        // A real note has its fundamental or its third: a ghost an octave (or a twelfth)
        // under a note only has that note's harmonics. Two harmonics at least.
        const float lowMax = std::max({amp[1], amp[2], amp[3], amp[4]});
        if (lowMax <= 0.0f || std::max(amp[1], amp[3]) < 0.2f * lowMax) return 0.0f;
        // From E2 up a string's fundamental is there (weaker on a piano's low notes, but there):
        // a key without it is the shadow of notes above it.
        if (amp[1] < (m + kLow >= 40 ? 0.1f : 0.03f) * lowMax) return 0.0f;
        int present = 0;
        float s = 0.0f;
        for (int h = 1; h <= kHarm; ++h)
            if (amp[size_t(h)] > 0.0f) ++present, s += weight_[size_t(m)][size_t(h)] * amp[size_t(h)];
        return present >= (m + kLow >= 84 ? 3 : 2) ? s : 0.0f;  // high keys: three (a hammer's noise has stray peaks up there)
    }
    // Takes key m's harmonics out of the residue; returns the RMS it took.
    // In both spectra: a note found in one must not be found again, as a ghost, in the other.
    float cancel(int m, const std::array<int, kHarm + 1>& at, const std::array<float, kHarm + 1>& amp, float neighbour) {
        const int own = m + kLow < kSplit ? 0 : 1, other = 1 - own;
        std::array<int, kHarm + 1> at2{};
        std::array<float, kHarm + 1> amp2{};
        harmonics(m, lists_[size_t(other)], counts_[size_t(other)], at2, amp2);
        cancelIn(lists_[size_t(other)], at2, amp2, neighbour);
        return cancelIn(lists_[size_t(own)], at, amp, neighbour);
    }
    // Its shape: what it took of each harmonic (unit energy), and the gain that goes with it.
    void learnShape(Key& k, float level) {
        float energy = 0.0f;
        for (int h = 1; h <= kHarm; ++h) energy += took_[size_t(h)] * took_[size_t(h)];
        if (energy <= 0.0f) return;
        const float inv = 1.0f / std::sqrt(energy);
        for (int h = 1; h <= kHarm; ++h) k.shape[size_t(h)] = took_[size_t(h)] * inv;
        k.gain = level * 1.4142f;
    }
    float cancelIn(PeakList& list, const std::array<int, kHarm + 1>& at, const std::array<float, kHarm + 1>& amp, float neighbour) {
        float energy = 0.0f;
        took_.fill(0.0f);
        for (int h = 1; h <= kHarm; ++h) {
            const float a = amp[size_t(h)];
            if (a <= 0.0f) continue;
            float cap = a;
            if (h >= 2) {
                // The neighbours (the next ones count half): a missing harmonic does not leave
                // the one beside it whole.
                const auto near = [&](int i) { return i >= 1 && i <= kHarm ? amp[size_t(i)] : 0.0f; };
                const float n = std::max({near(h - 1), near(h + 1), 0.5f * near(h - 2), 0.5f * near(h + 2)});
                if (n > 0.0f) cap = std::min(a, neighbour * n);
            }
            list[size_t(at[size_t(h)])].res = a - cap;
            took_[size_t(h)] = cap;
            energy += cap * cap;
        }
        return std::sqrt(0.5f * energy);
    }
    void learnTuning(int m, const std::array<int, kHarm + 1>& at, const std::array<float, kHarm + 1>& amp) {
        const PeakList& list = listOf(m, lists_);
        for (int h = 1; h <= 10; ++h) {
            if (at[size_t(h)] < 0) continue;
            const float expected = std::log2(440.0f) + float(m + kLow - 69) / 12.0f + log2h_[size_t(h)];
            const float cents = (list[size_t(at[size_t(h)])].log2hz - expected) * 1200.0f;
            if (h <= 3) {
                if (std::abs(cents - tuning_) > 45.0f) continue;
                tuneSum_ += amp[size_t(h)] * cents;
                tuneW_ += amp[size_t(h)];
            } else {  // the stretch of the upper harmonics: B
                const float b = (cents - tuning_) / (865.6f * float(h * h));
                if (b < -0.0005f || b > 0.004f) continue;
                inharmSum_ += amp[size_t(h)] * b;
                inharmW_ += amp[size_t(h)];
            }
        }
    }

    // How much of key m's salience sits on harmonics another note already took (0..1).
    float shared(int m, const std::array<int, kHarm + 1>& at) const {
        const PeakList& list = listOf(m, lists_);
        float all = 0.0f, taken = 0.0f;
        for (int h = 1; h <= kHarm; ++h) {
            if (at[size_t(h)] < 0) continue;
            const Peak& p = list[size_t(at[size_t(h)])];
            const float w = weight_[size_t(m)][size_t(h)] * p.amp;
            all += w;
            if (p.res < 0.9f * p.amp) taken += w;
        }
        return all > 0.0f ? taken / all : 0.0f;
    }
    // A key whose harmonics are mostly another note's (an octave, a twelfth over it) is a note
    // only if what it adds is strong: a ghost of a chord never is.
    bool convincing(int m, const std::array<int, kHarm + 1>& at, float level, float top) const {
        return shared(m, at) < 0.5f || level >= 0.35f * top;
    }

    // During an attack: the notes in what is new.
    void attackSearch() {
        nfound_ = 0;
        for (int r = 0; r < 2; ++r) {
            const auto& now = mag_[size_t(r)];
            const auto& was = before_[size_t(r)];
            auto& d = diff_[size_t(r)];
            for (size_t k = 0; k < now.size(); ++k) d[k] = std::max(0.0f, now[k] - 1.25f * was[k]);
            peaksOf(d, r, lists_[size_t(r)], counts_[size_t(r)]);
        }
        std::array<bool, kKeys> taken{};
        std::array<int, kHarm + 1> at{};
        std::array<float, kHarm + 1> amp{};
        for (int iter = 0; iter < 12 && nfound_ < kMaxStruck; ++iter) {
            int best = -1;
            float bestS = 0.0f;
            for (int m = 0; m < kKeys; ++m) {
                if (taken[size_t(m)]) continue;
                const float s = salience(m, at, amp);
                if (s > bestS) bestS = s, best = m;
            }
            if (best < 0) break;
            taken[size_t(best)] = true;
            salience(best, at, amp);
            const bool alone = convincing(best, at, 0.0f, 0.0f);  // before its own cancellation
            const float level = cancel(best, at, amp, 1.5f);
            if (!alone && level < 0.35f * eventTop_) continue;
            eventTop_ = std::max(eventTop_, level);
            if (level < floor_ * 0.5f || level < range_ * eventTop_) continue;
            if (keys_[size_t(best)].event == event_) continue;  // already struck in this attack
            found_[size_t(nfound_)] = best;
            foundLevel_[size_t(nfound_++)] = level;
        }
        // Whatever the order of the search: a key on a harmonic of a louder key found with it
        // (or sounding) is that key's shadow, unless it is half as loud at least.
        static constexpr int kOver[] = {12, 19, 24, 28, 31, 34, 36};
        for (int i = 0; i < nfound_; ++i) {
            const int m = found_[size_t(i)];
            bool shadow = false;
            for (const int d : kOver) {
                const int n = m - d;
                if (n < 0) break;
                float ln = keys_[size_t(n)].on ? keys_[size_t(n)].level : 0.0f;
                for (int j = 0; j < nfound_; ++j) if (found_[size_t(j)] == n) ln = std::max(ln, foundLevel_[size_t(j)]);
                if (foundLevel_[size_t(i)] < 0.5f * ln) shadow = true;
            }
            if (shadow) { taken[size_t(m)] = false; continue; }  // its count starts again
            Key& k = keys_[size_t(m)];
            const float level = foundLevel_[size_t(i)];
            // Twice in a row: struck.
            if (++k.fresh >= 2) {
                k.attack = true;
                k.event = event_;
                if (++struck_ > kMaxStruck) { k.attack = false; k.event = event_; continue; }  // the loudest are already in
                k.velocity = 0.0f;
                k.age = 0;
                k.missed = 0;
                if (!k.on) k.level = 0.0f;
                k.on = true;
                learnShape(k, level);
            }
        }
        for (int m = 0; m < kKeys; ++m)
            if (!taken[size_t(m)]) keys_[size_t(m)].fresh = 0;
    }

    // The sounding notes: their own level, in the whole spectrum; the end of those gone.
    void sustain() {
        for (int r = 0; r < 2; ++r) peaksOf(mag_[size_t(r)], r, lists_[size_t(r)], counts_[size_t(r)]);
        std::array<int, kHarm + 1> at{};
        std::array<float, kHarm + 1> amp{};
        // Each note's harmonics as they are (shared ones included: a note under another keeps
        // its level). It ends 40 dB under its attack, or when it falls 9 dB within 120 ms (a key
        // let go, a damper, a string stopped), which a decay never does.
        const int recent = std::clamp(int(0.12f * hopsPerSecond_), 2, kHistory - 1);
        // The spectrum shared out between the sounding notes by their shapes (non-negative,
        // multiplicative updates of the gains only): a harmonic two notes share goes to both
        // as their shapes say; a note let go loses its own harmonics, so its gain falls even
        // when another note still covers the shared ones.
        int on = 0;
        for (int m = 0; m < kKeys; ++m) {
            Key& k = keys_[size_t(m)];
            if (!k.on) continue;
            onList_[size_t(on++)] = m;
            harmonics(m, listOf(m, lists_), countOf(m, counts_), at, amp);
            atOf_[size_t(m)] = at;
            ampOf_[size_t(m)] = amp;
            if (amp[1] > 0.0f || amp[2] > 0.0f) learnTuning(m, at, amp);
        }
        for (int it = 0; it < 6; ++it) {
            for (int r = 0; r < 2; ++r) std::fill(model_[size_t(r)].begin(), model_[size_t(r)].begin() + counts_[size_t(r)], 0.0f);
            for (int i = 0; i < on; ++i) {
                const int m = onList_[size_t(i)];
                const Key& k = keys_[size_t(m)];
                auto& model = model_[size_t(m + kLow < kSplit ? 0 : 1)];
                for (int h = 1; h <= kHarm; ++h)
                    if (atOf_[size_t(m)][size_t(h)] >= 0) model[size_t(atOf_[size_t(m)][size_t(h)])] += k.gain * k.shape[size_t(h)];
            }
            for (int i = 0; i < on; ++i) {
                const int m = onList_[size_t(i)];
                Key& k = keys_[size_t(m)];
                const auto& model = model_[size_t(m + kLow < kSplit ? 0 : 1)];
                float num = 0.0f, den = 1.0e-12f;
                for (int h = 1; h <= kHarm; ++h) {
                    const float t = k.shape[size_t(h)];
                    if (t <= 0.0f) continue;
                    const int p = atOf_[size_t(m)][size_t(h)];
                    num += t * (p >= 0 ? ampOf_[size_t(m)][size_t(h)] : 0.0f);
                    den += t * (p >= 0 ? model[size_t(p)] : k.gain * t);
                }
                k.gain *= num / den;
            }
        }
        for (int i = 0; i < on; ++i) {
            const int m = onList_[size_t(i)];
            Key& k = keys_[size_t(m)];
            const float level = k.gain * 0.7071f;
            k.level = level > k.level ? level : k.level + levelCoef_ * (level - k.level);
            ++k.age;
            if (k.age < int(0.06f * hopsPerSecond_)) k.velocity = std::max(k.velocity, k.level);
            k.history[size_t(k.age % kHistory)] = k.level;
            float lately = 0.0f;
            for (int b = 1; b <= std::min(recent, k.age); ++b) lately = std::max(lately, k.history[size_t((k.age - b + kHistory) % kHistory)]);
            // A key on a harmonic of a much louder sounding key, whose harmonics are all that
            // key's, cannot be told from it: it ends (a ghost, or an octave let go).
            bool shadow = false;
            for (int j = 0; j < i && !shadow; ++j) {
                const int n = onList_[size_t(j)];
                const int d = m - n;
                if (d != 12 && d != 19 && d != 24 && d != 28 && d != 31 && d != 36) continue;
                if (k.level < 0.35f * keys_[size_t(n)].level) shadow = true;
            }
            const bool gone = shadow || k.level < std::max(floor_ * 0.5f, 0.01f * k.velocity) ||
                              (k.age > recent && k.level < 0.35f * lately);
            k.missed = gone ? k.missed + 1 : 0;
            if (k.missed >= 2) {
                k.on = false;
                k.age = -int(0.25f * hopsPerSecond_);  // its tail cannot start it again (slow path)
            }
        }
        if (tuneW_ > 0.0f) {
            tuning_ = std::clamp(tuning_ + tuneCoef_ * (tuneSum_ / tuneW_ - tuning_), -50.0f, 50.0f);
            if (inharmW_ > 0.0f) inharm_ = std::clamp(inharm_ + tuneCoef_ * (inharmSum_ / inharmW_ - inharm_), 0.0f, 0.002f);
            inharmSum_ = inharmW_ = 0.0f;
            tuneSum_ = tuneW_ = 0.0f;
        }
    }

    // Without attacks: what the sounding notes leave, held for 50 ms.
    void slowSearch() {
        std::array<bool, kKeys> taken{};
        std::array<int, kHarm + 1> at{};
        std::array<float, kHarm + 1> amp{};
        float loudest = 0.0f;
        // What the sounding notes explain is taken out first, all of it.
        for (int m = 0; m < kKeys; ++m) {
            if (!keys_[size_t(m)].on) continue;
            loudest = std::max(loudest, keys_[size_t(m)].level);
            harmonics(m, listOf(m, lists_), countOf(m, counts_), at, amp);
            cancel(m, at, amp, 1.0e6f);
        }
        float first = 0.0f;
        for (int iter = 0; iter < 6; ++iter) {
            int best = -1;
            float bestS = 0.0f;
            for (int m = 0; m < kKeys; ++m) {
                if (taken[size_t(m)] || keys_[size_t(m)].on) continue;
                const float s = salience(m, at, amp);
                if (s > bestS) bestS = s, best = m;
            }
            if (best < 0) break;
            taken[size_t(best)] = true;
            salience(best, at, amp);
            const bool alone = convincing(best, at, 0.0f, 0.0f);
            const float level = cancel(best, at, amp, 1.5f);
            if (!alone && level < 0.35f * std::max(loudest, first)) continue;
            first = std::max(first, level);
            Key& k = keys_[size_t(best)];
            // Loud enough, and not the tail of a note that just ended (a swell, not a decay).
            if (level < floor_ * 2.0f || level < 0.125f * std::max(loudest, first) || k.age < 0) { k.slow = 0; continue; }
            if (k.slow == 0) k.slowStart = level;
            if (++k.slow >= slowHops_ && level >= 0.9f * k.slowStart) {
                k.on = k.attack = true;
                k.event = -1;
                k.velocity = k.level = level;
                k.age = 0;
                k.missed = 0;
                k.slow = 0;
                learnShape(k, level);
            }
        }
        for (int m = 0; m < kKeys; ++m)
            if (!taken[size_t(m)]) keys_[size_t(m)].slow = 0;
    }

    std::array<float, kHarm + 1> took_{};
    std::array<int, 24> found_{};
    std::array<float, 24> foundLevel_{};
    int nfound_ = 0;
    std::array<int, kKeys> onList_{};
    std::array<std::array<int, kHarm + 1>, kKeys> atOf_{};
    std::array<std::array<float, kHarm + 1>, kKeys> ampOf_{};
    std::array<std::array<float, kMaxPeaks>, 2> model_{};
    float sampleRate_ = 48000.0f, hopsPerSecond_ = 187.5f;
    int hop_ = 256, write_ = 0;
    std::array<int, 2> sizes_{4096, 2048}, counts_{0, 0};
    std::array<RealFft, 2> fft_;
    std::array<std::vector<float>, 2> window_, mag_, prev1_, prev2_, before_, diff_;
    std::array<std::vector<Complex>, 2> spectrum_;
    std::array<float, 2> windowGain_{1.0f, 1.0f};
    std::vector<float> ring_, frame_, scratch_;
    std::array<PeakList, 2> lists_{};
    std::array<std::array<float, kHarm + 1>, kKeys> weight_{};
    const std::array<float, kHarm + 1> log2h_ = [] {
        std::array<float, kHarm + 1> v{};
        for (int h = 1; h <= kHarm; ++h) v[size_t(h)] = std::log2(float(h));
        return v;
    }();
    std::array<Key, kKeys> keys_{};
    float floor_ = 0.001f, range_ = 0.06f;
    float levelCoef_ = 0.1f, tuneCoef_ = 0.01f, tuning_ = 0.0f, tuneSum_ = 0.0f, tuneW_ = 0.0f;
    float fluxCoef_ = 0.03f, fluxMean_ = 0.0f, lastFlux_ = 0.0f, eventTop_ = 0.0f;
    int struck_ = 0;
    float inharm_ = 0.0003f, inharmSum_ = 0.0f, inharmW_ = 0.0f;  // the strings' stiffness (B), learnt
    int sinceOnset_ = 1 << 20, holdoff_ = 6, slowHops_ = 9, event_ = 0;
};

}  // namespace nodal
