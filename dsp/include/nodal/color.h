#pragma once

// COLOR's noises, made sample by sample (the spectral AIR and WHISPER stay in the engine).
//
//  FLUTE   a jet's turbulence, as in a real flute: broadband noise pulsing with each period of
//          the note (the jet flaps across the edge), ringing in the bore (a comb resonator on
//          the note), slow turbulence in its level, and a chiff at each attack.
//  WHITE / PINK / BROWN   the three classic noises (pink: Kellet's 7-pole filter, within 0.05 dB
//          of -3 dB / octave over the audio band; brown: -6 dB / octave, its sub-audio drift taken out).
//  TAPE    hiss: pink and white, lifted around 5 kHz, closed above 15 kHz, its level breathing
//          slowly (+-1 dB).
//  VINYL   surface noise, rumble, crackles (a few a second, sizes in a power law, each a short
//          ringing click) and pops.
//  HUM     mains hum, 50 Hz and its harmonics (the odd ones stronger: a transformer's buzz),
//          drifting a little, a breath of hiss under it.
//  RADIO   band-passed static (400 Hz - 3 kHz), fading slowly, bursts of crackle, a faint whistle.
//  DUST    sparse soft ticks (velvet noise, ~40 a second).
//  INPUT   the input's own noise: what is not its note (comb notches on its harmonics, both
//          sides of each sample: zero-phase), so breath, consonants, bow and pick noise.
//          ATTACKS keeps only its attacks; AIR the residual above 3 kHz; RESO the residual
//          ringing on the synth's note (the input's noise sings the synth's pitch).
//
// Every noise comes out at about the same RMS (0.7: a sine's), so TONE, FOLLOW and the amount
// act alike on all of them. Two channels, WIDTH from one (mono) to two independent ones.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "common.h"

namespace nodal {

enum class ColorMode {
    Flute = 0, Air, Whisper, Input, White, Pink, Brown, Tape, Vinyl, Hum, Radio, Dust, InputAttacks, InputAir, InputReso, Count
};

class ColorNoise {
public:
    static bool spectral(int mode) { return mode == int(ColorMode::Air) || mode == int(ColorMode::Whisper); }
    static bool fromInput(int mode) {
        return mode == int(ColorMode::Input) || mode == int(ColorMode::InputAttacks) || mode == int(ColorMode::InputAir) ||
               mode == int(ColorMode::InputReso);
    }
    // The noises that stand on their own (no note needed): a bed when FOLLOW is down.
    static bool analog(int mode) { return mode >= int(ColorMode::White) && mode <= int(ColorMode::Dust); }

    void prepare(float sampleRate) {
        sr_ = sampleRate;
        static constexpr float kHz[] = {3000.0f, 250.0f, 3500.0f, 5500.0f, 120.0f, 5000.0f, 11000.0f, 14000.0f, 6000.0f, 40.0f, 700.0f, 400.0f};
        static constexpr float kSeconds[] = {0.06f, 0.015f, 0.3f, 0.002f, 0.5f, 1.0f, 0.012f, 0.003f, 0.08f, 0.04f};
        for (size_t i = 0; i < hz_.size(); ++i) hz_[i] = 1.0f - std::exp(-kTwoPi * std::min(kHz[i], 0.45f * sampleRate) / sampleRate);
        for (size_t i = 0; i < tc_.size(); ++i) tc_[i] = std::exp(-1.0f / (kSeconds[i] * sampleRate));
        toneG_ = 1.0f - std::exp(-kTwoPi * 1500.0f / sampleRate);
        riseFor_ = -1.0f;
        // HUM's cycle: 50 Hz and 7 harmonics (the odd ones louder: a transformer's buzz).
        static constexpr float kH[8] = {1.0f, 0.35f, 0.55f, 0.2f, 0.32f, 0.12f, 0.2f, 0.08f};
        for (int i = 0; i <= kHumSize; ++i) {
            const float p = float(i) / float(kHumSize);
            float h = 0.0f;
            for (int k = 0; k < 8; ++k) h += kH[k] * std::sin(kTwoPi * float(k + 1) * p + 0.4f * float(k));
            hum_[size_t(i)] = h * 0.62f;
        }
        // The longest comb period: 20 Hz.
        combSize_ = 1;
        while (combSize_ < int(sampleRate / 20.0f) + 8) combSize_ <<= 1;
        for (auto& c : comb_) c.assign(size_t(combSize_), 0.0f);
        reset();
    }
    void reset() {
        for (auto& c : comb_) std::fill(c.begin(), c.end(), 0.0f);
        combWrite_ = 0;
        for (auto& ch : ch_) ch = Channel{};
        chiff_ = 0.0f;
        wobble_ = wobbleTarget_ = 0.0f;
        wobbleCount_ = 0;
        humPhase_ = 0.0;
        fade_ = 1.0f;
        fadeTarget_ = 1.0f;
        whistlePhase_ = 0.0;
        whistleHz_ = 2500.0f;
        attackFast_ = attackSlow_ = attackGate_ = attackNow_ = 0.0f;
        toneLow_[0] = toneLow_[1] = 0.0f;
    }

    // An attack (the engine's detector): FLUTE's chiff, INPUT ATTACKS opens.
    void attack() { chiff_ = 1.0f, attackGate_ = 1.0f; }

    struct In {
        int mode = 0;
        float notePhase = 0.0f;  // the synth's oscillator phase (0..1), FLUTE's pulsing
        float noteHz = 220.0f;   // the synth's note, FLUTE's and RESO's resonance
        float residualL = 0.0f, residualR = 0.0f;  // INPUT: the input without its note (the engine's)
        float inputL = 0.0f, inputR = 0.0f;        // INPUT ATTACKS: the input itself
        float tone = 0.0f;       // -1 .. 1
        float width = 1.0f;      // 0 .. 1
        float smoothS = 0.0f;    // SMOOTH (s): INPUT ATTACKS opens over 1 ms + a tenth of it
    };

    // One stereo sample of the noise.
    void next(const In& in, float& outL, float& outR) {
        float a = 0.0f, b = 0.0f;
        switch (ColorMode(in.mode)) {
            case ColorMode::Flute: flute(in, a, b); break;
            case ColorMode::White: a = gauss(ch_[0]) * 0.7071f, b = gauss(ch_[1]) * 0.7071f; break;
            case ColorMode::Pink: a = pink(ch_[0]), b = pink(ch_[1]); break;
            case ColorMode::Brown: a = brown(ch_[0]), b = brown(ch_[1]); break;
            case ColorMode::Tape: tape(a, b); break;
            case ColorMode::Vinyl: a = vinyl(ch_[0], 0), b = vinyl(ch_[1], 1); break;
            case ColorMode::Hum: hum(a, b); break;
            case ColorMode::Radio: radio(a, b); break;
            case ColorMode::Dust: a = dust(ch_[0]), b = dust(ch_[1]); break;
            case ColorMode::Input: a = in.residualL * 1.4f, b = in.residualR * 1.4f; break;
            case ColorMode::InputAttacks: inputAttacks(in, a, b); break;
            case ColorMode::InputAir:
                a = 2.4f * highpass(ch_[0].air, in.residualL, hz_[0]);
                b = 2.4f * highpass(ch_[1].air, in.residualR, hz_[0]);
                break;
            case ColorMode::InputReso: reso(in, 0.5f * (in.residualL + in.residualR) * 1.4f, a, b); break;
            default: break;
        }
        // TONE: a tilt about 1.5 kHz (+-12 dB at the ends), the level kept.
        if (std::abs(in.tone) > 0.01f) {
            const float g = toneG_;
            const float lo = 1.0f - 0.75f * in.tone, hi = 1.0f + 0.75f * in.tone, norm = 1.0f / std::sqrt(0.5f * (lo * lo + hi * hi));
            toneLow_[0] += g * (a - toneLow_[0]);
            toneLow_[1] += g * (b - toneLow_[1]);
            a = (lo * toneLow_[0] + hi * (a - toneLow_[0])) * norm;
            b = (lo * toneLow_[1] + hi * (b - toneLow_[1])) * norm;
        }
        // WIDTH: two independent channels turned towards one (equal power).
        if (in.width != widthNow_) {  // correlated channels: the sum grows, the level kept
            widthNow_ = in.width;
            const float th = (1.0f - std::clamp(in.width, 0.0f, 1.0f)) * 0.25f * kPi;
            const float k = 1.0f / std::sqrt(1.0f + 2.0f * std::cos(th) * std::sin(th));
            widthC_ = std::cos(th) * k, widthS_ = std::sin(th) * k;
        }
        outL = widthC_ * a + widthS_ * b;
        outR = widthS_ * a + widthC_ * b;
    }

private:
    struct Channel {
        uint32_t rng = 0x9E3779B9u;
        float p[7] = {};          // pink
        float brown = 0.0f, brownDc = 0.0f;
        float lp1 = 0.0f, lp2 = 0.0f, hp = 0.0f, hpIn = 0.0f;  // band shaping
        float bp1 = 0.0f, bp2 = 0.0f;
        float crackle = 0.0f, crackleDecay = 0.0f, crackleRing = 0.0f, crackleRing2 = 0.0f, crackleCos = 0.0f;
        float pop = 0.0f, popLp = 0.0f;
        float surfaceLp = 0.0f, rumble = 0.0f;
        float dust = 0.0f;
        float burst = 0.0f;
        float air = 0.0f;
        float fluteLp1 = 0.0f, fluteLp2 = 0.0f, fluteHp = 0.0f, fluteHpIn = 0.0f, turbulence = 0.0f, turbulenceTarget = 0.0f;
        int turbulenceCount = 0;
    };

    float uniform(Channel& c) {  // -1 .. 1
        c.rng ^= c.rng << 13;
        c.rng ^= c.rng >> 17;
        c.rng ^= c.rng << 5;
        return float(int32_t(c.rng)) * (1.0f / 2147483648.0f);
    }
    float gauss(Channel& c) {  // four uniforms: near Gaussian, RMS 1
        return (uniform(c) + uniform(c) + uniform(c) + uniform(c)) * 0.8660254f;
    }
    float pink(Channel& c) {
        const float w = gauss(c);
        c.p[0] = 0.99886f * c.p[0] + w * 0.0555179f;
        c.p[1] = 0.99332f * c.p[1] + w * 0.0750759f;
        c.p[2] = 0.96900f * c.p[2] + w * 0.1538520f;
        c.p[3] = 0.86650f * c.p[3] + w * 0.3104856f;
        c.p[4] = 0.55000f * c.p[4] + w * 0.5329522f;
        c.p[5] = -0.7616f * c.p[5] - w * 0.0168980f;
        const float out = c.p[0] + c.p[1] + c.p[2] + c.p[3] + c.p[4] + c.p[5] + c.p[6] + w * 0.5362f;
        c.p[6] = w * 0.115926f;
        return out * 0.2f;
    }
    float brown(Channel& c) {
        c.brown = 0.997f * c.brown + 0.06f * gauss(c);
        c.brownDc += 0.0005f * (c.brown - c.brownDc);  // the drift under ~4 Hz out
        return (c.brown - c.brownDc) * 0.42f;
    }
    // g: the one-pole's coefficient for its corner (hz_, worked out in prepare).
    static float onePole(float& state, float x, float g) {
        state += g * (x - state);
        return state;
    }
    static float highpass(float& state, float x, float g) { return x - onePole(state, x, g); }

    void flute(const In& in, float& a, float& b) {
        // The jet: noise in 250 Hz .. 4 kHz (a flute's breath is soft, not hissy), pulsing with the note.
        const float pulse = 0.55f + 0.45f * std::cos(kTwoPi * in.notePhase);
        float n[2];
        for (int k = 0; k < 2; ++k) {
            Channel& c = ch_[size_t(k)];
            float x = gauss(c);
            x = highpass(c.fluteHp, x, hz_[1]);
            x = onePole(c.fluteLp1, x, hz_[2]);
            x = onePole(c.fluteLp2, x, hz_[3]);
            // Slow turbulence: a new target every 30 ms, followed over 60 ms (+-2.5 dB).
            if (--c.turbulenceCount <= 0) c.turbulenceCount = int(0.03f * sr_), c.turbulenceTarget = 0.3f * uniform(c);
            c.turbulence += (1.0f - tc_[0]) * (c.turbulenceTarget - c.turbulence);
            n[k] = x * (1.0f + c.turbulence);
        }
        // The chiff: the first 40 ms of a note, brighter and louder, not pulsing.
        const float chiff = chiff_;
        chiff_ *= tc_[1];
        const float jetL = n[0] * pulse, jetR = n[1] * pulse;
        // The bore: the jet's noise ringing on the note.
        float ringL, ringR;
        resonate(0.5f * (jetL + jetR), in.noteHz, 0.9f, ringL, ringR);
        a = 4.5f * (0.5f * jetL + 0.8f * ringL + 1.07f * chiff * n[0]);
        b = 4.5f * (0.5f * jetR + 0.8f * ringR + 1.07f * chiff * n[1]);
    }

    // A comb resonator on hz (feedback fb, damped above ~5 kHz), two taps for the two channels.
    void resonate(float x, float hz, float fb, float& l, float& r) {
        const float period = std::clamp(sr_ / std::max(20.0f, hz), 2.0f, float(combSize_ - 4));
        auto& line = comb_[0];
        const auto at = [&](float delay) {
            float p = float(combWrite_) - delay;
            while (p < 0.0f) p += float(combSize_);
            const int i = int(p);
            const float t = p - float(i);
            const float y0 = line[size_t((i - 1) & (combSize_ - 1))], y1 = line[size_t(i & (combSize_ - 1))],
                        y2 = line[size_t((i + 1) & (combSize_ - 1))], y3 = line[size_t((i + 2) & (combSize_ - 1))];
            return hermite(y0, y1, y2, y3, t);
        };
        const float back = at(period);
        combDamp_ += 0.5f * (back - combDamp_);  // the loop's damping: a gentle low-pass
        const float y = x + fb * combDamp_;
        line[size_t(combWrite_)] = y;
        // The right channel reads the ring a quarter period later: wider, still on the note.
        const float yr = at(0.25f * period);
        combWrite_ = (combWrite_ + 1) & (combSize_ - 1);
        const float norm = std::sqrt(1.0f - fb * fb);
        l = y * norm;
        r = yr * norm;
    }

    void tape(float& a, float& b) {
        // The level breathes: a new target every 0.4 s (+-1 dB).
        if (--wobbleCount_ <= 0) wobbleCount_ = int(0.4f * sr_), wobbleTarget_ = 0.11f * uniform(ch_[0]);
        wobble_ += (1.0f - tc_[2]) * (wobbleTarget_ - wobble_);
        float n[2];
        for (int k = 0; k < 2; ++k) {
            Channel& c = ch_[size_t(k)];
            float x = 0.6f * pink(c) + 0.55f * gauss(c);
            x = highpass(c.hp, x, hz_[4]);
            const float low = onePole(c.bp1, x, hz_[5]);
            x = x + 0.4f * (x - low);  // +3 dB above 5 kHz
            x = onePole(c.lp1, x, hz_[6]);
            x = onePole(c.lp2, x, hz_[7]);
            n[k] = x * 1.0f * (1.0f + wobble_);
        }
        a = n[0], b = n[1];
    }

    float vinyl(Channel& c, int side) {
        // Surface: soft pink under 6 kHz, and a rumble under 40 Hz.
        float x = 0.3f * onePole(c.surfaceLp, pink(c), hz_[8]);
        x += 0.35f * onePole(c.rumble, brown(c), hz_[9]);
        // Crackles: ~6 a second, |gauss|^3 sizes, each a click ringing 0.3 - 1.5 ms at 2 - 6 kHz.
        if (uniform(c) > 1.0f - 2.0f * 6.0f / sr_) {
            const float g = gauss(c);
            const float hz = 2000.0f + 2000.0f * (1.0f + uniform(c));
            c.crackleCos = 2.0f * std::cos(kTwoPi * hz / sr_);
            c.crackleDecay = std::exp(-1.0f / ((0.3f + 0.6f * (1.0f + uniform(c))) * 0.001f * sr_));
            c.crackleRing = 0.0f;
            c.crackleRing2 = 0.0f;
            c.crackle = 0.9f * g * g * std::abs(g) * (side == 0 ? 1.0f : 0.8f);
        }
        // A two-pole ring (r^2 decay) started by the crackle's impulse.
        const float y = c.crackle + c.crackleDecay * (c.crackleCos * c.crackleRing - c.crackleDecay * c.crackleRing2);
        c.crackle = 0.0f;
        c.crackleRing2 = c.crackleRing;
        c.crackleRing = y;
        x += 0.25f * y;
        // Pops: one every two seconds, low and round.
        if (uniform(c) > 1.0f - 2.0f * 0.5f / sr_) c.pop = 1.2f * (0.5f + 0.5f * std::abs(uniform(c))) * (uniform(c) > 0.0f ? 1.0f : -1.0f);
        x += onePole(c.popLp, c.pop, hz_[10]) * 1.5f;
        c.pop *= tc_[3];
        return x * 1.6f;
    }

    void hum(float& a, float& b) {
        humPhase_ += 50.0 / double(sr_);
        humPhase_ -= std::floor(humPhase_);
        if (--wobbleCount_ <= 0) wobbleCount_ = int(0.7f * sr_), wobbleTarget_ = 0.15f * uniform(ch_[0]);
        wobble_ += (1.0f - tc_[4]) * (wobbleTarget_ - wobble_);
        const float p = float(humPhase_) * float(kHumSize);
        const int i = std::min(int(p), kHumSize - 1);
        const float h = (hum_[size_t(i)] + (p - float(i)) * (hum_[size_t(i + 1)] - hum_[size_t(i)])) * (1.0f + wobble_);
        const float hissL = 0.08f * pink(ch_[0]), hissR = 0.08f * pink(ch_[1]);
        a = h + hissL;
        b = h + hissR;
    }

    void radio(float& a, float& b) {
        // Fading: a new depth every 1.5 s, followed over a second (0.35 .. 1).
        if (--wobbleCount_ <= 0) wobbleCount_ = int(1.5f * sr_), fadeTarget_ = 0.675f + 0.325f * uniform(ch_[0]);
        fade_ += (1.0f - tc_[5]) * (fadeTarget_ - fade_);
        // The whistle: a faint tone drifting between 1.8 and 3.5 kHz.
        whistleHz_ = std::clamp(whistleHz_ + 0.02f * uniform(ch_[1]), 1800.0f, 3500.0f);
        whistlePhase_ += double(whistleHz_ / sr_);
        whistlePhase_ -= std::floor(whistlePhase_);
        const float whistle = 0.03f * std::sin(kTwoPi * float(whistlePhase_));
        float n[2];
        for (int k = 0; k < 2; ++k) {
            Channel& c = ch_[size_t(k)];
            float x = gauss(c);
            // Bursts of crackle: ~3 a second, 5 - 30 ms of louder, rougher static.
            if (uniform(c) > 1.0f - 2.0f * 3.0f / sr_) c.burst = 1.0f + std::abs(uniform(c));
            x *= 1.0f + 2.5f * c.burst * (uniform(c) > 0.6f ? 1.0f : 0.2f);
            c.burst *= tc_[6];
            x = highpass(c.hp, x, hz_[11]);
            x = highpass(c.hpIn, x, hz_[11]);
            x = onePole(c.lp1, x, hz_[0]);
            x = onePole(c.lp2, x, hz_[0]);
            n[k] = (x * 1.5f + whistle) * fade_;
        }
        a = n[0], b = n[1];
    }

    float dust(Channel& c) {
        // ~40 ticks a second, random sign and size, softened.
        float x = 0.0f;
        if (uniform(c) > 1.0f - 2.0f * 40.0f / sr_) x = uniform(c) * 14.0f;
        return onePole(c.dust, x, hz_[8]) * 1.7f;
    }

    void inputAttacks(const In& in, float& a, float& b) {
        // The power over 3 ms against over 80 ms: past +4 dB the gate opens (fully at +9 dB), and
        // closes over 40 ms: the whole transient comes through, a held note does not.
        const float p = 0.5f * (in.inputL * in.inputL + in.inputR * in.inputR);
        attackFast_ += (1.0f - tc_[7]) * (p - attackFast_);
        attackSlow_ += (1.0f - tc_[8]) * (p - attackSlow_);
        const float ratio = attackFast_ / (attackSlow_ + 1.0e-9f);
        const float open = std::clamp((ratio - 2.5f) / 5.5f, 0.0f, 1.0f);
        attackGate_ = std::max(open, attackGate_ * tc_[9]);
        // It opens over a millisecond: a gate that jumps open mid-wave clicks.
        if (in.smoothS != riseFor_) riseFor_ = in.smoothS, riseG_ = 1.0f - std::exp(-1.0f / ((0.001f + 0.1f * in.smoothS) * sr_));
        attackNow_ += (attackGate_ > attackNow_ ? riseG_ : 1.0f) * (attackGate_ - attackNow_);
        a = in.inputL * attackNow_ * 0.7f;
        b = in.inputR * attackNow_ * 0.7f;
    }

    void reso(const In& in, float x, float& a, float& b) {
        float l, r;
        resonate(x, in.noteHz, 0.94f, l, r);
        a = l * 1.2f;
        b = r * 1.2f;
    }

    float sr_ = 48000.0f;
    std::array<float, 12> hz_{};  // one-pole coefficients
    std::array<float, 10> tc_{};  // per-sample decays
    std::array<Channel, 2> ch_{Channel{0x9E3779B9u}, Channel{0x7F4A7C15u}};
    std::array<std::vector<float>, 1> comb_;
    int combSize_ = 4096, combWrite_ = 0;
    float combDamp_ = 0.0f;
    float chiff_ = 0.0f;
    float wobble_ = 0.0f, wobbleTarget_ = 0.0f;
    int wobbleCount_ = 0;
    double humPhase_ = 0.0, whistlePhase_ = 0.0;
    float fade_ = 1.0f, fadeTarget_ = 1.0f, whistleHz_ = 2500.0f;
    float attackFast_ = 0.0f, attackSlow_ = 0.0f, attackGate_ = 0.0f, attackNow_ = 0.0f, riseG_ = 0.02f, riseFor_ = -1.0f;
    float toneLow_[2] = {0.0f, 0.0f};
    float toneG_ = 0.18f, widthNow_ = -1.0f, widthC_ = 1.0f, widthS_ = 0.0f;
    static constexpr int kHumSize = 2048;
    std::array<float, kHumSize + 1> hum_{};
};

}  // namespace nodal
