# Thirteen

A latching drone machine in **13EDO** (13 equal divisions of the octave) for the **M-VAVE FM-1** pocket synthesizer.
Tap a key and its drone fades in and keeps sounding; tap it again and it fades out. Up to 27 drones at once, one for
every key, each three oscillators that beat slowly against each other, with a four-wave mix, a low-pass, a plate
reverb, five LFOs, fades from a tenth of a second to a minute, and a random player that adds and removes drones by
itself. From 1.6, a sampler: instead of the oscillators the latched keys can play grains of a recorded sound (up to
16 built in, chosen on the WAVE page), with its own waveform view to set the part of the sound they read.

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
| **ALGORITHM** | Beating, 0.01–4 Hz (0.01 Hz steps up to 0.10): each drone's three oscillators sit at f − b, f, f + b, so it swells b times a second (with a smaller ripple between), at every pitch alike |
| **PRESETS** | Low-pass filter, 40 Hz … 20 kHz, or OPEN (while the filter LFO is off) |
| **OCT− / OCT+** | New drones an octave lower / higher (±2); latched drones keep their pitch |
| **FX** | The reverb page: KNOB 1–4 become REVERB level, DECAY, TONE (dark … bright), PRE-delay (0–250 ms); FX again: back to the wave mix |
| **LFO** | The filter LFO page: KNOB 1–4 become RATE (OFF, 0.01–4 Hz, the steps of BEAT), LOW and HIGH (the sweep's ends; HIGH below LOW sweeps downwards), SHAPE (sine, triangle, random); LFO again: back to the wave mix. The LFO LED stays lit while the LFO runs |
| **ENV** | The waves' LFOs (sines): KNOB 1–4 the RATE of SINE, TRI, SAW, SQUARE (OFF, 0.01–4 Hz). A running LFO sweeps its wave over the whole 0–100 % (the mix page shows LFO); OFF gives the knob's level back. ENV again: back to the wave mix. The LED stays lit while one of the LFOs runs |
| **SEL** | The WAVE page. KNOB 4 SOURCE: SYNTH (the oscillators), or one of the built-in sounds; a change fades the old source out and the new one in (46 ms each way), the latched keys keep sounding. With SYNTH the page shows one cycle of the wave mix. With a sound: its waveform, START..END lit, the reading position below; KNOB 1 START and KNOB 2 END (a detent moves 1/120 of the view), KNOB 3 ZOOM (1x … 256x around the marker turned last; zoomed in, milliseconds). Each sound keeps its own START and END. SEL again: back |
| **With a sound** | KNOB 1–4 become SIZE (each grain 10 ms … 1 s), DENSITY (grains overlapping, 1–48), JITTER (their start scattered around the reading position), SPREAD (stereo); ALGORITHM becomes SCAN (how fast the reading position moves through START…END: FROZEN, 1–200 % of real time); ENV's page becomes REVERSE (the share played backwards), DETUNE (± up to 100 cents), SHAPE (each grain's envelope: SOFT, FLAT, PERC, SWELL). Each grain takes the pitch of a latched key (C4 = the sound as recorded) or the pulse's note. The synth's settings stay as they were for when you switch back |
| **PLAY** | Starts / stops the random player (its LED lit while it runs). Stopping fades out its notes; yours stay |
| **EDIT** | The player's two pages. Page 1: KNOB 1 EVERY (on average a new note every 1 s … 5 min), KNOB 2 LENGTH (each sounding on average 2 s … 10 min), KNOB 3 MAX (its notes at once, 1–27), KNOB 4 INTERVAL (ALL, or only a chain of 2–13 steps through C4, e.g. 5 steps, a fourth of 462 ¢, giving a different set of notes in each octave). EDIT again, page 2: KNOB 1 LOW and KNOB 2 HIGH, the lowest and highest step it picks, anywhere from −39 to +39 around C4 (32.7 Hz … 2093 Hz), independent of OCT; both their keys flash once when you turn one (or open the page), and a bound off the keys says which OCT shows it. KNOB 3 FROM: LOW-HIGH, or THE KEYS; KNOB 4 KEYS AT: which 27 keys THE KEYS means, FOLLOW (as OCT is now) or the keys at OCT −2 … +2 (whatever OCT is). The settings that do not apply are greyed. A third press: back to the wave mix. Each wait and length varies 0.5–1.5 × |
| **ARP** | The pulse's page: KNOB 1 SPEED (one note every 0.5 s … 60 s, or OFF), KNOB 2 LENGTH (10–100 % of each period), KNOB 3 FADE (its own fade in and out, 0.05–2 s: not SELECT's), KNOB 4 NOTE (a 13EDO step, ±39 around C4: 32.7 Hz … 2093 Hz, Thirteen's whole range). Its own voice (never latched, stolen or dropped); its key lights while it sounds. The LED stays lit while the pulse runs |
| **HOME** | All drones off (they fade out), the player too |
| **SAVE** | Tap: keep the settings. Hold: the defaults (not saved until the next tap) |
| **MASTER** | Output level |

Every key can be latched at once (27 voices). The top band shows the audio CPU load: above 80 % a sound plays fewer
grains first, then (and with the synth) the oldest drone is dropped (a fast fade) so the sound never breaks up. A soft limiter lets dense clusters saturate gently. OCT− and OCT+ held
together for 5 seconds is the platform's recovery gesture (boot mode): do not hold them both.

## The sounds

Put WAV or AIFF files in `samples/` (any rate, 8/16/24/32-bit or float, mono or stereo) and build:
`tools/gen_sample.py` takes up to 16, in order of name, removes DC, mixes each to mono, resamples it to 11025 Hz,
normalises it and stores it as 8-bit μ-law. All of them together can be about 38 s; a file that does not fit is cut,
and the build says so. Names show up to 12 characters. The tests use their own fixed sounds (`tests/samples/`), so
`samples/` can change freely.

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
