// nodal_render: offline renders and the DSP measurements.
//   nodal_render --analyse                       measurements (pitch, level, aliasing, CPU)
//   nodal_render in.wav out.wav [--preset N] [--set id=value ...]
//   nodal_render --all in.wav outdir             every preset, one file each
// Values given with --set are the parameter's plain value (0..1, or a menu index).
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "../../plugin/Source/Presets.h"
#include "wav.h"
#include "../../dsp/include/nodal/poly.h"
#include "../../dsp/include/nodal/mpe.h"
#include <fstream>
#include <memory>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

using namespace nodal;

namespace {

struct Setup {
    std::vector<float> values;
    explicit Setup(int preset = 0) { values = presets::valuesOf(presets::all()[size_t(preset)]); }
    Setup& set(const char* id, float v) {
        values[size_t(params::indexOf(id))] = v;
        return *this;
    }
    Settings settings() const { return params::toSettings(values.data()); }
};

void render(Engine& e, Stereo& audio, int block = 256) {
    e.applyQuality();
    for (size_t at = 0; at < audio.size(); at += size_t(block)) {
        const int n = int(std::min<size_t>(size_t(block), audio.size() - at));
        e.process(audio.left.data() + at, audio.right.data() + at, n);
    }
}

// A voice-like test source: harmonics with a 1/k slope through two formants, vibrato,
// breath noise, note by note (with silences between phrases).
Stereo voiceLike(float rate, const std::vector<float>& notes, float noteS, float levelDb, uint32_t seed = 7) {
    Stereo a;
    a.sampleRate = rate;
    a.resize(size_t(noteS * rate * float(notes.size())));
    Rng rng;
    rng.state = seed;
    double phase = 0.0;
    float noiseLp = 0.0f;
    const float gain = dbToGain(levelDb);
    for (size_t i = 0; i < a.size(); ++i) {
        const float t = float(i) / rate;
        const size_t index = std::min(notes.size() - 1, size_t(t / noteS));
        const float local = t - float(index) * noteS;
        const float midi = notes[index];
        if (midi <= 0.0f) continue;
        const float vib = 0.25f * std::sin(kTwoPi * 5.5f * t) * std::min(1.0f, local / 0.3f);
        const float f = midiToHz(midi + vib);
        phase += double(f / rate);
        phase -= std::floor(phase);
        float s = 0.0f;
        for (int k = 1; k * f < 0.45f * rate && k <= 40; ++k) {
            const float hz = k * f;
            const float formant = 1.0f / (1.0f + std::pow((hz - 700.0f) / 250.0f, 2.0f)) + 0.5f / (1.0f + std::pow((hz - 1200.0f) / 300.0f, 2.0f));
            s += std::sin(kTwoPi * float(k) * float(phase)) * formant / float(k);
        }
        noiseLp += 0.3f * (rng.bipolar() - noiseLp);
        const float env = std::min(1.0f, local / 0.04f) * std::min(1.0f, (noteS - local) / 0.05f);
        const float x = (s * 0.9f + 0.05f * noiseLp) * env * gain;
        a.left[i] = a.right[i] = x;
    }
    return a;
}

double rms(const std::vector<float>& x, size_t from, size_t to) {
    double p = 0.0;
    for (size_t i = from; i < to; ++i) p += double(x[i]) * x[i];
    return std::sqrt(p / double(std::max<size_t>(1, to - from)));
}

void measurePitch() {
    std::printf("\n== Pitch tracking (harmonic tone, 0.6 s per note, error after 80 ms) ==\n");
    for (const float rate : {44100.0f, 48000.0f, 96000.0f}) {
        double worst = 0.0;
        int octaveErrors = 0, notes = 0;
        for (float midi = 31.0f; midi <= 103.0f; midi += 1.0f) {
            Analyzer an;
            an.prepare(rate);
            const float f = midiToHz(midi);
            double phase = 0.0;
            double sumCents = 0.0;
            int frames = 0;
            for (int i = 0; i < int(0.6f * rate); ++i) {
                phase += double(f / rate);
                phase -= std::floor(phase);
                float s = 0.0f;
                for (int k = 1; k <= 12 && k * f < 0.45f * rate; ++k) s += std::sin(kTwoPi * float(k) * float(phase)) / float(k);
                if (an.push(0.3f * s) && i > int(0.08f * rate)) {
                    const float cents = 1200.0f * std::log2(an.frame(0).f0 / f);
                    if (std::abs(cents) > 600.0f) ++octaveErrors;
                    else sumCents += std::abs(cents), ++frames;
                }
            }
            ++notes;
            worst = std::max(worst, frames ? sumCents / frames : 9999.0);
        }
        std::printf("  %6.0f Hz: %d notes (G1..G7), worst mean error %.2f cents, %d frames off by an octave or more\n", rate, notes, worst,
                    octaveErrors);
    }
}

void measureLevel() {
    std::printf("\n== Level match (wet only, voice-like source) ==\n");
    for (const float db : {-30.0f, -18.0f, -6.0f}) {
        for (const int voices : {0, 3, 7}) {
            Stereo in = voiceLike(48000.0f, {57, 60, 64, 67}, 0.8f, db);
            Stereo out = in;
            Engine e;
            e.prepare(48000.0f);
            e.setSettings(Setup(0).set("voices", float(voices)).set("breath", 0.0f).settings());
            render(e, out);
            const double a = rms(in.left, 9600, in.size()), b = 0.5 * (rms(out.left, 9600, out.size()) + rms(out.right, 9600, out.size()));
            std::printf("  input %+5.0f dBFS, %d voice(s): wet %+5.1f dB vs input\n", db, voices + 1, 20.0 * std::log10(b / a));
        }
    }
}

// Energy away from the synth's own harmonics: a steady note, every voice in unison.
void measureAliasing() {
    std::printf("\n== Aliasing (steady note, 1 voice, Basic saw / Sync / Digital, energy off the harmonics) ==\n");
    const float rate = 48000.0f;
    for (const auto& [table, pos, name] : {std::tuple{0, 0.66f, "Basic saw"}, std::tuple{6, 1.0f, "Sync x8"}, std::tuple{8, 1.0f, "Digital 3 steps"}}) {
        for (const float midi : {60.0f, 84.0f, 96.0f, 103.0f}) {
            const float f = midiToHz(midi);
            Stereo in;
            in.sampleRate = rate;
            in.resize(size_t(rate));
            double phase = 0.0;
            for (size_t i = 0; i < in.size(); ++i) {
                phase += double(f / rate);
                phase -= std::floor(phase);
                float s = 0.0f;
                for (int k = 1; k <= 6 && k * f < 0.45f * rate; ++k) s += std::sin(kTwoPi * float(k) * float(phase)) / float(k);
                in.left[i] = in.right[i] = 0.25f * s;
            }
            Stereo out = in;
            Engine e;
            e.prepare(rate);
            e.setSettings(Setup(0).set("table", float(table)).set("position", pos).set("voices", 0).set("formant", 0.0f).set("breath", 0.0f)
                              .set("glide", 0.0f).settings());
            render(e, out);
            const int n = 32768;
            RealFft fft;
            fft.prepare(n);
            std::vector<float> x(static_cast<size_t>(n));
            for (int i = 0; i < n; ++i)
                x[size_t(i)] = out.left[size_t(int(rate) - n + i)] * (0.5f - 0.5f * std::cos(kTwoPi * float(i) / float(n)));
            std::vector<Complex> X(size_t(fft.bins()));
            fft.forward(x.data(), X.data());
            double onHarm = 0.0, off = 0.0;
            const float binHz = rate / float(n);
            for (int k = 1; k < n / 2; ++k) {
                const float hz = float(k) * binHz;
                const float h = hz / f;
                const double p = std::norm(X[size_t(k)]);
                if (std::abs(h - std::round(h)) * f < 6.0f * binHz && std::round(h) >= 1.0f) onHarm += p;
                else off += p;
            }
            std::printf("  %-16s %s (%5.0f Hz): off-harmonic energy %6.1f dB\n", name, params::noteName(midi).c_str(), f,
                        10.0 * std::log10(off / onHarm + 1e-30));
        }
    }
}

void measureCpu() {
    std::printf("\n== CPU (real-time share of one core) ==\n");
    struct Case {
        const char* name;
        Setup setup;
    };
    std::vector<Case> cases = {{"1 voice, no formant, no breath", Setup(0).set("voices", 0).set("formant", 0.0f).set("breath", 0.0f)},
                               {"1 voice, no formant, breath", Setup(0).set("voices", 0).set("formant", 0.0f)},
                               {"preset 0 (2 voices)", Setup(0)},
                               {"8 voices, formant, breath, spread", Setup(0).set("voices", 7).set("formant", 1.0f).set("breath", 1.0f).set("spread", 0.7f)},
                               {"8 voices + LADDER filter, res 90 %", Setup(0).set("voices", 7).set("formant", 1.0f).set("breath", 1.0f).set("filter_type", 1.0f).set("filter_res", 0.9f)
                                                                       .set("filter_drive", 0.5f).set("drive", 0.5f).set("tone", 0.6f).set("sub", 0.8f)},
                               {"worst: NOTES, 16 voices x 2, all on", Setup(0).set("voices", 7).set("formant", 1.0f).set("breath", 1.0f).set("filter_type", 1.0f).set("filter_res", 0.9f)
                                                                       .set("drive", 0.5f).set("tone", 0.6f).set("sub", 0.8f).set("articulation", 1.0f).set("note_release", 1.0f)
                                                                       .set("harm1_on", 1.0f).set("harm2_on", 1.0f).set("harm3_on", 1.0f).set("mod1_source", 1.0f).set("mod1_target", 2.0f)
                                                                       .set("mod2_source", 5.0f).set("mod2_target", 3.0f).set("delay_mix", 0.5f).set("reverb_mix", 0.5f)}};
    {
        Stereo in = voiceLike(48000.0f, {48, 55, 60, 62, 67, 72, 0, 64}, 1.25f, -12.0f);
        Analyzer an;
        an.prepare(48000.0f);
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t i = 0; i < in.size(); ++i) an.push(in.left[i]);
        const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("   48000 Hz, %-38s %5.2f %%\n", "analysis alone", 100.0 * used / (double(in.size()) / 48000.0));
    }
    for (const float rate : {48000.0f, 96000.0f}) {
        for (auto& c : cases) {
            const Stereo source = voiceLike(rate, {48, 55, 60, 62, 67, 72, 0, 64}, 1.25f, -12.0f);
            double used = 1.0e9;
            for (int run = 0; run < 5; ++run) {  // the best of five: other programs only add time
                Stereo in = source;
                Engine e;
                e.prepare(rate);
                e.setSettings(c.setup.settings());
                const auto t0 = std::chrono::steady_clock::now();
                render(e, in, 64);
                used = std::min(used, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            }
            const double length = double(source.size()) / rate;
            std::printf("  %6.0f Hz, %-38s %5.2f %%\n", rate, c.name, 100.0 * used / length);
        }
    }
}

// BREATH alone (a render with it minus the same render without: the synth is deterministic),
// its spectral centroid and its share above 4 kHz, per mode.
void measureBreath() {
    std::printf("\n== Breath colour (A4 voice-like source, breath alone) ==\n");
    const auto& names = params::kBreathModes;
    for (int mode = 0; mode < int(names.size()); ++mode) {
        const Stereo source = voiceLike(48000.0f, {69, 69}, 1.0f, -14.0f);
        Stereo with = source, without = source;
        for (Stereo* s : {&with, &without}) {
            Engine e;
            e.prepare(48000.0f);
            e.setSettings(Setup(0).set("breath", s == &with ? 1.0f : 0.0f).set("breath_mode", float(mode)).set("voices", 0).settings());
            render(e, *s);
        }
        const int n = 32768;
        RealFft fft;
        fft.prepare(n);
        std::vector<float> x(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i)
            x[size_t(i)] = (with.left[size_t(48000 + i)] - without.left[size_t(48000 + i)]) * (0.5f - 0.5f * std::cos(kTwoPi * float(i) / float(n)));
        std::vector<Complex> X(size_t(fft.bins()));
        fft.forward(x.data(), X.data());
        double num = 0, den = 0, high = 0, harm = 0;
        for (int k = 1; k < n / 2; ++k) {
            const double p = std::norm(X[size_t(k)]), hz = double(k) * 48000.0 / n;
            num += p * hz, den += p;
            if (hz > 4000.0) high += p;
            const double h = hz / 440.0;
            if (std::abs(h - std::round(h)) < 0.05 && h > 0.5 && hz < 9000.0) harm += p;
        }
        // Level against the synth, at full BREATH and at 15 %.
        Stereo low = source;
        {
            Engine e;
            e.prepare(48000.0f);
            e.setSettings(Setup(0).set("breath", 0.15f).set("breath_mode", float(mode)).set("voices", 0).settings());
            render(e, low);
        }
        double synth = 0, full = 0, part = 0;
        for (size_t i = 48000; i < 96000; ++i) {
            synth += double(without.left[i]) * without.left[i];
            full += std::pow(double(with.left[i]) - without.left[i], 2.0);
            part += std::pow(double(low.left[i]) - without.left[i], 2.0);
        }
        std::printf("  %-8s centroid %5.0f Hz, above 4 kHz %4.1f %%, on the harmonics %4.1f %%; level vs synth: %+5.1f dB at 100 %%, %+5.1f dB at 15 %%\n",
                    names[size_t(mode)].c_str(), num / den, 100.0 * high / den, 100.0 * harm / den, 10.0 * std::log10(full / synth), 10.0 * std::log10(part / synth));
    }
}

// Each preset's breath against its synth (the preset rendered with and without BREATH).
void measurePresetBreath() {
    std::printf("\n== Breath level in the presets (voice-like phrase) ==\n");
    const Stereo source = voiceLike(48000.0f, {57, 60, 64, 62, 67, 64}, 0.6f, -14.0f);
    int with = 0;
    for (size_t p = 0; p < presets::all().size(); ++p) {
        Setup s{int(p)};
        if (s.values[size_t(params::indexOf("breath"))] <= 0.0f) continue;
        ++with;
        Stereo a = source, b = source;
        for (Stereo* x : {&a, &b}) {
            Setup t = s;
            t.set("mix", 1.0f);
            if (x == &b) t.set("breath", 0.0f);
            Engine e;
            e.prepare(48000.0f);
            e.setSettings(t.settings());
            render(e, *x);
        }
        double synth = 0, breath = 0;
        for (size_t i = 4800; i < source.size(); ++i) synth += double(b.left[i]) * b.left[i], breath += std::pow(double(a.left[i]) - b.left[i], 2.0);
        std::printf("  %2zu %-24s %+6.1f dB\n", p, presets::all()[p].name, 10.0 * std::log10(breath / std::max(synth, 1e-12)));
    }
    std::printf("  %d of %zu presets have breath\n", with, presets::all().size());
}

void measurePresets() {
    std::printf("\n== Presets ==\n");
    int unknown = 0;
    for (const auto& p : presets::all())
        for (const auto& [id, v] : p.values)
            if (params::indexOf(id) < 0) ++unknown, std::printf("  %s: unknown parameter %s\n", p.name, id);
    std::printf("  %zu presets, %d unknown parameter(s)\n", presets::all().size(), unknown);
}

void measureSafety() {
    std::printf("\n== Safety (white noise 0 dBFS, silence, every preset) ==\n");
    int bad = 0;
    for (size_t p = 0; p < presets::all().size(); ++p) {
        Stereo in;
        in.sampleRate = 48000.0f;
        in.resize(48000 * 9);  // 1 s of noise, then 8 s of silence (the longest release reaches -60 dB in 6 s)
        Rng rng;
        for (size_t i = 0; i < 48000; ++i) in.left[i] = rng.bipolar(), in.right[i] = rng.bipolar();
        Engine e;
        e.prepare(48000.0f);
        e.setSettings(Setup(int(p)).settings());
        render(e, in, 333);
        float peak = 0.0f, tail = 0.0f;
        bool finite = true;
        for (size_t i = 0; i < in.size(); ++i) {
            for (const float s : {in.left[i], in.right[i]}) {
                finite &= std::isfinite(s);
                peak = std::max(peak, std::abs(s));
                if (i > in.size() * 8 / 9) tail = std::max(tail, std::abs(s));
            }
        }
        if (!finite || peak > 1.0f || tail > 1.0e-3f) {
            ++bad;
            std::printf("  preset %zu %s: finite %d, peak %.3f, tail after 7 s of silence %.5f\n", p, presets::all()[p].name, int(finite), peak, tail);
        }
    }
    std::printf("  %s\n", bad ? "FAILURES above" : "all presets finite, under 0 dBFS, silent after the input stops");
}

// FILTER: every model and mode on white noise at full resonance with the cutoff swept up to
// the top (finite, bounded); the low-pass response at 1 kHz (what passes at 100 Hz, what is
// left at 8 kHz); the cost.
void measureFilter() {
    std::printf("\n== FILTER (48 kHz) ==\n");
    const char* names[] = {"", "LADDER", "DIODE", "MS-20", "SEM", "OTA", "DIGITAL", "FORMANT", "COMB", "PHASER"};
    const float rate = 48000.0f;
    const auto toneThrough = [&](int model, float hz) {  // RMS out / RMS in, steady state, LP at 1 kHz, RES 0
        Filter f;
        f.prepare(rate);
        f.set(Filter::Model(model), Filter::Mode::Lp, 1000.0f, 0.0f, 0.0f);
        double in = 0.0, out = 0.0;
        for (int i = 0; i < int(rate); ++i) {
            const float x = 0.1f * std::sin(kTwoPi * hz * float(i) / rate), y = f.process(0, x);
            if (i > int(rate) / 2) in += double(x) * x, out += double(y) * y;
        }
        return 10.0 * std::log10(out / in);
    };
    for (int model = 1; model < Filter::kModels; ++model) {
        float peak = 0.0f;
        bool finite = true;
        double seconds = 0.0;
        for (int mode = 0; mode < 4; ++mode) {
            Filter f;
            f.prepare(rate);
            Rng rng;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < int(2.0f * rate); ++i) {
                if (i % 16 == 0) f.set(Filter::Model(model), Filter::Mode(mode), 20.0f * std::pow(1000.0f, float(i) / (2.0f * rate)), 1.0f, 1.0f);
                const float y = f.process(0, 0.5f * rng.bipolar());
                finite = finite && std::isfinite(y);
                peak = std::max(peak, std::abs(y));
            }
            seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        }
        std::printf("  %-8s noise, RES 100 %%, DRIVE 100 %%, cutoff 20 Hz -> 20 kHz, 4 modes: %s, peak %5.2f;  LP 1 kHz: 100 Hz %+5.1f dB, 8 kHz %+6.1f dB;  %.2f %% of a core per channel\n",
                    names[model], finite ? "finite" : "NOT FINITE", peak, toneThrough(model, 100.0f), toneThrough(model, 8000.0f), 100.0 * seconds / 8.0);
    }
}

// v0.3: HARMONY in key, COMPRESS, DELAY time, REVERB decay, everything at once stays finite.
Stereo harmonicTone(float rate, float midi, float seconds, float levelDb) {
    Stereo a;
    a.sampleRate = rate;
    a.resize(size_t(seconds * rate));
    const float f = midiToHz(midi), g = dbToGain(levelDb);
    for (size_t i = 0; i < a.size(); ++i) {
        float s = 0.0f;
        for (int h = 1; h <= 8; ++h) s += std::sin(kTwoPi * float(h) * f * float(i) / rate) / float(h);
        a.left[i] = a.right[i] = 0.5f * g * s * std::min(1.0f, float(i) / (0.01f * rate));
    }
    return a;
}
void measureV03() {
    const float rate = 48000.0f;
    std::printf("\n== HARMONY (A3 played; voices read after 0.5 s) ==\n");
    struct H { const char* name; float quantize, key; };
    for (const H h : {H{"QUANTIZE off", 0.0f, 0.0f}, H{"A minor", 3.0f, 9.0f}, H{"A major", 2.0f, 9.0f}}) {
        Engine e;
        e.prepare(rate);
        e.setSettings(Setup(0).set("quantize", h.quantize).set("key", h.key).set("harm1_on", 1.0f).set("harm1_semi", params::tHarmony(4.0f))
                          .set("harm2_on", 1.0f).set("harm2_semi", params::tHarmony(7.0f)).set("harm3_on", 1.0f).set("harm3_semi", params::tHarmony(-12.0f)).settings());
        Stereo in = harmonicTone(rate, 57.0f, 0.6f, -12.0f);
        render(e, in);
        std::printf("  %-13s played %.2f, harmonies +4 -> %.2f, +7 -> %.2f, -12 -> %.2f\n", h.name, e.readout().groupMidi[0].load(), e.readout().groupMidi[1].load(),
                    e.readout().groupMidi[2].load(), e.readout().groupMidi[3].load());
    }

    std::printf("\n== COMPRESS (A3 at -36 and -6 dBFS, wet level) ==\n");
    for (const float t : {0.0f, params::tCompress(2.0f), params::tCompress(4.0f), params::tCompress(10.0f)}) {
        double db[2];
        int k = 0;
        for (const float lvl : {-36.0f, -6.0f}) {
            Engine e;
            e.prepare(rate);
            e.setSettings(Setup(0).set("compress", t).set("breath", 0.0f).settings());
            Stereo in = harmonicTone(rate, 57.0f, 1.0f, lvl);
            render(e, in);
            db[k++] = 20.0 * std::log10(rms(in.left, size_t(0.5f * rate), in.size()) + 1e-12);
        }
        std::printf("  ratio %4.1f:1  quiet %6.1f dB, loud %6.1f dB, spread %5.1f dB (input 30.0)\n", params::compressRatio(t), db[0], db[1], db[1] - db[0]);
    }

    std::printf("\n== DELAY (impulse, feedback 50 %%) / REVERB (impulse, decay as set) ==\n");
    for (const float seconds : {0.1f, 0.375f, 1.5f}) {
        StereoDelay d;
        d.prepare(rate);
        d.set(seconds, 0.5f, false, 1.0f);
        std::vector<float> outL(size_t(4.0f * rate));
        for (size_t i = 0; i < outL.size(); ++i) {
            float l, r;
            for (int settle = 0; settle < (i == 0 ? 20000 : 0); ++settle) d.process(0.0f, 0.0f, l, r);  // the time ramp settles
            d.process(i == 0 ? 1.0f : 0.0f, i == 0 ? 1.0f : 0.0f, l, r);
            outL[i] = l;
        }
        size_t first = 0;
        for (size_t i = 1; i < outL.size(); ++i) if (std::abs(outL[i]) > std::abs(outL[first])) first = i;
        size_t second = first + size_t(0.5f * seconds * rate);
        for (size_t i = second; i < std::min(outL.size(), first + size_t(1.5f * seconds * rate)); ++i) if (std::abs(outL[i]) > std::abs(outL[second])) second = i;
        std::printf("  delay %6.1f ms: first repeat at %6.1f ms, second %6.1f ms later, ratio %5.1f dB\n", seconds * 1000.0f, float(first) / rate * 1000.0f,
                    float(second - first) / rate * 1000.0f, 20.0f * std::log10(std::abs(outL[second]) / std::abs(outL[first])));
    }
    for (const float decay : {1.0f, 3.0f, 8.0f}) {
        Reverb rv;
        rv.prepare(rate);
        rv.set(0.6f, decay, 0.0f, 0.0f);
        std::vector<double> e2(size_t((decay * 1.5f + 1.0f) * rate));
        bool finite = true;
        for (size_t i = 0; i < e2.size(); ++i) {
            float l, r;
            rv.process(i < 8 ? 1.0f : 0.0f, i < 8 ? 1.0f : 0.0f, l, r);
            finite = finite && std::isfinite(l) && std::isfinite(r);
            e2[i] = double(l) * l + double(r) * r;
        }
        // Schroeder: backwards integration; RT60 from the -5 .. -25 dB slope.
        for (size_t i = e2.size() - 1; i-- > 0;) e2[i] += e2[i + 1];
        size_t a = 0, b = 0;
        for (size_t i = 0; i < e2.size(); ++i) {
            const double db = 10.0 * std::log10(e2[i] / e2[0]);
            if (a == 0 && db < -5.0) a = i;
            if (b == 0 && db < -25.0) b = i;
        }
        std::printf("  reverb decay %4.1f s: RT60 %5.2f s%s\n", decay, b > a ? 3.0f * float(b - a) / rate : 0.0f, finite ? "" : "  NOT FINITE");
    }

    std::printf("\n== ARTICULATION switched while playing (FOLLOW, NOTES, FOLLOW; long held notes) ==\n");
    {
        Stereo in = voiceLike(rate, {57, 62, 64, 60, 65, 67}, 1.0f, -18.0f);
        Stereo ref = in;
        Engine e, f;
        e.prepare(rate);
        f.prepare(rate);
        Setup base = Setup(0).set("note_release", params::tDecay(2.0));  // a long tail, to catch one that never ends
        f.setSettings(base.settings());
        render(f, ref);
        const size_t third = in.size() / 3;
        for (int part = 0; part < 3; ++part) {
            e.setSettings(Setup(base).set("articulation", part == 1 ? 1.0f : 0.0f).settings());
            for (size_t at = part * third; at < (part == 2 ? in.size() : (part + 1) * third); at += 256) {
                const int n = int(std::min<size_t>(256, in.size() - at));
                e.process(in.left.data() + at, in.right.data() + at, n);
            }
        }
        const char* names[3] = {"FOLLOW", "NOTES ", "FOLLOW"};
        for (int part = 0; part < 3; ++part) {
            const size_t a = part * third + size_t(0.3f * rate), b = (part + 1) * third;
            std::printf("  %s  %+5.1f dB against FOLLOW throughout\n", names[part], 20.0 * std::log10(rms(in.left, a, b) / (rms(ref.left, a, b) + 1e-12) + 1e-12));
        }
    }

    std::printf("\n== Everything on (NOTES, 3 harmonies, 2 mods, delay, reverb; noise, silence, a phrase) ==\n");
    for (const float rate2 : {44100.0f, 96000.0f}) {
        Engine e;
        e.prepare(rate2);
        Setup all = Setup(0).set("voices", 7).set("articulation", 1.0f).set("harm1_on", 1.0f).set("harm2_on", 1.0f).set("harm3_on", 1.0f).set("mod1_source", 2.0f)
                        .set("mod1_target", 1.0f).set("mod1_amount", 1.0f).set("mod2_source", 7.0f).set("mod2_target", 6.0f).set("mod2_amount", 0.0f)
                        .set("delay_mix", 1.0f).set("delay_feedback", 1.0f).set("reverb_mix", 1.0f).set("reverb_decay", 1.0f).set("compress", 1.0f).set("input_gain", 1.0f);
        e.setSettings(all.settings());
        Stereo in = voiceLike(rate2, {48, 55, 60, 62, 67, 72, 0, 64}, 0.5f, -6.0f);
        Rng rng;
        for (size_t i = 0; i < in.size() / 4; ++i) in.left[i] = in.right[i] = rng.bipolar();
        render(e, in, 64);
        float peak = 0.0f;
        bool finite = true;
        for (size_t i = 0; i < in.size(); ++i) {
            finite = finite && std::isfinite(in.left[i]) && std::isfinite(in.right[i]);
            peak = std::max({peak, std::abs(in.left[i]), std::abs(in.right[i])});
        }
        std::printf("  %6.0f Hz: %s, peak %.3f%s\n", rate2, finite ? "finite" : "NOT FINITE", peak, peak <= 1.0f ? "" : "  OVER");
    }
}

// ATTACKS: plucked notes with leaps (5 to 12 semitones). After each attack, how long the
// synth sounds on a wrong pitch (more than a semitone from the new note while it is within
// 20 dB of its peak), and how loud that wrong part is: FOLLOW as in 0.2 (STEADY not restarted
// at an attack), FOLLOW now, NOTES.
// QUALITY: a sung line with a fast vibrato (7 Hz, +-0.8 st) and leaps; the synth's note read
// every 32 samples against the true pitch (at the lag that fits best), and the CPU, per mode.
void measureQuality() {
    std::printf("\n== QUALITY (vibrato 7 Hz +-0.8 st and leaps; the synth's note against the true pitch) ==\n");
    const float rate = 48000.0f, noteS = 0.6f;
    const std::vector<float> line = {57, 62, 55, 64, 60, 67, 59, 52};
    Stereo in;
    in.sampleRate = rate;
    in.resize(size_t(noteS * rate * float(line.size())));
    std::vector<float> truth(in.size());
    double phase = 0.0;
    for (size_t i = 0; i < in.size(); ++i) {
        const float t = float(i) / rate;
        const size_t k = std::min(line.size() - 1, size_t(t / noteS));
        const float local = t - float(k) * noteS;
        const float midi = line[k] + 0.8f * std::sin(kTwoPi * 7.0f * local) * std::min(1.0f, local / 0.1f);
        truth[i] = midi;
        phase += double(midiToHz(midi) / rate);
        phase -= std::floor(phase);
        float s = 0.0f;
        for (int h = 1; h <= 8; ++h) s += std::sin(kTwoPi * float(h) * float(phase)) * std::exp(-0.35f * float(h - 1)) / float(h);
        in.left[i] = in.right[i] = 0.3f * s * std::min(1.0f, local / 0.01f);
    }
    { Engine warm; warm.prepare(rate, 0); }  // the factory tables, built once, out of the timing
    for (int q = 0; q < Engine::kQualities; ++q) {
        Engine e;
        e.prepare(rate, q);
        e.setSettings(Setup(0).set("glide", 0.0f).set("quality", float(q)).set("voices", 0.0f).settings());
        Stereo out = in;
        std::vector<float> read;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t at = 0; at + 32 <= out.size(); at += 32) {
            e.process(out.left.data() + at, out.right.data() + at, 32);
            read.push_back(e.readout().midi[0].load());
        }
        const double cpu = 100.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (double(in.size()) / rate);
        double best = 1e9, bestLag = 0;
        for (int lag = 0; lag <= int(0.08f * rate); lag += 32) {
            double err = 0.0;
            int n = 0;
            for (size_t j = 0; j < read.size(); ++j) {
                const long at = long(j * 32 + 32) - lag;
                if (at < 0 || at >= long(truth.size())) continue;
                const float local = std::fmod(float(at) / rate, noteS);
                if (local < 0.12f) continue;  // the leaps themselves: ATTACKS measures them
                err += std::abs(read[j] - truth[size_t(at)]);
                ++n;
            }
            if (n > 0 && err / n < best) best = err / n, bestLag = 1000.0 * lag / rate;
        }
        // Steady notes G1 .. G6 (harmonics 1/h): the mean error in cents once settled.
        double cents = 0.0;
        int notes = 0;
        for (float m = 31.0f; m <= 91.0f; m += 5.0f) {
            Stereo tone;
            tone.sampleRate = rate;
            tone.resize(size_t(0.5f * rate));
            double ph = 0.0;
            for (size_t i = 0; i < tone.size(); ++i) {
                ph += double(midiToHz(m) / rate);
                ph -= std::floor(ph);
                float s = 0.0f;
                for (int h = 1; h <= 10 && h * midiToHz(m) < 0.45f * rate; ++h) s += std::sin(kTwoPi * float(h) * float(ph)) / float(h);
                tone.left[i] = tone.right[i] = 0.25f * s;
            }
            Engine t;
            t.prepare(rate, q);
            t.setSettings(Setup(0).set("glide", 0.0f).set("quality", float(q)).set("voices", 0.0f).settings());
            double sum = 0.0;
            int n = 0;
            for (size_t at = 0; at + 32 <= tone.size(); at += 32) {
                t.process(tone.left.data() + at, tone.right.data() + at, 32);
                if (at > size_t(0.25f * rate)) sum += std::abs(t.readout().midi[0].load() - m) * 100.0, ++n;
            }
            cents += sum / std::max(1, n);
            ++notes;
        }
        static const char* const names[] = {"ECO", "STANDARD", "HIGH", "ULTRA"};
        std::printf("  %-9s steady notes G1..G6: %.2f cents on average\n", names[q], cents / notes);
        std::printf("  %-9s hop %5.2f ms: vibrato followed within %.3f st on average (lag %.1f ms), CPU %.2f %%\n", names[q],
                    1000.0 * e.analyzer().hop() / rate, best, bestLag, cpu);
    }
}

void measureAttacks() {
    std::printf("\n== ATTACKS (plucked notes, leaps of 5 - 12 st, 48 kHz, ALIGNED) ==\n");
    const float rate = 48000.0f, noteS = 0.4f;
    const std::vector<float> line = {57, 64, 52, 69, 60, 72, 55, 67, 59, 71, 62, 50};
    Stereo in;
    in.sampleRate = rate;
    in.resize(size_t(noteS * rate * float(line.size())));
    double phase = 0.0;
    for (size_t i = 0; i < in.size(); ++i) {
        const float t = float(i) / rate;
        const size_t k = std::min(line.size() - 1, size_t(t / noteS));
        const float local = t - float(k) * noteS, f = midiToHz(line[k]);
        phase += double(f / rate);
        phase -= std::floor(phase);
        float s = 0.0f;
        for (int h = 1; h <= 10 && h * f < 0.45f * rate; ++h) s += std::sin(kTwoPi * float(h) * float(phase)) * std::exp(-0.4f * float(h - 1)) / float(h);
        const float env = std::min(1.0f, local / 0.002f) * std::exp(-local / 0.25f);
        in.left[i] = in.right[i] = 0.4f * s * env;
    }
    struct Case { const char* name; bool notes, restart; };
    for (const Case c : {Case{"FOLLOW, 0.2 (no restart)", false, false}, Case{"FOLLOW", false, true}, Case{"NOTES", true, true}}) {
        Engine e;
        e.prepare(rate);
        e.setRestartOnOnset(c.restart);
        e.setSettings(Setup(0).set("glide", 0.0f).set("articulation", c.notes ? 1.0f : 0.0f).set("attack", params::tAttack(0.005f)).settings());
        Stereo out = in;
        const int latency = e.latencySamples();
        std::vector<std::pair<float, float>> track;  // (synth note, output level) every 64 samples
        for (size_t at = 0; at + 64 <= out.size(); at += 64) {
            e.process(out.left.data() + at, out.right.data() + at, 64);
            double p = 0.0;
            for (size_t i = at; i < at + 64; ++i) p += double(out.left[i]) * out.left[i];
            track.push_back({e.readout().midi[0].load(), float(std::sqrt(p / 64.0))});
        }
        double wrongMs = 0.0, wrongEnergy = 0.0, rightEnergy = 0.0, worst = 0.0;
        for (size_t k = 1; k < line.size(); ++k) {
            const size_t from = (size_t(float(k) * noteS * rate) + size_t(latency)) / 64, to = std::min(track.size(), from + size_t(0.15f * rate / 64));
            float peak = 1.0e-9f;
            for (size_t i = from; i < to; ++i) peak = std::max(peak, track[i].second);
            double wrong = 0.0;
            for (size_t i = from; i < to; ++i) {
                const bool off = std::abs(track[i].first - line[k]) > 1.0f;
                const double e2 = double(track[i].second) * track[i].second;
                if (off && track[i].second > 0.1f * peak) wrong += 64.0 / rate * 1000.0;
                (off ? wrongEnergy : rightEnergy) += e2;
            }
            wrongMs += wrong;
            worst = std::max(worst, wrong);
        }
        const int notes = int(line.size()) - 1;
        std::printf("  %-26s wrong pitch after an attack: %5.1f ms on average, %5.1f ms at worst; its share of the attacks' energy %5.1f %%\n", c.name, wrongMs / notes,
                    worst, 100.0 * wrongEnergy / (wrongEnergy + rightEnergy + 1e-30));
    }
}

// STEADY: a sung line with quick round trips (an octave, a fifth, 10 .. 45 ms) and real leaps.
// Counts the round trips that reach the synth and how late the real leaps arrive.
void measureSteady() {
    std::printf("\n== STEADY (round trips of 10..45 ms, real leaps; synth note read every 64 samples) ==\n");
    const float rate = 48000.0f;
    struct Span { float from, to, semitones; };
    const std::vector<Span> notes = {{0, .45f, 57}, {.45f, .95f, 69}, {.95f, 1.45f, 66}, {1.45f, 1.95f, 64}, {1.95f, 2.5f, 59}, {2.5f, 3.0f, 64}};
    const std::vector<Span> trips = {{.20f, .215f, 12}, {.60f, .63f, 7}, {1.10f, 1.145f, -12}, {1.65f, 1.67f, 12}, {2.15f, 2.18f, -7}};
    const std::vector<float> leaps = {.45f, 1.95f, 2.5f};
    const auto pitchAt = [&](float t) {
        float m = notes.back().semitones;
        for (const auto& n : notes) if (t >= n.from && t < n.to) m = n.semitones;
        for (const auto& x : trips) if (t >= x.from && t < x.to) m += x.semitones;
        return m;
    };
    Stereo in;
    in.sampleRate = rate;
    in.resize(size_t(3.0f * rate));
    double phase = 0.0;
    for (size_t i = 0; i < in.size(); ++i) {
        const float t = float(i) / rate, f = midiToHz(pitchAt(t) + .2f * std::sin(kTwoPi * 5.5f * t));
        phase += double(f / rate);
        phase -= std::floor(phase);
        float s = 0.0f;
        for (int k = 1; k <= 12 && k * f < .45f * rate; ++k) s += std::sin(kTwoPi * float(k) * float(phase)) / float(k);
        in.left[i] = in.right[i] = .25f * s;
    }
    for (const float ms : {0.0f, 40.0f, 80.0f}) {
        Engine e;
        e.prepare(rate);
        e.setSettings(Setup(0).set("steady", ms / 120.0f).set("glide", 0.0f).set("latency", 1.0f).settings());
        Stereo out = in;
        std::vector<std::pair<float, float>> track;  // (time, synth note)
        for (size_t at = 0; at + 64 <= out.size(); at += 64) {
            e.process(out.left.data() + at, out.right.data() + at, 64);
            track.push_back({float(at + 64) / rate, e.readout().midi[0].load()});
        }
        int heard = 0;
        for (const auto& x : trips) {
            const float wrong = pitchAt(.5f * (x.from + x.to));
            bool reached = false;
            for (const auto& [t, m] : track) if (t >= x.from && t < x.to + .08f && std::abs(m - wrong) < 1.5f) reached = true;
            heard += reached;
        }
        // A leap's delay, against the same leap with STEADY off (the analysis has its own).
        float late = 0.0f;
        for (const float at : leaps) {
            const float target = pitchAt(at + .3f);  // clear of the round trips
            for (const auto& [t, m] : track) if (t >= at && std::abs(m - target) < 1.0f) { late = std::max(late, t - at); break; }
        }
        std::printf("  STEADY %3.0f ms: %d of %zu round trips reach the synth, real leaps followed after %3.0f ms at most\n", ms, heard, trips.size(), 1000.0 * late);
    }
}

// RANGE: a line over four octaves with octave leaps; where the synth's notes land.
void measureRange() {
    std::printf("\n== RANGE (line C2..C6 with octave leaps, synth note read every 256 samples) ==\n");
    const std::vector<float> line = {36, 48, 60, 72, 84, 72, 60, 64, 67, 79, 55, 43, 62, 74, 50, 69, 81, 57, 45, 60};
    struct Case { const char* name; float lo, hi; };
    for (const Case c : {Case{"off", 12, 108}, Case{"C3-C4 (1 oct)", 48, 60}, Case{"C3-C5 (2 oct)", 48, 72}, Case{"A2-A5 (3 oct)", 45, 81}}) {
        Stereo in = voiceLike(48000.0f, line, 0.5f, -12.0f);
        Engine e;
        e.prepare(48000.0f);
        e.setSettings(Setup(0).set("range_low", params::tRange(c.lo)).set("range_high", params::tRange(c.hi)).set("glide", 0.0f).settings());
        float lowest = 200.0f, highest = -200.0f, last = -1.0f;
        int leaps = 0, outside = 0, reads = 0;
        for (size_t at = 0; at + 256 <= in.size(); at += 256) {
            e.process(in.left.data() + at, in.right.data() + at, 256);
            if (at < 9600 || e.readout().confidence.load() < 0.6f) continue;
            const float m = e.readout().midi[0].load();
            lowest = std::min(lowest, m), highest = std::max(highest, m);
            if (m < c.lo - 1.01f || m > c.hi + 1.01f) ++outside;
            if (last > 0.0f && std::abs(m - last) > 9.0f) ++leaps;
            last = m;
            ++reads;
        }
        std::printf("  %-14s synth from %5.1f to %5.1f, %3d leaps of 9+ semitones, %d of %d reads outside\n", c.name, lowest, highest, leaps, outside, reads);
    }
}

// POLY: the tracker against a list of notes (onset offset midi per line).
struct TruthNote { float t0, t1; int m; };
std::vector<TruthNote> readTruth(const std::string& path) {
    std::vector<TruthNote> v;
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return v;
    TruthNote n;
    while (std::fscanf(f, "%f %f %d", &n.t0, &n.t1, &n.m) == 3) v.push_back(n);
    std::fclose(f);
    return v;
}
struct PolyScore { double pcWrong = 0, pcMiss = 0, pcWant = 0; int wrongClass = 0; int notes = 0, found = 0, ghosts = 0, extraAttacks = 0; double latency = 0, worst = 0; double fpFrames = 0, missFrames = 0, frames = 0, activeFrames = 0; };
// attacks: (time, midi); frames: per hop the keys on
PolyScore scorePoly(const std::vector<TruthNote>& truth, const std::vector<std::pair<float, int>>& attacks,
                    const std::vector<std::pair<float, std::vector<int>>>& frames, bool verbose) {
    PolyScore s;
    s.notes = int(truth.size());
    std::vector<bool> used(attacks.size(), false);
    for (const auto& n : truth) {
        int best = -1;
        for (size_t a = 0; a < attacks.size(); ++a)
            if (!used[a] && attacks[a].second == n.m && attacks[a].first >= n.t0 - 0.03f && attacks[a].first <= n.t0 + 0.15f) { best = int(a); break; }
        if (best >= 0) {
            used[size_t(best)] = true;
            ++s.found;
            const double l = attacks[size_t(best)].first - n.t0;
            s.latency += l;
            s.worst = std::max(s.worst, l);
        } else if (verbose) std::printf("    missed  %6.3f s  midi %d\n", n.t0, n.m);
    }
    if (s.found) s.latency /= s.found;
    for (size_t a = 0; a < attacks.size(); ++a) {
        if (used[a]) continue;
        // an attack on a note that sounds (a retrigger) or on a key that never plays: a ghost
        bool sounding = false;
        for (const auto& n : truth) if (n.m == attacks[a].second && attacks[a].first >= n.t0 && attacks[a].first <= n.t1 + 0.1f) sounding = true;
        if (sounding) ++s.extraAttacks; else ++s.ghosts;
        if (!sounding) {  // out of the chord's pitch classes: heard as a wrong note
            bool inChord = false;
            for (const auto& n : truth) if (attacks[a].first >= n.t0 - 0.05f && attacks[a].first <= n.t1 + 0.1f && (n.m - attacks[a].second) % 12 == 0) inChord = true;
            if (!inChord) ++s.wrongClass;
        }
        if (verbose) {
            std::string near;
            for (const auto& n : truth) if (attacks[a].first >= n.t0 - 0.05f && attacks[a].first <= n.t1 + 0.1f) near += " " + std::to_string(n.m);
            std::printf("    %s %6.3f s  midi %d   (sounding:%s)\n", sounding ? "re-attack" : "GHOST    ", attacks[a].first, attacks[a].second, near.c_str());
        }
    }
    std::array<int, 128> wrongBy{}, missBy{};
    for (const auto& [t, keys] : frames) {
        s.frames += 1;
        // Pitch classes (an octave error is heard as the same chord): wrong ones and missing ones.
        {
            int want = 0, may = 0, have = 0;
            for (const auto& n : truth) {
                if (t >= n.t0 - 0.02f && t <= n.t1 + 0.2f) may |= 1 << (n.m % 12);
                if (t >= n.t0 + 0.08f && t <= n.t1 - 0.02f) want |= 1 << (n.m % 12);
            }
            for (const int m : keys) have |= 1 << (m % 12);
            for (int c = 0; c < 12; ++c) {
                if ((have >> c & 1) && !(may >> c & 1)) s.pcWrong += 1;
                if (want >> c & 1) { s.pcWant += 1; if (!(have >> c & 1)) s.pcMiss += 1; }
            }
        }
        for (const int m : keys) {
            bool ok = false;
            for (const auto& n : truth) if (n.m == m && t >= n.t0 - 0.02f && t <= n.t1 + 0.2f) ok = true;
            if (!ok) s.fpFrames += 1, ++wrongBy[size_t(m)];
        }
        for (const auto& n : truth) {
            if (t < n.t0 + 0.08f || t > n.t1 - 0.02f) continue;
            s.activeFrames += 1;
            if (std::find(keys.begin(), keys.end(), n.m) == keys.end()) s.missFrames += 1, ++missBy[size_t(n.m)];
        }
    }
    if (verbose) {
        std::printf("    wrong frames by key:");
        for (int m = 0; m < 128; ++m) if (wrongBy[size_t(m)] > 20) std::printf(" %d:%d", m, wrongBy[size_t(m)]);
        std::printf("\n    missing frames by key:");
        for (int m = 0; m < 128; ++m) if (missBy[size_t(m)] > 20) std::printf(" %d:%d", m, missBy[size_t(m)]);
        std::printf("\n");
    }
    return s;
}
// JIT-MPE on a file: one line per 20 ms frame, the time the frame describes (its end minus the head's
// delay) and its sounding keys: "t m1 m2 ...". Weights: resources/jitmpe/S-s1.safetensors (or NODAL_MPE).
int multiPitch(const std::string& inPath, const std::string& outPath, int head) {
    Stereo audio;
    std::string error;
    if (!readWav(inPath, audio, error)) return std::printf("%s\n", error.c_str()), 1;
    const char* wpath = std::getenv("NODAL_MPE") ? std::getenv("NODAL_MPE") : "D:/MUSIC/OtherVST/Oathr/nodal/resources/jitmpe/S-s1.safetensors";
    std::ifstream f(wpath, std::ios::binary);
    const std::vector<char> blob((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto mp = std::make_unique<MultiPitch>();
    if (!mp->load(blob.data(), blob.size())) return std::printf("cannot load %s\n", wpath), 1;
    mp->prepare(audio.sampleRate);
    FILE* out = std::fopen(outPath.c_str(), "w");
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < audio.size(); ++i) {
        if (!mp->push(0.5f * (audio.left[i] + audio.right[i]))) continue;
        const double t = (double(i + 1) - double(mp->headDelaySamples(head) + mp->computeDelaySamples())) / audio.sampleRate;
        if (std::getenv("NODAL_MPE_DUMP")) {  // t, then per key: presence logit, onset logit (20 ms), level dB
            std::fprintf(out, "%.3f", t);
            for (int p = 0; p < MultiPitch::kNotes; ++p) std::fprintf(out, " %.2f %.2f %.1f", mp->logit(p, head), mp->onsetLogit(p, 0), mp->levelDb(p));
            std::fprintf(out, "\n");
            continue;
        }
        std::fprintf(out, "%.3f", t);
        for (int p = 0; p < MultiPitch::kNotes; ++p)
            if (mp->active(p, head)) std::fprintf(out, " %d", p + MultiPitch::kLowMidi);
        std::fprintf(out, "\n");
    }
    std::fclose(out);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%ld frames, %.3f ms a frame, %.2f %% of real time\n", mp->frames(), 1000.0 * secs / double(mp->frames()), 100.0 * secs / (double(audio.size()) / audio.sampleRate));
    return 0;
}

int polyTrack(const std::string& inPath, const std::string& truthPath, bool verbose) {
    Stereo audio;
    std::string error;
    if (!readWav(inPath, audio, error)) return std::printf("%s\n", error.c_str()), 1;
    const auto truth = readTruth(truthPath);
    PolyTracker pt;
    const int hop = audio.sampleRate <= 50000.0f ? 256 : 512;
    pt.prepare(audio.sampleRate, hop);
    pt.setThresholds(std::getenv("P_FLOOR") ? float(std::atof(std::getenv("P_FLOOR"))) : -60.0f, std::getenv("P_SENSE") ? float(std::atof(std::getenv("P_SENSE"))) : 0.5f);
    std::vector<std::pair<float, int>> attacks;
    std::vector<std::pair<float, std::vector<int>>> frames;
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < audio.size(); ++i) {
        pt.push(0.5f * (audio.left[i] + audio.right[i]));
        if ((i + 1) % size_t(hop)) continue;
        pt.analyse();
        const float t = float(i + 1) / audio.sampleRate;
        std::vector<int> on;
        for (int m = PolyTracker::kLow; m <= PolyTracker::kHigh; ++m) {
            const auto& k = pt.key(m);
            if (k.on) on.push_back(m);
            if (k.attack) attacks.push_back({t, m});
        }
        frames.push_back({t, on});
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (const char* k = std::getenv("P_SEG")) {  // one key's notes, against the truth
        const int key = std::atoi(k);
        bool was = false;
        float from = 0;
        for (const auto& [t, keys] : frames) {
            const bool on = std::find(keys.begin(), keys.end(), key) != keys.end();
            if (on && !was) from = t;
            if (!on && was) std::printf("    key %d on %.3f .. %.3f\n", key, from, t);
            was = on;
        }
        for (const auto& n : truth) if (n.m == key) std::printf("    truth %d %.3f .. %.3f\n", key, n.t0, n.t1);
    }
    const PolyScore s = scorePoly(truth, attacks, frames, verbose);
    std::printf("POLY %s: %d/%d notes found, latency avg %.1f ms worst %.1f ms, %d ghost notes (%d off the chord), %d re-attacks inside notes, "
                "wrong-key frames %.1f %%, missing frames %.1f %%, CPU %.2f %%\n     pitch classes: wrong %.1f %% of frames, missing %.1f %%\n",
                inPath.c_str(), s.found, s.notes, 1000 * s.latency, 1000 * s.worst, s.ghosts, s.wrongClass, s.extraAttacks,
                100 * s.fpFrames / std::max(1.0, s.frames), 100 * s.missFrames / std::max(1.0, s.activeFrames),
                100 * secs / (double(audio.size()) / audio.sampleRate), 100 * s.pcWrong / std::max(1.0, s.frames), 100 * s.pcMiss / std::max(1.0, s.pcWant));
    return 0;
}

// --sample file.wav: the SPECTRAL / SAMPLE source (its note and loop printed).
std::unique_ptr<Sample> gSample;
bool loadSample(const std::string& path) {
    Stereo a;
    std::string error;
    if (!readWav(path, a, error)) return std::printf("%s\n", error.c_str()), false;
    std::vector<float> mono(a.size());
    for (size_t i = 0; i < a.size(); ++i) mono[i] = 0.5f * (a.left[i] + a.right[i]);
    const auto t0 = std::chrono::steady_clock::now();
    gSample = Sample::analyse(mono, a.sampleRate, path);
    const double ms = 1000.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (!gSample) return std::printf("sample: nothing in %s\n", path.c_str()), false;
    std::fprintf(stderr, "sample: %.2f s, %s %.2f (MIDI), loop %.2f-%.2f, %d spectral frames, analysed in %.0f ms\n", double(gSample->length) / a.sampleRate,
                 gSample->pitched ? "note" : "unpitched", double(hzToMidi(gSample->rootHz)), double(gSample->loopStartFraction()),
                 double(gSample->loopEndFraction()), gSample->spectral->frames, ms);
    return true;
}

int renderFile(const std::string& inPath, const std::string& outPath, const Setup& setup) {
    Stereo audio;
    std::string error;
    if (!readWav(inPath, audio, error)) return std::printf("%s\n", error.c_str()), 1;
    Engine e;
    e.prepare(audio.sampleRate);
    e.setSample(gSample.get());
    e.setSettings(setup.settings());
    const size_t length = audio.size();
    audio.left.resize(length + size_t(audio.sampleRate)), audio.right.resize(length + size_t(audio.sampleRate));  // 1 s of tail
    render(e, audio);
    // Aligned mode: drop the reported latency so the file lines up with its source.
    const size_t latency = size_t(e.latencySamples());
    audio.left.erase(audio.left.begin(), audio.left.begin() + long(latency));
    audio.right.erase(audio.right.begin(), audio.right.begin() + long(latency));
    if (!writeWav(outPath, audio)) return std::printf("cannot write %s\n", outPath.c_str()), 1;
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(_M_X64) || defined(__x86_64__)
    _mm_setcsr(_mm_getcsr() | 0x8040);  // denormals flushed, as the plugin does (ScopedNoDenormals): decaying tails cost nothing
#endif
    // POLY's note network, for every engine made below.
    static std::vector<char> model;
    {
        const char* wpath = std::getenv("NODAL_MPE") ? std::getenv("NODAL_MPE") : "D:/MUSIC/OtherVST/Oathr/nodal/resources/jitmpe/S-s1.safetensors";
        std::ifstream f(wpath, std::ios::binary);
        model.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        PolyTracker::setDefaultModel(model.data(), model.size());
    }
    if (argc >= 2 && !std::strcmp(argv[1], "--quality")) return measureQuality(), 0;
    if (argc >= 2 && !std::strcmp(argv[1], "--breath")) return measureBreath(), 0;
    if (argc >= 2 && !std::strcmp(argv[1], "--presetbreath")) return measurePresetBreath(), 0;
    // --selftest: the FFT against a plain DFT, both ways, at the sizes NODAL uses (AVX2 or not).
    if (argc >= 2 && !std::strcmp(argv[1], "--selftest")) {
        bool ok = true;
        for (int n : {16, 32, 64, 256, 1024, 4096}) {
            RealFft f;
            f.prepare(n);
            std::vector<float> x(static_cast<size_t>(n)), y(static_cast<size_t>(n));
            std::vector<Complex> X(static_cast<size_t>(n / 2 + 1));
            for (int i = 0; i < n; ++i) x[size_t(i)] = std::sin(0.37f * float(i)) + 0.3f * std::cos(1.9f * float(i * i) / float(n)) + float(i % 7) * 0.01f;
            f.forward(x.data(), X.data());
            double err = 0.0, ref = 0.0;
            for (int k = 0; k <= n / 2; ++k) {
                double re = 0.0, im = 0.0;
                for (int i = 0; i < n; ++i) {
                    re += x[size_t(i)] * std::cos(2.0 * 3.14159265358979 * k * i / n);
                    im -= x[size_t(i)] * std::sin(2.0 * 3.14159265358979 * k * i / n);
                }
                err += std::norm(std::complex<double>(re, im) - std::complex<double>(X[size_t(k)]));
                ref += re * re + im * im;
            }
            f.inverse(X.data(), y.data());
            double e2 = 0.0, x2 = 0.0;
            for (int i = 0; i < n; ++i) e2 += double(y[size_t(i)] - x[size_t(i)]) * (y[size_t(i)] - x[size_t(i)]), x2 += double(x[size_t(i)]) * x[size_t(i)];
            const double fdb = 10.0 * std::log10(err / ref + 1e-30), rdb = 10.0 * std::log10(e2 / x2 + 1e-30);
            ok = ok && fdb < -100.0 && rdb < -100.0;
            std::printf("FFT %5d (AVX2 %s): forward %.1f dB from the DFT, round trip %.1f dB\n", n, simd::avx2() ? "on" : "off", fdb, rdb);
        }
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
    // --profile [in.wav]: where the time goes, stage by stage (nodal_render_prof only).
    if (argc >= 2 && !std::strcmp(argv[1], "--profile")) {
#ifdef NODAL_PROFILE
        Stereo source;
        std::string error;
        if (argc >= 3 && !readWav(argv[2], source, error)) return std::printf("%s\n", error.c_str()), 1;
        if (argc < 3) source = voiceLike(48000.0f, {48, 55, 60, 62, 67, 72, 0, 64}, 1.25f, -12.0f);
        struct Case { const char* name; Setup setup; };
        const std::vector<Case> cases = {{"preset 0 (2 voices)", Setup(0)},
                                         {"preset 0, QUALITY ECO", Setup(0).set("quality", 0.0f)},
                                         {"preset 0, QUALITY HIGH", Setup(0).set("quality", 2.0f)},
                                         {"preset 0, QUALITY ULTRA", Setup(0).set("quality", 3.0f)},
                                         {"8 voices, formant, breath", Setup(0).set("voices", 7).set("formant", 1.0f).set("breath", 1.0f).set("spread", 0.7f)},
                                         {"POLY Piano de verre", Setup(72)},
                                         {"POLY 8 voices", Setup(72).set("voices", 7)},
                                         {"worst MONO", Setup(0).set("voices", 7).set("formant", 1.0f).set("breath", 1.0f).set("filter_type", 1.0f).set("filter_res", 0.9f)
                                              .set("drive", 0.5f).set("tone", 0.6f).set("sub", 0.8f).set("articulation", 1.0f).set("note_release", 1.0f)
                                              .set("harm1_on", 1.0f).set("harm2_on", 1.0f).set("harm3_on", 1.0f).set("delay_mix", 0.5f).set("reverb_mix", 0.5f)}};
        for (const auto& c : cases) {
            double best = 1.0e9;
            unsigned long long acc[prof::Count] = {};
            for (int run = 0; run < 3; ++run) {
                Stereo in = source;
                Engine e;
                e.prepare(source.sampleRate);
                e.setSettings(c.setup.settings());
                std::fill(std::begin(prof::acc), std::end(prof::acc), 0ull);
                const auto t0 = std::chrono::steady_clock::now();
                render(e, in, 128);
                const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                if (used < best) best = used, std::copy(std::begin(prof::acc), std::end(prof::acc), std::begin(acc));
            }
            unsigned long long total = 0;
            for (int i : {int(prof::Analyse), int(prof::Hop), int(prof::PolyPush), int(prof::PolyAnalyse), int(prof::Sample)}) total += acc[i];
            const double cpu = 100.0 * best / (double(source.size()) / source.sampleRate);
            std::printf("\n%s: %.2f %% of a core\n", c.name, cpu);
            for (int i = 0; i < prof::Count; ++i)
                if (acc[i] > 0) std::printf("  %-26s %5.1f %%  (%.2f %% of a core)\n", prof::names[i], 100.0 * double(acc[i]) / double(total), cpu * double(acc[i]) / double(total));
        }
        return 0;
#else
        return std::printf("--profile: use nodal_render_prof\n"), 1;
#endif
    }
    if (argc >= 2 && !std::strcmp(argv[1], "--analyse")) {
        const auto t0 = std::chrono::steady_clock::now();
        FactoryTables::get();
        std::printf("factory tables: %.0f ms to build\n", 1000.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        {  // every table: finite, never silent, its preview within -1 .. 1, the menu's names in step
            const auto& ft = FactoryTables::get();
            int bad = 0;
            for (int i = 0; i < ft.count(); ++i) {
                const auto& w = ft.table(i);
                bool finite = true;
                double lowest = 1e9;
                for (int f = 0; f < w.frames; ++f) {
                    double power = 0.0;
                    for (int k = 0; k < kHarmonics; ++k) {
                        const auto c = w.harm[size_t(f) * kHarmonics + size_t(k)];
                        finite = finite && std::isfinite(c.real()) && std::isfinite(c.imag());
                        power += double(std::norm(c));
                    }
                    lowest = std::min(lowest, power);
                }
                float peak = 0.0f;
                for (const float v : w.preview) peak = std::max(peak, std::abs(v));
                const bool ok = finite && lowest > 1e-6 && peak <= 1.0001f && w.name == FactoryTables::names()[size_t(i)];
                if (!ok) { ++bad; std::printf("  table %d %s: finite %d, quietest frame %.2g, preview peak %.2f\n", i, w.name.c_str(), finite, lowest, peak); }
            }
            std::printf("factory tables: %d, %d with a problem\n", ft.count(), bad);
        }
        measurePitch();
        measureLevel();
        measureAliasing();
        measureCpu();
        measureBreath();
        measurePresets();
        measurePresetBreath();
        measureFilter();
        measureAttacks();
        measureQuality();
        measureV03();
        measureSteady();
        measureRange();
        measureSafety();
        return 0;
    }
    if (argc >= 2 && !std::strcmp(argv[1], "--stress")) {  // random automation; reports the slow blocks
        const float rate = 96000.0f;
        const int block = 512;
        Engine e;
        e.prepare(rate);
        Setup setup(0);
        Rng rng;
        std::vector<float> l(block), r(block);
        const auto& specs = params::all();
        for (int b = 0; b < int(30.0f * rate / block); ++b) {
            std::string changed;
            if (rng.uniform() < 0.2f) {
                const size_t i = size_t(rng.next() % specs.size());
                float v = rng.uniform();
                if (specs[i].kind != params::Kind::Float) v = float(rng.next() % std::max<size_t>(2, specs[i].choices.size()));
                setup.values[i] = v;
                changed = specs[i].id + "=" + std::to_string(v);
            }
            for (int k = 0; k < block; ++k) l[size_t(k)] = r[size_t(k)] = rng.bipolar() * 0.5f;
            e.setSettings(setup.settings());
            const auto t0 = std::chrono::steady_clock::now();
            e.process(l.data(), r.data(), block);
            const double ms = 1000.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (ms > 1.0) std::printf("block %5d: %6.2f ms  %s\n", b, ms, changed.c_str());
        }
        return 0;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "--mpe")) return multiPitch(argv[2], argv[3], argc >= 5 ? std::atoi(argv[4]) : 0);
    if (argc >= 4 && !std::strcmp(argv[1], "--polytrack")) return polyTrack(argv[2], argv[3], argc >= 5);
    if (argc >= 3 && !std::strcmp(argv[1], "--source")) {  // the voice-like test phrase, as a file
        Stereo s = voiceLike(48000.0f, {57, 60, 64, 62, 67, 64, 60, 0, 52, 55, 59, 57}, 0.9f, -14.0f);
        return writeWav(argv[2], s) ? 0 : 1;
    }
    if (argc >= 4 && !std::strcmp(argv[1], "--all")) {
        std::filesystem::create_directories(argv[3]);
        for (size_t p = 0; p < presets::all().size(); ++p) {
            const auto& pr = presets::all()[p];
            char name[256];
            std::snprintf(name, sizeof name, "%s/%02zu %s - %s.wav", argv[3], p, pr.category, pr.name);
            if (renderFile(argv[2], name, Setup(int(p)))) return 1;
            std::printf("%s\n", name);
        }
        return 0;
    }
    if (argc < 3) {
        std::printf("usage: nodal_render --analyse | in.wav out.wav [--preset N] [--set id=value ...] | --all in.wav outdir\n");
        return 2;
    }
    Setup setup(0);
    bool loopSet = false;  // the sample's own loop unless --set loop_start / loop_end
    for (int i = 3; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--preset")) setup = Setup(std::atoi(argv[i + 1]));
        else if (!std::strcmp(argv[i], "--sample")) {
            if (!loadSample(argv[i + 1])) return 1;
        }
        else if (!std::strcmp(argv[i], "--set")) {
            const std::string kv = argv[i + 1];
            const auto eq = kv.find('=');
            if (kv.rfind("loop_", 0) == 0) loopSet = true;
            setup.set(kv.substr(0, eq).c_str(), std::stof(kv.substr(eq + 1)));
        }
    }
    if (gSample && !loopSet) setup.set("loop_start", gSample->loopStartFraction()).set("loop_end", gSample->loopEndFraction());
    return renderFile(argv[1], argv[2], setup);
}
