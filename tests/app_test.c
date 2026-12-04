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

    /* the beating: an overtone 0 steps up (a unison), b Hz off, at the fundamental's level: it swells at b Hz */
    set.beat = rate_index(100);                  /* 1.00 Hz */
    set.ov_step[0] = 0;
    set.ov_level[0] = 100;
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
    set.ov_step[0] = 13;
    set.ov_level[0] = 0;
    host_frame();
    render(SEC / 2u);

    /* the overtones: the fundamental silent (no wave), each overtone alone at its 13EDO step */
    {
        static const uint8_t ST[3] = {13, 21, 30};
        uint32_t i;
        set.mix[W_SINE] = 0;
        for (i = 0; i < 3u; i++) {
            double want = 261.63 * pow(2.0, ST[i] / 13.0), f;
            set.ov_step[1] = ST[i];
            set.ov_level[1] = 100;
            host_frame();
            key(13);
            render(SEC / 2u);
            f = freq_of(SEC / 4u, SEC / 4u);
            check(i == 0 ? "overtone at +13 steps: the octave, 523.26 Hz" : i == 1 ? "overtone at +21 steps: 1938 c, 805.0 Hz"
                                                                             : "overtone at +30 steps: 2769 c, 1295.1 Hz",
                  fabs(f - want) < want * 0.0005);
            if (fabs(f - want) >= want * 0.0005)
                printf("  (%.3f, want %.3f)\n", f, want);
            key(13);
            render(SEC / 2u);
        }
        set.beat = rate_index(100);              /* BEAT: overtone 2 (even) 1 Hz down */
        host_frame();
        key(13);
        render(SEC);
        f = freq_of(SEC / 2u, SEC / 2u);
        check("BEAT 1 Hz: overtone 2 one hertz below its step", fabs(f - (261.63 * pow(2.0, 30 / 13.0) - 1.0)) < 0.4);
        key(13);
        set.beat = 0;
        render(SEC / 2u);
        {   /* far above: key 26 at OCT +2 (2093 Hz), +52 steps = 33 kHz: muted */
            int32_t pk;
            double shape0;
            set.ov_step[1] = OV_STEP_MAX;
            set.mix[W_SINE] = 100;
            set.ov_level[1] = 0;
            host_frame();
            press(B_OCTUP);
            press(B_OCTUP);
            key(26);
            render(SEC / 2u);
            pk = peak(SEC / 4u, SEC / 4u);
            shape0 = hf(SEC / 4u, SEC / 4u) / pk;  /* the first difference per unit of level: the sound's brightness */
            set.ov_level[1] = 100;
            host_frame();
            render(SEC / 2u);
            check("an overtone above 18 kHz is muted: the sound's shape unchanged (no aliased tone)",
                  fabs(hf(SEC / 4u, SEC / 4u) / peak(SEC / 4u, SEC / 4u) - shape0) < shape0 * 0.05);
            key(26);
            press(B_OCTDN);
            press(B_OCTDN);
            render(SEC / 2u);
        }
        {   /* all four at 100 %: the five scaled to 1.5 together, never more */
            int32_t one, all;
            set.ov_level[1] = 0;
            set.ov_step[1] = 21;
            host_frame();
            key(13);
            render(SEC / 2u);
            one = peak(SEC / 4u, SEC / 4u);
            for (i = 0; i < NOV; i++)
                set.ov_level[i] = 100;
            host_frame();
            render(SEC / 2u);
            all = peak(SEC / 4u, SEC / 4u);
            check("all four overtones at 100 %: louder, scaled (at most 1.5 x the sum's share)",
                  all > one && snd.fund_g < 32768 && snd.fund_g + snd.ov_g[0] + snd.ov_g[1] + snd.ov_g[2] + snd.ov_g[3] <= OV_SUM_MAX + 4);
            key(13);
            for (i = 0; i < NOV; i++)
                set.ov_level[i] = 0;
            memcpy(set.ov_step, OV_STEP_DEFAULT, sizeof set.ov_step);
            host_frame();
            render(SEC / 2u);
        }
    }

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
    press(B_SCL);
    check("SCL: the sine and triangle LFO page, its LED lit", ui.page == PG_SCL && host_led[panel.btn[B_SCL]]);
    host_turn(EN_K1, 26);                        /* sine: 1.00 Hz */
    host_turn(EN_K2, 1);                         /* TRIANGLE */
    host_turn(EN_K3, 5);                         /* triangle: 0.05 Hz */
    host_turn(EN_K4, 2);                         /* RANDOM */
    host_frame();
    check("SCL page: KNOB 1..4: sine 1.00 Hz TRIANGLE, triangle 0.05 Hz RANDOM",
          RATE_CHZ[set.wlfo_rate[W_SINE]] == 100u && set.wlfo_shape[W_SINE] == LFO_TRI &&
          RATE_CHZ[set.wlfo_rate[W_TRI]] == 5u && set.wlfo_shape[W_TRI] == LFO_RANDOM);
    check("SCL page: the knobs' own levels untouched", set.mix[W_SINE] == 100u && set.mix[W_TRI] == 0u);
    lint("layout lint: the SCL page");
    host_png("build/shots/scl.png");
    press(B_ENV);
    check("ENV: the sawtooth and square LFO page", ui.page == PG_ENV);
    host_turn(EN_K3, 35);
    host_frame();
    check("ENV page: KNOB 3 is the square's rate (4.00 Hz at most)", set.wlfo_rate[W_SQUARE] == BEAT_MAX &&
                                                                       set.wlfo_rate[W_SAW] == 0u);
    lint("layout lint: the ENV page");
    host_turn(EN_K3, -99);
    host_frame();                                /* (a frame takes the buttons before the knobs) */
    press(B_ENV);
    check("ENV again: the waves; SCL's LED stays lit (its LFOs run)", ui.page == PG_WAVES &&
                                                                     host_led[panel.btn[B_SCL]] &&
                                                                     !host_led[panel.btn[B_ENV]]);
    lint("layout lint: the waves page with two LFOs");
    host_png("build/shots/waves_lfo.png");

    /* the sine's level, 1 Hz triangle: the whole range in a second */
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

/* --------------------------------------------------------- the overtones --- */
static void overtone_pages(void)
{
    uint32_t i, lo = 65535, hi = 0;
    quiet();
    press(B_EDIT);
    check("EDIT: the overtone steps page", ui.page == PG_OVS && host_led[panel.btn[B_EDIT]]);
    check("... the defaults: +13, +21, +26, +30 steps", set.ov_step[0] == 13u && set.ov_step[1] == 21u &&
                                                        set.ov_step[2] == 26u && set.ov_step[3] == 30u);
    host_turn(EN_K1, -13);
    host_turn(EN_K4, 99);
    host_frame();
    check("EDIT page: KNOB 1 to 0 (unison), KNOB 4 to 52 (four octaves)", set.ov_step[0] == 0u && set.ov_step[3] == OV_STEP_MAX);
    {
        char b[24];
        fmt_ov_step(b, 21);
        check("EDIT page: \"+21 st  1938 c\"", str_eq(b, "+21 st  1938 c"));
    }
    lint("layout lint: the steps page");
    host_png("build/shots/ov_steps.png");
    press(B_GLO);
    check("GLO: the overtone levels page", ui.page == PG_OVL && host_led[panel.btn[B_GLO]] && !host_led[panel.btn[B_EDIT]]);
    host_turn(EN_K2, 20);
    host_frame();
    check("GLO page: KNOB 2: overtone 2 at 40 %", set.ov_level[1] == 40u);
    press(B_ARP);
    check("ARP: overtones 1 and 2's LFOs", ui.page == PG_ARP);
    host_turn(EN_K3, 26);                        /* overtone 2: 1.00 Hz */
    host_turn(EN_K4, 1);                         /* TRIANGLE */
    host_frame();
    check("ARP page: KNOB 3, 4: overtone 2's LFO 1.00 Hz, TRIANGLE",
          RATE_CHZ[set.ov_lfo_rate[1]] == 100u && set.ov_lfo_shape[1] == LFO_TRI && set.ov_lfo_rate[0] == 0u);
    lint("layout lint: the ARP page");
    host_png("build/shots/ov_lfo.png");
    press(B_SEQ);
    host_turn(EN_K1, 3);
    host_frame();
    check("SEQ: overtones 3 and 4's LFOs (KNOB 1: overtone 3)", ui.page == PG_SEQ && set.ov_lfo_rate[2] == 3u);
    host_turn(EN_K1, -3);
    host_frame();
    press(B_GLO);
    check("GLO with overtone 2's LFO running: its row shows LFO; ARP's LED lit", lfo_moves(1) && !lfo_moves(0) &&
                                                                               host_led[panel.btn[B_ARP]]);
    lint("layout lint: the levels page with an LFO");
    host_png("build/shots/ov_levels.png");
    for (i = 0; i < 70u; i++) {
        host_frame();
        render(CTL);
        lo = snd_ov_level[1] < lo ? snd_ov_level[1] : lo;
        hi = snd_ov_level[1] > hi ? snd_ov_level[1] : hi;
    }
    check("overtone 2's LFO 1 Hz: its level sweeps 0..100 %", lo < 3000u && hi > 62000u);
    check("... the others at their GLO levels (0 %)", snd_ov_level[0] == 0u && snd_ov_level[2] == 0u);
    set.ov_lfo_rate[1] = 0;
    host_frame();
    check("its LFO OFF: back to GLO's 40 %", snd_ov_level[1] == 40u * 65535u / 100u);
    press(B_GLO);
    check("GLO again: the waves", ui.page == PG_WAVES);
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
    set.ov_step[2] = 40;
    set.ov_level[3] = 66;
    set.ov_lfo_rate[0] = 11;
    set.ov_lfo_shape[3] = LFO_TRI;
    host_frame();
    press(B_SAVE);
    check("SAVE: saved", ui.saved == 1);
    set_defaults();
    data_load();
    check("power-on: the saved settings", set.mix[W_TRI] == 42u && set.fade == 15u && set.beat == 33u &&
                                          set.filter == 61u && set.oct == -1 && set.rv_decay == 88u &&
                                          set.lfo_rate == 7u && set.lfo_lo == 12u && set.lfo_hi == 77u && set.lfo_shape == LFO_TRI &&
                                          set.wlfo_rate[W_SAW] == 9u && set.wlfo_shape[W_SQUARE] == LFO_RANDOM &&
                                          set.ov_step[2] == 40u && set.ov_level[3] == 66u && set.ov_lfo_rate[0] == 11u &&
                                          set.ov_lfo_shape[3] == LFO_TRI);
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
              set.wlfo_rate[W_SINE] == 0u && set.wlfo_shape[W_SAW] == LFO_SINE &&
              set.ov_step[1] == 21u && set.ov_level[0] == 0u && set.ov_lfo_rate[3] == 0u);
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
    overtone_pages();
    record();
    printf(failed ? "app test FAILED (%d)\n" : "app test passed\n", failed);
    return failed != 0;
}
