#pragma once
// LOCK and the DICE.
// LOCK: groups of controls a preset (or the dice) leaves as they are: the set-up of a session
// (levels, latency, the key, the input) stays while the presets are browsed.
// DICE: a new sound from the sound-design controls, each drawn in a range where it stays
// musical (most effects off more often than on, filters in the audible band, slow MODs).
// The playing controls (GATE, SENSITIVITY, STEADY, the latency, the mode...) are left alone.

#include "Params.h"

#include <cmath>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace nodal::dice {

struct LockGroup {
    const char* key;
    const char* label;
    std::vector<std::string> ids;
};

inline const std::vector<LockGroup>& lockGroups() {
    static const std::vector<LockGroup> groups = {
        {"mix", "MIX", {"mix"}},
        {"output", "OUTPUT", {"output"}},
        {"latency", "LATENCY (LIVE / ALIGNED)", {"latency"}},
        {"mode", "MONO / POLY", {"mode"}},
        {"transpose", "TRANSPOSE", {"transpose"}},
        {"fine", "FINE", {"fine"}},
        {"range", "RANGE", {"range_low", "range_high"}},
        {"scale", "QUANTIZE + KEY", {"quantize", "key"}},
        {"tune", "TUNE", {"tune"}},
        {"input", "INPUT GAIN", {"input_gain"}},
        {"compress", "COMPRESS", {"compress"}},
        {"gate", "GATE", {"gate"}},
        {"source", "SOURCE (TABLE / SPECTRAL / SAMPLE)", {"source", "sample_start", "sample_scan", "sample_loop", "sample_end", "loop_start", "loop_end", "loop_xfade",
                                                         "sample_fade_in", "sample_fade_out"}},
    };
    return groups;
}

// The plain values of a new sound (see Params.h: 0..1 for floats, 0/1 for switches, the
// index for menus), from the current ones: what the dice does not draw stays.
inline std::vector<float> roll(const std::vector<float>& current, std::mt19937& rng) {
    using namespace params;
    std::vector<float> v = current;
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    const auto u = [&](float a, float b) { return a + (b - a) * unit(rng); };
    const auto chance = [&](float p) { return unit(rng) < p; };
    const auto expU = [&](float a, float b) { return std::exp(u(std::log(a), std::log(b))); };
    const auto pick = [&](int n) { return float(std::min(n - 1, int(unit(rng) * float(n)))); };
    const auto set = [&](const char* id, float x) {
        const int i = indexOf(id);
        if (i >= 0) v[size_t(i)] = x;
    };

    // TABLE: any factory table (never "User": there may be none).
    {
        int c = int(pick(tableChoiceCount() - 1));
        if (c >= kUserChoice) ++c;
        set("table", float(c));
    }
    set("position", u(0.0f, 1.0f));
    set("track", u(0.3f, 0.7f));
    set("formant", chance(0.5f) ? 0.0f : u(0.3f, 1.0f));
    set("formant_shift", chance(0.7f) ? 0.5f : u(0.3f, 0.7f));
    set("transpose", tSemitones(std::vector<float>{-12.0f, 0.0f, 0.0f, 0.0f, 12.0f}[size_t(pick(5))]));
    // UNISON
    set("voices", pick(5));
    set("detune", tDetune(u(0.0f, 25.0f)));
    set("spread", u(0.0f, 0.6f));
    set("width", u(0.3f, 1.0f));
    // FILTER
    const bool filter = chance(0.6f);
    set("filter_type", filter ? 1.0f + pick(int(kFilterModels.size()) - 1) : 0.0f);
    set("filter_mode", chance(0.7f) ? 0.0f : pick(int(kFilterModes.size())));
    set("filter_cutoff", tFilter(expU(300.0f, 12000.0f)));
    set("filter_res", u(0.0f, 0.7f));
    set("filter_drive", chance(0.6f) ? 0.0f : u(0.0f, 0.6f));
    set("filter_key", u(0.3f, 0.7f));
    set("filter_env", tBipolar(u(-0.5f, 0.5f)));
    // COLOR
    set("sub", chance(0.7f) ? 0.0f : u(0.4f, 0.8f));
    set("breath", chance(0.7f) ? 0.0f : u(0.45f, 0.8f));  // -22 .. -8 dB under the top
    // The noises that sound best drawn most often (PINK, TAPE, DUST four times; FLUTE, AIR, WHISPER once).
    static constexpr int kNoises[] = {5, 5, 5, 5, 7, 7, 7, 7, 11, 11, 11, 11, 4, 4, 6, 8, 8, 10, 3, 13, 14, 12, 0, 1, 2, 9};
    set("breath_mode", float(kNoises[int(pick(int(std::size(kNoises))))]));
    set("breath_follow", chance(0.6f) ? 1.0f : u(0.0f, 0.8f));
    set("breath_tone", u(0.3f, 0.6f));
    set("breath_smooth", chance(0.5f) ? 0.0f : u(0.2f, 0.8f));
    set("tone", chance(0.6f) ? 1.0f : u(0.5f, 0.95f));
    set("drive", chance(0.6f) ? 0.0f : u(0.0f, 0.5f));
    // NOTES envelope
    set("attack", tAttack(expU(0.002f, 0.5f)));
    set("decay", tDecay(expU(0.1f, 3.0f)));
    set("sustain", u(0.2f, 1.0f));
    set("note_release", tDecay(expU(0.05f, 2.0f)));
    set("dynamics", u(0.3f, 1.0f));
    // HARMONY: now and then one voice more
    static const float intervals[] = {-12.0f, -5.0f, 3.0f, 4.0f, 5.0f, 7.0f, 12.0f};
    for (int h = 1; h <= 3; ++h) {
        const std::string b = "harm" + std::to_string(h) + "_";
        set((b + "on").c_str(), chance(0.2f) ? 1.0f : 0.0f);
        set((b + "semi").c_str(), tHarmony(intervals[size_t(pick(7))]));
        set((b + "level").c_str(), u(0.4f, 0.8f));
        set((b + "pan").c_str(), u(0.2f, 0.8f));
    }
    // MOD: each slot on half of the time, slow, gentle
    for (int m = 1; m <= 2; ++m) {
        const std::string b = "mod" + std::to_string(m) + "_";
        const bool on = chance(0.5f);
        set((b + "source").c_str(), on ? 1.0f + pick(int(params::kModSources.size()) - 1) : 0.0f);
        set((b + "target").c_str(), on ? 1.0f + pick(int(params::kModTargets.size()) - 1) : 0.0f);
        set((b + "rate").c_str(), tModRate(expU(0.05f, 6.0f)));
        set((b + "amount").c_str(), tBipolar(u(-0.6f, 0.6f)));
        set((b + "sync").c_str(), chance(0.3f) ? 1.0f : 0.0f);
        set((b + "div").c_str(), 5.0f + pick(12));
    }
    // FX
    set("delay_mix", chance(0.6f) ? 0.0f : u(0.1f, 0.35f));
    set("delay_time", tDelay(expU(0.1f, 0.8f)));
    set("delay_sync", chance(0.5f) ? 1.0f : 0.0f);
    set("delay_div", 2.0f + pick(11));
    set("delay_feedback", u(0.1f, 0.6f));
    set("delay_tone", u(0.3f, 0.8f));
    set("delay_pingpong", chance(0.5f) ? 1.0f : 0.0f);
    set("reverb_mix", chance(0.4f) ? 0.0f : u(0.1f, 0.5f));
    set("reverb_size", u(0.3f, 0.95f));
    set("reverb_decay", tReverbDecay(expU(1.0f, 8.0f)));
    set("reverb_damp", u(0.2f, 0.7f));
    set("reverb_pre", u(0.0f, 0.3f));
    return v;
}

}  // namespace nodal::dice
