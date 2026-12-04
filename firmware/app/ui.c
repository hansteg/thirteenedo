/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Hans Tammen */
/* The panel (docs/SPEC.md "Controls", "The screen"): the keys latch drones, the encoders set the sound, the LEDs show
 * what sounds, and one screen: the 13 steps as a circle (what is latched, what still fades out), the fade, beating
 * and filter, the wave mix as four bars, a status strip. Fixed colours (dark, one amber accent). Every area is drawn
 * lazily: a signature of what it shows, redrawn on a change or when the platform drew over the screen (app_redraw). */
#define C_BG RGB(14, 14, 18)
#define C_SURF RGB(34, 34, 42)
#define C_TEXT RGB(240, 240, 240)
#define C_MID RGB(150, 150, 160)
#define C_DIM RGB(70, 70, 82)
#define C_ACC RGB(255, 170, 40)
#define C_FADE RGB(140, 92, 28)

enum { A_BAND, A_CIRCLE, A_PARAMS, A_MIX, A_STATUS, NAREAS };
enum { PG_WAVES, PG_FX, PG_LFO, PG_SCL, PG_ENV, PG_OVS, PG_OVL, PG_ARP, PG_SEQ, NPAGES };
/* what KNOB 1..4 set and the lower area shows; SCL: the sine's and the triangle's LFOs, ENV: the sawtooth's and the
 * square's; EDIT (OVS): the overtones' steps, GLO (OVL): their levels; ARP: overtones 1 and 2's LFOs, SEQ: 3 and 4's.
 * SCL, ENV, ARP and SEQ are "pair" pages: KNOB 1 and 3 a rate, KNOB 2 and 4 a shape */

#define BAND_H 18
#define TOP_Y 22                 /* the circle (left) and the three values (right): 22..142 */
#define TOP_H 120
#define MIX_Y 146                /* the wave mix: 146..218 */
#define MIX_H 72
#define STATUS_Y 222
#define HOLD_MS 500u             /* SAVE held: the defaults */
#define MSG_MS 1500u
#define KEY_MID 13               /* the middle key (k = 13) is C4 at OCT 0: the 27 keys run C3 .. C4 .. C5 */
#define MIX_STEP 2               /* % a detent */
#define CPU_SHOW_MS 1000u        /* the band's CPU figure: the highest load of the last second */
#define SHED_Q8 205              /* load shedding above 80 % (audio_cpu_q8 is /256, averaged over ~93 ms) ... */
#define SHED_MS 150u             /* ... at most one drone every 150 ms (the average needs that long to follow) */

static struct {
    uint32_t last_buttons, last_notes;
    uint32_t down_ms[NB];
    uint8_t hold_done[NB];
    const char *msg;
    uint32_t msg_until;
    int8_t saved;                /* the last SAVE: 1 saved, -1 failed (the tests) */
    uint8_t page;                /* PG_WAVES, or the page its button toggled */
    int8_t last_id;              /* the last step a key toggled (the circle's centre) */
    uint8_t touched;             /* a key was played since boot */
    uint32_t frames;
    int32_t master_q8;
    uint32_t steals_seen, sheds_seen;
    uint32_t cpu_peak, cpu_shown;  /* the load, % (the highest since cpu_at; what the band shows) */
    uint32_t cpu_at, shed_at;
    uint32_t sig[NAREAS];
} ui = {.master_q8 = 256};

static void msg(const char *s)
{
    ui.msg = s;
    ui.msg_until = fm1_ms + MSG_MS;
}

static int msg_on(void) { return ui.msg && (int32_t)(ui.msg_until - fm1_ms) > 0; }

static uint32_t fnv(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

static int32_t step_of_key(uint32_t k) { return (int32_t)k - KEY_MID + 13 * set.oct; }

static uint32_t pc_of(int32_t id) { return (uint32_t)(((id % 13) + 13) % 13); }   /* its place in the octave */

static uint32_t held_mask(void)                  /* bit pc: a latched voice on that step of the octave */
{
    uint32_t j, m = 0;
    for (j = 0; j < NV; j++)
        if (snd.pub_state[j] == 2u)
            m |= 1u << pc_of(snd.pub_id[j]);
    return m;
}

static uint32_t fading_mask(void)
{
    uint32_t j, m = 0;
    for (j = 0; j < NV; j++)
        if (snd.pub_state[j] == 1u)
            m |= 1u << pc_of(snd.pub_id[j]);
    return m;
}

static uint32_t voices_held(void)
{
    uint32_t j, n = 0;
    for (j = 0; j < NV; j++)
        n += snd.pub_state[j] == 2u;
    return n;
}

/* ------------------------------------------------------------- drawing --- */
static void draw_band(void)                      /* the name, the octave and the voices in use */
{
    char b[24];
    cv_begin(240, BAND_H, C_SURF);
    cv_text_on(6, 2, &AF_S, APP_NAME, C_TEXT, C_SURF);
    str_cpy(b, "OCT ", sizeof b);
    if (set.oct > 0)
        str_cpy(b + 4, "+", 2);
    fmt_int(b + str_len(b), set.oct);
    str_cpy(b + str_len(b), "   ", 4);
    fmt_int(b + str_len(b), (int32_t)voices_held());
    str_cpy(b + str_len(b), "/27   CPU ", 11);
    fmt_int(b + str_len(b), (int32_t)ui.cpu_shown);
    str_cpy(b + str_len(b), "%", 2);
    cv_text_r(234, 2, &AF_S, b, ui.cpu_shown >= SHED_Q8 * 100u / 256u ? C_ACC : C_MID, C_SURF);
    cv_blit(0, 0);
}

static void draw_circle(void)                    /* x 0..120: the 13 steps, step 0 (C) at the top, clockwise */
{
    char b[16];
    uint32_t i, held = held_mask(), fading = fading_mask();
    const int32_t cx = 60, cy = 60;
    cv_begin(120, TOP_H, C_BG);
    for (i = 0; i < 13u; i++) {
        int32_t x = cx + DOT_X[i] - 6, y = cy + DOT_Y[i] - 6;
        if ((held >> i) & 1u)
            cv_rrect(x, y, 12, 12, 6, C_ACC, C_BG);
        else if ((fading >> i) & 1u)
            cv_rrect(x, y, 12, 12, 6, C_FADE, C_BG);
        else {
            cv_rrect(x, y, 12, 12, 6, C_DIM, C_BG);
            cv_rrect(x + 2, y + 2, 8, 8, 4, C_BG, C_DIM);
        }
    }
    if (ui.touched) {                            /* the last step played: its number and frequency */
        str_cpy(b, "STEP ", sizeof b);
        fmt_int(b + 5, (int32_t)pc_of(ui.last_id));
        cv_text_in(cx - 34, cy - 14, 68, &AF_S, b, C_TEXT, C_BG);
        fmt_chz(b, STEP_CHZ[ui.last_id - STEP_LO]);
        cv_text_in(cx - 34, cy + 1, 68, &AF_S, b, C_MID, C_BG);
    } else
        cv_text_in(cx - 34, cy - 7, 68, &AF_S, "13 EDO", C_MID, C_BG);
    cv_blit(0, TOP_Y);
}

static void param_row(int32_t y, const char *enc, const char *val)
{
    cv_text_on(6, y, &AF_S, enc, C_MID, C_BG);
    cv_text_on(6, y + 14, &AF_M, val, C_TEXT, C_BG);
}

static void draw_params(void)                    /* x 120..240: fade, beating, filter, each with its encoder */
{
    char b[16];
    cv_begin(120, TOP_H, C_BG);
    fmt_fade(b, set.fade);
    param_row(4, "FADE  (SELECT)", b);
    fmt_beat(b, set.beat);
    param_row(42, "BEAT  (ALGO)", b);
    if (set.lfo_rate)                            /* the LFO sweeps it: PRESETS' cutoff waits */
        str_cpy(b, "LFO", 4);
    else
        fmt_filter(b, set.filter);
    param_row(80, "FILTER  (PRESET)", b);
    cv_blit(120, TOP_Y);
}

static const char *const KNOB_NAME[NPAGES][4] = {{"SINE", "TRI", "SAW", "SQUARE"},
                                                {"REVERB", "DECAY", "TONE", "PRE"},
                                                {"RATE", "LOW", "HIGH", "SHAPE"},
                                                {"SINE RATE", "SINE SHAPE", "TRI RATE", "TRI SHAPE"},
                                                {"SAW RATE", "SAW SHAPE", "SQR RATE", "SQR SHAPE"},
                                                {"OVT 1", "OVT 2", "OVT 3", "OVT 4"},
                                                {"OVT 1", "OVT 2", "OVT 3", "OVT 4"},
                                                {"OVT1 RATE", "OVT1 SHAPE", "OVT2 RATE", "OVT2 SHAPE"},
                                                {"OVT3 RATE", "OVT3 SHAPE", "OVT4 RATE", "OVT4 SHAPE"}};

static int is_pair(void) { return ui.page == PG_SCL || ui.page == PG_ENV || ui.page == PG_ARP || ui.page == PG_SEQ; }

static uint8_t *pair_rate(uint32_t k)            /* a pair page's rate for KNOB k (k even: the first LFO, odd: same) */
{
    uint32_t i = (ui.page == PG_ENV || ui.page == PG_SEQ ? 2u : 0u) + (k >> 1);
    return ui.page == PG_SCL || ui.page == PG_ENV ? &set.wlfo_rate[i] : &set.ov_lfo_rate[i];
}

static uint8_t *pair_shape(uint32_t k)
{
    uint32_t i = (ui.page == PG_ENV || ui.page == PG_SEQ ? 2u : 0u) + (k >> 1);
    return ui.page == PG_SCL || ui.page == PG_ENV ? &set.wlfo_shape[i] : &set.ov_lfo_shape[i];
}

static int wlfo_on(uint32_t w) { return set.wlfo_rate[w] != 0u; }

static int olfo_on(uint32_t k) { return set.ov_lfo_rate[k] != 0u; }

static void fmt_cut(char *b, uint32_t i)         /* a cutoff on the PRESETS scale, always in Hz ("20 kHz", not OPEN) */
{
    uint32_t hz = FILT_HZ[i < FILT_N ? i : FILT_N - 1u];
    if (hz < 1000u) {
        fmt_int(b, (int32_t)hz);
        str_cpy(b + str_len(b), " Hz", 4);
    } else {
        fmt_dec(b, (int32_t)((hz + 50u) / 100u), 1);
        str_cpy(b + str_len(b), " kHz", 5);
    }
}

static uint32_t knob_val(uint32_t k, uint32_t *max)   /* KNOB k's value on the page shown, and its range */
{
    if (ui.page == PG_FX) {
        *max = k == 3u ? RV_PRE_MAX : 100u;
        return k == 0u ? set.rv_level : k == 1u ? set.rv_decay : k == 2u ? set.rv_tone : set.rv_pre;
    }
    if (ui.page == PG_LFO) {
        *max = k == 0u ? BEAT_MAX : k == 3u ? NSHAPES - 1u : FILT_OPEN;
        return k == 0u ? set.lfo_rate : k == 1u ? set.lfo_lo : k == 2u ? set.lfo_hi : set.lfo_shape;
    }
    if (is_pair()) {                             /* even k: a rate, odd: a shape */
        *max = k & 1u ? NSHAPES - 1u : BEAT_MAX;
        return k & 1u ? *pair_shape(k) : *pair_rate(k);
    }
    if (ui.page == PG_OVS) {
        *max = OV_STEP_MAX;
        return set.ov_step[k];
    }
    if (ui.page == PG_OVL) {
        *max = 100u;
        return set.ov_level[k];
    }
    *max = MIX_MAX;
    return set.mix[k];
}

static int is_shape(uint32_t k) { return (ui.page == PG_LFO && k == 3u) || (is_pair() && (k & 1u)); }

static int lfo_moves(uint32_t k)                 /* the mix or level page: KNOB k's value is an LFO's just now */
{
    return (ui.page == PG_WAVES && wlfo_on(k)) || (ui.page == PG_OVL && olfo_on(k));
}

static void knob_text(char *b, uint32_t k, uint32_t v)
{
    if (ui.page == PG_OVS) {
        fmt_ov_step(b, v);
        return;
    }
    if (is_pair()) {
        if (k & 1u)
            str_cpy(b, SHAPE_NAME[v < NSHAPES ? v : 0u], 12);
        else
            fmt_beat(b, v);
        return;
    }
    if (lfo_moves(k)) {
        str_cpy(b, "LFO", 4);
        return;
    }
    if (ui.page == PG_LFO) {
        if (k == 0u)
            fmt_beat(b, v);
        else if (k == 3u)
            str_cpy(b, SHAPE_NAME[v < NSHAPES ? v : 0u], 12);
        else
            fmt_cut(b, v);
        return;
    }
    fmt_int(b, (int32_t)v);
    str_cpy(b + str_len(b), ui.page == PG_FX && k == 3u ? " ms" : " %", 4);
}

static void draw_mix(void)                       /* KNOB 1..4: the four waves, the reverb (FX) or the LFO */
{
    char b[16];
    uint32_t k, v, max;
    cv_begin(240, MIX_H, C_BG);
    cv_rect(6, 0, 228, 1, ui.page != PG_WAVES ? C_ACC : C_DIM);
    for (k = 0; k < 4u; k++) {
        int32_t y = 5 + (int32_t)k * 17, bx = 62, bw = 112;
        if (is_pair()) {                         /* longer labels: a shorter bar */
            bx = 86;
            bw = 88;
        } else if (ui.page == PG_OVS) {          /* a longer value */
            bx = 50;
            bw = 84;
        }
        v = knob_val(k, &max);
        cv_text_on(6, y + 1, &AF_S, KNOB_NAME[ui.page][k], C_MID, C_BG);
        cv_rect(bx, y + 4, bw, 8, C_SURF);
        if (is_shape(k))                         /* the shape: its third of the bar */
            cv_rect(bx + bw * (int32_t)v / 3, y + 4, bw / 3, 8, C_ACC);
        else if (lfo_moves(k))                   /* its LFO moves it over the whole bar */
            cv_rect(bx, y + 4, bw, 8, C_FADE);
        else if (v)
            cv_rect(bx, y + 4, 1 + (bw - 1) * (int32_t)v / (int32_t)max, 8, C_ACC);
        knob_text(b, k, v);
        cv_text_r(234, y + 1, &AF_S, b, C_TEXT, C_BG);
    }
    cv_blit(0, MIX_Y);
}

static void draw_status(void)
{
    cv_begin(240, 240 - STATUS_Y, C_SURF);
    if (msg_on())
        cv_text_in(0, 2, 240, &AF_S, ui.msg, C_ACC, C_SURF);
    else
        cv_text_in(0, 2, 240, &AF_S,
                   ui.page == PG_FX    ? "KNOBS: REVERB   FX: BACK TO WAVES"
                   : ui.page == PG_LFO ? "KNOBS: FILTER LFO   LFO: BACK TO WAVES"
                   : ui.page == PG_SCL ? "KNOBS: SINE, TRI LFOS   SCL: BACK"
                   : ui.page == PG_ENV ? "KNOBS: SAW, SQUARE LFOS   ENV: BACK"
                   : ui.page == PG_OVS ? "KNOBS: OVERTONE STEPS   EDIT: BACK"
                   : ui.page == PG_OVL ? "KNOBS: OVERTONE LEVELS   GLO: BACK"
                   : ui.page == PG_ARP ? "KNOBS: OVERTONE 1, 2 LFOS   ARP: BACK"
                   : ui.page == PG_SEQ ? "KNOBS: OVERTONE 3, 4 LFOS   SEQ: BACK"
                                       : "FX: REVERB   LFO: FILTER   SCL ENV: WAVES",
                   C_MID, C_SURF);
    cv_blit(0, STATUS_Y);
}

static uint32_t sig_area(uint32_t a)
{
    uint32_t h = 2166136261u, w;
    switch (a) {
    case A_BAND:
        h = fnv(h, (uint32_t)(int32_t)set.oct);
        h = fnv(h, voices_held());
        h = fnv(h, ui.cpu_shown);
        break;
    case A_CIRCLE:
        h = fnv(h, held_mask());
        h = fnv(h, fading_mask());
        h = fnv(h, ui.touched ? (uint32_t)(int32_t)ui.last_id + 1000u : 0u);
        break;
    case A_PARAMS:
        h = fnv(h, set.fade);
        h = fnv(h, set.beat);
        h = fnv(h, set.filter);
        h = fnv(h, set.lfo_rate != 0u);
        break;
    case A_MIX:
        h = fnv(h, ui.page);
        for (w = 0; w < 4u; w++) {
            uint32_t max;
            h = fnv(h, knob_val(w, &max));
            h = fnv(h, (uint32_t)lfo_moves(w));
        }
        break;
    default:
        h = fnv(h, msg_on() ? (uint32_t)(uintptr_t)ui.msg : 0u);
        h = fnv(h, ui.page);
        break;
    }
    return h;
}

static void ui_draw(void)
{
    static void (*const DRAW[NAREAS])(void) = {draw_band, draw_circle, draw_params, draw_mix, draw_status};
    uint32_t a, s;
    if (app_redraw) {
        app_redraw = 0;
        lcd_fill(0, 0, 240, 240, C_BG);
        for (a = 0; a < NAREAS; a++)
            ui.sig[a] = ~sig_area(a);
    }
    for (a = 0; a < NAREAS; a++)
        if ((s = sig_area(a)) != ui.sig[a]) {
            ui.sig[a] = s;
            DRAW[a]();
        }
}

/* ------------------------------------------------------------ controls --- */
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static void ui_knobs(void)
{
    int32_t s;
    uint32_t k;
    if ((s = panel_enc(EN_SELECT)) != 0)
        set.fade = (uint8_t)clampi(set.fade + s, 0, FADE_N - 1);
    if ((s = panel_enc(EN_ALGO)) != 0)
        set.beat = (uint8_t)clampi(set.beat + s, 0, BEAT_MAX);
    if ((s = panel_enc(EN_PRESET)) != 0)
        set.filter = (uint8_t)clampi(set.filter + s, 0, FILT_OPEN);
    for (k = 0; k < 4u; k++) {
        if ((s = panel_enc(EN_K1 + k)) == 0)
            continue;
        if (is_pair()) {
            uint8_t *x = k & 1u ? pair_shape(k) : pair_rate(k);
            *x = (uint8_t)clampi(*x + s, 0, k & 1u ? NSHAPES - 1 : (int32_t)BEAT_MAX);
        } else if (ui.page == PG_OVS)
            set.ov_step[k] = (uint8_t)clampi(set.ov_step[k] + s, 0, OV_STEP_MAX);
        else if (ui.page == PG_OVL)
            set.ov_level[k] = (uint8_t)clampi(set.ov_level[k] + s * 2, 0, 100);
        else if (ui.page == PG_LFO) {
            if (k == 0u)
                set.lfo_rate = (uint8_t)clampi(set.lfo_rate + s, 0, BEAT_MAX);
            else if (k == 1u)
                set.lfo_lo = (uint8_t)clampi(set.lfo_lo + s, 0, FILT_OPEN);
            else if (k == 2u)
                set.lfo_hi = (uint8_t)clampi(set.lfo_hi + s, 0, FILT_OPEN);
            else
                set.lfo_shape = (uint8_t)clampi(set.lfo_shape + s, 0, NSHAPES - 1);
        } else if (ui.page == PG_WAVES)
            set.mix[k] = (uint8_t)clampi(set.mix[k] + s * MIX_STEP, 0, MIX_MAX);
        else if (k == 0u)
            set.rv_level = (uint8_t)clampi(set.rv_level + s * 2, 0, 100);
        else if (k == 1u)
            set.rv_decay = (uint8_t)clampi(set.rv_decay + s * 2, 0, 100);
        else if (k == 2u)
            set.rv_tone = (uint8_t)clampi(set.rv_tone + s * 2, 0, 100);
        else
            set.rv_pre = (uint8_t)clampi(set.rv_pre + s * RV_PRE_STEP, 0, RV_PRE_MAX);
    }
}

static void ui_keys(void)                        /* a key pressed: its step latches, or lets go */
{
    uint32_t now = fm1_in.notes, pressed = now & ~ui.last_notes, k;
    ui.last_notes = now;
    for (k = 0; k < 27u; k++)
        if ((pressed >> k) & 1u) {
            int32_t id = step_of_key(k);
            if (snd_request(id)) {
                ui.last_id = (int8_t)id;
                ui.touched = 1;
            }
        }
}

static void ui_save(void)
{
    ui.saved = data_save() ? -1 : 1;
    msg(ui.saved > 0 ? "SAVED" : "SAVE FAILED");
}

static void ui_buttons(void)
{
    uint32_t now = fm1_in.buttons, b, m;
    uint32_t pressed = now & ~ui.last_buttons, released = ui.last_buttons & ~now;
    ui.last_buttons = now;
    for (b = 0; b < NB; b++) {
        m = panel_mask(b);
        if (pressed & m) {
            ui.down_ms[b] = fm1_ms;
            ui.hold_done[b] = 0;
            switch (b) {
            case B_HOME:
                snd_request(CMD_ALL_OFF);
                msg("ALL OFF");
                break;
            case B_FX:
                ui.page = ui.page == PG_FX ? PG_WAVES : PG_FX;
                break;
            case B_LFO:
                ui.page = ui.page == PG_LFO ? PG_WAVES : PG_LFO;
                break;
            case B_SCL:
                ui.page = ui.page == PG_SCL ? PG_WAVES : PG_SCL;
                break;
            case B_ENV:
                ui.page = ui.page == PG_ENV ? PG_WAVES : PG_ENV;
                break;
            case B_EDIT:
                ui.page = ui.page == PG_OVS ? PG_WAVES : PG_OVS;
                break;
            case B_GLO:
                ui.page = ui.page == PG_OVL ? PG_WAVES : PG_OVL;
                break;
            case B_ARP:
                ui.page = ui.page == PG_ARP ? PG_WAVES : PG_ARP;
                break;
            case B_SEQ:
                ui.page = ui.page == PG_SEQ ? PG_WAVES : PG_SEQ;
                break;
            case B_OCTDN:
            case B_OCTUP:
                set.oct = (int8_t)clampi(set.oct + (b == B_OCTUP ? 1 : -1), -OCT_MAX, OCT_MAX);
                break;
            default:
                break;
            }
        } else if ((now & m) && !ui.hold_done[b] && fm1_ms - ui.down_ms[b] >= HOLD_MS) {
            ui.hold_done[b] = 1;
            if (b == B_SAVE) {
                set_defaults();
                msg("DEFAULTS (NOT SAVED)");
            }
        } else if ((released & m) && b == B_SAVE && !ui.hold_done[b])
            ui_save();
    }
    if (snd.pub_steals != ui.steals_seen) {
        ui.steals_seen = snd.pub_steals;
        msg("ALL VOICES BUSY: THE OLDEST FADES");
    }
    if (snd.pub_sheds != ui.sheds_seen) {
        ui.sheds_seen = snd.pub_sheds;
        msg("CPU FULL: THE OLDEST DRONE DROPPED");
    }
}

static void ui_master(void)                      /* the MASTER pot as the output level, 0..256 */
{
    static int32_t avg = -1;
    int32_t v;
    if ((ui.frames & 3u) == 0u && (v = fm1_adc_read(FM1_ADC_MASTER)) >= 0) {
        int32_t q;
        avg = avg < 0 ? v << 4 : avg + v - (avg >> 4);
        q = (avg >> 4) * 257 >> 10;              /* 0..1023 -> 0..256 */
        if (q - ui.master_q8 > 2 || ui.master_q8 - q > 2 || q == 0 || q >= 256)
            ui.master_q8 = q > 256 ? 256 : q;
    }
    snd.gain_q8 = ui.master_q8;
}

static void ui_leds(void)                        /* the keys whose step is latched (at this octave), OCT, HOME */
{
    uint32_t b, j, k, keys = 0;
    for (j = 0; j < NV; j++)
        if (snd.pub_state[j] == 2u) {
            int32_t kk = snd.pub_id[j] - 13 * set.oct + KEY_MID;
            if (kk >= 0 && kk < 27)
                keys |= 1u << kk;
        }
    for (k = 0; k < 27u; k++)
        fm1_led_key(14u + k, (int)((keys >> k) & 1u));
    for (b = 0; b < NB; b++) {
        int on = (b == B_OCTDN && set.oct < 0) || (b == B_OCTUP && set.oct > 0) || (b == B_HOME && voices_held()) ||
                 (b == B_FX && ui.page == PG_FX) || (b == B_LFO && (ui.page == PG_LFO || set.lfo_rate)) ||
                 (b == B_SCL && (ui.page == PG_SCL || wlfo_on(W_SINE) || wlfo_on(W_TRI))) ||
                 (b == B_ENV && (ui.page == PG_ENV || wlfo_on(W_SAW) || wlfo_on(W_SQUARE))) ||
                 (b == B_EDIT && ui.page == PG_OVS) || (b == B_GLO && ui.page == PG_OVL) ||
                 (b == B_ARP && (ui.page == PG_ARP || olfo_on(0) || olfo_on(1))) ||
                 (b == B_SEQ && (ui.page == PG_SEQ || olfo_on(2) || olfo_on(3)));
        fm1_led_key(panel.btn[b], on);
    }
}

static void ui_cpu(void)                         /* the band's figure, and load shedding */
{
    uint32_t q = audio_cpu_q8, pct = q * 100u / 256u;
    if (pct > ui.cpu_peak)
        ui.cpu_peak = pct;
    if (fm1_ms - ui.cpu_at >= CPU_SHOW_MS) {
        ui.cpu_shown = ui.cpu_peak;
        ui.cpu_peak = pct;
        ui.cpu_at = fm1_ms;
    }
    if (q > SHED_Q8 && fm1_ms - ui.shed_at >= SHED_MS) {
        ui.shed_at = fm1_ms;
        snd_request(CMD_SHED);
    }
}

static void ui_frame(void)
{
    ui.frames++;
    ui_cpu();
    ui_buttons();
    ui_keys();
    ui_knobs();
    ui_master();
    snd_mix_update();
    snd_ov_update();
    ui_leds();
    ui_draw();
}
