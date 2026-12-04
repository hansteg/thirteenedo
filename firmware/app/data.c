/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Hans Tammen */
/* Thirteen's settings (docs/SPEC.md "What is stored"): the wave mix, the fade time, the beating, the filter, the
 * octave and the reverb, one record in store slot SET_SLOT. The generated tables (tools/gen_thirteen.py: the band-limited waves, the
 * 13EDO steps, the filter's coefficients, the fade times, the circle) come in here too, for everything below. */
#include "thirteen_data.h"

enum { W_SINE, W_TRI, W_SAW, W_SQUARE, NWAVES };

/* the stored record: append-only (new fields at the end; a shorter record leaves them at their defaults) */
typedef struct {
    uint8_t ver;                 /* SET_VER: the layout this record was written with */
    uint8_t mix[NWAVES];         /* KNOB 1..4: sine, triangle, sawtooth, square, 0..100 % */
    uint8_t fade;                /* SELECT: index into FADE_MS (attack and release) */
    uint8_t beat;                /* ALGORITHM: the twins' beating, 0.05 Hz steps: 0..BEAT_MAX = 0.00..4.00 Hz */
    uint8_t filter;              /* PRESETS: the low-pass, 0..100 (FILT_HZ; 100 = open) */
    int8_t oct;                  /* OCT- / OCT+: -2..+2 13EDO octaves for new drones */
    /* SET_VER 2 (v0.3): the reverb, KNOB 1..4 on the FX page */
    uint8_t rv_level;            /* 0..100 % */
    uint8_t rv_decay;            /* 0..100 (0.30 .. 0.97 in the tank) */
    uint8_t rv_tone;             /* 0..100: dark .. bright (the tank's damping) */
    uint8_t rv_pre;              /* pre-delay, 0..RV_PRE_MAX ms */
} settings_t;

#define SET_VER 2u               /* 1: v0.1..v0.2 (no reverb: a short record, the reverb's defaults) */
#define SET_SLOT 34u             /* clear of Solinaesque (0..32) and Looching 2026 (35) on a shared unit */
#define MIX_MAX 100
#define BEAT_MAX 80
#define FILT_OPEN 100
#define OCT_MAX 2
#define RV_PRE_MAX 250
#define RV_PRE_STEP 5            /* ms a detent */

static settings_t set;

static const char *const WAVE_NAME[NWAVES] = {"SINE", "TRI", "SAW", "SQUARE"};

static void set_defaults(void)                   /* a pure sine drone, 4 s fades, a slow 0.5 Hz beating, filter open */
{
    set.ver = SET_VER;
    set.mix[W_SINE] = 100;
    set.mix[W_TRI] = set.mix[W_SAW] = set.mix[W_SQUARE] = 0;
    set.fade = 9;                                /* FADE_MS[9] = 4000 */
    set.beat = 10;
    set.filter = FILT_OPEN;
    set.oct = 0;
    set.rv_level = 30;
    set.rv_decay = 70;
    set.rv_tone = 60;
    set.rv_pre = 20;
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
}

static void data_load(void)                      /* defaults, then the record over them */
{
    settings_t s;
    int32_t n;
    set_defaults();
    n = store_load(SET_SLOT, APP_ID, &s, sizeof s);
    if (n >= 2) {
        memcpy(&set, &s, (uint32_t)n < sizeof set ? (uint32_t)n : sizeof set);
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

static void fmt_beat(char *b, uint32_t v)        /* "0.50 Hz", "OFF" */
{
    if (!v) {
        str_cpy(b, "OFF", 4);
        return;
    }
    fmt_dec(b, (int32_t)v * 5, 2);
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

static void fmt_chz(char *b, uint32_t chz)       /* centi-Hz -> "261.6 Hz" */
{
    fmt_dec(b, (int32_t)((chz + 5u) / 10u), 1);
    str_cpy(b + str_len(b), " Hz", 4);
}
