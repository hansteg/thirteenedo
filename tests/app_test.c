/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 M-Vave-OP1 contributors
 * Copyright (C) 2026 Hans Tammen */
/* Host test of Thirteen (firmware/app/) on the host platform (tests/host_platform.h): the screen (drawn, lazy, the
 * layout lint at the widest values), the controls of docs/SPEC.md's table, the LEDs, the settings record, and the
 * sound: the 13EDO pitches (C3, C4 = 261.63 Hz, C5 and a step), latch and release to exact silence, no clicks, the
 * wave mix, the twins' beating, the low-pass, 27 voices and one more, the limiter, load shedding, ALL OFF,
 * app_audio_stop. Screens in
 * build/shots/. Prove each new check can fail (break the code once, watch it go red).
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/app_test tests/app_test.c -lm
 *   build/host/app_test */
#include "host_platform.h"
#include <math.h>

static int failed;
static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

static void frames(uint32_t n)
{
    while (n--)
        host_frame();
}

static void press(uint32_t b)                    /* a tap: down one frame, up the next */
{
    host_press(b, 1);
    host_frame();
    host_press(b, 0);
    host_frame();
}

static void key(uint32_t k)                      /* a key tapped */
{
    fm1_in.notes |= 1u << k;
    host_frame();
    fm1_in.notes &= ~(1u << k);
    host_frame();
}

static void lint(const char *what)
{
    check(what, host_clipped == 0u);
    if (host_clipped)
        printf("  (%u, the last: %s)\n", host_clipped, host_clip_what);
    host_clipped = 0;
}

#define SEC 44100u
static int32_t buf[2 * (4 * SEC + CTL)];         /* up to 4 s, stereo (+ a block: render rounds up to whole blocks) */

static void render(uint32_t n)                   /* n frames (a multiple of CTL), the main loop every ~16 ms */
{
    uint32_t i;
    for (i = 0; i < n; i += 704u) {              /* 22 blocks = 16 ms */
        uint32_t m = n - i < 704u ? n - i : 704u;
        host_render(buf + 2u * i, m);
        host_frame();
    }
}

static int32_t peak(uint32_t from, uint32_t n)
{
    int32_t p = 0;
    uint32_t i;
    for (i = from; i < from + n; i++) {
        int32_t a = buf[2u * i] < 0 ? -buf[2u * i] : buf[2u * i];
        int32_t b = buf[2u * i + 1u] < 0 ? -buf[2u * i + 1u] : buf[2u * i + 1u];
        p = a > p ? a : p;
        p = b > p ? b : p;
    }
    return p;
}

static int32_t max_jump(uint32_t n)              /* the largest step between neighbouring samples (a click) */
{
    int32_t m = 0;
    uint32_t i;
    for (i = 1; i < n; i++) {
        int32_t d = buf[2u * i] - buf[2u * i - 2u];
        d = d < 0 ? -d : d;
        m = d > m ? d : m;
    }
    return m;
}

static double freq_of(uint32_t from, uint32_t n)   /* rising zero crossings, interpolated, left channel */
{
    double first = -1, last = -1;
    uint32_t i, c = 0;
    for (i = from + 1u; i < from + n; i++) {
        int32_t a = buf[2u * (i - 1u)], b = buf[2u * i];
        if (a < 0 && b >= 0) {
            double t = (double)(i - 1u) + (double)(-a) / (double)(b - a);
            if (first < 0)
                first = t;
            else
                c++;
            last = t;
        }
    }
    return c ? (double)c * SEC / (last - first) : 0;
}

static double hf(uint32_t from, uint32_t n)      /* high-frequency energy: the mean of the first difference */
{
    double s = 0;
    uint32_t i;
    for (i = from + 1u; i < from + n; i++)
        s += fabs((double)(buf[2u * i] - buf[2u * i - 2u]));
    return s / n;
}

static uint32_t held(void) { return voices_held(); }

static void quiet(void)                          /* every voice gone, the settings as at power-on */
{
    app_audio_stop();
    render(CTL);
    set_defaults();
    set.beat = 0;
    set.fade = 0;                                /* 0.1 s: the tests do not wait */
    set.rv_level = 0;                            /* dry: the pitch and silence checks (the reverb has its own) */
    host_frame();
    render(CTL * 4u);
}

/* ---------------------------------------------------------------- screen --- */
static void screen(void)
{
    host_boot();
    host_frame();
    check("boot: the power-on note (name and version)", msg_on());
    lint("boot: layout lint");
    host_png("build/shots/main.png");
    host_frame();
    check("lazy: nothing changed, nothing sent to the panel", host_blits == 0u);
    frames(200);
    check("the power-on note ends", !msg_on());

    host_turn(EN_K1, -50);
    host_turn(EN_K2, 30);
    host_turn(EN_K3, 10);
    host_turn(EN_K4, 99);
    host_frame();
    check("KNOB 1..4: sine 0, tri 60, saw 20, square 100 (2 % a detent, clamped)",
          set.mix[0] == 0u && set.mix[1] == 60u && set.mix[2] == 20u && set.mix[3] == 100u);
    check("KNOB 1..4: the bars redrawn", host_blits > 0u);
    host_turn(EN_SELECT, -99);
    host_turn(EN_ALGO, 99);
    host_turn(EN_PRESET, -200);
    host_frame();
    check("SELECT, ALGO, PRESETS clamped: 0.10 s, 4.00 Hz, 40 Hz",
          set.fade == 0u && set.beat == BEAT_MAX && set.filter == 0u);
    lint("layout lint at the edges");
    {
        static const uint8_t F[] = {3, 4, 9, 12, 21};
        uint32_t i;
        for (i = 0; i < sizeof F; i++) {         /* every kind of fade text, the widest filter texts */
            set.fade = F[i];
            set.filter = (uint8_t)(70u + i * 7u);
            host_frame();
        }
        lint("layout lint: fades 0.50 s .. 60 s, filters in kHz");
    }
    {
        char a[16], b[16], c[16], d[16];
        fmt_fade(a, 4);
        fmt_fade(b, 6);
        fmt_fade(c, 13);
        fmt_beat(d, rate_index(50));
        check("texts: \"0.75 s\", \"1.5 s\", \"10 s\", \"0.50 Hz\"",
              str_eq(a, "0.75 s") && str_eq(b, "1.5 s") && str_eq(c, "10 s") && str_eq(d, "0.50 Hz"));
        fmt_beat(a, 1);
        fmt_beat(b, BEAT_MAX);
        fmt_beat(c, 0);
        check("BEAT: from 0.01 Hz (one detent) to 4.00 Hz, OFF at 0",
              str_eq(a, "0.01 Hz") && str_eq(b, "4.00 Hz") && str_eq(c, "OFF"));
        check("BEAT: 0.01 Hz steps up to 0.10 Hz", RATE_CHZ[10] == 10u && RATE_CHZ[5] == 5u);
        fmt_filter(a, FILT_OPEN);
        fmt_filter(b, 0);
        fmt_chz(c, STEP_CHZ[0 - STEP_LO]);
        check("texts: \"OPEN\", \"40 Hz\", \"261.6 Hz\"", str_eq(a, "OPEN") && str_eq(b, "40 Hz") && str_eq(c, "261.6 Hz"));
    }
    press(B_OCTUP);
    press(B_OCTUP);
    press(B_OCTUP);
    check("OCT+: +2 at most", set.oct == 2);
    check("OCT+: its LED lit", host_led[panel.btn[B_OCTUP]] && !host_led[panel.btn[B_OCTDN]]);
    press(B_OCTDN);
    press(B_OCTDN);
    check("OCT-: back to 0", set.oct == 0);

    set_defaults();
    host_frame();
    key(13);
    key(16);
    render(SEC / 4u);
    host_frame();
    check("keys: two drones latched, the band says 2/8", held() == 2u);
    check("keys: their LEDs lit (and only theirs)", host_led[14u + 13u] && host_led[14u + 16u] && !host_led[14u + 14u]);
    check("HOME: lit while drones sound", host_led[panel.btn[B_HOME]]);
    lint("layout lint: playing");
    host_png("build/shots/playing.png");
}

/* ----------------------------------------------------------------- sound --- */
static void sound(void)
{
    double f;
    int32_t p;
    quiet();
    key(13);
    render(SEC / 2u);
    f = freq_of(SEC / 4u, SEC / 4u);
    check("key 13 at OCT 0: C4 = 261.63 Hz", fabs(f - 261.63) < 0.2);
    if (fabs(f - 261.63) >= 0.2)
        printf("  (%.3f Hz)\n", f);
    key(13);
    render(SEC / 2u);
    check("key 13 again: released to exact silence", peak(SEC / 4u, SEC / 4u) == 0 && held() == 0u);

    key(0);
    render(SEC / 2u);
    f = freq_of(SEC / 4u, SEC / 4u);
    check("key 0: C3 = 130.81 Hz (the lowest key)", fabs(f - 130.815) < 0.2);
    key(0);
    key(26);
    render(SEC / 2u);
    f = freq_of(SEC / 4u, SEC / 4u);
    check("key 26: C5 = 523.26 Hz (the highest key)", fabs(f - 523.26) < 0.3);
    key(26);
    key(14);
    render(SEC / 2u);
    f = freq_of(SEC / 4u, SEC / 4u);
    check("key 14: one 13EDO step above C4 (276.0 Hz, 92.3 cents)", fabs(f - 261.63 * pow(2, 1.0 / 13)) < 0.2);
    key(14);
    press(B_OCTUP);
    key(13);
    render(SEC / 2u);
    f = freq_of(SEC / 4u, SEC / 4u);
    check("OCT+ then key 13: C5", fabs(f - 523.26) < 0.3);
    check("C5 at OCT +1: key 13's LED lit", host_led[14u + 13u]);
    press(B_OCTDN);
    check("at OCT 0 key 13 is C4: its LED dark, C5 shows on key 26", !host_led[14u + 13u] && host_led[14u + 26u]);
    key(26);                                     /* releases C5 from OCT 0 */
    render(SEC / 2u);
    check("released from its own octave", held() == 0u && peak(SEC / 4u, SEC / 4u) == 0);

    /* fades: no click in, none out, at the shortest fade */
    key(13);
    render(SEC / 4u);
    check("fade in (0.1 s): no click", max_jump(SEC / 4u) < 1200);
    key(13);
    render(SEC / 4u);
    check("fade out (0.1 s): no click", max_jump(SEC / 4u) < 1200);
    set.fade = 9;                                /* 4 s */
    key(13);
    render(SEC);
    p = peak(SEC - 2048u, 2048u);
    render(SEC * 3u + SEC / 2u);
    check("fade in 4 s: still rising after 1 s, full after 4", p > 0 && p < peak(SEC * 3u, SEC / 2u) / 2);
    key(13);
    set.fade = 0;
    host_frame();
    render(SEC / 2u);

    /* the mix: sine only is the sine; two waves at 100 % are each scaled to half */
    check("mix: sine only -> the comb is the sine table", !memcmp(snd_comb[snd.cur][3], WT[W_SINE][3], sizeof WT[0][0]));
    set.mix[W_SAW] = 100;
    host_frame();
    render(CTL);
    host_frame();
    {
        uint32_t i;
        int ok = 1;
        for (i = 0; i < WT_N; i++)
            ok &= abs(snd_comb[snd.cur][2][i] - (WT[W_SINE][2][i] + WT[W_SAW][2][i]) / 2) <= 1;
        check("mix: sine + saw at 100 % each -> half each (never clips)", ok);
    }
    {   /* the saw's mips: no harmonic above 19 kHz for the highest pitch (C5 + 2 octaves = 2093 Hz: mip 6) */
        double e = 0, hfe = 0;
        uint32_t i, h;
        for (h = 10; h < 40; h++) {              /* the table's harmonic content above 19 kHz / 2093 Hz = 9 */
            double re = 0, im = 0;
            for (i = 0; i < WT_N; i++) {
                re += WT[W_SAW][6][i] * cos(2 * M_PI * h * i / WT_N);
                im += WT[W_SAW][6][i] * sin(2 * M_PI * h * i / WT_N);
            }
            hfe += re * re + im * im;
        }
        for (i = 0; i < WT_N; i++)
            e += (double)WT[W_SAW][6][i] * WT[W_SAW][6][i];
        check("saw, top mip: no harmonics above the 9th (band-limited)", hfe < e * 1e-4);
    }
    set.mix[W_SAW] = 0;
    host_frame();

    /* the beating: two twins b Hz apart sum to an amplitude that swells at b Hz */
    set.beat = rate_index(100);                  /* 1.00 Hz */
    host_frame();
    key(13);
    render(SEC * 2u);
    {
        int32_t lo = 1 << 30, hi = 0;
        uint32_t w;
        for (w = SEC / 4u; w + 2205u <= SEC * 2u; w += 2205u) {   /* 50 ms windows */
            int32_t q = peak(w, 2205u);
            lo = q < lo ? q : lo;
            hi = q > hi ? q : hi;
        }
        check("BEAT 1.00 Hz: the drone swells and almost vanishes", hi > 1000 && lo < hi / 5);
    }
    key(13);
    set.beat = 0;
    host_frame();
    render(SEC / 2u);

    {   /* BEAT 0.01 Hz: the three oscillators drift apart by 0.01 Hz (one swell every 100 s) */
        uint32_t i0 = RATE_INC[1];
        check("BEAT 0.01 Hz: the outer oscillators 0.01 Hz off (as increments)",
              i0 > 960u && i0 < 990u);           /* 0.01 x 2^32 / 44100 = 973.9 */
    }

    /* the low-pass */
    set.mix[W_SINE] = 0;
    set.mix[W_SAW] = 100;
    host_frame();
    key(20);
    render(SEC);
    {
        double open = hf(SEC / 2u, SEC / 2u), shut;
        set.filter = 30;                         /* ~260 Hz */
        host_frame();
        render(SEC);
        shut = hf(SEC / 2u, SEC / 2u);
        check("PRESETS: the low-pass darkens a saw (4x less HF)", open > 4.0 * shut && shut > 0);
        set.filter = 0;
        host_frame();
        render(SEC / 2u);
        check("PRESETS: the filter at 40 Hz stays stable (no runaway)", peak(SEC / 4u, SEC / 4u) < 20000);
    }
    /* the filter LFO: the saw's brightness rises and falls with it */
    {
        double lo = 1e9, hi = 0;
        uint32_t w, j;
        int32_t jump;
        set.filter = FILT_OPEN;
        set.lfo_rate = rate_index(100);          /* 1 Hz */
        set.lfo_lo = 10;
        set.lfo_hi = 90;
        set.lfo_shape = LFO_SINE;
        host_frame();
        render(SEC * 2u);
        for (w = 0; w + 2205u <= SEC * 2u; w += 2205u) {
            double e = hf(w, 2205u);
            lo = e < lo ? e : lo;
            hi = e > hi ? e : hi;
        }
        check("LFO 1 Hz, 10..90: the brightness sweeps (5x between dark and bright)", hi > 5.0 * lo && lo > 0);
        jump = max_jump(SEC * 2u);
        set.lfo_shape = LFO_RANDOM;
        host_frame();
        render(SEC * 2u);
        lo = 1e9;
        hi = 0;
        for (w = 0; w + 2205u <= SEC * 2u; w += 2205u) {
            double e = hf(w, 2205u);
            lo = e < lo ? e : lo;
            hi = e > hi ? e : hi;
        }
        check("LFO RANDOM: it moves too", hi > 1.5 * lo);
        check("LFO: no zipper clicks (the coefficients move a block at a time)", max_jump(SEC * 2u) <= jump * 3 / 2 + 200);
        {   /* the triangle starts at LOW: the coefficient set at phase 0 is LOW's */
            int32_t a[3];
            set.lfo_shape = LFO_TRI;
            snd.flfo.ph = 0;
            snd_lfo_coef(a, 1);
            for (j = 0; j < 3u; j++)
                if (abs(a[j] - FILT_A[10][j]) > abs(FILT_A[11][j] - FILT_A[10][j]))
                    break;
            check("LFO TRIANGLE: from LOW", j == 3u);
            set.lfo_lo = 90;                     /* LOW above HIGH: the sweep runs downwards */
            set.lfo_hi = 10;
            snd.flfo.ph = 0;
            snd_lfo_coef(a, 1);
            check("LFO LOW above HIGH: from 90 down", abs(a[0] - FILT_A[90][0]) <= abs(FILT_A[91][0] - FILT_A[90][0]));
        }
        set.lfo_rate = 0;
        set.lfo_shape = LFO_SINE;
        host_frame();
    }
    key(20);
    quiet();

    /* every key latched (27 voices), then one more from another octave: the oldest goes, without a click */
    {
        uint32_t k, steals = snd.pub_steals;
        int32_t first;
        for (k = 0; k < 27u; k++) {
            key(k);
            render(CTL * 4u);                    /* (on the unit the audio runs between frames) */
        }
        render(SEC / 2u);
        check("all 27 keys: 27 drones, every key lit", held() == 27u && host_led[14u] && host_led[14u + 26u]);
        check("27 drones: no step lost on the way (steals: none)", snd.pub_steals == steals);
        {
            int32_t p27 = peak(SEC / 4u, SEC / 4u);
            check("27 drones: the limiter keeps them below full scale", p27 > 16384 && p27 < 32767);
        }
        first = snd.v[0].id;
        press(B_OCTUP);
        key(26);                                 /* C6: a step no voice holds */
        press(B_OCTDN);
        render(SEC / 2u);
        check("one more: still 27, the oldest (key 0) gave way", held() == 27u && snd.pub_steals == steals + 1u &&
                                                                 snd.v[0].id != first);
        check("one more: the status strip says so", msg_on());
        check("one more: no click", max_jump(SEC / 2u) < 2500);
    }
    {   /* the limiter's curve: straight below half scale, never full scale, monotonic */
        int ok = soft(1000) == 1000 && soft(-16000) == -16000 && soft(32767) < 32767 && soft(32767) > 28000 &&
                 soft(1 << 30) == SOFT[SOFT_N] && soft(-(1 << 30)) == -SOFT[SOFT_N];
        int32_t x, last = -1;
        for (x = 0; x < 300000; x += 37) {
            int32_t y = soft(x);
            ok &= y >= last;
            last = y;
        }
        check("limiter: straight to half scale, a knee, never clips, monotonic", ok);
    }
    /* load shedding: above 80 % the oldest drone drops, at most every 150 ms */
    {
        uint32_t sheds = snd.pub_sheds, h0 = held();
        audio_cpu_q8 = 230;                      /* 90 % */
        frames(1);
        render(CTL * 2u);
        check("CPU 90 %: one drone dropped at once", snd.pub_sheds == sheds + 1u && held() == h0 - 1u);
        frames(3);
        render(CTL * 2u);
        check("... not another within 150 ms", snd.pub_sheds == sheds + 1u);
        frames(10);
        render(CTL * 2u);
        check("... then the next one", snd.pub_sheds == sheds + 2u);
        frames(70);
        check("CPU shown in the band (the highest of the last second)", ui.cpu_shown == 89u);
        lint("layout lint: 25/27, CPU 89 %");
        host_png("build/shots/busy.png");
        audio_cpu_q8 = 100;
        frames(1);
        render(CTL * 2u);
        sheds = snd.pub_sheds;
        frames(30);
        render(CTL * 2u);
        check("CPU 39 %: no more drops", snd.pub_sheds == sheds);
        audio_cpu_q8 = 0;
    }
    press(B_HOME);
    render(SEC / 2u);
    check("HOME: all off, to exact silence", held() == 0u && peak(SEC / 4u, SEC / 4u) == 0);

    key(13);
    render(SEC / 4u);
    app_audio_stop();
    render(CTL);
    check("app_audio_stop: silent at once, nothing latched", peak(0, CTL) == 0 && held() == 0u);
}

/* ---------------------------------------------------------------- reverb --- */
static void reverb(void)
{
    int32_t tail, later;
    quiet();
    press(B_FX);
    check("FX: the reverb page (its LED lit)", ui.page == PG_FX && host_led[panel.btn[B_FX]]);
    host_turn(EN_K1, 20);
    host_turn(EN_K2, -10);
    host_turn(EN_K3, 99);
    host_turn(EN_K4, 6);
    host_frame();
    check("FX page: KNOB 1..4 set level 40, decay 50, tone 100, pre-delay 50 ms",
          set.rv_level == 40u && set.rv_decay == 50u && set.rv_tone == 100u && set.rv_pre == 50u);
    check("FX page: the wave mix untouched", set.mix[W_SINE] == 100u && set.mix[W_SAW] == 0u);
    lint("layout lint: the reverb page");
    host_png("build/shots/reverb.png");
    host_turn(EN_K4, 999);
    host_frame();
    check("FX page: pre-delay clamped at 250 ms", set.rv_pre == RV_PRE_MAX);
    lint("layout lint: 250 ms");
    set.rv_pre = 20;
    press(B_FX);
    check("FX again: back to the waves (LED dark)", ui.page == PG_WAVES && !host_led[panel.btn[B_FX]]);

    set.rv_decay = 70;
    set.rv_tone = 60;
    host_frame();
    key(13);
    render(SEC);
    key(13);                                     /* 0.1 s fade: the dry drone gone well before 0.3 s */
    render(SEC / 2u);
    tail = peak(SEC * 3u / 10u, SEC / 5u);
    check("reverb: a tail after the drone has gone", tail > 200);
    {
        uint32_t i, diff = 0;
        for (i = SEC * 3u / 10u; i < SEC / 2u; i++)
            diff += buf[2u * i] != buf[2u * i + 1u];
        check("reverb: stereo (left and right differ)", diff > SEC / 10u);
    }
    render(SEC * 4u);
    later = peak(SEC * 3u, SEC);
    check("reverb, decay 70: the tail dies away (4 s later: < 1/20)", later < tail / 20);

    /* the worst case: every key, all waves, the longest and brightest tail: no runaway */
    {
        uint32_t k;
        int32_t p1, p2;
        set.mix[W_TRI] = set.mix[W_SAW] = set.mix[W_SQUARE] = 100;
        set.rv_level = 100;
        set.rv_decay = 100;
        set.rv_tone = 100;
        host_frame();
        render(CTL);
        host_frame();
        for (k = 0; k < 27u; k++) {
            key(k);
            render(CTL * 4u);
        }
        render(SEC * 3u);
        check("27 drones, all waves, reverb full: below full scale", peak(0, SEC * 3u) < 32767);
        press(B_HOME);
        render(SEC * 2u);
        p1 = peak(SEC, SEC);
        render(SEC * 4u);
        p2 = peak(SEC * 3u, SEC);
        check("... after ALL OFF the longest tail still dies away (no runaway)", p2 < p1 && p1 > 0);
    }
    set.rv_level = 0;
    host_frame();
    render(SEC);
    check("reverb level 0: exact silence (the tank still runs)", peak(0, SEC) == 0);
    quiet();
}

/* ------------------------------------------------------------- LFO page --- */
static void lfo_page(void)
{
    quiet();
    press(B_LFO);
    check("LFO: the LFO page", ui.page == PG_LFO && host_led[panel.btn[B_LFO]]);
    host_turn(EN_K1, 26);
    host_turn(EN_K2, -10);
    host_turn(EN_K3, 99);
    host_turn(EN_K4, 2);
    host_frame();
    check("LFO page: KNOB 1..4: rate 1.00 Hz, low 20, high 100, RANDOM",
          set.lfo_rate == 26u && RATE_CHZ[26] == 100u && set.lfo_lo == 20u && set.lfo_hi == 100u &&
          set.lfo_shape == LFO_RANDOM);
    check("LFO page: the wave mix and the reverb untouched", set.mix[W_SINE] == 100u && set.rv_level == 0u);
    host_frame();
    lint("layout lint: the LFO page");
    host_png("build/shots/lfo.png");
    host_turn(EN_K1, -99);
    host_frame();
    check("LFO page: RATE down to OFF", set.lfo_rate == 0u);
    press(B_FX);
    check("FX from the LFO page: the reverb page", ui.page == PG_FX);
    press(B_LFO);
    press(B_LFO);
    check("LFO twice: back to the waves", ui.page == PG_WAVES);
    set.lfo_rate = 5;
    host_frame();
    check("the LFO on: FILTER shows LFO, the LFO LED lit", host_led[panel.btn[B_LFO]]);
    set.lfo_rate = 0;
    host_frame();
}

/* ------------------------------------------------------- the waves' LFOs --- */
static void wave_lfos(void)
{
    uint32_t i, lo = 65535, hi = 0;
    quiet();
    press(B_ENV);
    check("ENV: the waves' LFO page, its LED lit", ui.page == PG_ENV && host_led[panel.btn[B_ENV]]);
    host_turn(EN_K1, 26);                        /* sine: 1.00 Hz */
    host_turn(EN_K2, 5);                         /* triangle: 0.05 Hz */
    host_turn(EN_K4, 99);                        /* square: 4.00 Hz at most */
    host_frame();
    check("ENV page: KNOB 1, 2, 4: sine 1.00 Hz, triangle 0.05 Hz, square 4.00 Hz; saw OFF",
          RATE_CHZ[set.wlfo_rate[W_SINE]] == 100u && RATE_CHZ[set.wlfo_rate[W_TRI]] == 5u &&
          set.wlfo_rate[W_SQUARE] == BEAT_MAX && set.wlfo_rate[W_SAW] == 0u);
    check("ENV page: the knobs' own levels untouched", set.mix[W_SINE] == 100u && set.mix[W_TRI] == 0u);
    lint("layout lint: the ENV page");
    host_png("build/shots/env.png");
    host_turn(EN_K4, -99);
    host_frame();                                /* (a frame takes the buttons before the knobs) */
    press(B_ENV);
    check("ENV again: the waves; ENV's LED stays lit (its LFOs run)", ui.page == PG_WAVES && host_led[panel.btn[B_ENV]]);
    lint("layout lint: the waves page with two LFOs");
    host_png("build/shots/waves_lfo.png");

    set.wlfo_shape[W_SINE] = LFO_TRI;            /* an old record's shape: ignored, the LFOs are sines */
    /* the sine's level, 1 Hz sine: the whole range in a second */
    set.wlfo_rate[W_TRI] = 0;
    for (i = 0; i < 70u; i++) {                  /* 70 frames of 16 ms, the audio taking each hand-over */
        host_frame();
        render(CTL);
        lo = snd_level[W_SINE] < lo ? snd_level[W_SINE] : lo;
        hi = snd_level[W_SINE] > hi ? snd_level[W_SINE] : hi;
    }
    check("sine LFO 1 Hz: its level sweeps 0..100 %", lo < 3000u && hi > 62000u);
    check("... the triangle (OFF) stays at its knob's 0 %", snd_level[W_TRI] == 0u);
    host_render(buf, CTL);                       /* the audio takes the last hand-over */
    {   /* the table follows: the level in the comb's mip 0, a quarter cycle in (the sine's peak) */
        int32_t c = snd_comb[snd.cur][0][WT_N / 4u], w = WT[W_SINE][0][WT_N / 4u];
        check("... and the mixed table follows it", abs(c - w * (int32_t)snd_level[W_SINE] / 65535) <= w / 50 + 2);
    }
    set.wlfo_rate[W_SINE] = 0;
    for (i = 0; i < 3u; i++) {
        host_frame();
        render(CTL);
    }
    check("sine LFO OFF: back to its knob's 100 %", snd_level[W_SINE] == 65535u);
    {   /* all four LFOs at once, every key: the levels sum above 100 %, scaled down; no runaway */
        uint32_t k, w;
        for (w = 0; w < NWAVES; w++) {
            set.wlfo_rate[w] = (uint8_t)(20u + w * 4u);
            set.wlfo_shape[w] = (uint8_t)(w % NSHAPES);
        }
        for (k = 0; k < 27u; k++) {
            key(k);
            render(CTL * 4u);
        }
        render(SEC * 2u);
        check("four wave LFOs, 27 drones: below full scale", peak(0, SEC * 2u) < 32767 && peak(0, SEC * 2u) > 1000);
        for (w = 0; w < NWAVES; w++)
            set.wlfo_rate[w] = 0;
        press(B_HOME);
        render(SEC / 2u);
    }
    quiet();
}

/* ------------------------------------------------------- the random player --- */
static int latched_id(int32_t id)
{
    uint32_t j;
    for (j = 0; j < NV; j++)
        if (snd.pub_state[j] == 2u && snd.pub_id[j] == id)
            return 1;
    return 0;
}

static int lit(uint32_t k) { return host_led[14u + k] != 0; }

static void player(void)
{
    uint32_t i, most = 0, seen = 0, outside = 0, mine_ok = 1;
    uint64_t ids = 0;
    quiet();
    press(B_EDIT);
    check("EDIT: the player page, its LED lit", ui.page == PG_SEQ && host_led[panel.btn[B_EDIT]]);
    check("... the defaults: every 15 s, 30 s long, 4 notes, steps -6..+6",
          PL_EVERY_S[set.pl_every] == 15u && PL_LENGTH_S[set.pl_length] == 30u && set.pl_max == 4u && set.pl_lo == -6 &&
          set.pl_hi == 6);
    host_turn(EN_K1, -99);
    host_turn(EN_K2, -99);
    host_turn(EN_K3, -1);
    host_turn(EN_K4, 4);                         /* INTERVAL: 5 steps */
    host_frame();
    check("player page 1: KNOB 1..4: every 1 s, 2 s long, 3 notes, INTERVAL 5 steps",
          PL_EVERY_S[set.pl_every] == 1u && PL_LENGTH_S[set.pl_length] == 2u && set.pl_max == 3u && set.pl_int == 5u &&
          set.pl_lo == -6 && set.pl_hi == 6);
    {
        char a[16], b[16];
        uint32_t max;
        knob_text(a, 3, knob_val(3, &max));
        set.pl_int = 1;
        knob_text(b, 3, knob_val(3, &max));
        check("INTERVAL: \"5 st  462 c\", \"ALL\"", str_eq(a, "5 st  462 c") && str_eq(b, "ALL"));
        set.pl_int = 5;
    }
    lint("layout lint: player page 1, INTERVAL");
    host_png("build/shots/player1.png");
    set.pl_int = 1;
    host_frame();
    press(B_EDIT);
    check("EDIT again: player page 2 (LOW, HIGH), EDIT still lit", ui.page == PG_SEQ2 && host_led[panel.btn[B_EDIT]]);
    check("page 2 opens: LOW's and HIGH's keys flash (-6, +6: keys 7, 19)", lit(7) && lit(19) && !lit(13));
    frames(25);                                  /* 0.4 s */
    check("... once (dark 0.4 s later)", !lit(7) && !lit(19));
    host_turn(EN_K1, 4);
    host_turn(EN_K2, -4);
    host_frame();
    check("player page 2: LOW -2, HIGH +2, FROM LOW-HIGH", set.pl_lo == -2 && set.pl_hi == 2 && set.pl_max == 3u &&
                                                           set.pl_from == PL_FROM_BOUNDS);
    check("... both their keys (11, 15) flash", lit(11) && lit(15) && !lit(7));
    frames(25);
    check("... once", !lit(11) && !lit(15));
    {   /* a bound off the keys: the status strip says which OCT shows it */
        int8_t lo = set.pl_lo;
        host_turn(EN_K1, -24);                   /* -26: below the keys at OCT 0 (key -13) */
        host_frame();
        check("LOW -26 (off the keys): \"LOW: ON THE KEYS AT OCT -1\"", set.pl_lo == -26 && msg_on() &&
                                                                       str_eq(ui.msg, "LOW: ON THE KEYS AT OCT -1"));
        lint("layout lint: the OCT hint");
        host_turn(EN_K1, -13);
        host_frame();
        check("LOW -39: \"... OCT -2\"", str_eq(ui.msg, "LOW: ON THE KEYS AT OCT -2"));
        host_turn(EN_K1, 39 + lo);
        host_frame();
    }
    host_turn(EN_K3, 1);
    host_frame();
    check("KNOB 3: FROM THE KEYS (LOW and HIGH kept, greyed)", set.pl_from == PL_FROM_KEYS && set.pl_lo == -2 &&
                                                               set.pl_hi == 2);
    lint("layout lint: FROM THE KEYS");
    host_turn(EN_K1, 3);
    host_frame();
    check("FROM THE KEYS: turning LOW moves it, but no keys flash", set.pl_lo == 1 && !lit(14) && !lit(15));
    host_turn(EN_K4, 4);
    host_frame();
    {
        char w[16];
        uint32_t max;
        knob_text(w, 3, knob_val(3, &max));
        check("KNOB 4: KEYS AT OCT +1", set.pl_win == 4u && str_eq(w, "OCT +1"));
    }
    host_png("build/shots/player2_keys.png");
    host_turn(EN_K4, -9);
    host_frame();
    check("KNOB 4 down: FOLLOW", set.pl_win == 0u);
    host_turn(EN_K1, -3);
    host_turn(EN_K3, -1);
    host_frame();
    {
        char a[24], b[24];
        uint32_t max;
        knob_text(a, 0, knob_val(0, &max));
        knob_text(b, 1, knob_val(1, &max));
        check("player page 2: \"-2  235.2 Hz\", \"+2  291.1 Hz\"", str_eq(a, "-2  235.2 Hz") && str_eq(b, "+2  291.1 Hz"));
        if (!str_eq(a, "-2  235.2 Hz") || !str_eq(b, "+2  291.1 Hz"))
            printf("  (%s, %s)\n", a, b);
    }
    lint("layout lint: player page 2");
    host_png("build/shots/player2.png");
    {   /* the whole range: -39 (32.7 Hz) .. +39 (2093 Hz), independent of OCT */
        int8_t lo = set.pl_lo, hi = set.pl_hi;
        host_turn(EN_K1, -99);
        host_turn(EN_K2, 99);
        host_frame();
        check("LOW and HIGH over the whole range: -39 .. +39", set.pl_lo == STEP_LO && set.pl_hi == STEP_HI);
        lint("layout lint: player page 2 at its widest");
        set.pl_lo = lo;
        set.pl_hi = hi;
        host_frame();
    }
    press(B_EDIT);
    check("EDIT a third time: the waves", ui.page == PG_WAVES);
    press(B_EDIT);
    {
        char a[16], b[16], c[16];
        fmt_secs(a, 45);
        fmt_secs(b, 120);
        fmt_secs(c, 450);
        check("texts: \"45 s\", \"2 min\", \"7.5 min\"", str_eq(a, "45 s") && str_eq(b, "2 min") && str_eq(c, "7.5 min"));
    }
    host_turn(EN_K2, 99);
    host_turn(EN_K1, 99);
    host_frame();
    lint("layout lint: player page 1 at its widest");
    host_turn(EN_K1, -99);
    host_turn(EN_K2, -99);
    host_frame();

    key(13);                                     /* your drone, C4 (step 0, inside the player's range) */
    render(CTL * 8u);
    press(B_OCTUP);                              /* OCT moves the keys, not the player's steps */
    press(B_PLAY);
    check("PLAY: the player runs, its LED lit", pl.on && host_led[panel.btn[B_PLAY]]);
    lint("layout lint: the player page, running");
    host_png("build/shots/player.png");
    for (i = 0; i < 20u * 63u; i++) {            /* 20 s of 16 ms frames, the audio between them */
        uint32_t k;
        host_frame();
        host_render(buf, 704u);
        most = pl.n > most ? pl.n : most;
        for (k = 0; k < pl.n; k++) {
            ids |= 1ull << (pl.id[k] + 40);
            outside += pl.id[k] < -2 || pl.id[k] > 2;
        }
        mine_ok &= latched_id(0);
        seen += pl.n > 0u;
    }
    check("the player: notes come and go (more than 3 steps used in 20 s)", __builtin_popcountll(ids) > 3);
    check("the player: MAX 3 notes at once at most", most <= 3u && most >= 2u);
    check("the player: only LOW..HIGH (steps -2..+2), OCT +1 notwithstanding", outside == 0u);
    press(B_OCTDN);
    check("the player: your drone untouched, never picked", mine_ok && !(ids & (1ull << 40)));
    {   /* FROM THE KEYS: the 27 keys at OCT +1 (steps 0..26), your C4 excepted */
        uint64_t ids2 = 0;
        uint32_t out2 = 0;
        set.pl_from = PL_FROM_KEYS;
        set.pl_max = 8;
        press(B_OCTUP);
        pl_stop();                               /* its LOW..HIGH notes gone: a clean start */
        render(SEC / 2u);
        pl_start();
        for (i = 0; i < 20u * 63u; i++) {
            uint32_t k;
            host_frame();
            host_render(buf, 704u);
            for (k = 0; k < pl.n; k++) {
                if (pl.id[k] < 0 || pl.id[k] > 26)
                    out2++;
                else
                    ids2 |= 1ull << pl.id[k];
            }
        }
        check("FROM THE KEYS at OCT +1: only steps 0..26, wider than LOW..HIGH", out2 == 0u &&
                                                                               __builtin_popcountll(ids2) > 6);
        press(B_OCTDN);
        set.pl_win = 1;                          /* KEYS AT OCT -2: steps -39..-13, whatever OCT is */
        pl_stop();
        render(SEC / 2u);
        pl_start();
        ids2 = 0;
        out2 = 0;
        for (i = 0; i < 20u * 63u; i++) {
            uint32_t k;
            host_frame();
            host_render(buf, 704u);
            for (k = 0; k < pl.n; k++) {
                if (pl.id[k] < -39 || pl.id[k] > -13)
                    out2++;
                else
                    ids2 |= 1ull << (pl.id[k] + 39);
            }
        }
        check("KEYS AT OCT -2 (at OCT 0): only steps -39..-13", out2 == 0u && __builtin_popcountll(ids2) > 6);
        {   /* INTERVAL 5 over LOW..HIGH -39..+39: only the chain of fourths through C4 (..., -10, -5, 0, 5, 10, ...) */
            uint32_t bad = 0, used = 0, low = 0, high = 0;
            uint8_t seen[STEP_N] = {0};
            set.pl_win = 0;
            set.pl_from = PL_FROM_BOUNDS;
            set.pl_lo = STEP_LO;
            set.pl_hi = STEP_HI;
            set.pl_int = 5;
            set.pl_max = 10;
            pl_stop();
            render(SEC / 2u);
            pl_start();
            for (i = 0; i < 20u * 63u; i++) {
                uint32_t k;
                host_frame();
                host_render(buf, 704u);
                for (k = 0; k < pl.n; k++) {
                    bad += ((pl.id[k] % 5) + 5) % 5 != 0;
                    seen[pl.id[k] - STEP_LO] = 1;
                }
            }
            for (i = 0; i < STEP_N; i++)
                if (seen[i]) {
                    used++;
                    low += (int32_t)i + STEP_LO < 0;
                    high += (int32_t)i + STEP_LO > 0;
                }
            check("INTERVAL 5: only steps a multiple of 5 from C4, low and high alike", bad == 0u && used > 8u &&
                  low > 0u && high > 0u);
            set.pl_int = 13;                     /* the octaves of C4 only: -39, -26, -13, 0 (yours), 13, 26, 39 */
            pl_stop();
            render(SEC / 2u);
            pl_start();
            bad = 0;
            for (i = 0; i < 10u * 63u; i++) {
                uint32_t k;
                host_frame();
                host_render(buf, 704u);
                for (k = 0; k < pl.n; k++)
                    bad += pl.id[k] % 13 != 0 || pl.id[k] == 0;
            }
            check("INTERVAL 13: only C4's octaves, your C4 left alone", bad == 0u);
            set.pl_int = 1;
            set.pl_lo = -2;
            set.pl_hi = 2;
        }
        set.pl_win = 0;
        set.pl_from = PL_FROM_BOUNDS;
        set.pl_max = 3;
        pl_stop();                               /* a clean start for the next checks: LOW..HIGH again */
        render(SEC / 2u);
        pl_start();
    }
    check("the player: sounding most of the time", seen > 20u * 63u * 3u / 4u);
    {   /* a tap on one of its notes takes it over */
        int32_t id;
        while (!pl.n) {
            host_frame();
            host_render(buf, 704u);
        }
        id = pl.id[0];
        key((uint32_t)(id + KEY_MID));
        for (i = 0; i < 6u * 63u; i++) {         /* 6 s: longer than its 3 s at most */
            host_frame();
            host_render(buf, 704u);
        }
        check("a key on one of its notes: yours now, still sounding after its time", latched_id(id) && !pl_take(id));
        press(B_PLAY);
        render(SEC / 2u);
        check("PLAY again: the player stops, its notes fade; yours (two) stay", !pl.on && held() == 2u &&
                                                                               latched_id(0) && latched_id(id) &&
                                                                               !host_led[panel.btn[B_PLAY]]);
        key((uint32_t)(id + KEY_MID));
    }
    {   /* every voice latched: the player waits, it never steals */
        uint32_t k, steals = snd.pub_steals;
        for (k = 0; k < 27u; k++)
            if (k != 13u) {
                key(k);
                render(CTL * 4u);
            }
        press(B_PLAY);
        for (i = 0; i < 4u * 63u; i++) {
            host_frame();
            host_render(buf, 704u);
        }
        check("27 drones latched: the player adds none, steals none", pl.n == 0u && snd.pub_steals == steals &&
                                                                      held() == 27u);
        press(B_HOME);
        render(SEC / 2u);
        check("HOME: everything off, the player too", !pl.on && held() == 0u);
    }
    press(B_EDIT);
    press(B_EDIT);
    quiet();
}

/* -------------------------------------------------------------- the pulse --- */
static void pulse(void)
{
    uint32_t b, edges = 0, open = 0, was = 0, led_ok = 1, total = 3u * 2756u;   /* 3 periods of 2 s, in blocks */
    static int32_t o[2 * CTL];
    quiet();
    press(B_ARP);
    check("ARP: the pulse page, its LED lit", ui.page == PG_SEL && host_led[panel.btn[B_ARP]]);
    check("... the defaults: OFF, 50 %, 0.50 s, C4", set.pu_speed == 0u && set.pu_len == 50u &&
                                                     PU_FADE_MS[set.pu_fade] == 500u && set.pu_note == 0);
    host_turn(EN_K1, 5);
    host_turn(EN_K2, -4);
    host_turn(EN_K3, -9);
    host_turn(EN_K4, 5);
    host_frame();
    check("ARP page: KNOB 1..4: every 2 s, 30 %, 0.05 s, +5", PU_PERIOD_MS[set.pu_speed] == 2000u && set.pu_len == 30u &&
                                                             PU_FADE_MS[set.pu_fade] == 50u && set.pu_note == 5);
    {
        char a[24], w[24];
        uint32_t max;
        knob_text(a, 0, knob_val(0, &max));
        knob_text(w, 3, knob_val(3, &max));
        check("ARP page: \"EVERY 2 s\", \"+5  341.6 Hz\"", str_eq(a, "EVERY 2 s") && str_eq(w, "+5  341.6 Hz"));
        if (!str_eq(w, "+5  341.6 Hz"))
            printf("  (%s)\n", w);
    }
    lint("layout lint: the pulse page");
    host_png("build/shots/pulse.png");
    set.pu_speed = 2;                            /* the widest texts: "EVERY 0.75 s", "+39  2093.0 Hz" */
    set.pu_note = PU_NOTE_MAX;
    host_frame();
    lint("layout lint: the pulse page at its widest");
    set.pu_note = -PU_NOTE_MAX;
    host_frame();
    lint("layout lint: the pulse page, its lowest note");
    {
        char lo[24], hi[24];
        knob_text(lo, 3, 0);
        knob_text(hi, 3, 2u * PU_NOTE_MAX);
        check("NOTE: from -39 (32.7 Hz, the lowest step) to +39 (2093 Hz, the highest)",
              str_eq(lo, "-39  32.7 Hz") && str_eq(hi, "+39  2093.0 Hz"));
        if (!str_eq(lo, "-39  32.7 Hz") || !str_eq(hi, "+39  2093.0 Hz"))
            printf("  (%s, %s)\n", lo, hi);
    }
    set.pu_speed = 5;
    set.pu_note = 0;
    set.fade = 21;                               /* FADE 60 s: the pulse does not care */
    host_frame();
    for (b = 0; b < total; b++) {
        host_render(o, CTL);
        if ((b & 21u) == 0u)
            host_frame();
        open += snd.pub_pulse;
        edges += snd.pub_pulse && !was;
        if ((b & 21u) == 0u && b > 2u)
            led_ok &= host_led[14u + 13u] == (snd.pub_pulse != 0);
        was = snd.pub_pulse;
    }
    check("SPEED 2 s: three pulses in 6 s", edges == 3u);
    check("LENGTH 30 %: open 30 % of the time", open > total * 29u / 100u && open < total * 31u / 100u);
    check("its key (13: C4) lights while it sounds", led_ok);
    check("not a drone: nothing latched", held() == 0u);
    snd.pu_t = 0;                                /* a pulse begins: after 0.1 s at full, FADE (60 s) notwithstanding */
    for (b = 0; b < 138u; b++)
        host_render(o, CTL);
    check("its own fade (0.05 s): full within 0.1 s, FADE (60 s) ignored", snd.v[NV].env == ENV_ONE);
    for (b = 0; b < 1100u; b++)                  /* to the period's end: closed, faded */
        host_render(o, CTL);
    host_render(o, CTL);
    {
        int32_t pk = 0;
        uint32_t i;
        for (i = 0; i < 2u * CTL; i++)
            pk = o[i] > pk ? o[i] : -o[i] > pk ? -o[i] : pk;
        check("between the pulses: exact silence", pk == 0 && !snd.pub_pulse);
    }
    set.pu_len = 100;                            /* always open: its pitch */
    set.pu_note = 5;
    snd.pu_t = 0;
    host_frame();
    render(SEC);
    {
        double f = freq_of(SEC / 2u, SEC / 2u), want = 261.63 * pow(2.0, 5.0 / 13.0);
        check("NOTE +5: 341.6 Hz", fabs(f - want) < 0.2);
    }
    set.pu_speed = 0;
    host_frame();
    render(SEC / 2u);
    check("SPEED OFF: it fades out, silent", peak(SEC / 4u, SEC / 4u) == 0 && !snd.pub_pulse);
    press(B_ARP);
    check("ARP again: the waves; its LED dark (the pulse off)", ui.page == PG_WAVES && !host_led[panel.btn[B_ARP]]);
    set_defaults();
    quiet();
}

/* ---------------------------------------------------------------- record --- */
static void record(void)
{
    host_boot();
    set_defaults();
    set.mix[W_TRI] = 42;
    set.fade = 15;
    set.beat = 33;
    set.filter = 61;
    set.oct = -1;
    set.rv_decay = 88;
    set.lfo_rate = 7;
    set.lfo_lo = 12;
    set.lfo_hi = 77;
    set.lfo_shape = LFO_TRI;
    set.wlfo_rate[W_SAW] = 9;
    set.wlfo_shape[W_SQUARE] = LFO_RANDOM;
    set.pl_every = 3;
    set.pl_max = 9;
    set.pu_speed = 7;
    set.pu_note = -4;
    set.pl_lo = 10;
    set.pl_hi = -20;
    set.pl_from = PL_FROM_KEYS;
    set.pl_win = 5;
    set.pl_int = 6;
    host_frame();
    press(B_SAVE);
    check("SAVE: saved", ui.saved == 1);
    set_defaults();
    data_load();
    check("power-on: the saved settings", set.mix[W_TRI] == 42u && set.fade == 15u && set.beat == 33u &&
                                          set.filter == 61u && set.oct == -1 && set.rv_decay == 88u &&
                                          set.lfo_rate == 7u && set.lfo_lo == 12u && set.lfo_hi == 77u && set.lfo_shape == LFO_TRI &&
                                          set.wlfo_rate[W_SAW] == 9u && set.wlfo_shape[W_SQUARE] == LFO_RANDOM &&
                                          set.pl_every == 3u && set.pl_max == 9u && set.pu_speed == 7u &&
                                          set.pu_note == -4 && set.pl_lo == 10 && set.pl_hi == -20 &&
                                          set.pl_from == PL_FROM_KEYS && set.pl_win == 5u &&
                                          set.pl_int == 6u);
    host_press(B_SAVE, 1);
    frames(40);
    host_press(B_SAVE, 0);
    host_frame();
    check("SAVE held: the defaults, not saved", set.mix[W_TRI] == 0u && set.oct == 0);
    data_load();
    check("... the record still holds the saved ones", set.mix[W_TRI] == 42u);
    {
        settings_t bad;
        memset(&bad, 0xEE, sizeof bad);
        store_save(SET_SLOT, APP_ID, &bad, sizeof bad);
        data_load();
        check("a damaged record: every value clamped", set.mix[0] <= 100u && set.fade < FADE_N && set.beat <= BEAT_MAX &&
                                                       set.filter <= FILT_OPEN && set.oct >= -2 && set.oct <= 2);
        store_save(SET_SLOT, 0x12345678u, &bad, sizeof bad);
        data_load();
        check("another app's record: the defaults", set.mix[W_SINE] == 100u && set.fade == 9u);
        memset(&bad, 0, sizeof bad);             /* a v0.2 record: 9 bytes, no reverb */
        bad.ver = 1;
        bad.mix[W_SAW] = 55;
        bad.beat = 10;                           /* 0.50 Hz in v0.2's 0.05 Hz steps */
        bad.oct = 1;
        store_save(SET_SLOT, APP_ID, &bad, 9u);
        data_load();
        check("a v0.2 record (no reverb): its values, the reverb's defaults",
              set.mix[W_SAW] == 55u && set.oct == 1 && set.rv_level == 30u && set.rv_decay == 70u && set.rv_pre == 20u &&
              set.beat == rate_index(50) && set.lfo_rate == 0u && set.lfo_hi == 80u &&
              set.wlfo_rate[W_SINE] == 0u && set.wlfo_shape[W_SAW] == LFO_SINE && set.pl_max == 4u);
        {   /* a v0.6/v0.7 record (version 5): its values, the overtones' bytes ignored, the player's defaults */
            settings_t v5;
            set_defaults();
            v5 = set;
            v5.ver = 5;
            v5.mix[W_TRI] = 33;
            v5.wlfo_rate[W_SQUARE] = 12;
            memset(v5.reserved5, 0x7F, sizeof v5.reserved5);
            store_save(SET_SLOT, APP_ID, &v5, (uint32_t)((char *)&v5.pl_every - (char *)&v5));
            data_load();
            check("a v0.6/v0.7 record: its values, the player's defaults", set.mix[W_TRI] == 33u &&
                  set.wlfo_rate[W_SQUARE] == 12u && set.pl_every == 6u && set.pl_lo == -6 && set.pl_hi == 6 &&
                  set.pu_speed == 0u && set.pu_len == 50u);
        }
        {   /* a v1.0/v1.1 record (version 7): its RANGE becomes the same steps as LOW and HIGH */
            static const uint8_t RG[3] = {5, 27, 1};
            static const int8_t LO[3] = {-2, -13, 0}, HI[3] = {2, 13, 0};
            settings_t v7;
            uint32_t i;
            int ok = 1;
            for (i = 0; i < 3u; i++) {
                set_defaults();
                v7 = set;
                v7.ver = 7;
                v7.pl_range = RG[i];
                v7.pu_note = 11;
                store_save(SET_SLOT, APP_ID, &v7, (uint32_t)((char *)&v7.pl_lo - (char *)&v7));
                data_load();
                ok &= set.pl_lo == LO[i] && set.pl_hi == HI[i] && set.pu_note == 11;
            }
            check("a v1.0/v1.1 record: RANGE 5, 27, 1 -> LOW..HIGH -2..+2, -13..+13, 0..0", ok &&
                                                                                         set.pl_from == PL_FROM_BOUNDS);
        }
        check("... its BEAT converted to the new steps (0.50 Hz)", RATE_CHZ[set.beat] == 50u);
    }
}

int main(void)
{
    if (system("mkdir -p build/shots") != 0)
        return 1;
    screen();
    sound();
    reverb();
    lfo_page();
    wave_lfos();
    player();
    pulse();
    record();
    printf(failed ? "app test FAILED (%d)\n" : "app test passed\n", failed);
    return failed != 0;
}
