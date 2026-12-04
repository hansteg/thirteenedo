/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Hans Tammen */
/* The audio ISR (docs/SPEC.md "The sound"): 27 latched drone voices (NV, one for every key) in 13EDO around C4 = 261.63 Hz.
 *
 * Each voice is a fundamental and four overtones. The fundamental: an interpolating wavetable oscillator on the 13EDO
 * pitch, reading the wave mix (KNOB 1..4) summed once in the main loop into one band-limited table per mip level
 * (snd_mix_build), double-buffered and handed to the ISR at a block's start, so the mix costs nothing per sample; the
 * voice picks its mip from its increment (no harmonic above 19 kHz). The overtones: pure sines (OV_SIN, 4096 points,
 * no interpolation: half the work, the error ~ -62 dB) OV_STEP 13EDO steps
 * above (EDIT), at their levels (GLO, or their LFOs: the main loop's snd_ov_update), odd ones b Hz up and even ones b
 * Hz down (b from ALGORITHM): they beat against the fundamental's own harmonics and each other. An overtone at 0 %
 * costs nothing; one above 18 kHz is muted (no aliasing).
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
#define OV_SUM_MAX 49152          /* the fundamental and the overtones together at most 1.5 (Q15): above, all scaled */

typedef struct {
    uint32_t ph[1 + NOV];        /* the fundamental's and the overtones' phases, Q32 */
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
    voice_t v[NV];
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
    volatile int32_t fund_g;     /* main loop -> ISR: the fundamental's gain, Q15 (snd_ov_update) */
    volatile int32_t ov_g[NOV];  /* main loop -> ISR: each overtone's gain, Q15, 0 = off */
    volatile int8_t pub_id[NV];  /* ISR -> main loop: each voice's step */
    volatile uint8_t pub_state[NV];   /* 0 silent, 1 fading out, 2 latched */
    volatile uint8_t pub_lvl[NV];     /* its level, 0..255 */
    volatile uint32_t pub_steals;     /* latched drones taken for new ones since boot */
    volatile uint32_t pub_sheds;      /* drones dropped for the CPU since boot */
    volatile uint32_t pub_blocks;     /* blocks rendered since boot (the tests) */
} snd = {.gain_q8 = 256, .fund_g = 32768};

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
                    ? (uint16_t)lfo_step(&snd_wlfo[w], set.wlfo_rate[w], set.wlfo_shape[w], samples)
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

/* the overtones' levels now (GLO, or their LFOs' 0..100 % while those run) as gains for the ISR, the fundamental's
 * with them: together at most OV_SUM_MAX (all scaled down above: more overtones never clip) */
static lfo_t snd_olfo[NOV];
static uint16_t snd_ov_level[NOV];               /* 0..65535 (the screen, the tests) */

static void snd_ov_update(void)
{
    static uint32_t last_ms;
    uint32_t k, dt = fm1_ms - last_ms, samples, total = 32768u, scale = 32768u;
    int32_t g[NOV];
    last_ms = fm1_ms;
    dt = dt > 1000u ? 1000u : dt;
    samples = dt * (FS / 1000u) + dt / 10u;
    for (k = 0; k < NOV; k++) {
        uint32_t lv = set.ov_lfo_rate[k] && set.ov_lfo_rate[k] <= BEAT_MAX
                          ? lfo_step(&snd_olfo[k], set.ov_lfo_rate[k], set.ov_lfo_shape[k], samples)
                          : (uint32_t)(set.ov_level[k] > 100u ? 100u : set.ov_level[k]) * 65535u / 100u;
        snd_ov_level[k] = (uint16_t)lv;
        g[k] = (int32_t)(lv * 32768u / 65535u);
        total += (uint32_t)g[k];
    }
    if (total > OV_SUM_MAX)
        scale = OV_SUM_MAX * 32768u / total;
    snd.fund_g = (int32_t)scale;
    for (k = 0; k < NOV; k++)
        snd.ov_g[k] = (int32_t)((uint32_t)g[k] * scale >> 15);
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
static __attribute__((noinline)) void voice_start(uint32_t j, int32_t id)   /* a silent voice takes a step */
{
    voice_t *v = &snd.v[j];
    v->id = (int8_t)id;
    v->inc = STEP_INC[id - STEP_LO];
    memset(v->ph, 0, sizeof v->ph);              /* all in phase */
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

static __attribute__((noinline)) void snd_shed(void)   /* too much load: the oldest drone fades out fast */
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

static __attribute__((noinline)) void snd_silence(void)
{
    uint32_t j;
    for (j = 0; j < NV; j++) {
        snd.v[j].env = snd.v[j].gprev = 0;
        snd.v[j].held = 0;
        snd.v[j].pending = 0;
        snd.pub_state[j] = snd.pub_lvl[j] = 0;
    }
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
    int32_t g0, g1, step;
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
    {
        int32_t fg = snd.fund_g, og[NOV];
        uint32_t k, ost[NOV];
        for (k = 0; k < NOV; k++) {              /* once a block: torn reads impossible, steps of 0.7 ms inaudible */
            og[k] = snd.ov_g[k];
            ost[k] = set.ov_step[k] <= OV_STEP_MAX ? set.ov_step[k] : 0u;
        }
        for (j = 0; j < NV; j++) {
            voice_t *v = &snd.v[j];
            uint32_t m, na = 0, ph = v->ph[0], inc = v->inc;
            uint32_t p0 = 0, p1 = 0, p2 = 0, p3 = 0, i0 = 0, i1 = 0, i2 = 0, i3 = 0, slot[NOV];
            int32_t e15, g, gt, dg, gl, gr, g0 = 0, g1 = 0, g2 = 0, g3 = 0;
            const int16_t *t;
            snd_control(v, j, step);
            e15 = v->env >> 9;                   /* Q15 */
            g = (int32_t)(((e15 * e15) >> 15) * VOICE_Q15 >> 15);
            if (!g && !v->gprev)
                continue;
            for (m = 0; m < WT_MIPS - 1u && MIP_TOP_INC[m] < inc; m++)
                ;
            t = snd_comb[snd.cur][m];
            /* the overtones that sound this block, packed into the first na of (p, i, g) */
            for (k = 0; k < NOV; k++) {
                uint32_t oi = (uint32_t)((uint64_t)inc * OV_RATIO[ost[k]] >> 16);
                oi = k & 1u ? oi - dh : oi + dh; /* overtones 1, 3 (k = 0, 2) up, 2, 4 down */
                if (!og[k] || oi > OV_INC_MAX)
                    continue;
                slot[na] = k;
                switch (na++) {
                case 0: p0 = v->ph[1u + k]; i0 = oi; g0 = og[k]; break;
                case 1: p1 = v->ph[1u + k]; i1 = oi; g1 = og[k]; break;
                case 2: p2 = v->ph[1u + k]; i2 = oi; g2 = og[k]; break;
                default: p3 = v->ph[1u + k]; i3 = oi; g3 = og[k]; break;
                }
            }
            gt = g;
            dg = (gt - v->gprev) / (int32_t)CTL; /* (CTL: a power of two, a shift) */
            g = v->gprev;
            gl = PAN_L[j];
            gr = PAN_R[j];
            /* one pass: the fundamental (interpolated), the overtones (OV_SIN, a read each), the gain, the pan */
#define FUND() ({ uint32_t q_ = ph >> (32u - WT_BITS); int32_t a_ = t[q_], b_ = t[(q_ + 1u) & (WT_N - 1u)]; ph += inc; \
                  (a_ + (((b_ - a_) * (int32_t)((ph - inc) >> (16u - WT_BITS) & 0xFFFFu)) >> 16)) * fg >> 15; })
#define OV(n) (s += OV_SIN[p##n >> (32u - OV_SIN_BITS)] * g##n >> 15, p##n += i##n)
#define OUT() (g += dg, s = s * g >> 15, l[i] += s * gl >> 15, r[i] += s * gr >> 15)
            switch (na) {
            case 0: for (i = 0; i < n; i++) { int32_t s = FUND(); OUT(); } break;
            case 1: for (i = 0; i < n; i++) { int32_t s = FUND(); OV(0); OUT(); } break;
            case 2: for (i = 0; i < n; i++) { int32_t s = FUND(); OV(0); OV(1); OUT(); } break;
            case 3: for (i = 0; i < n; i++) { int32_t s = FUND(); OV(0); OV(1); OV(2); OUT(); } break;
            default: for (i = 0; i < n; i++) { int32_t s = FUND(); OV(0); OV(1); OV(2); OV(3); OUT(); } break;
            }
#undef FUND
#undef OV
#undef OUT
            v->ph[0] = ph;
            if (na > 0u) v->ph[1u + slot[0]] = p0;
            if (na > 1u) v->ph[1u + slot[1]] = p1;
            if (na > 2u) v->ph[1u + slot[2]] = p2;
            if (na > 3u) v->ph[1u + slot[3]] = p3;
            v->gprev = gt;                       /* (the ramp's rounding never accumulates) */
        }
    }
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
