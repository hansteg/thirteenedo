/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Hans Tammen */
/* The audio ISR (docs/SPEC.md "The sound", "The sampler"): 27 latched drone voices (NV, one for every key) in 13EDO
 * around C4 = 261.63 Hz, sounding as the synth below or, with a sound chosen (set.source), as the grains of it: the
 * voices then sound nothing themselves but give each new grain its pitch and level (snd_spawn), up to NG grains read
 * from SMP[] with a window (WIN), as in Granulist. One source at a time: a change fades out in 46 ms, then in.
 *
 * Each voice is three interpolating wavetable oscillators at f - b, f and f + b (b from ALGORITHM): the centre on the
 * 13EDO pitch, the outer two around it, so every drone swells b times a second (with a smaller ripple at 2b between)
 * whatever its pitch; at b = 0 the three coincide. All three read the same table: the wave mix (KNOB 1..4) summed
 * once in the main loop into one band-limited table per mip level (snd_mix_build), double-buffered and handed to the
 * ISR at a block's start, so the mix costs nothing per sample. A voice picks its mip from its upper oscillator's
 * increment (no harmonic of the table above 19 kHz for any pitch it plays).
 *
 * The envelope is linear in Q24 (0 .. ENV_ONE), squared for the gain (a straight line in amplitude fades too fast at
 * the end; its square sounds even), interpolated across the block. Fades in and out take FADE_MS[set.fade] from
 * silence to full and back. A voice taken for a new drone while it sounds (all busy) fades out in STEAL_MS first,
 * then starts the new pitch: no click. Load shedding (CMD_SHED, from the main loop when the ISR's load is high)
 * releases the oldest drone in STEAL_MS.
 *
 * Voices are spread across the stereo field (PAN_*), then the shared low-pass (a zero-delay-feedback state-variable
 * filter, 12 dB, Q 0.707, one per channel; bypassed when open; with the LFO on, its cutoff swept between LFO LOW and
 * HIGH on the PRESETS scale, the coefficients interpolated between the table's entries once a block), the plate reverb (reverb.c), the level (MASTER pot) and the soft limiter (SOFT:
 * straight up to half scale, then a tanh knee): a dense cluster saturates gently instead of clipping.
 *
 * Main loop -> ISR: a ring of toggle requests (a step to latch or release, CMD_ALL_OFF), stop_req, comb_req, gain_q8.
 * ISR -> main loop: pub_* (each voice's step, state and level) for the screen and the LEDs. */
#define ENV_ONE (1 << 24)
#define ENV_PER_MS 12173921u     /* 2^24 blocks-per-ms reciprocal: ENV_ONE / (ms x FS / 1000 / CTL) = this / ms */
#define STEAL_MS 12u
#define VOICE_Q15 6554           /* 0.2 a voice at full level: one drone well below the limiter's knee, a dozen at it */
#define CMD_ALL_OFF 100
#define CMD_SHED 101
#define RQ_N 32u                 /* requests between two blocks: a glissando over every key fits */
#define THIRD_Q15 10923          /* 1/3: the three oscillators' average */
/* the sampler (docs/SPEC.md "The sampler"; from Granulist): grains of a sound, pitched by the same voices */
#define NG 48u                   /* grains at most (DENSITY 48) */
#define NG_MIN 4u                /* grain shedding stops here (then the oldest drone goes, as with the synth) */
#define CAP_UP_BLOCKS 2756u      /* the grain cap rises again every 2 s */
#define POS_Q 12u                /* grain positions: Q12 samples of SMP[] */
#define C4_INC 1024              /* at C4: 11 025 / 44 100 of a source sample a sample, Q12 */
#define SPAWN_MAX 4u             /* new grains a block at most */
#define CENT_Q16 38              /* a cent as a Q16 factor: 2^(1/1200) - 1 = 0.000578 */
#define XF_ONE 32768             /* the source crossfade, Q15 ... */
#define XF_STEP 512              /* ... 64 blocks (46 ms) each way */

typedef struct {
    uint32_t pos;                /* Q12 samples of SMP[] (the whole of it: every sound one after the other) */
    int32_t inc;                 /* Q12 a sample (negative: backwards) */
    uint32_t tw, wstep;          /* the window's position and step, Q16 in its entries (HANN_N of them) */
    const int16_t *win;          /* its window (SHAPE when it began: a change waits for the next grain) */
    int32_t amp, gl, gr;         /* its level and its pan, Q15 */
    uint8_t on;
} grain_t;

typedef struct {
    uint32_t ph[3];              /* the oscillators' phases (f - b, f, f + b), Q32 */
    uint32_t inc;                /* the pitch's increment (STEP_INC) */
    int32_t env;                 /* Q24 */
    int32_t gprev;               /* the gain at the end of the last block, Q15 */
    uint32_t seq;                /* when it was latched (the oldest is stolen first) */
    int8_t id;                   /* its 13EDO step (STEP_LO..STEP_HI) */
    int8_t pend;                 /* a step waiting for this voice to fade out (when pending) */
    uint8_t pending;             /* (all-zero voice: silent, nothing pending: the pool's and .bss's empty state) */
    uint8_t held;                /* latched: fading in or sounding */
    uint8_t fast;                /* fading out in STEAL_MS (shed) */
} voice_t;

static struct {
    voice_t v[NV + 1u];          /* the 27 drones, and the pulse (v[NV]: its own, never latched, stolen or shed) */
    uint32_t pu_t;               /* the pulse: blocks since its period began */
    volatile uint8_t pub_pulse;  /* ISR -> main loop: the pulse's gate is open (its key's LED) */
    uint32_t seq;
    int32_t f_ic1[2], f_ic2[2];  /* the filter's states, left and right */
    lfo_t flfo;                  /* the filter LFO (lfo.c) */
    int32_t g_last;              /* the master gain of the last block, Q8 */
    uint8_t cur;                 /* the comb buffer the voices read */
    uint8_t rq_tail;             /* ISR: the next request to take */
    volatile uint8_t rq_head;    /* main loop: the next free entry */
    volatile int8_t rq[RQ_N];    /* toggle requests: a step, or CMD_ALL_OFF */
    volatile uint8_t stop_req;   /* main loop -> ISR: silence at once (app_audio_stop) */
    volatile uint8_t comb_req;   /* main loop -> ISR: 1 + the comb buffer to use from now on, 0 = none */
    volatile int32_t gain_q8;    /* main loop -> ISR: MASTER, 0..256 */
    volatile int8_t pub_id[NV];  /* ISR -> main loop: each voice's step */
    volatile uint8_t pub_state[NV];   /* 0 silent, 1 fading out, 2 latched */
    volatile uint8_t pub_lvl[NV];     /* its level, 0..255 */
    volatile uint32_t pub_steals;     /* latched drones taken for new ones since boot */
    volatile uint32_t pub_sheds;      /* drones dropped for the CPU since boot */
    volatile uint32_t pub_blocks;     /* blocks rendered since boot (the tests) */
    /* the sampler */
    uint8_t src;                 /* the source sounding: SRC_SYNTH or 1 + a sound (follows set.source, faded) */
    int32_t src_g;               /* its crossfade gain, 0..XF_ONE: down to 0, then the new source, then up */
    grain_t g[NG];
    uint32_t rng;
    uint32_t head;               /* the reading position, Q12 samples of SMP[] */
    uint32_t acc;                /* samples since the last grain */
    uint32_t cap, cap_t;         /* the grain cap (shedding) and blocks since it last rose */
    volatile uint32_t pub_gsheds;     /* grain sheddings since boot */
    volatile uint32_t pub_grains;     /* grains sounding (the last block) */
    volatile uint32_t pub_spawned;    /* grains begun since boot (the tests) */
    volatile uint32_t pub_head;       /* the reading position, in the playing sound's samples (the screen) */
} snd = {.gain_q8 = 256, .src_g = XF_ONE, .cap = NG};

/* a grain's level against DENSITY: 1 / sqrt(overlap), Q15 (more overlap, quieter grains, about the same loudness) */
static const int16_t DENS_G[G_DENS_MAX + 1] = {0, 32767, 23170, 18918, 16384, 14654, 13377, 12385, 11585, 10922, 10362, 9880,
                                               9459, 9088, 8757, 8460, 8192, 7947, 7723, 7517, 7327, 7150, 6986, 6832,
                                               6689, 6553, 6426, 6306, 6192, 6085, 5982, 5885, 5792, 5704, 5619, 5539,
                                               5461, 5387, 5316, 5247, 5181, 5117, 5056, 4997, 4940, 4885, 4831, 4780,
                                               4730};



static int16_t snd_comb[2][WT_MIPS][WT_N] __attribute__((section(".pool")));   /* the mixed tables, double-buffered */


/* ------------------------------------------------------- main-loop side --- */
/* the four waves summed into one table per mip, in the buffer the ISR is not reading; the levels (0..65535 = 0..100 %)
 * add up to at most 100 % (a mix above that is scaled down, so turning a second wave up never clips) */
static void snd_mix_build(uint32_t buf, const uint16_t *lv)
{
    int32_t g[NWAVES];
    uint32_t w, m, i, sum = 0;
    for (w = 0; w < NWAVES; w++)
        sum += lv[w];
    for (w = 0; w < NWAVES; w++)                 /* Q15 */
        g[w] = (int32_t)((uint32_t)lv[w] * 32768u / (sum > 65535u ? sum : 65535u));
    for (m = 0; m < WT_MIPS; m++)
        for (i = 0; i < WT_N; i++) {
            int32_t s = 0;
            for (w = 0; w < NWAVES; w++)
                s += WT[w][m][i] * g[w];
            s >>= 15;
            snd_comb[buf][m][i] = (int16_t)(s > 32767 ? 32767 : s < -32767 ? -32767 : s);
        }
}

/* the waves' levels now: a knob's (0..100 %), or its LFO's whole range while that runs (main loop: advanced by the
 * time since the last frame) */
static lfo_t snd_wlfo[NWAVES];
static uint16_t snd_level[NWAVES];               /* what the last build used (the screen, the tests) */

static void snd_levels(uint16_t *lv)
{
    static uint32_t last_ms;
    uint32_t w, dt = fm1_ms - last_ms, samples;
    last_ms = fm1_ms;
    samples = (dt > 1000u ? 1000u : dt) * (FS / 1000u) + (dt > 1000u ? 1000u : dt) / 10u;   /* 44.1 a ms */
    for (w = 0; w < NWAVES; w++)
        lv[w] = set.wlfo_rate[w] && set.wlfo_rate[w] <= BEAT_MAX
                    ? (uint16_t)lfo_step(&snd_wlfo[w], set.wlfo_rate[w], LFO_SINE, samples)
                    : (uint16_t)((uint32_t)(set.mix[w] > MIX_MAX ? MIX_MAX : set.mix[w]) * 65535u / MIX_MAX);
}

/* a new mix: built into the free buffer and handed over (at most one hand-over in flight); 1 = done or nothing to do,
 * 0 = the last one is not taken yet (call again next frame) */
static int snd_mix_update(void)
{
    static uint8_t built;
    uint16_t lv[NWAVES];
    uint32_t w, b;
    int same = built;
    if (snd.comb_req)                            /* (the LFOs wait too: their next frame catches up) */
        return 0;
    snd_levels(lv);
    for (w = 0; w < NWAVES; w++)
        same &= snd_level[w] == lv[w];
    if (same)
        return 1;
    b = built ? 1u - snd.cur : 0u;               /* boot: buffer 0, before the audio starts */
    snd_mix_build(b, lv);
    for (w = 0; w < NWAVES; w++)
        snd_level[w] = lv[w];
    if (!built) {
        snd.cur = (uint8_t)b;
        built = 1;
    } else
        snd.comb_req = (uint8_t)(b + 1u);
    return 1;
}

static int snd_request(int32_t cmd)              /* a toggle (a step) or CMD_ALL_OFF; 0 = the ring is full */
{
    uint8_t h = snd.rq_head, nh = (uint8_t)((h + 1u) % RQ_N);
    if (nh == snd.rq_tail)
        return 0;
    snd.rq[h] = (int8_t)cmd;
    snd.rq_head = nh;
    return 1;
}

/* ------------------------------------------------------------ ISR side --- */
static uint32_t snd_rand(void)                   /* xorshift32 */
{
    uint32_t x = snd.rng ? snd.rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return snd.rng = x;
}

static __attribute__((noinline)) void voice_start(uint32_t j, int32_t id)   /* a silent voice takes a step */
{
    voice_t *v = &snd.v[j];
    v->id = (int8_t)id;
    v->inc = STEP_INC[id - STEP_LO];
    v->ph[0] = v->ph[1] = v->ph[2] = 0;          /* in phase: at BEAT OFF the three are one tone */
    v->env = 0;
    v->gprev = 0;
    v->held = 1;
    v->fast = 0;
    v->pending = 0;
    v->seq = ++snd.seq;
}

static __attribute__((noinline)) void snd_toggle(int32_t id)
{
    uint32_t j, best = NV;
    int32_t lo;
    if (id < STEP_LO || id > STEP_HI)
        return;
    for (j = 0; j < NV; j++) {                   /* latched: release it; a step waiting for a voice: forget it */
        voice_t *v = &snd.v[j];
        if (v->held && v->id == id) {
            v->held = 0;
            return;
        }
        if (v->pending && v->pend == id) {
            v->pending = 0;
            return;
        }
    }
    for (j = 0; j < NV; j++)                     /* still fading out: latch it again from where it is */
        if (!snd.v[j].held && snd.v[j].env && snd.v[j].id == id && !snd.v[j].pending) {
            snd.v[j].held = 1;
            snd.v[j].fast = 0;
            snd.v[j].seq = ++snd.seq;
            return;
        }
    for (j = 0; j < NV; j++)                     /* a silent voice */
        if (!snd.v[j].held && !snd.v[j].env && !snd.v[j].pending) {
            voice_start(j, id);
            return;
        }
    lo = ENV_ONE + 1;                            /* the quietest fading voice */
    for (j = 0; j < NV; j++)
        if (!snd.v[j].held && !snd.v[j].pending && snd.v[j].env < lo) {
            lo = snd.v[j].env;
            best = j;
        }
    if (best == NV) {                            /* every voice latched: the oldest goes */
        uint32_t old = 0xFFFFFFFFu;
        for (j = 0; j < NV; j++)
            if (!snd.v[j].pending && snd.v[j].seq < old) {
                old = snd.v[j].seq;
                best = j;
            }
        if (best == NV)
            return;                              /* every voice already waits for a step */
        snd.pub_steals++;
    }
    snd.v[best].held = 0;
    snd.v[best].pend = (int8_t)id;               /* a quick fade, then the new step (snd_control) */
    snd.v[best].pending = 1;
}

static __attribute__((noinline)) void snd_shed_drone(void)   /* too much load: the oldest drone fades out fast */
{
    uint32_t j, best = NV, old = 0xFFFFFFFFu;
    int32_t hi = 0;
    for (j = 0; j < NV; j++)
        if (snd.v[j].held && snd.v[j].seq < old) {
            old = snd.v[j].seq;
            best = j;
        }
    if (best == NV)                              /* none latched: the loudest still fading out */
        for (j = 0; j < NV; j++)
            if (!snd.v[j].held && !snd.v[j].fast && snd.v[j].env > hi) {
                hi = snd.v[j].env;
                best = j;
            }
    if (best == NV)
        return;
    snd.v[best].held = 0;
    snd.v[best].fast = 1;
    snd.pub_sheds++;
}

static __attribute__((noinline)) void snd_shed(void)   /* too much load: fewer grains first (a sound), else a drone */
{
    uint32_t i;
    if (snd.src == SRC_SYNTH || snd.cap <= NG_MIN) {
        snd_shed_drone();
        return;
    }
    snd.cap = snd.cap > NG_MIN + 4u ? snd.cap - 4u : NG_MIN;
    for (i = snd.cap; i < NG; i++)               /* the grains above the cap end now */
        snd.g[i].on = 0;
    snd.cap_t = 0;
    snd.pub_gsheds++;
}

static __attribute__((noinline)) void snd_silence(void)
{
    uint32_t j;
    for (j = 0; j < NV; j++) {
        snd.v[j].env = snd.v[j].gprev = 0;
        snd.v[j].held = 0;
        snd.v[j].pending = 0;
        snd.pub_state[j] = snd.pub_lvl[j] = 0;
    }
    snd.v[NV].env = snd.v[NV].gprev = 0;         /* the pulse: silent, its period from the start */
    for (j = 0; j < NG; j++)
        snd.g[j].on = 0;
    snd.pu_t = 0;
    snd.pub_pulse = 0;
    snd.f_ic1[0] = snd.f_ic1[1] = snd.f_ic2[0] = snd.f_ic2[1] = 0;
    rv_clear();
    snd.rq_tail = snd.rq_head;                   /* requests made before the stop are void */
}

static void snd_requests(void)                   /* at a block's start: what the main loop asked */
{
    if (snd.stop_req) {
        snd.stop_req = 0;
        snd_silence();
        return;
    }
    if (snd.comb_req) {
        snd.cur = (uint8_t)(snd.comb_req - 1u);
        snd.comb_req = 0;
    }
    while (snd.rq_tail != snd.rq_head) {
        int32_t c = snd.rq[snd.rq_tail];
        snd.rq_tail = (uint8_t)((snd.rq_tail + 1u) % RQ_N);
        if (c == CMD_SHED)
            snd_shed();
        else if (c == CMD_ALL_OFF) {
            uint32_t j;
            for (j = 0; j < NV; j++) {
                snd.v[j].held = 0;
                snd.v[j].pending = 0;
            }
        } else
            snd_toggle(c);
    }
}

/* the pulse, once a block: a gate open for pu_len % of each period, its own fade (not FADE), its note set at each
 * period's start (a turned NOTE knob waits for the next pulse); OFF: its last pulse fades out */
static __attribute__((noinline)) void snd_pulse(voice_t *v)
{
    uint32_t per = PU_PERIOD_MS[set.pu_speed < PU_SPEED_N ? set.pu_speed : 0u];
    int32_t e = v->env, stepf = (int32_t)(ENV_PER_MS / PU_FADE_MS[set.pu_fade < PU_FADE_N ? set.pu_fade : 0u]);
    int open = 0;
    if (per) {
        uint32_t blocks = per * 1378u / 1000u;   /* 1378.125 blocks a second */
        if (snd.pu_t >= blocks)
            snd.pu_t = 0;
        if (snd.pu_t == 0u) {                    /* a new pulse: its note now */
            int32_t id = set.pu_note;
            id = id > PU_NOTE_MAX ? PU_NOTE_MAX : id < -PU_NOTE_MAX ? -PU_NOTE_MAX : id;
            v->inc = STEP_INC[id - STEP_LO];
            v->id = (int8_t)id;                  /* (the grains' pitch, with a sound) */
            if (!e)
                memset(v->ph, 0, sizeof v->ph);
        }
        open = snd.pu_t < blocks * (set.pu_len <= 100u ? set.pu_len : 100u) / 100u;
        snd.pu_t++;
    } else
        snd.pu_t = 0;                            /* SPEED from OFF: the first pulse at once */
    e += open ? stepf : -stepf;
    v->env = e > ENV_ONE ? ENV_ONE : e < 0 ? 0 : e;
    snd.pub_pulse = (uint8_t)open;
}

static void snd_control(voice_t *v, uint32_t j, int32_t step)   /* once per block: the envelope */
{
    int32_t e = v->env;
    if (v->held) {
        e += step;
        if (e > ENV_ONE)
            e = ENV_ONE;
    } else if (e) {
        e -= v->pending || v->fast ? (int32_t)(ENV_PER_MS / STEAL_MS) : step;
        if (e < 0)
            e = 0;
    }
    v->env = e;
    if (!e)
        v->fast = 0;
    if (!e && v->pending && !v->held)  /* the stolen voice is silent: its new step starts */
        voice_start(j, v->pend);
    snd.pub_id[j] = v->id;
    snd.pub_state[j] = v->held ? 2u : v->env ? 1u : 0u;
    snd.pub_lvl[j] = (uint8_t)(v->env >> 16);
}

/* a new grain: a sounding voice at random for its pitch and level, a place near the reading position */
static __attribute__((noinline)) void snd_spawn(uint32_t len, uint32_t s, uint32_t e, uint32_t lo, uint32_t hi)
{
    uint32_t j, nv = 0, pick, gi, ratio, travel, pos;
    uint8_t cand[NV + 1u];
    int32_t inc, e15, amp, pan;
    grain_t *g;
    for (j = 0; j <= NV; j++)                    /* the drones and the pulse (v[NV]): the grains take their pitches */
        if (snd.v[j].env)
            cand[nv++] = (uint8_t)j;
    if (!nv)
        return;
    for (gi = 0; gi < snd.cap && snd.g[gi].on; gi++)
        ;
    if (gi >= snd.cap)
        return;                                  /* all grains busy: this one is skipped */
    pick = cand[snd_rand() % nv];
    e15 = snd.v[pick].env >> 9;
    amp = (int32_t)(((e15 * e15) >> 15) * DENS_G[set.g_dens <= G_DENS_MAX ? set.g_dens : 1u] >> 15);
    if (!amp)
        return;
    ratio = STEP_RATIO[snd.v[pick].id - STEP_LO];
    if (set.g_detune) {                          /* +- DETUNE cents (a straight line: close enough within 100 c) */
        int32_t r = (int32_t)(snd_rand() >> 17) - 16384;   /* -16384..16383 */
        ratio = (uint32_t)((uint64_t)ratio * (uint32_t)(65536 + ((r * (int32_t)set.g_detune * CENT_Q16) >> 14)) >> 16);
    }
    inc = (int32_t)((C4_INC * (uint64_t)ratio) >> 16);
    if (inc < 1)
        inc = 1;
    /* source samples the grain passes: its window ends a little after len (wstep rounds down), hence len + len / 64 */
    travel = (uint32_t)(((uint64_t)(len + (len >> 6) + 4u) * (uint32_t)inc) >> POS_Q) + 2u;
    if (travel + 2u >= hi - lo)                  /* (a grain longer than its sound: skipped) */
        return;
    pos = snd.head >> POS_Q;
    if (set.g_jitter) {                          /* +- JITTER % of the window's half */
        int32_t half = (int32_t)((e - s) / 2u * set.g_jitter / 100u);
        pos += (uint32_t)((int32_t)(snd_rand() % (uint32_t)(2 * half + 1)) - half);
        if ((int32_t)pos < (int32_t)s)
            pos += e - s;
        if (pos >= e)
            pos -= e - s;
    }
    if (set.g_rev && snd_rand() % 100u < set.g_rev) {
        inc = -inc;
        if (pos < lo + travel)                   /* backwards: room behind it, in its sound */
            pos = lo + travel;
    } else if (pos + travel >= hi - 2u)          /* forwards: room ahead (and for the interpolation's x1) */
        pos = hi - 2u - travel;
    g = &snd.g[gi];
    g->pos = pos << POS_Q;
    g->inc = inc;
    g->tw = 0;
    g->wstep = (HANN_N << 16) / len;
    g->win = WIN[set.g_shape < WIN_SHAPES ? set.g_shape : 0u];
    g->amp = amp;
    pan = set.g_spread ? (int32_t)((snd_rand() >> 17) % 32768u) - 16384 : 0;   /* -16384..16383 */
    pan = pan * (int32_t)set.g_spread / 100;
    g->gl = 23170 - (pan * 23170 >> 14);         /* (straight, -3 dB in the middle) */
    g->gr = 23170 + (pan * 23170 >> 14);
    g->on = 1;
    snd.pub_spawned++;
}

static __attribute__((noinline)) void snd_grains(int32_t *l, int32_t *r, uint32_t n)   /* every grain, a block */
{
    uint32_t k, live = 0;
    for (k = 0; k < NG; k++) {
        grain_t *g = &snd.g[k];
        uint32_t i, pos, tw;
        int32_t a, gl, gr;
        const int16_t *win;
        if (!g->on)
            continue;
        pos = g->pos;
        tw = g->tw;
        a = g->amp;
        gl = g->gl;
        gr = g->gr;
        win = g->win;
        for (i = 0; i < n; i++) {
            uint32_t q = pos >> POS_Q;
            int32_t x0 = MULAW[SMP[q] + 128], x1 = MULAW[SMP[q + 1u] + 128], s;
            s = x0 + (((x1 - x0) * (int32_t)(pos & ((1u << POS_Q) - 1u))) >> POS_Q);
            s = (s * win[tw >> 16] >> 15) * a >> 15;
            l[i] += s * gl >> 15;
            r[i] += s * gr >> 15;
            pos += (uint32_t)g->inc;
            tw += g->wstep;
            if (tw >= (HANN_N << 16)) {          /* its window is over */
                g->on = 0;
                break;
            }
        }
        g->pos = pos;
        g->tw = tw;
        live += g->on;
    }
    snd.pub_grains = live;
}

/* the window START..END of sound k, in samples of SMP[] (at least a grain's worth; START after END: the same, swapped),
 * and the sound's own bounds *lo..*hi: a grain never reads outside them. The main loop may change START, END at any
 * time (single aligned words): each is checked here, so a mix of old and new is safe */
static void snd_window(uint32_t k, uint32_t *s, uint32_t *e, uint32_t *lo, uint32_t *hi)
{
    uint32_t len = SMP_LEN[k];
    uint32_t a = set.p_start[k] <= len ? set.p_start[k] : 0u;
    uint32_t b = set.p_end[k] <= len ? set.p_end[k] : len;
    *lo = SMP_OFF[k];
    *hi = SMP_OFF[k] + len;
    if (a > b) {
        uint32_t t = a;
        a = b;
        b = t;
    }
    if (b - a < 256u) {                          /* (a window narrower than 23 ms: 23 ms; every sound has 512) */
        b = a + 256u < len ? a + 256u : len;
        a = b - 256u;
    }
    *s = *lo + a;
    *e = *lo + b;
}

/* the sampler, a block: the reading position (SCAN % of real time through START..END), new grains (one every SIZE /
 * DENSITY), every grain into l, r */
static __attribute__((noinline)) void snd_sampler(int32_t *l, int32_t *r, uint32_t n)
{
    uint32_t s, e, lo, hi, len, iv, spawned = 0;
    if (snd.cap < NG && ++snd.cap_t >= CAP_UP_BLOCKS) {   /* shedding wears off */
        snd.cap++;
        snd.cap_t = 0;
    }
    snd_window(snd.src - 1u, &s, &e, &lo, &hi);
    snd.head += (uint32_t)G_SCAN_PCT[set.g_scan < G_SCAN_N ? set.g_scan : 0u] * n * C4_INC / 100u;
    if ((snd.head >> POS_Q) < s || (snd.head >> POS_Q) >= e)
        snd.head = (s + ((snd.head >> POS_Q) >= e ? ((snd.head >> POS_Q) - e) % (e - s) : 0u)) << POS_Q;
    snd.pub_head = (snd.head >> POS_Q) - lo;     /* in the sound's samples */
    len = (uint32_t)G_SIZE_MS[set.g_size < G_SIZE_N ? set.g_size : 0u] * 441u / 10u;
    iv = len / (set.g_dens >= 1u && set.g_dens <= G_DENS_MAX ? set.g_dens : 1u);
    snd.acc += n;
    while (snd.acc >= iv && spawned < SPAWN_MAX) {
        snd.acc -= iv;
        snd_spawn(len, s, e, lo, hi);
        spawned++;
    }
    if (snd.acc > iv)                            /* (more than SPAWN_MAX due: the rest is dropped) */
        snd.acc = iv;
    snd_grains(l, r, n);
}

/* a source change, a block at a time (rare): the one sounding fades out, then the new one starts and fades in */
static __attribute__((noinline)) void snd_source(uint32_t want)
{
    uint32_t j;
    if (want != snd.src) {
        snd.src_g -= XF_STEP;
        if (snd.src_g <= 0) {
            snd.src_g = 0;
            snd.src = (uint8_t)want;
            for (j = 0; j < NG; j++)             /* the old sound's grains end (silent now) */
                snd.g[j].on = 0;
            snd.head = 0;                        /* (outside any window: the new sound's START) */
            snd.acc = 0;
        }
    } else
        snd.src_g = snd.src_g + XF_STEP > XF_ONE ? XF_ONE : snd.src_g + XF_STEP;
}

/* the source crossfade over a block: a ramp from x0 to x1 (Q15) */
static __attribute__((noinline)) void snd_xfade(int32_t *l, int32_t *r, uint32_t n, int32_t x0, int32_t x1)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t g = x0 + ((x1 - x0) * (int32_t)i >> 5);   /* (CTL = 32) */
        l[i] = (int32_t)((int64_t)l[i] * g >> 15);
        r[i] = (int32_t)((int64_t)r[i] * g >> 15);
    }
}

static __attribute__((noinline)) void snd_filter(int32_t *x, uint32_t n, uint32_t ch, const int32_t *a)
{                                                /* the ZDF state-variable low-pass, in place */
    int32_t ic1 = snd.f_ic1[ch], ic2 = snd.f_ic2[ch];
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t v3 = x[i] - ic2;
        int32_t v1 = (int32_t)(((int64_t)a[0] * ic1 + (int64_t)a[1] * v3) >> 16);
        int32_t v2 = ic2 + (int32_t)(((int64_t)a[1] * ic1 + (int64_t)a[2] * v3) >> 16);
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        x[i] = v2;
    }
    snd.f_ic1[ch] = ic1;
    snd.f_ic2[ch] = ic2;
}

/* the filter LFO, once a block: its value (0..65535, LOW .. HIGH), the cutoff on the PRESETS scale in 1/256 steps,
 * the coefficients between the two nearest entries (the scale is exponential in Hz: a straight line is a smooth sweep) */
static __attribute__((noinline)) void snd_lfo_coef(int32_t *a, uint32_t n)
{
    uint32_t k, m;
    int32_t u, pos, lo = set.lfo_lo, hi = set.lfo_hi, f;
    u = (int32_t)lfo_step(&snd.flfo, set.lfo_rate, set.lfo_shape, n);
    lo = lo > FILT_OPEN ? FILT_OPEN : lo;
    hi = hi > FILT_OPEN ? FILT_OPEN : hi;
    pos = (lo << 8) + (int32_t)(((int64_t)(hi - lo) * u) >> 8);   /* 1/256 steps of the scale */
    k = (uint32_t)pos >> 8;
    f = pos & 255;
    for (m = 0; m < 3u; m++)
        a[m] = k >= FILT_N - 1u ? FILT_A[FILT_N - 1u][m]
                                : FILT_A[k][m] + ((FILT_A[k + 1u][m] - FILT_A[k][m]) * f >> 8);
}

static inline int32_t soft(int32_t x)            /* the limiter: SOFT, interpolated, odd */
{
    uint32_t a = (uint32_t)(x < 0 ? -x : x), k = a >> SOFT_SHIFT;
    int32_t y;
    if (k >= SOFT_N)
        y = SOFT[SOFT_N];
    else
        y = SOFT[k] + (((SOFT[k + 1u] - SOFT[k]) * (int32_t)(a & ((1u << SOFT_SHIFT) - 1u))) >> SOFT_SHIFT);
    return x < 0 ? -y : y;
}

static void app_audio(int32_t *out, uint32_t n)
{
    int32_t l[CTL], r[CTL];
    uint32_t i, j, pkt, dh, ms;
    int32_t g0, g1, step, x0;
    uint32_t want;
    while (midi_in_take(&pkt, 0))                /* no MIDI in (docs/SPEC.md): drained so the ring never fills */
        ;
    snd_requests();
    if (n > CTL)
        n = CTL;
    for (i = 0; i < n; i++)
        l[i] = r[i] = 0;
    ms = FADE_MS[set.fade < FADE_N ? set.fade : 0];
    step = (int32_t)(ENV_PER_MS / ms);           /* one divide a block */
    if (step < 1)
        step = 1;
    dh = RATE_INC[set.beat <= BEAT_MAX ? set.beat : 0u];
    /* the source: a change fades the one sounding out, then the new one in (the latched voices keep sounding) */
    want = set.source <= SMP_SOUNDS ? set.source : SRC_SYNTH;
    x0 = snd.src_g;
    if (want != snd.src || snd.src_g < XF_ONE)
        snd_source(want);
    for (j = 0; j <= NV; j++) {                  /* the 27 drones, then the pulse */
        voice_t *v = &snd.v[j];
        uint32_t inc0, inc1, inc2, m, ph0, ph1, ph2;
        int32_t e15, g, gt, dg, gl, gr;
        const int16_t *t;
        if (j < NV)
            snd_control(v, j, step);
        else
            snd_pulse(v);
        if (snd.src != SRC_SYNTH) {              /* a sound: the voices give the grains their pitch and level */
            v->gprev = 0;
            continue;
        }
        e15 = v->env >> 9;                       /* Q15 */
        g = (int32_t)(((e15 * e15) >> 15) * VOICE_Q15 >> 15);
        if (!g && !v->gprev)
            continue;
        inc0 = v->inc - dh;
        inc1 = v->inc;
        inc2 = v->inc + dh;
        for (m = 0; m < WT_MIPS - 1u && MIP_TOP_INC[m] < inc2; m++)
            ;
        t = snd_comb[snd.cur][m];
        gt = g;
        dg = (gt - v->gprev) / (int32_t)CTL;     /* (CTL: a power of two, a shift) */
        g = v->gprev;
        gl = j < NV ? PAN_L[j] : 23170;          /* the pulse in the middle */
        gr = j < NV ? PAN_R[j] : 23170;
        ph0 = v->ph[0];
        ph1 = v->ph[1];
        ph2 = v->ph[2];
#define WT_READ(ph) ({ uint32_t q_ = (ph) >> (32u - WT_BITS); int32_t a_ = t[q_], b_ = t[(q_ + 1u) & (WT_N - 1u)]; \
                       a_ + (((b_ - a_) * (int32_t)(((ph) >> (16u - WT_BITS)) & 0xFFFFu)) >> 16); })
        for (i = 0; i < n; i++) {
            int32_t s = WT_READ(ph0) + WT_READ(ph1) + WT_READ(ph2);
            ph0 += inc0;
            ph1 += inc1;
            ph2 += inc2;
            g += dg;
            s = (s * THIRD_Q15 >> 15) * g >> 15; /* the three's average, then the gain */
            l[i] += s * gl >> 15;
            r[i] += s * gr >> 15;
        }
#undef WT_READ
        v->ph[0] = ph0;
        v->ph[1] = ph1;
        v->ph[2] = ph2;
        v->gprev = gt;                           /* (the ramp's rounding never accumulates) */
    }
    if (snd.src != SRC_SYNTH)
        snd_sampler(l, r, n);
    if (x0 != XF_ONE || snd.src_g != XF_ONE)     /* crossfading (rare: 128 blocks a switch) */
        snd_xfade(l, r, n, x0, snd.src_g);
    if (set.lfo_rate && set.lfo_rate <= BEAT_MAX) {
        int32_t a[3];
        snd_lfo_coef(a, n);
        snd_filter(l, n, 0, a);
        snd_filter(r, n, 1, a);
    } else if (set.filter < FILT_OPEN) {
        snd_filter(l, n, 0, FILT_A[set.filter]);
        snd_filter(r, n, 1, FILT_A[set.filter]);
    }
    rv_render(l, r, l, r, n, (int32_t)(set.rv_level <= 100u ? set.rv_level : 100u) * 256 / 100, set.rv_decay,
              set.rv_tone, set.rv_pre);          /* always running: its tail stays continuous when the level moves */
    g0 = snd.g_last;
    g1 = snd.gain_q8;
    snd.g_last = g1;
    for (i = 0; i < n; i++) {
        int32_t g = (g0 * (int32_t)(CTL - i) + g1 * (int32_t)i) >> 5;
        out[2u * i] = soft(l[i] * g >> 8);
        out[2u * i + 1u] = soft(r[i] * g >> 8);
    }
    snd.pub_blocks++;
}

static void app_audio_stop(void) { snd.stop_req = 1; }
