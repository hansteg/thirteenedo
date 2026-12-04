# Thirteen

A latching drone machine in **13EDO** (13 equal divisions of the octave) for the **M-VAVE FM-1** pocket synthesizer.
Tap a key and its drone fades in and keeps sounding; tap it again and it fades out. Up to 27 drones at once, one for
every key, each a fundamental and four overtones on 13EDO steps that clash and beat against it, with a four-wave
mix, a low-pass, a plate reverb, six LFOs and fades from a tenth of a second to a minute.

Custom firmware, version 0.1. The full description: [docs/SPEC.md](docs/SPEC.md).

**Install it on your FM-1:** [the web installer](https://hansteg.github.io/thirteenedo/webapp/installer/) (Chrome or
Edge, over USB). It can also return the FM-1 to the official firmware. Read [Safety](#safety) first.

## Tuning

C4 = 261.63 Hz, and every key is one 13EDO step (≈ 92.3 cents). The FM-1's 27 keys are exactly two 13EDO octaves
plus one key, so the leftmost key, the middle key (the 14th, the F♯ key) and the rightmost key are C3, C4 and C5
(130.81, 261.63, 523.25 Hz). OCT− / OCT+ move new drones by whole 13EDO octaves, ±2. The printed black and white
keys do not mean anything here: in 13EDO there are 13 notes to the octave, not 12.

## Playing it

| Control | What it does |
| --- | --- |
| **Keys** | Tap: the drone latches (fades in). Tap again: it fades out. A key lights while its drone is latched |
| **KNOB 1, 2, 3, 4** | The wave mix: sine, triangle, sawtooth, square, 0–100 % each (above 100 % in all, scaled down: no clipping) |
| **SELECT** | Fade time, in and out: 0.10 s … 60 s |
| **ALGORITHM** | Beating, 0.01–4 Hz (0.01 Hz steps up to 0.10): overtones 1 and 3 move b Hz up, 2 and 4 b Hz down, so they beat against the fundamental's harmonics (an overtone at +0 steps is a beating unison) |
| **PRESETS** | Low-pass filter, 40 Hz … 20 kHz, or OPEN (while the filter LFO is off) |
| **OCT− / OCT+** | New drones an octave lower / higher (±2); latched drones keep their pitch |
| **FX** | The reverb page: KNOB 1–4 become REVERB level, DECAY, TONE (dark … bright), PRE-delay (0–250 ms); FX again: back to the wave mix |
| **LFO** | The filter LFO page: KNOB 1–4 become RATE (OFF, 0.01–4 Hz, the steps of BEAT), LOW and HIGH (the sweep's ends; HIGH below LOW sweeps downwards), SHAPE (sine, triangle, random); LFO again: back to the wave mix. The LFO LED stays lit while the LFO runs |
| **SCL** / **ENV** | The waves' LFOs: SCL for SINE and TRI, ENV for SAW and SQUARE; KNOB 1 and 3 their RATE (OFF, 0.01–4 Hz), KNOB 2 and 4 their SHAPE (sine, triangle, random). A running LFO sweeps its wave over the whole 0–100 % (the mix page shows LFO); OFF gives the knob's level back. Again: back to the wave mix. The LED stays lit while one of its LFOs runs |
| **EDIT** | The overtones' intervals: KNOB 1–4 set overtones 1–4, 0–52 13EDO steps above the note (shown in steps and cents); defaults +13 (octave), +21 (1938 ¢), +26 (two octaves), +30 (2769 ¢) |
| **GLO** | The overtones' levels, 0–100 % (100 %: as loud as the fundamental); all start at 0 % |
| **ARP** / **SEQ** | The overtones' LFOs: ARP for overtones 1 and 2, SEQ for 3 and 4; RATE and SHAPE as on SCL / ENV, sweeping a level over 0–100 % |
| **HOME** | All drones off (they fade out) |
| **SAVE** | Tap: keep the settings. Hold: the defaults (not saved until the next tap) |
| **MASTER** | Output level |

Every key can be latched at once (27 voices). The top band shows the audio CPU load: above 80 % the oldest drone
is dropped (a fast fade) so the sound never breaks up. A soft limiter lets dense clusters saturate gently. OCT− and OCT+ held
together for 5 seconds is the platform's recovery gesture (boot mode): do not hold them both.

## Build, test, try

```sh
sh .claude/skills/fm1-platform/scripts/setup_env.sh --emsdk   # once: the JieLi toolchain, SDK files, Emscripten
./build.sh                                                     # build/firmware.fwsc
tests/run_tests.sh                                             # host tests, under a minute
```

GitHub Actions does all three on every push (`.github/workflows/ci.yml`); the package is in the run's **firmware**
artifact. Details: [BUILDING.md](BUILDING.md).

## Installing

The easiest way: the [web installer](https://hansteg.github.io/thirteenedo/webapp/installer/) in Chrome or Edge,
the FM-1 connected by USB: **Install**, allow MIDI when the browser asks. It offers the latest release (a version tag
`vX.Y` pushed builds the release and the site: `.github/workflows/release.yml`). From the command line: `python3 tools/fm1_install.py firmware.fwsc` (needs `mido` and `python-rtmidi`). The way back
to the official firmware: `python3 tools/fm1_install.py --stock`, or M-VAVE's own updater.

## Safety

The FM-1 has **one firmware bank and no recovery button**. The working order is always **host tests → browser
emulator → careful install**. The platform keeps the ways back: the boot guard sends the unit to the chip's boot mode
after two failed boots; OCT− and OCT+ held 5 s does the same on purpose; the update entry accepts a new package over
USB while the firmware runs. For a first install of a new firmware, have the
[FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter) at hand and back up the flash first.

## Credits and licence

GPL-3.0-only. Copyright (C) 2026 Hans Tammen. Built on the **FM-1 Firmware Kit**: the platform of
[Felucca](https://github.com/hugelton/Felucca) (Leo Kuroshita, Hügelton Instruments) as
[M-Vave-OP1](https://github.com/janschulten/m-vave-op1) runs it, starting from R. Luke DuBois's
[Looching 2026](https://github.com/rev3rend/looching2026) repository. Details: [LICENSING.md](LICENSING.md).

M-VAVE and FM-1 are trademarks of their respective owners. This firmware is not affiliated with or endorsed by them,
nor by Hügelton Instruments.
