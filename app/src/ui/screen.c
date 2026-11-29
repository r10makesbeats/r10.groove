/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The screen: four horizontal strips, each redrawn only when what it shows has changed (a full 240 x 240 push takes
 * about 77 ms over SPI; a 48-row strip about 15 ms). Part of the unity build: app.c includes this file after the
 * platform, so gfx.c's canvas (cv_*), fonts and text_w are in scope. Never in o2.
 *
 *   HEAD   y   0..23   dark strip: the title, the measured CPU load and the render's estimate (per mille shown as
 *                      a %, flashing when over a core), or a message for a moment
 *   (MAIN shows a picklist instead while a choice of more than 3 is being turned: an insert's TYPE, grouped)
 *   MAIN   y  24..143  body bands + menu box: track, pattern, tempo, the page, the PLAY / REC lamps, the mutes
 *   STEPS  y 144..191  body bands + menu box: the page's 16 steps of the lane on the keys, the playhead
 *   KNOBS  y 192..239  dark strip: what K1..K4 edit, with their live values (a held step's lock in glow)
 *
 * Slice 2 keeps it functional (text and bars); slice 6 draws the real CANDY-32 pages. CANDY-32 at 240 x 240
 * (docs/DESIGN.md § UI): hard colour bands, a 2 x 2 dither, bevelled menu boxes with a hard drop, pixel type
 * (fm1-base's Terminus set, ../build.sh), every coordinate on the 2 px grid. */
#include "ui/theme.h"

enum { STRIP_HEAD, STRIP_MAIN, STRIP_STEPS, STRIP_KNOBS, STRIP_N };
static const uint8_t STRIP_Y[STRIP_N] = {0, 24, 144, 192}, STRIP_H[STRIP_N] = {24, 120, 48, 48};

typedef struct {                     /* everything the screen shows: a strip redraws when its part of this changes */
    /* head */
    int32_t cpu;                     /* the render's measured load on the first core, % (plat_cpu_pct) */
    int32_t cpu2;                    /* the second core's job, % of a block at most; -1: one core */
    int32_t xruns;                   /* audio underruns since boot (plat_xruns): shown in TH_HOT when any */
    int32_t est;                     /* the render's estimated load, per mille of the dearer core (core/mix.h) */
    int32_t hot;                     /* the estimate is over a core and nothing is left to shed: shown in TH_HOT */
    char msg[2][24];                 /* a message in the header, or empty */
    /* main */
    int32_t bpm, playing, rec, track, pattern, queued, bank, nbanks, mute, solo, stepmode;
    char engine[8], sound[8], page[8];
    char preset[10];                 /* the preset the track last loaded (8 characters), or empty */
    nav_pick_t pick;                 /* a picklist (pick.n 0: none) */
    /* steps */
    int32_t step;                    /* the playhead on this page (0..15) or -1 */
    int32_t sel;                     /* the selected step on this page or -1 */
    int32_t page0, len;              /* the page's first step, the track's length */
    uint32_t trigs, locks, held;     /* bit per step of the page */
    /* knobs */
    char klabel[4][8], kvalue[4][8];
    uint8_t kused[4], klocked[4];
} screen_view_t;

static struct {
    uint16_t band[TH_BODY_BANDS][2][2];   /* body band colours: [band][dithered][shadowed] */
    uint16_t menu[4][2];                   /* menu box bands, plain and dithered */
    uint16_t bevel_hi, bevel_lo, edge, cap, title, glow, text, muted, dim, lamp_on, lamp_off, voice2, voice3, black, hot;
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
    scr.voice3 = th_565(TH_VOICE3);
    scr.black = th_565(0);
    scr.hot = th_565(TH_HOT);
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

static void outline(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    cv_rect(x, y, w, 2, c);
    cv_rect(x, y + h - 2, w, 2, c);
    cv_rect(x, y, 2, h, c);
    cv_rect(x + w - 2, y, 2, h, c);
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
        char e[12], xr[12];
        int32_t est = v->est > 9999 ? 9999 : v->est, k;
        put_int(t, v->cpu > 999 ? 999 : v->cpu, 1);
        if (v->cpu2 >= 0) {              /* two cores: first / second */
            for (k = 0; t[k]; k++)
                ;
            t[k++] = '/';
            put_int(t + k, v->cpu2 > 999 ? 999 : v->cpu2, 1);
        }
        put_int(e, est / 10, 1);          /* the estimate: per mille as a %, one decimal */
        for (k = 0; e[k]; k++)
            ;
        e[k++] = '.', e[k++] = (char)('0' + est % 10), e[k++] = '%', e[k] = 0;
        {
            int32_t wv = text_w(&FONT_XS, t) + text_w(&FONT_XS, "%");
            int32_t x = 232 - wv, we = text_w(&FONT_XS, e), xe;
            cv_text(x - 6 - text_w(&FONT_XS, "CPU"), 6, &FONT_XS, "CPU", scr.muted);
            xe = x - 6 - text_w(&FONT_XS, "CPU") - 10 - we;
            if (v->xruns > 0) {          /* underruns since boot (the render ran out of time): XR1..XR9, XR+ in the
                                          * estimate's label, in the warning colour (the title keeps its room) */
                xr[0] = 'X', xr[1] = 'R', xr[2] = v->xruns > 9 ? '+' : (char)('0' + v->xruns), xr[3] = 0;
                cv_text(xe - 6 - text_w(&FONT_XS, xr), 6, &FONT_XS, xr, scr.hot);
            } else {
                cv_text(xe - 6 - text_w(&FONT_XS, "EST"), 6, &FONT_XS, "EST", scr.muted);
            }
            cv_text(xe, 6, &FONT_XS, e, v->hot ? scr.hot : scr.text);
            x = cv_text(x, 6, &FONT_XS, t, scr.text);
            cv_text(x, 6, &FONT_XS, "%", scr.text);
        }
    }
    cv_blit(0, STRIP_Y[STRIP_HEAD]);
}

static void lamp(int32_t x, int32_t y, const char *word, int on)
{
    cv_rect(x, y, 66, 20, scr.black);
    cv_text(x + (66 - text_w(&FONT_B, word)) / 2, y + 2, &FONT_B, word, on ? scr.lamp_on : scr.lamp_off);
}

/* the picklist: its title, then the rows (a group's name on the left where it starts), the chosen one in glow */
static void draw_pick(const nav_pick_t *p, int32_t y0)
{
    int32_t i;
    cv_text(16, 12, &FONT_XS, p->title, scr.muted);
    for (i = 0; i < (int32_t)p->n; i++) {
        int32_t y = 26 + i * 14, sel = i == p->sel;
        if (p->group[i][0])
            cv_text(16, y, &FONT_XS, p->group[i], scr.muted);
        if (sel)
            cv_text(104, y, &FONT_XS, ">", scr.glow);
        cv_text(116, y, &FONT_XS, p->item[i], sel ? scr.glow : scr.text);
    }
    (void)y0;
}

static void draw_main(const screen_view_t *v)
{
    char t[16];
    int32_t y0 = STRIP_Y[STRIP_MAIN], x, i;
    cv_begin(240, STRIP_H[STRIP_MAIN], scr.black);
    body_fill(0, 0, 240, STRIP_H[STRIP_MAIN], y0, 0);
    menu_box(8, 8, 224, 102, y0);
    if (v->pick.n) {
        draw_pick(&v->pick, y0);
        cv_blit(0, (uint32_t)y0);
        return;
    }
    /* the track: its number and engine, the kit sound on the keys */
    cv_text(16, 12, &FONT_XS, "TRACK", scr.muted);
    if (v->preset[0])
        cv_text(16 + text_w(&FONT_XS, "TRACK") + 8, 12, &FONT_XS, v->preset, scr.text);
    put_int(t, v->track + 1, 1);
    x = cv_text(16, 24, &FONT_B, t, scr.glow);
    x = cv_text(x + 8, 24, &FONT_B, v->engine, scr.text);
    if (v->sound[0])
        cv_text(x + 8, 24, &FONT_B, v->sound, scr.muted);
    /* pattern (and the queued one), tempo */
    cv_text(16, 46, &FONT_XS, "PATTERN", scr.muted);
    put_int(t, v->pattern + 1, 2);
    x = cv_text(16, 58, &FONT_B, t, scr.glow);
    if (v->queued >= 0) {
        put_int(t, v->queued + 1, 2);
        x = cv_text(x + 6, 58, &FONT_B, ">", scr.muted);
        cv_text(x + 6, 58, &FONT_B, t, scr.text);
    }
    cv_text(96, 46, &FONT_XS, "TEMPO", scr.muted);
    put_int(t, v->bpm, 1);
    cv_text(96, 58, &FONT_B, t, scr.text);
    /* lamps, the page */
    lamp(158, 12, "PLAY", v->playing);
    lamp(158, 36, "REC", v->rec);
    cv_text(158, 62, &FONT_XS, v->page, scr.muted);
    put_int(t, v->bank + 1, 1);
    x = cv_text(158, 74, &FONT_XS, t, scr.text);
    x = cv_text(x, 74, &FONT_XS, "/", scr.muted);
    put_int(t, v->nbanks, 1);
    x = cv_text(x, 74, &FONT_XS, t, scr.muted);
    cv_text(x + 8, 74, &FONT_XS, v->stepmode ? "STEP" : "PLAY", scr.muted);
    /* the mutes: tracks 1-8, a solid mark sounds, an outline is muted, the selected one in glow */
    cv_text(16, 80, &FONT_XS, "MUTES", scr.muted);
    for (i = 0; i < 8; i++) {
        int32_t bx = 16 + i * 16, by = 94;
        int muted = (v->mute >> i & 1) || (v->solo && !(v->solo >> i & 1));
        uint16_t c = i == v->track ? scr.glow : scr.voice2;
        if (muted)
            outline(bx, by, 12, 10, scr.cap);
        else
            cv_rect(bx, by, 12, 10, c);
        if (v->solo >> i & 1)
            cv_rect(bx, by + 10, 12, 2, scr.lamp_on);
    }
    cv_blit(0, (uint32_t)y0);
}

#define STEP_X0 24
#define STEP_W 10
#define STEP_PITCH 12

static void draw_steps(const screen_view_t *v)
{
    char t[8];
    int32_t y0 = STRIP_Y[STRIP_STEPS], i, x;
    cv_begin(240, STRIP_H[STRIP_STEPS], scr.black);
    body_fill(0, 0, 240, STRIP_H[STRIP_STEPS], y0, 0);
    menu_box(8, 2, 224, 40, y0);
    cv_text(16, 6, &FONT_XS, "STEP", scr.muted);
    if (v->sel >= 0) {
        put_int(t, v->page0 + v->sel + 1, 2);
        cv_text(16 + text_w(&FONT_XS, "STEP") + 6, 6, &FONT_XS, t, scr.text);
    } else {
        cv_text(16 + text_w(&FONT_XS, "STEP") + 6, 6, &FONT_XS, "--", scr.dim);
    }
    put_int(t, v->page0 + 1, 1);
    x = 172;
    x = cv_text(x, 6, &FONT_XS, t, scr.muted);
    x = cv_text(x, 6, &FONT_XS, "-", scr.muted);
    put_int(t, v->page0 + 16, 1);
    cv_text(x, 6, &FONT_XS, t, scr.muted);
    for (i = 0; i < (int32_t)GROOVE_PAGE_STEPS; i++) {
        int32_t sx = STEP_X0 + i * STEP_PITCH, y = 20;
        int on = (v->trigs >> i) & 1u;
        if (v->page0 + i >= v->len)
            continue;                                 /* past the track's length: nothing there */
        if (i == v->step)
            cv_rect(sx, y, STEP_W, 14, scr.glow);
        else if ((v->held >> i) & 1u)
            cv_rect(sx, y, STEP_W, 14, scr.text);
        else if (on)
            cv_rect(sx, y, STEP_W, 14, scr.voice2);
        else
            outline(sx, y, STEP_W, 14, scr.cap);      /* an empty step: its outline */
        if ((v->locks >> i) & 1u)
            cv_rect(sx, y + 16, STEP_W, 2, scr.voice3);   /* it has p-locks */
        if (i == v->sel)
            cv_rect(sx + 2, y - 4, STEP_W - 4, 2, scr.text);
    }
    cv_blit(0, (uint32_t)y0);
}

static void knob_cell(int32_t k, const char *label, const char *value, int used, int locked)
{
    int32_t x = k * 60;
    if (k)
        cv_rect(x, 4, 2, 40, scr.bevel_hi);           /* the cells' rule */
    cv_text(x + 6, 6, &FONT_XS, label, used ? scr.muted : scr.dim);
    cv_text(x + 6, 22, &FONT_B, value, !used ? scr.dim : locked ? scr.glow : scr.text);
}

static void draw_knobs(const screen_view_t *v)
{
    uint32_t k;
    cv_begin(240, STRIP_H[STRIP_KNOBS], scr.menu[0][0]);
    strip_fill(STRIP_H[STRIP_KNOBS]);
    cv_rect(0, 0, 240, 2, scr.cap);
    for (k = 0; k < 4u; k++)
        knob_cell((int32_t)k, v->klabel[k], v->kvalue[k], v->kused[k], v->klocked[k]);
    cv_blit(0, STRIP_Y[STRIP_KNOBS]);
}

/* draw the strips whose content changed (force: all of them) */
static void screen_draw(const screen_view_t *v, int force)
{
    screen_view_t *s = &scr.shown;
    uint32_t n, k;
    int kn = 0;
    for (k = 0; k < 4u; k++)
        kn |= str_ne(v->klabel[k], s->klabel[k]) || str_ne(v->kvalue[k], s->kvalue[k]) || v->kused[k] != s->kused[k]
            || v->klocked[k] != s->klocked[k];
    {
        int pk = v->pick.n != s->pick.n || v->pick.sel != s->pick.sel || str_ne(v->pick.title, s->pick.title);
        for (k = 0; k < v->pick.n && !pk; k++)
            pk = str_ne(v->pick.item[k], s->pick.item[k]) || str_ne(v->pick.group[k], s->pick.group[k]);
        if (pk)
            scr.dirty[STRIP_MAIN] = 1;
    }
    if (force || v->cpu != s->cpu || v->cpu2 != s->cpu2 || v->xruns != s->xruns || v->est != s->est
        || v->hot != s->hot || str_ne(v->msg[0], s->msg[0])
        || str_ne(v->msg[1], s->msg[1]))
        scr.dirty[STRIP_HEAD] = 1;
    if (force || v->bpm != s->bpm || v->playing != s->playing || v->rec != s->rec || v->track != s->track
        || v->pattern != s->pattern || v->queued != s->queued || v->bank != s->bank || v->nbanks != s->nbanks
        || v->mute != s->mute || v->solo != s->solo || v->stepmode != s->stepmode || str_ne(v->engine, s->engine)
        || str_ne(v->sound, s->sound) || str_ne(v->page, s->page) || str_ne(v->preset, s->preset))
        scr.dirty[STRIP_MAIN] = 1;
    if (force || v->step != s->step || v->sel != s->sel || v->page0 != s->page0 || v->len != s->len
        || v->trigs != s->trigs || v->locks != s->locks || v->held != s->held)
        scr.dirty[STRIP_STEPS] = 1;
    if (force || kn)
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
