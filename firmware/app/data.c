/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Hans Tammen */
/* Thirteen's settings (docs/SPEC.md "What is stored"): the wave mix, the fade time, the beating, the filter, the
 * octave, the reverb, the LFOs, the player, the pulse and the sampler, one record in store slot SET_SLOT. The generated tables (tools/gen_thirteen.py: the band-limited waves, the
 * 13EDO steps, the filter's coefficients, the fade times, the circle) come in here too, for everything below. */
#include "thirteen_data.h"
#include "sample_data.h"             /* the sampler's sounds (tools/gen_sample.py from samples/) */

enum { W_SINE, W_TRI, W_SAW, W_SQUARE, NWAVES };
#define SND_MAX 16u              /* sounds the settings keep START and END for (tools/gen_sample.py SND_MAX) */

/* the stored record: append-only (new fields at the end; a shorter record leaves them at their defaults) */
typedef struct {
    uint8_t ver;                 /* SET_VER: the layout this record was written with */
    uint8_t mix[NWAVES];         /* KNOB 1..4: sine, triangle, sawtooth, square, 0..100 % */
    uint8_t fade;                /* SELECT: index into FADE_MS (attack and release) */
    uint8_t beat;                /* ALGORITHM: the beating, an index into RATE_CHZ (0 = OFF .. 4 Hz); before SET_VER 3:
                                  * 0.05 Hz steps (0..80), converted on load (data_load) */
    uint8_t filter;              /* PRESETS: the low-pass, 0..100 (FILT_HZ; 100 = open) */
    int8_t oct;                  /* OCT- / OCT+: -2..+2 13EDO octaves for new drones */
    /* SET_VER 2 (v0.3): the reverb, KNOB 1..4 on the FX page */
    uint8_t rv_level;            /* 0..100 % */
    uint8_t rv_decay;            /* 0..100 (0.30 .. 0.97 in the tank) */
    uint8_t rv_tone;             /* 0..100: dark .. bright (the tank's damping) */
    uint8_t rv_pre;              /* pre-delay, 0..RV_PRE_MAX ms */
    /* SET_VER 3 (v0.4): the filter LFO, KNOB 1..4 on the LFO page */
    uint8_t lfo_rate;            /* an index into RATE_CHZ, 0 = OFF (the filter at PRESETS' cutoff) */
    uint8_t lfo_lo, lfo_hi;      /* the sweep's ends, 0..100 on the PRESETS scale (lo > hi: the sweep runs downwards) */
    uint8_t lfo_shape;           /* LFO_SINE, LFO_TRI, LFO_RANDOM */
    /* SET_VER 4 (v0.5): the waves' LFOs (SCL page: sine, triangle; ENV page: sawtooth, square) */
    uint8_t wlfo_rate[NWAVES];   /* an index into RATE_CHZ, 0 = OFF (the wave at its knob's level) */
    uint8_t wlfo_shape[NWAVES];  /* v0.5..v0.8: their shapes; since v0.9 all sines: ignored (the layout is append-only) */
    uint8_t reserved5[16];       /* SET_VER 5 (v0.6..v0.7): the overtones, since removed (kept: the layout is
                                  * append-only); ignored */
    /* SET_VER 6 (v0.8): the random player (EDIT page; PLAY starts and stops it) */
    uint8_t pl_every;            /* an index into PL_EVERY_S: on average a new note every .. */
    uint8_t pl_length;           /* an index into PL_LENGTH_S: on average sounding for .. */
    uint8_t pl_max;              /* 1..27: its notes at most at once */
    uint8_t pl_range;            /* v0.8..v1.1: the keys it picked from around the middle; since v1.2 LOW and HIGH
                                  * (below; a record of version 6 or 7 has them made from this) */
    /* SET_VER 7 (v1.0): the pulse (ARP page) */
    uint8_t pu_speed;            /* an index into PU_PERIOD_MS, 0 = OFF */
    uint8_t pu_len;              /* 10..100: % of the period the note sounds (from the start of its fade in) */
    uint8_t pu_fade;             /* an index into PU_FADE_MS: its own fade in and out */
    int8_t pu_note;              /* its 13EDO step, -PU_NOTE_MAX..+PU_NOTE_MAX around C4 */
    /* SET_VER 8 (v1.2): the player's bounds, independent of OCT */
    int8_t pl_lo, pl_hi;         /* the steps it picks from, STEP_LO..STEP_HI around C4 (pl_lo > pl_hi: swapped) */
    /* SET_VER 9 (v1.3) */
    uint8_t pl_from;             /* PL_FROM_BOUNDS: LOW..HIGH; PL_FROM_KEYS: the 27 keys (at pl_win) */
    /* SET_VER 10 (v1.4) */
    uint8_t pl_win;              /* FROM THE KEYS: 0 the keys at the current OCT (FOLLOW), 1..5 at OCT -2..+2 */
    /* SET_VER 11 (v1.5) */
    uint8_t pl_int;              /* INTERVAL: 1 every step (ALL), 2..PL_INT_MAX: only steps a multiple of it from C4 */
    /* SET_VER 12 (v1.6): the sampler (docs/SPEC.md "The sampler") */
    uint8_t source;              /* SRC_SYNTH (the oscillators), or 1 + a sound (KNOB 4 on the WAVE page) */
    uint8_t g_size;              /* an index into G_SIZE_MS: a grain's length */
    uint8_t g_dens;              /* 1..G_DENS_MAX: grains overlapping */
    uint8_t g_scan;              /* an index into G_SCAN_PCT: the reading position's speed (0 = FROZEN) */
    uint8_t g_jitter;            /* 0..100 %: a grain's start scattered around the reading position */
    uint8_t g_spread;            /* 0..100 %: the stereo scatter */
    uint8_t g_rev;               /* 0..100 %: the share of grains played backwards */
    uint8_t g_detune;            /* 0..G_DETUNE_MAX cents: a grain's random pitch scatter */
    uint8_t g_shape;             /* the grain window: G_SHAPE_NAME */
    uint32_t p_start[SND_MAX], p_end[SND_MAX];   /* START, END of each sound, in its samples (SMP_RATE) */
} settings_t;

#define SET_VER 12u              /* 1: v0.1..v0.2 (no reverb), 2: v0.3 (no LFO, BEAT in 0.05 Hz steps), 3: v0.4,
                                  * 4: v0.5, 5: v0.6..v0.7 (overtones, now reserved), 6: v0.8..v0.9 (no pulse),
                                  * 7: v1.0..v1.1 (the player's RANGE, no LOW / HIGH), 8: v1.2 (no FROM),
                                  * 9: v1.3 (no KEYS AT), 10: v1.4 (no INTERVAL), 11: v1.5 (no sampler) */
#define SET_SLOT 34u             /* clear of Solinaesque (0..32) and Looching 2026 (35) on a shared unit */
#define MIX_MAX 100
#define BEAT_MAX (RATE_N - 1u)
#define BEAT_OLD_MAX 80          /* BEAT's range before SET_VER 3 (0.05 Hz steps) */
#define FILT_OPEN 100
#define OCT_MAX 2
#define RV_PRE_MAX 250
#define RV_PRE_STEP 5            /* ms a detent */
enum { LFO_SINE, LFO_TRI, LFO_RANDOM, NSHAPES };
#define SRC_SYNTH 0u             /* set.source: the oscillators; 1..SMP_SOUNDS: a sound */
#define G_DENS_MAX 48            /* (NG in sound.c) */
#define G_DETUNE_MAX 100
static const uint16_t G_SIZE_MS[] = {10, 20, 30, 50, 75, 100, 150, 200, 300, 400, 500, 750, 1000};
static const uint16_t G_SCAN_PCT[] = {0, 1, 2, 3, 5, 7, 10, 15, 20, 30, 50, 75, 100, 150, 200};   /* % of real time */
#define G_SIZE_N (sizeof G_SIZE_MS / sizeof G_SIZE_MS[0])
#define G_SCAN_N (sizeof G_SCAN_PCT / sizeof G_SCAN_PCT[0])
static const char *const G_SHAPE_NAME[WIN_SHAPES] = {"SOFT", "FLAT", "PERC", "SWELL"};   /* gen_thirteen.py WIN */

static settings_t set;

static const char *const WAVE_NAME[NWAVES] = {"SINE", "TRI", "SAW", "SQUARE"};
static const char *const SHAPE_NAME[NSHAPES] = {"SINE", "TRIANGLE", "RANDOM"};

/* the random player's steps, seconds */
static const uint16_t PL_EVERY_S[] = {1, 2, 3, 5, 8, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 300};
static const uint16_t PL_LENGTH_S[] = {2, 3, 5, 8, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 300, 450, 600};
#define PL_EVERY_N (sizeof PL_EVERY_S / sizeof PL_EVERY_S[0])
#define PL_LENGTH_N (sizeof PL_LENGTH_S / sizeof PL_LENGTH_S[0])
#define PL_KEYS 27
enum { PL_FROM_BOUNDS, PL_FROM_KEYS, PL_FROM_N };
#define PL_WIN_N (2u * OCT_MAX + 2u)     /* FOLLOW, OCT -2..+2 */
#define PL_INT_MAX 13            /* INTERVAL: up to the octave */

/* the pulse's steps: its period (index 0 = OFF), its fade */
static const uint16_t PU_PERIOD_MS[] = {0, 500, 750, 1000, 1500, 2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000,
                                        15000, 20000, 30000, 45000, 60000};
static const uint16_t PU_FADE_MS[] = {50, 100, 200, 300, 500, 750, 1000, 1500, 2000};
#define PU_SPEED_N (sizeof PU_PERIOD_MS / sizeof PU_PERIOD_MS[0])
#define PU_FADE_N (sizeof PU_FADE_MS / sizeof PU_FADE_MS[0])
#define PU_NOTE_MAX 39           /* three 13EDO octaves either side of C4: the lowest and highest steps (STEP_LO, STEP_HI) */
#define PU_LEN_MIN 10
#define KEY_MID 13               /* the middle key (k = 13) is C4 at OCT 0: the 27 keys run C3 .. C4 .. C5 */

static void fmt_secs(char *b, uint32_t s)         /* "45 s", "2 min", "2.5 min" */
{
    if (s < 60u) {
        fmt_int(b, (int32_t)s);
        str_cpy(b + str_len(b), " s", 3);
    } else if (s % 60u == 0u) {
        fmt_int(b, (int32_t)(s / 60u));
        str_cpy(b + str_len(b), " min", 5);
    } else {
        fmt_fix(b, (int32_t)(s / 6u), 1);
        str_cpy(b + str_len(b), " min", 5);
    }
}

static uint8_t rate_index(uint32_t chz)          /* the RATE_CHZ entry nearest to chz (0 only for 0) */
{
    uint32_t i, best = chz ? 1u : 0u;
    for (i = 1; i < RATE_N; i++) {
        uint32_t d = RATE_CHZ[i] > chz ? RATE_CHZ[i] - chz : chz - RATE_CHZ[i];
        uint32_t e = RATE_CHZ[best] > chz ? RATE_CHZ[best] - chz : chz - RATE_CHZ[best];
        if (chz && d < e)
            best = i;
    }
    return (uint8_t)best;
}

static void set_defaults(void)                   /* a pure sine drone, 4 s fades, a slow 0.5 Hz beating, filter open */
{
    set.ver = SET_VER;
    set.mix[W_SINE] = 100;
    set.mix[W_TRI] = set.mix[W_SAW] = set.mix[W_SQUARE] = 0;
    set.fade = 9;                                /* FADE_MS[9] = 4000 */
    set.beat = rate_index(50);                   /* 0.50 Hz */
    set.filter = FILT_OPEN;
    set.oct = 0;
    set.rv_level = 30;
    set.rv_decay = 70;
    set.rv_tone = 60;
    set.rv_pre = 20;
    set.lfo_rate = 0;
    set.lfo_lo = 30;
    set.lfo_hi = 80;
    set.lfo_shape = LFO_SINE;
    memset(set.wlfo_rate, 0, sizeof set.wlfo_rate);
    memset(set.wlfo_shape, 0, sizeof set.wlfo_shape);
    memset(set.reserved5, 0, sizeof set.reserved5);
    set.pl_every = 6;                            /* 15 s */
    set.pl_length = 7;                           /* 30 s */
    set.pl_max = 4;
    set.pl_range = 13;                           /* (unused since v1.2) */
    set.pu_speed = 0;                            /* OFF */
    set.pu_len = 50;
    set.pu_fade = 4;                             /* 0.5 s */
    set.pu_note = 0;                             /* C4 */
    set.pl_lo = -6;                              /* the 13 steps around C4 (as RANGE 13 was) */
    set.pl_hi = 6;
    set.pl_from = PL_FROM_BOUNDS;
    set.pl_win = 0;                              /* FOLLOW */
    set.pl_int = 1;                              /* ALL */
    set.source = SRC_SYNTH;                      /* the sampler: off until a sound is chosen */
    set.g_size = 5;                              /* 100 ms */
    set.g_dens = 4;
    set.g_scan = 4;                              /* 5 % */
    set.g_jitter = 10;
    set.g_spread = 50;
    set.g_rev = 0;
    set.g_detune = 0;
    set.g_shape = 0;                             /* SOFT */
    memset(set.p_start, 0, sizeof set.p_start);
    memset(set.p_end, 0, sizeof set.p_end);
    for (uint32_t k = 0; k < SMP_SOUNDS && k < SND_MAX; k++)
        set.p_end[k] = SMP_LEN[k];               /* each sound whole */
}

static void set_clamp(void)                      /* never trust what was stored (another version, a damaged copy) */
{
    uint32_t w;
    set.ver = SET_VER;
    for (w = 0; w < NWAVES; w++)
        if (set.mix[w] > MIX_MAX)
            set.mix[w] = MIX_MAX;
    if (set.fade >= FADE_N)
        set.fade = 9;
    if (set.beat > BEAT_MAX)
        set.beat = BEAT_MAX;
    if (set.filter > FILT_OPEN)
        set.filter = FILT_OPEN;
    if (set.oct > OCT_MAX || set.oct < -OCT_MAX)
        set.oct = 0;
    if (set.rv_level > 100)
        set.rv_level = 100;
    if (set.rv_decay > 100)
        set.rv_decay = 100;
    if (set.rv_tone > 100)
        set.rv_tone = 100;
    if (set.rv_pre > RV_PRE_MAX)
        set.rv_pre = RV_PRE_MAX;
    if (set.lfo_rate > BEAT_MAX)
        set.lfo_rate = 0;
    if (set.lfo_lo > FILT_OPEN)
        set.lfo_lo = FILT_OPEN;
    if (set.lfo_hi > FILT_OPEN)
        set.lfo_hi = FILT_OPEN;
    if (set.lfo_shape >= NSHAPES)
        set.lfo_shape = LFO_SINE;
    {
        uint32_t w;
        for (w = 0; w < NWAVES; w++) {
            if (set.wlfo_rate[w] > BEAT_MAX)
                set.wlfo_rate[w] = 0;
            if (set.wlfo_shape[w] >= NSHAPES)
                set.wlfo_shape[w] = LFO_SINE;
        }
    }
    if (set.pl_every >= PL_EVERY_N)
        set.pl_every = 6;
    if (set.pl_length >= PL_LENGTH_N)
        set.pl_length = 7;
    if (set.pl_max < 1 || set.pl_max > PL_KEYS)
        set.pl_max = 4;
    if (set.pl_range < 1 || set.pl_range > PL_KEYS)
        set.pl_range = 13;
    if (set.pu_speed >= PU_SPEED_N)
        set.pu_speed = 0;
    if (set.pu_len < PU_LEN_MIN || set.pu_len > 100)
        set.pu_len = 50;
    if (set.pu_fade >= PU_FADE_N)
        set.pu_fade = 4;
    if (set.pu_note > PU_NOTE_MAX || set.pu_note < -PU_NOTE_MAX)
        set.pu_note = 0;
    if (set.pl_lo < STEP_LO || set.pl_lo > STEP_HI)
        set.pl_lo = -6;
    if (set.pl_hi < STEP_LO || set.pl_hi > STEP_HI)
        set.pl_hi = 6;
    if (set.pl_from >= PL_FROM_N)
        set.pl_from = PL_FROM_BOUNDS;
    if (set.pl_win >= PL_WIN_N)
        set.pl_win = 0;
    if (set.pl_int < 1 || set.pl_int > PL_INT_MAX)
        set.pl_int = 1;
    if (set.source > SMP_SOUNDS || set.source > SND_MAX)   /* (the files in samples/ may have changed since) */
        set.source = SRC_SYNTH;
    if (set.g_size >= G_SIZE_N)
        set.g_size = 5;
    if (set.g_dens < 1 || set.g_dens > G_DENS_MAX)
        set.g_dens = 4;
    if (set.g_scan >= G_SCAN_N)
        set.g_scan = 4;
    if (set.g_jitter > 100)
        set.g_jitter = 10;
    if (set.g_spread > 100)
        set.g_spread = 50;
    if (set.g_rev > 100)
        set.g_rev = 0;
    if (set.g_detune > G_DETUNE_MAX)
        set.g_detune = 0;
    if (set.g_shape >= WIN_SHAPES)
        set.g_shape = 0;
    for (uint32_t k = 0; k < SND_MAX; k++) {
        uint32_t len = k < SMP_SOUNDS ? SMP_LEN[k] : 0u;
        if (set.p_start[k] > len)
            set.p_start[k] = 0;
        if (set.p_end[k] > len)
            set.p_end[k] = len;
    }
}

static int src_synth(void) { return set.source == SRC_SYNTH || set.source > SMP_SOUNDS; }
static uint32_t snd_cur(void) { return src_synth() ? 0u : set.source - 1u; }   /* the sound chosen (0: none) */

static void data_load(void)                      /* defaults, then the record over them */
{
    settings_t s;
    int32_t n;
    set_defaults();
    n = store_load(SET_SLOT, APP_ID, &s, sizeof s);
    if (n >= 2) {
        memcpy(&set, &s, (uint32_t)n < sizeof set ? (uint32_t)n : sizeof set);
        if ((s.ver == 6u || s.ver == 7u) && s.pl_range >= 1u && s.pl_range <= PL_KEYS) {   /* RANGE then: the same keys
                                                                                     * around the middle, at OCT 0 */
            set.pl_lo = (int8_t)(-(int32_t)(s.pl_range - 1u) / 2);
            set.pl_hi = (int8_t)(set.pl_lo + (int32_t)s.pl_range - 1);
        }
        if (s.ver < 3u && n > 6)                 /* BEAT in 0.05 Hz steps then: the nearest of the new rates */
            set.beat = rate_index((uint32_t)(set.beat > BEAT_OLD_MAX ? BEAT_OLD_MAX : set.beat) * 5u);
        set_clamp();
    }
}

static int data_save(void) { return store_save(SET_SLOT, APP_ID, &set, sizeof set); }   /* 0 = saved */

/* ---------------------------------------------------------- formatting --- */
static void fmt_dec(char *b, int32_t v, int decimals)   /* with its leading zero ("0.50": fmt_fix writes ".50") */
{
    int32_t one = decimals == 1 ? 10 : decimals == 2 ? 100 : 1;
    if (decimals && v >= 0 && v < one) {
        b[0] = '0';
        fmt_fix(b + 1, v, decimals);
    } else
        fmt_fix(b, v, decimals);
}

static void fmt_fade(char *b, uint32_t i)        /* "0.1 s" .. "60 s" */
{
    uint32_t ms = FADE_MS[i < FADE_N ? i : 0];
    if (ms < 1000u)
        fmt_dec(b, (int32_t)(ms / 10u), 2);
    else if (ms < 10000u)
        fmt_dec(b, (int32_t)(ms / 100u), 1);
    else
        fmt_int(b, (int32_t)(ms / 1000u));
    str_cpy(b + str_len(b), " s", 4);
}

static void fmt_beat(char *b, uint32_t v)        /* a RATE_CHZ index: "0.01 Hz", "4.00 Hz", "OFF" */
{
    if (!v || v >= RATE_N) {
        str_cpy(b, "OFF", 4);
        return;
    }
    fmt_dec(b, (int32_t)RATE_CHZ[v], 2);
    str_cpy(b + str_len(b), " Hz", 4);
}

static void fmt_filter(char *b, uint32_t i)      /* "OPEN", "850 Hz", "2.4 kHz" */
{
    uint32_t hz = FILT_HZ[i < FILT_N ? i : FILT_N - 1u];
    if (i >= FILT_OPEN) {
        str_cpy(b, "OPEN", 5);
        return;
    }
    if (hz < 1000u) {
        fmt_int(b, (int32_t)hz);
        str_cpy(b + str_len(b), " Hz", 4);
    } else {
        fmt_dec(b, (int32_t)((hz + 50u) / 100u), 1);
        str_cpy(b + str_len(b), " kHz", 5);
    }
}

static void fmt_pos(char *b, uint32_t smp, int fine)   /* a place in a sound, in samples: "12.4 s", fine "12.345 s" */
{
    uint32_t ms = (uint32_t)((uint64_t)smp * 1000u / SMP_RATE), n;
    if (!fine) {
        fmt_dec(b, (int32_t)(ms / 100u), 1);
        str_cpy(b + str_len(b), " s", 3);
        return;
    }
    fmt_int(b, (int32_t)(ms / 1000u));           /* (fmt_fix knows two decimals at most) */
    n = str_len(b);
    b[n] = '.';
    b[n + 1] = (char)('0' + ms / 100u % 10u);
    b[n + 2] = (char)('0' + ms / 10u % 10u);
    b[n + 3] = (char)('0' + ms % 10u);
    str_cpy(b + n + 4, " s", 3);
}

static void fmt_scan(char *b, uint32_t i)        /* "FROZEN", "5 %" */
{
    uint32_t pct = G_SCAN_PCT[i < G_SCAN_N ? i : 0u];
    if (!pct) {
        str_cpy(b, "FROZEN", 7);
        return;
    }
    fmt_int(b, (int32_t)pct);
    str_cpy(b + str_len(b), " %", 3);
}

static void fmt_chz(char *b, uint32_t chz)       /* centi-Hz -> "261.6 Hz" */
{
    fmt_dec(b, (int32_t)((chz + 5u) / 10u), 1);
    str_cpy(b + str_len(b), " Hz", 4);
}
