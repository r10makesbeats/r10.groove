/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The screen: the CANDY-32 pages (docs/DESIGN.md § UI). Part of the unity build: app.c includes this file after the
 * platform, so gfx.c's canvas (cv_*), fonts and text_w are in scope. Never in o2.
 *
 * A full 240 x 240 push takes about 77 ms over SPI, so the screen is cut into regions, each pushed only when what it
 * shows has changed (a byte compare of its part of screen_view_t):
 *
 *   HEAD   y   0..23   dark strip: track + engine + preset, pattern (and the queued one), tempo, play / rec, CPU
 *   MAIN   y  24..143  body bands + a menu box: the page's visual editor, or an overlay (picklist, HOME, punch-in,
 *                      the project picker, the preset name editor)
 *     LIVE             a rectangle of MAIN that moves with the sound (the LFO's dot, the envelopes' stage dots, the
 *                      kit's hits, the voices sounding): pushed alone, at most every GRV_LIVE_MS
 *     TOAST            a message box over the top of MAIN for a moment (a warning in the hot colour)
 *   STEPS  y 144..191  the step grid of the lane on the keys: trigs, locks, conditions, ratchets, the playhead
 *   KNOBS  y 192..239  dark strip: what K1..K4 edit, left to right, with their values and a 12-block LED bar
 *
 * Every drawing call below takes screen coordinates; a region draw sets the canvas to that rectangle (cv_oy for the
 * rows, grv_scr.vx for the columns) and runs the same drawing, clipped. CANDY-32 at 240 x 240: hard colour bands,
 * the 2 x 2 dither, bevelled menu boxes with a hard drop, pixel type (Terminus, ../build.sh), the 2 px grid. Colours
 * only from theme.h. No allocation, float only. */
#include "ui/theme.h"
#include "voice/chain.h"
#include "seq/live.h"

#define GRV_LIVE_MS 40u               /* the live rectangle's fastest push (25 a second) */

enum { GRV_MK_SOUND, GRV_MK_KIT, GRV_MK_ENV, GRV_MK_LFO, GRV_MK_FX, GRV_MK_GLO, GRV_MK_EDIT, GRV_MK_ARP,
       GRV_MK_PICK, GRV_MK_HOME, GRV_MK_PUNCH, GRV_MK_PROJECT, GRV_MK_NAME, GRV_MK_COUNT, GRV_MK_SOUNDS };

typedef struct {                      /* the header strip */
    int16_t track, pattern, queued, bpm, cpu;
    uint8_t playing, rec, warn, lofi; /* lofi: the track plays lowered, 1 22 kHz, 2 11 kHz (a tag after the engine) */
    char engine[8], preset[10];
} scr_head_t;

typedef struct {                      /* the knob strip */
    char label[4][10], value[4][10];
    uint8_t used[4], locked[4];
    int16_t unit[4];                  /* the value's place in its range, 0..256 (-1: no bar) */
} scr_knobs_t;

typedef struct {                      /* the step grid */
    int16_t step, sel, page0, len, page, npages;
    uint16_t trigs, locks, held, accent, maybe;   /* maybe: a probability under 100 % or a condition */
    uint8_t ratch[16];
    char lane[8];                     /* a kit sound's name */
    uint8_t sec, rsv[3];              /* a SIZE 22 kit: 'A' / 'B', the sound's section (0: none) */
} scr_steps_t;

typedef struct {                      /* the main box (what does not move by itself) */
    uint8_t kind, page, bank, nbanks;
    union {
        struct { char eng[10], preset[10], names[5][4][8]; uint8_t lo; } snd;   /* names[4]: TUNE */
        struct { char names[11][8]; uint8_t sel, sec; uint16_t trigs; } kit;   /* sec: 0, 'A' / 'B' (SIZE 22) */
        struct { int16_t fc, reso, type, envamt, fe[6], ae[6]; } env;
        struct { uint8_t idx, shape, random, rsv; int16_t depth, phase; char dest[8]; } lfo;
        struct { int16_t ins[2], snd[2], tap8, fdbk, dmode, rdecay, rpre, rsize; } fx;
        struct { int16_t vol[GROOVE_TRACKS], pan[GROOVE_TRACKS]; uint16_t mute, solo; uint8_t sel, rsv,
                 eng[GROOVE_TRACKS]; uint16_t scale; uint8_t root, rsv2;
                 int16_t mins[2], eq[4], thresh, ratio, ceil;
                 uint8_t quant, qstr, cin, click, clvl, cpu, rsv3[2];   /* (REC, CLICK: project_rec_t's; cpu: CPU
                                                                         * MODE, the device's, core.h CORE_CPU_*) */
                 uint8_t rate[GROOVE_TRACKS];   /* LO-FI: each track's rate (rsh; 0xFF MIDI), GRIT bits */
                 uint16_t grit;
                 uint8_t mtm, kvel, klvl, keys; } glo;   /* PERFORM: MUTE AT, KEY VEL, LEVEL, KEYS (project_perf_t's) */
        struct { int16_t step; uint8_t trig, accent, ratch, prob, cond, vel, len; int8_t micro, ramp; } edit;
        struct { uint8_t kit, lo, larp, lmode, loct, lgate, rsv[2]; } arp;   /* the track's LIVE CHORD and ARP */
        nav_pick_t pick;
        struct { uint16_t mute, solo, wmute, wsolo; uint8_t fill, tm, solo_page, rsv; } home;   /* w*: waiting; tm:
                                                                                         * MUTE AT */
        struct { char names[11][8]; uint16_t mute, solo, wmute, wsolo; uint8_t track, tm, sec, xsolo; } sounds;
                                      /* sec: 0, 'A' / 'B' (SIZE 22); xsolo: a solo in its other section */
        struct { char target[10]; uint8_t rec, writing, page, latched, sel, cur, edit, s0, len; int8_t ph;
                 uint16_t mine, other, held; } punch;   /* sel: on this page; edit: the lane editor (s0 its page's
                                                           * first step, ph the playhead there, -1 none) */
        struct { uint8_t slot, action, cur, ask; uint32_t used; } prj;   /* ask: its CLEAR waits for a second SAVE */
        struct { char name[10]; uint8_t pos, slot, nslots, rsv; uint32_t used; } name;
        struct { uint8_t left, beats, rsv[2]; } count;   /* the count-in: beats left (1: the last), of beats */
    } u;
} scr_main_t;

typedef struct {                      /* the live part of the main box */
    uint32_t notes[4];                /* the track's notes sounding (a bit per MIDI note) */
    uint16_t hits;                    /* kit: sounds sounding; GLO, HOME: tracks sounding; punch-in: FX sounding */
    uint8_t stage[2], t[2], lvl[2];   /* ENV: the newest voice's filter / amp envelope: stage, place 0..255, level */
    uint8_t ph, rsv;                  /* LFO: phase 0..255 */
    int8_t out;                       /* LFO: output -127..127 (before DEPTH) */
    int8_t scope[54];                 /* LFO random shapes: the last output in each 4 px of the cycle */
    /* ARP: the track's live arp (its notes in play order: sorted, or as played for ORDER), the place
     * in its cycle of the note playing, the list place last played, LATCH holding it with no key; the live chord */
    uint8_t an, acur, alast, alatch;
    uint8_t anote[8], chord[4];
} scr_live_t;

typedef struct { char msg[2][24]; uint8_t warn, rsv[3]; } scr_toast_t;

typedef struct {
    scr_head_t head;
    scr_main_t main;
    scr_live_t live;
    scr_toast_t toast;
    scr_steps_t steps;
    scr_knobs_t knobs;
} screen_view_t;

enum { GRV_CO_BLACK, GRV_CO_BEVHI, GRV_CO_BEVLO, GRV_CO_CAP, GRV_CO_TITLE, GRV_CO_GLOW, GRV_CO_TEXT, GRV_CO_MUTED,
       GRV_CO_DIM, GRV_CO_LAMPON, GRV_CO_LAMPOFF, GRV_CO_V2, GRV_CO_V3, GRV_CO_V4, GRV_CO_HOT, GRV_CO_N };

static struct {
    uint16_t band[TH_BODY_BANDS][2][2];   /* body band colours: [band][dithered][shadowed] */
    uint16_t menu[4][2];                   /* menu box bands, plain and dithered */
    uint16_t c[GRV_CO_N];
    screen_view_t shown;
    uint32_t live_at;                      /* the live rectangle's last push (ms) */
    int32_t vx, rx0, ry0, rx1, ry1;        /* the region being drawn, screen coordinates */
} grv_scr;

#define GC(n) (grv_scr.c[GRV_CO_##n])

static void screen_init(void)
{
    static const uint32_t MENU_BANDS[4] = {TH_MENU_TOP, TH_MENU_MID, TH_MENU, TH_MENU};
    static const uint32_t COL[GRV_CO_N] = {TH_EDGE, TH_BEVEL_HI, TH_BEVEL_LO, TH_CAP, TH_TITLE, TH_GLOW, TH_TEXT,
                                           TH_MUTED, TH_DIM, TH_LAMP_ON, TH_LAMP_OFF, TH_VOICE2, TH_VOICE3,
                                           TH_VOICE4, TH_HOT};
    uint32_t b, d, s;
    for (b = 0; b < TH_BODY_BANDS; b++) {
        uint32_t c = th_mix(TH_BODY_TOP, TH_BODY_BOT, b * 256u / (TH_BODY_BANDS - 1u));
        for (d = 0; d < 2u; d++)
            for (s = 0; s < 2u; s++)
                grv_scr.band[b][d][s] = th_565(th_scale(th_scale(c, d ? TH_DITHER_DARK : 256u), s ? TH_SHADOW : 256u));
    }
    for (b = 0; b < 4u; b++) {
        grv_scr.menu[b][0] = th_565(MENU_BANDS[b]);
        grv_scr.menu[b][1] = th_565(th_scale(MENU_BANDS[b], TH_DITHER_DARK));
    }
    for (b = 0; b < GRV_CO_N; b++)
        grv_scr.c[b] = th_565(COL[b]);
}

/* ------------------------------------------------------------- primitives --- */
static int32_t grv_min(int32_t a, int32_t b) { return a < b ? a : b; }
static int32_t grv_max(int32_t a, int32_t b) { return a > b ? a : b; }

static void grv_begin(int32_t x, int32_t y, int32_t w, int32_t h)
{
    cv_begin((uint32_t)w, (uint32_t)h, GC(BLACK));
    cv_oy = -y;                       /* (after cv_begin, which resets it) rows y.. of the screen */
    grv_scr.vx = grv_scr.rx0 = x;
    grv_scr.ry0 = y;
    grv_scr.rx1 = x + w;
    grv_scr.ry1 = y + h;
}

static void grv_end(void)
{
    cv_oy = 0;
    cv_blit((uint32_t)grv_scr.rx0, (uint32_t)grv_scr.ry0);
}

static int grv_hit(int32_t x, int32_t y, int32_t w, int32_t h)   /* the rectangle touches the region */
{
    return x < grv_scr.rx1 && x + w > grv_scr.rx0 && y < grv_scr.ry1 && y + h > grv_scr.ry0;
}

static void grv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    if (w > 0 && h > 0)
        cv_rect(x - grv_scr.vx, y, w, h, c);
}

static int32_t grv_text(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    return cv_text(x - grv_scr.vx, y, f, s, c) + grv_scr.vx;
}

static void grv_outline(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    grv_rect(x, y, w, 2, c);
    grv_rect(x, y + h - 2, w, 2, c);
    grv_rect(x, y, 2, h, c);
    grv_rect(x + w - 2, y, 2, h, c);
}

/* a 2 x 2 checker over a rectangle: a step that plays only sometimes */
static void grv_checker(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j;
    for (j = 0; j < h; j += 2)
        for (i = (j >> 1 & 1) * 2; i < w; i += 4)
            grv_rect(x + i, y + j, grv_min(2, w - i), grv_min(2, h - j), c);
}

/* the body's bands, dithered on the checker, shadowed if asked (clipped to the region) */
static void grv_body(int32_t x, int32_t y, int32_t w, int32_t h, int shadow)
{
    int32_t x0 = grv_max(x, grv_scr.rx0), x1 = grv_min(x + w, grv_scr.rx1);
    int32_t y0 = grv_max(y, grv_scr.ry0), y1 = grv_min(y + h, grv_scr.ry1), i, j;
    for (j = y0; j < y1; j++) {
        int32_t b = j * (int32_t)TH_BODY_BANDS / 240;
        b = b < 0 ? 0 : b >= (int32_t)TH_BODY_BANDS ? (int32_t)TH_BODY_BANDS - 1 : b;
        for (i = x0; i < x1; i++)
            cv_pset(i - grv_scr.vx, j, grv_scr.band[b][(i + j) & 1][shadow]);
    }
}

/* menu bands over a rectangle: nb bands top to bottom, the dither */
static void grv_menu_fill(int32_t x, int32_t y, int32_t w, int32_t h, int32_t nb)
{
    int32_t x0 = grv_max(x, grv_scr.rx0), x1 = grv_min(x + w, grv_scr.rx1);
    int32_t y0 = grv_max(y, grv_scr.ry0), y1 = grv_min(y + h, grv_scr.ry1), i, j;
    for (j = y0; j < y1; j++) {
        int32_t b = (j - y) * nb / h;
        for (i = x0; i < x1; i++)
            cv_pset(i - grv_scr.vx, j, grv_scr.menu[b][(i + j) & 1]);
    }
}

/* a menu box: the hard drop, the black edge, 4 bands with the dither, a 2 px bevel */
static void grv_box(int32_t x, int32_t y, int32_t w, int32_t h)
{
    grv_body(x + 4, y + h, w, 4, 1);
    grv_body(x + w, y + 4, 4, h - 4, 1);
    grv_rect(x - 1, y - 1, w + 2, h + 2, GC(BLACK));
    grv_menu_fill(x, y, w, h, 4);
    grv_rect(x, y, w, 2, GC(BEVHI));
    grv_rect(x, y, 2, h, GC(BEVHI));
    grv_rect(x, y + h - 2, w, 2, GC(BEVLO));
    grv_rect(x + w - 2, y, 2, h, GC(BEVLO));
}

static void grv_copy(char *d, const char *s, uint32_t max)
{
    uint32_t i;
    for (i = 0; i + 1u < max && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void grv_int(char *b, int32_t v, int width)   /* v >= 0, zero-padded to width */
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

static int grv_differ(const void *a, const void *b, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)a, *q = (const uint8_t *)b;
    uint32_t i;
    for (i = 0; i < n; i++)
        if (p[i] != q[i])
            return 1;
    return 0;
}

static void grv_put(void *d, const void *s, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    uint32_t i;
    for (i = 0; i < n; i++)
        p[i] = q[i];
}

/* a vertical run, 2 px wide, from y0 to y1 (a curve's column joined to the last one) */
static void grv_vrun(int32_t x, int32_t y0, int32_t y1, uint16_t c)
{
    int32_t a = grv_min(y0, y1) & ~1, b = grv_max(y0, y1) & ~1;
    grv_rect(x & ~1, a, 2, b - a + 2, c);
}

static void grv_text_c(int32_t x, int32_t w, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    grv_text(x + (w - text_w(f, s)) / 2, y, f, s, c);
}

/* ------------------------------------------------------------------ head --- */
static void grv_head(const scr_head_t *h)
{
    char t[12];
    int32_t x, k;
    grv_menu_fill(0, 0, 240, 22, 3);
    grv_rect(0, 22, 240, 2, GC(CAP));
    grv_int(t, h->track + 1, 1);                     /* the track: black on glow (1-12: two digits wider) */
    k = h->track >= 9 ? 26 : 16;
    grv_rect(4, 4, k, 16, GC(GLOW));
    grv_text_c(4, k, 4, &FONT_B, t, GC(BLACK));
    x = grv_text(8 + k, 6, &FONT_XS, h->engine, GC(TEXT));
    if (h->lofi)                                     /* the lo-fi rate's tag (the engine then by its short name) */
        x = grv_text(x + 4, 6, &FONT_XS, h->lofi == 2u ? "11K" : "22K", GC(GLOW));
    if (h->preset[0])
        grv_text(x + 6, 6, &FONT_XS, h->preset, GC(MUTED));
    project_pattern_name((uint32_t)h->pattern, t);      /* the pattern (A1 .. D16), the queued one in glow */
    x = grv_text(122, 6, &FONT_XS, t, GC(TEXT));
    if (h->queued >= 0) {
        x = grv_text(x, 6, &FONT_XS, ">", GC(MUTED));
        project_pattern_name((uint32_t)h->queued, t);
        grv_text(x, 6, &FONT_XS, t, GC(GLOW));
    }
    grv_int(t, h->bpm, 1);
    grv_text(164, 6, &FONT_XS, t, GC(TEXT));
    grv_rect(184, 4, 26, 16, GC(BLACK));             /* the lamps: play (glow), rec (lamp red), off grey */
    for (k = 0; k < 3; k++)
        grv_rect(188 + k * 2, 6 + k * 2, 2, 12 - k * 4, h->playing ? GC(GLOW) : GC(LAMPOFF));
    {
        uint16_t c = h->rec ? GC(LAMPON) : GC(LAMPOFF);
        grv_rect(200, 8, 4, 2, c);
        grv_rect(198, 10, 8, 4, c);
        grv_rect(200, 14, 4, 2, c);
    }
    grv_int(t, h->cpu > 999 ? 999 : h->cpu, 1);       /* the measured CPU of the busier core */
    for (k = 0; t[k]; k++)
        ;
    t[k++] = '%', t[k] = 0;
    grv_text(236 - text_w(&FONT_XS, t), 6, &FONT_XS, t, h->warn ? GC(HOT) : GC(TEXT));
}

/* ----------------------------------------------------------------- knobs --- */
static void grv_knobs(const scr_knobs_t *k)
{
    uint32_t i;
    grv_menu_fill(0, 192, 240, 48, 3);
    grv_rect(0, 192, 240, 2, GC(CAP));
    for (i = 0; i < 4u; i++) {
        int32_t x = (int32_t)i * 60, b;
        int big = text_w(&FONT_B, k->value[i]) <= 52;
        uint16_t vc = !k->used[i] ? GC(DIM) : k->locked[i] ? GC(GLOW) : GC(TEXT);
        if (i)
            grv_rect(x, 196, 2, 40, GC(BEVHI));      /* the cells' rule */
        grv_text(x + 6, 197, &FONT_XS, k->label[i], k->used[i] ? GC(MUTED) : GC(DIM));
        grv_text(x + 6, big ? 211 : 213, big ? &FONT_B : &FONT_XS, k->value[i], vc);
        if (k->used[i] && k->unit[i] >= 0) {         /* the knob's LED bar: 12 blocks */
            int32_t lit = (k->unit[i] * 12 + 128) / 256;
            lit = lit < 1 ? 1 : lit;
            for (b = 0; b < 12; b++)
                grv_rect(x + 6 + b * 4, 230, 2, 4, b < lit ? (k->locked[i] ? GC(GLOW) : GC(TEXT)) : GC(CAP));
        }
    }
}

/* ----------------------------------------------------------------- steps --- */
static void grv_steps(const scr_steps_t *s)
{
    char t[8];
    int32_t i, x;
    grv_body(0, 144, 240, 48, 0);
    grv_box(4, 146, 232, 42);
    x = grv_text(10, 148, &FONT_XS, "STEP", GC(MUTED));
    if (s->sel >= 0) {
        grv_int(t, s->page0 + s->sel + 1, 2);
        x = grv_text(x + 6, 148, &FONT_XS, t, GC(TEXT));
    } else {
        x = grv_text(x + 6, 148, &FONT_XS, "--", GC(DIM));
    }
    if (s->sec)                                       /* a SIZE 22 kit's section */
        x = grv_text(x + 12, 148, &FONT_XS, s->sec == 'B' ? "B" : "A", GC(GLOW)) - 6;
    if (s->lane[0])
        grv_text(x + 12, 148, &FONT_XS, s->lane, GC(TEXT));
    for (i = 0; i < s->npages && s->npages > 1; i++) {   /* the pages of the track's length */
        int32_t px = 226 - (s->npages - 1 - i) * 10;
        if (i == s->page)
            grv_rect(px, 151, 6, 6, GC(GLOW));
        else
            grv_outline(px, 151, 6, 6, GC(CAP));
    }
    for (i = 0; i < 16; i++) {
        int32_t sx = 8 + i * 14, y = 162;
        int on = s->trigs >> i & 1u, ph = i == s->step, held = s->held >> i & 1u;
        uint16_t fill = held ? GC(TEXT) : ph ? GC(GLOW) : s->accent >> i & 1u ? GC(TEXT) : GC(V2);
        if (s->page0 + i >= s->len)
            continue;                                 /* past the track's length: nothing there */
        if (on || held) {
            grv_rect(sx, y, 12, 16, fill);
            if (on && (s->maybe >> i & 1u))          /* a probability or a condition: sometimes */
                grv_checker(sx, y, 12, 16, GC(BLACK));
            if (on && s->ratch[i] > 1u) {
                t[0] = (char)('0' + s->ratch[i]), t[1] = 0;
                grv_text(sx + 3, y + 2, &FONT_XS, t, GC(BLACK));
            }
        } else {
            grv_outline(sx, y, 12, 16, ph ? GC(GLOW) : GC(CAP));
        }
        if (ph && on)
            grv_outline(sx, y, 12, 16, GC(GLOW));
        if (s->locks >> i & 1u)
            grv_rect(sx, 180, 12, 2, GC(V3));        /* it has p-locks */
        if (i == s->sel)
            grv_rect(sx + 2, 183, 8, 2, GC(TEXT));   /* the selected step (EDIT, ARP) */
    }
}

/* ------------------------------------------------------------ main pages --- */
static const char *const GRV_BANKS[PAGE_COUNT][NAV_GLO_BANKS] = {
    {"1", "2", "3", "4"},
    {"FILTER", "FILTER", "F ENV", "F ENV", "AMP ENV", "AMP ENV"},
    {"LFO 1", "LFO 1", "LFO 2", "LFO 2", "LFO 3", "LFO 3"},
    {"INSERT 1", "INSERT 1", "INSERT 2", "INSERT 2", "SENDS", "DELAY", "DELAY", "REVERB", "REVERB"},
    {"MIX", "TRACK", "LO-FI", "MIDI", "GLOBAL", "REC", "CLICK", "PERFORM", "M INS 1", "M INS 1", "M INS 2", "M INS 2",
     "EQ", "COMP", "LIMITER"},
    {"STEP", "STEP"},
    {"LIVE CHORD", "LIVE ARP"}};
static const char *const GRV_KIT_BANKS[5] = {"DRUM 1-4", "DRUM 5-8", "SOUND", "SENDS", "TUNE"};
static const char *const GRV_ENG3[ENG_COUNT] = {"KIT", "BAS", "VA", "FM2", "STR", "BRS", "KEY", "MID", "SUB", "ORG",
                                                "MAL", "ENS", "FLU", "CHO", "WAV", "TEX"};
static const char *const GRV_FXI[FX_INSERT_COUNT] = FX_INSERT_NAMES;
static const char *const GRV_FXP[FXP_COUNT] = FXP_NAMES;

/* the box's title row: what the page is, which bank (and the banks as dots) */
static void grv_title(const char *title, const char *sub, int32_t bank, int32_t nbanks)
{
    int32_t x = grv_text(10, 32, &FONT_XS, title, GC(MUTED)), i;
    if (sub && sub[0])
        grv_text(x + 6, 32, &FONT_XS, sub, GC(TEXT));
    for (i = 0; i < nbanks && nbanks > 1; i++)
        grv_rect(230 - (nbanks - i) * 6, 36, 4, 4, i == bank ? GC(GLOW) : GC(CAP));
}

/* a fixed 3-octave keyboard from lo (a C): sounding notes bright, the chosen notes (mark) in voice 2, glow for the
 * first of them */
static void grv_keys(int32_t y, int32_t h, uint32_t lo, const uint32_t on[4], const int16_t *mark, uint32_t nmark)
{
    static const int8_t WI[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};   /* white index of a pitch class */
    uint32_t pass, s, k;
    int32_t bh = (h * 3 / 5) & ~1;
    for (pass = 0; pass < 2u; pass++)                 /* the white keys, then the black ones over them */
        for (s = 0; s < 36u; s++) {
            uint32_t note = lo + s, pc = note % 12u;
            int32_t w = (int32_t)(s / 12u) * 7, x;
            uint16_t c;
            int black = WI[pc] < 0;
            if ((uint32_t)black != pass)
                continue;
            w += black ? WI[pc - 1u] : WI[pc];
            c = black ? GC(BLACK) : GC(CAP);
            for (k = 0; k < nmark; k++)
                if (mark[k] == (int16_t)note)
                    c = k ? GC(V2) : GC(GLOW);
            if (on && (on[note >> 5 & 3u] >> (note & 31u) & 1u))
                c = GC(TEXT);
            if (black) {
                x = 16 + w * 10 + 4;
                grv_rect(x, y, 10, bh + 2, GC(BLACK));
                grv_rect(x + 2, y, 6, bh, c == GC(BLACK) ? GC(BEVHI) : c);
            } else {
                x = 16 + w * 10;
                grv_rect(x, y, 8, h, c);
            }
        }
}

static void grv_page_sound(const scr_main_t *m, const scr_live_t *l)
{
    int32_t x, b, k;
    char t[4];
    grv_title("SOUND", "", m->bank, m->nbanks);
    x = grv_text(10, 44, &FONT_M, m->u.snd.eng, GC(GLOW));
    if (m->u.snd.preset[0])
        grv_text(x + 10, 50, &FONT_B, m->u.snd.preset, GC(TEXT));
    for (b = 0; b < 5; b++) {                         /* the banks' map: the one on the knobs in text (5: TUNE) */
        int32_t y = 66 + b * 10;
        int cur = b == m->bank;
        grv_int(t, b + 1, 1);
        grv_text(10, y, &FONT_XS, t, cur ? GC(GLOW) : GC(DIM));
        for (k = 0; k < 4; k++)
            if (m->u.snd.names[b][k][0])
                grv_text(24 + k * 52, y, &FONT_XS, m->u.snd.names[b][k], cur ? GC(TEXT) : GC(DIM));
    }
    grv_keys(118, 12, m->u.snd.lo, l->notes, 0, 0);
}

static const uint8_t GRV_PAD_X[11] = {14, 32, 50, 72, 90, 112, 130, 148, 170, 188, 210};   /* like the black keys */

static void grv_page_kit(const scr_main_t *m, const scr_live_t *l)
{
    char t[12];
    int32_t s, n0 = m->u.kit.sec == 'B' ? 11 : 0;     /* (a SIZE 22 kit's section B: sounds 12-22) */
    grv_title(m->u.kit.sec ? (m->u.kit.sec == 'B' ? "KIT B" : "KIT A") : "KIT", GRV_KIT_BANKS[m->bank % 5u], m->bank,
              m->nbanks);
    for (s = 0; s < 11; s++) {
        int32_t x = GRV_PAD_X[s];
        int sel = s == m->u.kit.sel, hit = l->hits >> s & 1u;
        grv_int(t, n0 + s + 1, 1);
        if (hit || sel) {
            grv_rect(x, 48, 16, 26, hit ? GC(TEXT) : GC(GLOW));
            if (hit && sel)
                grv_outline(x, 48, 16, 26, GC(GLOW));
            grv_text_c(x, 16, 55, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(x, 48, 16, 26, m->u.kit.trigs >> s & 1u ? GC(V2) : GC(CAP));
            grv_text_c(x, 16, 55, &FONT_XS, t, GC(TEXT));
        }
    }
    for (s = 0; s < 11; s++) {                        /* the sounds' names */
        int32_t x = 10 + (s & 3) * 56, y = 82 + (s >> 2) * 14;
        grv_int(t, n0 + s + 1, 1);
        x = grv_text(x, y, &FONT_XS, t, GC(MUTED));
        grv_text(x + 6, y, &FONT_XS, m->u.kit.names[s], s == m->u.kit.sel ? GC(GLOW) : GC(TEXT));
    }
}

static float grv_bend(float x, float k) { return x / (x + k * (1.0f - x) + 1e-9f); }

/* an envelope on a steady time axis: each of A, D, R gets 2..54 px by its raw value, S a fixed 28 */
static void grv_env_graph(int32_t x, int32_t y, int32_t w, int32_t h, const int16_t *e, int on, uint32_t stage,
                          uint32_t t8, uint32_t lvl8, const char *label)
{
    int32_t wa = 2 + (e[0] * 26 / 127) * 2, wd = 2 + (e[1] * 26 / 127) * 2, ws = 28, wr = 2 + (e[3] * 26 / 127) * 2;
    int32_t x0 = x + 2, top = y + 4, span = h - 8, bot = top + span, i, py = bot;
    float s = (float)e[2] * 0.01f, ka = fm_exp2f((float)e[4] * 0.05f), kd = fm_exp2f((float)e[5] * 0.05f);
    uint16_t c = on ? GC(GLOW) : GC(DIM);
    grv_rect(x, bot + 2, w, 2, GC(CAP));
    grv_text(x + w - text_w(&FONT_XS, label) - 2, y, &FONT_XS, label, on ? GC(MUTED) : GC(DIM));
    for (i = 0; i <= wa + wd + ws + wr; i += 2) {
        float v, u;
        int32_t yy;
        if (i <= wa) {
            u = (float)i / (float)wa;
            v = 1.0f - grv_bend(1.0f - u, ka);
        } else if (i <= wa + wd) {
            u = (float)(i - wa) / (float)wd;
            v = s + (1.0f - s) * grv_bend(1.0f - u, kd);
        } else if (i <= wa + wd + ws) {
            v = s;
        } else {
            u = (float)(i - wa - wd - ws) / (float)wr;
            v = s * grv_bend(1.0f - u, kd);
        }
        yy = bot - (int32_t)(v * (float)span + 0.5f);
        grv_vrun(x0 + i, i ? py : yy, yy, c);
        py = yy;
    }
    if (on) {                                          /* the handles the knobs move */
        int32_t sy = (bot - (int32_t)(s * (float)span + 0.5f)) & ~1;
        grv_rect(x0 + wa - 1 & ~1, top - 2, 4, 4, GC(TEXT));
        grv_rect(x0 + wa + wd - 1 & ~1, sy - 1, 4, 4, GC(TEXT));
        grv_rect(x0 + wa + wd + ws - 1 & ~1, sy - 1, 4, 4, GC(TEXT));
        grv_rect(x0 + wa + wd + ws + wr - 1 & ~1, bot - 1, 4, 4, GC(TEXT));
    }
    if (stage != ENV_IDLE) {                           /* the last note: where its envelope is now */
        float tt = (float)t8 * (1.0f / 255.0f);
        int32_t dx = stage == ENV_ATTACK ? (int32_t)(tt * (float)wa)
                   : stage == ENV_DECAY ? wa + (int32_t)(tt * (float)wd)
                   : stage == ENV_SUSTAIN ? wa + wd + ws / 2 : wa + wd + ws + (int32_t)(tt * (float)wr);
        int32_t dy = bot - (int32_t)lvl8 * span / 255;
        grv_rect((x0 + dx - 3) & ~1, (dy - 3) & ~1, 6, 6, GC(V2));
    }
}

/* the filter's response on a steady axis: 20 Hz .. 18 kHz (log), -36 .. +24 dB */
static void grv_filter_graph(const scr_main_t *m)
{
    const int32_t gx = 12, gy = 46, gw = 216, gh = 84;
    float fc = (float)m->u.env.fc, r = (float)m->u.env.reso * 0.01f, k = 1.414f * (1.0f - r) + 0.06f * r;
    float oct = fm_log2f(900.0f);
    int32_t i, py = 0, hx, hy, d;
    float dbc = m->u.env.type == 1 ? 0.0f : -6.0206f * fm_log2f(k);   /* the response at the cutoff */
    grv_rect(gx, gy + 24 * (gh - 2) / 60, gw, 2, GC(BEVHI));   /* 0 dB */
    for (d = 100; d <= 10000; d *= 10) {                       /* the decades */
        int32_t xx = gx + (int32_t)(fm_log2f((float)d / 20.0f) / oct * (float)gw);
        grv_rect(xx & ~1, gy + gh - 6, 2, 6, GC(CAP));
    }
    for (i = 0; i <= gw; i += 2) {
        float f = 20.0f * fm_exp2f((float)i / (float)gw * oct), w = f / fc, a = 1.0f - w * w;
        float den = a * a + k * k * w * w;
        float num = m->u.env.type == 0 ? 1.0f : m->u.env.type == 1 ? k * k * w * w : w * w * w * w;
        float db = 3.0103f * (fm_log2f(num + 1e-12f) - fm_log2f(den + 1e-12f));
        int32_t yy;
        db = db > 24.0f ? 24.0f : db < -36.0f ? -36.0f : db;
        yy = gy + (int32_t)((24.0f - db) / 60.0f * (float)(gh - 2));
        grv_vrun(gx + i, i ? py : yy, yy, GC(GLOW));
        py = yy;
    }
    dbc = dbc > 24.0f ? 24.0f : dbc < -36.0f ? -36.0f : dbc;
    hy = gy + (int32_t)((24.0f - dbc) / 60.0f * (float)(gh - 2));
    hx = gx + (int32_t)(fm_log2f(fc / 20.0f) / oct * (float)gw);
    if (m->u.env.envamt) {                            /* where FILTER ENV takes the cutoff at its peak */
        float f2 = fc * fm_exp2f(CH_ENV_OCT * (float)m->u.env.envamt * 0.01f);
        int32_t x2;
        f2 = f2 < 20.0f ? 20.0f : f2 > 18000.0f ? 18000.0f : f2;
        x2 = gx + (int32_t)(fm_log2f(f2 / 20.0f) / oct * (float)gw);
        grv_rect(grv_min(hx, x2) & ~1, (hy + 8) & ~1, grv_max(2, (x2 > hx ? x2 - hx : hx - x2) & ~1), 2, GC(V3));
        grv_rect((x2 - 2) & ~1, (hy + 6) & ~1, 4, 6, GC(V3));
    }
    grv_rect((hx - 3) & ~1, (hy - 3) & ~1, 6, 6, GC(TEXT));
}

static void grv_page_env(const scr_main_t *m, const scr_live_t *l)
{
    grv_title("ENV", GRV_BANKS[PAGE_ENV][m->bank % 6u], m->bank, m->nbanks);
    if (m->bank < 2u) {
        grv_filter_graph(m);
        return;
    }
    grv_env_graph(10, 44, 220, 42, m->u.env.fe, m->bank < 4u, l->stage[0], l->t[0], l->lvl[0], "FILTER");
    grv_env_graph(10, 88, 220, 42, m->u.env.ae, m->bank >= 4u, l->stage[1], l->t[1], l->lvl[1], "AMP");
}

static void grv_page_lfo(const scr_main_t *m, const scr_live_t *l)
{
    const int32_t gx = 12, gy = 60, gw = 216, gh = 70, cy = gy + gh / 2, amp = 32;
    float dep = (float)m->u.lfo.depth * 0.01f;
    int32_t i, py = cy, pr = cy, x;
    grv_title("LFO", GRV_BANKS[PAGE_LFO][m->bank % 6u], m->bank, m->nbanks);
    x = grv_text(10, 46, &FONT_XS, "TO", GC(MUTED));
    grv_text(x + 6, 46, &FONT_XS, m->u.lfo.dest, m->u.lfo.dest[0] == '-' ? GC(DIM) : GC(GLOW));
    grv_rect(gx, cy - 1 & ~1, gw, 2, GC(BEVHI));
    if (m->u.lfo.random) {                             /* a random shape: what it really put out, a cycle long */
        for (i = 0; i < 54; i++) {
            int32_t yy = cy - (int32_t)((float)l->scope[i] * (1.0f / 127.0f) * dep * (float)amp);
            grv_rect(gx + i * 4, yy & ~1, 4, 2, GC(GLOW));
        }
    } else {
        for (i = 0; i <= gw; i += 2) {
            float v = lfo_shape(m->u.lfo.shape, (float)i / (float)gw, 0.0f, 0.0f);
            int32_t yr = cy - (int32_t)(v * (float)amp), yy = cy - (int32_t)(v * dep * (float)amp);
            grv_vrun(gx + i, i ? pr : yr, yr, GC(DIM));     /* the shape at full depth, dimmed */
            grv_vrun(gx + i, i ? py : yy, yy, GC(GLOW));
            py = yy, pr = yr;
        }
    }
    {
        int32_t dx = gx + (int32_t)l->ph * gw / 255, dy = cy - (int32_t)((float)l->out * (1.0f / 127.0f) * dep * (float)amp);
        grv_rect((dx - 3) & ~1, (dy - 3) & ~1, 6, 6, GC(V2));
    }
}

/* a node of a signal chain: its name, a value (or none), lit when the knobs are on it */
static void grv_node(int32_t x, int32_t y, int32_t w, int32_t h, const char *label, const char *value, int on)
{
    int32_t tx;
    grv_outline(x, y, w, h, on ? GC(GLOW) : GC(CAP));
    tx = grv_text(x + 6, y + (h - 12) / 2, &FONT_XS, label, on ? GC(TEXT) : GC(MUTED));
    if (value)
        grv_text(tx + 6, y + (h - 12) / 2, &FONT_XS, value, on ? GC(GLOW) : GC(TEXT));
}

static void grv_arrow(int32_t x, int32_t y, int32_t w)
{
    grv_rect(x, y, w - 2, 2, GC(CAP));
    grv_rect(x + w - 4, y - 2, 2, 6, GC(CAP));
}

static void grv_page_fx(const scr_main_t *m)
{
    uint32_t b = m->bank;
    int32_t i;
    grv_title("FX", GRV_BANKS[PAGE_FX][b % 9u], (int32_t)b, m->nbanks);
    grv_node(8, 46, 92, 26, "1", GRV_FXI[m->u.fx.ins[0] % FX_INSERT_COUNT], b < 2u);
    grv_arrow(100, 58, 10);
    grv_node(110, 46, 92, 26, "2", GRV_FXI[m->u.fx.ins[1] % FX_INSERT_COUNT], b == 2u || b == 3u);
    grv_arrow(202, 58, 10);
    grv_text(212, 53, &FONT_XS, "OUT", GC(MUTED));
    for (i = 0; i < 2; i++) {                          /* the sends: their level as a bar */
        int32_t x = 8 + i * 112, w = 104;
        int on = b == 4u || b == 5u + (uint32_t)i * 2u || b == 6u + (uint32_t)i * 2u;
        grv_outline(x, 78, w, 26, on ? GC(GLOW) : GC(CAP));
        grv_text(x + 6, 80, &FONT_XS, i ? "B REVERB" : "A DELAY", on ? GC(TEXT) : GC(MUTED));
        grv_rect(x + 6, 94, w - 12, 4, GC(BEVHI));
        grv_rect(x + 6, 94, ((w - 12) * m->u.fx.snd[i] / 127) & ~1, 4, GC(V2));
    }
    if (b == 5u || b == 6u) {                         /* the delay's taps on 2 bars, fading by FDBK */
        float g = 1.0f, fb = (float)m->u.fx.fdbk * 0.0095f;
        int32_t k;
        grv_rect(12, 128, 216, 2, GC(CAP));
        for (k = 0; k <= 8; k++)
            grv_rect(12 + k * 27 & ~1, 124, 2, 4, GC(CAP));
        for (k = 1; k < 64 && m->u.fx.tap8 > 0; k++) {
            int32_t x = 12 + k * m->u.fx.tap8 * 216 / 256, h = (int32_t)(22.0f * g) & ~1;
            if (x > 226)
                break;
            grv_rect((x - 2) & ~1, 126 - grv_max(h, 2), 4, grv_max(h, 2),
                     m->u.fx.dmode == DLY_PING && !(k & 1) ? GC(V3) : GC(V2));
            g *= fb;
        }
    } else if (b == 7u || b == 8u) {                  /* the reverb: pre-delay, then the tail by DECAY and SIZE */
        int32_t x0 = 12 + m->u.fx.rpre * 40 / 100 & ~1, w = 8 + m->u.fx.rdecay * 160 / 100 & ~1;
        int32_t h = 6 + m->u.fx.rsize * 14 / 100 & ~1, k;
        grv_rect(12, 128, 216, 2, GC(CAP));
        for (k = 0; k < 6; k++)
            grv_rect(x0 + k * w / 6 & ~1, 126 - (h * (6 - k) / 6 & ~1), (w / 6 + 1) & ~1, h * (6 - k) / 6 & ~1, GC(V3));
    }
}

static void grv_kv(int32_t x, int32_t y, const char *k, const char *v, uint16_t vc)   /* "KEY  value" */
{
    x = grv_text(x, y, &FONT_XS, k, GC(MUTED));
    grv_text(x + 8, y, &FONT_XS, v, vc);
}

static void grv_page_glo(const scr_main_t *m, const scr_live_t *l)
{
    uint32_t b = m->bank;
    char t[4];
    int32_t i;
    int32_t f0 = m->u.glo.sel >= 8u ? (int32_t)GROOVE_TRACKS - 8 : 0;   /* 8 strips: tracks 1-8, or 5-12 */
    grv_title("GLO", GRV_BANKS[PAGE_GLO][b % NAV_GLO_BANKS], (int32_t)b, m->nbanks);
    if (NAV_GLO_MIXER(b)) {                           /* the mixer: 8 strips of the 12, the selected track's 8 */
        for (i = f0; i < f0 + 8; i++) {
            int32_t sx = 8 + (i - f0) * 28, h = (m->u.glo.vol[i] * 40 / 127) & ~1, px;
            int sel = i == m->u.glo.sel, solo = m->u.glo.solo >> i & 1u;
            int out = (m->u.glo.mute >> i & 1u) || (m->u.glo.solo && !solo);
            grv_int(t, i + 1, 1);
            if (solo) {
                grv_rect(sx, 46, i >= 9 ? 12 : 10, 12, GC(LAMPON));
                grv_text(sx + 2, 46, &FONT_XS, t, GC(BLACK));
            } else {
                grv_text(sx + 2, 46, &FONT_XS, t, sel ? GC(GLOW) : out ? GC(DIM) : GC(TEXT));
            }
            grv_rect(sx + 12, 46, 10, 10, GC(BLACK));   /* sounding now */
            grv_rect(sx + 14, 48, 6, 6, l->hits >> i & 1u ? GC(LAMPON) : GC(LAMPOFF));
            grv_text(sx + 2, 60, &FONT_XS, GRV_ENG3[m->u.glo.eng[i] % ENG_COUNT], out ? GC(DIM) : GC(MUTED));
            grv_outline(sx + 4, 74, 16, 44, sel ? GC(GLOW) : GC(CAP));
            grv_rect(sx + 6, 116 - h, 12, h, out ? GC(DIM) : sel ? GC(GLOW) : GC(V2));
            px = sx + 2 + (m->u.glo.pan[i] * 16 / 256 & ~1);
            grv_rect(sx + 2, 124, 20, 2, GC(BEVHI));
            grv_rect(px, 122, 4, 6, GC(TEXT));
        }
    } else if (b == NAV_GLO_LOFI) {                   /* LO-FI: each track's rate as three cells, GRIT in voice 3 */
        static const char *const RN[3] = {"44", "22", "11"};
        for (i = f0; i < f0 + 8; i++) {
            int32_t sx = 8 + (i - f0) * 28, r;
            uint32_t rt = m->u.glo.rate[i];
            int sel = i == m->u.glo.sel, midi = rt >= 3u, grit = (m->u.glo.grit >> i & 1u) != 0u;
            grv_int(t, i + 1, 1);
            grv_text(sx + 2, 46, &FONT_XS, t, sel ? GC(GLOW) : midi ? GC(DIM) : GC(TEXT));
            grv_text(sx + 2, 58, &FONT_XS, GRV_ENG3[m->u.glo.eng[i] % ENG_COUNT], midi ? GC(DIM) : GC(MUTED));
            for (r = 0; r < 3; r++) {
                int32_t y = 72 + r * 16;
                if (!midi && (uint32_t)r == rt) {
                    grv_rect(sx + 2, y, 22, 14, grit ? GC(V3) : sel ? GC(GLOW) : GC(V2));
                    grv_text_c(sx + 2, 22, y + 2, &FONT_XS, RN[r], GC(BLACK));
                } else {
                    grv_outline(sx + 2, y, 22, 14, GC(CAP));
                    grv_text_c(sx + 2, 22, y + 2, &FONT_XS, RN[r], GC(DIM));
                }
            }
            if (!midi)
                grv_text(sx + 2, 122, &FONT_XS, grit ? "GRT" : "CLN", grit ? GC(TEXT) : GC(MUTED));
        }
    } else if (b == NAV_GLO_GLOBAL) {                 /* the scale on an octave: root in glow, scale notes in voice 2 */
        static const uint8_t WN[7] = {0, 2, 4, 5, 7, 9, 11}, BN[5] = {1, 3, 6, 8, 10}, BX[5] = {0, 1, 3, 4, 5};
        static const char *const NM[7] = {"C", "D", "E", "F", "G", "A", "B"};
        for (i = 0; i < 7; i++) {
            int32_t x = 16 + i * 30;
            uint32_t n = WN[i];
            int in = m->u.glo.scale >> n & 1u, root = n == m->u.glo.root;
            if (in) {
                grv_rect(x, 48, 28, 80, root ? GC(GLOW) : GC(V2));
                grv_text_c(x, 28, 114, &FONT_XS, NM[i], GC(BLACK));
            } else {
                grv_outline(x, 48, 28, 80, GC(CAP));
                grv_text_c(x, 28, 114, &FONT_XS, NM[i], GC(DIM));
            }
        }
        for (i = 0; i < 5; i++) {
            int32_t x = 16 + (BX[i] + 1) * 30 - 10;
            uint32_t n = BN[i];
            int in = m->u.glo.scale >> n & 1u, root = n == m->u.glo.root;
            grv_rect(x - 2, 46, 22, 46, GC(BLACK));
            if (in)
                grv_rect(x, 48, 18, 42, root ? GC(GLOW) : GC(V2));
            else
                grv_outline(x, 48, 18, 42, GC(CAP));
        }
    } else if (b == NAV_GLO_REC) {                    /* REC: the grid's points on 16 steps, the strength */
        static const char *const QN[4] = {"AS PLAYED", "1/16", "1/8", "1/4"}, *const CN[3] = {"OFF", "1 BAR", "2 BARS"};
        uint32_t g = m->u.glo.quant == 3u ? 4u : m->u.glo.quant;
        int32_t w = (int32_t)m->u.glo.qstr * 216 / 100 & ~1;
        for (i = 0; i < 16; i++) {
            int32_t x = 8 + i * 14;
            if (g && i % (int32_t)g == 0)
                grv_rect(x, 46, 12, 20, GC(GLOW));
            else
                grv_outline(x, 46, 12, 20, GC(CAP));
        }
        grv_kv(12, 72, "GRID", QN[m->u.glo.quant & 3u], g ? GC(TEXT) : GC(DIM));
        grv_rect(12, 88, 216, 6, GC(CAP));            /* the strength: how far a note moves to its point */
        if (g && w)
            grv_rect(12, 88, w, 6, GC(V2));
        grv_kv(12, 104, "COUNT-IN", CN[m->u.glo.cin % 3u], m->u.glo.cin ? GC(TEXT) : GC(DIM));
    } else if (b == NAV_GLO_CLICK) {                  /* CLICK: a bar's four beats, the first accented; the level */
        static const char *const KN[3] = {"OFF", "REC ONLY", "ALWAYS"};
        int on = m->u.glo.click != 0u;
        int32_t w = (int32_t)m->u.glo.clvl * 216 / 100 & ~1;
        for (i = 0; i < 4; i++) {
            int32_t x = 12 + i * 56, h = i ? 20 : 28;
            if (on)
                grv_rect(x, 74 - h, 40, h, i ? GC(V2) : GC(GLOW));
            else
                grv_outline(x, 74 - h, 40, h, GC(CAP));
        }
        grv_kv(12, 80, "CLICK", KN[m->u.glo.click % 3u], on ? GC(TEXT) : GC(DIM));
        grv_rect(12, 98, 216, 6, GC(CAP));
        if (on && w)
            grv_rect(12, 98, w, 6, GC(V2));
        grv_kv(12, 112, "CPU MODE", m->u.glo.cpu ? "LOW LAT" : "POWER", GC(TEXT));   /* (K4: the device's) */
    } else if (b == NAV_GLO_PERF) {                   /* PERFORM: when a mute lands; the keys' velocity in -> out */
        static const char *const TN[3] = {"NOW", "NEXT BAR", "PATTERN"};
        int fixed = m->u.glo.kvel != 0u;
        int32_t py = 0, lv = (int32_t)m->u.glo.klvl;
        char t3[4];
        for (i = 0; i < 3; i++) {
            int32_t x = 12 + i * 74;
            if ((uint32_t)i == m->u.glo.mtm % 3u) {
                grv_rect(x, 46, 68, 18, GC(GLOW));
                grv_text_c(x, 68, 50, &FONT_XS, TN[i], GC(BLACK));
            } else {
                grv_outline(x, 46, 68, 18, GC(CAP));
                grv_text_c(x, 68, 50, &FONT_XS, TN[i], GC(DIM));
            }
        }
        grv_int(t3, lv, 1);
        grv_kv(12, 72, "KEY VEL", fixed ? "FIXED" : "ON", GC(TEXT));
        if (fixed)
            grv_kv(100, 72, "LEVEL", t3, GC(TEXT));
        grv_kv(164, 72, "KEYS", m->u.glo.keys ? "SCALE" : "PIANO", GC(TEXT));
        grv_outline(12, 86, 216, 44, GC(CAP));        /* a key's touch (left to right) -> the velocity played */
        for (i = 0; i <= 208; i += 2) {
            int32_t yy = 126 - ((fixed ? lv : 1 + i * 126 / 208) * 36 / 127 & ~1);
            grv_vrun(16 + i, i ? py : yy, yy, fixed ? GC(GLOW) : GC(V2));
            py = yy;
        }
    } else {                                          /* the master chain (its banks from NAV_GLO_MASTER0) */
        static const char *const ST[3] = {"EQ", "COMP", "LIMIT"};
        b = b - NAV_GLO_MASTER0 + 4u;
        grv_node(8, 46, 104, 24, "1", GRV_FXI[m->u.glo.mins[0] % FX_INSERT_COUNT], b == 4u || b == 5u);
        grv_arrow(112, 56, 12);
        grv_node(124, 46, 106, 24, "2", GRV_FXI[m->u.glo.mins[1] % FX_INSERT_COUNT], b == 6u || b == 7u);
        for (i = 0; i < 3; i++) {
            grv_node(8 + i * 76, 74, 66, 24, ST[i], 0, b == 8u + (uint32_t)i);
            if (i < 2)
                grv_arrow(74 + i * 76, 84, 10);
        }
        if (b == 8u) {                                /* EQ: the three bands' sum, +-12 dB */
            int32_t py = 0;
            float mf = fm_log2f((float)m->u.glo.eq[3] / 20.0f);
            grv_rect(12, 116, 216, 2, GC(BEVHI));
            for (i = 0; i <= 216; i += 2) {
                float o = (float)i / 216.0f * 9.8f, lo = o < 2.3f ? 1.0f : o > 4.3f ? 0.0f : (4.3f - o) * 0.5f;
                float hi = o > 8.0f ? 1.0f : o < 6.0f ? 0.0f : (o - 6.0f) * 0.5f, dm = o - mf, md = 1.0f - dm * dm * 0.5f;
                float db = (float)m->u.glo.eq[0] * lo + (float)m->u.glo.eq[2] * hi + (float)m->u.glo.eq[1] * (md > 0.0f ? md : 0.0f);
                int32_t yy = 116 - (int32_t)(db * 1.0f);
                grv_vrun(12 + i, i ? py : yy, yy, GC(GLOW));
                py = yy;
            }
        } else if (b == 9u || b == 10u) {             /* COMP: in -> out, -48 .. 0 dB; the ceiling in hot */
            int32_t py = 0, cy;
            for (i = 0; i <= 216; i += 4)            /* in = out, faint */
                grv_rect(12 + i, (104 + (48 - i * 48 / 216) * 26 / 48) & ~1, 2, 2, GC(BEVHI));
            for (i = 0; i <= 216; i += 2) {
                float in = -48.0f + (float)i * (48.0f / 216.0f), th = (float)m->u.glo.thresh;
                float o = in > th ? th + (in - th) / (float)(m->u.glo.ratio > 0 ? m->u.glo.ratio : 1) : in;
                int32_t yy = 104 + (int32_t)(-o * 26.0f / 48.0f);
                grv_vrun(12 + i, i ? py : yy, yy, GC(GLOW));
                py = yy;
            }
            cy = (104 + (-(int32_t)m->u.glo.ceil) * 26 / 48) & ~1;
            grv_rect(12, cy, 216, 2, GC(HOT));
        }
    }
}

static void grv_page_edit(const scr_main_t *m)
{
    char t[4];
    int32_t k, n = m->u.edit.ratch ? m->u.edit.ratch : 1, x0 = 36 + m->u.edit.micro * 2;
    grv_title("EDIT", "STEP", m->bank, m->nbanks);
    grv_int(t, m->u.edit.step + 1, 2);
    grv_text(10, 44, &FONT_M, t, GC(GLOW));
    if (!m->u.edit.trig)
        grv_text(44, 52, &FONT_XS, "NO TRIG", GC(DIM));
    grv_rect(12, 128, 216, 2, GC(CAP));               /* a steady axis: a step is 48 px */
    for (k = 0; k < 5; k++)
        grv_rect(36 + k * 48 - (k == 4) * 2, 122, 2, 6, GC(CAP));
    {                                                 /* the note's length */
        int32_t w = grv_min(m->u.edit.len * 6, 228 - x0) & ~1;
        grv_rect(x0 & ~1, 76, grv_max(w, 2), 4, m->u.edit.trig ? GC(V3) : GC(DIM));
    }
    for (k = 0; k < n; k++) {                         /* the hits: ratchets, their velocity ramp */
        int32_t slot = 48 / n, x = (x0 + k * slot) & ~1, w = grv_max(2, slot * 3 / 4 & ~1);
        float g = n > 1 ? 1.0f + (float)m->u.edit.ramp * 0.01f * (float)k / (float)(n - 1) : 1.0f;
        int32_t h = (int32_t)((float)m->u.edit.vel * g * 40.0f / 127.0f) & ~1;
        h = h < 2 ? 2 : h > 40 ? 40 : h;
        if (!m->u.edit.trig) {
            grv_outline(x, 126 - h, grv_max(w, 4), h < 4 ? 4 : h, GC(DIM));
            continue;
        }
        grv_rect(x, 126 - h, w, h, m->u.edit.accent ? GC(TEXT) : GC(V2));
        if (m->u.edit.prob < 100u || m->u.edit.cond)
            grv_checker(x, 126 - h, w, h, GC(BLACK));
    }
}

/* the ARP page (LIVE CHORD, LIVE ARP): the keyboard with the live chord (or the arp's notes), their names, LATCH's
 * lamp, and the arp's cycle as it plays (a bar a note by pitch, its width GATE's share, the one sounding in glow) */
static void grv_page_arp_live(const scr_main_t *m, const scr_live_t *l)
{
    int16_t mark[8];
    uint32_t nm = 0, k;
    int32_t x = 10, lim = m->u.arp.larp == LA_LATCH ? 150 : 228;
    char t[6];
    const uint8_t *src = l->an ? l->anote : l->chord;
    uint32_t ns = l->an ? l->an : 4u;
    for (k = 0; k < ns && nm < 8u; k++)
        if (src[k] <= 127u)
            mark[nm++] = src[k];
    grv_keys(48, 32, m->u.arp.lo, l->notes, mark, nm);
    if (!nm)
        grv_text(10, 86, &FONT_XS, m->u.arp.larp ? "HOLD A KEY" : "PLAY A KEY", GC(DIM));
    for (k = 0; k < nm; k++) {        /* the notes' names, as far as they fit */
        params_note_text(mark[k], t);
        if (x + text_w(&FONT_XS, t) > lim)
            break;
        x = grv_text(x, 86, &FONT_XS, t, k ? GC(TEXT) : GC(GLOW)) + 6;
    }
    if (m->u.arp.larp == LA_LATCH) {  /* the lamp: lit while LATCH holds the notes with no key */
        int32_t lx = 216;
        grv_text(lx - 6 - text_w(&FONT_XS, "LATCH"), 86, &FONT_XS, "LATCH", GC(MUTED));
        grv_rect(lx, 84, 14, 14, GC(BLACK));
        grv_rect(lx + 4, 88, 6, 6, l->alatch ? GC(LAMPON) : GC(LAMPOFF));
    }
    grv_rect(12, 128, 216, 2, GC(CAP));
    if (!m->u.arp.larp) {
        grv_text(12, 108, &FONT_XS, "ARP OFF", GC(DIM));
        return;
    }
    if (!l->an)
        return;
    {
        uint32_t len = l->an * (m->u.arp.loct ? m->u.arp.loct : 1u), rnd = m->u.arp.lmode == ARP_RANDOM;
        uint32_t cyc = rnd ? len : live_arp_cycle(m->u.arp.lmode, len), shown = cyc < 16u ? cyc : 16u, first, cur;
        int32_t w = (216 / (int32_t)shown) & ~1, bw, lo = 127, hi = 0;
        cur = rnd ? l->alast : l->acur;
        first = cur / shown * shown;  /* (a cycle longer than 16: the 16 around the note playing) */
        for (k = 0; k < len; k++) {
            int32_t nt = l->anote[k % l->an] + 12 * (int32_t)(k / l->an);
            lo = nt < lo ? nt : lo, hi = nt > hi ? nt : hi;
        }
        bw = grv_max(2, ((w - 4) * m->u.arp.lgate / 100) & ~1);
        for (k = 0; k < shown && first + k < cyc; k++) {
            uint32_t j = rnd ? first + k : live_arp_pick(0, m->u.arp.lmode, first + k, len);
            int32_t nt = l->anote[j % l->an] + 12 * (int32_t)(j / l->an);
            int32_t h = (8 + (hi > lo ? (nt - lo) * 28 / (hi - lo) : 14)) & ~1;
            grv_rect(12 + (int32_t)k * w + 2, 126 - h, bw, h, first + k == cur ? GC(GLOW) : GC(V2));
        }
    }
}

static void grv_page_arp(const scr_main_t *m, const scr_live_t *l)
{
    grv_title("ARP", GRV_BANKS[PAGE_ARP][m->bank % NAV_ARP_BANKS], m->bank, m->nbanks);
    if (m->u.arp.kit) {
        grv_text(10, 60, &FONT_XS, "CHORDS AND ARPS", GC(DIM));
        grv_text(10, 74, &FONT_XS, "ARE FOR MELODIC TRACKS", GC(DIM));
        return;
    }
    grv_page_arp_live(m, l);
}

/* ---------------------------------------------------------------- overlays --- */
static void grv_page_pick(const nav_pick_t *p)
{
    int32_t i;
    grv_title("PICK", p->title, 0, 0);
    if (p->hint[0])                   /* a browse: how to confirm (nothing changes before) */
        grv_text(230 - text_w(&FONT_XS, p->hint), 32, &FONT_XS, p->hint, p->warn ? GC(HOT) : GC(GLOW));
    for (i = 0; i < (int32_t)p->n; i++) {
        int32_t y = 46 + i * 14;
        if (p->group[i][0])
            grv_text(12, y, &FONT_XS, p->group[i], GC(MUTED));
        if (i == p->sel) {
            grv_rect(100, y - 2, 130, 14, GC(GLOW));
            grv_text(106, y, &FONT_XS, p->item[i], GC(BLACK));
        } else {
            grv_text(106, y, &FONT_XS, p->item[i], GC(TEXT));
        }
    }
}

static const uint8_t GRV_BLACK_AT[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};   /* the white key left of each */

/* the title row's right end: when a mute lands (MUTE AT), shown unless NOW; glow while one waits */
static void grv_when(uint32_t tm, int waiting)
{
    static const char *const W[3] = {"", "AT NEXT BAR", "AT PATTERN"};
    if (tm % 3u)
        grv_text(230 - text_w(&FONT_XS, W[tm % 3u]), 32, &FONT_XS, W[tm % 3u], waiting ? GC(GLOW) : GC(MUTED));
}

/* HOME + OCT+: a kit's 11 sounds, mutes on the black keys (lit: playing), solos on the white ones; names under */
static void grv_page_sounds(const scr_main_t *m, const scr_live_t *l)
{
    char t[10];
    int32_t i;
    if (m->u.sounds.track >= GROOVE_TRACKS) {
        grv_title("SOUNDS", "NO KIT", 0, 0);
        grv_text(12, 60, &FONT_XS, "NO KIT TRACK: SET ONE ON GLO > TRACK", GC(DIM));
        return;
    }
    grv_copy(t, "TRACK ", sizeof t);
    grv_int(t + 6, m->u.sounds.track + 1, 1);
    if (m->u.sounds.sec) {                            /* a SIZE 22 kit: its section (B: sounds 12-22) */
        for (i = 6; t[i]; i++)
            ;
        t[i] = ' ', t[i + 1] = (char)m->u.sounds.sec, t[i + 2] = 0;
    }
    grv_title("SOUNDS", t, 0, 0);
    grv_when(m->u.sounds.tm, (m->u.sounds.wmute | m->u.sounds.wsolo) != 0u);
    for (i = 0; i < 11; i++) {                        /* the black keys: mute (filled: playing) */
        int32_t x = 8 + GRV_BLACK_AT[i] * 14 + 7;   /* (12 wide: two digits fit) */
        int anyso = m->u.sounds.solo || m->u.sounds.xsolo;
        int play = !(m->u.sounds.mute >> i & 1u), out = !play || (anyso && !(m->u.sounds.solo >> i & 1u));
        grv_int(t, i + 1 + (m->u.sounds.sec == 'B' ? 11 : 0), 1);
        if (m->u.sounds.wmute >> i & 1u) {
            grv_outline(x, 46, 12, 14, GC(GLOW));
            grv_text_c(x, 12, 47, &FONT_XS, t, GC(GLOW));
        } else if (play && !out) {
            grv_rect(x, 46, 12, 14, GC(V2));
            grv_text_c(x, 12, 47, &FONT_XS, t, GC(BLACK));
        } else if (play) {                            /* (out by another sound's solo) */
            grv_outline(x, 46, 12, 14, GC(V2));
            grv_text_c(x, 12, 47, &FONT_XS, t, GC(TEXT));
        } else {
            grv_outline(x, 46, 12, 14, GC(CAP));
            grv_text_c(x, 12, 47, &FONT_XS, t, GC(DIM));
        }
    }
    for (i = 0; i < 16; i++) {                        /* the white keys 1-11: solo */
        int32_t x = 8 + i * 14;
        grv_int(t, i + 1 + (m->u.sounds.sec == 'B' ? 11 : 0), 1);
        if (i >= 11) {
            grv_outline(x, 62, 12, 30, GC(DIM));
            continue;
        }
        if (m->u.sounds.wsolo >> i & 1u) {
            grv_outline(x, 62, 12, 30, GC(GLOW));
            grv_text_c(x, 12, 78, &FONT_XS, t, GC(GLOW));
        } else if (m->u.sounds.solo >> i & 1u) {
            grv_rect(x, 62, 12, 30, GC(LAMPON));
            grv_text_c(x, 12, 78, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(x, 62, 12, 30, GC(CAP));
            grv_text_c(x, 12, 78, &FONT_XS, t, GC(DIM));
        }
        if (l->hits >> i & 1u)                        /* the sound sounding now */
            grv_rect(x, 94, 12, 4, GC(GLOW));
    }
    for (i = 0; i < 11; i++) {                        /* the names: playing text, out dim, soloed glow */
        int32_t x = 8 + (i & 3) * 56, y = 98 + (i >> 2) * 12;
        int solo = m->u.sounds.solo >> i & 1u;
        int out = (m->u.sounds.mute >> i & 1u) || ((m->u.sounds.solo || m->u.sounds.xsolo) && !solo);
        grv_int(t, i + 1 + (m->u.sounds.sec == 'B' ? 11 : 0), 1);
        x = grv_text(x, y, &FONT_XS, t, GC(MUTED));
        grv_text(x + 6, y, &FONT_XS, m->u.sounds.names[i], solo ? GC(GLOW) : out ? GC(DIM) : GC(TEXT));
    }
}

static void grv_page_home(const scr_main_t *m, const scr_live_t *l)
{
    static const char *const FN[9] = {"TAP", "COPY", "CP PAT", "PASTE", "UNDO", "DOUBLE", "CLEAR", "FILL",
                                      "CLR PAT"};
    char t[4];
    int32_t i;
    int sp = m->u.home.solo_page != 0u;               /* the SOLO page (HOME + OCT-): the white keys solo */
    grv_title("HOME", sp ? "SOLO 1-12" : "MUTE 1-12", 0, 0);
    for (i = 0; i < 11; i++) {                        /* the black keys: the functions */
        int32_t x = 8 + GRV_BLACK_AT[i] * 14 + 8;
        grv_int(t, i + 1, 1);
        if (i > HK_CLEAR_PAT)
            grv_outline(x, 46, 10, 14, GC(DIM));
        else if (i == HK_FILL && m->u.home.fill) {
            grv_rect(x, 46, 10, 14, GC(GLOW));
            grv_text(x + 2, 47, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(x, 46, 10, 14, GC(CAP));
            grv_text(x + 2, 47, &FONT_XS, t, GC(TEXT));
        }
    }
    grv_when(m->u.home.tm, (m->u.home.wmute | m->u.home.wsolo) != 0u);
    for (i = 0; i < 16; i++) {                        /* the white keys: 1-12 the tracks' mutes (or solos) */
        int32_t x = 8 + i * 14, tr = i;
        int on = sp ? (m->u.home.solo >> tr & 1u) : !(m->u.home.mute >> tr & 1u);
        if (i >= (int32_t)GROOVE_TRACKS) {           /* 13-16: nothing */
            grv_outline(x, 62, 12, 30, GC(DIM));
            continue;
        }
        grv_int(t, tr + 1, 1);
        if ((sp ? m->u.home.wsolo : m->u.home.wmute) >> tr & 1u) {   /* waiting for its boundary */
            grv_outline(x, 62, 12, 30, GC(GLOW));
            grv_text_c(x, 12, 78, &FONT_XS, t, GC(GLOW));
        } else if (on) {
            grv_rect(x, 62, 12, 30, sp ? GC(LAMPON) : GC(V2));
            grv_text_c(x, 12, 78, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(x, 62, 12, 30, GC(CAP));
            grv_text_c(x, 12, 78, &FONT_XS, t, GC(DIM));
        }
        if (l->hits >> tr & 1u)                       /* the track sounding now */
            grv_rect(x, 94, 12, 4, GC(GLOW));
    }
    for (i = 0; i <= HK_CLEAR_PAT; i++) {           /* the names, 4 a row, 12 px apart (3 fit the box) */
        int32_t x = 8 + (i & 3) * 56, y = 98 + (i >> 2) * 12;
        grv_int(t, i + 1, 1);
        x = grv_text(x, y, &FONT_XS, t, GC(MUTED));
        grv_text(x + 6, y, &FONT_XS, FN[i], i == HK_FILL && m->u.home.fill ? GC(GLOW) : GC(TEXT));
    }
}

/* the count-in: the beats left as a big digit (a 3 x 5 cell font, 12 px cells), the bar's beats under it */
static void grv_page_count(const scr_main_t *m)
{
    static const uint16_t DIG[9] = {0, 0x749A, 0x73E7, 0x79E7, 0x49ED, 0x79CF, 0x7BCF, 0x4927, 0x7BEF};   /* rows */
    uint32_t d = m->u.count.left < 9u ? m->u.count.left : 8u, bits = DIG[d], k;
    int32_t r, c;
    grv_title("COUNT-IN", "REC FROM STEP 1", 0, 0);
    for (r = 0; r < 5; r++)
        for (c = 0; c < 3; c++)
            if (bits >> (r * 3 + c) & 1u)
                grv_rect(102 + c * 12, 44 + r * 12, 12, 12, GC(GLOW));
    for (k = 0; k < m->u.count.beats && k < 8u; k++) {   /* the beats: the ones left lit, a bar's first taller */
        int32_t x = 120 - (int32_t)m->u.count.beats * 8 + (int32_t)k * 16;
        int32_t h = (m->u.count.beats - k) % 4u == 0u ? 12 : 8;
        if (m->u.count.beats - k <= m->u.count.left)
            grv_rect(x, 132 - h, 12, h, GC(V2));
        else
            grv_outline(x, 132 - h, 12, h, GC(CAP));
    }
}

/* the step-FX lane editor (FX layer + SEQ): the punch-in's steps on this page (its own filled, another one's
 * checkered, held ones white, the playhead outlined), the knobs' hint */
static const char *const GRV_FXP_LONG[FXP_COUNT] = {
    "STUTTER", "TAPE STOP", "LP FILTER", "HP FILTER", "BITCRUSH", "VINYL BRAKE", "GATE CHOP", "PITCH DROP",
    "ECHO FREEZE", "REVERSE", "LOFI RADIO", "PUMP", "OCTAVE DOWN", "WOBBLE", "HALF TIME", "ROLL", "SCRATCH",
    "BACKSPIN", "SPIN-UP", "DUB THROW", "WASH", "ECHO OUT", "RISER", "KILL LOW", "KILL MID", "KILL HIGH", "JET",
    "VOWEL", "RING", "GRAIN", "OCTAVE UP", "DOUBLE TIME"};
static void grv_page_lane(const scr_main_t *m)
{
    char t[4];
    int32_t i, x;
    x = grv_text(10, 32, &FONT_XS, "STEP FX", GC(MUTED));
    grv_text(x + 6, 32, &FONT_XS, GRV_FXP_LONG[m->u.punch.cur % FXP_COUNT], GC(GLOW));
    if (m->u.punch.latched) {
        grv_rect(146, 31, 48, 14, GC(GLOW));
        grv_text_c(146, 48, 32, &FONT_XS, "LATCHED", GC(BLACK));
    }
    for (i = 0; i < 16; i++) {
        int32_t kx = 8 + i * 14, s = (int32_t)m->u.punch.s0 + i;
        int mine = m->u.punch.mine >> i & 1u, held = m->u.punch.held >> i & 1u;
        if (s >= (int32_t)m->u.punch.len)
            continue;                 /* past the pattern's length */
        grv_int(t, s + 1, 1);
        if (held || mine) {
            grv_rect(kx, 48, 12, 26, held ? GC(TEXT) : GC(V2));
            grv_text_c(kx, 12, 56, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(kx, 48, 12, 26, GC(CAP));
            if (m->u.punch.other >> i & 1u)   /* another punch-in plays here */
                grv_checker(kx + 2, 50, 8, 22, GC(DIM));
            grv_text_c(kx, 12, 56, &FONT_XS, t, GC(TEXT));
        }
        if (i == m->u.punch.ph)
            grv_outline(kx, 48, 12, 26, GC(GLOW));
    }
    grv_kv(10, 82, "TAP", "ON / OFF", GC(TEXT));
    grv_kv(10, 96, "HOLD + TAP", "A SPAN", GC(TEXT));
    grv_kv(10, 110, "HOLD + K1-K4", "ITS VALUES", GC(TEXT));
    grv_kv(10, 124, "SEQ", "BACK TO THE KEYS", GC(MUTED));
}

static void grv_page_punch(const scr_main_t *m, const scr_live_t *l)
{
    char t[4];
    int32_t i, x, pg = m->u.punch.page ? (int32_t)FXP_PAGE : 0;
    if (m->u.punch.edit) {
        grv_page_lane(m);
        return;
    }
    x = grv_text(10, 32, &FONT_XS, "PUNCH-IN", GC(MUTED));
    x = grv_text(x + 6, 32, &FONT_XS, m->u.punch.page ? "2" : "1", GC(TEXT));
    x = grv_text(x + 6, 32, &FONT_XS, "TO", GC(MUTED));
    grv_text(x + 6, 32, &FONT_XS, m->u.punch.target, GC(GLOW));
    if (m->u.punch.latched) {         /* the layer stays open with FX up (a tap of FX closes it) */
        grv_rect(146, 31, 48, 14, GC(GLOW));
        grv_text_c(146, 48, 32, &FONT_XS, "LATCHED", GC(BLACK));
    }
    grv_rect(196, 31, 34, 14, GC(BLACK));             /* REC while playing: written to the step-FX lane */
    grv_text(201, 32, &FONT_XS, "REC", m->u.punch.writing ? GC(LAMPON) : GC(LAMPOFF));
    for (i = 0; i < 16; i++) {
        int32_t kx = 8 + i * 14;
        grv_int(t, i + 1, 1);         /* (the key's place: its page is in the title) */
        if (l->hits >> i & 1u) {
            grv_rect(kx, 48, 12, 26, GC(GLOW));
            grv_text_c(kx, 12, 56, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(kx, 48, 12, 26, GC(CAP));
            grv_text_c(kx, 12, 56, &FONT_XS, t, GC(TEXT));
        }
        if (i == m->u.punch.sel)      /* the one K1-K4 edit */
            grv_rect(kx, 76, 12, 2, GC(TEXT));
    }
    for (i = 0; i < 16; i++) {
        int32_t lx = 8 + (i & 3) * 56, y = 80 + (i >> 2) * 12;
        grv_int(t, i + 1, 1);
        lx = grv_text(lx, y, &FONT_XS, t, GC(MUTED));
        lx = grv_text(lx + 4, y, &FONT_XS, GRV_FXP[pg + i], l->hits >> i & 1u ? GC(GLOW) : GC(TEXT));
        if (i == m->u.punch.sel)
            grv_rect(lx - text_w(&FONT_XS, GRV_FXP[pg + i]), y + 10, text_w(&FONT_XS, GRV_FXP[pg + i]), 2, GC(TEXT));
    }
}

static void grv_page_project(const scr_main_t *m)
{
    char t[4];
    int32_t i;
    if (m->u.prj.ask) {               /* CLEAR asked once: "CLEAR 03? SAVE = YES" (the title's own colours) */
        char q[24] = "CLEAR 00? SAVE = YES";
        q[6] = (char)('0' + (m->u.prj.slot + 1u) / 10u), q[7] = (char)('0' + (m->u.prj.slot + 1u) % 10u);
        grv_title("PROJECT", q, 0, 0);
    } else {
        grv_title("PROJECT", "TAP SAVE TO RUN", 0, 0);
    }
    for (i = 0; i < (int32_t)NAV_PRJ_SLOTS; i++) {
        int32_t x = 10 + (i & 3) * 56, y = 48 + (i >> 2) * 40;
        int sel = i == m->u.prj.slot, used = m->u.prj.used >> i & 1u;
        uint16_t tc = sel ? GC(BLACK) : GC(TEXT);
        grv_int(t, i + 1, 2);
        if (sel)
            grv_rect(x, y, 52, 36, GC(GLOW));
        else
            grv_outline(x, y, 52, 36, used ? GC(V2) : GC(CAP));
        grv_text(x + 4, y + 4, &FONT_B, t, tc);
        grv_text(x + 4, y + 22, &FONT_XS, used ? "USED" : "EMPTY", sel ? GC(BLACK) : used ? GC(TEXT) : GC(DIM));
        if (i == m->u.prj.cur)
            grv_text(x + 26, y + 6, &FONT_XS, "NOW", sel ? GC(BLACK) : GC(GLOW));
    }
    /* 4 slots since 0.1.6 (docs/DESIGN.md § Storage): more live on the computer */
    grv_text(10, 96, &FONT_XS, "BACKUP AND EXPORT: ON A COMPUTER", GC(MUTED));
}

static void grv_page_name(const scr_main_t *m)
{
    char t[4];
    int32_t i;
    grv_title("NAME", "TAP SAVE TO STORE", 0, 0);
    for (i = 0; i < 8; i++) {
        int32_t x = 14 + i * 26;
        int cur = i == m->u.name.pos;
        char ch = m->u.name.name[i];
        t[0] = ch ? ch : ' ', t[1] = 0;
        if (cur)
            grv_outline(x, 46, 24, 32, GC(GLOW));
        else
            grv_rect(x, 76, 24, 2, GC(CAP));
        grv_text(x + 6, 50, &FONT_M, t, cur ? GC(GLOW) : GC(TEXT));
    }
    grv_text(10, 86, &FONT_XS, "SLOT", GC(MUTED));
    for (i = 0; i < (int32_t)m->u.name.nslots && i < 24; i++) {   /* filled: a user preset is there */
        int32_t x = 12 + (i % 12) * 18, y = 100 + (i / 12) * 16;
        int sel = i == m->u.name.slot, used = m->u.name.used >> i & 1u;
        grv_int(t, i + 1, 1);
        if (sel || used) {
            grv_rect(x, y, 16, 14, sel ? GC(GLOW) : GC(V2));
            grv_text_c(x, 16, y + 1, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(x, y, 16, 14, GC(CAP));
            grv_text_c(x, 16, y + 1, &FONT_XS, t, GC(TEXT));
        }
    }
}

/* the live rectangle of each kind (w 0: none) */
static void grv_live_rect(const scr_main_t *m, int32_t *r)
{
    r[0] = 8, r[2] = 224, r[1] = r[3] = 0;
    switch (m->kind) {
    case GRV_MK_SOUND: r[1] = 116, r[3] = 14; break;
    case GRV_MK_ARP: r[1] = 48, r[3] = m->u.arp.kit ? 32 : 82; break;   /* the keys, the names and the cycle */
    case GRV_MK_KIT: r[1] = 46, r[3] = 30; break;
    case GRV_MK_ENV: r[1] = 44, r[3] = m->bank >= 2u ? 88 : 0; break;
    case GRV_MK_LFO: r[1] = 58, r[3] = 74; break;
    case GRV_MK_GLO: r[1] = 46, r[3] = m->bank < 3u ? 10 : 0; break;
    case GRV_MK_HOME: case GRV_MK_SOUNDS: r[1] = 94, r[3] = 4; break;
    case GRV_MK_PUNCH: r[1] = 46, r[3] = 86; break;
    default: r[2] = 0; break;
    }
}

/* the warnings (the hot colour) among the messages */
static int grv_same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static int grv_warning(const char *a, const char *b)
{
    static const char *const W[] = {"STOP FIRST", "SAFE START", "MEMORY FULL", "LOCKS FULL", "BAD PROJECT",
                                    "OLD PROJECT", "KIT SLOTS FULL", "NO LOCK", "TOO BIG", "EXT CLOCK", "NO PRESETS",
                                    "CPU HIGH"};
    uint32_t i;
    for (i = 0; i < sizeof W / sizeof W[0]; i++)
        if (grv_same(W[i], a))
            return 1;
    return grv_same(b, "FAILED") || grv_same(b, "NOT SAVED") || grv_same(b, "NOT LOADED");
}

static void grv_toast(const scr_toast_t *t)
{
    int32_t x;
    grv_rect(7, 31, 226, 38, GC(BLACK));
    grv_menu_fill(8, 32, 224, 36, 4);
    grv_outline(8, 32, 224, 36, t->warn ? GC(HOT) : GC(CAP));
    x = grv_text(18, 42, &FONT_B, t->msg[0], t->warn ? GC(HOT) : GC(TEXT));
    if (t->msg[1][0])
        grv_text(x + 8, 44, &FONT_XS, t->msg[1], t->warn ? GC(TEXT) : GC(GLOW));
}

static void grv_main(const screen_view_t *v)
{
    const scr_main_t *m = &v->main;
    const scr_live_t *l = &v->live;
    grv_body(0, 24, 240, 120, 0);
    grv_box(4, 28, 232, 106);
    switch (m->kind) {
    case GRV_MK_SOUND: grv_page_sound(m, l); break;
    case GRV_MK_KIT: grv_page_kit(m, l); break;
    case GRV_MK_ENV: grv_page_env(m, l); break;
    case GRV_MK_LFO: grv_page_lfo(m, l); break;
    case GRV_MK_FX: grv_page_fx(m); break;
    case GRV_MK_GLO: grv_page_glo(m, l); break;
    case GRV_MK_EDIT: grv_page_edit(m); break;
    case GRV_MK_ARP: grv_page_arp(m, l); break;
    case GRV_MK_PICK: grv_page_pick(&m->u.pick); break;
    case GRV_MK_HOME: grv_page_home(m, l); break;
    case GRV_MK_PUNCH: grv_page_punch(m, l); break;
    case GRV_MK_PROJECT: grv_page_project(m); break;
    case GRV_MK_COUNT: grv_page_count(m); break;
    case GRV_MK_SOUNDS: grv_page_sounds(m, l); break;
    default: grv_page_name(m); break;
    }
    if (v->toast.msg[0][0] && grv_hit(7, 31, 226, 38))
        grv_toast(&v->toast);
}

/* one region of the screen, drawn from the view and pushed */
static void grv_region(const screen_view_t *v, int32_t x, int32_t y, int32_t w, int32_t h)
{
    grv_begin(x, y, w, h);
    if (grv_hit(0, 0, 240, 24))
        grv_head(&v->head);
    if (grv_hit(0, 24, 240, 120))
        grv_main(v);
    if (grv_hit(0, 144, 240, 48))
        grv_steps(&v->steps);
    if (grv_hit(0, 192, 240, 48))
        grv_knobs(&v->knobs);
    grv_end();
}

/* draw what changed (force: everything); now: ms, for the live rectangle's pace */
static void screen_draw(const screen_view_t *v, int force, uint32_t now)
{
    screen_view_t *s = &grv_scr.shown;
    int main = force || grv_differ(&v->main, &s->main, sizeof v->main);
    int toast = grv_differ(&v->toast, &s->toast, sizeof v->toast);
    int live = grv_differ(&v->live, &s->live, sizeof v->live);
    if (force || grv_differ(&v->head, &s->head, sizeof v->head)) {
        grv_region(v, 0, 0, 240, 24);
        s->head = v->head;
    }
    if (main) {
        grv_region(v, 0, 24, 240, 120);
        s->main = v->main, s->live = v->live, s->toast = v->toast;
        grv_scr.live_at = now;
    } else {
        if (toast) {
            grv_region(v, 0, 30, 240, 40);
            s->toast = v->toast;
        }
        if (live && now - grv_scr.live_at >= GRV_LIVE_MS) {   /* (else it waits: the change is still there) */
            int32_t r[4];
            grv_live_rect(&v->main, r);
            if (r[2] > 0 && r[3] > 0)
                grv_region(v, r[0], r[1], r[2], r[3]);
            grv_put(&s->live, &v->live, sizeof v->live);
            grv_scr.live_at = now;
        }
    }
    if (force || grv_differ(&v->steps, &s->steps, sizeof v->steps)) {
        grv_region(v, 0, 144, 240, 48);
        s->steps = v->steps;
    }
    if (force || grv_differ(&v->knobs, &s->knobs, sizeof v->knobs)) {
        grv_region(v, 0, 192, 240, 48);
        s->knobs = v->knobs;
    }
}
