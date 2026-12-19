#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <nodal/engine.h>

// Every parameter of NODAL, in one table shared by the processor (APVTS layout), the
// editor (one web relay each), the engine (through toSettings) and the render tool.
// Continuous parameters are stored 0..1, the control's position; the functions below turn
// them into real units, and `text` shows the same label in the interface and the DAW.
// The units are copied in design/ui.html (SPECS): keep both in step.
namespace nodal::params {

enum class Kind { Float, Bool, Choice };

struct Spec {
    std::string id;
    std::string name;
    Kind kind;
    float defaultValue;                     // 0..1, false/true, or choice index
    std::vector<std::string> choices = {};  // Choice only
    std::function<std::string(float)> text = {};
};

inline std::string fmt(const char* f, double v) {
    char buf[48];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
inline std::string pct(float t) { return fmt("%.0f %%", 100.0 * t); }
inline std::string bipolarPct(float t) { return fmt("%+.0f %%", 200.0 * t - 100.0); }
inline std::string msText(float s) { return s < 1.0f ? fmt("%.0f ms", 1000.0 * s) : fmt("%.2f s", s); }
inline std::string hzText(float hz) { return hz < 1000.0f ? fmt("%.0f Hz", hz) : fmt("%.1f kHz", hz / 1000.0f); }
inline std::string noteName(float midi) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int n = int(std::lround(midi));
    return std::string(names[(n % 12 + 12) % 12]) + std::to_string(n / 12 - 1);
}

// Units.
inline float outputDb(float t) { return -24.0f + 36.0f * t; }                 // -24 .. +12 dB
inline int semitones(float t) { return int(std::lround(-24.0f + 48.0f * t)); }  // -24 .. +24
inline float cents(float t) { return -100.0f + 200.0f * t; }
inline float glideS(float t) { return 1.0f * t * t; }
inline float sampleFadeS(float t) { return 2.0f * t * t; }                       // 0 .. 2 s (SAMPLE's fades)
inline float tSampleFade(float s) { return std::sqrt(s / 2.0f); }                           // 0 .. 1 s
inline float fixedNote(float t) { return std::round(24.0f + 72.0f * t); }      // C1 .. C7
inline float rangeNote(float t) { return std::round(12.0f + 96.0f * t); }      // C0 .. C8 (both ends: off)
inline float formantShift(float t) { return -12.0f + 24.0f * t; }
inline float detuneCents(float t) { return 50.0f * t * t; }                     // 0 .. 50 cents
inline float filterHz(float t) { return 20.0f * std::pow(1000.0f, t); }        // 20 Hz .. 20 kHz
inline float inputDb(float t) { return -12.0f + 36.0f * t; }                    // -12 .. +24 dB
inline float compressRatio(float t) { return std::pow(10.0f, t); }              // 1:1 (off) .. 10:1
inline float attackS(float t) { return 0.001f * std::pow(2000.0f, t); }         // 1 ms .. 2 s
inline float decayS(float t) { return 0.005f * std::pow(1000.0f, t); }          // 5 ms .. 5 s (DECAY, RELEASE of a note)
inline int harmonySemis(float t) { return int(std::lround(-24.0f + 48.0f * t)); } // -24 .. +24
inline float modRate(float t) { return 0.02f * std::pow(1000.0f, t); }          // 0.02 .. 20 Hz
inline float delaySeconds(float t) { return 0.01f * std::pow(200.0f, t); }      // 10 ms .. 2 s
inline float reverbDecay(float t) { return 0.3f * std::pow(200.0f / 3.0f, t); } // 0.3 .. 20 s
// RELEASE as shown: the time to fall 30 dB after the input stops (50 ms .. 4 s).
inline float releaseS(float t) { return 0.05f * std::pow(80.0f, t); }
inline float gateDb(float t) { return -90.0f + 70.0f * t; }                    // -90 .. -20 dB
inline float threshold(float t) { return 0.05f + 0.3f * t; }                   // YIN threshold
inline float steadyS(float t) { return 0.12f * t; }
inline float subGain(float t) { return t <= 0.0f ? 0.0f : std::pow(10.0f, (-36.0f + 36.0f * t) / 20.0f); }
inline float toneHz(float t) { return t >= 1.0f ? 0.0f : 200.0f * std::pow(100.0f, t); }  // 200 Hz .. 20 kHz, top = off
// Inverse maps, for the presets.
inline float tOutput(float db) { return (db + 24.0f) / 36.0f; }
inline float tSemitones(float st) { return (st + 24.0f) / 48.0f; }
inline float tGlide(float s) { return std::sqrt(s); }
inline float tNote(float midi) { return (midi - 24.0f) / 72.0f; }
inline float tRange(float midi) { return (midi - 12.0f) / 96.0f; }
inline float tDetune(float c) { return std::sqrt(c / 50.0f); }
inline float tFilter(float hz) { return std::log(hz / 20.0f) / std::log(1000.0f); }
inline float tInput(float db) { return (db + 12.0f) / 36.0f; }
inline float tCompress(float ratio) { return std::log10(ratio); }
inline float tAttack(float s) { return std::log(s / 0.001f) / std::log(2000.0f); }
inline float tDecay(float s) { return std::log(s / 0.005f) / std::log(1000.0f); }
inline float tHarmony(float st) { return (st + 24.0f) / 48.0f; }
inline float tModRate(float hz) { return std::log(hz / 0.02f) / std::log(1000.0f); }
inline float tDelay(float s) { return std::log(s / 0.01f) / std::log(200.0f); }
inline float tReverbDecay(float s) { return std::log(s / 0.3f) / std::log(200.0f / 3.0f); }
inline float tRelease(float s) { return std::log(s / 0.05f) / std::log(80.0f); }
inline float tGate(float db) { return (db + 90.0f) / 70.0f; }
inline float tSub(float db) { return (db + 36.0f) / 36.0f; }
inline float tTone(float hz) { return std::log(hz / 200.0f) / std::log(100.0f); }
inline float tBipolar(float v) { return 0.5f + 0.5f * v; }  // -1..1

inline const std::vector<std::string> kPitchModes = {"Track", "Fixed"};
inline const std::vector<std::string> kPitchStyles = {"Live", "Pure"};  // TRACK: as played, or each note pure
inline const std::vector<std::string> kScales = [] {
    std::vector<std::string> list;
    for (int s = 0; s < kScaleCount; ++s) list.push_back(scaleName(s));
    return list;
}();
// COLOR's noises (the first four kept their index: sessions and presets of 0.2 - 0.4).
inline const std::vector<std::string> kBreathModes = {"Flute", "Air", "Whisper", "Input", "White", "Pink", "Brown", "Tape", "Vinyl",
                                                      "Hum", "Radio", "Dust", "Input Attacks", "Input Air", "Input Reso"};
inline const std::vector<std::string> kQuality = {"Eco", "Standard", "High", "Ultra"};
inline const std::vector<std::string> kMorphModes = {"Smooth", "Wipe Up", "Wipe Down"};
inline const std::vector<std::string> kSources = {"Table", "Spectral", "Sample"};
inline const std::vector<std::string> kKeys = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
inline const std::vector<std::string> kVoices = {"1", "2", "3", "4", "5", "6", "7", "8"};
inline const std::vector<std::string> kLatency = {"Aligned", "Live"};
inline const std::vector<std::string> kArticulations = {"Follow", "Notes"};
inline const std::vector<std::string> kModes = {"Mono", "Poly"};
inline const std::vector<std::string> kModSources = {"Off", "Sine", "Triangle", "Saw", "Square", "Random", "Note Env", "Level", "Brightness"};
inline const std::vector<std::string> kModTargets = {"None", "Pitch", "Position", "Cutoff", "Resonance", "Formant", "Level", "Drive", "Breath", "Detune",
                                                     "Spread", "Width", "Imprint", "Sub", "Tone", "Pan", "Mix", "Delay Mix", "Delay Feedback", "Reverb Mix"};
inline const std::vector<std::string> kDivisions = {"1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2T", "1/2", "1/2.", "1/1"};
inline constexpr float kDivisionBeats[14] = {0.125f, 1.0f / 6.0f, 0.25f, 0.375f, 1.0f / 3.0f, 0.5f, 0.75f, 2.0f / 3.0f, 1.0f, 1.5f, 4.0f / 3.0f, 2.0f, 3.0f, 4.0f};
// MOD SYNC: one cycle per division, up to eight bars.
inline const std::vector<std::string> kModDivisions = {"1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2T", "1/2",
                                                       "1/2.", "1/1", "2/1", "4/1", "8/1"};
inline constexpr float kModDivisionBeats[17] = {0.125f, 1.0f / 6.0f, 0.25f, 0.375f, 1.0f / 3.0f, 0.5f, 0.75f, 2.0f / 3.0f, 1.0f, 1.5f, 4.0f / 3.0f,
                                                2.0f, 3.0f, 4.0f, 8.0f, 16.0f, 32.0f};
inline const std::vector<std::string> kFilterModels = {"Off", "Ladder", "Diode", "MS-20", "SEM", "OTA", "Digital", "Formant", "Comb", "Phaser"};
inline const std::vector<std::string> kFilterModes = {"LP", "BP", "HP", "Notch"};
// The TABLE menu: NODAL 0.2's twelve factory tables, "User" (index 12, where older sessions
// saved it), then the newer factory tables. Choice index <-> factory index:
constexpr int kUserChoice = 12;
inline int factoryOfChoice(int c) { return c < kUserChoice ? c : c - 1; }  // c != kUserChoice
inline int choiceOfFactory(int f) { return f < kUserChoice ? f : f + 1; }
inline int tableChoiceCount() { return int(FactoryTables::names().size()) + 1; }
inline std::vector<std::string> tableChoices() {
    auto list = FactoryTables::names();
    list.insert(list.begin() + kUserChoice, "User");
    return list;
}

inline const std::vector<Spec>& all() {
    static const std::vector<Spec> specs = {
        // OUTPUT
        {"mix", "Mix", Kind::Float, 1.0f, {}, pct},
        {"output", "Output", Kind::Float, tOutput(0.0f), {}, [](float t) { return fmt("%+.1f dB", outputDb(t)); }},
        {"latency", "Latency", Kind::Choice, 0.0f, kLatency},
        // INPUT: what the tracker and the synth hear
        {"input_gain", "Input Gain", Kind::Float, tInput(0.0f), {}, [](float t) { return fmt("%+.1f dB", inputDb(t)); }},
        {"compress", "Compress", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : fmt("%.1f:1", compressRatio(t)); }},
        // PITCH
        {"pitch_mode", "Pitch Mode", Kind::Choice, 0.0f, kPitchModes},
        {"transpose", "Transpose", Kind::Float, 0.5f, {}, [](float t) { return fmt("%+.0f st", semitones(t)); }},
        {"fine", "Fine", Kind::Float, 0.5f, {}, [](float t) { return fmt("%+.0f ct", cents(t)); }},
        {"glide", "Glide", Kind::Float, tGlide(0.02f), {}, [](float t) { return t <= 0.0f ? std::string("off") : msText(glideS(t)); }},
        {"quantize", "Quantize", Kind::Choice, 0.0f, kScales},
        {"key", "Key", Kind::Choice, 0.0f, kKeys},
        {"tune", "Tune", Kind::Float, 1.0f, {}, pct},
        {"bend", "Bend", Kind::Float, 1.0f, {}, pct},
        {"fixed_note", "Fixed Note", Kind::Float, tNote(48.0f), {}, [](float t) { return noteName(fixedNote(t)); }},
        {"range_low", "Range Low", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : noteName(rangeNote(t)); }},
        {"range_high", "Range High", Kind::Float, 1.0f, {}, [](float t) { return t >= 1.0f ? std::string("off") : noteName(rangeNote(t)); }},
        // MONO / POLY (changes the latency: not automatable), POLY's sensitivity
        {"mode", "Mode", Kind::Choice, 0.0f, kModes},
        {"poly_sense", "Poly Sensitivity", Kind::Float, 0.5f, {}, [](float t) { return fmt("%.0f %%", 100.0f * t); }},
        // NOTES: articulation, the notes' envelope, legato
        {"articulation", "Articulation", Kind::Choice, 0.0f, kArticulations},
        {"legato", "Legato", Kind::Bool, 0.0f},
        {"attack", "Attack", Kind::Float, tAttack(0.01f), {}, [](float t) { return msText(attackS(t)); }},
        {"decay", "Decay", Kind::Float, tDecay(0.4f), {}, [](float t) { return msText(decayS(t)); }},
        {"sustain", "Sustain", Kind::Float, 0.8f, {}, pct},
        {"note_release", "Note Release", Kind::Float, tDecay(0.35f), {}, [](float t) { return msText(decayS(t)); }},
        {"dynamics", "Dynamics", Kind::Float, 0.5f, {}, pct},
        // HARMONY: three more voices at an interval (in key when QUANTIZE is on)
        {"harm1_on", "Harmony 1 On", Kind::Bool, 0.0f},
        {"harm1_semi", "Harmony 1 Interval", Kind::Float, tHarmony(4.0f), {}, [](float t) { return fmt("%+.0f st", harmonySemis(t)); }},
        {"harm1_level", "Harmony 1 Level", Kind::Float, 0.7f, {}, pct},
        {"harm1_pan", "Harmony 1 Pan", Kind::Float, 0.35f, {}, bipolarPct},
        {"harm2_on", "Harmony 2 On", Kind::Bool, 0.0f},
        {"harm2_semi", "Harmony 2 Interval", Kind::Float, tHarmony(7.0f), {}, [](float t) { return fmt("%+.0f st", harmonySemis(t)); }},
        {"harm2_level", "Harmony 2 Level", Kind::Float, 0.7f, {}, pct},
        {"harm2_pan", "Harmony 2 Pan", Kind::Float, 0.65f, {}, bipolarPct},
        {"harm3_on", "Harmony 3 On", Kind::Bool, 0.0f},
        {"harm3_semi", "Harmony 3 Interval", Kind::Float, tHarmony(-12.0f), {}, [](float t) { return fmt("%+.0f st", harmonySemis(t)); }},
        {"harm3_level", "Harmony 3 Level", Kind::Float, 0.6f, {}, pct},
        {"harm3_pan", "Harmony 3 Pan", Kind::Float, 0.5f, {}, bipolarPct},
        // TABLE
        {"table", "Table", Kind::Choice, 0.0f, tableChoices()},
        {"position", "Position", Kind::Float, 0.25f, {}, pct},
        {"track", "Track", Kind::Float, 0.5f, {}, bipolarPct},
        {"formant", "Formant", Kind::Float, 0.5f, {}, pct},
        {"formant_shift", "Formant Shift", Kind::Float, 0.5f, {}, [](float t) { return fmt("%+.1f st", formantShift(t)); }},
        // SOURCE: the table, or a sample (SPECTRAL: as a wavetable along its time; SAMPLE: replayed)
        {"source", "Source", Kind::Choice, 0.0f, kSources},
        {"sample_start", "Sample Start", Kind::Float, 0.0f, {}, pct},
        {"sample_scan", "Sample Scan", Kind::Float, 0.5f, {}, [](float t) { return t <= 0.0f ? std::string("frozen") : fmt("%.0f %%", 200.0f * t); }},
        {"sample_loop", "Sample Loop", Kind::Bool, 1.0f},
        {"sample_end", "Sample End", Kind::Float, 1.0f, {}, pct},
        {"loop_start", "Loop Start", Kind::Float, 0.6f, {}, pct},
        {"loop_end", "Loop End", Kind::Float, 0.9f, {}, pct},
        {"loop_xfade", "Loop Crossfade", Kind::Float, 0.5f, {}, pct},
        {"sample_fade_in", "Sample Fade In", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : msText(sampleFadeS(t)); }},
        {"quality", "Quality", Kind::Choice, 1.0f, kQuality},
        {"breath_tone", "Breath Tone", Kind::Float, 0.5f, {}, [](float t) { return fmt("%+.0f %%", 200.0f * t - 100.0f); }},
        {"breath_follow", "Breath Follow", Kind::Float, 1.0f, {}, pct},
        {"breath_width", "Breath Width", Kind::Float, 1.0f, {}, pct},
        {"pitch_style", "Pitch Style", Kind::Choice, 0.0f, kPitchStyles},
        {"breath_smooth", "Breath Smooth", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : msText(0.4f * t * t); }},
        {"morph", "Morph", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("table") : fmt("%.0f %%", 100.0 * t); }},
        {"morph_mode", "Morph Mode", Kind::Choice, 0.0f, kMorphModes},
        {"sample_fade_out", "Sample Fade Out", Kind::Float, tSampleFade(0.01f), {}, [](float t) { return t <= 0.0f ? std::string("off") : msText(sampleFadeS(t)); }},
        // UNISON
        {"voices", "Voices", Kind::Choice, 2.0f, kVoices},
        {"detune", "Detune", Kind::Float, tDetune(12.0f), {}, [](float t) { return fmt("%.1f ct", detuneCents(t)); }},
        {"spread", "WT Spread", Kind::Float, 0.15f, {}, pct},
        {"width", "Width", Kind::Float, 0.6f, {}, pct},
        // SPRAY
        // FILTER (nodal/filter.h): a model, its response, where it sits, how it moves.
        {"filter_type", "Filter Type", Kind::Choice, 0.0f, kFilterModels},
        {"filter_mode", "Filter Mode", Kind::Choice, 0.0f, kFilterModes},
        {"filter_cutoff", "Filter Cutoff", Kind::Float, tFilter(2000.0f), {}, [](float t) { return hzText(filterHz(t)); }},
        {"filter_res", "Filter Resonance", Kind::Float, 0.3f, {}, pct},
        {"filter_drive", "Filter Drive", Kind::Float, 0.0f, {}, pct},
        {"filter_key", "Filter Key Track", Kind::Float, 0.5f, {}, pct},
        {"filter_env", "Filter Envelope", Kind::Float, 0.5f, {}, bipolarPct},
        {"freeze", "Freeze", Kind::Bool, 0.0f},
        // MOD: two modulators
        {"mod1_source", "Mod 1 Source", Kind::Choice, 0.0f, kModSources},
        {"mod1_target", "Mod 1 Target", Kind::Choice, 0.0f, kModTargets},
        {"mod1_rate", "Mod 1 Rate", Kind::Float, tModRate(1.0f), {}, [](float t) { return fmt(modRate(t) < 1.0f ? "%.2f Hz" : "%.1f Hz", modRate(t)); }},
        {"mod1_amount", "Mod 1 Amount", Kind::Float, 0.5f, {}, bipolarPct},
        {"mod1_sync", "Mod 1 Sync", Kind::Bool, 0.0f},
        {"mod1_div", "Mod 1 Division", Kind::Choice, 8.0f, kModDivisions},
        {"mod2_source", "Mod 2 Source", Kind::Choice, 0.0f, kModSources},
        {"mod2_target", "Mod 2 Target", Kind::Choice, 0.0f, kModTargets},
        {"mod2_rate", "Mod 2 Rate", Kind::Float, tModRate(0.2f), {}, [](float t) { return fmt(modRate(t) < 1.0f ? "%.2f Hz" : "%.1f Hz", modRate(t)); }},
        {"mod2_amount", "Mod 2 Amount", Kind::Float, 0.5f, {}, bipolarPct},
        {"mod2_sync", "Mod 2 Sync", Kind::Bool, 0.0f},
        {"mod2_div", "Mod 2 Division", Kind::Choice, 13.0f, kModDivisions},
        // FX: sends on the synth
        {"delay_mix", "Delay Mix", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : pct(t); }},
        {"delay_time", "Delay Time", Kind::Float, tDelay(0.375f), {}, [](float t) { return msText(delaySeconds(t)); }},
        {"delay_sync", "Delay Sync", Kind::Bool, 0.0f},
        {"delay_div", "Delay Division", Kind::Choice, 6.0f, kDivisions},
        {"delay_feedback", "Delay Feedback", Kind::Float, 0.35f, {}, pct},
        {"delay_tone", "Delay Tone", Kind::Float, 0.6f, {}, pct},
        {"delay_pingpong", "Delay Ping-Pong", Kind::Bool, 1.0f},
        {"reverb_mix", "Reverb Mix", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : pct(t); }},
        {"reverb_size", "Reverb Size", Kind::Float, 0.6f, {}, pct},
        {"reverb_decay", "Reverb Decay", Kind::Float, tReverbDecay(3.0f), {}, [](float t) { return msText(reverbDecay(t)); }},
        {"reverb_damp", "Reverb Damp", Kind::Float, 0.4f, {}, pct},
        {"reverb_pre", "Reverb Pre-delay", Kind::Float, 0.1f, {}, [](float t) { return msText(0.2f * t); }},
        // DYNAMICS
        {"release", "Release", Kind::Float, tRelease(0.4f), {}, [](float t) { return msText(releaseS(t)); }},
        {"gate", "Gate", Kind::Float, tGate(-60.0f), {}, [](float t) { return fmt("%.0f dB", gateDb(t)); }},
        {"voiced", "Voiced Only", Kind::Float, 0.5f, {}, pct},
        {"sensitivity", "Sensitivity", Kind::Float, 1.0f / 3.0f, {}, pct},
        {"steady", "Steady", Kind::Float, 1.0f / 3.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : fmt("%.0f ms", 1000.0 * steadyS(t)); }},
        // COLOR
        {"sub", "Sub", Kind::Float, 0.0f, {}, [](float t) { return t <= 0.0f ? std::string("off") : fmt("%+.1f dB", -36.0 + 36.0 * t); }},
        {"breath", "Breath", Kind::Float, 0.0f, {}, pct},
        {"breath_mode", "Breath Mode", Kind::Choice, 5.0f, kBreathModes},  // PINK by default
        {"tone", "Tone", Kind::Float, 1.0f, {}, [](float t) { return t >= 1.0f ? std::string("open") : hzText(toneHz(t)); }},
        {"drive", "Drive", Kind::Float, 0.0f, {}, pct},
    };
    return specs;
}

inline int indexOf(const std::string& id) {
    const auto& s = all();
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i].id == id) return int(i);
    return -1;
}

// The engine's settings from the parameter values (in table order, plain values: 0..1 for
// floats, 0/1 for switches, the index for menus).
inline Settings toSettings(const float* v) {
    static const char* const ids[] = {"mix", "output", "latency", "pitch_mode", "transpose", "fine", "glide", "quantize", "key", "fixed_note",
                                      "table", "position", "track", "formant", "formant_shift", "voices", "detune", "spread", "width",
                                      "freeze", "release", "gate", "voiced", "sensitivity", "sub", "breath", "tone", "drive", "breath_mode",
                                      "range_low", "range_high", "steady", "filter_type", "filter_mode", "filter_cutoff", "filter_res",
                                      "filter_drive", "filter_key", "filter_env", "input_gain", "compress", "tune", "articulation",
                                      "legato", "attack", "decay", "sustain", "note_release", "dynamics", "harm1_on", "harm1_semi",
                                      "harm1_level", "harm1_pan", "harm2_on", "harm2_semi", "harm2_level", "harm2_pan", "harm3_on",
                                      "harm3_semi", "harm3_level", "harm3_pan", "mod1_source", "mod1_target", "mod1_rate", "mod1_amount",
                                      "mod2_source", "mod2_target", "mod2_rate", "mod2_amount", "delay_mix", "delay_time", "delay_sync",
                                      "delay_div", "delay_feedback", "delay_tone", "delay_pingpong", "reverb_mix", "reverb_size",
                                      "reverb_decay", "reverb_damp", "reverb_pre", "mode", "poly_sense",
                                      "mod1_sync", "mod1_div", "mod2_sync", "mod2_div", "source", "sample_start", "sample_scan",
                                      "sample_loop", "bend", "sample_end", "loop_start", "loop_end", "loop_xfade",
                                      "sample_fade_in", "quality", "breath_tone", "breath_follow", "breath_width", "pitch_style", "breath_smooth", "morph",
                                      "morph_mode", "sample_fade_out"};
    enum { Mix, Output, Latency, PitchMode, Transpose, Fine, Glide, Quantize, Key, FixedNote, Table, Position, Track, Formant, FormantShift,
           Voices, Detune, Spread, Width, Freeze, Release, Gate, Voiced, Sensitivity, Sub, Breath, Tone, Drive, BreathMode, RangeLow, RangeHigh,
           Steady, FilterType, FilterMode, FilterCutoff, FilterRes, FilterDrive, FilterKey, FilterEnv, InputGain, Compress, Tune,
           Articulation, Legato, Attack, Decay, Sustain, NoteRelease, Dynamics, Harm1, Harm2 = Harm1 + 4, Harm3 = Harm2 + 4,
           Mod1 = Harm3 + 4, Mod2 = Mod1 + 4, DelayMix = Mod2 + 4, DelayTime, DelaySync, DelayDiv, DelayFeedback, DelayTone,
           DelayPingPong, ReverbMix, ReverbSize, ReverbDecay, ReverbDamp, ReverbPre, Mode, PolySense, Mod1Sync, Mod1Div, Mod2Sync, Mod2Div, Source, SampleStart, SampleScan,
           SampleLoop, Bend, SampleEnd, LoopStart, LoopEnd, LoopXfade, SampleFadeIn, Quality, BreathTone, BreathFollow, BreathWidth, PitchStyle, BreathSmooth, Morph, MorphMode, SampleFadeOut, Count };
    static_assert(Count == sizeof(ids) / sizeof(ids[0]));
    static const auto at = [] {
        std::vector<int> map;
        for (const char* id : ids) map.push_back(indexOf(id));
        return map;
    }();
    const auto f = [&](int i) { return v[at[size_t(i)]]; };
    const auto c = [&](int i) { return int(std::lround(v[at[size_t(i)]])); };
    Settings s;
    s.mix = f(Mix);
    s.outputGain = std::pow(10.0f, outputDb(f(Output)) / 20.0f);
    s.aligned = c(Latency) == 0;
    s.fixedPitch = c(PitchMode) == 1;
    s.transpose = float(semitones(f(Transpose))) + cents(f(Fine)) / 100.0f;
    s.glideS = glideS(f(Glide));
    s.quantize = c(Quantize);
    s.key = c(Key);
    s.fixedNote = fixedNote(f(FixedNote));
    s.table = c(Table) == kUserChoice ? int(FactoryTables::names().size()) : factoryOfChoice(c(Table));  // the engine: factory index, or count for the user table
    s.position = f(Position);
    s.track = 2.0f * f(Track) - 1.0f;
    s.formant = f(Formant);
    s.formantShift = formantShift(f(FormantShift));
    s.voices = c(Voices) + 1;
    s.detuneCents = detuneCents(f(Detune));
    s.wtSpread = f(Spread);
    s.width = f(Width);
    s.freeze = c(Freeze) != 0;
    s.releaseS = std::max(0.025f, releaseS(f(Release)) / 3.45f);  // the follower's time constant: -30 dB in 3.45 of them
    s.gateDb = gateDb(f(Gate));
    s.voiced = f(Voiced);
    s.threshold = threshold(f(Sensitivity));
    s.sub = subGain(f(Sub));
    s.subT = f(Sub);
    s.toneT = f(Tone);
    s.breath = f(Breath);
    s.toneHz = toneHz(f(Tone));
    s.drive = f(Drive);
    s.breathMode = c(BreathMode);
    s.rangeLow = rangeNote(f(RangeLow));
    s.rangeHigh = rangeNote(f(RangeHigh));
    s.steadyS = steadyS(f(Steady));
    s.filterModel = c(FilterType);
    s.filterMode = c(FilterMode);
    s.filterHz = filterHz(f(FilterCutoff));
    s.filterRes = f(FilterRes);
    s.filterDrive = f(FilterDrive);
    s.filterKey = f(FilterKey);
    s.filterEnv = 2.0f * f(FilterEnv) - 1.0f;
    s.inputGainDb = inputDb(f(InputGain));
    s.compress = compressRatio(f(Compress));
    s.tune = f(Tune);
    s.bend = f(Bend);
    s.articulation = c(Articulation);
    s.legato = c(Legato) != 0;
    s.attackS = attackS(f(Attack));
    s.decayS = decayS(f(Decay));
    s.sustain = f(Sustain);
    s.noteReleaseS = decayS(f(NoteRelease));
    s.dynamics = f(Dynamics);
    for (int h = 0; h < 3; ++h) {
        const int b = Harm1 + 4 * h;
        auto& hs = s.harmony[size_t(h)];
        hs.on = c(b) != 0;
        hs.semitones = float(harmonySemis(f(b + 1)));
        hs.level = f(b + 2);
        hs.pan = 2.0f * f(b + 3) - 1.0f;
    }
    for (int m = 0; m < 2; ++m) {
        const int b = Mod1 + 4 * m;
        auto& ms = s.mod[size_t(m)];
        ms.source = c(b);
        ms.target = c(b + 1);
        ms.rateHz = modRate(f(b + 2));
        ms.amount = 2.0f * f(b + 3) - 1.0f;
        ms.sync = c(m == 0 ? Mod1Sync : Mod2Sync) != 0;
        ms.beats = kModDivisionBeats[size_t(std::clamp(c(m == 0 ? Mod1Div : Mod2Div), 0, 16))];
    }
    s.delayMix = f(DelayMix);
    s.delayS = delaySeconds(f(DelayTime));
    s.delaySync = c(DelaySync) != 0;
    s.delayBeats = kDivisionBeats[size_t(std::clamp(c(DelayDiv), 0, 13))];
    s.delayFeedback = 0.95f * f(DelayFeedback);
    s.delayTone = f(DelayTone);
    s.delayPingPong = c(DelayPingPong) != 0;
    s.reverbMix = f(ReverbMix);
    s.reverbSize = f(ReverbSize);
    s.reverbDecayS = reverbDecay(f(ReverbDecay));
    s.reverbDamp = f(ReverbDamp);
    s.reverbPreS = 0.2f * f(ReverbPre);
    s.poly = c(Mode) == 1;
    s.polySense = f(PolySense);
    s.source = c(Source);
    s.sampleStart = f(SampleStart);
    s.sampleScan = 2.0f * f(SampleScan);
    s.sampleLoop = c(SampleLoop) != 0;
    s.sampleEnd = f(SampleEnd);
    s.loopStart = f(LoopStart);
    s.loopEnd = f(LoopEnd);
    s.loopXfade = f(LoopXfade);
    s.fadeInS = sampleFadeS(f(SampleFadeIn));
    s.fadeOutS = sampleFadeS(f(SampleFadeOut));
    s.quality = c(Quality);
    s.breathTone = 2.0f * f(BreathTone) - 1.0f;
    s.breathFollow = f(BreathFollow);
    s.breathWidth = f(BreathWidth);
    s.morph = f(Morph);
    s.pure = c(PitchStyle) == 1;
    s.breathSmoothS = 0.4f * f(BreathSmooth) * f(BreathSmooth);
    s.morphMode = c(MorphMode);
    return s;
}

}  // namespace nodal::params
