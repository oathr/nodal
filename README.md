# NODAL — a performance, resynthesised through a wavetable

A VST3 effect that turns a played or sung line (voice, flute, violin, guitar, sax…) into a
synthesiser that follows it: the same notes, the same dynamics, the same vowels — played by
a wavetable you choose. A MIX control sets how much of the transformation you hear.

It is an effect, not an instrument: no MIDI, the performance is the controller.

**0.4** adds **POLY**: chords. A big **MONO / POLY** switch at the top. MONO is the line of
0.3 (voice, flute, a solo: every bend followed). POLY is for a piano, a guitar, a harp:
every key heard becomes its own note, on its key, with the NOTES envelope — nothing bends,
nothing jumps between the notes of a chord. A cheap piano becomes a sine piano, a pad, a
pluck, a dark drone: 16 POLY presets.

**0.3** adds what makes a played line sound like a synth part rather than a shadow of the
input: **NOTES** (each attack starts a note with its own envelope, only once its pitch is
known), **HARMONY** (three more voices, in key), **INPUT** gain and **COMPRESS**, **DELAY**
and **REVERB**, two **MOD** slots, and a **PITCH ROLL**. The interface keeps its three
columns; the right one has tabs: SYNTH / NOTES / FX / MOD.

![The NODAL 0.3 interface: the plate in SAND mode, the NOTES tab, the pitch roll with two harmonies in A minor](docs/screenshot-v0.3.0.png)

## How it works

Every 5.3 ms (one *hop*; 1.3 to 10.7 ms with QUALITY) the input is analysed and drives up to
eight wavetable voices. The heaviest loops (the POLY network's convolutions, gathers and
recurrent cells, the FFTs) run in AVX2 / FMA where the processor has it (checked at load, the
plain code otherwise): POLY's tracking 10.0 → 5.6 % of a core, the same output to the bit.

| Stage | What it does | Measured |
|---|---|---|
| **Pitch** | YIN, with its difference function computed by FFT (O(N log N)); a median of three frames removes octave slips; above 1.5 kHz the pitch is refined on the fundamental's spectral peak | G1..G7: mean error ≤ 2 cents at 44.1 / 48 / 96 kHz, no octave error |
| **Envelope** | 128-point spectral envelope (20 Hz – 20 kHz) following the harmonic peaks; its broad tilt is removed, so formants can be imprinted without darkening the table | |
| **Level** | Sample-by-sample envelope follower (1 ms attack, RELEASE), turned into an RMS by the input's own crest factor | wet within 0.9 dB of the input, -30 to -6 dBFS, 1 to 8 voices |
| **Voices** | Each voice rebuilds its single cycle once per hop from the table's harmonic spectra: only harmonics under 0.45 × the sample rate (band-limited by construction), shaped by the input's formants (FORMANT), normalised to RMS 1, crossfaded over the hop | off-harmonic energy ≤ -49 dB from C4 to G7 (saw, sync ×8, 3-step digital) |
| **Filter** | One stereo filter on the synth, nine models, zero-delay feedback (stable up to Nyquist), saturating where the circuit does: LADDER (Moog, 24 dB), DIODE (TB-303), MS-20 (Korg 35, screaming resonance), SEM (Oberheim, 12 dB state-variable), OTA (CEM 3320 / Prophet-5), DIGITAL (clean), FORMANT (three band-passes on a vowel, A → U along the cutoff), COMB (+ / −), PHASER (four all-passes). LP / BP / HP / NOTCH where the model has them. KEY: the cutoff follows the synth's note; ENV: the playing's level opens or closes it (up to 5 octaves) | every model and mode stays finite and under +6 dB on white noise at full resonance and drive with the cutoff swept 20 Hz → 20 kHz (a soft limit at the output); LP at 1 kHz: −37 dB at 8 kHz for the 12 dB models, −72 to −74 dB for the 24 dB ones; 0.04 – 0.37 % of a core per channel |
| **Color** | The noise (BREATH, after the FILTER, lowered by as much as the filter lowers the synth), fifteen kinds. FLUTE: a real flute's breath, made sample by sample: the jet's noise (250 Hz – 4 kHz) pulsing with each period of the synth's note, ringing in the bore (a comb on the note), slow turbulence, a chiff at each attack. AIR, WHISPER: spectral hiss, the input's vowels. Analog: WHITE, PINK (Kellet's filter), BROWN, TAPE (hiss lifted at 5 kHz, its level breathing), VINYL (surface, rumble, crackles in a power law, pops), HUM (50 Hz and its odd harmonics), RADIO (400 Hz – 3 kHz static, fading, bursts, a whistle), DUST (sparse ticks). The input's own: INPUT (what is not its note: a comb on its own period, both sides of the sample in ALIGNED, takes the note out and leaves breath, bow, consonants), INPUT ATTACKS (the input itself, its attacks only), INPUT AIR (its noise above 3 kHz), INPUT RESO (its noise ringing on the synth's note). TILT (±12 dB about 1.5 kHz), FOLLOW (the playing's level, or a steady bed while the input plays), SMOOTH (fades the noise in and out over up to 400 ms and rounds its peaks off), STEREO (one point to two independent channels) | A touch, not a layer: BREATH in dB (40 dB of travel, even all along, about 10 dB under the synth at its top); off by default, PINK when on. SMOOTH 0 / 50 / 100 %: VINYL crest 32.9 / 19.3 / 14.0 dB, biggest 10 ms rise 21.9 / 14.4 / 11.0 dB; RADIO crest 21.3 → 15.2 dB; PINK 16.5 → 8.9 dB. Centroid on an A4 voice: FLUTE 3.0 kHz (29 % on the harmonics), AIR 3.7, WHISPER 1.3, PINK 2.2, TAPE 7.7, VINYL 0.9, RADIO 2.7 kHz. The 29 presets with breath at -34 to -18 dB. 0.45 % of a core |
| **Morph** | The input's own harmonics (up to 128, measured at each analysis on the spectrum's peaks) replace the table's, harmonic by harmonic in dB, both brought to the same power first (no dip half-way, as an audio crossfade would make); the oscillator's phases are kept (no phase is interpolated: Laroche & Dolson). The input's noise (the residual above) comes in with them, through the unpitched parts too: at 100 % the input's own timbre, breath and consonants on the synth's pitch (SMS: Serra; spectral morphing: Slaney et al. 1996, Caetano & Rodet 2013). SMOOTH, LOWS (the low harmonics first), HIGHS. POLY: each note takes the harmonics of its own key, read on the input's spectrum at that key's pitch (no residual: the chord's other notes would be in it). SAMPLE: the file hands over to its spectral twin (the SPECTRAL frame where it reads), which morphs | Third-octave spectrum against the input, table SHARDS: trumpet 8.3 dB per band at 0 %, 3.5 at 50 %, 1.3 at 100 %; shofar 4.2 → 1.9 → 0.1. Level steady along the way (-13.4 dB RMS at 0, 25, 50, 75 and 100 %). POLY on a piano: 34.1 dB per band from it at 0 %, 2.8 at 100 %, level within 0.4 dB. SAMPLE: level within 1 dB from 0 to 100 %. No measurable cost |
| **Quality** | The analysis rate: ECO 10.7 ms, STANDARD 5.3 ms, HIGH 2.7 ms (and every voiced pitch refined on its first eight harmonics), ULTRA 1.3 ms; the timings in milliseconds stay the same in every mode | A vibrato of 7 Hz ±0.8 st followed within 0.12 / 0.052 / 0.031 / 0.024 st, 53 / 43 / 27 / 25 ms behind; preset 0 on a voice 1.5 / 2.2 / 3.5 / 6.1 % of a core |

**POLY (0.4).** The notes come from a small neural network: the S model of
[JIT-MPE](https://github.com/Frieve-A/jit-mpe) (Yoshiyuki Kobayashi, MIT license: code and
weights), a causal multi-pitch estimator trained on guitar, piano, strings and voices, ported to
C++ in dsp/include/nodal/mpe.h (86 000 weights, embedded in the plugin). Every 20 ms: two
spectra (48 and 16 ms windows, sharp at the end), 300 bands of a third of a semitone, eight
convolution layers, the harmonics of each key gathered, the intervals between keys (octave,
fifth...), then one small recurrent cell per key, which says if the key sounds, on the 88 keys
of a piano (A0 – C8). Its windows are in milliseconds: any sample rate, no resampling. The
frame's computation is spread over 13 steps of 0.5 ms, so no audio block carries it whole.
Over it, dsp/include/nodal/poly.h makes notes as a pressure: a key starts when the network
hears it and the key itself is above GATE, its level follows the key's own band (a piano note
fades as it does), it ends when the network stops hearing it or 20 dB under its peak (the
pedal's ringing goes), and strikes again when the network sees a new onset. SENSITIVITY
moves the network's threshold (50 %: as calibrated). Ten notes at once, six voices each;
QUANTIZE drops the keys outside the scale, TRANSPOSE / RANGE / HARMONY apply to every note.
Latency in ALIGNED: 45 ms, the average delay from a key struck to its note.

Measured against the reference: in the video the same piano take is played, then played
through the model plugin (the same notes, 17.26 s later, chroma correlation 0.95). Rendered
through NODAL (sine, no reverb) and compared to the model's output by pitch class every 20 ms:

| | F1 | notes the model does not play (energy) | chroma correlation |
|---|---|---|---|
| the piano itself (the ceiling) | 86 % | 7.3 % | 0.95 |
| 0.4 first tracker (spectral peaks) | 53 % | 10.5 % | 0.61 |
| 0.4 network (LIVE) | 80 % | 5.2 % | 0.88 |
| 0.4 network (ALIGNED) | 84 % | 4.8 % | 0.93 |

A C–E–G chord: 3 / 3. The network costs about 10 % of a core (1.9 ms a frame), the POLY
presets with it about 13 % at 48 kHz on an idle machine. MONO is untouched: the 72
presets of 0.3 render bit for bit the same.

**Attacks (0.3).** At an attack (60 ms apart at least) the pitch's median (STEADY) starts again: what came before says nothing
about the new note. In NOTES the note waits until its pitch is known (a new pitch, or half
an analysis window for a repeated note), and the note it interrupts is damped (a string
plucked again) without taking the new attack's loudness. Measured (`--analyse`, plucked
notes with leaps of 5 – 12 semitones, ALIGNED): time on a wrong pitch after an attack
53 ms on average in 0.2, 25 ms in FOLLOW, 15 ms in NOTES; the share of the attacks' energy
on a wrong pitch 38.5 % → 10.3 % → 6.0 %. FOLLOW is otherwise unchanged: with the restart
off, the 60 presets of 0.2 render the same (difference under −130 dB).

An attack is the signal against itself (0.4): its 5 ms power 4 dB over its lowest of 8 – 30 ms
before, and its peaks 1.3 × their own 40 ms average. Until 0.4 the peaks were set against the
average of the signal: a voice with sharp glottal pulses (peaks far over its mean) was an
attack every 60 ms, and NOTES started a note each time. Notes started on the sung test phrase
(11 notes): 165 → 16; repeated piano notes: 38 → 3 for 2; attacks found in a piano
melody: 26 of 38 with none false (before: 146 triggers, 108 false). Wrong pitch after an
attack: 14.8 → 15.4 ms in NOTES, FOLLOW unchanged.

**No clicks at note starts (0.4).** Counted on every preset forced to a sine (no filter, drive, FX,
spread): a jump of the second difference 8 × over its surroundings and within 40 dB of the signal.
Four causes, all fixed: a note's velocity rose in steps from one hop to the next (POLY and NOTES;
DYNAMICS at 100 % hid it), so it now ramps across the hop; the note an attack interrupts dropped
straight to the input's level, now it keeps its own and is damped in 8 ms; the attack's first ms was
a corner, now an S curve from where the envelope is; and a POLY note taken over by another cut to 0,
now it goes on from where it was. Every gain also passes a 2 ms smoother. Clicks counted on the
video's piano / the sung phrase: 1 134 → 291 / 725 → 122, what is left being MOD sweeping a table's
position (Écho cosmique, Glitch aléatoire, Éclats sombres) and pitch steps with GLIDE at 0; the
NOTES and POLY presets: none or one. Wrong pitch after an attack in NOTES: 15.4 → 19.5 ms (the
interrupted note fades instead of being cut).

**BEND: notes, as on an MPE controller (0.4).** MONO no longer plays the tracker's line as it is.
Each note has a centre (the mean of its first 40 ms, then drifting over 300 ms) and the playing
only bends it, within ±1.5 semitones, smoothed over 12 ms. BEND sets how much: 100 % every bend
and vibrato, 0 % the note dead steady. A step (3 frames that agree, 0.7 st away in FOLLOW) is a
new note at once; NOTES takes its notes from the attacks, and from a step only in a note's first
40 ms (its start was read on a harmonic) or out of the bend's reach (a slurred note). With BEND
at 100 % the output is as close to the playing as before (mean error on the sung phrase
0.115 → 0.109 st, jitter 0.058 → 0.051 st per 10 ms; guitar, shofar, trumpet: within 0.005 st
of before). Lower, the notes settle: Pluck en notes at 15 %, 0.131 → 0.026 st and a jitter of
0.010. 27 presets play below 100 % (plucks, basses, keys, harmonies, percussive textures).

**Harmony (0.3).** Up to three more voices at ±24 semitones from the played note, each with
its level and pan. With QUANTIZE on they land in the scale: an interval out of it goes to
the nearer degree, between two towards the played note (a "+4" is a minor third in minor,
a major third in major). Measured on an A3: +4 → C4 in A minor, C#4 in A major. Played note
and harmonies × UNISON share 16 voices (8 per note at most).

**Input (0.3).** INPUT GAIN (−12 to +24 dB) sets what the tracker and the synth hear; the
meter shows the sweet spot (−24 to −6 dBFS). COMPRESS pulls the followed level towards
−18 dBFS (below −40 dBFS the pull fades out: noise is not brought up). An A3 at −36 and
−6 dBFS (30 dB apart) comes out 17.3 dB apart at 2:1, 10.9 dB at 4:1, 7.1 dB at 10:1.

**FX (0.3).** DELAY: 10 ms – 2 s or synced to the host's tempo (1/32 to 1/1, triplets and
dotted), feedback through a soft clip and a low-pass (TONE), ping-pong. REVERB: an
eight-line feedback delay network with four diffusers, SIZE, DECAY (0.3 – 20 s), DAMP,
PRE-DELAY. Both are sends on the synth (the dry input is untouched) and cost nothing at 0.
Measured: repeats exactly at the set time (100 ms, 375 ms, 1.5 s); RT60 0.99 s / 2.91 s /
7.58 s for 1 / 3 / 8 s.

**Mod (0.3).** Two slots. Sources: SINE, TRIANGLE, SAW, SQUARE, RANDOM (0.02 – 20 Hz), NOTE
ENV, LEVEL, BRIGHTNESS. Targets: PITCH (±2 st), POSITION, CUTOFF (±4 oct), RESONANCE, FORMANT
(±12 st), LEVEL, DRIVE, BREATH, DETUNE (±50 ct).

**Latency.** ALIGNED (default) delays the dry and the envelope by half an analysis window
(1024 samples at 48 kHz, 21 ms), reported to the host: the synth lands on the notes and the
DAW compensates. LIVE adds nothing, for playing through it (the synth then lags ~25 ms).
The switch is not automatable: every latency change restarts the plugin in the host
(automated, it stalled the audio for milliseconds in the host test).

**CPU** (host test, one core of an i7-12700KF): 1.5 – 4 % on average at 44.1 / 48 kHz,
3 – 5 % at 96 kHz. Worst single block: 9 – 21 % of its budget at 48 kHz / 64 samples, 37 –
56 % at 96 kHz / 64 – 128 samples (the block where a hop's analysis lands; it varies with the
machine's load). Everything on at once (NOTES with two notes overlapping, 16 voices each,
three harmonies, filter, two mods, delay, reverb): 3.4 % at 48 kHz, 5.7 % at 96 kHz
(`--analyse`, best of five).

**Steady.** A quick round trip of the pitch (an octave or a fifth for a few tens of ms, at a
note's start or in its middle) is not followed: the synth stays on the median of the pitches
over the last 2 × STEADY; a pitch within 2.5 semitones of it (vibrato, a step, a third) passes
at once. A real leap becomes the median after STEADY and is followed from then on. Measured
(`--analyse`, five round trips of 10 – 45 ms): 3 reach the synth with STEADY off, 1 at 40 ms
(the default; the 45 ms one), none at 80 ms; real leaps arrive 37 ms (40 ms) or 79 ms
(80 ms) later.

**Range.** RANGE keeps the synth between two notes (at least an octave apart) by moving
each note by whole octaves. The octave holds while the note stays within a semitone of the
range, so a note on an edge does not flip back and forth; when it must change, the octave
nearest the last note wins. With one octave, an octave slip of the tracker never reaches the
synth. 1 / 2 / 3 OCT place the range on the KEY note, around the median of the notes played
over the last 4 s (one wrong octave does not move it). On a line over four octaves with
leaps (`--analyse`): 0 notes outside the range, 17 leaps of 9+ semitones with the range off,
5 with one octave.

**Monophonic.** The tracker follows one note at a time: chords confuse it (it finds a
common root or jumps). For a chordal guitar, FIXED pitch mode keeps a drone that follows the
playing's dynamics and brightness.

## Controls

| Section | Controls |
|---|---|
| **MONO / POLY** | at the top: one line (voice, solo) or chords (piano, guitar). In POLY the controls of the line (TRACK / FIXED, GLIDE, FIXED NOTE, STEADY, VOICED ONLY, SENSITIVITY, FOLLOW / NOTES, LEGATO, RELEASE) are hidden |
| **SOURCE** | INPUT GAIN (with the sweet spot on the meter), COMPRESS; the pitch roll (the played note and the harmonies over the last 5 s, the input's own pitch dotted) |
| **PITCH** | TRACK / FIXED, LIVE / PURE (MONO; PURE: each note on its semitone or on the scale's degree, no vibrato, no bend, no drift: 0.110 → 0.011 st from the note on a sung phrase), TRANSPOSE (±24 st), FINE, GLIDE, QUANTIZE (Off, Chromatic and the 35 scales of Ableton Live's list, from Major to Messiaen 7) and KEY, TUNE (how hard QUANTIZE pulls), BEND (MONO: how much the playing bends each note around its centre), FIXED NOTE, RANGE |
| **NOTES** (tab) | FOLLOW / NOTES, LEGATO, ATTACK, DECAY, SUSTAIN, RELEASE, DYNAMICS (each note at its attack's level, or the playing's level throughout) |
| **HARMONY** (tab NOTES) | H1 – H3: on, INTERVAL (±24 st), LEVEL, PAN |
| **DELAY** (tab FX) | MIX, TIME or SYNC + DIVISION, FEEDBACK, TONE, PING-PONG |
| **REVERB** (tab FX) | MIX, SIZE, DECAY, DAMP, PRE-DELAY |
| **MOD** (tab) | two slots: SOURCE, TARGET, RATE or SYNC + DIVISION (1/32 to eight bars, on the host's grid while it plays), AMOUNT, the shape drawn with the value now. Nineteen targets: pitch, position, cutoff, resonance, formant shift, level, drive, breath, detune, WT spread, width, imprint (FORMANT), sub, tone, pan, mix, delay mix, delay feedback, reverb mix. The control a MOD moves shows its whole swing on its bar and where the MOD has it now |
| **PRESETS** | ◀ ▶ and the menu; **LOCK** keeps what a preset, INIT or the dice would change: MIX, OUTPUT, LATENCY, MONO / POLY, TRANSPOSE, FINE, RANGE, QUANTIZE + KEY, TUNE, INPUT GAIN, COMPRESS, GATE. Any single control too: the padlock in its corner (on hover), Alt + right-click, or L over it, or its right-click menu. Kept with the session, and the default of new instances |
| **RANDOM** (the dice, top right) | a new sound: table, position, formant, transpose (an octave or not), unison, filter, colour, envelope, harmony, the two MODs, delay and reverb, each in a range where it stays musical. The playing settings (gate, sensitivity, steady, latency, mode) and the locked controls stay. The two rolls before are kept: ◂ #002 under the name brings one back (locked controls still stay) |
| **TABLE** | 52 factory tables or your own; drag the drawing up / down (or the wheel over it) to move through the frames; POSITION, TRACK (the input's brightness moves the position), FORMANT (imprint of the input's formants), FORMANT SHIFT |
| **SOURCE** (TABLE card) | TABLE, SPECTRAL or SAMPLE, with a sound file (FILE / FOLDER / arrows, 30 s at most, saved in the session). Its note is found on load (YIN, median of its periodic frames; C4 when it has none), in about 0.2 s for 10 s. SPECTRAL turns it into a wavetable along its time (up to 256 frames: the energy around each harmonic of the local pitch, the phases of its loudest moment): the sample's timbre at any pitch, perfectly steady, travelled at SCAN (100 % = its own speed), back and forth in the loop; drawn as a Fourier view (time across, harmonics up on a log scale) with START, END, A / B and each voice's place. The input's formants no longer apply to SPECTRAL or SAMPLE: the file's own timbre (its third-octave spectrum 15.2 → 11.6 dB per band from the trumpet's, 4.0 → 2.6 from the shofar's); MORPH brings the input's in. SAMPLE replays the file from its own note to each voice's (octave mip-maps: no aliasing up to four octaves up), looped just after its loudest moment (crossfaded, a whole number of periods). START, END (LOOP off), LOOP A / B (set from the file on load, kept by a preset), X-FADE (the loop's crossfade, of half the loop or 0.5 s at most), FADE IN (from each note's start) and FADE OUT (before END), SCAN (SPECTRAL), LOOP; drag their lines on the drawing sideways, or the drawing up / down for START; ZOOM (+ / − / FIT, Ctrl + wheel at the pointer, Alt + wheel or the strip below to move along, up to 64 ×, 8 000 peaks). Every note (MONO NOTES, POLY) starts it again; in FOLLOW, an attack. Measured on a trumpet, a shofar, a guitar and saws: in tune within 0.35 st on a sung phrase, in both modes |
| **UNISON** | VOICES 1 – 8, DETUNE, WT SPREAD (each voice at another position), WIDTH |
| **FILTER** | TYPE (OFF and the nine models), LP / BP / HP / NOTCH, CUTOFF (20 Hz – 20 kHz), RESONANCE, DRIVE, KEY TRACK, ENVELOPE, and its response drawn live (the cutoff where KEY and ENV have moved it) |
| **DETECT** (POLY) | GATE (the quietest note that can start), SENSITIVITY (how readily the network counts a key as played; 50 % as calibrated) |
| **DYNAMICS** (MONO) | RELEASE (time to fall 30 dB, 50 ms – 4 s), GATE, VOICED ONLY (mutes the synth on unpitched sounds), SENSITIVITY (pitch detection threshold), STEADY (0 – 120 ms: round trips shorter than this are ignored) |
| **COLOR** | NOISE (fifteen kinds, above), BREATH, TILT, FOLLOW, SMOOTH, STEREO, SUB (sine an octave down), TONE (low-pass), DRIVE |
| **MORPH** (TABLE card) | MORPH (from the table to the input's own harmonics; MONO, POLY, every source), SMOOTH / LOWS / HIGHS |
| **OUTPUT** | ALIGNED / LIVE, FREEZE, QUALITY (ECO / STD / HIGH / ULTRA: the analysis rate, and the CPU), OUTPUT, MIX |

Presets: BASE, VOIX, SOUFFLE, CORDES, GUITARE, LEAD, PAD, TEXTURE, FX, since 0.3 NOTES,
HARMONIE, ESPACE, and since 0.4 thirty POLY presets in KEYS, PAD, PLUCK, LEAD, BASS and TEXTURE
(sine piano, dusty Rhodes, celesta, the piano's own timbre re-tuned, tape pad, vinyl pad, glass harp,
deep bass, a radio's chords, a church organ…), level-matched on a real piano (−22 dB RMS), then
four MORPH presets and eight MATIÈRE ones (a natural flute, tape, vinyl, a far radio, a humming
amp, the input's own attacks, its breath singing the note, dust): 114 in all. The menu shows them
in two columns, MONO and POLY. The noises that sound best (PINK, TAPE, DUST, WHITE) replaced FLUTE,
AIR and WHISPER in the older presets (FLUTE stays in "Flûte naturelle"), and the dice draws them most.
The sixty of 0.2 sound as before (the new controls are neutral in them).

Gestures (those of STASIS, and more):

| Gesture | Effect |
|---|---|
| Drag (left / right or up / down) | moves the control; a click on a bar jumps there |
| Shift or Ctrl while dragging, scrolling or stepping | 10× finer, can be pressed mid-drag without a jump |
| Mouse wheel | 1 % a notch; on a menu or a switch, the next choice |
| ↑ ↓ over a control (or focused) | 1 % a step, 0.1 % with Shift / Ctrl; Home / End: min / max; Delete: default |
| Double-click | back to the default |
| Double-click the value (or Enter) | type it: "70", "-12", "2 s", "350 ms", "4.5k", "C3", "off" |
| Right-click | default, type a value, minimum, maximum; the choices of a menu |
| Open menu | ↑ ↓ Enter Escape, and letters to jump ("hi" → Hirajoshi) |
| ← → | previous / next wavetable |
| RANGE | drag a handle, drag the band to move it, drag on the keys (when FULL) to draw a range, click outside to bring the nearest handle; wheel / ↑ ↓: the whole range by a semitone; type "C2 C5", "2 oct", "full"; double-click: FULL |
| Plate | double-click: whole monitor (Escape leaves); mode: ◀ ▶ at the top, the wheel, 1 – 9 and 0, ← → in full screen; colour: ◀ ▶ at the bottom, Shift + wheel, ↑ ↓ |

The line at the bottom of the window says what the hovered control does.

### Your wavetables

**FILE** loads one file; **FOLDER** picks a folder. Every `.wav`, `.aif` and `.flac` in it
**and its subfolders** is then one arrow away: ◀ ▶ (or ← → on the keyboard) step through them
in order, the name opens the list grouped by subfolder. The folder is remembered.

Serum-style tables (2048-sample frames, `clm` chunk) are read as such; a file whose length is
a multiple of 2048 is cut in 2048-sample frames; a short file is one single cycle. Up to 256
frames. The table is saved inside the session (16-bit), so a project opens anywhere even
without the file.

## The interface

Black with film grain (like STASIS), pastel section blocks. In the centre, in black and white,
a Chladni plate: 65 536 grains of sand on a square plate, kicked where the plate moves and
sliding towards where it does not, gathering on the nodal lines. The synth's pitch chooses the
modes (higher notes, denser figures), its first harmonics weigh them, the table position flips
the figure's symmetry, the output level shakes the plate. WebGL2, simulated on the GPU.

Ten visual modes, all drawn from the same vibrating field: SAND (the square plate), DISC (a
round plate: Bessel modes, circles and spokes), SILK (the grains flow along the level lines
and leave trails), CONTOUR (the field as level lines), MOIRE (two ring gratings bent by the
field in opposite directions), ECHO (the nodal lines fed back into themselves, zooming out),
MEMBRANE (the field as a lit surface swinging up and down), RIDGES (54 stacked lines lifted
by the field, the nearer hiding the farther), MESH (a grid pushed along the field's slope),
HALFTONE (a print screen whose dots grow where the plate moves).

Twenty colour skins, chosen apart from the mode: every mode draws in grey, a last pass maps
the grey through the skin. MONO (black and white, the default), eleven other duotones (BONE, MINT,
LILAC, PEACH, BUTTER, SKY, ROSE, BLUEPRINT, PAPER, PHOSPHOR, AMBER) and eight four-colour
gradients (AURORA, SUNSET, PASTEL, EMBER, GLACIER, ORCHID, THERMAL, OPAL). Mode and skin are
remembered.

Double-click the plate: in the plugin it opens alone in a borderless window over the whole
monitor the plugin is on (its own web view, fed the same live state; the plate in the
plugin window rests meanwhile); Escape or a double-click closes it. In a browser, the page
goes full screen.

`design/ui.html` also opens in a browser (`node dev/serve.js`, then http://localhost:8771/),
with a simulated sung phrase.

## Build

Windows: Visual Studio 2022 (C++ desktop workload), CMake ≥ 3.22, the WebView2 SDK:

```
nuget install Microsoft.Web.WebView2 -OutputDirectory C:\webview2
cmake -S . -B build -A x64 -DNODAL_BUILD_RENDER=OFF -DJUCE_WEBVIEW2_PACKAGE_LOCATION=C:\webview2
cmake --build build --config Release --target Nodal_VST3 nodal_hosttest
build\plugin\nodal_hosttest_artefacts\Release\nodal_hosttest.exe build\plugin\Nodal_artefacts\Release\VST3\NODAL.vst3
```

Install: copy `NODAL.vst3` into `C:\Program Files\Common Files\VST3\`.

Measurements and offline renders (no JUCE needed):

```
cmake -S . -B build-render -A x64 -DNODAL_BUILD_PLUGIN=OFF
cmake --build build-render --config Release
build-render\Release\nodal_render.exe --analyse
build-render\Release\nodal_render.exe --all input.wav renders\
```

## Layout

| Path | |
|---|---|
| `dsp/include/nodal/` | The DSP, C++20, header-only, no dependency: `fft` (radix-2 real FFT), `analyzer` (YIN, envelope, history), `wavetable` (spectra, factory tables, file loading), `filter` (the nine models), `fx` (delay, reverb, ADSR), `engine` |
| `plugin/Source/Params.h` | Every parameter, its unit and label (copied in `design/ui.html`) |
| `plugin/Source/Presets.h` | 72 factory presets |
| `plugin/Source/Plugin*.cpp` | JUCE 8 processor (folder browsing, state) and WebView editor |
| `plugin/HostTest/` | `nodal_hosttest`: loads the VST3 like a DAW and stresses it |
| `tools/render/` | `nodal_render`: measurements and renders |

## Factory tables

52 tables. The first twelve are drawn by NODAL itself (BASIC, PULSE, SWEEP, VOWEL, HOLLOW, FM,
SYNC, FOLD, DIGITAL, ORGAN, SHARDS, CHOIR). The other forty come from the **Adventure Kid
Waveforms** by Kristoffer Ekstrand (CC0 1.0, public domain,
https://github.com/KristofferKarlAxelEkstrand/AKWF-FREE): 80 single cycles recorded from
instruments and synths, two per table, POSITION blending from one to the other. STRINGS
(violin, cello, string box), WOODWINDS (clarinet, oboe, flute, alto sax), GUITARS (acoustic,
electric), KEYS (piano, electric piano, clavinet, organ), BASS & VOICE (double bass, electric
bass, voices, theremin), CREATIVE (FM, overtones, granular, distorted, bit-reduced, video game,
pluck, harmonics). The cycles are in `resources/akwf`, their harmonics are computed by
`dev/akwf-tables.js` into `dsp/include/nodal/akwf.h`: nothing is computed at load time (the
52 tables build in 60 ms). In older sessions "User" stays at its place in the TABLE menu.

## License

GPLv3 (JUCE is used under the AGPLv3 / GPLv3 terms).

The POLY note network is JIT-MPE by Yoshiyuki Kobayashi (MIT): its weights are in
`resources/jitmpe` with their license.
