# Thirteen: specification

## What it is

A latching drone machine in 13EDO. Each of the 27 keys is one step of 13 equal divisions of the octave, C4 = 261.63
Hz on the middle key; tapping a key latches its drone, tapping it again releases it. 27 voices (every key at
once), each two twin
oscillators a few tenths of a hertz apart, so every drone beats slowly. One wave mix (sine, triangle, sawtooth,
square) for all voices, a shared low-pass, long fades.

## Controls

| Control | Function |
| --- | --- |
| Key k (0 = leftmost .. 26) | Toggle the drone on step `k − 13 + 13 × OCT` (step 0 = C4). Latched: fades in, stays. Again: fades out |
| KNOB 1..4 | Mix: sine, triangle, sawtooth, square, 0..100 %, 2 % a detent. Gains above 100 % in sum are scaled to 100 % |
| SELECT | Fade time (attack = release): 0.10, 0.20, 0.30, 0.50, 0.75, 1, 1.5, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30, 40, 50, 60 s |
| ALGORITHM | Beat: 0.00..4.00 Hz in 0.05 Hz steps (OFF at 0) |
| PRESETS | Low-pass cutoff: 40 Hz × 500^(i / 100), i = 0..99; i = 100: OPEN (bypassed) |
| OCT− / OCT+ | −2..+2 13EDO octaves for new drones; their LEDs show a shift |
| HOME | All drones off (fade out); its LED is lit while any drone is latched |
| SAVE | Tap: save the settings. Hold 0.5 s: the defaults (not saved) |
| MASTER | Output level |
| FX, SCL, ENV, LFO, EDIT, GLO, ARP, SEQ, PLAY, REC | Unused in v0.1 |
| OCT− + OCT+ held 5 s | Reserved by the platform (boot mode, recovery) |

## The screen

- **Band** (top): the name; the octave, the number of latched drones and the audio CPU load, the highest of the
  last second (`OCT +1   3/27   CPU 12%`; amber from 80 %).
- **Circle** (left): the 13 steps of the octave, step 0 at the top, clockwise. Amber: a latched drone on that step (in
  any octave); dark amber: one still fading out; hollow: none. In the middle: the last step played and its frequency.
- **Values** (right): FADE, BEAT, FILTER, with the encoder that sets each.
- **Mix** (lower): four bars, SINE, TRI, SAW, SQUARE, with their percentages.
- **Status strip** (bottom): a short hint, or a message (SAVED, ALL OFF, the ninth drone taking the oldest).

## The sound

- 27 voices. A voice = two interpolating 1024-sample wavetable oscillators at f − b/2 and f + b/2 (b = BEAT), started a
  quarter cycle apart, averaged.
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
- Level: 0.2 of full scale a voice at full level, then the MASTER pot, then a soft limiter (straight to half scale,
  a tanh knee above, never full scale).

## What is stored

One record (store slot 34, this app's own ID): the mix, the fade, the beat, the filter, the octave. Loaded at power-on
over the defaults (sine 100 %, fade 4 s, beat 0.50 Hz, filter OPEN, octave 0); every value checked. Latched drones are
not stored.

## MIDI

None in v0.1: MIDI in is read and dropped, nothing is sent.

## Out of scope for v0.1, ideas

- MIDI in (notes toggling drones, CCs), MIDI out.
- Per-drone levels; a slow random walk of the beating; other EDOs (the step size as a setting).
- Audio in over USB (as Blue Vocoder does) or from a USB microphone (needs USB host).

## Milestones

1. v0.1: the latching drones, the mix, the fade, the beating, the filter, the screen, the settings record (this).
2. v0.2: 27 voices, the CPU load on the screen, load shedding, the soft limiter.
3. Hardware check: levels, the CPU load with every key latched and the filter on, the feel of the encoders.
