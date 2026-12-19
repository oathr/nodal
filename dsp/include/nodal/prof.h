#pragma once

// Profiling scopes for the measurement build only (nodal_render_prof, NODAL_PROFILE): cycle
// counts per stage. Compiled out everywhere else.
#ifdef NODAL_PROFILE
#include <intrin.h>
namespace nodal::prof {
enum Stage { Analyse, Hop, Cycle, Noise, PolyPush, PolyAnalyse, Voices, Filter, Delay, Reverb, Sample, Tone,
             MpeFront, MpeConv, MpeGather, MpeIntervals, MpeGru, Count };
inline const char* const names[Count] = {"analyse (YIN, envelope)", "hop update (all)", "  cycles (iFFT)", "  breath", "poly push",
                                         "poly analyse (JIT-MPE)", "voices (per sample)", "filter", "delay", "reverb",
                                         "per sample (all)", "tone + drive", "  mpe frontend (FFT, bands)", "  mpe convolutions", "  mpe harmonic gather",
                                         "  mpe intervals", "  mpe GRU + heads"};
inline unsigned long long acc[Count] = {};
struct Scope {
    int i;
    unsigned long long t;
    explicit Scope(int stage) : i(stage), t(__rdtsc()) {}
    ~Scope() { acc[i] += __rdtsc() - t; }
};
}  // namespace nodal::prof
#define NODAL_PROF_CAT2(a, b) a##b
#define NODAL_PROF_CAT(a, b) NODAL_PROF_CAT2(a, b)
#define NODAL_PROF(stage) nodal::prof::Scope NODAL_PROF_CAT(profScope_, __LINE__)(nodal::prof::stage)
#else
#define NODAL_PROF(stage)
#endif
