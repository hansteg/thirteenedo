# Thirteen: specification

## What it is

A latching drone machine in 13EDO. Each of the 27 keys is one step of 13 equal divisions of the octave, C4 = 261.63
Hz on the middle key; tapping a key latches its drone, tapping it again releases it. 27 voices (every key at
once), each two twin
oscillators a few tenths of a hertz apart, so every drone beats slowly. One wave mix (sine, triangle, sawtooth,
square) for all voices, a shared low-pass, a plate reverb, long fades.

## Controls

| Control | Function |
| --- | --- |
| Key k (0 = leftmost .. 26) | Toggle the drone on step `k − 13 + 13 × OCT` (step 0 = C4). Latched: fades in, stays. Again: fades out |
| KNOB 1..4 | Mix: sine, triangle, sawtooth, square, 0..100 %, 2 % a detent. Gains above 100 % in sum are scaled to 100 %. On the FX page: the reverb (below) |
| FX | Toggles the FX page (FX LED lit): KNOB 1 REVERB level 0..100 %, KNOB 2 DECAY 0..100, KNOB 3 TONE 0..100 (dark .. bright), KNOB 4 PRE-delay 0..250 ms (5 ms a detent). FX again: the wave mix |
| SELECT | Fade time (attack = release): 0.10, 0.20, 0.30, 0.50, 0.75, 1, 1.5, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30, 40, 50, 60 s |
| ALGORITHM | Beat: OFF, 0.01..0.10 Hz in 0.01 steps, then 0.12..0.20 (0.02), 0.25..0.50 (0.05), 0.6..1.0 (0.1), 1.2..2.0 (0.2), 2.5..4.0 Hz (0.5): `RATE_CHZ` |
| PRESETS | Low-pass cutoff: 40 Hz × 500^(i / 100), i = 0..99; i = 100: OPEN (bypassed). Used while the LFO is OFF |
| LFO | Toggles the LFO page (LFO LED lit; also while the LFO runs): KNOB 1 RATE (OFF and BEAT's rates), KNOB 2 LOW and KNOB 3 HIGH (the sweep's ends on PRESETS' scale, 1 a detent; LOW above HIGH: downwards), KNOB 4 SHAPE (SINE, TRIANGLE, RANDOM). LFO again: the wave mix |
| OCT− / OCT+ | −2..+2 13EDO octaves for new drones; their LEDs show a shift |
| HOME | All drones off (fade out), and the player stopped; its LED is lit while any drone is latched |
| SAVE | Tap: save the settings. Hold 0.5 s: the defaults (not saved) |
| MASTER | Output level |
| ENV | Toggles the waves' LFO page: KNOB 1..4 the LFO rate of SINE, TRI, SAW, SQUARE (OFF and BEAT's rates; the LFOs are sines). LED lit on the page and while any runs |
| PLAY | Starts / stops the random player; LED lit while it runs |
| EDIT | The player's pages, in turn: page 1 (KNOB 1 EVERY: 1, 2, 3, 5, 8, 10, 15, 20, 30, 45 s, 1, 1.5, 2, 3, 4, 5 min; KNOB 2 LENGTH: 2, 3, 5, 8, 10, 15, 20, 30, 45 s, 1, 1.5, 2, 3, 4, 5, 7.5, 10 min; KNOB 3 MAX: 1..27 notes; KNOB 4 INTERVAL: ALL, 2..13 steps, shown in steps and cents), page 2 (KNOB 1 LOW, KNOB 2 HIGH: -39..+39 13EDO steps around C4, 1 a detent, shown with their frequencies; KNOB 3 FROM: LOW-HIGH or THE KEYS; KNOB 4 KEYS AT: FOLLOW, OCT -2..+2), then the wave mix. Turning LOW or HIGH, or opening page 2, flashes both their keys once, 0.3 s (FROM LOW-HIGH only, keys on view at the current OCT); a bound off the keys puts "LOW: ON THE KEYS AT OCT -2" (the nearest OCT that shows it) in the status strip. FROM THE KEYS greys LOW and HIGH, FROM LOW-HIGH greys KEYS AT. LED lit on both pages |
| ARP | Toggles the pulse's page: KNOB 1 SPEED (OFF, every 0.5, 0.75, 1, 1.5, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 30, 45, 60 s), KNOB 2 LENGTH (10..100 %, 5 a detent), KNOB 3 FADE (0.05, 0.1, 0.2, 0.3, 0.5, 0.75, 1, 1.5, 2 s), KNOB 4 NOTE (-39..+39 13EDO steps around C4: the lowest to the highest step, 32.7 .. 2093 Hz). LED lit on the page and while the pulse runs |
| SEL (B_SCL) | Toggles the WAVE page (SEL LED lit), from v1.6: KNOB 1 START, KNOB 2 END (of the chosen sound, each its own; END below START: the same part, at least 256 samples, 23 ms; 1/120 of the view a detent, at least a sample), KNOB 3 ZOOM (1, 2, 4 .. 256x: the view the sound's length / 2^ZOOM, at least 240 samples, centred on the marker turned last, kept inside the sound; not stored), KNOB 4 SOURCE (SYNTH, then the sounds by name). With SYNTH: START, END, ZOOM greyed and unused, the page shows one cycle of the wave mix (mip 0 of the table the voices read, refreshed 8 times a second) |
| With a sound (v1.6) | The main page's KNOB 1..4: SIZE (10, 20, 30, 50, 75, 100, 150, 200, 300, 400, 500, 750, 1000 ms), DENSITY (1..48), JITTER (0..100 %, 2 a detent), SPREAD (0..100 %, 5). ALGORITHM: SCAN (FROZEN, 1, 2, 3, 5, 7, 10, 15, 20, 30, 50, 75, 100, 150, 200 % of real time; BEAT kept). ENV's page: REVERSE (0..100 %, 5), DETUNE (0..100 cents, 2), KNOB 3 unused, SHAPE (SOFT, FLAT, PERC, SWELL); the ENV LED lights only on its page. The synth's settings are kept |
| GLO, SEQ, REC | Unused |
| OCT− + OCT+ held 5 s | Reserved by the platform (boot mode, recovery) |

## The screen

- **Band** (top): the name; the octave, the number of latched drones and the audio CPU load, the highest of the
  last second (`OCT +1   3/27   CPU 12%`; amber from 80 %).
- **Circle** (left): the 13 steps of the octave, step 0 at the top, clockwise. Amber: a latched drone on that step (in
  any octave); dark amber: one still fading out; hollow: none. In the middle: the last step played and its frequency.
- **Values** (right): FADE, BEAT, FILTER, with the encoder that sets each (FILTER: LFO while the LFO runs).
- **Mix** (lower): four bars, SINE, TRI, SAW, SQUARE, with their percentages; on the FX page REVERB, DECAY, TONE,
  PRE; on the LFO page RATE, LOW, HIGH, SHAPE; on the ENV page the waves' LFO rates (an amber rule above
  them). On the mix page a wave whose LFO runs shows LFO and a full dark-amber bar.
- **Status strip** (bottom): a short hint, or a message (SAVED, ALL OFF, the ninth drone taking the oldest).

## The sound

- 27 voices. A voice = three interpolating 1024-sample wavetable oscillators at f − b, f and f + b (b = BEAT), in phase
  at the start, averaged: the drone swells b times a second, with a smaller ripple at 2b; at b = 0, one tone.
- The table: the four waves (band-limited by additive synthesis, 7 mip levels for fundamentals up to 64 × 2^m Hz, no
  harmonic above 19 kHz) mixed in the main loop into one table per mip, double-buffered. A voice picks its mip from
  its upper twin's frequency.
- The envelope: linear, squared for the gain, 0 → full in the fade time and back. Requests from the keys reach the
  audio at the next block (≤ 0.7 ms).
- A key whose drone is still fading out latches it again from where it is.
- One more drone than voices (possible with other octaves): the quietest voice fading out is taken; if all 27 are
  latched, the oldest; it fades out in 12 ms, then the new step starts.
- Load shedding: when the audio ISR's load (averaged over ~93 ms) is above 80 %, the oldest latched drone fades out
  in 12 ms, at most one every 150 ms; the status strip says so.
- Stereo: the voices alternate left and right of the centre, wider for later voices (equal power).
- The filter: a zero-delay-feedback state-variable low-pass, 12 dB/octave, Q 0.707, one per channel.
- The LFOs (lfo.c, one oscillator for all five): SINE starts in the middle going up, TRIANGLE at its low end, RANDOM
  draws a new point each cycle and moves to it in a straight line.
- The waves' LFOs run in the main loop: each frame (~16 ms) the four levels (a knob's, or its LFO's 0..100 %) are summed
  into a new table and handed over (a running LFO rebuilds it every frame). Fast rates may step audibly (a level moves
  at most ~13 % a frame at 4 Hz).
- The filter LFO: SINE starts in the middle going up, TRIANGLE at LOW, RANDOM draws a new point each cycle and moves
  to it in a straight line. Once a block the cutoff's place on the PRESETS scale (in 1/256 steps) is computed and the
  filter's coefficients interpolated between the two nearest entries: a smooth exponential sweep, no zipper.
- The reverb: Dattorro's plate (J. AES 1997), lengths scaled to 44.1 kHz, mono in (the filtered sum), stereo out;
  modulated tank allpasses (~0.9 Hz, ±24 samples); decay 0.30..0.97, damping 0.1..1.0, input low-pass 0.9995;
  always running (its level only scales the output). 122 KB of pool.
- Level: 0.2 of full scale a voice at full level, then the MASTER pot, then a soft limiter (straight to half scale,
  a tanh knee above, never full scale).

## The sampler (v1.6)

From Granulist (hansteg/granulist, v1.2), merged: one source at a time, SYNTH or a sound.

- The sounds: `tools/gen_sample.py SAMPLES_DIR OUT.h` (run by the build) takes every `.wav`, `.aif`, `.aiff`, `.aifc`
  in `samples/`, in order of name, at most 16: WAV PCM 8/16/24/32-bit, float 32/64, EXTENSIBLE; AIFF PCM, AIFF-C
  NONE/twos/sowt/fl32/fl64; mixed to mono, DC removed (the mean, then 5 Hz), resampled to 11025 Hz (windowed sinc),
  normalised to 0.98, μ-law (μ = 255), shorter than 512 samples padded. All in SMP[], at most 420000 bytes (38.1 s)
  together; a file that does not fit is cut, the ones after it left out (said in the build's output). Per sound
  SMP_OFF, SMP_LEN, SMP_NAME (12 characters), SMP_SRC_MS, SMP_OVER (1024 peak bins for the waveform). Now: 15
  sounds, army, breshnev, deep, duenn, ed02, egg, gurgel, hoelle, karakuri, piano, pianolong, set007, tabla, warbler,
  zitter (1.3 .. 3.8 s; 389439 bytes, 35.3 s; karakuri and warbler made WAV from mp3 and m4a, which the converter
  does not read). The host test uses tests/samples/
  (an older DX100_Deep2.aif, 9.3 s, and inside.wav, 34.5 s, cut to 28.8 s: the limit), its header made by
  tests/run_tests.sh.
- A source change (set.source): the one sounding fades out over 64 blocks (46 ms), the grains of a sound end, the new
  source fades in over 64 blocks. The voices and their envelopes run on throughout.
- With a sound, the voices sound nothing themselves: up to 48 grains (NG), each a stretch of SMP[] read at the
  pitch of a sounding voice (or the pulse's voice) picked at random: C4 = 1024 (Q12, 11025 / 44100 of a sample a
  sample) × 2^(step/13) (STEP_RATIO) ± a random DETUNE; level its envelope squared × 1/sqrt(DENSITY); backwards with
  probability REVERSE; starting at the reading position ± a random JITTER % of half START..END (wrapped inside); pan
  a random place within SPREAD of the middle; a window over SIZE (SHAPE when it begins, 257-entry tables WIN:
  SOFT Hann, FLAT a raised cosine over the first and last 15 %, PERC up in 4 % then (1 - u)^2, SWELL PERC
  backwards). Reads interpolate two decoded μ-law samples. A grain's whole travel is checked against its sound's
  bounds before it starts: never a read into the next sound (tested at both ends of each, under ASan).
- New grains: one every SIZE / DENSITY output samples, at most 4 a block, while fewer than the cap sound. The reading
  position moves SCAN % of real time, wrapping from END to START.
- Load: above 80 % a sound sheds grains first (the cap down 4, not below 4, "CPU FULL: FEWER GRAINS"; back one
  every 2 s), then drones as with the synth.
- Then the filter, the reverb, MASTER and the limiter, as for the synth.

## The random player

In the main loop (player.c). PLAY starts it, with its first note at once. Then every EVERY × a random 0.5..1.5 it may
add a note: only while it has fewer than MAX, and fewer than 27 drones are latched (it never steals a voice); the note
is a random step from LOW to HIGH (either way round; anywhere in -39..+39, independent of OCT), or with FROM THE KEYS
from the 27 keys at KEYS AT's OCT (FOLLOW: the current OCT), that is not sounding at all and, with an INTERVAL of n steps, is a multiple of n from C4 (a chain of that interval
through step 0, the same wherever the range is) (latched or fading out). Each of its notes is released after LENGTH × a random 0.5..1.5.
It keeps a list of its own notes and never touches any other: a key tapped on one of its notes takes the note over
(it stays latched, the player forgets it); a note of its stolen, shed or cleared by HOME leaves its list. PLAY again
stops it and releases its notes (they fade out with FADE); HOME stops it too. Its notes look like yours on the screen
and the keys. Its settings are stored; whether it runs is not.

## The pulse

A 28th voice of its own (the audio ISR's snd.v[NV]): never latched, stolen, shed or counted among the 27, in the
middle of the stereo field; the same wave mix, beating, filter and reverb as the drones. Each period (SPEED) its gate
opens for LENGTH % of it, from the period's start; its envelope rises and falls at its own FADE rate (not SELECT's),
squared like the drones'. Its note is set at each period's start, so NOTE turned waits for the next pulse. SPEED from
OFF: a pulse at once; to OFF: the last one fades out. Its key's LED is lit while its gate is open (if the key is in
the current OCT). Its settings are stored, SPEED included: a saved pulse starts at power-on.

## What is stored

One record (store slot 34, this app's own ID): the mix, the fade, the beat, the filter, the octave; from v0.3 (record
version 2) the reverb's four values appended. Loaded at power-on over the defaults (sine 100 %, fade 4 s, beat 0.50 Hz,
filter OPEN, octave 0, reverb 30 %, decay 70, tone 60, pre-delay 20 ms); every value checked; a v0.1/v0.2 record keeps
its values and gets the reverb's defaults. From v0.4 (record version 3) the LFO's four values appended (defaults: OFF,
low 30, high 80, sine); BEAT is an index into the rate table, a record of version 1 or 2 has it converted from 0.05 Hz
steps to the nearest rate. From v0.5 (record version 4) the waves' LFOs, four rates and four shapes (defaults: OFF,
sine). Record version 5 (v0.6..v0.7) held the overtones (since removed: their 16 bytes stay reserved and are
ignored). From v0.8 (record version 6) the player's four settings (defaults: every 15 s, 30 s long, 4 notes, 13 keys). From v1.0 (record version 7) the pulse's four settings (defaults: OFF, 50 %, 0.5 s, C4). From v1.2 (record version 8) the player's LOW
and HIGH (defaults: -6, +6); a record of version 6 or 7 has them made from its RANGE (the same keys around the
middle, at OCT 0), which is kept but no longer used. From v1.3 (record version 9) FROM (default LOW-HIGH); from v1.4 (record
version 10) KEYS AT (default FOLLOW); from v1.5 (record version 11) INTERVAL (default ALL). From v1.6 (record
version 12) the sampler: SOURCE (default SYNTH, so a v1.5 unit sounds as before), SIZE, DENSITY, SCAN, JITTER,
SPREAD, REVERSE, DETUNE, SHAPE (defaults 100 ms, 4, 5 %, 10 %, 50 %, 0, 0, SOFT) and START, END of 16 sounds in
samples (defaults: each whole). Sounds are kept by their place in name order: a file added before another moves its
START, END to a neighbour. Latched drones are not stored.

## MIDI

None in v0.1: MIDI in is read and dropped, nothing is sent.

## Out of scope for v0.1, ideas

- MIDI in (notes toggling drones, CCs), MIDI out.
- Per-drone levels; a slow random walk of the beating; other EDOs (the step size as a setting).
- Audio in over USB (as Blue Vocoder does) or from a USB microphone (needs USB host).

## Milestones

1. v0.1: the latching drones, the mix, the fade, the beating, the filter, the screen, the settings record (this).
2. v0.2: 27 voices, the CPU load on the screen, load shedding, the soft limiter.
3. v0.3: three oscillators per voice, the plate reverb on the FX page.
4. v0.4: BEAT from 0.01 Hz, the filter LFO on the LFO page.
5. v0.5: an LFO on each wave's level (SCL, ENV pages).
6. v0.6..v0.7: four 13EDO overtones per drone (removed in v0.8: a key does the same).
7. v0.8: back to three oscillators per drone; the random player (PLAY, EDIT page).
8. v0.9: the waves' LFOs all sines, their four rates on the ENV page (SCL unused again).
9. v1.0: the slow pulse (ARP page).
10. v1.1: the player's page on EDIT, the pulse's on ARP; the pulse's NOTE over the whole range (±39).
11. v1.2: the player's LOW and HIGH (its second EDIT page) in place of RANGE, over the whole range.
12. v1.3: LOW's and HIGH's keys blink, the OCT hint; FROM (LOW-HIGH or THE KEYS).
13. v1.4: LOW and HIGH flash once; KEYS AT (FOLLOW, OCT -2..+2) for FROM THE KEYS.
14. v1.5: the player's INTERVAL (ALL, 2..13 steps, anchored at C4).
15. v1.6: the sampler from Granulist: SOURCE on the WAVE page (SEL), up to 16 built-in sounds (WAV, AIFF), grains
    (48, four shapes) pitched by the latched keys and the pulse; the main, ALGO and ENV controls follow the source.
15. Hardware check: levels, the CPU load with every key latched and the filter on, the feel of the encoders.
