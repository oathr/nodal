#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "common.h"

namespace nodal {

// DELAY: a stereo delay on the synth (up to 2 s). The time glides when it moves (like tape,
// no zipper); FEEDBACK goes through a soft saturation and a low-pass (TONE), so repeats
// darken and never run away. PING-PONG crosses the repeats from side to side.
class StereoDelay {
public:
    void prepare(float sampleRate) {
        sampleRate_ = sampleRate;
        size_ = 1;
        while (size_ < int(2.1f * sampleRate)) size_ <<= 1;
        for (auto& b : buf_) b.assign(size_t(size_), 0.0f);
        timeCoef_ = smoothingCoef(0.08f, sampleRate);
        reset();
    }
    void reset() {
        for (auto& b : buf_) std::fill(b.begin(), b.end(), 0.0f);
        write_ = 0;
        lp_[0] = lp_[1] = 0.0f;
        timeNow_ = -1.0f;
        quiet_ = 0;
    }
    // seconds, 0..0.95, ping-pong, tone 0 (dark) .. 1 (open)
    void set(float seconds, float feedback, bool pingPong, float tone) {
        target_ = std::clamp(seconds * sampleRate_, 1.0f, float(size_ - 4));
        if (timeNow_ < 0.0f) timeNow_ = target_;
        feedback_ = std::clamp(feedback, 0.0f, 0.95f);
        pingPong_ = pingPong;
        const float hz = 800.0f * std::pow(20.0f, std::clamp(tone, 0.0f, 1.0f));  // 800 Hz .. 16 kHz
        damp_ = 1.0f - std::exp(-kTwoPi * std::min(hz, 0.45f * sampleRate_) / sampleRate_);
    }
    // Adds the repeats to (l, r): returns them.
    void process(float inL, float inR, float& outL, float& outR) {
        timeNow_ += timeCoef_ * (target_ - timeNow_);
        float read = float(write_) - timeNow_;
        if (read < 0.0f) read += float(size_);
        const int i = int(read);
        const float f = read - float(i);
        const int j = (i + 1) & (size_ - 1);
        const float dl = buf_[0][size_t(i)] + f * (buf_[0][size_t(j)] - buf_[0][size_t(i)]);
        const float dr = buf_[1][size_t(i)] + f * (buf_[1][size_t(j)] - buf_[1][size_t(i)]);
        lp_[0] += damp_ * (dl - lp_[0]);
        lp_[1] += damp_ * (dr - lp_[1]);
        const float fl = std::tanh(feedback_ * lp_[0]), fr = std::tanh(feedback_ * lp_[1]);
        if (pingPong_) {  // the input enters on the left, every repeat changes side
            buf_[0][size_t(write_)] = 0.5f * (inL + inR) + fr;
            buf_[1][size_t(write_)] = fl;
        } else {
            buf_[0][size_t(write_)] = inL + fl;
            buf_[1][size_t(write_)] = inR + fr;
        }
        write_ = (write_ + 1) & (size_ - 1);
        outL = dl;
        outR = dr;
        quiet_ = (std::abs(dl) + std::abs(dr) + std::abs(inL) + std::abs(inR) < 1.0e-6f) ? quiet_ + 1 : 0;
    }
    // Silent for longer than the whole buffer: nothing left to play.
    bool idle() const { return quiet_ > size_; }

private:
    float sampleRate_ = 48000.0f, target_ = 1000.0f, timeNow_ = -1.0f, timeCoef_ = 0.001f, feedback_ = 0.0f, damp_ = 0.5f;
    bool pingPong_ = false;
    std::array<std::vector<float>, 2> buf_;
    std::array<float, 2> lp_{};
    int size_ = 1, write_ = 0, quiet_ = 0;
};

// REVERB: a feedback delay network of eight lines mixed by a Hadamard matrix (every line
// feeds every other one, energy preserved), after a pre-delay and four all-pass diffusers
// (so an attack becomes a wash at once). DECAY is the time to fall 60 dB, the same for every
// line whatever its length; DAMP darkens the tail as it falls; SIZE scales the lines (a room
// to a hall). The two outputs take alternate lines: a wide, uncorrelated stereo.
class Reverb {
public:
    void prepare(float sampleRate) {
        sampleRate_ = sampleRate;
        const float scale = sampleRate / 48000.0f;
        lineMax_ = 1;
        while (lineMax_ < int(kLengths[7] * 2.05f * scale) + 8) lineMax_ <<= 1;
        for (auto& l : lines_) l.assign(size_t(lineMax_), 0.0f);
        preMax_ = 1;
        while (preMax_ < int(0.21f * sampleRate) + 4) preMax_ <<= 1;
        pre_.assign(size_t(preMax_), 0.0f);
        for (int d = 0; d < 4; ++d) {
            diffLen_[size_t(d)] = std::max(1, int(kDiffusers[d] * scale));
            diff_[size_t(d)].assign(size_t(diffLen_[size_t(d)]), 0.0f);
        }
        reset();
    }
    void reset() {
        for (auto& l : lines_) std::fill(l.begin(), l.end(), 0.0f);
        std::fill(pre_.begin(), pre_.end(), 0.0f);
        for (auto& d : diff_) std::fill(d.begin(), d.end(), 0.0f);
        diffPos_.fill(0);
        lp_.fill(0.0f);
        write_ = preWrite_ = 0;
        quiet_ = 0;
    }
    // size 0..1 (0.5x .. 2x the lines), decay seconds (to -60 dB), damp 0..1, pre-delay seconds
    void set(float size, float decayS, float damp, float preS) {
        const float scale = sampleRate_ / 48000.0f * (0.5f + 1.5f * std::clamp(size, 0.0f, 1.0f));
        for (int i = 0; i < 8; ++i) {
            len_[size_t(i)] = std::clamp(int(kLengths[i] * scale), 16, lineMax_ - 2);
            // -60 dB after decayS: each trip through a line of n samples loses 60 n / (decay sr) dB.
            gain_[size_t(i)] = std::pow(10.0f, -3.0f * float(len_[size_t(i)]) / (std::max(0.1f, decayS) * sampleRate_));
        }
        const float hz = 18000.0f * std::pow(0.06f, std::clamp(damp, 0.0f, 1.0f));  // 18 kHz .. ~1 kHz
        dampCoef_ = 1.0f - std::exp(-kTwoPi * std::min(hz, 0.45f * sampleRate_) / sampleRate_);
        preLen_ = std::clamp(int(preS * sampleRate_), 0, preMax_ - 2);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        // Pre-delay, then four series all-passes on the mono input.
        pre_[size_t(preWrite_)] = 0.5f * (inL + inR);
        int rp = preWrite_ - preLen_;
        if (rp < 0) rp += preMax_;
        float x = pre_[size_t(rp)];
        preWrite_ = (preWrite_ + 1) & (preMax_ - 1);
        for (int d = 0; d < 4; ++d) {
            auto& buf = diff_[size_t(d)];
            int& p = diffPos_[size_t(d)];
            const float delayed = buf[size_t(p)];
            const float v = x + 0.6f * delayed;
            buf[size_t(p)] = v;
            x = delayed - 0.6f * v;
            if (++p == diffLen_[size_t(d)]) p = 0;
        }
        // The lines' outputs, damped.
        std::array<float, 8> y{};
        for (int i = 0; i < 8; ++i) {
            int r = write_ - len_[size_t(i)];
            if (r < 0) r += lineMax_;
            lp_[size_t(i)] += dampCoef_ * (lines_[size_t(i)][size_t(r)] - lp_[size_t(i)]);
            y[size_t(i)] = lp_[size_t(i)] * gain_[size_t(i)];
        }
        outL = 0.5f * (y[0] + y[2] + y[4] + y[6]);
        outR = 0.5f * (y[1] + y[3] + y[5] + y[7]);
        // Hadamard 8 (fast, normalised): every line feeds every line.
        for (int h = 1; h < 8; h <<= 1)
            for (int i = 0; i < 8; i += 2 * h)
                for (int j = i; j < i + h; ++j) {
                    const float a = y[size_t(j)], b = y[size_t(j + h)];
                    y[size_t(j)] = a + b;
                    y[size_t(j + h)] = a - b;
                }
        static constexpr float kNorm = 0.35355339f;  // 1 / sqrt(8)
        for (int i = 0; i < 8; ++i) lines_[size_t(i)][size_t(write_)] = y[size_t(i)] * kNorm + ((i & 1) ? -x : x);
        write_ = (write_ + 1) & (lineMax_ - 1);
        quiet_ = (std::abs(outL) + std::abs(outR) + std::abs(inL) + std::abs(inR) < 1.0e-6f) ? quiet_ + 1 : 0;
    }
    bool idle() const { return quiet_ > int(0.5f * sampleRate_); }

private:
    static constexpr float kLengths[8] = {1123, 1361, 1597, 1873, 2111, 2371, 2633, 2903};  // at 48 kHz, mutually prime
    static constexpr float kDiffusers[4] = {142, 107, 379, 277};
    float sampleRate_ = 48000.0f, dampCoef_ = 0.5f;
    std::array<std::vector<float>, 8> lines_;
    std::array<int, 8> len_{};
    std::array<float, 8> gain_{}, lp_{};
    std::array<std::vector<float>, 4> diff_;
    std::array<int, 4> diffLen_{}, diffPos_{};
    std::vector<float> pre_;
    int lineMax_ = 1, preMax_ = 1, write_ = 0, preWrite_ = 0, preLen_ = 0, quiet_ = 0;
};

// ADSR: an S-shaped attack (smoothstep: no corner where it starts or ends, so a short attack
// does not click), exponential decay and release (as a synth's), per sample.
struct Adsr {
    enum Stage { Idle = 0, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float value = 0.0f;
    float attackStep = 1.0f, decayCoef = 0.0f, releaseCoef = 0.0f, sustain = 1.0f;
    float from = 0.0f, progress = 0.0f, progressStep = 1.0f;  // the attack: from where it started, how far

    void set(float attackS, float decayS, float sustainLevel, float releaseS, float sampleRate) {
        attackStep = 1.0f / std::max(1.0f, attackS * sampleRate);
        decayCoef = 1.0f - std::exp(-6.9f / std::max(1.0f, decayS * sampleRate));      // -60 dB in decayS
        releaseCoef = 1.0f - std::exp(-6.9f / std::max(1.0f, releaseS * sampleRate));
        sustain = std::clamp(sustainLevel, 0.0f, 1.0f);
    }
    void start() {  // from where it is (0 for a fresh note), at the same speed as from 0
        stage = Attack;
        from = std::clamp(value, 0.0f, 1.0f);
        progress = 0.0f;
        progressStep = attackStep / std::max(1.0e-3f, 1.0f - from);
    }
    void release() { if (stage != Idle) stage = Release; }
    bool active() const { return stage != Idle; }
    float next() {
        switch (stage) {
            case Idle: value = 0.0f; break;
            case Attack:
                progress += progressStep;
                if (progress >= 1.0f) value = 1.0f, stage = Decay;
                else value = from + (1.0f - from) * progress * progress * (3.0f - 2.0f * progress);
                break;
            case Decay:
                value += decayCoef * (sustain - value);
                if (std::abs(value - sustain) < 1.0e-4f) value = sustain, stage = Sustain;
                break;
            case Sustain: value = sustain; break;
            case Release:
                value -= releaseCoef * value;
                if (value < 1.0e-5f) value = 0.0f, stage = Idle;
                break;
        }
        return value;
    }
};

}  // namespace nodal
