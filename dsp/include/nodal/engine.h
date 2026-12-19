#pragma once

#include <atomic>

#include "analyzer.h"
#include "color.h"
#include "filter.h"
#include "fx.h"
#include "poly.h"
#include "sample.h"
#include "wavetable.h"

namespace nodal {

// NODAL: the input is cut into hops (~5.3 ms); each hop is analysed (pitch, loudness,
// spectral envelope, brightness) and drives the wavetable voices.
//  - Every voice rebuilds its single cycle once per hop from the table's spectra: only the
//    harmonics under Nyquist for its pitch (band-limited by construction), optionally
//    shaped by the input's formants. The new cycle is crossfaded in over the hop.
//  - ARTICULATION: FOLLOW plays one continuous line whose level is the input's, sample by
//    sample (the performer's own articulation). NOTES cuts the playing into notes: an attack
//    (a jump of the level) or a change of pitch starts a new note, which waits for its pitch
//    to be known before it sounds (no attack on the previous pitch), then plays its own
//    ADSR; the note before releases underneath it (two layers). Inside a note the pitch still
//    follows the playing (bends, vibrato), as a synth driven by MPE would.
//  - POLY (MONO / POLY): chords. The notes are found on the semitone grid (poly.h); each one
//    plays its own layer, at its key's pitch (no bend: it cannot drift or jump), with its ADSR
//    and the level of its own harmonics. In a scale, keys outside it are not played.
//  - HARMONY: up to three more voices at fixed intervals, snapped to the scale when QUANTIZE
//    is on (in key, as a harmonizer).
//  - INPUT gain and COMPRESS shape what the synth hears; TUNE is how hard QUANTIZE pulls.
//  - MOD: two modulators (LFO, the note's envelope, the input's level or brightness) on nine
//    destinations. DELAY and REVERB on the synth, at the end.
// Latency: ALIGNED delays the dry and the envelope by half an analysis window (1024 samples
// at 48 kHz, reported to the host), so the synth sits on the notes; LIVE adds none.
// QUANTIZE: Off, Chromatic, then the scales of Ableton Live's list, in its order. Degrees in
// semitones from the key (-1 ends a list).
constexpr int kScaleCount = 37;
inline const char* scaleName(int s) {
    static const char* names[kScaleCount] = {
        "Off", "Chromatic", "Major", "Minor", "Dorian", "Mixolydian", "Lydian", "Phrygian", "Locrian", "Whole Tone",
        "Half-whole Dim.", "Whole-half Dim.", "Minor Blues", "Minor Pentatonic", "Major Pentatonic", "Harmonic Minor",
        "Harmonic Major", "Dorian #4", "Phrygian Dominant", "Melodic Minor", "Lydian Augmented", "Lydian Dominant",
        "Super Locrian", "8-Tone Spanish", "Bhairav", "Hungarian Minor", "Hirajoshi", "In-Sen", "Iwato", "Kumoi",
        "Pelog Selisir", "Pelog Tembung", "Messiaen 3", "Messiaen 4", "Messiaen 5", "Messiaen 6", "Messiaen 7"};
    return names[std::clamp(s, 0, kScaleCount - 1)];
}
inline std::array<int, 12> scaleDegrees(int s) {
    static const std::array<int, 12> d[kScaleCount] = {
        {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},  // Off
        {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},            // Chromatic
        {0, 2, 4, 5, 7, 9, 11, -1},                         // Major
        {0, 2, 3, 5, 7, 8, 10, -1},                         // Minor
        {0, 2, 3, 5, 7, 9, 10, -1},                         // Dorian
        {0, 2, 4, 5, 7, 9, 10, -1},                         // Mixolydian
        {0, 2, 4, 6, 7, 9, 11, -1},                         // Lydian
        {0, 1, 3, 5, 7, 8, 10, -1},                         // Phrygian
        {0, 1, 3, 5, 6, 8, 10, -1},                         // Locrian
        {0, 2, 4, 6, 8, 10, -1},                            // Whole Tone
        {0, 1, 3, 4, 6, 7, 9, 10, -1},                      // Half-whole Dim.
        {0, 2, 3, 5, 6, 8, 9, 11, -1},                      // Whole-half Dim.
        {0, 3, 5, 6, 7, 10, -1},                            // Minor Blues
        {0, 3, 5, 7, 10, -1},                               // Minor Pentatonic
        {0, 2, 4, 7, 9, -1},                                // Major Pentatonic
        {0, 2, 3, 5, 7, 8, 11, -1},                         // Harmonic Minor
        {0, 2, 4, 5, 7, 8, 11, -1},                         // Harmonic Major
        {0, 2, 3, 6, 7, 9, 10, -1},                         // Dorian #4
        {0, 1, 4, 5, 7, 8, 10, -1},                         // Phrygian Dominant
        {0, 2, 3, 5, 7, 9, 11, -1},                         // Melodic Minor
        {0, 2, 4, 6, 8, 9, 11, -1},                         // Lydian Augmented
        {0, 2, 4, 6, 7, 9, 10, -1},                         // Lydian Dominant
        {0, 1, 3, 4, 6, 8, 10, -1},                         // Super Locrian
        {0, 1, 3, 4, 5, 6, 8, 10, -1},                      // 8-Tone Spanish
        {0, 1, 4, 5, 7, 8, 11, -1},                         // Bhairav
        {0, 2, 3, 6, 7, 8, 11, -1},                         // Hungarian Minor
        {0, 2, 3, 7, 8, -1},                                // Hirajoshi
        {0, 1, 5, 7, 10, -1},                               // In-Sen
        {0, 1, 5, 6, 10, -1},                               // Iwato
        {0, 2, 3, 7, 9, -1},                                // Kumoi
        {0, 1, 3, 7, 8, -1},                                // Pelog Selisir
        {0, 1, 5, 7, 8, -1},                                // Pelog Tembung
        {0, 2, 3, 4, 6, 7, 8, 10, 11, -1},                  // Messiaen 3
        {0, 1, 2, 5, 6, 7, 8, 11, -1},                      // Messiaen 4
        {0, 1, 5, 6, 7, 11, -1},                            // Messiaen 5
        {0, 2, 4, 5, 6, 8, 10, 11, -1},                     // Messiaen 6
        {0, 1, 2, 3, 5, 6, 7, 8, 9, 11, -1},                // Messiaen 7
    };
    auto out = d[std::clamp(s, 0, kScaleCount - 1)];
    // Brace lists shorter than 12 leave zeros after the -1: everything after it is unused.
    bool ended = false;
    for (auto& x : out) {
        if (ended) x = -1;
        if (x < 0) ended = true;
    }
    return out;
}

// BREATH spectra: FLUTE (jet noise in narrow bands on the synth's harmonics, over a soft
// airy hiss), AIR (bright hiss, a breathy voice), WHISPER (the input's vowels without its
// tilt), INPUT (the input's own spectrum, tilt included: the darkest).
using BreathMode = ColorMode;  // COLOR's modes: color.h
enum class Source { Table = 0, Spectral, Sample };

// MOD sources and destinations.
enum class ModSource { Off = 0, Sine, Triangle, Saw, Square, Random, NoteEnv, Level, Brightness };
// The targets after Detune (0.4) move their control in its own 0..1 travel (the interface
// draws the swing on it): SPREAD, WIDTH, IMPRINT (FORMANT), SUB, TONE, PAN, MIX, the sends.
enum class ModTarget { None = 0, Pitch, Position, Cutoff, Resonance, Formant, Level, Drive, Breath, Detune,
                       Spread, Width, Imprint, Sub, Tone, Pan, Mix, DelayMix, DelayFeedback, ReverbMix };
constexpr int kModSources = 9, kModTargets = 20;

struct Harmony {
    bool on = false;
    float semitones = 7.0f;  // from the played note (snapped to the scale when QUANTIZE is on)
    float level = 0.7f;
    float pan = 0.0f;        // -1 .. 1
};
struct ModSlot {
    int source = 0, target = 0;  // ModSource, ModTarget
    float rateHz = 1.0f;
    float amount = 0.0f;         // -1 .. 1
    bool sync = false;           // SYNC: one cycle every `beats` quarter notes, on the host's grid
    float beats = 1.0f;
};

struct Settings {
    float mix = 1.0f, outputGain = 1.0f;
    bool aligned = true;
    // MONO / POLY
    bool poly = false;
    float polySense = 0.5f;     // POLY: the network's presence threshold (0.5 = as calibrated; higher hears more)
    // INPUT
    float inputGainDb = 0.0f, compress = 1.0f;  // COMPRESS: ratio (1 = off)
    // PITCH
    bool fixedPitch = false;
    float transpose = 0.0f;  // semitones, fine included
    int quantize = 0, key = 0;
    float tune = 1.0f;       // how far QUANTIZE pulls: 0 the pitch as played, 1 on the note
    float bend = 1.0f;       // MONO: how much of the playing's pitch moves (bends, vibrato) goes on around the note's centre
    bool pure = false;       // TRACK PURE: each note on its semitone (or the scale's degree), no bend, no vibrato, no drift
    float fixedNote = 48.0f, glideS = 0.02f;
    float rangeLow = 12.0f, rangeHigh = 108.0f;  // RANGE (MIDI notes): octaves folded inside; C0..C8 = off
    // NOTES
    int articulation = 0;    // 0 FOLLOW, 1 NOTES
    bool legato = false;     // NOTES: a change of pitch without an attack glides instead of starting a note
    float attackS = 0.01f, decayS = 0.4f, sustain = 0.8f, noteReleaseS = 0.35f;
    float dynamics = 0.5f;   // NOTES: 0 every note at its attack's level, 1 the playing's level throughout
    std::array<Harmony, 3> harmony{};
    // TABLE, UNISON
    int table = 0;  // factory index, or FactoryTables::count() for the user table
    float position = 0.25f, track = 0.0f, formant = 0.5f, formantShift = 0.0f;
    int voices = 3;
    float detuneCents = 12.0f, wtSpread = 0.15f, width = 0.6f;
    bool freeze = false;
    // DYNAMICS
    float releaseS = 0.12f, gateDb = -60.0f, voiced = 0.5f, threshold = 0.15f;
    float steadyS = 0.04f;  // STEADY: round trips shorter than this are not followed
    // COLOR
    float sub = 0.0f, breath = 0.15f, toneHz = 0.0f, drive = 0.0f;
    float subT = 0.0f, toneT = 1.0f;  // SUB and TONE in their controls' travel (for MOD)
    int breathMode = 0;  // BreathMode
    float breathTone = 0.0f;    // COLOR: -1 darker .. +1 brighter
    float breathFollow = 1.0f;  // COLOR: 1 the noise follows the playing, 0 a steady bed (analog noise floor)
    float breathWidth = 1.0f;   // COLOR: 0 mono .. 1 two independent channels
    float breathSmoothS = 0.0f; // COLOR SMOOTH: the noise's level eased over this (s), its peaks rounded off
    int quality = 1;            // QUALITY: 0 ECO, 1 STANDARD, 2 HIGH, 3 ULTRA (the hop; see prepare)
    float morph = 0.0f;         // MORPH: 0 the table .. 1 the input's own harmonics (and its noise)
    int morphMode = 0;          // MorphMode
    // SOURCE (Source): the table, or the loaded sample (SPECTRAL / SAMPLE, see sample.h).
    int source = 0;
    float sampleStart = 0.0f;  // where each note starts in the sample, 0..1
    float sampleScan = 1.0f;   // SPECTRAL: the timbre's speed through the sample (1 = its own)
    bool sampleLoop = true;
    float sampleEnd = 1.0f;                    // SAMPLE / SPECTRAL: where it stops (fraction), LOOP off
    float loopStart = 0.6f, loopEnd = 0.9f;    // the loop (fractions; the processor sets them from the file)
    float loopXfade = 0.5f;                    // the loop's crossfade (of the longest it can be)
    float fadeInS = 0.0f, fadeOutS = 0.01f;    // SAMPLE: each note's fade in from START, the fade out before END
    // FILTER: model (Filter::Model, 0 = off), response, cutoff, resonance, drive; KEY 0..1:
    // the cutoff follows the synth's note (1: it moves with it, relative to C4); ENV -1..1:
    // the playing's level opens (+) or closes (-) the filter, up to 5 octaves.
    int filterModel = 0, filterMode = 0;
    float filterHz = 2000.0f, filterRes = 0.3f, filterDrive = 0.0f, filterKey = 0.5f, filterEnv = 0.0f;
    // MOD
    std::array<ModSlot, 2> mod{};
    // FX: sends on the synth (0 = off, nothing computed)
    float delayMix = 0.0f, delayS = 0.375f, delayFeedback = 0.35f, delayTone = 0.6f;
    bool delayPingPong = true, delaySync = false;
    float delayBeats = 0.75f;  // SYNC: quarter notes (1/8. by default)
    float reverbMix = 0.0f, reverbSize = 0.6f, reverbDecayS = 3.0f, reverbDamp = 0.4f, reverbPreS = 0.02f;
};

class Engine {
public:
    static constexpr int kMaxVoices = 8;        // UNISON
    static constexpr int kLayerVoices = 16;     // unison x (1 + harmonies), at most
    static constexpr int kGroups = 4;           // the played note and three harmonies
    static constexpr int kLayers = 10;          // POLY: notes at once (MONO uses two)
    static constexpr int kPolyLayerVoices = 6;  // POLY: unison x (1 + harmonies) per note, at most
    static constexpr int kCycle = 1024;

    // QUALITY: how often the input is analysed and the voices rebuilt (the hop). ECO 10.7 ms,
    // STANDARD 5.3 ms, HIGH 2.7 ms, ULTRA 1.3 ms at 48 kHz: the pitch, the formants, the
    // modulations and the notes' decisions follow the playing that much more closely, for as
    // much more CPU. Every duration of the note logic is in time, not in hops.
    static constexpr int kQualities = 4;
    static int hopsPerWindow(int quality) { return 4 << std::clamp(quality, 0, kQualities - 1); }
    void prepare(float sampleRate) { prepare(sampleRate, settings_.quality); }
    void prepare(float sampleRate, int quality) {
        sampleRate_ = sampleRate;
        quality_ = std::clamp(quality, 0, kQualities - 1);
        analyzer_.prepare(sampleRate, hopsPerWindow(quality_));
        stdHop_ = analyzer_.size() / 8;
        filter_.prepare(sampleRate);
        breathCoef_ = 1.0f - std::exp(-1.0f / (0.05f * sampleRate));
        delayFx_.prepare(sampleRate);
        reverbFx_.prepare(sampleRate);
        analyzer_.setThreshold(settings_.threshold);
        analyzer_.setSteady(settings_.steadyS);  // its window is counted in frames: depends on the rate
        hop_ = analyzer_.hop();
        poly_.prepare(sampleRate, hop_);
        invHop_ = 1.0f / float(hop_);
        cycleFft_.prepare(kCycle);
        bins_.assign(size_t(kCycle / 2 + 1), Complex{});
        wave_.assign(size_t(kCycle), 0.0f);
        noiseSize_ = stdHop_ * 4;  // the breath keeps its own frames (4 x 5.3 ms), whatever the QUALITY
        noiseHop_ = stdHop_;
        noiseCount_ = 0;
        noiseFft_.prepare(noiseSize_);
        noiseBins_.assign(size_t(noiseSize_ / 2 + 1), Complex{});
        noiseFrame_.assign(size_t(noiseSize_), 0.0f);
        noiseWindow_.resize(size_t(noiseSize_));
        for (int i = 0; i < noiseSize_; ++i) noiseWindow_[size_t(i)] = 0.5f - 0.5f * std::cos(kTwoPi * float(i) / float(noiseSize_));
        noiseEnvIndex_.resize(size_t(noiseSize_ / 2 + 1));
        for (int k = 0; k <= noiseSize_ / 2; ++k)
            noiseEnvIndex_[size_t(k)] = envIndexOfLog2(std::log2(std::max(1.0f, float(k) * sampleRate / float(noiseSize_))));
        for (auto& o : noiseOla_) o.assign(size_t(noiseSize_), 0.0f);
        noiseShape_.assign(size_t(noiseSize_ / 2 + 1), 0.0f);
        noiseAir_.resize(size_t(noiseSize_ / 2 + 1));
        for (int k = 0; k <= noiseSize_ / 2; ++k) {
            const float f = std::max(1.0f, float(k) * sampleRate / float(noiseSize_));
            // Air: 12 dB/oct high-pass at 900 Hz, +3 dB/oct up to 3 kHz, 24 dB/oct roll-off from 8 kHz (no sting).
            const float hp = std::pow(f / 900.0f, 4.0f), lift = std::sqrt(std::min(f, 3000.0f) / 1000.0f);
            noiseAir_[size_t(k)] = hp / (1.0f + hp) * lift / (1.0f + std::pow(f / 8000.0f, 4.0f));
        }
        color_.prepare(sampleRate);
        residualCoef_ = smoothingCoef(0.005f, sampleRate);
        // The longest latency either mode reports (MONO: half a window; POLY: 45 ms), one sample,
        // and one period of 40 Hz behind it: COLOR's INPUT reads the input a period either side.
        delaySize_ = std::max(latencySamples(true, false), latencySamples(true, true)) + 1 + int(sampleRate / 40.0f) + 4;
        for (auto& d : delay_) d.assign(size_t(delaySize_), 0.0f);
        for (int k = 0; k <= kHarmonics; ++k) log2k_[size_t(k)] = k > 0 ? std::log2(float(k)) : 0.0f;
        attackCoef_ = smoothingCoef(0.001f, sampleRate);
        ampSmoothCoef_ = smoothingCoef(0.006f, sampleRate);
        paramCoef_ = smoothingCoef(0.02f, sampleRate);
        outCoef_ = smoothingCoef(0.15f, sampleRate);
        crestCoef_ = smoothingCoef(0.1f, sampleRate);
        crestReleaseCoef_ = smoothingCoef(0.05f, sampleRate);
        onsetFastAttack_ = smoothingCoef(0.0005f, sampleRate);
        onsetFastRelease_ = smoothingCoef(0.015f, sampleRate);
        onsetSlowCoef_ = smoothingCoef(0.04f, sampleRate);
        onsetPowerCoef_ = smoothingCoef(0.005f, sampleRate);
        onsetStep_ = std::max(1, int(0.0025f * sampleRate));
        onsetHoldoff_ = int(0.06f * sampleRate);
        duckCoef_ = smoothingCoef(0.008f, sampleRate);
        gainCoef_ = smoothingCoef(0.002f, sampleRate);
        // The bend's smoothing: shorter as the hop is (ECO 16 ms .. ULTRA 5 ms).
        static constexpr float kBendS[kQualities] = {0.016f, 0.012f, 0.008f, 0.005f};
        bendCoef_ = smoothingCoef(kBendS[quality_], float(sampleRate) / float(std::max(1, analyzer_.hop())));
        analyzer_.setHarmonicRefine(quality_ >= 2);
        centreDriftCoef_ = smoothingCoef(0.3f, float(sampleRate) / float(std::max(1, analyzer_.hop())));
        reset();
    }

    void reset() {
        analyzer_.reset();
        poly_.reset();
        polyWasOn_ = false;
        for (auto& l : layers_) {
            for (auto& v : l.voices) v = Voice{};
            for (auto& v : l.voices) v.reset();
            l.env = Adsr{};
            l.on = l.live = l.glide = false;
            l.velocity = l.velocityStart = 0.0f;
            l.gainNow = -1.0f;
            l.hasCentre = false;
            l.age = 0;
            l.count = 0;
            l.cap = 1.0e9f;
            l.duck = 1.0f;
            l.damped = false;
            l.key = -1;
            l.levelStart = l.levelEnd = 0.0f;
        }
        current_ = 0;
        for (auto& o : noiseOla_) std::fill(o.begin(), o.end(), 0.0f);
        for (auto& d : delay_) std::fill(d.begin(), d.end(), 0.0f);
        noiseRead_ = 0;
        delayWrite_ = 0;
        hopPos_ = 0;
        peak_ = amp_ = crestPeak_ = crestPower_ = crestPeakAvg_ = 0.0f;
        crest_ = 0.7071f;
        gateStart_ = gateEnd_ = 0.0f;
        voicedStart_ = voicedEnd_ = 1.0f;
        breathStart_ = breathEnd_ = 0.0f;
        color_.reset();
        residualPeriod_ = residualT_ = residualAmt_ = 0.0f;
        noiseFrame0_ = nullptr;
        modGainStart_ = modGainEnd_ = 1.0f;
        subPhase_ = 0.0;
        tone_[0] = tone_[1] = {};
        filter_.reset();
        filterPre_ = filterPost_ = 0.0f;
        filterTick_ = 0;
        filterOct_ = -1.0f;
        filterModelNow_ = -1;
        delayFx_.reset();
        reverbFx_.reset();
        onsetFast_ = onsetPeakAvg_ = onsetPower_ = onsetBefore_ = 0.0f;
        onsetPast_.fill(0.0f);
        onsetPastAt_ = onsetCount_ = 0;
        sampleAttack_ = false;
        sinceOnset_ = 1 << 30;
        onset_ = false;
        pendingHops_ = changeHops_ = quietHops_ = 0;
        for (auto& p : lfoPhase_) p = 0.0f;
        for (auto& r : lfoHold_) r = 0.0f;
        inPeak_ = 0.0f;
        frozen_ = false;
        mixNow_ = settings_.mix;
        outNow_ = settings_.outputGain;
        outLevel_ = 0.0f;
        needsFirstHop_ = true;
    }

    int quality() const { return quality_; }
    bool qualityPending() const { return std::clamp(settings_.quality, 0, kQualities - 1) != quality_; }
    void applyQuality() { if (qualityPending()) prepare(sampleRate_, settings_.quality); }  // allocates: not on the audio thread
    void setSettings(const Settings& s) {
        settings_ = s;
        analyzer_.setThreshold(s.threshold);
        analyzer_.setSteady(s.steadyS);
        releaseCoef_ = smoothingCoef(std::max(0.005f, s.releaseS), sampleRate_);
        inGain_ = dbToGain(std::clamp(s.inputGainDb, -24.0f, 36.0f));
        poly_.setThresholds(s.gateDb, s.polySense);
        for (auto& l : layers_) l.env.set(s.attackS, s.decayS, s.sustain, s.noteReleaseS, sampleRate_);
        colorMode_ = std::clamp(s.breathMode, 0, int(ColorMode::Count) - 1);
        morphNow_ = std::clamp(s.morph, 0.0f, 1.0f);
        breathSmoothCoef_ = s.breathSmoothS > 0.0005f ? smoothingCoef(s.breathSmoothS, sampleRate_) : 1.0f;
        wantResidual_ = ColorNoise::fromInput(colorMode_) || s.morph > 0.0f;
    }
    // The host's tempo, for DELAY SYNC.
    void setTempo(float bpm) {
        bpm_ = std::clamp(bpm, 20.0f, 400.0f);
        readout_.bpm.store(bpm_, std::memory_order_relaxed);
    }
    // The host's position (quarter notes at the block's first sample) and whether it plays:
    // a synced MOD follows the grid while it plays, runs at the tempo when it does not.
    void setTransport(double ppq, bool playing) {
        ppqBlock_ = ppq;
        playing_ = playing;
    }
    // For the measurements only: the attacks restart STEADY (on by default).
    void setRestartOnOnset(bool on) { restartOnOnset_ = on; }
    // Any thread. The audio thread reads the pointer once per hop and is done with it within
    // that hop, so the caller keeps the previous table alive a little longer (see the
    // processor's retired list) and the swap needs no lock and no dropout.
    void setUserTable(const Wavetable* t) { user_.store(t, std::memory_order_release); }
    // The sample (SPECTRAL / SAMPLE): swapped like the user table (the caller keeps the old one alive).
    void setSample(const Sample* s) { sample_.store(s, std::memory_order_release); }
    const Wavetable& table() const {
        if (settings_.source != int(Source::Table) && sampleNow_ != nullptr && sampleNow_->spectral != nullptr) return *sampleNow_->spectral;
        const auto& factory = FactoryTables::get();
        if (settings_.table >= factory.count()) {
            const Wavetable* user = user_.load(std::memory_order_acquire);
            return user != nullptr ? *user : factory.table(0);
        }
        return factory.table(settings_.table);
    }

    // ALIGNED: half an analysis window (MONO), a whole one (POLY: a chord's notes are known
    // about 40 ms after its attack).
    // ALIGNED: MONO, half the analysis window; POLY, the note network's average delay from an attack to its
    // note (45 ms, measured on piano chords: a 20 ms frame, the windows' rise, the computation spread over 6.5 ms).
    int latencySamples(bool aligned, bool poly) const { return !aligned ? 0 : poly ? int(std::lround(0.045 * sampleRate_)) : analyzer_.windowSize() / 2; }
    // POLY's note network (resources/jitmpe/S-s1.safetensors). Without it POLY is silent.
    bool loadPolyModel(const void* data, size_t size) { return poly_.loadModel(data, size); }
    int latencySamples() const { return latencySamples(settings_.aligned, settings_.poly); }

    void process(float* left, float* right, int numSamples) {
        const Settings& s = settings_;
        const int delay = latencySamples();
        const bool poly = s.poly;
        const bool notes = s.articulation == 1 && !poly;
        const int layerCount = poly ? kLayers : 2;
        const bool compress = s.compress > 1.001f;
        const bool fxDelay = s.delayMix > 0.0f || delayMixT_ > 0.0f || !delayFx_.idle();
        const bool fxReverb = s.reverbMix > 0.0f || reverbMixT_ > 0.0f || !reverbFx_.idle();
        sampleNow_ = sample_.load(std::memory_order_acquire);
        const Sample* sm = s.source == int(Source::Sample) ? sampleNow_ : nullptr;  // SAMPLE: the voices read it
        const SampleRegion smRegion = sm != nullptr ? sm->region(s.sampleStart, s.sampleEnd, s.loopStart, s.loopEnd, s.sampleLoop,
                                                                   s.loopXfade, s.fadeInS, s.fadeOutS) : SampleRegion{};
        const double smStep = sm != nullptr ? double(sm->rate) / double(sm->rootHz) : 0.0;  // its samples per cycle of the voice
        blockSample_ = 0;
        for (int n = 0; n < numSamples; ++n, ++blockSample_) {
            const float inL = left[n], inR = right[n];
            const float in = 0.5f * (inL + inR) * inGain_;
            if (poly) {
                NODAL_PROF(PolyPush);
                poly_.push(in);
                // The chord tracker runs half a hop before the synth reads it: the two never
                // share a block (96 kHz, 64 samples: 125 % of the budget together).
                if (hopPos_ == hop_ / 2 && !frozen_) { NODAL_PROF(PolyAnalyse); poly_.analyse(); }
            }
            if (analyzer_.push(in) || needsFirstHop_) hopUpdate();

            // The present: the input, delayed in ALIGNED mode so it meets its own analysis.
            delay_[0][size_t(delayWrite_)] = inL;
            delay_[1][size_t(delayWrite_)] = inR;
            int readAt = delayWrite_ - delay;
            if (readAt < 0) readAt += delaySize_;
            const float dryL = delay_[0][size_t(readAt)], dryR = delay_[1][size_t(readAt)];
            // The input without its note (COLOR INPUT, MORPH's noise): its periodic part cancelled by a
            // comb on its own period, both sides of the sample when the delay allows it (zero phase,
            // notches as deep as the note is steady), else on the period behind.
            float residualL = 0.0f, residualR = 0.0f;
            if (wantResidual_) {
                // The period glides (5 ms) and the comb fades in and out (unpitched: all of the
                // input is noise): a delay that jumps, or a comb that switches, would click.
                const bool pitched = residualPeriod_ > 0.0f;
                if (pitched) residualT_ = residualT_ <= 0.0f ? residualPeriod_ : residualT_ + residualCoef_ * (residualPeriod_ - residualT_);
                residualAmt_ += residualCoef_ * ((pitched ? 1.0f : 0.0f) - residualAmt_);
                const float T = residualT_;
                if (T <= 0.0f) {
                    residualL = dryL, residualR = dryR;
                } else {
                    const auto tap = [&](int ch, float back) {  // the input 'back' samples before the dry one
                        float p = float(readAt) - back;
                        while (p < 0.0f) p += float(delaySize_);
                        while (p >= float(delaySize_)) p -= float(delaySize_);
                        const int i = int(p);
                        const float f = p - float(i);
                        const int j = i + 1 == delaySize_ ? 0 : i + 1;
                        return delay_[size_t(ch)][size_t(i)] + f * (delay_[size_t(ch)][size_t(j)] - delay_[size_t(ch)][size_t(i)]);
                    };
                    // Both sides of the sample when the delay reaches a period ahead (zero phase), else behind.
                    const float m = residualAmt_;
                    if (float(delay) >= T + 2.0f) {
                        const float g = 1.0f - m * (1.0f - 0.8165f);
                        residualL = g * (dryL - m * 0.5f * (tap(0, T) + tap(0, -T)));
                        residualR = g * (dryR - m * 0.5f * (tap(1, T) + tap(1, -T)));
                    } else {
                        const float g = 1.0f - m * (1.0f - 0.7071f);
                        residualL = g * (dryL - m * tap(0, T));
                        residualR = g * (dryR - m * tap(1, T));
                    }
                }
                residualL *= inGain_, residualR *= inGain_;
            }
            if (++delayWrite_ == delaySize_) delayWrite_ = 0;

            // Envelope follower: fast peak, chosen release, then a 6 ms smoother (no ripple).
            // The peak becomes an RMS through the input's own crest factor (over ~100 ms):
            // a sine and a spiky voice both come out at their own RMS.
            const float mono = 0.5f * (dryL + dryR) * inGain_, a = std::abs(mono);
            peak_ += (a > peak_ ? attackCoef_ : releaseCoef_) * (a - peak_);
            crestPeak_ += (a > crestPeak_ ? attackCoef_ : crestReleaseCoef_) * (a - crestPeak_);
            crestPower_ += crestCoef_ * (mono * mono - crestPower_);
            crestPeakAvg_ += crestCoef_ * (crestPeak_ - crestPeakAvg_);
            amp_ += ampSmoothCoef_ * (crest_ * peak_ - amp_);
            inPeak_ = std::max(inPeak_, a);

            // Attacks, loud enough and 60 ms apart: the 5 ms power 4 dB over its lowest of 8..30 ms ago, and
            // the peaks 1.3 x their own 40 ms average. Both measures are the signal against itself: a spiky
            // voice (peaks far over its mean) is not an attack every 60 ms, a steady note is none.
            onsetFast_ += (a > onsetFast_ ? onsetFastAttack_ : onsetFastRelease_) * (a - onsetFast_);
            onsetPeakAvg_ += onsetSlowCoef_ * (onsetFast_ - onsetPeakAvg_);
            onsetPower_ += onsetPowerCoef_ * (mono * mono - onsetPower_);
            if (++onsetCount_ >= onsetStep_) {
                onsetCount_ = 0;
                onsetPastAt_ = (onsetPastAt_ + 1) % int(onsetPast_.size());
                onsetPast_[size_t(onsetPastAt_)] = onsetPower_;
                const int size = int(onsetPast_.size());
                onsetBefore_ = onsetPast_[size_t((onsetPastAt_ + size - 3) % size)];
                for (int k = 4; k <= 12; ++k) onsetBefore_ = std::min(onsetBefore_, onsetPast_[size_t((onsetPastAt_ + size - k) % size)]);
            }
            if (++sinceOnset_ > onsetHoldoff_ && onsetPower_ > 2.5119f * onsetBefore_ + 1.0e-10f
                && onsetFast_ > 1.3f * onsetPeakAvg_ + 1.0e-5f && onsetFast_ > gateLin_) {
                sampleAttack_ = true;  // SAMPLE / SPECTRAL in FOLLOW: the sample starts again
                color_.attack();       // COLOR FLUTE: the chiff
                if (!onset_ && notes) {
                    Layer& held = layers_[size_t(current_)];
                    held.cap = held.gainNow >= 0.0f ? held.gainNow : levelNow_;
                    held.damped = true;
                }
                onset_ = true;
                pendingHops_ = 0;
                sinceOnset_ = 0;
            }

            const float w = std::min(1.0f, float(hopPos_) * invHop_);
            ++hopPos_;
            const float gate = gateStart_ + (gateEnd_ - gateStart_) * w;
            // COMPRESS: the level in dB pulled towards -18 dBFS by the ratio (louder notes down,
            // quieter ones up), the quietest left alone (no noise brought up).
            float followed = amp_;
            if (compress && amp_ > 1.0e-7f) followed = dbToGain(compressDb(gainToDb(amp_)));
            const float level = followed * gate;
            levelNow_ = level;

            float synthL = 0.0f, synthR = 0.0f;
            NODAL_PROF(Sample);
            {
            NODAL_PROF(Voices);
            for (int li = 0; li < layerCount; ++li) {
                Layer& layer = layers_[size_t(li)];
                if (!layer.live) continue;
                float amp = level;
                if (poly) {
                    // POLY: the note's ADSR times its own level (DYNAMICS) or its attack's.
                    const float e = layer.env.next();
                    if (!layer.env.active()) {
                        layer.live = false;
                        continue;
                    }
                    float own = layer.levelStart + (layer.levelEnd - layer.levelStart) * w;
                    if (compress && own > 1.0e-7f) own = dbToGain(compressDb(gainToDb(own)));
                    const float velocity = layer.velocityStart + (layer.velocity - layer.velocityStart) * w;  // no step: no click
                    amp = e * layer.smooth(s.dynamics * own + (1.0f - s.dynamics) * velocity, gainCoef_);
                } else if (notes) {
                    // An attack whose pitch is not known yet: the note sounding now does not take
                    // its loudness (it would play the new attack on its own, wrong, pitch).
                    // A re-attack damps the note it interrupts (a string plucked again), which never
                    // takes the new attack's loudness.
                    layer.duck += (layer.damped ? -duckCoef_ * layer.duck : duckCoef_ * (1.0f - layer.duck));
                    const float e = layer.env.next();
                    if (!layer.env.active()) {
                        layer.live = false;
                        continue;
                    }
                    const float velocity = layer.velocityStart + (layer.velocity - layer.velocityStart) * w;
                    amp = e * layer.duck * layer.smooth(std::min(layer.cap, s.dynamics * level + (1.0f - s.dynamics) * velocity), gainCoef_);
                }
                float l = 0.0f, r = 0.0f;
                if (amp > 1.0e-7f) {
                    if (sm != nullptr) {
                        // MORPH in SAMPLE: the file hands over (equal power, over the first third) to its
                        // spectral twin, the cycle built at the place it reads (its harmonics there),
                        // which morphs towards the input's: no two different sounds crossfaded.
                        const float twin = std::min(1.0f, morphNow_ * 3.0f);
                        const float keep = std::cos(0.5f * kPi * twin), take = std::sin(0.5f * kPi * twin) * kTwinGain;
                        for (int v = 0; v < layer.count; ++v) {
                            Voice& vo = layer.voices[size_t(v)];
                            const float inc = vo.incStart + (vo.incEnd - vo.incStart) * w;
                            const float g = vo.gainStart + (vo.gainEnd - vo.gainStart) * w;
                            float sample = twin < 1.0f ? readSample(vo, *sm, double(inc) * smStep, smRegion) * keep : 0.0f;
                            if (twin >= 1.0f) advanceSample(vo, *sm, double(inc) * smStep, smRegion);
                            if (twin > 0.0f) {
                                const float x = float(vo.phase) * float(kCycle);
                                const int i = std::min(kCycle - 1, int(x));
                                const float t = x - float(i);
                                const float* c = vo.current() + i;
                                const float* p = vo.previous() + i;
                                const float now = hermite(c[0], c[1], c[2], c[3], t), before = hermite(p[0], p[1], p[2], p[3], t);
                                sample += (before + w * (now - before)) * take;
                            }
                            sample *= g;
                            l += sample * vo.panL;
                            r += sample * vo.panR;
                            vo.advance(inc);
                        }
                    } else
                    for (int v = 0; v < layer.count; ++v) {
                        Voice& vo = layer.voices[size_t(v)];
                        const float x = float(vo.phase) * float(kCycle);
                        const int i = std::min(kCycle - 1, int(x));
                        const float t = x - float(i);
                        const float* c = vo.current() + i;
                        const float* p = vo.previous() + i;
                        const float now = hermite(c[0], c[1], c[2], c[3], t);
                        const float before = hermite(p[0], p[1], p[2], p[3], t);
                        const float g = vo.gainStart + (vo.gainEnd - vo.gainStart) * w;
                        const float sample = (before + w * (now - before)) * g;
                        l += sample * vo.panL;
                        r += sample * vo.panR;
                        vo.advance(vo.incStart + (vo.incEnd - vo.incStart) * w);
                    }
                } else {  // silent: keep the oscillators (and the sample) turning, skip the reading
                    for (int v = 0; v < layer.count; ++v) {
                        Voice& vo = layer.voices[size_t(v)];
                        const float inc = vo.incStart + (vo.incEnd - vo.incStart) * w;
                        if (sm != nullptr) advanceSample(vo, *sm, double(inc) * smStep, smRegion);
                        vo.advance(inc);
                    }
                }
                synthL += l * amp;
                synthR += r * amp;
                if (li == current_) subAmp_ = amp;
            }
            }
            const float voicedGain = voicedStart_ + (voicedEnd_ - voicedStart_) * w;
            const float modGain = modGainStart_ + (modGainEnd_ - modGainStart_) * w;
            const float synthGain = voiceNorm_ * voicedGain * modGain;
            synthL *= synthGain;
            synthR *= synthGain;
            // MORPH: the input's own noise comes in with its harmonics (breath, consonants, bow),
            // at the synth's level against the input's, through the unvoiced parts too.
            if (morphNow_ > 0.001f && wantResidual_ && !poly) {  // POLY: a chord has no single period to take out
                const float g = morphNow_ * std::min(4.0f, level / std::max(amp_, 1.0e-6f)) * modGain;
                synthL += residualL * g;
                synthR += residualR * g;
            }
            subNow_ += paramCoef_ * (subGainT_ - subNow_);
            if (subGainT_ > 0.0f || subNow_ > 1.0e-6f) {
                const Voice& v0 = layers_[size_t(current_)].voices[0];
                subPhase_ += 0.5 * double(v0.incStart + (v0.incEnd - v0.incStart) * w);
                if (subPhase_ >= 1.0) subPhase_ -= 1.0;
                const float sub = std::sin(kTwoPi * float(subPhase_)) * subNow_ * subAmp_ * voicedGain * modGain * 1.4142f;
                synthL += sub;
                synthR += sub;
            }

            if (s.filterModel > 0) {
                NODAL_PROF(Filter);
                // The cutoff is worked out every 16 samples (in octaves, smoothed: no zipper).
                if (--filterTick_ <= 0) {
                    filterTick_ = 16;
                    if (s.filterModel != filterModelNow_) { filter_.reset(); filterModelNow_ = s.filterModel; }
                    const float noteHz = std::max(20.0f, layers_[size_t(current_)].voices[0].incEnd * sampleRate_);
                    const float levelDb = gainToDb(std::max(level, 1.0e-6f)), lvl = std::clamp((levelDb + 50.0f) / 50.0f, 0.0f, 1.0f);
                    const float target = std::log2(s.filterHz) + s.filterKey * std::log2(noteHz / 261.63f) + 5.0f * s.filterEnv * lvl + modCutoff_;
                    filterOct_ = filterOct_ < 0.0f ? target : filterOct_ + 0.35f * (target - filterOct_);
                    filter_.set(Filter::Model(std::clamp(s.filterModel, 0, Filter::kModels - 1)), Filter::Mode(std::clamp(s.filterMode, 0, 3)),
                                std::exp2(filterOct_), std::clamp(s.filterRes + modResonance_, 0.0f, 1.0f), s.filterDrive);
                }
                const float pre = synthL * synthL + synthR * synthR;
                synthL = filter_.process(0, synthL);
                synthR = filter_.process(1, synthR);
                // What the filter takes from the synth (energy over ~50 ms): the breath follows it.
                filterPre_ += breathCoef_ * (pre - filterPre_);
                filterPost_ += breathCoef_ * (synthL * synthL + synthR * synthR - filterPost_);
            }
            // BREATH after the FILTER: a dark filter would swallow AIR and WHISPER.
            if (s.breath > 0.0f || breathEnd_ > 0.0f) {
                NODAL_PROF(Noise);
                // After the FILTER, but no louder next to the synth than without it.
                const float through = s.filterModel > 0 && filterPre_ > 1.0e-12f ? std::min(1.0f, std::sqrt(filterPost_ / filterPre_)) : 1.0f;
                const float amount = breathStart_ + (breathEnd_ - breathStart_) * w;
                float nl, nr;
                if (ColorNoise::spectral(colorMode_)) {
                    nl = noiseOla_[0][size_t(noiseRead_)], nr = noiseOla_[1][size_t(noiseRead_)];
                } else {
                    const Voice& v0 = layers_[size_t(current_)].voices[0];
                    ColorNoise::In ci;
                    ci.mode = colorMode_;
                    ci.notePhase = float(v0.phase - std::floor(v0.phase));
                    ci.noteHz = std::max(20.0f, v0.incEnd * sampleRate_);
                    ci.residualL = residualL, ci.residualR = residualR;
                    ci.inputL = dryL * inGain_, ci.inputR = dryR * inGain_;
                    ci.tone = s.breathTone;
                    ci.width = s.breathWidth;
                    ci.smoothS = s.breathSmoothS;
                    color_.next(ci, nl, nr);
                }
                float b;
                if (ColorNoise::fromInput(colorMode_)) {
                    b = amount * through * 4.5f;  // the input's own noise: already at its level, the amount alone
                } else {
                    // FOLLOW: the synth's level, or (0) a steady bed at -24 dBFS while the input plays.
                    const float follow = std::clamp(s.breathFollow, 0.0f, 1.0f);
                    const float bed = 0.063f * std::min(1.0f, gate * 4.0f);
                    b = amount * (follow * level + (1.0f - follow) * bed) * through * 1.4142f;
                }
                // SMOOTH: the level fades in and out (one pole, up to 400 ms) and the noise's own peaks
                // (crackles, pops, bursts, the input's attacks) are rounded off, more as it goes up.
                breathGain_ += breathSmoothCoef_ * (b - breathGain_);
                if (s.breathSmoothS > 0.0005f) {
                    // The knee in the noise's own units: ~0.7 RMS for the made ones, the input's level for its own.
                    const float unit = ColorNoise::fromInput(colorMode_) ? 1.4f * std::max(amp_, 1.0e-5f) : 1.0f;
                    const float knee = unit * (2.8f - 1.6f * std::min(1.0f, s.breathSmoothS / 0.4f));
                    const float ik = 1.0f / knee;
                    nl /= std::sqrt(1.0f + nl * nl * ik * ik);
                    nr /= std::sqrt(1.0f + nr * nr * ik * ik);
                }
                synthL += nl * breathGain_;
                synthR += nr * breathGain_;
            }
            noiseOla_[0][size_t(noiseRead_)] = noiseOla_[1][size_t(noiseRead_)] = 0.0f;
            if (++noiseCount_ >= noiseHop_) {  // the breath's next frame (every 5.3 ms)
                noiseCount_ = 0;
                if ((s.breath > 0.0f || modBreath_ > 0.0f) && noiseFrame0_ != nullptr) addNoise(*noiseFrame0_);
            }
            if (++noiseRead_ == noiseSize_) noiseRead_ = 0;
            if (toneHzNow_ > 0.0f) {
                synthL = tone_[0].process(synthL, toneG_, toneK_);
                synthR = tone_[1].process(synthR, toneG_, toneK_);
            }
            if (driveIn_ > 1.0001f) {
                synthL = std::tanh(synthL * driveIn_) * driveOut_;
                synthR = std::tanh(synthR * driveIn_) * driveOut_;
            }
            // FX: sends; the dry synth stays.
            float wetL = synthL, wetR = synthR;
            if (fxDelay) {
                NODAL_PROF(Delay);
                float dl, dr;
                delayFx_.process(synthL, synthR, dl, dr);
                delayMixNow_ += paramCoef_ * (delayMixT_ - delayMixNow_);
                wetL += delayMixNow_ * dl;
                wetR += delayMixNow_ * dr;
            }
            if (fxReverb) {
                NODAL_PROF(Reverb);
                float rl, rr;
                reverbFx_.process(wetL, wetR, rl, rr);
                reverbMixNow_ += paramCoef_ * (reverbMixT_ - reverbMixNow_);
                wetL += reverbMixNow_ * rl;
                wetR += reverbMixNow_ * rr;
            }

            mixNow_ += paramCoef_ * (std::clamp(s.mix + modMix_, 0.0f, 1.0f) - mixNow_);
            outNow_ += paramCoef_ * (s.outputGain - outNow_);
            float outL = (dryL + mixNow_ * (wetL - dryL)) * outNow_;
            float outR = (dryR + mixNow_ * (wetR - dryR)) * outNow_;
            outL = safety(outL);
            outR = safety(outR);
            outLevel_ += outCoef_ * (std::max(std::abs(outL), std::abs(outR)) - outLevel_);
            left[n] = outL;
            right[n] = outR;
        }
    }

    // Live state for the interface (written once per hop, read on the message thread).
    struct Readout {
        std::atomic<float> f0{0}, confidence{0}, levelDb{-120}, brightness{0}, outLevel{0}, inputDb{-120};
        std::atomic<int> voices{0}, notes{0};      // notes: how many have started (NOTES), for the roll
        std::atomic<float> noteEnv{0};             // the newest note's envelope (1 in FOLLOW)
        std::atomic<float> bpm{120};               // the host's tempo (DELAY SYNC)
        std::array<std::atomic<float>, kMaxVoices> midi{}, position{}, lag{}, gain{};
        std::array<std::atomic<float>, kGroups> groupMidi{}, groupGain{};  // the played note, then each harmony
        std::array<std::atomic<float>, kLayers> polyMidi{}, polyGain{};    // POLY: each note (0 = none)
        std::atomic<int> poly{0};
        std::array<std::atomic<float>, 2> mod{};  // each MOD slot's value now (after AMOUNT; 0 when off)
        std::array<std::atomic<float>, 8> harmonics{};
        std::array<std::atomic<float>, kEnvPoints> env{};
    };
    const Readout& readout() const { return readout_; }
    const Analyzer& analyzer() const { return analyzer_; }

private:
    struct Voice {
        std::array<float, kCycle + 3> a{}, b{};
        bool aIsCurrent = true, started = false;
        double phase = 0.0;
        float incStart = 0.0f, incEnd = 0.0f;
        float gainStart = 0.0f, gainEnd = 0.0f;
        float midi = 60.0f, pos = 0.25f, panL = 1.0f, panR = 1.0f;
        int quantised = -1000, octave = 0;
        double samplePos = 0.0, oldPos = 0.0;  // SAMPLE: where it reads, and where it read before a restart
        double played = 0.0;                   // SAMPLE: how much of the file the note has read (its FADE IN)
        int fadeLeft = 0;                      // SAMPLE: samples left of that crossfade
        void reset() {
            a.fill(0.0f);
            b.fill(0.0f);
            started = false;
            fadeLeft = 0;
        }
        const float* current() const { return aIsCurrent ? a.data() : b.data(); }
        const float* previous() const { return aIsCurrent ? b.data() : a.data(); }
        float* nextSlot() { return aIsCurrent ? b.data() : a.data(); }  // the old cycle, overwritten
        void advance(float inc) {
            phase += double(inc);
            if (phase >= 1.0) phase -= 1.0;
        }
    };
    // A note (NOTES) or the whole line (FOLLOW: layer 0 only): its voices and its envelope.
    struct Layer {
        std::array<Voice, kLayerVoices> voices{};
        std::array<float, kLayerVoices> glideFrom{};
        Adsr env;
        bool on = false;    // held (the playing goes on)
        bool live = false;  // sounding (held or releasing)
        bool glide = false; // its first hop starts from the previous note's pitches (GLIDE)
        float velocity = 0.0f, noteMidi = 60.0f;
        float velocityStart = 0.0f;  // the velocity at the hop's start: it is ramped over the hop like the level
        // The note's gain but its envelope, smoothed over 2 ms: a velocity, a level or a cap that
        // jumps never clicks. Negative: a fresh note, which starts on its target.
        float gainNow = -1.0f;
        // MONO, as MPE: the note's centre (found over its first 40 ms, then drifting slowly) and its
        // bend around it (smoothed; a slip of the tracking far from the centre is not followed).
        float centre = 60.0f, bendNow = 0.0f, bendTarget = 0.0f;
        float pureNote = -1000.0f;  // PURE: the semitone the note plays (it moves only 0.65 st away)
        std::array<float, kInputHarmonics> harm{};  // POLY MORPH: the input's harmonics at this key
        bool hasHarm = false;
        int refineHops = 0, farHops = 0, recentCount = 0;
        bool hasCentre = false;
        std::array<float, 16> recent{};  // FOLLOW: the last 80 ms of voiced pitches, for a new note
        void newCentre(float midi) {
            centre = midi;
            pureNote = std::round(midi);
            bendNow = bendTarget = 0.0f;
            refineHops = 1;
            farHops = recentCount = 0;  // (recent: its 3 last frames, for a step)
            hasCentre = true;
        }
        float smooth(float target, float coef) {
            gainNow = gainNow < 0.0f ? target : gainNow + coef * (target - gainNow);
            return gainNow;
        }
        float cap = 1.0e9f, duck = 1.0f;  // interrupted by an attack: its level held, then faded
        bool damped = false;
        int age = 0, count = 0, unison = 1;
        int key = -1;                         // POLY: its key (MIDI), -1 in MONO
        float levelStart = 0.0f, levelEnd = 0.0f;  // POLY: its own level, ramped over the hop
        bool restart = false;                 // SAMPLE / SPECTRAL: an attack, the sample starts again
        float scan = 0.0f, scanDir = 1.0f;    // SPECTRAL: where the note is in the sample (0..1)
    };

    struct Svf {  // TPT state-variable low-pass
        float s1 = 0.0f, s2 = 0.0f;
        float process(float x, float g, float k) {
            const float hp = (x - (k + g) * s1 - s2) / (1.0f + g * (g + k));
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return lp;
        }
    };

    static float safety(float x) {  // transparent under 0.9, never over 1.0
        const float a = std::abs(x);
        if (a <= 0.9f) return x;
        return std::copysign(0.9f + 0.1f * std::tanh((a - 0.9f) * 10.0f), x);
    }
    // COMPRESS in dB: above -40 dBFS, pulled towards -18 by the ratio; from -40 down to -70
    // the shift fades out (silence and noise stay where they are).
    float compressDb(float db) const {
        const float r = settings_.compress;
        if (db > -40.0f) return -18.0f + (db + 18.0f) / r;
        const float shift = 22.0f - 22.0f / r;  // the shift at -40, continuous
        return db + shift * std::clamp((db + 70.0f) / 30.0f, 0.0f, 1.0f);
    }

    static bool inScale(int quantize, int note, int key) {
        static const auto masks = [] {
            std::array<uint16_t, kScaleCount> m{};
            for (int s = 0; s < kScaleCount; ++s)
                for (const int degree : scaleDegrees(s))
                    if (degree >= 0) m[size_t(s)] |= uint16_t(1u << degree);
            return m;
        }();
        const int degree = ((note - key) % 12 + 12) % 12;
        return (masks[size_t(std::clamp(quantize, 0, kScaleCount - 1))] >> degree) & 1;
    }
    // RANGE: the note moved by whole octaves into [low, high] (an octave wide at least, so
    // every note has a place). The octave sticks while the note stays within a semitone of
    // the range, so a note on an edge does not flip back and forth; when it has to change,
    // the placement nearest the voice's last note wins: no jump that is not needed. With a
    // one-octave range an octave slip of the input never reaches the synth.
    float fold(Voice& v, float midi) const {
        const Settings& s = settings_;
        float lo = std::min(s.rangeLow, s.rangeHigh), hi = std::max(s.rangeLow, s.rangeHigh);
        if (lo <= 12.0f && hi >= 108.0f) {
            v.octave = 0;
            return midi;
        }
        if (hi - lo < 12.0f) hi = lo + 12.0f;
        const float kept = midi + 12.0f * float(v.octave);
        if (v.started && kept >= lo - 1.0f && kept <= hi + 1.0f) return kept;
        const int kMin = int(std::ceil((lo - midi) / 12.0f)), kMax = int(std::floor((hi - midi) / 12.0f));
        const float reference = v.started ? v.midi : 0.5f * (lo + hi);
        int best = kMin;
        for (int k = kMin + 1; k <= kMax; ++k)
            if (std::abs(midi + 12.0f * float(k) - reference) < std::abs(midi + 12.0f * float(best) - reference)) best = k;
        v.octave = best;
        return midi + 12.0f * float(best);
    }
    float quantise(Voice& v, float midi) const {
        const Settings& s = settings_;
        if (s.quantize <= 0) return midi;
        // Hysteresis: stay on the current note until the input is clearly nearer another.
        if (v.quantised > -1000 && inScale(s.quantize, v.quantised, s.key) && std::abs(midi - float(v.quantised)) < 0.65f) return float(v.quantised);
        const int centre = int(std::lround(midi));
        int best = centre;
        float bestDistance = 1.0e9f;
        for (int d = -6; d <= 6; ++d) {
            const int note = centre + d;
            if (!inScale(s.quantize, note, s.key)) continue;
            const float distance = std::abs(midi - float(note));
            if (distance < bestDistance) bestDistance = distance, best = note;
        }
        v.quantised = best;
        return float(best);
    }

    // A new note on the other layer; the one sounding now releases under it.
    void startNote(float midi, float velocity) {
        Layer& old = layers_[size_t(current_)];
        const bool glideFromOld = settings_.glideS > 0.0005f && old.live;
        if (old.live) {
            old.on = false;
            old.env.release();
        }
        current_ = 1 - current_;
        Layer& l = layers_[size_t(current_)];
        // Playing fast, the other layer may still be releasing: it is taken over from where it
        // is (its level and its phases go on, only the pitch moves: no click).
        const bool stillSounding = l.live && l.env.value > 1.0e-4f;
        l.glide = glideFromOld;
        for (int v = 0; v < kLayerVoices; ++v) {
            Voice& vo = l.voices[size_t(v)];
            l.glideFrom[size_t(v)] = old.voices[size_t(v)].started ? old.voices[size_t(v)].midi : midi;
            vo.quantised = -1000;
            if (stillSounding && vo.started) continue;
            vo.started = false;
            vo.phase = rng_.uniform();  // free-running oscillators: no two notes start alike
        }
        l.env.value = stillSounding ? l.env.value * l.duck : 0.0f;  // its damping folded into the envelope
        l.env.start();
        l.on = l.live = true;
        l.cap = 1.0e9f;
        l.duck = 1.0f;
        l.damped = false;
        l.velocity = velocity;
        if (!stillSounding) l.velocityStart = velocity, l.gainNow = -1.0f;
        l.noteMidi = midi;
        l.newCentre(midi);
        l.age = 0;
        l.restart = true;
        readout_.notes.store(readout_.notes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }

    // The note logic (NOTES), once per hop.
    void noteLogic(const Frame& frame, float hopLevel) {
        const Settings& s = settings_;
        Layer& cur = layers_[size_t(current_)];
        if (!cur.live) cur.on = false;  // coming from FOLLOW, or a note that has died out
        const bool voiced = frame.confidence >= 0.5f || s.fixedPitch;
        const bool loud = hopLevel > 1.4f * gateLin_;
        const float midi = frame.midi;
        if (cur.on) {
            ++cur.age;
            if (cur.age < H(6)) cur.velocity = std::max(cur.velocity, hopLevel);  // the attack's peak (first 30 ms)
        }
        // An attack: wait until the pitch is known (a new pitch, or two hops for a repeated
        // note), so the note never starts on the previous pitch. Unvoiced for 40 ms: give up.
        if (onset_) {
            ++pendingHops_;
            // A repeated note: half an analysis window (4 hops) for the frames to hold only it.
            if (voiced && loud && (!cur.on || std::abs(midi - cur.noteMidi) > 0.5f || pendingHops_ >= H(4))) {
                startNote(midi, hopLevel);
                onset_ = false;
                changeHops_ = quietHops_ = 0;
                return;
            }
            if (pendingHops_ > H(8)) {  // no note after all: the one sounding comes back
                onset_ = false;
                cur.cap = 1.0e9f;
                cur.damped = false;
            }
        }
        if (cur.on) {
            // A new pitch held for two hops without an attack: a new note (or a glide, LEGATO).
            // (FIXED: the synth's pitch does not move, only attacks start notes.)
            if (voiced && !s.fixedPitch && std::abs(midi - cur.noteMidi) > 0.8f) {
                if (s.legato) cur.noteMidi = midi, cur.newCentre(midi), changeHops_ = 0;
                else if (++changeHops_ >= H(2)) {
                    startNote(midi, std::max(hopLevel, 0.7f * cur.velocity));
                    changeHops_ = 0;
                    return;
                }
            } else {
                changeHops_ = 0;
            }
            // The playing stops (quiet, or unpitched for 20 ms): the note releases.
            quietHops_ = (!loud || (!voiced && s.voiced > 0.5f)) ? quietHops_ + 1 : 0;
            if (quietHops_ > H(3)) {
                cur.on = false;
                cur.env.release();
            }
        } else if (voiced && loud && !onset_) {
            startNote(midi, hopLevel);  // a note that swells in without an attack
        }
    }

    // MONO, once per hop, as an MPE controller does: the note keeps a centre and the playing's
    // pitch only bends it. The centre is the mean of its first 40 ms (the attack's first frames are
    // rough), then follows the playing's drift over ~300 ms. Far from it (1.5 st) for less than
    // 15 ms: a slip of the tracking (an octave, a fifth), not followed. In FOLLOW the centre moves
    // to a new note when the median of the last 80 ms is 0.6 st away (a vibrato's median stays on
    // its note), or at once when far away for 15 ms; in NOTES the note logic starts the new note.
    // BEND: how much of the bend reaches the synth.
    void centreLogic(Layer& l, const Frame& f, bool follow) {
        if (!l.hasCentre) l.newCentre(f.midi);
        const bool voiced = f.confidence >= 0.5f;
        if (voiced) {
            // The analyser's STEADY has already dropped the slips (an octave, a fifth for a few ms):
            // what is left is the playing. A step: the last 3 frames agree (within a quarter tone)
            // away from the centre. FOLLOW takes it as a new note at once (as before the centre);
            // NOTES in a note's first 40 ms (its start was read wrong), later only out of the bend's
            // reach (a note slurred with no attack). Anything else bends the note around its centre.
            const bool early = l.refineHops < H(8);
            const float dev = f.midi - l.centre;
            const int ring = int(l.recent.size()), k = H(1);  // 3 frames 5.3 ms apart, whatever the hop
            l.recent[size_t(l.recentCount++ % ring)] = f.midi;
            bool step = false;
            float mean = f.midi;
            if (l.recentCount >= 2 * k + 1) {
                const int at = l.recentCount - 1;
                const float a = l.recent[size_t(at % ring)], b = l.recent[size_t((at - k) % ring)], c = l.recent[size_t((at - 2 * k) % ring)];
                mean = (a + b + c) / 3.0f;
                step = std::max({a, b, c}) - std::min({a, b, c}) < 0.5f && std::abs(mean - l.centre) > (early ? 0.35f : follow ? 0.7f : 1.5f);
            }
            if (follow && std::abs(dev) > 1.5f) {
                l.newCentre(f.midi);
            } else if (step) {
                l.newCentre(mean);
            } else if (std::abs(dev) <= 1.5f) {
                l.centre += (early ? 1.0f / float(++l.refineHops) : centreDriftCoef_) * dev;
                l.bendTarget = std::clamp(f.midi - l.centre, -1.5f, 1.5f);
            }
        }
        l.bendNow += bendCoef_ * (l.bendTarget - l.bendNow);
    }

    // POLY, once per hop: the tracker's keys become notes. A key struck: a note on a free layer
    // (or the same key struck again: its envelope starts again from where it is; no layer
    // free: the quietest releasing one, else the quietest one). A key gone: its note releases.
    void polyLogic() {
        const Settings& s = settings_;
        const bool scale = s.quantize > 1;  // a scale (not Off, not Chromatic): keys outside it are not played
        for (int li = 0; li < kLayers; ++li) {
            Layer& l = layers_[size_t(li)];
            l.levelStart = l.levelEnd;
            if (!l.live) continue;
            const auto& k = poly_.key(l.key);
            if (l.on && !k.on) {
                l.on = false;
                l.env.release();
            }
            if (l.on) {
                l.levelEnd = k.level;
                if (++l.age < H(12)) l.velocity = std::max(l.velocity, k.level);  // the attack's peak (60 ms)
            }
        }
        for (int m = PolyTracker::kLow; m <= PolyTracker::kHigh; ++m) {
            const auto& k = poly_.key(m);
            if (!k.attack || (scale && !inScale(s.quantize, m, s.key))) continue;
            int slot = -1;
            for (int li = 0; li < kLayers; ++li)
                if (layers_[size_t(li)].live && layers_[size_t(li)].key == m) slot = li;
            const bool again = slot >= 0;
            if (!again) {
                float quietest = 1.0e9f;
                for (int li = 0; li < kLayers && slot < 0; ++li)
                    if (!layers_[size_t(li)].live) slot = li;
                for (int pass = 0; pass < 2 && slot < 0; ++pass)
                    for (int li = 0; li < kLayers; ++li) {
                        const Layer& l = layers_[size_t(li)];
                        if (pass == 0 && l.on) continue;  // first the releasing ones
                        const float loud = l.env.value * std::max(l.levelEnd, l.velocity);
                        if (loud < quietest) quietest = loud, slot = li;
                    }
                if (slot < 0) continue;
            }
            Layer& l = layers_[size_t(slot)];
            // No layer free: the one taken over goes on from where it is (its level and its phases;
            // only the pitch moves), as in MONO: cut to silence, it would click.
            const bool takenOver = !again && l.live && l.env.value > 1.0e-4f;
            if (!again && !takenOver) {
                for (int v = 0; v < kLayerVoices; ++v) {
                    Voice& vo = l.voices[size_t(v)];
                    vo.started = false;
                    vo.quantised = -1000;
                    vo.phase = rng_.uniform();  // free-running oscillators: no two notes start alike
                }
                l.env.value = 0.0f;
                l.levelStart = 0.0f;
            }
            l.env.start();
            l.on = l.live = true;
            l.glide = false;
            l.key = m;
            l.noteMidi = float(m);
            l.velocity = k.level;
            if (!again && !takenOver) l.velocityStart = k.level, l.gainNow = -1.0f;
            if (takenOver)
                for (auto& vo : l.voices) vo.quantised = -1000;
            l.levelEnd = k.level;
            l.age = 0;
            l.restart = true;
            readout_.notes.store(readout_.notes.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        }
        // The lowest note sounding leads (SUB, the filter's KEY, the breath, the readout).
        int lowest = -1;
        for (int li = 0; li < kLayers; ++li) {
            const Layer& l = layers_[size_t(li)];
            if (l.live && (lowest < 0 || l.noteMidi < layers_[size_t(lowest)].noteMidi)) lowest = li;
        }
        if (lowest >= 0) current_ = lowest;
    }

    void hopUpdate() {
        NODAL_PROF(Hop);
        const Settings& s = settings_;
        const bool first = needsFirstHop_;
        needsFirstHop_ = false;
        hopPos_ = 0;
        const float hopsPerSecond = sampleRate_ / float(hop_);
        const Frame& newest = analyzer_.frame(0);
        if (s.freeze && !frozen_) frozenFrame_ = newest;
        frozen_ = s.freeze;
        const Frame& lead = frozen_ ? frozenFrame_ : newest;
        gateLin_ = dbToGain(s.gateDb);
        const bool poly = s.poly;
        const bool notes = s.articulation == 1 && !poly;

        // An attack heard: the pitch's median starts again (a real leap is followed at once).
        if (onset_ && !onsetSeen_ && restartOnOnset_) analyzer_.restartSteady();
        onsetSeen_ = onset_;

        // MOD: each slot's value, then its destination's sum.
        modPitch_ = modPosition_ = modCutoff_ = modResonance_ = modFormant_ = modDrive_ = modBreath_ = modDetune_ = 0.0f;
        modSpread_ = modWidth_ = modImprint_ = modSub_ = modTone_ = modPan_ = modMix_ = modDelayMix_ = modDelayFb_ = modReverbMix_ = 0.0f;
        float modLevel = 0.0f;
        for (int m = 0; m < 2; ++m) {
            const ModSlot& slot = s.mod[size_t(m)];
            if (slot.source == 0 || slot.target == 0 || slot.amount == 0.0f) {
                readout_.mod[size_t(m)].store(0.0f, std::memory_order_relaxed);
                continue;
            }
            float& ph = lfoPhase_[size_t(m)];
            const float before = ph;
            if (slot.sync) {
                const double beats = std::max(1.0 / 64.0, double(slot.beats));
                if (playing_) {  // on the grid: the phase is where the host's position puts it
                    const double ppq = ppqBlock_ + double(blockSample_) * double(bpm_) / (60.0 * double(sampleRate_));
                    const double cycles = ppq / beats;
                    ph = float(cycles - std::floor(cycles));
                } else {
                    ph += float(double(bpm_) / (60.0 * beats)) / hopsPerSecond;
                }
            } else {
                ph += std::clamp(slot.rateHz, 0.01f, 40.0f) / hopsPerSecond;
            }
            if (ph >= 1.0f) ph -= std::floor(ph);
            if (ph < before) lfoHold_[size_t(m)] = rng_.bipolar();  // RANDOM: a new value each cycle
            float v = 0.0f;
            switch (ModSource(std::clamp(slot.source, 0, kModSources - 1))) {
                case ModSource::Off: break;
                case ModSource::Sine: v = std::sin(kTwoPi * ph); break;
                case ModSource::Triangle: v = 1.0f - 4.0f * std::abs(ph - 0.5f); break;
                case ModSource::Saw: v = 2.0f * ph - 1.0f; break;
                case ModSource::Square: v = ph < 0.5f ? 1.0f : -1.0f; break;
                case ModSource::Random: v = lfoHold_[size_t(m)]; break;
                case ModSource::NoteEnv: v = notes || poly ? layers_[size_t(current_)].env.value : 1.0f; break;
                case ModSource::Level: v = std::clamp((gainToDb(std::max(levelNow_, 1.0e-6f)) + 50.0f) / 50.0f, 0.0f, 1.0f); break;
                case ModSource::Brightness: v = lead.brightness; break;
            }
            v *= slot.amount;
            readout_.mod[size_t(m)].store(v, std::memory_order_relaxed);
            switch (ModTarget(std::clamp(slot.target, 0, kModTargets - 1))) {
                case ModTarget::None: break;
                case ModTarget::Pitch: modPitch_ += 2.0f * v; break;       // +-2 semitones
                case ModTarget::Position: modPosition_ += 0.5f * v; break;
                case ModTarget::Cutoff: modCutoff_ += 4.0f * v; break;     // +-4 octaves
                case ModTarget::Resonance: modResonance_ += 0.5f * v; break;
                case ModTarget::Formant: modFormant_ += 12.0f * v; break;  // +-12 semitones
                case ModTarget::Level: modLevel += v; break;
                case ModTarget::Drive: modDrive_ += v; break;
                case ModTarget::Breath: modBreath_ += v; break;
                case ModTarget::Detune: modDetune_ += 50.0f * v; break;    // +-50 cents
                case ModTarget::Spread: modSpread_ += v; break;
                case ModTarget::Width: modWidth_ += v; break;
                case ModTarget::Imprint: modImprint_ += v; break;
                case ModTarget::Sub: modSub_ += v; break;
                case ModTarget::Tone: modTone_ += v; break;
                case ModTarget::Pan: modPan_ += v; break;
                case ModTarget::Mix: modMix_ += v; break;
                case ModTarget::DelayMix: modDelayMix_ += v; break;
                case ModTarget::DelayFeedback: modDelayFb_ += v; break;
                case ModTarget::ReverbMix: modReverbMix_ += v; break;
            }
        }
        modGainStart_ = modGainEnd_;
        modGainEnd_ = std::clamp(1.0f + 0.9f * modLevel, 0.0f, 2.0f);

        // Global gains, ramped over the hop.
        crest_ = crestPeakAvg_ > 1.0e-6f ? std::clamp(std::sqrt(crestPower_) / crestPeakAvg_, 0.25f, 0.7071f) : 0.7071f;
        const float ampDb = gainToDb(amp_);
        const float g = std::clamp((ampDb - s.gateDb) / 6.0f + 1.0f, 0.0f, 1.0f);
        gateStart_ = gateEnd_;
        gateEnd_ = g * g;
        const float periodic = std::clamp((lead.confidence - 0.55f) / 0.35f, 0.0f, 1.0f);
        voicedStart_ = voicedEnd_;
        voicedEnd_ = notes || poly ? 1.0f : 1.0f - s.voiced * (1.0f - periodic);  // NOTES: unpitched sounds end the note instead
        breathStart_ = breathEnd_;
        // A flute breathes under every note; a voice mostly between them.
        // The analog noises and the input's own are there all along (FOLLOW sets how they move).
        const float steady = colorMode_ == int(BreathMode::Flute)  ? 0.75f
                           : colorMode_ == int(BreathMode::Air)    ? 0.5f
                           : colorMode_ == int(BreathMode::Whisper) ? 0.35f
                                                                    : 1.0f;
        // A touch, not a layer: the control in dB (40 dB of travel, even all along), about -10 dB
        // under the synth at 100 %, -30 dB at 50 %, faded to nothing over the first 5 %.
        const float breath = std::clamp(s.breath + modBreath_, 0.0f, 1.0f);
        breathEnd_ = breathCurve(breath) * (steady + (1.0f - steady) * (1.0f - periodic));
        if (first) gateStart_ = gateEnd_, voicedStart_ = voicedEnd_, breathStart_ = breathEnd_, modGainStart_ = modGainEnd_;

        // The modulated controls (in their own travel, as the interface shows them).
        // SPECTRAL / SAMPLE: the file's own timbre, untouched (MORPH brings the input's in).
        formantNow_ = s.source == int(Source::Table) ? std::clamp(s.formant + modImprint_, 0.0f, 1.0f) : 0.0f;
        {
            const float t = modSub_ != 0.0f ? std::clamp(s.subT + modSub_, 0.0f, 1.0f) : s.subT;
            subGainT_ = modSub_ == 0.0f ? s.sub : t <= 0.0f ? 0.0f : std::pow(10.0f, (-36.0f + 36.0f * t) / 20.0f);
            const float u = std::clamp(s.toneT + modTone_, 0.0f, 1.0f);
            toneHzNow_ = modTone_ == 0.0f ? s.toneHz : u >= 1.0f ? 0.0f : 200.0f * std::pow(100.0f, u);
        }
        delayMixT_ = std::clamp(s.delayMix + modDelayMix_, 0.0f, 1.0f);
        reverbMixT_ = std::clamp(s.reverbMix + modReverbMix_, 0.0f, 1.0f);
        if (first) subNow_ = subGainT_, delayMixNow_ = delayMixT_, reverbMixNow_ = reverbMixT_;

        // Output stage coefficients.
        if (toneHzNow_ > 0.0f) {
            toneG_ = std::tan(kPi * std::min(toneHzNow_, 0.45f * sampleRate_) / sampleRate_);
            toneK_ = 1.4142f;
        }
        const float drive = std::clamp(s.drive + modDrive_, 0.0f, 1.0f);
        driveIn_ = 1.0f + 15.0f * drive * drive;
        driveOut_ = 1.0f / std::sqrt(driveIn_);
        if (delayMixT_ > 0.0f)
            delayFx_.set(s.delaySync ? s.delayBeats * 60.0f / bpm_ : s.delayS, std::clamp(s.delayFeedback + 0.95f * modDelayFb_, 0.0f, 0.95f),
                         s.delayPingPong, s.delayTone);
        if (reverbMixT_ > 0.0f) reverbFx_.set(s.reverbSize, s.reverbDecayS, s.reverbDamp, s.reverbPreS);

        // The level this hop (for the notes' velocity and their end).
        const float hopLevel = levelNow_;
        for (auto& l : layers_) l.velocityStart = l.velocity;
        if (poly != polyWasOn_) {  // MONO <-> POLY: the layers start again
            for (auto& l : layers_) l.live = l.on = false, l.key = -1;
            current_ = 0;
            polyWasOn_ = poly;
        }
        if (poly) {
            if (!frozen_) polyLogic();
            onset_ = false;
        } else if (notes) {
            noteLogic(lead, hopLevel);
        } else {
            // FOLLOW: one line, always there.
            Layer& l0 = layers_[0];
            layers_[1].live = layers_[1].on = false;  // a note left from NOTES would play at the playing's level
            if (!l0.live || current_ != 0) {
                current_ = 0;
                l0.live = l0.on = true;
                l0.glide = false;
                l0.restart = true;
            }
            if (sampleAttack_) l0.restart = true;  // FOLLOW: an attack starts the sample again
            onset_ = false;
        }
        sampleAttack_ = false;
        if (!poly && !s.fixedPitch) centreLogic(layers_[size_t(current_)], lead, !notes);
        readout_.inputDb.store(gainToDb(std::max(inPeak_, 1.0e-6f)), std::memory_order_relaxed);
        inPeak_ = 0.0f;

        // Voices: the played note and each harmony, UNISON copies of each, at most 16.
        int groups = 1;
        std::array<int, kGroups> groupOf{0, 0, 0, 0};  // group slot -> harmony index + 1 (0 = the played note)
        for (int h = 0; h < 3; ++h)
            if (s.harmony[size_t(h)].on) groupOf[size_t(groups++)] = h + 1;
        const int unison = std::clamp(std::min(s.voices, (poly ? kPolyLayerVoices : kLayerVoices) / groups), 1, kMaxVoices);
        float norm = 1.0f;
        for (int gi = 1; gi < groups; ++gi) norm += s.harmony[size_t(groupOf[size_t(gi)] - 1)].level * s.harmony[size_t(groupOf[size_t(gi)] - 1)].level;
        voiceNorm_ = 1.0f / std::sqrt(float(unison) * norm);

        const float glideCoef = smoothingCoef(s.glideS, hopsPerSecond);
        const float posCoef = smoothingCoef(0.03f, hopsPerSecond);
        static constexpr float kPan[kMaxVoices] = {-1.0f, 1.0f, -0.3f, 0.45f, -0.7f, 0.8f, 0.1f, -0.5f};
        const Wavetable& t = table();
        const Sample* smHop = s.source != int(Source::Table) ? sampleNow_ : nullptr;
        const float detune = std::max(0.0f, s.detuneCents + modDetune_);

        const float polyDetune = s.pure ? 0.0f : (1.0f - std::clamp(s.tune, 0.0f, 1.0f)) * poly_.tuningCents() * 0.01f;  // TUNE < 1: the instrument's own tuning
        for (int li = 0; li < (poly ? kLayers : 2); ++li) {
            Layer& layer = layers_[size_t(li)];
            if (!layer.live) continue;
            // PURE: the semitone moves only when the centre is 0.65 st away (no flicker between two).
            if (!poly && (layer.pureNote < -100.0f || std::abs(layer.centre - layer.pureNote) > 0.65f)) layer.pureNote = std::round(layer.centre);
            // POLY MORPH: this key's own harmonics in the input.
            if (poly && morphNow_ > 0.001f && layer.on)
                layer.hasHarm = analyzer_.harmonicsAt(midiToHz(float(layer.key) + poly_.tuningCents() * 0.01f),
                                                      layer.hasHarm ? layer.harm.data() : nullptr, layer.harm.data()) || layer.hasHarm;
            const int count = groups * unison;
            if (count != layer.count || unison != layer.unison) {
                for (int v = layer.count; v < count; ++v) {  // new voices start fresh
                    Voice& nv = layer.voices[size_t(v)];
                    nv.started = false;
                    nv.phase = rng_.uniform();
                    nv.gainEnd = 0.0f;
                }
                layer.count = count;
                layer.unison = unison;
            }
            lastBuilt_ = {};
            // SPECTRAL: the note's place in the sample, at the sample's speed (x SCAN); with LOOP it
            // goes back and forth through the loop.
            if (smHop != nullptr) {
                if (layer.restart) {
                    layer.scan = s.sampleStart;  // START, then SCAN through the sound
                    layer.scanDir = 1.0f;
                } else if (s.source == int(Source::Spectral)) {
                    layer.scan += layer.scanDir * s.sampleScan * float(hop_) / sampleRate_ * smHop->rate / float(std::max(1, smHop->length));
                    const float a = std::min(s.loopStart, s.loopEnd), b = std::max(s.loopStart, s.loopEnd);
                    if (!s.sampleLoop || b - a < 0.002f) layer.scan = std::min(layer.scan, std::max(s.sampleStart, s.sampleEnd));
                    else if (layer.scanDir > 0.0f && layer.scan > b) layer.scan = std::max(a, 2.0f * b - layer.scan), layer.scanDir = -1.0f;
                    else if (layer.scanDir < 0.0f && layer.scan < a) layer.scan = std::min(b, 2.0f * a - layer.scan), layer.scanDir = 1.0f;
                }
            }
            // A note releasing under a newer one keeps its pitch and its last cycle: it must not
            // follow the new note.
            if (notes && li != current_) {
                layer.restart = false;
                for (int v = 0; v < layer.count; ++v) {
                    Voice& vo = layer.voices[size_t(v)];
                    vo.incStart = vo.incEnd;
                    vo.gainStart = vo.gainEnd;
                    std::copy(vo.current(), vo.current() + kCycle + 3, vo.nextSlot());
                    vo.aIsCurrent = !vo.aIsCurrent;
                }
                continue;
            }
            for (int v = 0; v < count; ++v) {
                Voice& vo = layer.voices[size_t(v)];
                const int gi = v / unison, u = v % unison;
                const int h = groupOf[size_t(gi)] - 1;  // -1: the played note
                const float spread = unison > 1 ? 2.0f * float(u) / float(unison - 1) - 1.0f : 0.0f;
                const Frame& frame = lead;

                // Pitch: tracked (or fixed), transposed (+ the harmony's interval), folded into
                // RANGE, pulled towards the scale by TUNE, glided, modulated, detuned.
                float raw = poly ? layer.noteMidi + polyDetune + s.transpose
                          : s.fixedPitch ? s.fixedNote
                          : s.pure ? layer.pureNote + s.transpose
                          : layer.centre + std::clamp(s.bend, 0.0f, 1.0f) * layer.bendNow + s.transpose;
                if (h >= 0) raw += s.harmony[size_t(h)].semitones;
                float target = raw;
                if (poly) {
                    // A key is a key: folded into RANGE; only a harmony is snapped to the scale.
                    const float folded = fold(vo, raw);
                    target = folded;
                    if (h >= 0 && s.quantize > 0) {
                        const float snapped = quantise(vo, folded - 0.15f * std::copysign(1.0f, s.harmony[size_t(h)].semitones));
                        target = folded + std::clamp(s.tune, 0.0f, 1.0f) * (snapped - folded);
                    }
                } else if (!s.fixedPitch) {
                    const float folded = fold(vo, raw);
                    // A harmony out of the scale goes to the nearer degree; between two, towards the
                    // played note (a third is major or minor, as the key says).
                    const float lean = h >= 0 && s.quantize > 0 ? -0.15f * std::copysign(1.0f, s.harmony[size_t(h)].semitones) : 0.0f;
                    const float snapped = quantise(vo, folded + lean);
                    target = folded + (s.pure ? 1.0f : std::clamp(s.tune, 0.0f, 1.0f)) * (snapped - folded);  // PURE: on the degree
                } else if (h >= 0 && s.quantize > 0) {
                    target = quantise(vo, raw - 0.15f * std::copysign(1.0f, s.harmony[size_t(h)].semitones));
                }
                if (!vo.started) vo.midi = layer.glide ? layer.glideFrom[size_t(v)] : target;
                if (vo.started || layer.glide) vo.midi += glideCoef * (target - vo.midi);
                const float hz = std::clamp(midiToHz(vo.midi + modPitch_ + spread * detune * 0.01f), 8.0f, 0.45f * sampleRate_);
                const float inc = hz / sampleRate_;
                vo.incStart = vo.started ? vo.incEnd : inc;
                vo.incEnd = inc;

                // Table position: the knob, the input's brightness (TRACK), the unison spread.
                float pos = s.position + s.track * (frame.brightness - 0.5f) + 0.5f * std::clamp(s.wtSpread + modSpread_, 0.0f, 1.0f) * spread + modPosition_;
                if (smHop != nullptr && s.source == int(Source::Spectral))  // SPECTRAL: the note's time in the sample
                    pos = layer.scan + 0.5f * std::clamp(s.wtSpread + modSpread_, 0.0f, 1.0f) * spread * 0.2f + modPosition_;
                if (smHop != nullptr && s.source == int(Source::Sample)) {
                    // SAMPLE: an attack starts it again from START, the old reading fading out (no click).
                    if (layer.restart || !vo.started) {
                        if (vo.started) vo.oldPos = vo.samplePos, vo.fadeLeft = kSampleFade;
                        else vo.fadeLeft = 0;
                        vo.samplePos = double(std::clamp(s.sampleStart, 0.0f, 1.0f)) * double(std::max(0, smHop->length - 1));
                        vo.played = 0.0;
                    }
                    pos = float(vo.samplePos / double(std::max(1, smHop->length)));  // the timbre there (the plate, the drawing)
                }
                pos = std::clamp(pos, 0.0f, 1.0f);
                vo.pos = vo.started ? vo.pos + posCoef * (pos - vo.pos) : pos;

                const float uniPan = kPan[u] * std::clamp(s.width + modWidth_, 0.0f, 1.0f) * (unison > 1 ? 1.0f : 0.0f);
                const float pan = std::clamp(uniPan + (h >= 0 ? s.harmony[size_t(h)].pan : 0.0f) + modPan_, -1.0f, 1.0f);
                vo.panL = 1.4142f * std::cos(0.25f * kPi * (pan + 1.0f));
                vo.panR = 1.4142f * std::sin(0.25f * kPi * (pan + 1.0f));
                const float gain = h >= 0 ? s.harmony[size_t(h)].level : 1.0f;
                vo.gainStart = vo.started ? vo.gainEnd : gain;
                vo.gainEnd = gain;

                const float* inputHarm = poly ? (layer.hasHarm ? layer.harm.data() : nullptr) : (frame.hasHarm ? frame.harm.data() : nullptr);
                buildCycle(vo, t, frame, inputHarm, std::max(vo.incStart, vo.incEnd), li == current_ && v == 0);
                if (!vo.started) {  // nothing to crossfade from: both slots hold the new cycle
                    std::copy(vo.current(), vo.current() + kCycle + 3, vo.nextSlot());
                    vo.started = true;
                }
            }
            layer.glide = false;
            layer.restart = false;
        }

        noiseFrame0_ = &lead;  // the breath's own clock reads it (process)
        // COLOR's INPUT and MORPH: the input's period where it is clearly pitched (0: all of it is noise).
        residualPeriod_ = newest.confidence > 0.6f && newest.levelDb > -75.0f ? sampleRate_ / std::max(40.0f, newest.f0) : 0.0f;

        // Readout.
        const Layer& shown = layers_[size_t(current_)];
        readout_.f0.store(newest.confidence > 0.0f ? newest.f0 : 0.0f, std::memory_order_relaxed);
        readout_.confidence.store(newest.confidence, std::memory_order_relaxed);
        readout_.levelDb.store(newest.levelDb, std::memory_order_relaxed);
        readout_.brightness.store(newest.brightness, std::memory_order_relaxed);
        readout_.outLevel.store(outLevel_, std::memory_order_relaxed);
        readout_.voices.store(shown.live ? std::min(shown.count, kMaxVoices) : 0, std::memory_order_relaxed);
        readout_.noteEnv.store(notes || poly ? shown.env.value : 1.0f, std::memory_order_relaxed);
        // POLY: every note sounding (the pitch roll draws them all).
        for (int li = 0; li < kLayers; ++li) {
            const Layer& l = layers_[size_t(li)];
            const bool sounding = poly && l.live && l.count > 0;
            readout_.polyMidi[size_t(li)].store(sounding ? l.voices[0].midi : 0.0f, std::memory_order_relaxed);
            readout_.polyGain[size_t(li)].store(sounding ? l.env.value * std::min(1.0f, l.levelEnd / std::max(1.0e-6f, l.velocity)) : 0.0f, std::memory_order_relaxed);
        }
        readout_.poly.store(poly ? 1 : 0, std::memory_order_relaxed);
        for (int v = 0; v < kMaxVoices; ++v) {
            const Voice& vo = shown.voices[size_t(v)];
            readout_.midi[size_t(v)].store(vo.midi, std::memory_order_relaxed);
            readout_.position[size_t(v)].store(vo.pos, std::memory_order_relaxed);
            readout_.lag[size_t(v)].store(0.0f, std::memory_order_relaxed);
            readout_.gain[size_t(v)].store(v < shown.count ? vo.gainEnd : 0.0f, std::memory_order_relaxed);
        }
        for (int gi = 0; gi < kGroups; ++gi) {
            const bool on = gi < groups && shown.live;
            readout_.groupMidi[size_t(gi)].store(on ? shown.voices[size_t(gi * unison)].midi : 0.0f, std::memory_order_relaxed);
            const float gain = gi == 0 ? 1.0f : (gi < groups ? s.harmony[size_t(groupOf[size_t(gi)] - 1)].level : 0.0f);
            readout_.groupGain[size_t(gi)].store(on ? gain * (notes || poly ? shown.env.value : 1.0f) : 0.0f, std::memory_order_relaxed);
        }
        for (int i = 0; i < kEnvPoints; ++i) readout_.env[size_t(i)].store(lead.env[size_t(i)], std::memory_order_relaxed);
    }

    // SAMPLE: one voice's sample, `step` of its samples per output sample.
    static constexpr int kSampleFade = 256;
    static void advanceSample(Voice& vo, const Sample& sm, double step, const SampleRegion& r) {
        const auto move = [&](double& p) {
            p += step;
            if (r.loop && p >= r.b) p -= r.b - r.a;
            else if (!r.loop && p > r.end) p = r.end;  // over: silent
            else if (p > double(sm.length + 4)) p = double(sm.length + 4);
        };
        move(vo.samplePos);
        vo.played += step;
        if (vo.fadeLeft > 0) {
            move(vo.oldPos);
            --vo.fadeLeft;
        }
    }
    static float readSample(Voice& vo, const Sample& sm, double step, const SampleRegion& r) {
        const int m = Sample::mipFor(step);
        float x = sm.read(m, vo.samplePos, r);
        if (r.fadeIn > 0.0 && vo.played < r.fadeIn) x *= float(vo.played / r.fadeIn);
        if (vo.fadeLeft > 0) x += float(vo.fadeLeft) * (1.0f / float(kSampleFade)) * (sm.read(m, vo.oldPos, r) - x);
        advanceSample(vo, sm, step, r);
        return x;
    }

    // One voice's cycle for the next hop: the table's frames at its position (spectral
    // crossfade), the harmonics under 0.45 x the sample rate, the input's formants, RMS 1.
    void buildCycle(Voice& vo, const Wavetable& t, const Frame& frame, const float* inputHarm, float maxInc, bool shownVoice) {
        NODAL_PROF(Cycle);
        const Settings& s = settings_;
        int top = std::clamp(int(0.45f / std::max(maxInc, 1.0e-6f)), 1, std::min(kHarmonics, kCycle / 2 - 1));
        // The harmonic count rounded down to 4 significant bits (6 % at most, all above 0.42 x the
        // sample rate): detuned unison voices land on the same count.
        if (top >= 32) {
            int bits = 0;
            while ((top >> bits) >= 16) ++bits;
            top = (top >> bits) << bits;
        }
        // Voices with the same moment, position and harmonic count share one cycle (with FORMANT,
        // the same note within 5 cents: the envelope is read where their harmonics are).
        const float shapeMidi = formantNow_ > 0.001f ? vo.midi : 0.0f;
        if (lastBuilt_.frame == &frame && lastBuilt_.pos == vo.pos && lastBuilt_.top == top && lastBuilt_.cycle != nullptr && lastBuilt_.harm == inputHarm &&
            std::abs(lastBuilt_.midi - shapeMidi) < 0.05f) {
            float* out = vo.nextSlot();
            std::copy(lastBuilt_.cycle, lastBuilt_.cycle + kCycle + 3, out);
            vo.aIsCurrent = !vo.aIsCurrent;
            return;
        }
        const float fp = vo.pos * float(t.frames - 1);
        const int i0 = std::clamp(int(fp), 0, t.frames - 1), i1 = std::min(i0 + 1, t.frames - 1);
        const float u = fp - float(i0);
        const Complex* a = t.frame(i0);
        const Complex* b = t.frame(i1);

        std::fill(bins_.begin(), bins_.end(), Complex{});
        float energy = 0.0f;
        const bool shaped = formantNow_ > 0.001f;
        if (shaped) {
            // The envelope as linear gains first (128 exp2), then per harmonic a lookup.
            for (int i = 0; i < kEnvPoints; ++i) envGain_[size_t(i)] = std::exp2(formantNow_ * frame.env[size_t(i)] / 6.0206f);
        }
        const float baseLog2 = std::log2(std::max(1.0f, maxInc * sampleRate_)) - (s.formantShift + modFormant_) / 12.0f;
        for (int k = 1; k <= top; ++k) {
            Complex c = a[k - 1] + u * (b[k - 1] - a[k - 1]);
            if (shaped) {
                const float idx = std::clamp(envIndexOfLog2(baseLog2 + log2k_[size_t(k)]), 0.0f, float(kEnvPoints - 1) - 0.001f);
                const int j = int(idx);
                const float f = idx - float(j);
                c *= envGain_[size_t(j)] + f * (envGain_[size_t(j + 1)] - envGain_[size_t(j)]);
            }
            bins_[size_t(k)] = c;
            energy += 0.5f * std::norm(c);
        }
        // MORPH: from the table's harmonics to the input's own, harmonic by harmonic in dB, both
        // at the same power first (no dip in the middle); the table's phases kept (one oscillator,
        // no phases interpolated). WIPE UP morphs the low harmonics first, WIPE DOWN the high ones.
        const float morph = morphNow_;
        if (morph > 0.001f && inputHarm != nullptr && energy > 1.0e-12f) {
            const float tableNorm = 10.0f * std::log10(energy);
            const float spread = 1.0f / float(std::max(1, std::min(top, kInputHarmonics) - 1));
            float morphed = 0.0f;
            for (int k = 1; k <= top; ++k) {
                Complex& c = bins_[size_t(k)];
                const float p = 0.5f * std::norm(c);
                const float tableDb = p > 1.0e-30f ? 10.0f * std::log10(p) - tableNorm : -200.0f;
                const float inputDb = k <= kInputHarmonics ? inputHarm[size_t(k - 1)] : -120.0f;
                float alpha = morph;
                if (s.morphMode != 0) {
                    float x = std::min(1.0f, float(k - 1) * spread);  // 0 at the fundamental, 1 at the last measured
                    if (s.morphMode == 2) x = 1.0f - x;
                    alpha = std::clamp(2.0f * morph - x, 0.0f, 1.0f);
                }
                const float db = std::max(tableDb, -120.0f) + alpha * (inputDb - std::max(tableDb, -120.0f));
                const float amp = std::sqrt(2.0f * std::exp2(db * 0.33219281f));  // 10^(db/10), as an amplitude
                const float mag = std::sqrt(2.0f * p);
                c = mag > 1.0e-15f ? c * (amp / mag) : Complex{0.0f, -amp};
                morphed += 0.5f * std::norm(c);
            }
            energy = morphed;
        }
        const float scale = energy > 1.0e-12f ? 0.5f * float(kCycle) / std::sqrt(energy) : 0.0f;
        for (int k = 1; k <= top; ++k) bins_[size_t(k)] *= scale;
        cycleFft_.inverse(bins_.data(), wave_.data());

        float* out = vo.nextSlot();
        out[0] = wave_[size_t(kCycle - 1)];
        std::copy(wave_.begin(), wave_.end(), out + 1);
        out[kCycle + 1] = wave_[0];
        out[kCycle + 2] = wave_[1];
        vo.aIsCurrent = !vo.aIsCurrent;
        lastBuilt_ = {&frame, vo.pos, top, shaped ? vo.midi : 0.0f, vo.current(), inputHarm};

        if (shownVoice) {  // the first harmonics, for the Chladni plate
            float peak = 1.0e-9f;
            for (int k = 1; k <= 8; ++k) peak = std::max(peak, std::abs(bins_[size_t(std::min(k, top))]));
            for (int k = 1; k <= 8; ++k) readout_.harmonics[size_t(k - 1)].store(k <= top ? std::abs(bins_[size_t(k)]) / peak : 0.0f, std::memory_order_relaxed);
        }
    }

    // BREATH: shaped noise, one frame per hop, Hann overlap-add at 75 %, two channels of
    // independent noise. The shape depends on the mode (see BreathMode); every shape is
    // normalised to the same energy, so the modes change the colour, not the level.
    void addNoise(const Frame& frame) {
        NODAL_PROF(Noise);
        const Settings& s = settings_;
        const auto mode = BreathMode(colorMode_);
        if (!ColorNoise::spectral(colorMode_)) return;  // the other noises are made sample by sample (color.h)
        const float tilt = 0.0f;
        const float envAmount = mode == BreathMode::Air ? 0.3f : 1.0f;
        for (int i = 0; i < kEnvPoints; ++i) {
            const float db = envAmount * frame.env[size_t(i)] + tilt * std::log2(envPointHz(i) / 1000.0f);
            envGain_[size_t(i)] = std::exp2(db / 6.0206f);
        }
        const float shift = s.formantShift * float(kEnvPoints - 1) / (12.0f * 9.965784f);  // semitones -> points
        const int bins = noiseSize_ / 2;
        const float binHz = sampleRate_ / float(noiseSize_);
        for (int k = 1; k < bins; ++k) {
            const float idx = std::clamp(noiseEnvIndex_[size_t(k)] - shift, 0.0f, float(kEnvPoints - 1) - 0.001f);
            const int j = int(idx);
            float m = envGain_[size_t(j)] + (idx - float(j)) * (envGain_[size_t(j + 1)] - envGain_[size_t(j)]);
            if (mode == BreathMode::Air) m *= noiseAir_[size_t(k)];
            // TONE: the same tilt as the other noises (+-12 dB at the ends, about 1.5 kHz).
            if (s.breathTone != 0.0f) m *= std::exp2(s.breathTone * std::clamp(std::log2(float(k) * binHz / 1500.0f), -2.0f, 2.0f));
            noiseShape_[size_t(k)] = m;
        }
        for (int ch = 0; ch < 2; ++ch) {
            float energy = 0.0f;
            noiseBins_[0] = noiseBins_[size_t(bins)] = Complex{};
            for (int k = 1; k < bins; ++k) {
                const float m = noiseShape_[size_t(k)];
                const Complex c = {m * noiseRng_.bipolar(), m * noiseRng_.bipolar()};
                noiseBins_[size_t(k)] = c;
                energy += std::norm(c);
            }
            if (energy < 1.0e-12f) continue;
            const float scale = float(noiseSize_) / std::sqrt(2.0f * energy) / std::sqrt(1.5f);
            for (int k = 1; k < bins; ++k) noiseBins_[size_t(k)] *= scale;
            noiseFft_.inverse(noiseBins_.data(), noiseFrame_.data());
            auto& ola = noiseOla_[size_t(ch)];
            for (int i = 0; i < noiseSize_; ++i) {
                int at = noiseRead_ + i;
                if (at >= noiseSize_) at -= noiseSize_;
                ola[size_t(at)] += noiseFrame_[size_t(i)] * noiseWindow_[size_t(i)];
            }
        }
    }

    struct Built {
        const Frame* frame = nullptr;
        float pos = -1.0f;
        int top = 0;
        float midi = 0.0f;
        const float* cycle = nullptr;
        const float* harm = nullptr;
    };

    Settings settings_;
    Analyzer analyzer_;
    std::atomic<const Wavetable*> user_{nullptr};
    std::atomic<const Sample*> sample_{nullptr};
    const Sample* sampleNow_ = nullptr;  // read once per block
    float sampleRate_ = 48000.0f, invHop_ = 1.0f / 256.0f;
    int hop_ = 256, hopPos_ = 0, stdHop_ = 256, quality_ = 1, noiseHop_ = 256, noiseCount_ = 0;
    const Frame* noiseFrame0_ = nullptr;
    // A duration of n hops of STANDARD (5.3 ms each), in hops of this QUALITY.
    int H(int n) const { return std::max(1, int(std::lround(float(n) * float(stdHop_) / float(hop_)))); }
    bool needsFirstHop_ = true, frozen_ = false;
    Frame frozenFrame_;
    std::vector<Layer> layers_ = std::vector<Layer>(size_t(kLayers));  // on the heap: 1.3 MB of cycles
    PolyTracker poly_;
    bool polyWasOn_ = false;
    int current_ = 0;  // the layer playing the newest note (FOLLOW: 0)
    Built lastBuilt_;
    RealFft cycleFft_, noiseFft_;
    std::vector<Complex> bins_, noiseBins_;
    std::vector<float> wave_, noiseFrame_, noiseWindow_, noiseEnvIndex_, noiseShape_, noiseAir_;
    ColorNoise color_;
    int colorMode_ = 0;
    bool wantResidual_ = false;
    static float breathCurve(float t) { return t <= 0.0f ? 0.0f : 0.3f * dbToGain(-40.0f * (1.0f - t)) * std::min(1.0f, t * 20.0f); }
    float morphNow_ = 0.0f, breathSmoothCoef_ = 1.0f, breathGain_ = 0.0f;
    static constexpr float kTwinGain = 0.79f;  // SAMPLE MORPH: the twin's level against the file's (trumpet +1.7 dB, shofar +3 dB at 1: -2 dB between)
    float residualPeriod_ = 0.0f, residualT_ = 0.0f, residualAmt_ = 0.0f, residualCoef_ = 0.004f;
    std::array<std::vector<float>, 2> noiseOla_, delay_;
    std::array<float, kHarmonics + 1> log2k_{};
    std::array<float, kEnvPoints> envGain_{};
    int noiseSize_ = 1024, noiseRead_ = 0, delaySize_ = 1, delayWrite_ = 0;
    float attackCoef_ = 0.1f, releaseCoef_ = 0.001f, ampSmoothCoef_ = 0.01f, paramCoef_ = 0.001f, outCoef_ = 0.001f;
    float peak_ = 0.0f, amp_ = 0.0f, voiceNorm_ = 1.0f, subAmp_ = 0.0f, levelNow_ = 0.0f, inGain_ = 1.0f, inPeak_ = 0.0f, gateLin_ = 0.001f;
    float crestPeak_ = 0.0f, crestPower_ = 0.0f, crestPeakAvg_ = 0.0f, crest_ = 0.7071f, crestCoef_ = 0.001f, crestReleaseCoef_ = 0.001f;
    float filterPre_ = 0, filterPost_ = 0, breathCoef_ = 0.0005f;  // the breath through the filter
    float gateStart_ = 0, gateEnd_ = 0, voicedStart_ = 1, voicedEnd_ = 1, breathStart_ = 0, breathEnd_ = 0, modGainStart_ = 1, modGainEnd_ = 1;
    float toneG_ = 1.0f, toneK_ = 1.4142f, driveIn_ = 1.0f, driveOut_ = 1.0f;
    float mixNow_ = 1.0f, outNow_ = 1.0f, outLevel_ = 0.0f, bpm_ = 120.0f;
    // Attacks.



    float onsetPeakAvg_ = 0.0f;
    bool sampleAttack_ = false;
    float onsetFast_ = 0.0f, onsetFastAttack_ = 0.1f, onsetFastRelease_ = 0.01f, onsetSlowCoef_ = 0.001f;
    float onsetPower_ = 0.0f, onsetPowerCoef_ = 0.001f, onsetBefore_ = 0.0f;
    std::array<float, 16> onsetPast_{};  // the 5 ms power every 2.5 ms
    int onsetPastAt_ = 0, onsetCount_ = 0, onsetStep_ = 120;
    float duckCoef_ = 0.001f, gainCoef_ = 0.01f, bendCoef_ = 0.2f, centreDriftCoef_ = 0.02f;
    int sinceOnset_ = 1 << 30, onsetHoldoff_ = 2880, pendingHops_ = 0, changeHops_ = 0, quietHops_ = 0;
    bool onset_ = false, onsetSeen_ = false, restartOnOnset_ = true;
    // MOD.
    std::array<float, 2> lfoPhase_{}, lfoHold_{};
    float modSpread_ = 0, modWidth_ = 0, modImprint_ = 0, modSub_ = 0, modTone_ = 0, modPan_ = 0, modMix_ = 0, modDelayMix_ = 0,
          modDelayFb_ = 0, modReverbMix_ = 0;
    float formantNow_ = 0.5f, subGainT_ = 0.0f, subNow_ = 0.0f, toneHzNow_ = 0.0f, delayMixT_ = 0.0f, delayMixNow_ = 0.0f,
          reverbMixT_ = 0.0f, reverbMixNow_ = 0.0f;
    double ppqBlock_ = 0.0;
    bool playing_ = false;
    int blockSample_ = 0;
    float modPitch_ = 0, modPosition_ = 0, modCutoff_ = 0, modResonance_ = 0, modFormant_ = 0, modDrive_ = 0, modBreath_ = 0, modDetune_ = 0;
    double subPhase_ = 0.0;
    std::array<Svf, 2> tone_{};
    Filter filter_;
    StereoDelay delayFx_;
    Reverb reverbFx_;
    int filterTick_ = 0, filterModelNow_ = -1;
    float filterOct_ = -1.0f;  // the cutoff now, in octaves above 1 Hz
    Rng rng_, noiseRng_{0x2545F491u};  // the breath has its own
    Readout readout_;
};

}  // namespace nodal
