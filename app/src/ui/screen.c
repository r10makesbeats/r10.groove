/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The screen: four horizontal strips, each redrawn only when what it shows has changed (a full 240 x 240 push takes
 * about 77 ms over SPI; a 48-row strip about 15 ms). Part of the unity build: app.c includes this file after the
 * platform, so gfx.c's canvas (cv_*), fonts and text_w are in scope. Never in o2.
 *
 *   HEAD   y   0..23   dark strip: the title, CPU load (or a message for a moment)
 *   MAIN   y  24..143  body bands + menu box: tempo, the PLAY lamp
 *   STEPS  y 144..191  body bands + menu box: the 16 steps of the page, the playhead, the step readout
 *   KNOBS  y 192..239  dark strip: what K1..K4 edit, with their live values
 *
 * CANDY-32 at 240 x 240 (docs/DESIGN.md § UI): hard colour bands, a 2 x 2 dither, bevelled menu boxes with a hard
 * drop, pixel type (fm1-base's Terminus set, ../build.sh), every coordinate on the 2 px grid. */
#include "ui/theme.h"

enum { STRIP_HEAD, STRIP_MAIN, STRIP_STEPS, STRIP_KNOBS, STRIP_N };
static const uint8_t STRIP_Y[STRIP_N] = {0, 24, 144, 192}, STRIP_H[STRIP_N] = {24, 120, 48, 48};

typedef struct {                     /* everything the screen shows: a strip redraws when its part of this changes */
    int32_t bpm, level, cpu;
    int32_t playing;
    int32_t step;                    /* the sounding step (0-based) or -1 stopped */
    uint32_t pattern;                /* the page's 16 steps that sound, bit per step */
    char msg[2][24];                 /* a message in the header, or empty */
} screen_view_t;

static struct {
    uint16_t band[TH_BODY_BANDS][2][2];   /* body band colours: [band][dithered][shadowed] */
    uint16_t menu[4][2];                   /* menu box bands, plain and dithered */
    uint16_t bevel_hi, bevel_lo, edge, cap, title, glow, text, muted, dim, lamp_on, lamp_off, voice2, black;
    screen_view_t shown;
    uint8_t dirty[STRIP_N];
} scr;

static void screen_init(void)
{
    uint32_t b, d, s;
    static const uint32_t MENU_BANDS[4] = {TH_MENU_TOP, TH_MENU_MID, TH_MENU, TH_MENU};
    for (b = 0; b < TH_BODY_BANDS; b++) {
        uint32_t c = th_mix(TH_BODY_TOP, TH_BODY_BOT, b * 256u / (TH_BODY_BANDS - 1u));
        for (d = 0; d < 2u; d++)
            for (s = 0; s < 2u; s++)
                scr.band[b][d][s] = th_565(th_scale(th_scale(c, d ? TH_DITHER_DARK : 256u), s ? TH_SHADOW : 256u));
    }
    for (b = 0; b < 4u; b++) {
        scr.menu[b][0] = th_565(MENU_BANDS[b]);
        scr.menu[b][1] = th_565(th_scale(MENU_BANDS[b], TH_DITHER_DARK));
    }
    scr.bevel_hi = th_565(TH_BEVEL_HI);
    scr.bevel_lo = th_565(TH_BEVEL_LO);
    scr.edge = th_565(TH_EDGE);
    scr.cap = th_565(TH_CAP);
    scr.title = th_565(TH_TITLE);
    scr.glow = th_565(TH_GLOW);
    scr.text = th_565(TH_TEXT);
    scr.muted = th_565(TH_MUTED);
    scr.dim = th_565(TH_DIM);
    scr.lamp_on = th_565(TH_LAMP_ON);
    scr.lamp_off = th_565(TH_LAMP_OFF);
    scr.voice2 = th_565(TH_VOICE2);
    scr.black = th_565(0);
    for (b = 0; b < STRIP_N; b++)
        scr.dirty[b] = 1;
}

/* the body's bands over canvas rows y..y+h (screen row y_abs + y), dithered on the checker, shadowed if asked */
static void body_fill(int32_t x, int32_t y, int32_t w, int32_t h, int32_t y_abs, int shadow)
{
    int32_t i, j;
    for (j = y; j < y + h; j++) {
        int32_t band = (y_abs + j) * (int32_t)TH_BODY_BANDS / 240;
        band = band < 0 ? 0 : band >= (int32_t)TH_BODY_BANDS ? (int32_t)TH_BODY_BANDS - 1 : band;
        for (i = x; i < x + w; i++)
            cv_pset(i, j, scr.band[band][(i + y_abs + j) & 1][shadow]);
    }
}

/* the dark strip (header, footer): the menu's 3 bands with the dither */
static void strip_fill(int32_t h)
{
    int32_t i, j;
    for (j = 0; j < h; j++) {
        int32_t b = j * 3 / h;
        for (i = 0; i < 240; i++)
            cv_pset(i, j, scr.menu[b][(i + j) & 1]);
    }
}

/* a menu box: the hard drop, the black edge, 4 bands with the dither, a 2 px bevel */
static void menu_box(int32_t x, int32_t y, int32_t w, int32_t h, int32_t y_abs)
{
    int32_t i, j;
    body_fill(x + 4, y + 4, w, h, y_abs, 1);
    cv_rect(x - 1, y - 1, w + 2, h + 2, scr.edge);
    for (j = 0; j < h; j++) {
        int32_t b = j * 4 / h;
        for (i = 0; i < w; i++)
            cv_pset(x + i, y + j, scr.menu[b][(x + i + y_abs + y + j) & 1]);
    }
    cv_rect(x, y, w, 2, scr.bevel_hi);
    cv_rect(x, y, 2, h, scr.bevel_hi);
    cv_rect(x, y + h - 2, w, 2, scr.bevel_lo);
    cv_rect(x + w - 2, y, 2, h, scr.bevel_lo);
}

static int str_ne(const char *a, const char *b)   /* (no libc string calls in the firmware's UI) */
{
    while (*a && *a == *b)
        a++, b++;
    return *a != *b;
}

static void put_int(char *b, int32_t v, int width)   /* v >= 0, zero-padded to width */
{
    char t[12];
    int n = 0;
    do
        t[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 11);
    while (n < width && n < 11)
        t[n++] = '0';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void draw_head(const screen_view_t *v)
{
    char t[16];
    cv_begin(240, STRIP_H[STRIP_HEAD], scr.menu[0][0]);
    strip_fill(STRIP_H[STRIP_HEAD]);
    cv_rect(0, 22, 240, 2, scr.cap);                  /* the strip's edge */
    cv_text(8, 3, &FONT_B, APP_NAME, scr.title);
    if (v->msg[0][0]) {                               /* a message for a moment, right-aligned */
        int32_t w1 = text_w(&FONT_XS, v->msg[0]), w2 = v->msg[1][0] ? text_w(&FONT_XS, v->msg[1]) + 6 : 0;
        int32_t x = cv_text(232 - w1 - w2, 6, &FONT_XS, v->msg[0], scr.text);
        if (w2)
            cv_text(x + 6, 6, &FONT_XS, v->msg[1], scr.glow);
    } else {
        put_int(t, v->cpu > 999 ? 999 : v->cpu, 1);
        {
            int32_t wv = text_w(&FONT_XS, t) + text_w(&FONT_XS, "%");
            int32_t x = 232 - wv;
            cv_text(x - 6 - text_w(&FONT_XS, "CPU"), 6, &FONT_XS, "CPU", scr.muted);
            x = cv_text(x, 6, &FONT_XS, t, scr.text);
            cv_text(x, 6, &FONT_XS, "%", scr.text);
        }
    }
    cv_blit(0, STRIP_Y[STRIP_HEAD]);
}

static void draw_main(const screen_view_t *v)
{
    char t[8];
    int32_t y0 = STRIP_Y[STRIP_MAIN], x;
    cv_begin(240, STRIP_H[STRIP_MAIN], scr.black);
    body_fill(0, 0, 240, STRIP_H[STRIP_MAIN], y0, 0);
    menu_box(8, 8, 224, 102, y0);
    cv_text(16, 14, &FONT_XS, "TEMPO", scr.muted);
    put_int(t, v->bpm, 1);
    x = cv_text(16, 34, &FONT_L, t, scr.glow);
    cv_text(x + 6, 48, &FONT_S, "BPM", scr.muted);
    /* the PLAY lamp: a black chip, the word lit or off */
    cv_rect(158, 14, 66, 22, scr.black);
    cv_text(158 + (66 - text_w(&FONT_B, "PLAY")) / 2, 17, &FONT_B, "PLAY", v->playing ? scr.lamp_on : scr.lamp_off);
    cv_text(16, 80, &FONT_XS, "TRACK", scr.muted);
    cv_text(16, 92, &FONT_XS, "TEST CLICK", scr.dim);  /* (slice 1: no tracks yet; the KIT engine comes next) */
    cv_blit(0, (uint32_t)y0);
}

#define STEP_X0 24
#define STEP_W 10
#define STEP_PITCH 12

static void draw_steps(const screen_view_t *v)
{
    char t[8];
    int32_t y0 = STRIP_Y[STRIP_STEPS], i, play = v->step >= 0 ? v->step % (int32_t)GROOVE_PAGE_STEPS : -1;
    cv_begin(240, STRIP_H[STRIP_STEPS], scr.black);
    body_fill(0, 0, 240, STRIP_H[STRIP_STEPS], y0, 0);
    menu_box(8, 2, 224, 40, y0);
    cv_text(16, 6, &FONT_XS, "STEP", scr.muted);
    if (play >= 0) {
        put_int(t, play + 1, 2);
        cv_text(16 + text_w(&FONT_XS, "STEP") + 6, 6, &FONT_XS, t, scr.text);
    } else {
        cv_text(16 + text_w(&FONT_XS, "STEP") + 6, 6, &FONT_XS, "--", scr.dim);
    }
    cv_text(224 - text_w(&FONT_XS, "1-16"), 6, &FONT_XS, "1-16", scr.muted);
    for (i = 0; i < (int32_t)GROOVE_PAGE_STEPS; i++) {
        int32_t x = STEP_X0 + i * STEP_PITCH, y = 22;
        int on = (v->pattern >> i) & 1u;
        if (i == play)
            cv_rect(x, y, STEP_W, 14, scr.glow);
        else if (on)
            cv_rect(x, y, STEP_W, 14, scr.voice2);
        else {                                        /* an empty step: its outline */
            cv_rect(x, y, STEP_W, 2, scr.cap);
            cv_rect(x, y + 12, STEP_W, 2, scr.cap);
            cv_rect(x, y, 2, 14, scr.cap);
            cv_rect(x + STEP_W - 2, y, 2, 14, scr.cap);
        }
    }
    cv_blit(0, (uint32_t)y0);
}

static void knob_cell(int32_t k, const char *label, const char *value, int used)
{
    int32_t x = k * 60;
    if (k)
        cv_rect(x, 4, 2, 40, scr.bevel_hi);           /* the cells' rule */
    cv_text(x + 8, 6, &FONT_XS, label, used ? scr.muted : scr.dim);
    cv_text(x + 8, 22, &FONT_B, value, used ? scr.text : scr.dim);
}

static void draw_knobs(const screen_view_t *v)
{
    char bpm[8], lvl[8];
    uint32_t n;
    cv_begin(240, STRIP_H[STRIP_KNOBS], scr.menu[0][0]);
    strip_fill(STRIP_H[STRIP_KNOBS]);
    cv_rect(0, 0, 240, 2, scr.cap);
    put_int(bpm, v->bpm, 1);
    put_int(lvl, v->level, 1);
    for (n = 0; lvl[n]; n++)
        ;
    lvl[n] = '%';
    lvl[n + 1] = 0;
    knob_cell(0, "K1 BPM", bpm, 1);
    knob_cell(1, "K2 LEVEL", lvl, 1);
    knob_cell(2, "K3", "--", 0);
    knob_cell(3, "K4", "--", 0);
    cv_blit(0, STRIP_Y[STRIP_KNOBS]);
}

/* draw the strips whose content changed (force: all of them) */
static void screen_draw(const screen_view_t *v, int force)
{
    screen_view_t *s = &scr.shown;
    uint32_t n;
    if (force || v->cpu != s->cpu || str_ne(v->msg[0], s->msg[0]) || str_ne(v->msg[1], s->msg[1]))
        scr.dirty[STRIP_HEAD] = 1;
    if (force || v->bpm != s->bpm || v->playing != s->playing)
        scr.dirty[STRIP_MAIN] = 1;
    if (force || v->step != s->step || v->pattern != s->pattern)
        scr.dirty[STRIP_STEPS] = 1;
    if (force || v->bpm != s->bpm || v->level != s->level)
        scr.dirty[STRIP_KNOBS] = 1;
    *s = *v;
    if (scr.dirty[STRIP_HEAD])
        draw_head(v);
    if (scr.dirty[STRIP_MAIN])
        draw_main(v);
    if (scr.dirty[STRIP_STEPS])
        draw_steps(v);
    if (scr.dirty[STRIP_KNOBS])
        draw_knobs(v);
    for (n = 0; n < STRIP_N; n++)
        scr.dirty[n] = 0;
}
