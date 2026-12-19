#pragma once

#include <utility>

#include "Params.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4305)  // preset values written as double literals into float maps
#endif

// Factory presets. Values are written in real units through the inverse maps of Params.h
// (menus by index, switches 0/1); anything not named keeps its default. The first preset is
// a new instance's. Strings are UTF-8: always juce::String::fromUTF8.
namespace nodal::presets {

struct Preset {
    const char* category;
    const char* name;
    const char* note;
    std::vector<std::pair<const char*, double>> values;
};

// Table indices (FactoryTables::names()).
enum Table { Basic, Pulse, Sweep, Vowel, Hollow, FM, Sync, Fold, Digital, Organ, Shards, Choir };
// QUANTIZE indices (scaleName()).
enum Scale {
    Off, Chromatic, Major, Minor, Dorian, Mixolydian, Lydian, Phrygian, Locrian, WholeTone, HalfWholeDim, WholeHalfDim,
    MinorBlues, MinorPenta, MajorPenta, HarmonicMinor, HarmonicMajor, Dorian4, PhrygianDominant, MelodicMinor,
    LydianAugmented, LydianDominant, SuperLocrian, Spanish8, Bhairav, HungarianMinor, Hirajoshi, InSen, Iwato, Kumoi,
    PelogSelisir, PelogTembung, Messiaen3, Messiaen4, Messiaen5, Messiaen6, Messiaen7
};
enum Breath { Flute, Air, Whisper, Input, White, Pink, Brown, Tape, Vinyl, Hum, Radio, Dust, InputAttacks, InputAir, InputReso };
enum MorphMode { Smooth, WipeUp, WipeDown };
// BREATH by its level: dB under its top (100 %), the control's 40 dB of travel.
inline double breathDb(double db) { return 1.0 + db / 40.0; }
constexpr double voices(int n) { return n - 1; }
// An AKWF table by its name (the TABLE menu's index).
inline double akwf(const char* name) {
    const auto& n = FactoryTables::names();
    for (size_t i = 0; i < n.size(); ++i)
        if (n[i] == name) return params::choiceOfFactory(int(i));
    return 0.0;
}
enum Filter { FilterOff, Ladder, Diode, Ms20, Sem, Ota, DigitalFilter, FormantFilter, Comb, Phaser };
enum Mod { ModOff, Sine, Triangle, Saw, Square, Random, NoteEnv, Level, Brightness };
enum Target { None, Pitch, Position, Cutoff, Resonance, Formant, LevelT, Drive, BreathT, Detune };
enum Division { D32, D16T, D16, D16d, D8T, D8, D8d, D4T, D4, D4d, D2T, D2, D2d, D1 };

inline const std::vector<Preset>& all() {
    using namespace nodal::params;
    static const std::vector<Preset> list = {
        // ------------------------------------------------------------------ BASE
        {"BASE", "Miroir", "Le point de départ : la même note, le même souffle, en synthé.",
         {{"table", Basic}, {"position", 0.62}, {"formant", 0.5}, {"voices", voices(2)}, {"detune", tDetune(10)}, {"breath_mode", Tape}}},

        // ------------------------------------------------------------------ VOIX
        {"VOIX", "Chœur de verre", "Une voix devient un chœur de verre : six voix, formants gardés.",
         {{"breath", breathDb(-16)}, {"table", Choir}, {"position", 0.4}, {"formant", 0.8}, {"voices", voices(6)}, {"detune", tDetune(18)}, {"spread", 0.3},
          {"width", 0.9}, {"breath_mode", Pink}, {"glide", tGlide(0.04)}, {"release", tRelease(3.0 * 0.2)}}},
        {"VOIX", "Robot accordé", "Hauteur ramenée au demi-ton, sans glisse : le robot qui chante juste.",
         {{"bend", 0}, {"table", Digital}, {"position", 0.45}, {"quantize", Chromatic}, {"glide", 0.0}, {"voices", voices(1)}, {"formant", 0.9},
          {"breath_mode", Pink}, {"voiced", 0.8}}},
        {"VOIX", "Vocodeur pastel", "Les voyelles de la voix posées sur une table de voyelles, en majeur.",
         {{"breath", breathDb(-12)}, {"table", Vowel}, {"position", 0.3}, {"track", tBipolar(0.4)}, {"formant", 1.0}, {"quantize", Major}, {"voices", voices(4)},
          {"detune", tDetune(9)}, {"breath_mode", Dust}, {"glide", tGlide(0.03)}}},
        {"VOIX", "Chorale mineure", "Huit voix larges, ramenées en mineur, longue queue.",
         {{"table", Choir}, {"position", 0.6}, {"quantize", Minor}, {"voices", voices(8)}, {"detune", tDetune(22)}, {"spread", 0.4},
          {"width", 1.0}, {"formant", 0.9}, {"breath_mode", Pink}, {"release", tRelease(3.0 * 0.4)}}},
        {"VOIX", "Voix d'orgue", "Registres d'orgue qui prononcent les voyelles.",
         {{"table", Organ}, {"position", 0.35}, {"formant", 0.7}, {"voices", voices(2)}, {"sub", tSub(-14)},
          {"breath_mode", Input}, {"release", tRelease(3.0 * 0.25)}}},
        {"VOIX", "Ange à l'octave", "Une octave au-dessus, voyelles un peu plus graves pour rester humaines.",
         {{"table", Choir}, {"position", 0.2}, {"transpose", tSemitones(12)}, {"formant", 0.6}, {"formant_shift", 0.5 - 3.0 / 24.0},
          {"voices", voices(4)}, {"detune", tDetune(12)}, {"width", 0.8}, {"breath_mode", Tape}, {"tone", tTone(8000)}}},
        {"VOIX", "Basse chantée", "Une octave plus bas, formants remontés : on comprend encore les mots.",
         {{"bend", 0.4}, {"table", Hollow}, {"position", 0.3}, {"transpose", tSemitones(-12)}, {"sub", tSub(-6)}, {"voices", voices(1)}, {"formant", 0.7},
          {"formant_shift", 0.5 + 4.0 / 24.0}, {"breath_mode", Input}, {"drive", 0.2}}},
        {"VOIX", "Voix FM", "FM qui s'ouvre avec la brillance de la voix, en dorien.",
         {{"table", FM}, {"position", 0.4}, {"track", tBipolar(0.5)}, {"formant", 0.8}, {"voices", voices(2)}, {"detune", tDetune(6)},
          {"breath_mode", White}, {"breath_tone", 0.35}, {"quantize", Dorian}}},
        {"VOIX", "Talkbox", "Sync saturée, formants à fond : la voix qui parle dans un tuyau.",
         {{"bend", 0.6}, {"table", Sync}, {"position", 0.5}, {"formant", 1.0}, {"voices", voices(1)}, {"drive", 0.3}, {"tone", tTone(5000)},
          {"breath_mode", Pink}, {"glide", tGlide(0.02)}, {"track", tBipolar(0.3)}}},
        {"VOIX", "Murmure", "Surtout du souffle qui garde les voyelles, un peu de note dessous.",
         {{"breath", breathDb(-2)}, {"table", Vowel}, {"position", 0.7}, {"formant", 1.0}, {"breath_mode", Tape}, {"voices", voices(3)},
          {"voiced", 0.2}, {"tone", tTone(6000)}, {"mix", 0.9}}},

        // ------------------------------------------------------------------ SOUFFLE
        {"SOUFFLE", "Flûte en FM", "Le souffle de flûte reste, la note passe dans une FM qui s'ouvre quand on joue fort.",
         {{"breath", breathDb(-9)}, {"table", FM}, {"position", 0.25}, {"track", tBipolar(0.5)}, {"formant", 0.3}, {"voices", voices(1)},
          {"breath_mode", Pink}, {"detune", tDetune(6)}}},
        {"SOUFFLE", "Flûte de verre", "Presque une sinusoïde, beaucoup de souffle sur les harmoniques.",
         {{"breath", breathDb(-9)}, {"table", Basic}, {"position", 0.05}, {"track", tBipolar(0.2)}, {"formant", 0.2}, {"voices", voices(2)}, {"detune", tDetune(4)},
          {"breath_mode", Tape}, {"tone", tTone(10000)}}},
        {"SOUFFLE", "Shakuhachi", "Creux, très soufflé, ramené sur la gamme In-Sen.",
         {{"breath", breathDb(-7)}, {"table", Hollow}, {"position", 0.2}, {"quantize", InSen}, {"breath_mode", Pink}, {"formant", 0.2},
          {"voices", voices(1)}, {"glide", tGlide(0.06)}, {"release", tRelease(3.0 * 0.25)}}},
        {"SOUFFLE", "Orgue d'air", "Registres d'orgue, sous-octave, longue queue, air brillant.",
         {{"breath", breathDb(-16)}, {"table", Organ}, {"position", 0.5}, {"sub", tSub(-12)}, {"voices", voices(3)}, {"formant", 0.2}, {"release", tRelease(3.0 * 0.35)},
          {"breath_mode", Tape}}},
        {"SOUFFLE", "Pan au vent", "Flûte de Pan éparpillée sur une pentatonique majeure.",
         {{"breath", breathDb(-9)}, {"table", Basic}, {"position", 0.15}, {"breath_mode", Dust}, {"voices", voices(3)}, {"detune", tDetune(8)},
          {"spread", 0.2}, {"quantize", MajorPenta}}},
        {"SOUFFLE", "Sax numérique", "Impulsion qui s'ouvre avec le souffle, un peu de grain.",
         {{"breath", breathDb(-16)}, {"table", Pulse}, {"position", 0.25}, {"track", tBipolar(0.6)}, {"formant", 0.6}, {"drive", 0.25}, {"voices", voices(2)},
          {"breath_mode", Input}, {"tone", tTone(7000)}}},
        {"SOUFFLE", "Clarinette creuse", "Harmoniques impaires, souffle de bois.",
         {{"breath", breathDb(-12)}, {"table", Hollow}, {"position", 0.45}, {"track", tBipolar(0.3)}, {"formant", 0.3}, {"voices", voices(1)},
          {"breath_mode", Pink}, {"glide", tGlide(0.02)}}},
        {"SOUFFLE", "Ocarina", "Une octave au-dessus, ronde, en majeur.",
         {{"bend", 0.6}, {"breath", breathDb(-10)}, {"table", Basic}, {"position", 0.12}, {"transpose", tSemitones(12)}, {"formant", 0.1}, {"voices", voices(1)},
          {"breath_mode", Tape}, {"quantize", Major}, {"glide", tGlide(0.03)}}},

        // ------------------------------------------------------------------ CORDES
        {"CORDES", "Violon synthétique", "Scie large et brillante qui suit l'archet.",
         {{"table", Basic}, {"position", 0.64}, {"track", tBipolar(0.3)}, {"voices", voices(5)}, {"detune", tDetune(15)}, {"width", 0.8},
          {"formant", 0.6}, {"tone", tTone(7000)}, {"breath_mode", White}, {"breath_tone", 0.35}}},
        {"CORDES", "Violoncelle sous-octave", "Une octave plus bas, creux, avec une sous-basse.",
         {{"table", Hollow}, {"position", 0.6}, {"transpose", tSemitones(-12)}, {"sub", tSub(-8)}, {"voices", voices(3)}, {"formant", 0.5},
          {"release", tRelease(3.0 * 0.18)}, {"breath_mode", Input}}},
        {"CORDES", "Quatuor de verre", "Quatre voix éclatées, mineur harmonique.",
         {{"table", Shards}, {"position", 0.3}, {"voices", voices(4)}, {"detune", tDetune(10)}, {"spread", 0.5}, {"width", 1.0},
          {"formant", 0.5}, {"release", tRelease(3.0 * 0.3)}, {"quantize", HarmonicMinor}}},
        {"CORDES", "Archet granuleux", "L'archet en grains courts piochés dans le dernier quart de seconde.",
         {{"table", Basic}, {"position", 0.66}, {"voices", voices(6)}, {"detune", tDetune(14)},
          {"formant", 0.5}, {"width", 0.9}}},
        {"CORDES", "Ensemble 80", "Impulsion large, huit voix, filtre : un ensemble de cordes à l'ancienne.",
         {{"table", Pulse}, {"position", 0.1}, {"voices", voices(8)}, {"detune", tDetune(25)}, {"width", 1.0}, {"tone", tTone(6000)},
          {"release", tRelease(3.0 * 0.4)}, {"formant", 0.3}}},
        {"CORDES", "Alto sombre", "Pic résonant bas, filtre fermé.",
         {{"table", Sweep}, {"position", 0.15}, {"formant", 0.7}, {"voices", voices(3)}, {"tone", tTone(3000)}, {"release", tRelease(3.0 * 0.3)},
          {"breath_mode", Input}}},
        {"CORDES", "Violon fantôme", "Une octave au-dessus, en grains, avec de l'air.",
         {{"table", Choir}, {"position", 0.9}, {"transpose", tSemitones(12)}, {"voices", voices(4)}, 
          {"breath_mode", Tape}, {"tone", tTone(9000)}, {"mix", 0.8}}},
        {"CORDES", "Contrebasse", "Une octave plus bas, sous-basse, filtre bas.",
         {{"bend", 0.5}, {"table", Basic}, {"position", 0.45}, {"transpose", tSemitones(-12)}, {"sub", tSub(-3)}, {"voices", voices(1)}, {"tone", tTone(1500)},
          {"drive", 0.15}, {"formant", 0.3}}},

        // ------------------------------------------------------------------ GUITARE
        {"GUITARE", "Lead synchro", "Sync qui s'ouvre avec l'attaque, saturé : un lead de guitare-synthé.",
         {{"table", Sync}, {"position", 0.35}, {"track", tBipolar(0.7)}, {"drive", 0.35}, {"voices", voices(1)}, {"glide", tGlide(0.01)},
          {"release", tRelease(3.0 * 0.2)}, {"formant", 0.3}, {"voiced", 0.8}}},
        {"GUITARE", "Pluck numérique", "Impulsion étroite, relâchement court, filtré.",
         {{"bend", 0.25}, {"table", Pulse}, {"position", 0.3}, {"release", tRelease(3.0 * 0.06)}, {"tone", tTone(4500)}, {"voices", voices(2)}, {"formant", 0.2},
          {"breath", 0.0}}},
        {"GUITARE", "Guitare-orgue", "Registres d'orgue sous les doigts, sous-octave légère.",
         {{"bend", 0.4}, {"table", Organ}, {"position", 0.6}, {"voices", voices(2)}, {"sub", tSub(-10)}, {"release", tRelease(3.0 * 0.15)}, {"formant", 0.1},
          {"tone", tTone(6000)}}},
        {"GUITARE", "Fuzz pliée", "Plus on attaque fort et brillant, plus la table se replie.",
         {{"table", Fold}, {"position", 0.4}, {"track", tBipolar(0.8)}, {"drive", 0.7}, {"voices", voices(2)}, {"tone", tTone(5000)},
          {"formant", 0.2}}},
        {"GUITARE", "Arpège de verre", "Éclats courts, pentatonique majeure, un peu éparpillés.",
         {{"bend", 0.25}, {"table", Shards}, {"position", 0.5}, {"release", tRelease(3.0 * 0.09)}, {"quantize", MajorPenta}, {"voices", voices(3)}, {"width", 0.7},
          }},
        {"GUITARE", "Bourdon fixe", "La note ne bouge plus (do 2) : la dynamique et la brillance du jeu font vivre la table. Marche avec des accords.",
         {{"table", Sweep}, {"position", 0.3}, {"pitch_mode", 1}, {"fixed_note", tNote(36)}, {"track", tBipolar(0.8)}, {"formant", 1.0},
          {"voices", voices(5)}, {"detune", tDetune(20)}, {"release", tRelease(3.0 * 0.4)}}},
        {"GUITARE", "Basse synthé", "Une octave plus bas, impulsion, sous-basse, saturée.",
         {{"bend", 0.25}, {"table", Pulse}, {"position", 0.2}, {"transpose", tSemitones(-12)}, {"sub", tSub(-6)}, {"voices", voices(1)},
          {"release", tRelease(3.0 * 0.08)}, {"tone", tTone(1800)}, {"drive", 0.3}}},
        {"GUITARE", "Sitar numérique", "Sync aigre, gamme Bhairav, glisse courte.",
         {{"bend", 0.6}, {"table", Sync}, {"position", 0.8}, {"quantize", Bhairav}, {"voices", voices(2)}, {"detune", tDetune(5)}, {"formant", 0.4},
          {"glide", tGlide(0.015)}, {"breath_mode", Input}}},

        // ------------------------------------------------------------------ LEAD
        {"LEAD", "Lead 8 bits", "Marches numériques, demi-ton strict, aucune glisse.",
         {{"bend", 0.3}, {"table", Digital}, {"position", 0.9}, {"quantize", Chromatic}, {"glide", 0.0}, {"voices", voices(1)}}},
        {"LEAD", "Scie géante", "Huit scies désaccordées, très larges.",
         {{"table", Basic}, {"position", 0.66}, {"voices", voices(8)}, {"detune", tDetune(30)}, {"width", 1.0}, {"glide", tGlide(0.04)},
          {"tone", tTone(9000)}}},
        {"LEAD", "Lead d'Orient", "Creux, saturé, phrygien dominant.",
         {{"table", Hollow}, {"position", 0.5}, {"quantize", PhrygianDominant}, {"glide", tGlide(0.05)}, {"voices", voices(2)},
          {"formant", 0.3}, {"drive", 0.2}}},
        {"LEAD", "Lead voyelle", "La brillance du jeu fait parcourir les voyelles, en dorien.",
         {{"table", Vowel}, {"position", 0.5}, {"track", tBipolar(1.0)}, {"formant", 0.5}, {"voices", voices(2)}, {"drive", 0.2},
          {"quantize", Dorian}}},
        {"LEAD", "Lead Messiaen", "FM sur le troisième mode de Messiaen.",
         {{"bend", 0.5}, {"table", FM}, {"position", 0.6}, {"quantize", Messiaen3}, {"voices", voices(3)}, {"spread", 0.3}, {"glide", tGlide(0.03)}}},
        {"LEAD", "Lead Hirajoshi", "Éclats et souffle de flûte, gamme Hirajoshi.",
         {{"bend", 0.5}, {"breath", breathDb(-12)}, {"table", Shards}, {"position", 0.2}, {"quantize", Hirajoshi}, {"voices", voices(2)}, {"breath_mode", Pink},
          {"glide", tGlide(0.06)}}},

        // ------------------------------------------------------------------ PAD
        {"PAD", "Nappe lydienne", "Chœur large en lydien, glisse lente, très longue queue.",
         {{"table", Choir}, {"position", 0.5}, {"quantize", Lydian}, {"voices", voices(8)}, {"detune", tDetune(20)}, {"spread", 0.5},
          {"width", 1.0}, {"release", tRelease(3.0 * 0.9)}, {"glide", tGlide(0.3)}, {"tone", tTone(6000)}}},
        {"PAD", "Brume", "Chœur lointain, grains longs, chuchotement, filtre fermé.",
         {{"breath", breathDb(-9)}, {"table", Choir}, {"position", 0.7}, {"voices", voices(6)}, {"formant", 0.7},
          {"breath_mode", Pink}, {"tone", tTone(3000)}, {"glide", tGlide(0.2)}, {"release", tRelease(3.0 * 0.5)}}},
        {"PAD", "Givre", "Une octave au-dessus, éclats éparpillés sur une seconde.",
         {{"table", Shards}, {"position", 0.9}, {"voices", voices(8)},
          {"transpose", tSemitones(12)}, {"width", 1.0}, {"release", tRelease(3.0 * 0.8)}, {"tone", tTone(10000)}}},
        {"PAD", "Nappe sous-octave", "Orgue doux une octave plus bas, six voix.",
         {{"table", Organ}, {"position", 0.3}, {"transpose", tSemitones(-12)}, {"sub", tSub(-10)}, {"voices", voices(6)},
          {"detune", tDetune(15)}, {"release", tRelease(3.0 * 0.8)}, {"glide", tGlide(0.2)}}},
        {"PAD", "Aube", "Chaque voix lit une autre région de la table, en majeur.",
         {{"table", Sweep}, {"position", 0.6}, {"track", tBipolar(0.5)}, {"voices", voices(7)}, {"detune", tDetune(18)}, {"spread", 0.7},
          {"release", tRelease(3.0 * 1.0)}, {"quantize", Major}, {"width", 1.0}}},
        {"PAD", "Velours", "Creux, filtré bas, souffle sombre.",
         {{"table", Hollow}, {"position", 0.7}, {"voices", voices(6)}, {"detune", tDetune(12)}, {"tone", tTone(2500)}, {"release", tRelease(3.0 * 0.7)},
          {"breath_mode", Input}}},
        {"PAD", "Cathédrale", "Plein jeu d'orgue, huit voix, dorien.",
         {{"table", Organ}, {"position", 0.8}, {"voices", voices(8)}, {"detune", tDetune(10)}, {"spread", 0.3}, {"release", tRelease(3.0 * 1.0)},
          {"quantize", Dorian}, {"sub", tSub(-18)}}},
        {"PAD", "Halo", "Une quinte au-dessus, voyelles en grains, majeur.",
         {{"table", Vowel}, {"position", 0.8}, {"voices", voices(7)}, 
          {"transpose", tSemitones(7)}, {"quantize", Major}, {"formant", 0.5}, {"width", 1.0}, {"release", tRelease(3.0 * 0.6)}}},

        // ------------------------------------------------------------------ TEXTURE
        {"TEXTURE", "Nuage de grains", "Huit voix piochent dans les deux dernières secondes : la phrase en nuage.",
         {{"table", Shards}, {"position", 0.5}, {"voices", voices(8)}, {"spread", 0.6},
          {"width", 1.0}, {"mix", 0.85}, {"formant", 0.4}}},
        {"TEXTURE", "Constellation", "Une octave au-dessus, en pentatonique, des grains courts qui scintillent.",
         {{"bend", 0.4}, {"table", Shards}, {"position", 0.8}, {"quantize", MajorPenta}, {"voices", voices(8)},
          {"transpose", tSemitones(12)}, {"width", 1.0}, {"glide", 0.0}}},
        {"TEXTURE", "Poussière", "Grains de 30 ms, marches numériques, air.",
         {{"table", Digital}, {"position", 0.6}, {"voices", voices(8)}, {"width", 1.0},
          {"tone", tTone(7000)}, {"breath_mode", Tape}}},
        {"TEXTURE", "Écho de soi", "Les deux dernières secondes rejouées lentement par-dessus.",
         {{"table", Choir}, {"position", 0.4}, {"voices", voices(6)}, {"glide", tGlide(0.3)},
          {"mix", 0.7}, {"release", tRelease(3.0 * 0.6)}}},
        {"TEXTURE", "Gamelan", "Éclats métalliques sur le pelog selisir, éparpillés.",
         {{"bend", 0.2}, {"table", Shards}, {"position", 0.35}, {"quantize", PelogSelisir}, 
          {"voices", voices(6)}, {"release", tRelease(3.0 * 0.15)}}},
        {"TEXTURE", "Jardin de pierre", "Creux et soufflé, gamme Kumoi, en grains.",
         {{"bend", 0.3}, {"breath", breathDb(-12)}, {"table", Hollow}, {"position", 0.3}, {"quantize", Kumoi}, {"voices", voices(4)},
          {"breath_mode", Dust}}},
        {"TEXTURE", "Kaléidoscope", "Toutes les régions de la table à la fois, par tons entiers.",
         {{"table", Sweep}, {"position", 0.5}, {"spread", 1.0}, {"voices", voices(8)}, 
          {"quantize", WholeTone}, {"width", 1.0}}},

        // ------------------------------------------------------------------ FX
        {"FX", "Plaque de Chladni", "Chaque voix lit une autre région de la table : la plaque change de mode.",
         {{"table", Sweep}, {"position", 0.5}, {"voices", voices(4)}, {"spread", 0.8}, 
          {"formant", 0.4}}},
        {"FX", "Octave dessous", "L'original garde sa place, le synthé double une octave plus bas.",
         {{"table", Basic}, {"position", 0.33}, {"transpose", tSemitones(-12)}, {"voices", voices(1)}, {"formant", 0.4}, {"sub", tSub(-6)},
          {"mix", 0.55}}},
        {"FX", "Fold sauvage", "Plus on joue fort et brillant, plus la table se replie.",
         {{"table", Fold}, {"position", 0.1}, {"track", tBipolar(1.0)}, {"drive", 0.6}, {"voices", voices(2)}, {"formant", 0.3}}},
        {"FX", "Robot dissonant", "Super locrien, désaccord fort, saturé.",
         {{"bend", 0.3}, {"table", Digital}, {"position", 0.2}, {"quantize", SuperLocrian}, {"voices", voices(3)}, {"detune", tDetune(40)}, {"drive", 0.4}}},

        // ------------------------------------------------------------------ NOTES (0.3)
        {"NOTES", "Pluck en notes", "Chaque attaque devient une note pincée, juste dès le départ ; écho à la croche pointée.",
         {{"bend", 0.15}, {"table", akwf("Pluck")}, {"position", 0.5}, {"articulation", 1}, {"attack", tAttack(0.002)}, {"decay", tDecay(0.35)}, {"sustain", 0.25},
          {"note_release", tDecay(0.25)}, {"dynamics", 0.2}, {"voices", voices(2)}, {"detune", tDetune(6)}, {"breath", 0.0}, {"glide", 0.0},
          {"delay_mix", 0.3}, {"delay_sync", 1}, {"delay_div", D8d}, {"delay_feedback", 0.4}, {"reverb_mix", 0.15}}},
        {"NOTES", "Basse synthé", "Une octave plus bas, filtre ladder qui s'ouvre à chaque note, compressé.",
         {{"bend", 0.25}, {"table", Basic}, {"position", 0.3}, {"transpose", tSemitones(-12)}, {"articulation", 1}, {"attack", tAttack(0.003)}, {"decay", tDecay(0.5)},
          {"sustain", 0.6}, {"note_release", tDecay(0.12)}, {"compress", tCompress(3.0)}, {"voices", voices(1)}, {"sub", tSub(-10)}, {"breath", 0.0},
          {"glide", 0.0}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(500)}, {"filter_res", 0.45}, {"filter_env", 0.5},
          {"mod1_source", NoteEnv}, {"mod1_target", Cutoff}, {"mod1_amount", tBipolar(0.5)}}},
        {"NOTES", "Lead legato", "Les notes liées glissent au lieu de repartir ; synchro brillante, écho ping-pong.",
         {{"bend", 0.6}, {"table", Sync}, {"position", 0.55}, {"articulation", 1}, {"legato", 1}, {"glide", tGlide(0.06)}, {"attack", tAttack(0.008)}, {"sustain", 0.9},
          {"note_release", tDecay(0.3)}, {"voices", voices(3)}, {"detune", tDetune(10)}, {"breath", 0.0}, {"delay_mix", 0.25}, {"delay_sync", 1},
          {"delay_div", D8}, {"delay_feedback", 0.45}, {"reverb_mix", 0.2}}},
        {"NOTES", "Piano électrique", "Attaque franche, longue chute : un piano électrique joué à la voix ou à la guitare.",
         {{"bend", 0.1}, {"table", akwf("E-Piano 1")}, {"position", 0.4}, {"articulation", 1}, {"attack", tAttack(0.003)}, {"decay", tDecay(1.4)}, {"sustain", 0.25},
          {"note_release", tDecay(0.5)}, {"dynamics", 0.3}, {"voices", voices(2)}, {"detune", tDetune(5)}, {"breath", 0.0}, {"glide", 0.0},
          {"quantize", Chromatic}, {"reverb_mix", 0.25}, {"reverb_size", 0.5}, {"reverb_decay", tReverbDecay(2.0)}}},
        {"NOTES", "Wah automatique", "Chaque note ouvre un filtre passe-bande : la wah se joue toute seule.",
         {{"bend", 0.4}, {"table", akwf("Electric Gtr 1")}, {"position", 0.5}, {"articulation", 1}, {"attack", tAttack(0.004)}, {"decay", tDecay(0.6)}, {"sustain", 0.7},
          {"voices", voices(2)}, {"breath", 0.0}, {"filter_type", Sem}, {"filter_mode", 1}, {"filter_cutoff", tFilter(400)}, {"filter_res", 0.7},
          {"mod1_source", NoteEnv}, {"mod1_target", Cutoff}, {"mod1_amount", tBipolar(0.6)}, {"drive", 0.3}}},

        // ------------------------------------------------------------------ HARMONIE (0.3)
        {"HARMONIE", "Tierces en mineur", "Une tierce et une quinte au-dessus, dans la gamme : la tierce est mineure ou majeure selon la note.",
         {{"bend", 0.5}, {"table", Choir}, {"position", 0.45}, {"quantize", Minor}, {"formant", 0.7}, {"voices", voices(2)}, {"detune", tDetune(8)}, {"breath", 0.0},
          {"harm1_on", 1}, {"harm1_semi", tHarmony(4)}, {"harm1_level", 0.6}, {"harm2_on", 1}, {"harm2_semi", tHarmony(7)}, {"harm2_level", 0.5},
          {"reverb_mix", 0.2}}},
        {"HARMONIE", "Octaves", "L'octave au-dessus et l'octave en dessous, à l'orgue.",
         {{"bend", 0.5}, {"table", akwf("Organ 1")}, {"position", 0.5}, {"voices", voices(1)}, {"breath", 0.0}, {"harm1_on", 1}, {"harm1_semi", tHarmony(12)},
          {"harm1_level", 0.45}, {"harm1_pan", tBipolar(-0.3)}, {"harm3_on", 1}, {"harm3_semi", tHarmony(-12)}, {"harm3_level", 0.6},
          {"harm3_pan", tBipolar(0.3)}, {"reverb_mix", 0.2}}},
        {"HARMONIE", "Chœur à quatre", "Quatre voix en majeur (tierce, quinte, octave), larges, dans une grande salle.",
         {{"bend", 0.5}, {"table", akwf("Voice 1")}, {"position", 0.5}, {"quantize", Major}, {"formant", 0.8}, {"voices", voices(3)}, {"detune", tDetune(14)},
          {"width", 0.9}, {"breath", 0.0}, {"harm1_on", 1}, {"harm1_semi", tHarmony(4)}, {"harm1_level", 0.55}, {"harm1_pan", tBipolar(-0.5)},
          {"harm2_on", 1}, {"harm2_semi", tHarmony(7)}, {"harm2_level", 0.5}, {"harm2_pan", tBipolar(0.5)}, {"harm3_on", 1},
          {"harm3_semi", tHarmony(12)}, {"harm3_level", 0.35}, {"reverb_mix", 0.35}, {"reverb_size", 0.85}, {"reverb_decay", tReverbDecay(4.0)}}},
        {"HARMONIE", "Quintes à vide", "La quinte et la quarte en dessous : un bourdon creux sous la mélodie.",
         {{"bend", 0.4}, {"table", Hollow}, {"position", 0.4}, {"voices", voices(2)}, {"breath", 0.0}, {"harm1_on", 1}, {"harm1_semi", tHarmony(7)}, {"harm1_level", 0.5},
          {"harm2_on", 1}, {"harm2_semi", tHarmony(-5)}, {"harm2_level", 0.5}, {"reverb_mix", 0.3}, {"reverb_decay", tReverbDecay(5.0)}}},

        // ------------------------------------------------------------------ ESPACE (0.3)
        {"ESPACE", "Écho cosmique", "Écho synchronisé en ping-pong dans une longue réverbe ; la table respire lentement.",
         {{"table", Sweep}, {"position", 0.4}, {"voices", voices(4)}, {"detune", tDetune(12)}, {"breath", 0.0}, {"mod1_source", Sine},
          {"mod1_target", Position}, {"mod1_rate", tModRate(0.15)}, {"mod1_amount", tBipolar(0.5)}, {"delay_mix", 0.45}, {"delay_sync", 1},
          {"delay_div", D4d}, {"delay_feedback", 0.6}, {"delay_tone", 0.45}, {"reverb_mix", 0.4}, {"reverb_size", 0.9}, {"reverb_decay", tReverbDecay(7.0)}}},
        {"ESPACE", "Vibrato chanté", "Une flûte avec son vibrato à elle et un peu de salle.",
         {{"table", akwf("Flute 1")}, {"position", 0.5}, {"voices", voices(1)}, {"breath", breathDb(-18)}, {"breath_mode", Pink}, {"mod1_source", Sine},
          {"mod1_target", Pitch}, {"mod1_rate", tModRate(5.5)}, {"mod1_amount", tBipolar(0.1)}, {"reverb_mix", 0.25}}},
        {"ESPACE", "Glitch aléatoire", "La position saute au hasard, le volume hache en carré, écho à la double.",
         {{"bend", 0.3}, {"table", Digital}, {"position", 0.5}, {"voices", voices(2)}, {"breath", 0.0}, {"mod1_source", Random}, {"mod1_target", Position},
          {"mod1_rate", tModRate(8.0)}, {"mod1_amount", tBipolar(0.8)}, {"mod2_source", Square}, {"mod2_target", LevelT}, {"mod2_rate", tModRate(4.0)},
          {"mod2_amount", tBipolar(-0.6)}, {"delay_mix", 0.3}, {"delay_sync", 1}, {"delay_div", D16}, {"delay_feedback", 0.3}}},

        // ------------------------------------------------------------------ POLY (0.4): chords, one note per key
        {"POLY KEYS", "Piano de verre", "Un piano devient un sinus pur, note par note, comme le modèle : simple et doux.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.0}, {"voices", voices(1)}, {"attack", tAttack(0.005)}, {"decay", tDecay(1.2)}, {"sustain", 0.6}, {"note_release", tDecay(0.4)}, {"dynamics", 0.7}, {"reverb_mix", 0.2}, {"output", tOutput(3)}}},
        {"POLY KEYS", "Boîte à musique", "Une octave au-dessus, sinus qui tinte et s’éteint, petit écho pointé.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.08}, {"voices", voices(1)}, {"transpose", tSemitones(12)}, {"attack", tAttack(0.002)}, {"decay", tDecay(0.6)}, {"sustain", 0.15}, {"note_release", tDecay(0.6)}, {"dynamics", 0.8}, {"delay_mix", 0.2}, {"delay_sync", 1}, {"delay_div", D8d}, {"delay_feedback", 0.35}, {"reverb_mix", 0.3}, {"output", tOutput(9)}}},
        {"POLY PAD", "Coton", "Triangle à trois voix, attaque lente, filtre doux : un nuage tiède.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.25}, {"voices", voices(3)}, {"detune", tDetune(10)}, {"attack", tAttack(0.08)}, {"decay", tDecay(1.0)}, {"sustain", 0.8}, {"note_release", tDecay(0.8)}, {"dynamics", 0.6}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(3000)}, {"filter_res", 0.15}, {"reverb_mix", 0.35}, {"output", tOutput(2.7)}}},
        {"POLY PLUCK", "Bulles", "Petites notes courtes une octave plus haut, ping-pong en doubles croches.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.1}, {"voices", voices(2)}, {"detune", tDetune(6)}, {"transpose", tSemitones(12)}, {"attack", tAttack(0.003)}, {"decay", tDecay(0.25)}, {"sustain", 0.1}, {"note_release", tDecay(0.3)}, {"dynamics", 0.8}, {"delay_mix", 0.3}, {"delay_sync", 1}, {"delay_div", D16}, {"delay_feedback", 0.4}, {"reverb_mix", 0.25}, {"output", tOutput(11)}}},
        {"POLY PLUCK", "Kalimba douce", "Une lame pincée : attaque nette, pas de tenue.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", akwf("Pluck")}, {"position", 0.5}, {"voices", voices(1)}, {"attack", tAttack(0.002)}, {"decay", tDecay(0.5)}, {"sustain", 0.0}, {"note_release", tDecay(0.3)}, {"dynamics", 0.8}, {"reverb_mix", 0.2}, {"output", tOutput(12)}}},
        {"POLY PAD", "Pad cristal", "Cinq voix désaccordées, la table qui respire, grande salle.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.45}, {"voices", voices(5)}, {"detune", tDetune(18)}, {"spread", 0.25}, {"width", 0.9}, {"attack", tAttack(0.25)}, {"decay", tDecay(1.5)}, {"sustain", 0.85}, {"note_release", tDecay(1.5)}, {"dynamics", 0.5}, {"mod1_source", Sine}, {"mod1_target", Position}, {"mod1_rate", tModRate(0.2)}, {"mod1_amount", tBipolar(0.3)}, {"reverb_mix", 0.45}, {"reverb_size", 0.85}, {"reverb_decay", tReverbDecay(5.0)}, {"output", tOutput(-3)}}},
        {"POLY KEYS", "Keys 80s", "Un piano électrique à deux voix, écho pointé : la ballade synthpop.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", akwf("E-Piano 1")}, {"position", 0.4}, {"voices", voices(2)}, {"detune", tDetune(8)}, {"attack", tAttack(0.003)}, {"decay", tDecay(1.2)}, {"sustain", 0.3}, {"note_release", tDecay(0.4)}, {"dynamics", 0.8}, {"delay_mix", 0.2}, {"delay_sync", 1}, {"delay_div", D8d}, {"reverb_mix", 0.2}, {"output", tOutput(7)}}},
        {"POLY LEAD", "Super saw", "Sept dents de scie très ouvertes : les accords de la trance.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.66}, {"voices", voices(7)}, {"detune", tDetune(25)}, {"spread", 0.3}, {"width", 1.0}, {"attack", tAttack(0.01)}, {"decay", tDecay(0.8)}, {"sustain", 0.9}, {"note_release", tDecay(0.3)}, {"dynamics", 0.5}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(4000)}, {"filter_res", 0.2}, {"reverb_mix", 0.25}, {"output", tOutput(2.3)}}},
        {"POLY KEYS", "Orgue rêveur", "Un orgue qui tient, un vibrato léger, un peu de salle.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Organ}, {"position", 0.3}, {"voices", voices(2)}, {"detune", tDetune(6)}, {"attack", tAttack(0.03)}, {"decay", tDecay(0.5)}, {"sustain", 1.0}, {"note_release", tDecay(0.2)}, {"dynamics", 0.4}, {"mod1_source", Sine}, {"mod1_target", Pitch}, {"mod1_rate", tModRate(5.5)}, {"mod1_amount", tBipolar(0.06)}, {"reverb_mix", 0.3}, {"output", tOutput(-3.2)}}},
        {"POLY PAD", "Chœur glacé", "Les accords chantés par un chœur, lents à venir, longs à partir.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Choir}, {"position", 0.5}, {"voices", voices(4)}, {"detune", tDetune(15)}, {"width", 0.9}, {"attack", tAttack(0.3)}, {"decay", tDecay(1.5)}, {"sustain", 0.9}, {"note_release", tDecay(1.2)}, {"dynamics", 0.5}, {"reverb_mix", 0.5}, {"reverb_size", 0.8}, {"output", tOutput(-1.7)}}},
        {"POLY PLUCK", "Pluck synthwave", "Dent de scie pincée, le filtre qui se ferme, écho en ping-pong.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.7}, {"voices", voices(3)}, {"detune", tDetune(12)}, {"attack", tAttack(0.002)}, {"decay", tDecay(0.3)}, {"sustain", 0.1}, {"note_release", tDecay(0.25)}, {"dynamics", 0.8}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(1500)}, {"filter_res", 0.4}, {"filter_env", tBipolar(0.5)}, {"delay_mix", 0.25}, {"delay_sync", 1}, {"delay_div", D8d}, {"reverb_mix", 0.2}, {"output", tOutput(12)}}},
        {"POLY PAD", "Nappe sombre", "Une octave plus bas, dents de scie filtrées : les accords dans l’ombre.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.62}, {"voices", voices(4)}, {"detune", tDetune(15)}, {"transpose", tSemitones(-12)}, {"attack", tAttack(0.2)}, {"decay", tDecay(1.5)}, {"sustain", 0.9}, {"note_release", tDecay(1.2)}, {"dynamics", 0.5}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(900)}, {"filter_res", 0.3}, {"reverb_mix", 0.35}, {"output", tOutput(3.4)}}},
        {"POLY BASS", "Basse profonde", "Une octave plus bas, ronde et filtrée : jouer peu de notes à la main gauche.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.5}, {"voices", voices(1)}, {"transpose", tSemitones(-12)}, {"attack", tAttack(0.005)}, {"decay", tDecay(0.4)}, {"sustain", 0.7}, {"note_release", tDecay(0.15)}, {"dynamics", 0.7}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(600)}, {"filter_res", 0.25}, {"output", tOutput(7.8)}}},
        {"POLY PAD", "Brouillard", "Une table creuse, une octave plus bas, très lente, dans une longue réverbe.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Hollow}, {"position", 0.5}, {"voices", voices(3)}, {"detune", tDetune(12)}, {"transpose", tSemitones(-12)}, {"attack", tAttack(0.4)}, {"decay", tDecay(2.0)}, {"sustain", 0.9}, {"note_release", tDecay(2.0)}, {"dynamics", 0.4}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(700)}, {"reverb_mix", 0.55}, {"reverb_decay", tReverbDecay(8.0)}, {"output", tOutput(-1.5)}}},
        {"POLY KEYS", "Cloches lointaines", "Des cloches FM une octave plus haut, qui sonnent longtemps au loin.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", FM}, {"position", 0.4}, {"voices", voices(1)}, {"transpose", tSemitones(12)}, {"attack", tAttack(0.002)}, {"decay", tDecay(2.0)}, {"sustain", 0.0}, {"note_release", tDecay(1.5)}, {"dynamics", 0.8}, {"reverb_mix", 0.45}, {"reverb_size", 0.8}, {"output", tOutput(7)}}},
        {"POLY TEXTURE", "Éclats sombres", "Une table en éclats, filtre diode qui grogne, la position qui dérive.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Shards}, {"position", 0.3}, {"voices", voices(2)}, {"detune", tDetune(10)}, {"transpose", tSemitones(-12)}, {"attack", tAttack(0.1)}, {"decay", tDecay(1.0)}, {"sustain", 0.8}, {"note_release", tDecay(0.8)}, {"dynamics", 0.6}, {"filter_type", Diode}, {"filter_cutoff", tFilter(1200)}, {"filter_res", 0.5}, {"mod1_source", Triangle}, {"mod1_target", Position}, {"mod1_rate", tModRate(0.1)}, {"mod1_amount", tBipolar(0.4)}, {"reverb_mix", 0.3}, {"output", tOutput(6.6)}}},
        {"POLY KEYS", "Rhodes poussiéreux", "Un piano électrique sur une vieille bande : un peu de poussière, un écho court.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", akwf("E-Piano 2")}, {"position", 0.5}, {"voices", voices(2)}, {"detune", tDetune(5)}, {"attack", tAttack(0.003)}, {"decay", tDecay(1.6)}, {"sustain", 0.45}, {"note_release", tDecay(0.5)}, {"dynamics", 0.75}, {"breath", breathDb(-8)}, {"breath_mode", Dust}, {"breath_follow", 0.4}, {"tone", tTone(7000)}, {"delay_mix", 0.15}, {"delay_sync", 1}, {"delay_div", D8}, {"delay_feedback", 0.25}, {"output", tOutput(5.4)}}},
        {"POLY KEYS", "Célesta", "Des clochettes une octave plus haut, brèves et claires.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", FM}, {"position", 0.15}, {"voices", voices(1)}, {"transpose", tSemitones(12)}, {"attack", tAttack(0.001)}, {"decay", tDecay(0.9)}, {"sustain", 0.0}, {"note_release", tDecay(0.6)}, {"dynamics", 0.85}, {"reverb_mix", 0.3}, {"output", tOutput(9)}}},
        {"POLY KEYS", "Clavecin de verre", "Une impulsion pincée, sèche, qui ne tient pas.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Pulse}, {"position", 0.3}, {"voices", voices(2)}, {"detune", tDetune(4)}, {"attack", tAttack(0.004)}, {"decay", tDecay(0.7)}, {"sustain", 0.05}, {"note_release", tDecay(0.25)}, {"dynamics", 0.8}, {"filter_type", Sem}, {"filter_cutoff", tFilter(3000)}, {"reverb_mix", 0.15}, {"output", tOutput(11.7)}}},
        {"POLY KEYS", "Le piano, recalé", "Le timbre du piano lui-même (MORPH 100 %), chaque note sur sa touche, juste.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.3}, {"voices", voices(1)}, {"morph", 1.0}, {"attack", tAttack(0.003)}, {"decay", tDecay(1.5)}, {"sustain", 0.6}, {"note_release", tDecay(0.4)}, {"dynamics", 0.8}, {"reverb_mix", 0.15}, {"output", tOutput(3.8)}}},
        {"POLY PAD", "Nappe cassette", "Quatre dents de scie douces, le souffle d’une bande qui tourne dessous.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.55}, {"voices", voices(4)}, {"detune", tDetune(14)}, {"width", 0.9}, {"attack", tAttack(0.3)}, {"decay", tDecay(1.5)}, {"sustain", 0.85}, {"note_release", tDecay(1.2)}, {"dynamics", 0.5}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(2500)}, {"breath", breathDb(-16)}, {"breath_mode", Tape}, {"breath_follow", 0.3}, {"breath_smooth", 0.6}, {"reverb_mix", 0.35}, {"output", tOutput(7.1)}}},
        {"POLY PAD", "Aurore", "Un chœur qui prend la couleur du piano à moitié, très lent, très large.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Choir}, {"position", 0.4}, {"voices", voices(4)}, {"detune", tDetune(12)}, {"width", 1.0}, {"morph", 0.45}, {"attack", tAttack(0.6)}, {"decay", tDecay(2.0)}, {"sustain", 0.9}, {"note_release", tDecay(2.0)}, {"dynamics", 0.4}, {"reverb_mix", 0.5}, {"reverb_size", 0.85}, {"reverb_decay", tReverbDecay(6.0)}, {"output", tOutput(0)}}},
        {"POLY PAD", "Pad vinyle", "Un orgue doux sur un disque qui craque, les aigus tassés.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Organ}, {"position", 0.35}, {"voices", voices(3)}, {"detune", tDetune(8)}, {"attack", tAttack(0.15)}, {"decay", tDecay(1.5)}, {"sustain", 0.85}, {"note_release", tDecay(1.0)}, {"dynamics", 0.5}, {"breath", breathDb(-12)}, {"breath_mode", Vinyl}, {"breath_follow", 0.0}, {"breath_smooth", 0.4}, {"tone", tTone(5000)}, {"reverb_mix", 0.25}, {"output", tOutput(1.6)}}},
        {"POLY PAD", "Cordes rêvées", "Un balayage de table qui s’ouvre lentement, comme un ensemble de cordes.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Sweep}, {"position", 0.3}, {"voices", voices(4)}, {"detune", tDetune(10)}, {"spread", 0.3}, {"attack", tAttack(0.4)}, {"decay", tDecay(2.0)}, {"sustain", 0.9}, {"note_release", tDecay(1.0)}, {"dynamics", 0.5}, {"mod1_source", Triangle}, {"mod1_target", Position}, {"mod1_rate", tModRate(0.15)}, {"mod1_amount", tBipolar(0.25)}, {"reverb_mix", 0.35}, {"output", tOutput(2.2)}}},
        {"POLY PLUCK", "Harpe de verre", "Une table creuse pincée, l’écho qui la prolonge.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Hollow}, {"position", 0.25}, {"voices", voices(1)}, {"attack", tAttack(0.001)}, {"decay", tDecay(0.8)}, {"sustain", 0.0}, {"note_release", tDecay(0.5)}, {"dynamics", 0.85}, {"delay_mix", 0.22}, {"delay_sync", 1}, {"delay_div", D8d}, {"delay_feedback", 0.35}, {"reverb_mix", 0.3}, {"output", tOutput(9.4)}}},
        {"POLY PLUCK", "Marimba douce", "Un bois rond et court, attaque douce.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.05}, {"voices", voices(1)}, {"attack", tAttack(0.003)}, {"decay", tDecay(0.35)}, {"sustain", 0.0}, {"note_release", tDecay(0.2)}, {"dynamics", 0.9}, {"reverb_mix", 0.2}, {"output", tOutput(12)}}},
        {"POLY BASS", "Basse cassette", "Une octave plus bas, filtre qui grogne un peu, bande dessous.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.6}, {"voices", voices(2)}, {"detune", tDetune(6)}, {"transpose", tSemitones(-12)}, {"attack", tAttack(0.01)}, {"decay", tDecay(0.5)}, {"sustain", 0.7}, {"note_release", tDecay(0.2)}, {"dynamics", 0.7}, {"filter_type", Ladder}, {"filter_cutoff", tFilter(800)}, {"filter_res", 0.35}, {"filter_drive", 0.3}, {"breath", breathDb(-20)}, {"breath_mode", Tape}, {"output", tOutput(7.8)}}},
        {"POLY BASS", "Sub rond", "Deux octaves plus bas, un sinus et son sous-octave : à jouer à une main.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Basic}, {"position", 0.0}, {"voices", voices(1)}, {"transpose", tSemitones(-24)}, {"attack", tAttack(0.005)}, {"decay", tDecay(0.8)}, {"sustain", 0.8}, {"note_release", tDecay(0.2)}, {"dynamics", 0.6}, {"sub", tSub(-6)}, {"output", tOutput(1.9)}}},
        {"POLY TEXTURE", "Radio des accords", "Les accords captés au loin, filtrés comme un poste, sous la neige.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Pulse}, {"position", 0.4}, {"voices", voices(2)}, {"detune", tDetune(8)}, {"attack", tAttack(0.02)}, {"decay", tDecay(1.0)}, {"sustain", 0.7}, {"note_release", tDecay(0.6)}, {"dynamics", 0.6}, {"filter_type", DigitalFilter}, {"filter_mode", 1}, {"filter_cutoff", tFilter(1500)}, {"filter_res", 0.3}, {"breath", breathDb(-14)}, {"breath_mode", Radio}, {"breath_follow", 0.5}, {"breath_smooth", 0.5}, {"output", tOutput(8)}}},
        {"POLY TEXTURE", "Orgue d’église", "Deux orgues à l’octave dans une très grande nef.",
         {{"mode", 1}, {"formant", 0.0}, {"breath", 0.0}, {"table", Organ}, {"position", 0.6}, {"voices", voices(2)}, {"detune", tDetune(4)}, {"attack", tAttack(0.08)}, {"decay", tDecay(2.0)}, {"sustain", 0.95}, {"note_release", tDecay(1.5)}, {"dynamics", 0.4}, {"harm1_on", 1}, {"harm1_semi", tHarmony(12)}, {"harm1_level", 0.5}, {"reverb_mix", 0.5}, {"reverb_size", 1.0}, {"reverb_decay", tReverbDecay(8.0)}, {"output", tOutput(-1.8)}}},
        // MORPH (the input's own harmonics) and COLOR's noises.
        {"MORPH", "Ombre de l'entrée", "À mi-chemin : la table garde sa forme, l'entrée y met sa couleur et son souffle.",
         {{"table", Vowel}, {"position", 0.4}, {"formant", 0.0}, {"voices", voices(1)}, {"morph", 0.5}, {"reverb_mix", 0.15}}},
        {"MORPH", "Peau neuve", "Le timbre de l'entrée lui-même, sur la note recalée : son propre son, juste.",
         {{"table", Basic}, {"formant", 0.0}, {"voices", voices(1)}, {"morph", 1.0}, {"breath", 0.0}}},
        {"MORPH", "Aube", "Les graves viennent de l'entrée, les aigus restent en éclats de verre.",
         {{"table", Shards}, {"position", 0.35}, {"formant", 0.0}, {"voices", voices(2)}, {"detune", tDetune(8)}, {"morph", 0.55}, {"morph_mode", WipeUp},
          {"reverb_mix", 0.25}}},
        {"MORPH", "Crépuscule", "L'inverse : l'orgue en bas, la brillance de l'entrée en haut.",
         {{"table", Organ}, {"position", 0.3}, {"formant", 0.0}, {"voices", voices(2)}, {"detune", tDetune(6)}, {"morph", 0.55}, {"morph_mode", WipeDown},
          {"reverb_mix", 0.2}}},
        {"MATIÈRE", "Flûte naturelle", "Un souffle de vraie flûte : le jet qui bat avec la note, le tube qui sonne, un chiff à chaque attaque.",
         {{"table", akwf("Flute 1")}, {"position", 0.5}, {"formant", 0.3}, {"voices", voices(1)}, {"breath", breathDb(-9)}, {"breath_mode", Flute},
          {"reverb_mix", 0.2}}},
        {"MATIÈRE", "Cassette", "Le souffle d'une bande qui respire, un peu de saturation, les aigus un peu tassés.",
         {{"table", Basic}, {"position", 0.55}, {"voices", voices(2)}, {"detune", tDetune(7)}, {"breath", breathDb(-14)}, {"breath_mode", Tape},
          {"breath_follow", 0.3}, {"breath_tone", 0.4}, {"drive", 0.15}, {"tone", tTone(7000)}}},
        {"MATIÈRE", "Vinyle chaud", "Un orgue sur un disque qui craque, un lit de surface qui ne suit pas le jeu.",
         {{"table", Organ}, {"position", 0.4}, {"voices", voices(2)}, {"detune", tDetune(5)}, {"breath", breathDb(-10)}, {"breath_mode", Vinyl},
          {"breath_follow", 0.0}, {"tone", tTone(6000)}}},
        {"MATIÈRE", "Radio lointaine", "Une impulsion filtrée comme un poste, l'onde qui vient et repart sous la neige.",
         {{"table", Pulse}, {"position", 0.3}, {"voices", voices(1)}, {"breath", breathDb(-12)}, {"breath_mode", Radio}, {"breath_follow", 0.5},
          {"breath_width", 0.2}, {"filter_type", DigitalFilter}, {"filter_mode", 1}, {"filter_cutoff", tFilter(1400)}, {"filter_res", 0.35}, {"output", tOutput(4.5)}}},
        {"MATIÈRE", "Ampli qui ronfle", "Une synchro saturée et le 50 Hz d'un vieil ampli dessous.",
         {{"table", Sync}, {"position", 0.45}, {"voices", voices(1)}, {"breath", breathDb(-16)}, {"breath_mode", Hum}, {"breath_follow", 0.0},
          {"breath_width", 0.0}, {"drive", 0.4}, {"output", tOutput(-4.5)}}},
        {"MATIÈRE", "Attaques vraies", "Le synthé tient la note, mais chaque attaque est celle de l'entrée : le bec, le coup d'archet, le médiator.",
         {{"table", Hollow}, {"position", 0.3}, {"voices", voices(2)}, {"detune", tDetune(6)}, {"breath", breathDb(-7)}, {"breath_mode", InputAttacks}}},
        {"MATIÈRE", "Souffle chanté", "Le bruit de l'entrée (souffle, consonnes) sonne sur la note du synthé.",
         {{"table", Basic}, {"position", 0.6}, {"voices", voices(1)}, {"breath", breathDb(-6)}, {"breath_mode", InputReso}, {"reverb_mix", 0.2}}},
        {"MATIÈRE", "Poussière", "Un pad doux et quelques grains de poussière, en stéréo large.",
         {{"table", Choir}, {"position", 0.5}, {"voices", voices(4)}, {"detune", tDetune(12)}, {"width", 1.0}, {"breath", breathDb(-12)}, {"breath_mode", Dust},
          {"breath_follow", 0.3}, {"release", tRelease(1.2)}, {"reverb_mix", 0.3}}},
    };
    return list;
}

// Plain values (APVTS units) of every parameter for a preset.
inline std::vector<float> valuesOf(const Preset& p) {
    const auto& specs = params::all();
    std::vector<float> values;
    for (const auto& s : specs) values.push_back(s.defaultValue);
    for (const auto& [id, value] : p.values) {
        const int i = params::indexOf(id);
        if (i >= 0) values[size_t(i)] = float(value);
    }
    return values;
}

}  // namespace nodal::presets

#ifdef _MSC_VER
#pragma warning(pop)
#endif
