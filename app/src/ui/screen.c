/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The screen: the CANDY-32 pages (docs/DESIGN.md § UI). Part of the unity build: app.c includes this file after the
 * platform, so gfx.c's canvas (cv_*), fonts and text_w are in scope. Never in o2.
 *
 * A full 240 x 240 push takes about 77 ms over SPI, so the screen is cut into regions, each pushed only when what it
 * shows has changed (a byte compare of its part of screen_view_t):
 *
 *   HEAD   y   0..23   dark strip: track + engine + preset, pattern (and the queued one), tempo, play / rec, CPU,
 *                      the battery
 *   MAIN   y  24..143  body bands + a menu box: the page's visual editor, or an overlay (picklist, HOME, punch-in,
 *                      the project picker, the preset name editor)
 *     LIVE             what of MAIN moves with the sound (the LFO's dot, the envelopes' stage dots, the kit's hits,
 *                      the voices sounding): pushed alone, at most every GRV_LIVE_MS (grv_live_push)
 *     TOAST            a message box over the top of MAIN for a moment (a warning in the hot colour)
 *   STEPS  y 144..191  the step grid of the lane on the keys: trigs (their height the velocity), locks, conditions,
 *                      ratchets; the playhead in its own lane above them
 *   KNOBS  y 192..239  dark strip: what K1..K4 edit, left to right, with their values and a 12-block LED bar
 *
 * Motion (0.2.16, docs/DESIGN.md § UI): what moves by itself is pushed as the few pixels that changed, never as its
 * strip: the playhead's block (the lane's columns it left and took), a mixer meter (the rows its bar or tick
 * crossed), the two steps the playhead left and reached, a page's live dot, keys or pads (grv_live_push); a page
 * change pushes the main box as three 40-row strips, one every GRV_WIPE_MS. Each has a pace and drops what it missed
 * (the next push draws the newest view): nothing queues. grv_scr.lvl (app.c, by the time the audio leaves the main
 * loop) halves the paces, then stops the motion.
 *
 * Every drawing call below takes screen coordinates; a region draw sets the canvas to that rectangle (cv_oy for the
 * rows, grv_scr.vx for the columns) and runs the same drawing, clipped. CANDY-32 at 240 x 240: hard colour bands,
 * the 2 x 2 dither, bevelled menu boxes with a hard drop, pixel type (Terminus, ../build.sh), the 2 px grid. Colours
 * only from theme.h. No allocation, float only. */
#include "ui/theme.h"
#include "voice/chain.h"
#include "voice/gmath.h"
#include "seq/live.h"
#include "core/batt.h"

#define GRV_LIVE_MS 40u               /* the live parts' fastest push (25 a second; halved a motion level) */
#define GRV_PIC_MS 80u                /* a SOUND page's picture: 12 a second at most (halved a motion level) */
#define GRV_WIPE_MS 40u               /* a page change: the main box's three strips, one every 40 ms */
#define GRV_ANIM_MS 33u               /* the playhead's lane, the meters: 30 a second (level 1: 15; level 2: the
                                       * playhead by steps, the meters 7 a second) */

enum { GRV_MK_SOUND, GRV_MK_KIT, GRV_MK_ENV, GRV_MK_LFO, GRV_MK_FX, GRV_MK_GLO, GRV_MK_EDIT, GRV_MK_ARP,
       GRV_MK_PICK, GRV_MK_HOME, GRV_MK_PUNCH, GRV_MK_PROJECT, GRV_MK_NAME, GRV_MK_COUNT, GRV_MK_SOUNDS, GRV_MK_MIX,
       GRV_MK_HINT };                 /* (HINT, 0.3.13: SEL or SAVE held: what the other controls do) */

typedef struct {                      /* the header strip */
    int16_t track, pattern, queued, bpm, cpu;
    uint8_t playing, rec, warn, lofi; /* lofi: the track plays lowered, 1 22 kHz, 2 11 kHz (a tag after the engine) */
    char engine[8], preset[9];        /* the engine by the name that fits 7 letters; a KIT's preset */
    uint8_t eng;                      /* .. and its id: its three-letter name when the room is short (GRV_ENG3) */
    uint8_t pc;                       /* the page's colour (GRV_CO_*, grv_pc): the rule under the strip */
    uint8_t batt;                     /* the battery (core/batt.h batt_view): 0 .. 100 % or BATT_NONE, with
                                       * BATT_PLUG on USB power */
} scr_head_t;

typedef struct {                      /* the knob strip */
    char label[4][10], value[4][10];
    uint8_t used[4], locked[4];
    int16_t unit[4];                  /* the value's place in its range, 0..256 (-1: no bar) */
    uint8_t pc, rsv;                  /* the page's colour: the strip's rule, the bars' lit blocks */
} scr_knobs_t;

typedef struct {                      /* the step grid */
    int16_t step, sel, page0, len, page, npages;
    uint16_t trigs, locks, held, accent, maybe;   /* maybe: a probability under 100 % or a condition */
    uint16_t beat, bar;               /* the steps a beat starts on, a bar starts on (the pattern's time signature,
                                       * the track's SPEED: app.c grv_marks) */
    uint8_t ratch[16];                /* low 4 bits: the ratchets; high 4: the trig's height by its velocity, 0..7
                                       * (4 + 2 x px) */
    char lane[8];                     /* a kit sound's name */
    uint8_t sec, rsv[3];              /* a SIZE 22 kit: 'A' / 'B', the sound's section (0: none) */
} scr_steps_t;

typedef struct {                      /* the main box (what does not move by itself) */
    uint8_t kind, page, bank, nbanks;
    union {
        /* SOUND. An engine with a picture (ui/pics.c PIC_FN): x.p, its 16 parameters as the knob strip has them;
         * else x.names, its banks' map (names[4]: TUNE). Everything from x on is drawn inside the picture's rows */
        struct { char eng[10], preset[10]; uint8_t lo, engine, rsv[2];
                 union { char names[5][4][8]; int16_t p[16]; } x; } snd;
        /* KIT (sec: 0, 'A' / 'B' of a SIZE 22 kit): the selected sound's name in the title, and kind, its model's
         * instrument and size (ui/pics.c PIC_DRUM); from sel on, its picture's: the pads, and what the sound's knobs
         * say in the curves' units (tune: TUNE's place in its range, 0..255; dec: DECAY, ms, 0: the model has none;
         * hz, pst, pt: a sweep's end pitch, its start above it in semitones and its time constant in ms, pt 0: no
         * sweep) */
        struct { char name[8]; uint8_t sec, kind; uint8_t sel, tune; int8_t pst; uint8_t rsv2; uint16_t trigs, dec, hz,
                 pt; } kit;
        struct { int16_t fc, reso, type, envamt, fe[6], ae[6], pe[4]; } env;   /* (pe: PITCH ENV, raw) */
        struct { uint8_t idx, shape, random, rsv; int16_t depth, phase; char dest[10]; } lfo;
        struct { int16_t ins[2], snd[2], tap8, fdbk, dmode, rdecay, rpre, rsize; } fx;
        /* GLO, what its banks' pictures show (0.3.11: regrouped; nav.h NAV_GLO_*). TRACK: each track's LEN, RESET (0:
         * OFF) and SPEED (its place in the knob's order) in the pattern on show, SCOPE. ENGINE: each track's engine
         * and channel, the tracks out over MIDI, the bend range. LO-FI: each track's rate (rsh; 0xFF MIDI), GRIT
         * bits. TEMPO: the tempo, CLICK, its level, COUNT-IN. GROOVE: the project's swing and the selected track's
         * (0: the project's), QUANT, STRENGTH. KEY+TIME: the scale's notes, its root, BEATS, UNIT (4 / 8 / 16), the
         * bar in steps. PERFORM: MUTE AT, MUTES, KEY VEL (0 PLAYED, 1 fixed at klvl), KEYS. MIDI: CLOCK, CLK OUT, CLK
         * OFS (ms), PRG CHG. The master: its inserts' types, EQ, COMP. CHAIN: its length, on, the entry playing
         * (core.h: 0xFF not followed, 0xFE paused), ENTRY's cursor, the pattern LENGTH would add, the entries.
         * DEVICE: CPU MODE (core.h CORE_CPU_*: 1 LOW LAT) */
        struct { uint8_t sel, scope, eng[GROOVE_TRACKS];
                 uint8_t len[GROOVE_TRACKS], rst[GROOVE_TRACKS], spd[GROOVE_TRACKS];
                 uint8_t chan[GROOVE_TRACKS], bend, cpu; uint16_t midi;
                 uint8_t rate[GROOVE_TRACKS]; uint16_t grit;
                 int16_t bpm; uint8_t click, clvl, cin, swing, tswing, quant, qstr, root;
                 uint16_t scale; uint8_t beats, unit, barsteps, mtm, mmode, kvel, klvl, keys;
                 uint8_t clock, clkout, prg; int8_t clkofs;
                 int16_t mins[2], eq[4], thresh, ratio, ceil;
                 uint8_t ch_n, ch_on, ch_pos, ch_cur, ch_add, ch_pat[PRJ_CHAIN];
                 uint8_t swt, tswt; uint16_t locks;
                 uint16_t steals, xruns; uint8_t cores, reason;
                 uint8_t cn, ccur, cpos, crsv; uint8_t cc[CND_MAX][2]; } glo;   /* (FEEL: the project's SWING TYPE,
                                                              * the track's (0 GLB, else 1 + SWT_*), the tracks' LOCKs;
                                                              * COND: its chords, CHORD's, the one sounding (0xFF none),
                                                              * the chords as stored) */
        /* the MIXER (0.3.11): the row (NAV_MIX_*), each track's value of it as a bar (0..127: its level on the LEVEL
         * and PAN rows, a send's on theirs), its pan (0..255), the tracks out over MIDI (no strip) */
        struct { uint8_t val[GROOVE_TRACKS], pan[GROOVE_TRACKS]; uint16_t mute, solo, midi; uint8_t sel, row; } mix;
        /* EDIT: the selected step; note: its lowest note (a NOTE lock's, else as entered; 0xFF: a KIT's sound). The
         * GEN banks: the lane's trigs and accents (a bit a step) over its glen steps, pend: a preview waits for SAVE;
         * gvel: velocities on HATS only, slide: the step's SLIDE (0.5.6) */
        struct { int16_t step; uint8_t trig, accent, ratch, prob, cond, vel, len; int8_t micro, ramp; uint8_t note, glen,
                 pend, slide, hats, parts, selected, gvel[GROOVE_MAX_STEPS]; uint16_t row[GP_COUNT]; uint32_t gt[2], ga[2]; } edit;
        struct { uint8_t kit, lo, larp, lmode, loct, lgate, fol, fit; uint16_t lpc; uint8_t lroot, bank; } arp;
                                      /* the track's LIVE CHORD and ARP; (0.5.5) FOLLOW, FIT, the leader's chord now
                                       * (its pitch classes, 0: none; its root), the bank on show */
        nav_pick_t pick;
        struct { uint16_t mute, solo, wmute, wsolo; uint8_t fill, tm, solo_page, pat,
                 bank, ask, latched, rsv; } home;   /* bank: the pattern's (0 A .. 3 D: white 13-16); ask: RESET ALL? asked; w*: waiting; tm:
                                                                 * MUTE AT; pat: MUTES is PATTERN: the playing
                                                                 * pattern + 1, whose own the mutes shown are (0:
                                                                 * PROJECT) */
        struct { char names[11][8]; uint16_t mute, solo, wmute, wsolo; uint8_t track, tm, sec, xsolo, pat, latched; } sounds;
                                      /* sec: 0, 'A' / 'B' (SIZE 22); xsolo: a solo in its other section */
        struct { char target[10]; uint8_t rec, writing, page, latched, sel, cur, edit, s0, len; int8_t ph;
                 uint16_t mine, other, held; } punch;   /* sel: on this page; edit: the lane editor (s0 its page's
                                                           * first step, ph the playhead there, -1 none) */
        struct { uint8_t slot, action, cur, ask, pos; uint32_t used;
                 char draft[PROJECT_NAME + 1u]; projfile_info_t saved; } prj;   /* ask: its CLEAR waits for a second SAVE */
        struct { char name[10]; uint8_t pos, slot, nslots, rsv; uint32_t used; } name;
        struct { uint8_t which, ids[NAV_HINTS]; } hint;   /* NAV_HINT_*, its entries (NI_*) */
        struct { uint8_t left, beats, bar, rsv; } count;   /* the count-in: beats left (1: the last), of beats; a
                                                            * bar's beats (its first is drawn taller) */
    } u;
} scr_main_t;

/* What a SOUND page's picture moves with (ui/pics.c; filled by app.c grv_view_pic from the render's voices): the
 * track's voices sounding, newest first (KIT: the selected sound's newest), each with its note and its level now
 * (low 4 bits: 0..15 over 36 dB, read off the voice's own output; PIC_HELD: its key is down), and a few bytes a
 * picture reads its own way */
typedef struct {
    uint8_t n;                        /* voices listed */
    uint8_t note[6], lvl[6];
    uint8_t hit;                      /* the newest began less than 100 ms ago */
    uint8_t alt;                      /* a bit that turns over with every new note (fingers taking turns) */
    uint8_t x, y;                     /* STRINGS: the bow's place along itself, the note plucked last; KIT: the
                                       * hit's age, 20 ms a step */
    uint8_t rsv;
} scr_pic_t;

typedef struct {                      /* the live part of the main box */
    uint32_t notes[4];                /* the track's notes sounding (a bit per MIDI note) */
    uint16_t hits;                    /* kit: sounds sounding; GLO, HOME: tracks sounding; punch-in: FX sounding */
    uint8_t stage[2], t[2], lvl[2];   /* ENV: the newest voice's filter / amp envelope: stage, its time 0..255, the
                                       * level its attack or release began from (env_t.from) */
    uint8_t ph, rsv;                  /* LFO: phase 0..255 */
    int8_t out;                       /* LFO: output -127..127 (before DEPTH) */
    union {
        int8_t scope[54];             /* LFO random shapes: the last output in each 4 px of the cycle */
        scr_pic_t pic;                /* SOUND, KIT: what the picture moves with (below) */
    } u;
    /* ARP: the track's live arp (its notes in play order: sorted, or as played for ORDER), the place
     * in its cycle of the note playing, the list place last played, LATCH holding it with no key; the live chord */
    uint8_t an, acur, alast, alatch;
    uint8_t anote[8], chord[GROOVE_CHORD];
} scr_live_t;

typedef struct { char msg[2][24]; uint8_t warn, rsv[3]; } scr_toast_t;

/* the MIXER's meters, a track each: the bar's height and the peak tick's, in 2 px (0..22; the tick 0: none, bit 7:
 * near full scale, the hot colour) */
typedef struct { uint8_t bar[GROOVE_TRACKS], pk[GROOVE_TRACKS]; } scr_met_t;

typedef struct {
    scr_head_t head;
    scr_main_t main;
    scr_live_t live;
    scr_toast_t toast;
    scr_steps_t steps;
    scr_knobs_t knobs;
    scr_met_t met;
} screen_view_t;

enum { GRV_CO_BLACK, GRV_CO_BEVHI, GRV_CO_BEVLO, GRV_CO_CAP, GRV_CO_TITLE, GRV_CO_GLOW, GRV_CO_TEXT, GRV_CO_MUTED,
       GRV_CO_DIM, GRV_CO_LAMPON, GRV_CO_LAMPOFF, GRV_CO_V2, GRV_CO_V3, GRV_CO_V4, GRV_CO_HOT, GRV_CO_LEMON,
       GRV_CO_TAN, GRV_CO_SKY, GRV_CO_FILL, GRV_CO_WHITE, GRV_CO_SHADE, GRV_CO_WOOD, GRV_CO_WOODDK, GRV_CO_WOODLT,
       GRV_CO_TEALDK, GRV_CO_SKIN1, GRV_CO_SKIN2, GRV_CO_SKIN3, GRV_CO_HEAD, GRV_CO_N };   /* (at most 32: a
                                                                           * picture's shape lists keep one in 5 bits) */

/* the colours as the panel takes them (in flash: 0.2.17) */
static const uint16_t GRV_C[GRV_CO_N] = {
    TH_565(TH_EDGE), TH_565(TH_BEVEL_HI), TH_565(TH_BEVEL_LO), TH_565(TH_CAP), TH_565(TH_TITLE), TH_565(TH_GLOW),
    TH_565(TH_TEXT), TH_565(TH_MUTED), TH_565(TH_DIM), TH_565(TH_LAMP_ON), TH_565(TH_LAMP_OFF), TH_565(TH_VOICE2),
    TH_565(TH_VOICE3), TH_565(TH_VOICE4), TH_565(TH_HOT), TH_565(TH_LEMON), TH_565(TH_TAN), TH_565(TH_SKY),
    TH_565(TH_ENV_FILL), TH_565(TH_WHITE), TH_565(TH_SHADE), TH_565(TH_WOOD), TH_565(TH_WOOD_DK), TH_565(TH_WOOD_LT),
    TH_565(TH_TEAL_DK), TH_565(TH_SKIN1), TH_565(TH_SKIN2), TH_565(TH_SKIN3), TH_565(TH_HEAD)};

#ifdef PLAT_HOST                      /* the host counts the pixels each kind of push sends (expect px_*, app.c) */
enum { GRV_PX_HEAD, GRV_PX_MAIN, GRV_PX_LIVE, GRV_PX_MET, GRV_PX_STEPS, GRV_PX_CELL, GRV_PX_KNOBS, GRV_PX_N };
static uint32_t grv_px[GRV_PX_N], grv_px_cat;
#define GRV_CAT(n) (grv_px_cat = GRV_PX_##n)
#else
#define GRV_CAT(n) ((void)0)
#endif

static struct {
    uint16_t band[TH_BODY_BANDS][2][2];   /* body band colours: [band][dithered][shadowed] */
    uint16_t menu[4][2];                   /* menu box bands, plain and dithered */
    screen_view_t shown;
    uint32_t live_at;                      /* the live rectangle's last push (ms) */
    uint32_t wipe_at, met_at;              /* .. a wipe's last strip, the meters */
    uint32_t pushed;                       /* pixels this draw sent (app.c: a frame late by its own push is not lag) */
    uint8_t wipe;                          /* a page change under way: the strip to push next (0: none) */
    uint8_t lvl;                           /* the motion's level (app.c grv_motion): 0 all, 1 half the paces, 2 none */
    uint8_t settle;                        /* this draw waits for no pace (the host's shots) */
    uint8_t pc;                            /* the page's colour while its main box is drawn */
    uint8_t clip;                          /* a picture is being drawn: grv_rect keeps to its rows of the box */
    int32_t vx, rx0, ry0, rx1, ry1;        /* the region being drawn, screen coordinates */
} grv_scr PLAT_SPARE;                      /* (main loop only: plat.h's spare room outside the SRAM budget, zeroed at
                                            * boot as .bss) */

#define GC(n) (GRV_C[GRV_CO_##n])
#define GP (GRV_C[grv_scr.pc])    /* the page's colour: its title chip, its bank dot, what its knobs are on */
/* a track's colour (its chip in the header and on the mixer, its fader): the four voice colours in turn */
static const uint8_t GRV_TRK[4] = {GRV_CO_GLOW, GRV_CO_V2, GRV_CO_V3, GRV_CO_V4};
#define GT(t) (GRV_C[GRV_TRK[(t) & 3u]])

static void screen_init(void)
{
    static const uint32_t MENU_BANDS[4] = {TH_MENU_TOP, TH_MENU_MID, TH_MENU, TH_MENU};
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
}

/* the screen's maths, out of line: fastmath's are inline and some hundred bytes a call (0.2.17: the graphs' and
 * the pictures' calls were 2 KB of copies). 0.4.3: the square root and the sine are the shared copies (voice/gmath.c,
 * the same code to the byte); exp2 and log2 jump to the unity build's own copies, which fm1-base's touch code keeps
 * anyway */
static __attribute__((noinline)) float grv_exp2f(float x) { return fm_exp2f(x); }
static __attribute__((noinline)) float grv_log2f(float x) { return fm_log2f(x); }
#define grv_sqrtf gm_sqrtf
#define grv_sinf gm_sinf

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
    grv_scr.pushed += (uint32_t)((grv_scr.rx1 - grv_scr.rx0) * (grv_scr.ry1 - grv_scr.ry0));
#ifdef PLAT_HOST
    grv_px[grv_px_cat] += (uint32_t)((grv_scr.rx1 - grv_scr.rx0) * (grv_scr.ry1 - grv_scr.ry0));
#endif
    cv_oy = 0;
    cv_blit((uint32_t)grv_scr.rx0, (uint32_t)grv_scr.ry0);
}

static int grv_hit(int32_t x, int32_t y, int32_t w, int32_t h)   /* the rectangle touches the region */
{
    return x < grv_scr.rx1 && x + w > grv_scr.rx0 && y < grv_scr.ry1 && y + h > grv_scr.ry0;
}

static void grv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    if (grv_scr.clip) {               /* a picture (ui/pics.c): inside its part of the main box, 224 x 86 at 8, 44 */
        int32_t x1 = grv_min(x + w, 232), y1 = grv_min(y + h, 130);
        x = grv_max(x, 8), y = grv_max(y, 44);
        w = x1 - x, h = y1 - y;
    }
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
/* the engines by three letters: the mixer's strips, and the header when the room is short */
static const char *const GRV_ENG3[ENG_COUNT] = ENGINE_SHORT;

/* The strip's columns, left to right (0.3.8, docs/DESIGN.md § UI): fixed, each as wide as its fullest, so nothing
 * moves when a figure gains a digit:
 *   4        the track's chip (16 px, 22 for 10-12), then 4 px on the engine, a lowered track's tag, a KIT's preset
 *   .. 94    the pattern, its right end here (the queued one takes the place, the playing one moves left of it)
 *   98       the tempo (3 digits)          118  the lamps' chip (22 px)
 *   146      CPU, 166 its % (to 190)       192  a rule between the CPU's group and the battery's
 *   196      the plug mark (6 px), 204 the cell (8 px), 214 its % (to 238)
 * Never cut: the tempo, the pattern, CPU and its %, the battery. What stands between the chip and the pattern gives
 * way to the pattern in this order: the preset (the letters that fit), the tag, the engine's long name for its
 * three letters (those always fit: track 12 with D15>D16 queued leaves them 4 px) */
#define GRV_HX_PAT 94
#define GRV_HX_BPM 98
#define GRV_HX_LAMP 118
#define GRV_HX_CPU 146
#define GRV_HX_RULE 192
#define GRV_HX_BATT 196

/* The battery, a group of its own right of the rule: a plug mark while USB power is in (two prongs, a body, a cord),
 * a cell standing up (8 x 16 px on the 2 px grid: a cap, a 2 px wall, five 2 px blocks inside, lit from the bottom)
 * and right of it its charge with its own % sign, in 5s. All in the label colour; on the cell at BATT_LOW and under,
 * in the warning colour. Not read yet (and in the browser's emulator, which has no battery): the cell hollow and
 * nothing beside it, never a number that was not measured. On USB power the number is the cell on its charger */
static void grv_batt(int32_t x, uint32_t batt)
{
    char t[8];
    uint32_t pct = batt & 0x7Fu, plug = batt & BATT_PLUG, read = pct <= 100u, k;
    uint32_t lit = read && pct ? (pct + 10u) / 20u : 0u;
    uint16_t c = read && !plug && pct <= BATT_LOW ? GC(HOT) : GC(MUTED);
    lit = read && pct && !lit ? 1u : lit;            /* (5 %: still one block, 0 %: none) */
    if (plug) {
        grv_rect(x, 6, 2, 4, c);
        grv_rect(x + 4, 6, 2, 4, c);
        grv_rect(x, 10, 6, 4, c);
        grv_rect(x + 2, 14, 2, 4, c);
    }
    grv_rect(x + 10, 4, 4, 2, c);
    grv_outline(x + 8, 6, 8, 14, c);
    grv_rect(x + 10, 18 - (int32_t)lit * 2, 4, (int32_t)lit * 2, c);
    if (read) {
        grv_int(t, (int32_t)pct, 1);
        for (k = 0; t[k]; k++)
            ;
        t[k++] = '%', t[k] = 0;
        grv_text(x + 18, 6, &FONT_XS, t, c);
    }
}

static void grv_head(const scr_head_t *h)
{
    char t[12], q[8];
    const char *e = h->engine;
    int32_t x, k, px, end;
    uint32_t tag = h->lofi;
    uint16_t c;
    grv_menu_fill(0, 0, 240, 22, 3);
    grv_rect(0, 22, 240, 2, GRV_C[h->pc]);       /* the rule: the page's colour */
    grv_int(t, h->track + 1, 1);                     /* the track: black on its colour (1-12: two digits wider) */
    k = h->track >= 9 ? 22 : 16;
    grv_rect(4, 4, k, 16, GT((uint32_t)h->track));
    grv_text_c(4, k, 4, &FONT_B, t, GC(BLACK));
    project_pattern_name((uint32_t)h->pattern, t);      /* the pattern (A1 .. D16), the queued one in glow */
    px = GRV_HX_PAT - text_w(&FONT_XS, t);
    if (h->queued >= 0) {
        project_pattern_name((uint32_t)h->queued, q);
        px -= text_w(&FONT_XS, ">") + text_w(&FONT_XS, q);
    }
    end = px - 2;                                    /* what stands before the pattern ends here at the latest */
    x = 8 + k;
    if (x + text_w(&FONT_XS, e) > end)               /* the engine: its long name gives way to its three letters */
        e = GRV_ENG3[h->eng % ENG_COUNT];
    x = grv_text(x, 6, &FONT_XS, e, GC(TEXT));
    if (tag && x + 4 + text_w(&FONT_XS, "22K") > end)
        tag = 0;                                     /* the lo-fi rate's tag gives way before that */
    if (tag)
        x = grv_text(x + 4, 6, &FONT_XS, tag == 2u ? "11K" : "22K", GC(GLOW));
    if (h->preset[0]) {                              /* a KIT's preset gives way first: the letters that fit */
        char p[sizeof h->preset];
        grv_copy(p, h->preset, sizeof p);
        for (k = 0; p[k]; k++)
            ;
        while (k > 0 && x + 4 + text_w(&FONT_XS, p) > end - 2)   /* (a word beside a word: 4 px) */
            p[--k] = 0;
        if (k > 2 || !h->preset[k])                  /* (whole, or three letters and more: fewer say nothing) */
            grv_text(x + 4, 6, &FONT_XS, p, GC(MUTED));
    }
    x = grv_text(px, 6, &FONT_XS, t, GC(TEXT));
    if (h->queued >= 0) {
        x = grv_text(x, 6, &FONT_XS, ">", GC(MUTED));
        grv_text(x, 6, &FONT_XS, q, GC(GLOW));
    }
    grv_int(t, h->bpm, 1);
    grv_text(GRV_HX_BPM, 6, &FONT_XS, t, GC(TEXT));
    grv_rect(GRV_HX_LAMP, 4, 22, 16, GC(BLACK));     /* the lamps: play (glow), rec (lamp red), off grey */
    for (k = 0; k < 3; k++)
        grv_rect(GRV_HX_LAMP + 2 + k * 2, 6 + k * 2, 2, 12 - k * 4, h->playing ? GC(GLOW) : GC(LAMPOFF));
    c = h->rec ? GC(LAMPON) : GC(LAMPOFF);
    grv_rect(GRV_HX_LAMP + 14, 8, 4, 2, c);
    grv_rect(GRV_HX_LAMP + 12, 10, 8, 4, c);
    grv_rect(GRV_HX_LAMP + 14, 14, 4, 2, c);
    /* the measured CPU of the busier core, under its name: a figure with no name beside a battery is read as the
     * battery's (quiet until it warns) */
    c = h->warn ? GC(HOT) : GC(MUTED);
    x = grv_text(GRV_HX_CPU, 6, &FONT_XS, "CPU", c);
    grv_int(t, h->cpu > 999 ? 999 : h->cpu, 1);
    for (k = 0; t[k]; k++)
        ;
    t[k++] = '%', t[k] = 0;
    grv_text(x + 2, 6, &FONT_XS, t, c);
    grv_rect(GRV_HX_RULE, 4, 2, 16, GC(CAP));        /* the rule: the CPU's group, the battery's */
    grv_batt(GRV_HX_BATT, h->batt);
}

/* ----------------------------------------------------------------- knobs --- */
static void grv_knobs(const scr_knobs_t *k)
{
    uint32_t i;
    uint16_t pc = GRV_C[k->pc];
    grv_menu_fill(0, 192, 240, 48, 3);
    grv_rect(0, 192, 240, 2, pc);
    for (i = 0; i < 4u; i++) {
        const char *val = k->value[i];
        char num[10];
        int32_t x = (int32_t)i * 60, b, n = 0, u, dg = 0;
        int big = text_w(&FONT_B, val) <= 52;
        uint16_t vc = !k->used[i] ? GC(DIM) : k->locked[i] ? GC(GLOW) : GC(TEXT);
        if (i)
            grv_rect(x, 196, 2, 40, GC(BEVHI));      /* the cells' rule */
        /* (a name of 9 letters, TRK SWING, fills the cell: 2 px further left, clear of the next cell's rule) */
        grv_text(x + (text_w(&FONT_XS, k->label[i]) > 52 ? 4 : 6), 197, &FONT_XS, k->label[i],
                 k->used[i] ? GC(MUTED) : GC(DIM));
        /* a number with its unit after it ("235ms", "100%"): the number big, the unit small beside it */
        for (; val[n] && ((val[n] >= '0' && val[n] <= '9') || val[n] == '.' || (!n && (val[n] == '+' || val[n] == '-')));
             n++)
            num[n] = val[n], dg |= val[n] >= '0' && val[n] <= '9';
        num[n] = 0;
        for (u = n; (val[u] | 0x20) >= 'a' && (val[u] | 0x20) <= 'z'; u++)
            ;
        u += val[u] == '%';
        if (dg && u > n && !val[u] && text_w(&FONT_B, num) + 2 + text_w(&FONT_XS, val + n) <= 52) {
            b = grv_text(x + 6, 211, &FONT_B, num, vc);
            grv_text(b + 2, 213, &FONT_XS, val + n, k->used[i] ? GC(MUTED) : GC(DIM));
        } else {
            grv_text(x + 6, big ? 211 : 213, big ? &FONT_B : &FONT_XS, val, vc);
        }
        if (k->used[i] && k->unit[i] >= 0) {         /* the knob's LED bar: 12 blocks, lit in the page's colour */
            int32_t lit = (k->unit[i] * 12 + 128) / 256;
            lit = lit < 1 ? 1 : lit;
            for (b = 0; b < 12; b++)
                grv_rect(x + 6 + b * 4, 230, 2, 4, b < lit ? pc : GC(CAP));
        }
    }
}

/* ----------------------------------------------------------------- steps --- */
/* A step is a black well: a trig is a bar as tall as its velocity (white
 * while it is the step sounding), an accent its top split off, a ratchet black dividers, an empty step its floor
 * (the beats brighter; outlined in glow when the playhead is on it), a held step framed, p-locks a dot under it */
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
        int32_t sx = 8 + i * 14, h = 4 + (s->ratch[i] >> 4) * 2, n = s->ratch[i] & 15, r;
        int on = s->trigs >> i & 1u, ph = i == s->step, lock = s->locks >> i & 1u;
        if (s->page0 + i >= s->len || !grv_hit(sx, 164, 12, 22))
            continue;                                 /* past the track's length: nothing there */
        grv_rect(sx, 164, 12, 18, GC(BLACK));
        if (on) {
            grv_rect(sx, 182 - h, 12, h, ph ? GC(TEXT) : GC(V2));
            if (s->accent >> i & 1u) {               /* an accent: the bar's top 2 px in white, split off */
                grv_rect(sx, 182 - h, 12, 2, GC(TEXT));
                grv_rect(sx, 184 - h, 12, 2, GC(BLACK));
            }
            if (s->maybe >> i & 1u)                   /* a probability or a condition: sometimes */
                grv_checker(sx, 182 - h, 12, h, GC(BLACK));
            n = grv_min(n, (h + 2) / 4);             /* ratchets: the bar in that many parts (as far as 2 px parts fit) */
            for (r = 1; r < n; r++)
                grv_rect(sx, 182 - 2 * ((h * r + n) / (2 * n)), 12, 2, GC(BLACK));
        } else {
            /* its floor: brighter on a beat, twice as tall where a bar starts (4/4 at 1x: 1 5 9 13, and 1) */
            if (s->bar >> i & 1u)
                grv_rect(sx, 178, 12, 4, GC(MUTED));
            else
                grv_rect(sx, 180, 12, 2, s->beat >> i & 1u ? GC(MUTED) : GC(CAP));
            if (ph)
                grv_outline(sx, 164, 12, 18, GC(GLOW));
        }
        if (s->held >> i & 1u)
            grv_outline(sx, 164, 12, 18, GC(TEXT));
        if (lock)
            grv_rect(sx + 4, 184, 4, 2, GC(V3));     /* it has p-locks */
        if (i == s->sel) {                            /* the selected step (EDIT, ARP): a bar, around the lock's dot */
            grv_rect(sx, 184, lock ? 2 : 12, 2, GC(TEXT));
            if (lock)
                grv_rect(sx + 10, 184, 2, 2, GC(TEXT));
        }
    }
}

/* ------------------------------------------------------------ main pages --- */
static const char *const GRV_BANKS[PAGE_COUNT][NAV_GLO_BANKS] = {
    {"1", "2", "3", "4"},
    {"FILTER", "FILTER", "F ENV", "F ENV", "AMP ENV", "AMP ENV", "PITCH ENV"},
    {"LFO 1", "LFO 1", "LFO 2", "LFO 2", "LFO 3", "LFO 3"},
    {"INSERT 1", "INSERT 1", "INSERT 2", "INSERT 2", "DELAY", "DELAY", "REVERB", "REVERB"},
    {"TRACK", "ENGINE", "LO-FI", "TEMPO", "GROOVE", "FEEL", "KEY+TIME", "COND", "PERFORM", "MIDI", "MASTER 1",
     "MASTER 1", "MASTER 2", "MASTER 2", "EQ", "COMP", "COMP + LIMIT", "CHAIN", "DEVICE"},
    {"STEP", "STEP", "ACCENT+SLIDE", "GEN 1 RHYTHM", "GEN 2 MOVE", "GEN 3 NOTES"},
    {"LIVE CHORD", "STRUM", "LIVE ARP", "GATE+TAPER", "FOLLOW"},
    {"LEVEL", "PAN", "DLY SEND", "REV SEND"}};   /* (the MIXER's rows) */
static const char *const GRV_KIT_BANKS[NAV_KIT_BANKS] = {"DRUM 1-4", "DRUM 5-8", "MIX", "KIT"};   /* (a KIT's SEL) */
static const char *const GRV_FXI[FX_INSERT_COUNT] = FX_INSERT_NAMES;
static const char *const GRV_FXP[FXP_COUNT] = FXP_NAMES;

/* the page's colour (docs/DESIGN.md § UI): each page its own, the overlays the text colour (a picklist keeps the
 * colour of the page it opened on, the punch-ins FX's, the count-in the record lamp's) */
static uint8_t grv_pc(const scr_main_t *m)
{
    static const uint8_t PC[PAGE_COUNT] = {GRV_CO_GLOW, GRV_CO_V2, GRV_CO_V3, GRV_CO_V4, GRV_CO_LEMON, GRV_CO_TAN,
                                           GRV_CO_SKY, GRV_CO_LEMON};   /* (the MIXER: GLO's, where the mix was) */
    switch (m->kind) {
    case GRV_MK_HOME: case GRV_MK_SOUNDS: case GRV_MK_PROJECT: case GRV_MK_NAME: case GRV_MK_HINT: return GRV_CO_TEXT;
    case GRV_MK_PUNCH: return GRV_CO_V4;
    case GRV_MK_COUNT: return GRV_CO_LAMPON;
    default: return PC[m->page % PAGE_COUNT];
    }
}

/* the page's name, black on a chip of its colour; returns where the row goes on */
static int32_t grv_chip(const char *title)
{
    int32_t w = text_w(&FONT_XS, title) + 8;
    grv_rect(8, 32, w, 12, GP);
    grv_text(12, 32, &FONT_XS, title, GC(BLACK));
    return 8 + w + 6;
}

/* the box's title row: what the page is, which bank, and the banks as dots in their sections (sec: a bit per bank that
 * is a section's first, nav_page_sections): 2 px more between two sections, the bank on the knobs in the page's
 * colour, the rest of its section lighter than the other sections' */
static int32_t grv_title(const char *title, const char *sub, int32_t bank, int32_t nbanks, uint32_t sec)
{
    int32_t x = grv_chip(title), i, cur = 0, g = 0, dx = 230 - nbanks * 6;
    if (sub && sub[0]) {
        grv_text(x, 32, &FONT_XS, sub, GC(TEXT));
        x += text_w(&FONT_XS, sub) + 4;
    }
    if (nbanks < 2)
        return x;                     /* (where the row is free from: grv_when) */
    for (i = 1; i < nbanks; i++) {
        dx -= (int32_t)(sec >> i & 1u) * 2;
        cur += i <= bank && (sec >> i & 1u);
    }
    for (i = 0; i < nbanks; i++, dx += 6) {
        if (i && (sec >> i & 1u))
            dx += 2, g++;
        grv_rect(dx, 36, 4, 4, i == bank ? GP : g == cur ? GC(MUTED) : GC(CAP));
    }
    return x;
}

/* a fixed 3-octave keyboard from lo (a C): sounding notes bright, the chosen notes (mark) in voice 2, glow for the
 * first of them */
static const int8_t GRV_WI[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};   /* white index of a pitch class */

/* the left edge of key s (0..35) of the keyboard from lo: a white key 8 px wide, a black one 10, 4 px further in */
static int32_t grv_key_x(uint32_t lo, uint32_t s)
{
    uint32_t pc = (lo + s) % 12u;
    int black = GRV_WI[pc] < 0;
    return 16 + ((int32_t)(s / 12u) * 7 + (black ? GRV_WI[pc - 1u] : GRV_WI[pc])) * 10 + black * 4;
}

static void grv_keys(int32_t y, int32_t h, uint32_t lo, const uint32_t on[4], const int16_t *mark, uint32_t nmark)
{
    uint32_t pass, s, k;
    int32_t bh = (h * 3 / 5) & ~1;
    for (pass = 0; pass < 2u; pass++)                 /* the white keys, then the black ones over them */
        for (s = 0; s < 36u; s++) {
            uint32_t note = lo + s;
            int32_t x = grv_key_x(lo, s);
            uint16_t c;
            int black = GRV_WI[note % 12u] < 0;
            if ((uint32_t)black != pass)
                continue;
            c = black ? GC(BLACK) : GC(CAP);
            for (k = 0; k < nmark; k++)
                if (mark[k] == (int16_t)note)
                    c = k ? GC(V2) : GC(GLOW);
            if (on && (on[note >> 5 & 3u] >> (note & 31u) & 1u))
                c = GC(TEXT);
            if (black) {
                grv_rect(x, y, 10, bh + 2, GC(BLACK));
                grv_rect(x + 2, y, 6, bh, c == GC(BLACK) ? GC(BEVHI) : c);
            } else {
                grv_rect(x, y, 8, h, c);
            }
        }
}

static const uint8_t GRV_PAD_X[11] = {14, 32, 50, 72, 90, 112, 130, 148, 170, 188, 210};   /* like the black keys */

#include "ui/pics.c"

/* the page's picture: the offset in scr_main_t from which its values are drawn inside the picture's rows only (the
 * bytes before it are the box's frame: its title, its bank dots); 0: the page has none */
static uint32_t grv_pic(const scr_main_t *m)
{
    if (m->kind == GRV_MK_KIT)
        return (uint32_t)offsetof(scr_main_t, u.kit.sel);
    return m->kind == GRV_MK_SOUND && PIC_FN[m->u.snd.engine % ENG_COUNT] ? (uint32_t)offsetof(scr_main_t, u.snd.x) : 0u;
}

static void grv_page_sound(const scr_main_t *m, const scr_live_t *l)
{
    int32_t x, b, k;
    char t[4];
    if (grv_pic(m)) {                 /* the engine's picture in place of its banks' map and the keyboard */
        grv_title("SOUND", m->u.snd.eng, m->bank, m->nbanks, nav_page_sections(PAGE_SOUND, 0));
        if (grv_hit(8, 44, 224, 86)) {
            grv_scr.clip = 1;
            PIC_FN[m->u.snd.engine % ENG_COUNT](m, &l->u.pic);
            grv_scr.clip = 0;
        }
        return;
    }
    grv_title("SOUND", "", m->bank, m->nbanks, nav_page_sections(PAGE_SOUND, 0));
    x = grv_text(10, 44, &FONT_M, m->u.snd.eng, GP);
    if (m->u.snd.preset[0])
        grv_text(x + 10, 50, &FONT_B, m->u.snd.preset, GC(TEXT));
    for (b = 0; b < 5; b++) {                         /* the banks' map: the one on the knobs in text (5: TUNE) */
        int32_t y = 66 + b * 10;
        int cur = b == m->bank;
        grv_int(t, b + 1, 1);
        grv_text(10, y, &FONT_XS, t, cur ? GP : GC(DIM));
        for (k = 0; k < 4; k++)
            if (m->u.snd.x.names[b][k][0])
                grv_text(24 + k * 52, y, &FONT_XS, m->u.snd.x.names[b][k], cur ? GC(TEXT) : GC(DIM));
    }
    grv_keys(118, 12, m->u.snd.lo, l->notes, 0, 0);
}

static void grv_page_kit(const scr_main_t *m, const scr_live_t *l)
{
    /* the sound on the knobs; which of its banks (DRUM 1-4, DRUM 5-8, MIX, KIT; an FX model's DRUM 9-12 third)
     * beside the banks' dots (the four dots and the gaps of its three sections: from 202; five: from 196) */
    const int wide = m->nbanks > NAV_KIT_BANKS;   /* (DRUM 9-12 is there, third: an FX model's) */
    const char *bn = wide && m->bank == 2 ? "DRUM 9-12" : GRV_KIT_BANKS[(m->bank - (wide && m->bank > 2)) % NAV_KIT_BANKS];
    grv_title(m->u.kit.sec ? (m->u.kit.sec == 'B' ? "KIT B" : "KIT A") : "KIT", m->u.kit.name, m->bank, m->nbanks,
              nav_page_sections(PAGE_SOUND, 1 + wide));
    grv_text(196 - 6 * wide - text_w(&FONT_XS, bn), 32, &FONT_XS, bn, GC(MUTED));   /* (a fifth dot: 6 px sooner) */
    if (grv_hit(8, 44, 224, 86)) {
        grv_scr.clip = 1;
        pic_kit(m, l);
        grv_scr.clip = 0;
    }
}

static float grv_bend(float x, float k) { return x / (x + k * (1.0f - x) + 1e-9f); }

/* An envelope on a steady time axis: each of A, D, R gets 2..54 px by its raw value, S a fixed 28. Its picture's
 * measures, and its level (0..1) at i px along: the one function the curve is drawn from and its live dot is put on */
typedef struct {
    int32_t wa, wd, ws, wr;
    float s, ka, kd;
} grv_envg_t;

static void grv_env_geo(const int16_t *e, grv_envg_t *g)
{
    g->wa = 2 + (e[0] * 26 / 127) * 2, g->wd = 2 + (e[1] * 26 / 127) * 2, g->ws = 28, g->wr = 2 + (e[3] * 26 / 127) * 2;
    g->s = (float)e[2] * 0.01f, g->ka = grv_exp2f((float)e[4] * 0.05f), g->kd = grv_exp2f((float)e[5] * 0.05f);
}

static float grv_env_at(const grv_envg_t *g, float i)
{
    float u;
    if (i <= (float)g->wa)
        return 1.0f - grv_bend(1.0f - i / (float)g->wa, g->ka);
    if ((i -= (float)g->wa) <= (float)g->wd)
        return g->s + (1.0f - g->s) * grv_bend(1.0f - i / (float)g->wd, g->kd);
    if ((i -= (float)g->wd) <= (float)g->ws)
        return g->s;
    u = (i - (float)g->ws) / (float)g->wr;
    return u >= 1.0f ? 0.0f : g->s * grv_bend(1.0f - u, g->kd);
}

/* a live dot's 6 x 6 px corner into p: a place xf px along a curve drawn a column every 2 px from x0, at the height
 * yy the curve has there. The column is the one whose run reaches back over xf (grv_vrun: from the last column's
 * height to its own), so the dot's middle is on lit pixels of the line wherever the note is, a steep stage too */
static void grv_dot_at(int32_t x0, float xf, int32_t yy, int32_t *p)
{
    p[0] = x0 + ((int32_t)(xf + 1.999f) & ~1) - 2;
    p[1] = (yy - 2) & ~1;
}

/* an envelope graph's live dot (grv_env_graph's x, y, h); 0: no note sounding. At first its height was the
 * voice's level and its place the stage's time, each on its own: off the line whenever the two disagreed with the
 * picture (a note let go before its sustain, a retrigger's attack from where it was, a locked step's values). Now the
 * place is where the picture has the voice's level (t8: the stage's time 0..255; f8: the level the attack or the
 * release began from) and the height is read off the picture there:
 *   attack    from 0 its own time; a retrigger starts up the rise, where its level is
 *   decay     its time; sustain: held still, the middle of the flat
 *   release   from the sustain its own time; let go early: down the decay's slope while it is above the sustain,
 *             then down the release's, always at the level heard */
static int grv_env_dot(int32_t x, int32_t y, int32_t h, const int16_t *e, uint32_t stage, uint32_t t8, uint32_t f8,
                       int32_t *p)
{
    grv_envg_t g;
    float t = (float)t8 * (1.0f / 255.0f), f = (float)f8 * (1.0f / 255.0f), xf, lv, d;
    grv_env_geo(e, &g);
    if (stage == ENV_ATTACK) {
        lv = f + (1.0f - f) * (1.0f - grv_bend(1.0f - t, g.ka));
        xf = (float)g.wa * (f8 ? 1.0f - grv_bend(1.0f - lv, 1.0f / g.ka) : t);
    } else if (stage == ENV_DECAY) {
        xf = (float)g.wa + t * (float)g.wd;
    } else if (stage == ENV_SUSTAIN) {
        xf = (float)(g.wa + g.wd + g.ws / 2);
    } else {
        lv = f * grv_bend(1.0f - t, g.kd);
        d = (float)f8 - g.s * 255.0f;
        if (d > -1.5f && d < 1.5f)                     /* (from the sustain, to the telemetry's step) */
            xf = (float)(g.wa + g.wd + g.ws) + t * (float)g.wr;
        else if (lv > g.s)
            xf = (float)g.wa + (float)g.wd * (1.0f - grv_bend((lv - g.s) / (1.0f - g.s), 1.0f / g.kd));
        else
            xf = (float)(g.wa + g.wd + g.ws)
                 + (float)g.wr * (g.s > 0.0f ? 1.0f - grv_bend(lv / g.s, 1.0f / g.kd) : 1.0f);
    }
    grv_dot_at(x + 2, xf, y + h - 4 - (int32_t)(grv_env_at(&g, xf) * (float)(h - 8) + 0.5f), p);
    return stage != ENV_IDLE;
}

static void grv_env_graph(int32_t x, int32_t y, int32_t w, int32_t h, const int16_t *e, int on, uint32_t stage,
                          uint32_t t8, uint32_t lvl8, const char *label)
{
    grv_envg_t g;
    int32_t wa, wd, ws, wr;
    int32_t x0 = x + 2, top = y + 4, span = h - 8, bot = top + span, i, py = bot, dot[2];
    float s;
    uint16_t c = on ? GP : GC(DIM);
    grv_env_geo(e, &g);
    wa = g.wa, wd = g.wd, ws = g.ws, wr = g.wr, s = g.s;
    grv_rect(x, bot + 2, w, 2, GC(CAP));
    grv_text(x + w - text_w(&FONT_XS, label) - 2, y, &FONT_XS, label, on ? GC(MUTED) : GC(DIM));
    for (i = 0; i <= wa + wd + ws + wr; i += 2) {
        int32_t yy = bot - (int32_t)(grv_env_at(&g, (float)i) * (float)span + 0.5f);
        if (on)                                        /* the one on the knobs: filled under its curve */
            grv_rect(x0 + i, yy & ~1, 2, bot + 2 - (yy & ~1), GC(FILL));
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
    if (grv_env_dot(x, y, h, e, stage, t8, lvl8, &dot[0]))   /* the last note: where its envelope is now */
        grv_rect(dot[0], dot[1], 6, 6, GC(GLOW));          /* (what moves with the sound: glow) */
}

/* the filter's response on a steady axis: 20 Hz .. 18 kHz (log), -36 .. +24 dB */
static void grv_filter_graph(const scr_main_t *m)
{
    const int32_t gx = 12, gy = 46, gw = 216, gh = 84;
    float fc = (float)m->u.env.fc, r = (float)m->u.env.reso * 0.01f, k = 1.414f * (1.0f - r) + 0.06f * r;
    float oct = grv_log2f(900.0f);
    int32_t i, py = 0, hx, hy, d;
    float dbc = m->u.env.type == 1 ? 0.0f : -6.0206f * grv_log2f(k);   /* the response at the cutoff */
    grv_rect(gx, gy + 24 * (gh - 2) / 60, gw, 2, GC(BEVHI));   /* 0 dB */
    for (d = 100; d <= 10000; d *= 10) {                       /* the decades */
        int32_t xx = gx + (int32_t)(grv_log2f((float)d / 20.0f) / oct * (float)gw);
        grv_rect(xx & ~1, gy + gh - 6, 2, 6, GC(CAP));
    }
    for (i = 0; i <= gw; i += 2) {
        float f = 20.0f * grv_exp2f((float)i / (float)gw * oct), w = f / fc, a = 1.0f - w * w;
        float den = a * a + k * k * w * w;
        float num = m->u.env.type == 0 ? 1.0f : m->u.env.type == 1 ? k * k * w * w : w * w * w * w;
        float db = 3.0103f * (grv_log2f(num + 1e-12f) - grv_log2f(den + 1e-12f));
        int32_t yy;
        db = db > 24.0f ? 24.0f : db < -36.0f ? -36.0f : db;
        yy = gy + (int32_t)((24.0f - db) / 60.0f * (float)(gh - 2));
        grv_vrun(gx + i, i ? py : yy, yy, GP);
        py = yy;
    }
    dbc = dbc > 24.0f ? 24.0f : dbc < -36.0f ? -36.0f : dbc;
    hy = gy + (int32_t)((24.0f - dbc) / 60.0f * (float)(gh - 2));
    hx = gx + (int32_t)(grv_log2f(fc / 20.0f) / oct * (float)gw);
    if (m->u.env.envamt) {                            /* where FILTER ENV takes the cutoff at its peak */
        float f2 = fc * grv_exp2f(CH_ENV_OCT * (float)m->u.env.envamt * 0.01f);
        int32_t x2;
        f2 = f2 < 20.0f ? 20.0f : f2 > 18000.0f ? 18000.0f : f2;
        x2 = gx + (int32_t)(grv_log2f(f2 / 20.0f) / oct * (float)gw);
        grv_rect(grv_min(hx, x2) & ~1, (hy + 8) & ~1, grv_max(2, (x2 > hx ? x2 - hx : hx - x2) & ~1), 2, GC(V3));
        grv_rect((x2 - 2) & ~1, (hy + 6) & ~1, 4, 6, GC(V3));
    }
    grv_rect((hx - 3) & ~1, (hy - 3) & ~1, 6, 6, GC(TEXT));
}

/* PITCH ENV (0.3.13) on a steady axis: the note's pitch a rule across the middle, AMOUNT up or down from it (36 px
 * at 48 semitones, by its square root: an octave is half of that, a semitone still shows), ATTACK 0 (none) or
 * 2..52 px and DECAY 4..104 px by their raw values. AMOUNT's height in px, signed */
static float grv_penv_h(const int16_t *e)
{
    float a = (float)(e[0] < 0 ? -e[0] : e[0]) * (1.0f / 48.0f);
    return (e[0] < 0 ? -36.0f : 36.0f) * grv_sqrtf(a);
}

/* .. the share of AMOUNT at i px along (0..1), and the widths: the curve's and its dot's one function */
static float grv_penv_at(const int16_t *e, float i, int32_t *wa, int32_t *wd)
{
    float k = grv_exp2f((float)e[3] * 0.05f), u;
    *wa = e[1] > 0 ? 2 + (e[1] * 50 / 127 & ~1) : 0;
    *wd = 4 + ((e[2] + 64) * 100 / 127 & ~1);
    if (i < (float)*wa)
        return 1.0f - grv_bend(1.0f - i / (float)*wa, k);
    u = 1.0f - (i - (float)*wa) / (float)*wd;
    return u <= 0.0f ? 0.0f : grv_bend(u, k);
}

/* its live dot's 6 x 6 px corner into p (t8: the newest note's place, 0..127 the attack, 128..255 the decay): on
 * the line, as the envelopes' (grv_dot_at) */
static void grv_penv_dot(const scr_main_t *m, uint32_t t8, int32_t *p)
{
    const int16_t *e = m->u.env.pe;
    int32_t wa, wd;
    float xf;
    (void)grv_penv_at(e, 0.0f, &wa, &wd);
    xf = t8 < 128u ? (float)wa * (float)t8 * (1.0f / 128.0f) : (float)wa + (float)wd * (float)(t8 - 128u) * (1.0f / 127.0f);
    grv_dot_at(12, xf, 88 - (int32_t)(grv_penv_at(e, xf, &wa, &wd) * grv_penv_h(e)), p);
}

static void grv_penv_graph(const scr_main_t *m, const scr_live_t *l)
{
    const int16_t *e = m->u.env.pe;
    const int32_t x0 = 12, cy = 88;
    int32_t wa, wd, i, py = cy, yy = cy, dot[2];
    float h = grv_penv_h(e);
    grv_text(230 - text_w(&FONT_XS, "PITCH") - 2, 44, &FONT_XS, "PITCH", GC(MUTED));
    if (!e[0])                                         /* AMOUNT 0: off, the note as played */
        grv_text(x0, 44, &FONT_XS, "OFF", GC(DIM));
    (void)grv_penv_at(e, 0.0f, &wa, &wd);
    for (i = 0; i <= wa + wd; i += 2) {
        yy = cy - (int32_t)(grv_penv_at(e, (float)i, &wa, &wd) * h);
        if (yy < cy)                                   /* filled between the curve and the note's pitch */
            grv_rect(x0 + i, yy & ~1, 2, cy - (yy & ~1), GC(FILL));
        else if (yy > cy)
            grv_rect(x0 + i, cy, 2, (yy + 2 & ~1) - cy, GC(FILL));
        grv_vrun(x0 + i, i ? py : yy, yy, GP);
        py = yy;
    }
    grv_rect(x0, cy, 216, 2, GC(BEVHI));               /* the note's pitch */
    if (e[0]) {                                        /* the handles the knobs move: the peak, the landing */
        grv_rect(x0 + wa - 1 & ~1, (cy - (int32_t)h & ~1) - 1, 4, 4, GC(TEXT));
        grv_rect(x0 + wa + wd - 1 & ~1, cy - 1, 4, 4, GC(TEXT));
    }
    if (l->stage[0]) {                                 /* the last note: where its pitch is now */
        grv_penv_dot(m, l->t[0], dot);
        grv_rect(dot[0], dot[1], 6, 6, GC(GLOW));
    }
}

static void grv_page_env(const scr_main_t *m, const scr_live_t *l)
{
    /* (a MIDI track: FILTER and AMP ENV only, banks 0 and 4, shown as two dots in two sections) */
    grv_title("ENV", GRV_BANKS[PAGE_ENV][m->bank % 7u], m->nbanks == 2u ? m->bank >= 4u : m->bank, m->nbanks,
              m->nbanks == 2u ? 3u : nav_page_sections(PAGE_ENV, 0));
    if (m->bank < 2u) {
        grv_filter_graph(m);
        return;
    }
    if (m->bank >= NAV_ENV_PITCH) {
        grv_penv_graph(m, l);
        return;
    }
    grv_env_graph(10, 44, 220, 42, m->u.env.fe, m->bank < 4u, l->stage[0], l->t[0], l->lvl[0], "FILTER");
    grv_env_graph(10, 88, 220, 42, m->u.env.ae, m->bank >= 4u, l->stage[1], l->t[1], l->lvl[1], "AMP");
}

/* the LFO graph's live dot: its 6 x 6 px corner (the phase along, the output at DEPTH up). As the envelopes'
 * (grv_dot_at): in the column whose run covers its phase, and on a drawn shape never off that run (the output is
 * read a tick before the phase and to 1 in 127: the dot sat a pixel or a column beside its line) */
static void grv_lfo_dot(const scr_main_t *m, const scr_live_t *l, int32_t *p)
{
    float xf = (float)l->ph * (216.0f / 255.0f), dep = (float)m->u.lfo.depth * 0.01f;
    int32_t yy = 95 - (int32_t)((float)l->out * (1.0f / 127.0f) * dep * 32.0f), i = (int32_t)(xf + 1.999f) & ~1, a, b;
    if (m->u.lfo.random) {                             /* (the scope's column being written: its middle) */
        xf = (float)(l->ph * 54u / 256u * 4u + 2u);
    } else {
        b = 95 - (int32_t)(lfo_shape(m->u.lfo.shape, (float)i / 216.0f, 0.0f, 0.0f) * dep * 32.0f);
        a = i ? 95 - (int32_t)(lfo_shape(m->u.lfo.shape, (float)(i - 2) / 216.0f, 0.0f, 0.0f) * dep * 32.0f) : b;
        yy = grv_max(grv_min(yy, grv_max(a, b)), grv_min(a, b));
    }
    grv_dot_at(12, xf, yy, p);
}

static void grv_page_lfo(const scr_main_t *m, const scr_live_t *l)
{
    const int32_t gx = 12, gy = 60, gw = 216, gh = 70, cy = gy + gh / 2, amp = 32;
    float dep = (float)m->u.lfo.depth * 0.01f;
    int32_t i, py = cy, pr = cy, x;
    grv_title("LFO", GRV_BANKS[PAGE_LFO][m->bank % 6u], m->bank, m->nbanks, nav_page_sections(PAGE_LFO, 0));
    x = grv_text(10, 46, &FONT_XS, "TO", GC(MUTED));
    grv_text(x + 6, 46, &FONT_XS, m->u.lfo.dest, m->u.lfo.dest[0] == '-' ? GC(DIM) : GP);
    grv_rect(gx, cy - 1 & ~1, gw, 2, GC(BEVHI));
    if (m->u.lfo.random) {                             /* a random shape: what it really put out, a cycle long */
        for (i = 0; i < 54; i++) {
            int32_t yy = cy - (int32_t)((float)l->u.scope[i] * (1.0f / 127.0f) * dep * (float)amp);
            grv_rect(gx + i * 4, yy & ~1, 4, 2, GP);
        }
    } else {
        for (i = 0; i <= gw; i += 2) {
            float v = lfo_shape(m->u.lfo.shape, (float)i / (float)gw, 0.0f, 0.0f);
            int32_t yr = cy - (int32_t)(v * (float)amp), yy = cy - (int32_t)(v * dep * (float)amp);
            grv_vrun(gx + i, i ? pr : yr, yr, GC(DIM));     /* the shape at full depth, dimmed */
            grv_vrun(gx + i, i ? py : yy, yy, GP);
            py = yy, pr = yr;
        }
    }
    {
        int32_t d[2];
        grv_lfo_dot(m, l, d);
        grv_rect(d[0], d[1], 6, 6, GC(GLOW));
    }
}

/* a node of a signal chain: its name, a value (or none), lit when the knobs are on it */
static void grv_node(int32_t x, int32_t y, int32_t w, int32_t h, const char *label, const char *value, int on)
{
    int32_t tx;
    grv_outline(x, y, w, h, on ? GP : GC(CAP));
    tx = grv_text(x + 6, y + (h - 12) / 2, &FONT_XS, label, on ? GC(TEXT) : GC(MUTED));
    if (value)
        grv_text(tx + 6, y + (h - 12) / 2, &FONT_XS, value, on ? GP : GC(TEXT));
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
    grv_title("FX", GRV_BANKS[PAGE_FX][b & 7u], (int32_t)b, m->nbanks, nav_page_sections(PAGE_FX, 0));
    grv_node(8, 46, 92, 26, "1", GRV_FXI[m->u.fx.ins[0] % FX_INSERT_COUNT], b < 2u);
    grv_arrow(100, 58, 10);
    grv_node(110, 46, 92, 26, "2", GRV_FXI[m->u.fx.ins[1] % FX_INSERT_COUNT], b == 2u || b == 3u);
    grv_arrow(202, 58, 10);
    grv_text(212, 53, &FONT_XS, "OUT", GC(MUTED));
    for (i = 0; i < 2; i++) {                          /* the send buses: the track's send into each (the MIXER's
                                                        * DLY SEND and REV SEND rows) as a bar */
        int32_t x = 8 + i * 112, w = 104;
        int on = b == 4u + (uint32_t)i * 2u || b == 5u + (uint32_t)i * 2u;
        grv_outline(x, 78, w, 26, on ? GP : GC(CAP));
        grv_text(x + 6, 80, &FONT_XS, i ? "REVERB" : "DELAY", on ? GC(TEXT) : GC(MUTED));
        grv_rect(x + 6, 94, w - 12, 4, GC(BEVHI));
        grv_rect(x + 6, 94, ((w - 12) * m->u.fx.snd[i] / 127) & ~1, 4, GC(V2));
    }
    if (b == 4u || b == 5u) {                         /* the delay's taps on 2 bars, fading by FDBK */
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
    } else if (b == 6u || b == 7u) {                  /* the reverb: pre-delay, then the tail by DECAY and SIZE */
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

/* a mixer meter: the level now as a glow bar in a black column w wide, -48 .. 0 dB over 44 px; the peak as a tick
 * that holds (hot near full scale) */
static void grv_meter(int32_t x, int32_t w, uint32_t bar, uint32_t pk)
{
    int32_t b = (int32_t)bar * 2, p = (int32_t)(pk & 127u) * 2;
    grv_rect(x, 74, w, 44, GC(BLACK));
    grv_rect(x, 118 - b, w, b, GC(GLOW));
    if (p)
        grv_rect(x, 118 - p, w, 2, pk & 128u ? GC(HOT) : GC(TEXT));
}

/* the MIXER (a tap of HOME): the 12 tracks, 18 px a strip. Its chip (hollow while it is out: muted, or another's
 * solo); under the four on the knobs, their knob; the row's value as a bar in a well (LEVEL in the track's colour, a
 * send in the bus's; the PAN row keeps the level, dimmed, and lights the pan marks), the selected track's well framed;
 * its meter beside the well (4 px, 2 px off it), its pan under it. A track out over MIDI has an empty well: nothing
 * of it is in the mix */
static void grv_page_mix(const scr_main_t *m, const scr_met_t *met)
{
    static const uint8_t BAR[NAV_MIX_ROWS] = {GRV_CO_BLACK, GRV_CO_DIM, GRV_CO_V2, GRV_CO_V3};   /* (LEVEL: GT) */
    uint32_t row = m->u.mix.row % NAV_MIX_ROWS;
    char t[4];
    int32_t i;
    grv_title("MIXER", GRV_BANKS[PAGE_MIX][row], (int32_t)row, (int32_t)NAV_MIX_ROWS, 0xFu);
    for (i = 0; i < (int32_t)GROOVE_TRACKS; i++) {
        int32_t sx = 12 + i * 18, h = (m->u.mix.val[i] * 40 / 127) & ~1, cw = i >= 9 ? 16 : 12, px;
        int sel = i == m->u.mix.sel, solo = m->u.mix.solo >> i & 1u;
        int out = (m->u.mix.mute >> i & 1u) || (m->u.mix.solo && !solo);
        grv_int(t, i + 1, 1);
        if (solo || !out)
            grv_rect(sx, 46, cw, 12, solo ? GC(LAMPON) : GT((uint32_t)i));
        else
            grv_outline(sx, 46, cw, 12, GC(CAP));
        grv_text_c(sx, cw, 46, &FONT_XS, t, solo || !out ? GC(BLACK) : GC(DIM));
        if (i / 4 == m->u.mix.sel / 4) {              /* on the knobs: which one */
            t[0] = 'K', t[1] = (char)('1' + i % 4), t[2] = 0;
            grv_text(sx, 60, &FONT_XS, t, GP);
        }
        grv_rect(sx, 74, 10, 44, GC(BLACK));
        grv_outline(sx, 74, 10, 44, sel ? GC(TEXT) : GC(CAP));
        if (m->u.mix.midi >> i & 1u)
            continue;
        grv_rect(sx + 2, 116 - h, 6, h, out ? GC(DIM) : row == NAV_MIX_LEVEL ? GT((uint32_t)i) : GRV_C[BAR[row]]);
        grv_meter(sx + 12, 4, met->bar[i], met->pk[i]);
        px = sx + (m->u.mix.pan[i] * 13 / 256 & ~1);
        grv_rect(sx, 124, 6, 2, row == NAV_MIX_PAN ? GP : GC(CAP));   /* pan: the rail's gap is the centre */
        grv_rect(sx + 10, 124, 6, 2, row == NAV_MIX_PAN ? GP : GC(CAP));
        if (row == NAV_MIX_PAN)
            grv_rect(px, 120, 4, 10, GC(TEXT));
        else
            grv_rect(px, 122, 4, 6, GC(TEXT));
    }
}

/* GLO's track strips (TRACK, ENGINE, LO-FI: the selected track's section): eight of the 12 tracks, 28 px a strip,
 * tracks 1-8 or 5-12 with the selected one. A strip's chip; its left edge */
static int32_t grv_glo_strip(int32_t i, int32_t f0)
{
    char t[4];
    int32_t sx = 8 + (i - f0) * 28;
    grv_int(t, i + 1, 1);
    grv_rect(sx + 2, 46, i >= 9 ? 14 : 12, 12, GT((uint32_t)i));
    grv_text_c(sx + 2, i >= 9 ? 14 : 12, 46, &FONT_XS, t, GC(BLACK));
    return sx;
}

/* a choice of a few as cells in a row, the chosen one filled in the page's colour (n cells of w px from x, 4 px apart) */
static void grv_cells(int32_t x, int32_t y, int32_t w, const char *const *names, int32_t n, int32_t sel)
{
    int32_t i;
    for (i = 0; i < n; i++, x += w + 4) {
        if (i == sel) {
            grv_rect(x, y, w, 18, GP);
            grv_text_c(x, w, y + 4, &FONT_XS, names[i], GC(BLACK));
        } else {
            grv_outline(x, y, w, 18, GC(CAP));
            grv_text_c(x, w, y + 4, &FONT_XS, names[i], GC(DIM));
        }
    }
}

/* a bar's beats in a row from y, h tall: the first in the page's colour and 4 px taller (on: filled, else outlined) */
static void grv_beats(int32_t y, int32_t h, int32_t nb, int on)
{
    int32_t i, w;
    nb = nb > 0 ? nb : 4;
    w = (216 / nb) & ~1;
    for (i = 0; i < nb; i++) {
        int32_t x = 12 + i * w, bw = w > 4 ? w - 2 : w, by = i ? y + 4 : y, bh = i ? h - 4 : h;
        if (on)
            grv_rect(x, by, bw, bh, i ? GC(V2) : GP);
        else
            grv_outline(x, by, bw, bh, GC(CAP));
    }
}

static void grv_page_glo(const scr_main_t *m)
{
    uint32_t b = m->bank;
    char t[8];
    int32_t i;
    int32_t f0 = m->u.glo.sel >= 8u ? (int32_t)GROOVE_TRACKS - 8 : 0;   /* 8 strips: tracks 1-8, or 5-12 */
    grv_title("GLO", GRV_BANKS[PAGE_GLO][b % NAV_GLO_BANKS], 0, 0, 0);
    if (b < NAV_GLO_CHAIN) {
        uint32_t first = b < NAV_GLO_TEMPO ? 0 : b < NAV_GLO_MASTER0 ? NAV_GLO_TEMPO : NAV_GLO_MASTER0;
        const char *section = !first ? "TRACK" : first == NAV_GLO_TEMPO ? "SONG" : "MASTER";
        t[0] = (char)('1' + b - first), t[1] = '/', t[2] = first ? '7' : '3', t[3] = 0;
        grv_text(204 - text_w(&FONT_XS, section), 32, &FONT_XS, section, GC(MUTED));
        grv_text(212, 32, &FONT_XS, t, GP);
    } else
        grv_text(158, 32, &FONT_XS, "GLO = NEXT", GC(MUTED));
    if (b == NAV_GLO_TRACK) {                         /* TRACK: each track's LEN as a number and a bar on 64 steps,
                                                       * its RESET a rule across the bar (where its steps start over)
                                                       * and a number under it, its SPEED at the foot; SCOPE ALL: every
                                                       * strip lit, the knobs move them all */
        int all = m->u.glo.scope != 0u;
        for (i = f0; i < f0 + 8; i++) {
            int32_t sx = grv_glo_strip(i, f0), ln = m->u.glo.len[i], rs = m->u.glo.rst[i], h = (ln * 28 / 64 + 1) & ~1;
            int lit = i == m->u.glo.sel || all;
            grv_int(t, ln, 1);
            grv_text(sx + 2, 60, &FONT_XS, t, lit ? GC(TEXT) : GC(MUTED));
            grv_rect(sx + 2, 74, 14, 32, GC(BLACK));
            grv_outline(sx + 2, 74, 14, 32, lit ? GC(TEXT) : GC(CAP));
            grv_rect(sx + 4, 104 - h, 10, h, GT((uint32_t)i));
            if (rs) {                                 /* the reset: a rule at its step (past the bar: the steps it
                                                       * waits through, the length over and over) */
                int32_t y = 104 - ((rs * 28 / 64 + 1) & ~1);
                grv_rect(sx + 2, y < 76 ? 76 : y, 14, 2, GC(TEXT));
                grv_int(t, rs, 1);
                grv_text(sx + 2, 108, &FONT_XS, t, lit ? GC(TEXT) : GC(MUTED));
            } else {
                grv_text(sx + 2, 108, &FONT_XS, "--", GC(DIM));
            }
            grv_text(sx + 2, 120, &FONT_XS, SPD_NAMES[m->u.glo.spd[i] % SPD_COUNT], lit ? GC(TEXT) : GC(MUTED));
        }
    } else if (b == NAV_GLO_ENGINE) {                 /* ENGINE: each track's engine, where it plays (INT, or MIDI
                                                       * and its channel under it); the MIDI tracks' bend range */
        for (i = f0; i < f0 + 8; i++) {
            int32_t sx = grv_glo_strip(i, f0);
            int sel = i == m->u.glo.sel, midi = (m->u.glo.midi >> i & 1u) != 0u;
            grv_text(sx + 2, 60, &FONT_XS, GRV_ENG3[m->u.glo.eng[i] % ENG_COUNT], sel ? GC(TEXT) : GC(MUTED));
            grv_text(sx + 2, 74, &FONT_XS, midi ? "MIDI" : "INT", midi ? GP : sel ? GC(TEXT) : GC(MUTED));
            if (midi) {
                t[0] = 'C', t[1] = 'H';
                grv_int(t + 2, m->u.glo.chan[i] + 1, 1);
                grv_text(sx + 2, 88, &FONT_XS, t, sel ? GC(TEXT) : GC(MUTED));
            }
        }
        grv_int(t, m->u.glo.bend, 1);
        for (i = 0; t[i]; i++)
            ;
        t[i++] = ' ', t[i++] = 'S', t[i++] = 'T', t[i] = 0;
        grv_kv(12, 112, "MIDI BEND RNG", t, m->u.glo.midi ? GC(TEXT) : GC(DIM));
    } else if (b == NAV_GLO_LOFI) {                   /* LO-FI: each track's rate as three cells, GRIT in voice 3 */
        static const char *const RN[3] = {"44", "22", "11"};
        for (i = f0; i < f0 + 8; i++) {
            int32_t sx = 8 + (i - f0) * 28, r;
            uint32_t rt = m->u.glo.rate[i];
            int sel = i == m->u.glo.sel, midi = rt >= 3u, grit = (m->u.glo.grit >> i & 1u) != 0u;
            grv_int(t, i + 1, 1);
            grv_text(sx + 2, 46, &FONT_XS, t, sel ? GP : midi ? GC(DIM) : GC(TEXT));
            grv_text(sx + 2, 58, &FONT_XS, GRV_ENG3[m->u.glo.eng[i] % ENG_COUNT], midi ? GC(DIM) : GC(MUTED));
            for (r = 0; r < 3; r++) {
                int32_t y = 72 + r * 16;
                if (!midi && (uint32_t)r == rt) {
                    grv_rect(sx + 2, y, 22, 14, grit ? GC(V3) : sel ? GP : GC(V2));
                    grv_text_c(sx + 2, 22, y + 2, &FONT_XS, RN[r], GC(BLACK));
                } else {
                    grv_outline(sx + 2, y, 22, 14, GC(CAP));
                    grv_text_c(sx + 2, 22, y + 2, &FONT_XS, RN[r], GC(DIM));
                }
            }
            if (!midi)
                grv_text(sx + 2, 122, &FONT_XS, grit ? "GRT" : "CLN", grit ? GC(TEXT) : GC(MUTED));
        }
    } else if (b == NAV_GLO_TEMPO) {                  /* TEMPO: the bar's beats as the click plays them (the first
                                                       * accented; outlined with CLICK OFF), the tempo, the click's
                                                       * level, the count-in */
        static const char *const KN[3] = {"OFF", "REC ONLY", "ALWAYS"}, *const CN[3] = {"OFF", "1 BAR", "2 BARS"};
        int on = m->u.glo.click != 0u;
        int32_t w = (int32_t)m->u.glo.clvl * 216 / 100 & ~1;
        grv_beats(46, 28, m->u.glo.beats, on);
        grv_kv(12, 80, "CLICK", KN[m->u.glo.click % 3u], on ? GC(TEXT) : GC(DIM));
        grv_int(t, m->u.glo.bpm, 1);
        grv_kv(148, 80, "BPM", t, GC(TEXT));
        grv_rect(12, 98, 216, 6, GC(CAP));
        if (on && w)
            grv_rect(12, 98, w, 6, GC(V2));
        grv_kv(12, 112, "COUNT-IN", CN[m->u.glo.cin % 3u], m->u.glo.cin ? GC(TEXT) : GC(DIM));
    } else if (b == NAV_GLO_GROOVE) {                 /* GROOVE: 16 steps as the selected track swings them (every
                                                       * other one late by its swing), the record grid's points lit;
                                                       * the grid, its strength, the two swings */
        static const char *const QN[4] = {"AS PLAYED", "1/16", "1/8", "1/4"};
        uint32_t g = m->u.glo.quant == 3u ? 4u : m->u.glo.quant;
        int32_t sw = m->u.glo.tswing ? m->u.glo.tswing : m->u.glo.swing, w = (int32_t)m->u.glo.qstr * 216 / 100 & ~1;
        int32_t late = sw > 50 ? ((sw - 50) * 28 / 100) & ~1 : 0;   /* (75: half a step, 6 px) */
        for (i = 0; i < 16; i++) {
            int32_t d = i & 1 ? late : 0, x = 8 + i * 14 + d;
            if (g && i % (int32_t)g == 0)
                grv_rect(x, 46, 12 - d, 20, GP);
            else
                grv_outline(x, 46, 12 - d, 20, GC(CAP));
        }
        grv_kv(12, 72, "GRID", QN[m->u.glo.quant & 3u], g ? GC(TEXT) : GC(DIM));
        grv_rect(12, 88, 216, 6, GC(CAP));            /* the strength: how far a note moves to its point */
        if (g && w)
            grv_rect(12, 88, w, 6, GC(V2));
        grv_int(t, m->u.glo.swing, 1);
        grv_kv(12, 104, "SWING", t, GC(TEXT));
        grv_int(t, m->u.glo.tswing, 1);
        grv_kv(108, 104, "TRACK", m->u.glo.tswing ? t : "GLB", m->u.glo.tswing ? GC(TEXT) : GC(MUTED));
    } else if (b == NAV_GLO_FEEL) {                   /* FEEL (0.5.3): 16 steps on their grid where the selected
                                                       * track's SWING TYPE and swing put them (a beat's first in the
                                                       * page's colour), the two types; each track's LOCK a lamp
                                                       * under its number (the selected one's number lit) */
        uint32_t sw = m->u.glo.tswing ? m->u.glo.tswing : m->u.glo.swing;
        uint32_t ty = m->u.glo.tswt ? (m->u.glo.tswt - 1u) % SWT_COUNT : m->u.glo.swt % SWT_COUNT;
        for (i = 0; i < 16; i++) {
            int32_t x = 8 + i * 14, d = (int32_t)(swt_steps(ty, (uint32_t)i, sw) * 14.0f);
            d = d / 2 * 2;                            /* (the 2 px grid, either way) */
            grv_outline(x, 46, 12, 20, GC(CAP));
            grv_rect(x + 4 + d, 48, 4, 16, i % 4 ? GC(V2) : GP);
        }
        grv_kv(12, 74, "TYPE", SWT_NAMES[m->u.glo.swt % SWT_COUNT], GC(TEXT));
        grv_kv(120, 74, "TRACK", m->u.glo.tswt ? SWT_NAMES[(m->u.glo.tswt - 1u) % SWT_COUNT] : "GLB",
               m->u.glo.tswt ? GC(TEXT) : GC(MUTED));
        grv_text(12, 92, &FONT_XS, "LOCK", GC(MUTED));
        for (i = 0; i < (int32_t)GROOVE_TRACKS; i++) {
            int32_t x = 12 + i * 18;
            grv_int(t, i + 1, 1);
            grv_text_c(x, 16, 104, &FONT_XS, t, i == m->u.glo.sel ? GC(TEXT) : GC(MUTED));
            grv_rect(x + 4, 118, 8, 8, m->u.glo.locks >> i & 1u ? GC(LAMPON) : GC(LAMPOFF));
        }
    } else if (b == NAV_GLO_KEYTIME) {                /* KEY+TIME: the scale on an octave (root in the page's colour,
                                                       * scale notes in voice 2); the bar's beats, the signature, the
                                                       * bar in steps */
        static const uint8_t WN[7] = {0, 2, 4, 5, 7, 9, 11}, BN[5] = {1, 3, 6, 8, 10}, BX[5] = {0, 1, 3, 4, 5};
        static const char *const NM[7] = {"C", "D", "E", "F", "G", "A", "B"};
        char sg[8];
        int32_t k = 0;
        for (i = 0; i < 7; i++) {
            int32_t x = 16 + i * 30;
            uint32_t n = WN[i];
            int in = m->u.glo.scale >> n & 1u, root = n == m->u.glo.root;
            if (in) {
                grv_rect(x, 48, 28, 44, root ? GP : GC(V2));
                grv_text_c(x, 28, 78, &FONT_XS, NM[i], GC(BLACK));
            } else {
                grv_outline(x, 48, 28, 44, GC(CAP));
                grv_text_c(x, 28, 78, &FONT_XS, NM[i], GC(DIM));
            }
        }
        for (i = 0; i < 5; i++) {
            int32_t x = 16 + (BX[i] + 1) * 30 - 10;
            uint32_t n = BN[i];
            int in = m->u.glo.scale >> n & 1u, root = n == m->u.glo.root;
            grv_rect(x - 2, 46, 22, 28, GC(BLACK));
            if (in)
                grv_rect(x, 48, 18, 24, root ? GP : GC(V2));
            else
                grv_outline(x, 48, 18, 24, GC(CAP));
        }
        grv_beats(98, 14, m->u.glo.beats, 1);
        grv_int(sg, m->u.glo.beats, 1);
        while (sg[k])
            k++;
        sg[k++] = '/';
        grv_int(sg + k, m->u.glo.unit, 1);
        grv_kv(12, 116, "TIME", sg, GC(TEXT));
        grv_int(t, m->u.glo.barsteps, 1);
        grv_kv(108, 116, "BAR", t, GC(TEXT));
        grv_text(168, 116, &FONT_XS, "STEPS", GC(MUTED));
    } else if (b == NAV_GLO_COND) {                   /* COND (0.5.5): its 16 places in two rows (each chord's root,
                                                       * the one sounding filled with glow, CHORD's outlined in the
                                                       * page's colour, a free place a dash), the chord on CHORD by
                                                       * name, its length, the loop's */
        uint32_t tot = 0, cur = m->u.glo.ccur;
        for (i = 0; i < (int32_t)m->u.glo.cn && i < (int32_t)CND_MAX; i++)
            tot += ((uint32_t)(m->u.glo.cc[i][0] >> 4) + 1u) * 4u;
        for (i = 0; i < (int32_t)CND_MAX; i++) {
            int32_t x = 12 + (i & 7) * 27, y = 46 + (i >> 3) * 24;
            if (i >= (int32_t)m->u.glo.cn) {
                if ((uint32_t)i == cur)
                    grv_outline(x, y, 26, 20, GP);
                grv_rect(x + 10, y + 16, 6, 2, GC(CAP));
                continue;
            }
            if ((uint32_t)i == m->u.glo.cpos)
                grv_rect(x, y, 26, 20, GC(GLOW));
            else
                grv_outline(x, y, 26, 20, (uint32_t)i == cur ? GP : GC(CAP));
            grv_text_c(x, 26, y + 4, &FONT_XS, ROOT_NAMES[(m->u.glo.cc[i][0] & 15u) % 12u],
                       (uint32_t)i == m->u.glo.cpos ? GC(BLACK) : GC(TEXT));
            if ((uint32_t)i == m->u.glo.cpos && (uint32_t)i == cur)
                grv_rect(x + 4, y + 16, 18, 2, GC(BLACK));
        }
        if (!m->u.glo.cn) {
            grv_text(12, 100, &FONT_XS, "COND OFF", GC(DIM));
            grv_text(12, 114, &FONT_XS, "KNOB2 RIGHT ADDS A CHORD", GC(MUTED));
        } else if (cur < m->u.glo.cn) {
            uint32_t ty = m->u.glo.cc[cur][1];
            int32_t x;
            x = grv_text(12, 100, &FONT_XS, ROOT_NAMES[(m->u.glo.cc[cur][0] & 15u) % 12u], GC(TEXT)) + 6;
            grv_text(x, 100, &FONT_XS, nav_chord_name(ty), GC(TEXT));
            grv_int(t, (int32_t)(((uint32_t)(m->u.glo.cc[cur][0] >> 4) + 1u) * 4u), 1);
            grv_kv(132, 100, "LEN", t, GC(TEXT));
            grv_int(t, (int32_t)tot, 1);
            grv_kv(12, 114, "LOOP", t, GC(TEXT));
            grv_text(96, 114, &FONT_XS, "STEPS", GC(MUTED));
        } else {
            grv_int(t, (int32_t)tot, 1);
            grv_kv(12, 100, "LOOP", t, GC(TEXT));
            grv_text(12, 114, &FONT_XS, "KNOB2 RIGHT ADDS A CHORD", GC(MUTED));
        }
    } else if (b == NAV_GLO_PERF) {                   /* PERFORM: when a mute lands (K1's three cells), whose the
                                                       * mutes are (K2's two); the keys' velocity, touch -> played
                                                       * (PLAYED: as hit; a number: every key at it), what they play */
        static const char *const TN[3] = {"NOW", "NEXT BAR", "PATTERN"};
        static const char *const MN[2] = {"PROJECT", "PATTERN"};
        int fixed = m->u.glo.kvel != 0u;
        int32_t py = 0, lv = (int32_t)m->u.glo.klvl;
        grv_text(12, 50, &FONT_XS, "MUTE AT", GC(MUTED));
        grv_cells(60, 46, 54, TN, 3, (int32_t)(m->u.glo.mtm % 3u));
        grv_text(12, 72, &FONT_XS, "MUTES", GC(MUTED));
        grv_cells(60, 68, 83, MN, 2, m->u.glo.mmode ? 1 : 0);
        grv_int(t, lv, 1);
        grv_kv(12, 92, "KEY VEL", fixed ? t : "PLAYED", GC(TEXT));
        grv_kv(148, 92, "KEYS", m->u.glo.keys ? "SCALE" : "PIANO", GC(TEXT));
        grv_outline(12, 108, 216, 22, GC(CAP));       /* a key's touch (left to right) -> the velocity played */
        for (i = 0; i <= 208; i += 2) {
            int32_t yy = 126 - ((fixed ? lv : 1 + i * 126 / 208) * 14 / 127 & ~1);
            grv_vrun(16 + i, i ? py : yy, yy, fixed ? GP : GC(V2));
            py = yy;
        }
    } else if (b == NAV_GLO_MIDI) {                   /* MIDI: who leads the clock and whether it goes out; CLK OFS on
                                                       * a rule of +-50 ms about the FM-1's own sound; PRG CHG */
        static const char *const PN[4] = {"OFF", "IN", "OUT", "BOTH"};
        int32_t o = m->u.glo.clkofs, k = 0;
        grv_node(8, 46, 96, 24, "CLOCK", m->u.glo.clock ? "EXT" : "INT", 1);
        grv_arrow(104, 56, 12);
        grv_node(116, 46, 114, 24, "CLK OUT", m->u.glo.clkout ? "ON" : "OFF", m->u.glo.clkout != 0u);
        if (o > 0)
            t[k++] = '+';
        else if (o < 0)
            t[k++] = '-';
        grv_int(t + k, o < 0 ? -o : o, 1);
        while (t[k])
            k++;
        t[k++] = 'm', t[k++] = 's', t[k] = 0;
        grv_kv(12, 78, "CLK OFS", t, o ? GC(TEXT) : GC(MUTED));
        grv_rect(20, 98, 202, 2, GC(CAP));
        for (i = -5; i <= 5; i++)                     /* a tick every 10 ms, the middle one (no offset) taller */
            grv_rect(120 + i * 20, i ? 94 : 92, 2, i ? 4 : 6, GC(CAP));
        grv_rect(118 + o * 2, 92, 6, 10, o ? GP : GC(MUTED));
        grv_kv(12, 112, "PRG CHG", PN[m->u.glo.prg & 3u], m->u.glo.prg ? GC(TEXT) : GC(DIM));
    } else if (b == NAV_GLO_CHAIN) {                  /* CHAIN: its 16 places in two rows, the entry playing lit,
                                                       * ENTRY's in the page's colour; what LENGTH would add */
        int on = m->u.glo.ch_on != 0u;
        char nm[4], cnt[6];
        grv_kv(12, 46, "CHAIN", !on ? "OFF" : m->u.glo.ch_pos == 0xFEu ? "PAUSED" : "ON", on ? GC(TEXT) : GC(DIM));
        project_pattern_name(m->u.glo.ch_add, nm);
        grv_kv(108, 46, "ADDS", nm, GC(TEXT));
        i = 0;                        /* "4/16" */
        if (m->u.glo.ch_n >= 10u)
            cnt[i++] = '1';
        cnt[i++] = (char)('0' + m->u.glo.ch_n % 10u);
        cnt[i++] = '/', cnt[i++] = '1', cnt[i++] = '6', cnt[i] = 0;
        grv_kv(168, 46, "LEN", cnt, GC(TEXT));
        for (i = 0; i < (int32_t)PRJ_CHAIN; i++) {
            int32_t x = 12 + (i & 7) * 27, y = 64 + (i >> 3) * 24;
            if (i >= (int32_t)m->u.glo.ch_n) {        /* (a free place) */
                grv_rect(x + 10, y + 16, 6, 2, GC(CAP));
                continue;
            }
            project_pattern_name(m->u.glo.ch_pat[i], nm);
            if ((uint32_t)i == m->u.glo.ch_pos)
                grv_rect(x, y, 26, 20, GC(GLOW));
            else
                grv_outline(x, y, 26, 20, (uint32_t)i == m->u.glo.ch_cur ? GP : GC(CAP));
            grv_text_c(x, 26, y + 4, &FONT_XS, nm,
                       (uint32_t)i == m->u.glo.ch_pos ? GC(BLACK) : on ? GC(TEXT) : GC(MUTED));
            if ((uint32_t)i == m->u.glo.ch_pos && (uint32_t)i == m->u.glo.ch_cur)
                grv_rect(x + 4, y + 16, 18, 2, GC(BLACK));   /* (ENTRY on the entry playing: a bar under its name) */
        }
    } else if (b == NAV_GLO_DEVICE) {                 /* DEVICE: CPU MODE's two cells, what the chosen one means */
        static const char *const CM[2] = {"POWER", "LOW LAT"};
        grv_text(12, 50, &FONT_XS, "CPU MODE", GC(MUTED));
        grv_cells(68, 46, 78, CM, 2, m->u.glo.cpu ? 1 : 0);
        grv_text(12, 76, &FONT_XS, m->u.glo.cpu ? "THE SOUND LEAVES AT ONCE" : "MORE ROOM FOR FX, 6 MS LATER", GC(TEXT));
        grv_int(t, m->u.glo.xruns, 1);
        grv_kv(12, 94, "XRUN", t, m->u.glo.xruns ? GC(HOT) : GC(TEXT));
        grv_int(t, m->u.glo.steals, 1);
        grv_kv(86, 94, "STEAL", t, GC(TEXT));
        grv_kv(168, 94, "CORES", m->u.glo.cores == 2 ? "2" : "1", GC(TEXT));
        grv_text(12, 114, &FONT_XS, m->u.glo.reason == 3 ? "XRUN: TRY POWER OR FEWER FX"
            : m->u.glo.reason == 2 ? "FX LOAD: BYPASS AN INSERT"
            : m->u.glo.reason ? "OVERLOAD: USE FEWER NOTES" : "CPU MODE APPLIES TO EVERY PROJECT",
            m->u.glo.reason ? GC(HOT) : GC(MUTED));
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
            float mf = grv_log2f((float)m->u.glo.eq[3] / 20.0f);
            grv_rect(12, 116, 216, 2, GC(BEVHI));
            for (i = 0; i <= 216; i += 2) {
                float o = (float)i / 216.0f * 9.8f, lo = o < 2.3f ? 1.0f : o > 4.3f ? 0.0f : (4.3f - o) * 0.5f;
                float hi = o > 8.0f ? 1.0f : o < 6.0f ? 0.0f : (o - 6.0f) * 0.5f, dm = o - mf, md = 1.0f - dm * dm * 0.5f;
                float db = (float)m->u.glo.eq[0] * lo + (float)m->u.glo.eq[2] * hi + (float)m->u.glo.eq[1] * (md > 0.0f ? md : 0.0f);
                int32_t yy = 116 - (int32_t)(db * 1.0f);
                grv_vrun(12 + i, i ? py : yy, yy, GP);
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
                grv_vrun(12 + i, i ? py : yy, yy, GP);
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
    const char *bank = m->u.edit.hats ? "GEN 3 HATS" : GRV_BANKS[PAGE_EDIT][m->bank % NAV_EDIT_BANKS];
    grv_title("EDIT", m->u.edit.pend ? "PREVIEW: SAVE = COMMIT" : bank,
              m->bank - (m->bank >= NAV_EDIT_GEN && m->nbanks < NAV_EDIT_BANKS), m->nbanks,
              nav_page_sections(PAGE_EDIT, m->nbanks < NAV_EDIT_BANKS));
    if (m->u.edit.parts) {
        static const char *const part[GP_COUNT] = {"KICK", "SNARE", "HATS"};
        int32_t s;
        for (k = 0; k < GP_COUNT; k++) {
            int32_t y = 52 + k * 28;
            uint16_t ink = k == m->u.edit.selected ? GP : GC(TEXT);
            grv_text(10, y + 2, &FONT_XS, part[k], ink);
            if (!(m->u.edit.parts >> k & 1u)) {
                grv_text(58, y + 2, &FONT_XS, "NO LANE", GC(MUTED));
                continue;
            }
            for (s = 0; s < m->u.edit.glen; s++) {
                int32_t x = 58 + 10 * s + (s >> 2) * 4;
                if (m->u.edit.row[k] >> s & 1u)
                    grv_rect(x, y, 8, 16, ink);
                else
                    grv_outline(x, y, 8, 16, GC(DIM));
            }
        }
        return;
    }
    if (m->bank >= NAV_EDIT_GEN) {    /* GEN: the whole lane, 16 steps a row, a trig filled (an accent in the text
                                       * colour), a rest outlined */
        for (k = 0; k < m->u.edit.glen; k++) {
            int32_t x = 12 + (k & 15) * 14, y = 50 + (k >> 4) * 20;
            uint32_t b = 1u << (k & 31);
            if (m->u.edit.gt[k >> 5] & b) {
                int32_t h = m->u.edit.hats ? 2 + 2 * (m->u.edit.gvel[k] * 7 >> 7) : 14;
                grv_rect(x, y + 14 - h, 10, h, m->u.edit.ga[k >> 5] & b ? GC(TEXT) : GC(V2));
            } else
                grv_outline(x, y, 10, 14, GC(DIM));
        }
        return;
    }
    grv_int(t, m->u.edit.step + 1, 2);
    grv_text(10, 44, &FONT_M, t, GP);
    if (!m->u.edit.trig) {
        grv_text(44, 52, &FONT_XS, "NO TRIG", GC(DIM));
    } else if (m->u.edit.note <= 127u) {              /* the step's note (K1 on a melodic track) */
        char nt[6];
        params_note_text(m->u.edit.note, nt);
        grv_text(48, 48, &FONT_B, nt, GC(TEXT));
    }
    grv_rect(12, 128, 216, 2, GC(CAP));               /* a steady axis: a step is 48 px */
    for (k = 0; k < 5; k++)
        grv_rect(36 + k * 48 - (k == 4) * 2, 122, 2, 6, GC(CAP));
    {                                                 /* the note's length */
        int32_t w = grv_min(m->u.edit.len * 6, 228 - x0) & ~1;
        grv_rect(x0 & ~1, 76, grv_max(w, 2), 4, m->u.edit.trig ? GC(V3) : GC(DIM));
        if (m->u.edit.slide && m->u.edit.trig) {      /* SLIDE (0.5.6): held on into the next trig, a rising tail */
            int32_t x1 = (x0 + grv_max(w, 2)) & ~1;
            for (k = 0; k < 4 && x1 + k * 8 + 8 <= 228; k++)
                grv_rect(x1 + k * 8, 76 - k * 2, 8, 2, GC(V3));
            grv_text(178, 44, &FONT_XS, "SLIDE", GP);
        }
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

/* the ARP page (LIVE CHORD, STRUM, LIVE ARP, GATE+TAPER): the keyboard with the live chord (or the arp's notes), their names, LATCH's
 * lamp, and the arp's cycle as it plays (a bar a note by pitch, its width GATE's share, the one sounding in glow) */
static void grv_page_arp_live(const scr_main_t *m, const scr_live_t *l)
{
    int16_t mark[8];
    uint32_t nm = 0, k;
    int32_t x = 10, lim = m->u.arp.larp == LA_LATCH ? 150 : 228;
    char t[6];
    const uint8_t *src = l->an ? l->anote : l->chord;
    uint32_t ns = l->an ? l->an : GROOVE_CHORD;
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
        uint32_t len = l->an * (m->u.arp.loct ? m->u.arp.loct : 1u), rnd = LIVE_ARP_RANDOM(m->u.arp.lmode);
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
            uint32_t j = rnd ? first + k : live_arp_place(m->u.arp.lmode, first + k, len, 0xFFu, 0u);
            int32_t nt = l->anote[j % l->an] + 12 * (int32_t)(j / l->an);
            int32_t h = (8 + (hi > lo ? (nt - lo) * 18 / (hi - lo) : 14)) & ~1;   /* (26 px at most: under the
                                                                                    * names' row and LATCH's lamp) */
            grv_rect(12 + (int32_t)k * w + 2, 126 - h, bw, h, first + k == cur ? GC(GLOW) : GC(V2));
        }
    }
}

/* FOLLOW (0.5.5): the keys with the notes the track sounds (as heard: moved) and the leader's chord now marked; whom
 * it follows, how, and the chord's root */
static void grv_page_follow(const scr_main_t *m, const scr_live_t *l)
{
    static const char *const FIT[2] = {"ROOT", "TONES"};
    int16_t mark[8];
    uint32_t nm = 0, k, lo = m->u.arp.lo, f = m->u.arp.fol;
    char t[8];
    for (k = 0; k < 36u && nm < 8u; k++)    /* (each chord tone once, in the keys' first octave up) */
        if (k < 12u && (m->u.arp.lpc >> ((lo + k) % 12u) & 1u))
            mark[nm++] = (int16_t)(lo + k + 12u);
    for (k = 0; k < nm; k++)            /* (the root first: it is drawn in glow) */
        if ((uint32_t)mark[k] % 12u == m->u.arp.lroot % 12u && k) {
            int16_t x = mark[0];
            mark[0] = mark[k], mark[k] = x;
        }
    grv_keys(48, 32, lo, l->notes, f ? mark : 0, f ? nm : 0u);
    if (!f) {
        grv_text(10, 86, &FONT_XS, "FOLLOW OFF", GC(DIM));
        grv_text(10, 100, &FONT_XS, "THE NOTES PLAY AS WRITTEN", GC(MUTED));
        return;
    }
    t[0] = 'T';
    grv_int(t + 1, (int32_t)f, 1);
    grv_kv(10, 86, "FOLLOWS", f == FOL_COND ? "COND" : t, GC(TEXT));
    grv_kv(132, 86, "FIT", FIT[m->u.arp.fit & 1u], GC(TEXT));
    if (m->u.arp.lpc)
        grv_kv(10, 104, "CHORD ROOT", ROOT_NAMES[m->u.arp.lroot % 12u], GC(GLOW));
    else
        grv_text(10, 104, &FONT_XS, "NO CHORD YET: AS WRITTEN", GC(MUTED));
}

static void grv_page_arp(const scr_main_t *m, const scr_live_t *l)
{
    grv_title("ARP", GRV_BANKS[PAGE_ARP][m->bank % NAV_ARP_BANKS], m->bank, m->nbanks, 0x1Fu);
    if (m->u.arp.kit) {
        grv_text(10, 60, &FONT_XS, "CHORDS AND ARPS", GC(DIM));
        grv_text(10, 74, &FONT_XS, "ARE FOR MELODIC TRACKS", GC(DIM));
        return;
    }
    if (m->bank == NAV_ARP_BANKS - 1u) {
        grv_page_follow(m, l);
        return;
    }
    grv_page_arp_live(m, l);
}

/* ---------------------------------------------------------------- overlays --- */
static void grv_page_pick(const nav_pick_t *p)
{
    int32_t i;
    grv_title("PICK", p->title, 0, 0, 0u);
    if (p->hint[0])                   /* a browse: how to confirm (nothing changes before) */
        grv_text(230 - text_w(&FONT_XS, p->hint), 32, &FONT_XS, p->hint, p->warn ? GC(HOT) : GC(GLOW));
    for (i = 0; i < (int32_t)p->n; i++) {
        int32_t y = 46 + i * 14;
        if (p->group[i][0])
            grv_text(12, y, &FONT_XS, p->group[i], GC(MUTED));
        if (i == p->sel) {
            grv_rect(100, y - 2, 130, 14, GP);
            grv_text(106, y, &FONT_XS, p->item[i], GC(BLACK));
        } else {
            grv_text(106, y, &FONT_XS, p->item[i], GC(TEXT));
        }
    }
}

static const uint8_t GRV_BLACK_AT[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};   /* the white key left of each */

/* the title row's right end: when a mute lands (MUTE AT), shown unless NOW; glow while one waits */
/* .. and, the layer latched open (HOME held over 2 s, 0.4.1), the LATCHED badge at the row's end as the punch-in
 * layer's: MUTE AT stands left of it, without its AT where the title (from x0 on the row is free) leaves no room,
 * and gives way where even that does not fit; a title that reaches the badge's place (RESET ALL?) goes without */
static void grv_when(uint32_t tm, int waiting, int32_t x0, int latched)
{
    static const char *const W[3] = {"", "AT NEXT BAR", "AT PATTERN"};
    const char *w = W[tm % 3u];
    int32_t r = 230;
    if (latched && x0 <= 182) {
        grv_rect(182, 31, 48, 14, GC(GLOW));
        grv_text_c(182, 48, 32, &FONT_XS, "LATCHED", GC(BLACK));
        r = 178;
    }
    if (!w[0])
        return;
    if (r - text_w(&FONT_XS, w) < x0)
        w += 3;
    if (r - text_w(&FONT_XS, w) >= x0)
        grv_text(r - text_w(&FONT_XS, w), 32, &FONT_XS, w, waiting ? GC(GLOW) : GC(MUTED));
}

/* a mute page's title text while MUTES is PATTERN (pat: the playing pattern + 1; 0: PROJECT, the text as it is):
 * that pattern's name, as the header writes it, before the text: "A1 MUTE 1-12" (o: 16 bytes; the result) */
static const char *grv_pat_title(char *o, uint32_t pat, const char *text)
{
    uint32_t k = 0, i;
    if (!pat)
        return text;
    project_pattern_name(pat - 1u, o);
    while (o[k])
        k++;
    o[k++] = ' ';
    for (i = 0; text[i] && k < 15u; i++)
        o[k++] = text[i];
    o[k] = 0;
    return o;
}

/* HOME + OCT+: a kit's 11 sounds, mutes on the black keys (lit: playing), solos on the white ones; names under */
static void grv_page_sounds(const scr_main_t *m, const scr_live_t *l)
{
    char t[10], tt[16];
    int32_t i;
    if (m->u.sounds.track >= GROOVE_TRACKS) {
        grv_when(0u, 0, grv_title("SOUNDS", "NO KIT", 0, 0, 0u), m->u.sounds.latched);
        grv_text(12, 60, &FONT_XS, "NO KIT: PICK ONE ON GLO > ENGINE", GC(DIM));
        return;
    }
    grv_copy(t, "TRACK ", sizeof t);
    grv_int(t + 6, m->u.sounds.track + 1, 1);
    if (m->u.sounds.sec) {                            /* a SIZE 22 kit: its section (B: sounds 12-22) */
        for (i = 6; t[i]; i++)
            ;
        t[i] = ' ', t[i + 1] = (char)m->u.sounds.sec, t[i + 2] = 0;
    }
    i = grv_title("SOUNDS", grv_pat_title(tt, m->u.sounds.pat, t), 0, 0, 0u);   /* (MUTES PATTERN: "A1 TRACK 1") */
    grv_when(m->u.sounds.tm, (m->u.sounds.wmute | m->u.sounds.wsolo) != 0u, i, m->u.sounds.latched);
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

/* a key and what it does, as a hint ("OCT+" in the label colour, "SOUNDS" in text); where the next one starts */
static int32_t grv_hint(int32_t x, int32_t y, const char *key, const char *what)
{
    x = grv_text(x, y, &FONT_XS, key, GC(MUTED));
    return grv_text(x + 6, y, &FONT_XS, what, GC(TEXT)) + 10;
}

/* SEL or SAVE held a moment (0.3.13, nav_hint): what the other controls do while it is held, a line each, the
 * control in the label colour and what it does in text, as HOME's row of hints */
static void grv_page_hint(const scr_main_t *m)
{
    static const char *const H[NI_COUNT][2] = {
        {"", ""}, {"PRESETS", "BROWSE KITS"}, {"PRESETS", "PICK ENGINE"}, {"WHITE 1-12", "GO TO TRACK"},
        {"SAVE", "NAME + SAVE KIT"}, {"K1-K4", "CLEAR A LOCK"}, {"LET GO", "SAVE PROJECT"},
        {"LET GO", "SAVE AT STOP"}, {"LET GO", "CANCEL THE SAVE"}, {"OCT+  OCT-", "ROLL / BACK"},
        {"LET GO", "COMMIT PREVIEW"}, {"SELECT", "CHANGE BANK"}, {"GEN", "SAVE TO COMMIT"},
        {"STEP + K", "LOCK A VALUE"}, {"TAP STEP", "TOGGLE TRIG"}, {"TAP GLO", "NEXT SECTION"},
        {"SONG", "TEMPO AND GROOVE"}, {"DEVICE", "CHECK CPU LOAD"}, {"CHORD", "K1 PICKS CHORD"},
        {"LIVE ARP", "K1 ON OR LATCH"}, {"FOLLOW", "K1 PICKS LEADER"}, {"KIT", "PICK A MELODIC TRACK"}};
    static const char *const title[] = {"", "SEL", "SAVE", "EDIT", "GLO", "ARP"};
    uint32_t i;
    grv_title(title[m->u.hint.which], m->u.hint.which <= NAV_HINT_SAVE ? "HELD +" : "TIPS", 0, 0, 0u);
    for (i = 0; i < NAV_HINTS && m->u.hint.ids[i] && m->u.hint.ids[i] < NI_COUNT; i++) {
        grv_text(10, 50 + (int32_t)i * 18, &FONT_XS, H[m->u.hint.ids[i]][0], GC(MUTED));
        grv_text(84, 50 + (int32_t)i * 18, &FONT_XS, H[m->u.hint.ids[i]][1], GC(TEXT));
    }
}

/* HOME held (0.3.11: every key of the layer is on it). The black keys' functions as boxes over the keys and by name
 * under them (1 TAP .. 10 QUANT, 11 RESET: RESET ALL, glowing while its question stands); white 1-12 the tracks'
 * mutes (the SOLO page: solos), 13-16 the pattern's bank A B C D (the one in use filled); a row of where OCT-, OCT+
 * and SAVE lead */
static void grv_page_home(const scr_main_t *m, const scr_live_t *l)
{
    static const char *const FN[11] = {"TAP", "COPY", "CP PAT", "PASTE", "UNDO", "DOUBLE", "CLEAR", "FILL",
                                       "CLR PAT", "QUANT", "RESET"};
    char t[4], tt[16];
    int32_t i, x, x0;
    int sp = m->u.home.solo_page != 0u;               /* the SOLO page (HOME + OCT-): the white keys solo */
    /* (MUTES PATTERN: "A1 MUTE 1-12", the pattern whose own they are; never the solos: the project's) */
    x0 = grv_title("HOME", m->u.home.ask ? "RESET ALL? BLK 11 = YES" : sp ? "SOLO 1-12"
                                                                    : grv_pat_title(tt, m->u.home.pat, "MUTE 1-12"),
              0, 0, 0u);
    for (i = 0; i < 11; i++) {                        /* the black keys: the functions */
        int lit = (i == HK_FILL && m->u.home.fill) || (i == HK_RESET && m->u.home.ask);
        x = 8 + GRV_BLACK_AT[i] * 14 + 7;            /* (12 wide: two digits fit) */
        grv_int(t, i + 1, 1);
        if (lit)
            grv_rect(x, 46, 12, 12, GC(GLOW));
        else
            grv_outline(x, 46, 12, 12, GC(CAP));
        grv_text_c(x, 12, 46, &FONT_XS, t, lit ? GC(BLACK) : GC(TEXT));
    }
    grv_when(m->u.home.ask ? 0u : m->u.home.tm, (m->u.home.wmute | m->u.home.wsolo) != 0u, x0, m->u.home.latched);
    for (i = 0; i < 16; i++) {                        /* the white keys: 1-12 the tracks' mutes (or solos) */
        int32_t tr = i;
        int on = sp ? (m->u.home.solo >> tr & 1u) : !(m->u.home.mute >> tr & 1u);
        x = 8 + i * 14;
        if (i >= (int32_t)GROOVE_TRACKS) {           /* 13-16: the pattern's bank */
            t[0] = (char)('A' + i - (int32_t)GROOVE_TRACKS), t[1] = 0;
            if (i - (int32_t)GROOVE_TRACKS == m->u.home.bank) {
                grv_rect(x, 60, 12, 16, GC(TEXT));
                grv_text_c(x, 12, 62, &FONT_XS, t, GC(BLACK));
            } else {
                grv_outline(x, 60, 12, 16, GC(CAP));
                grv_text_c(x, 12, 62, &FONT_XS, t, GC(TEXT));
            }
            continue;
        }
        grv_int(t, tr + 1, 1);
        if ((sp ? m->u.home.wsolo : m->u.home.wmute) >> tr & 1u) {   /* waiting for its boundary */
            grv_outline(x, 60, 12, 16, GC(GLOW));
            grv_text_c(x, 12, 62, &FONT_XS, t, GC(GLOW));
        } else if (on) {
            grv_rect(x, 60, 12, 16, sp ? GC(LAMPON) : GC(V2));
            grv_text_c(x, 12, 62, &FONT_XS, t, GC(BLACK));
        } else {
            grv_outline(x, 60, 12, 16, GC(CAP));
            grv_text_c(x, 12, 62, &FONT_XS, t, GC(DIM));
        }
        if (l->hits >> tr & 1u)                       /* the track sounding now */
            grv_rect(x, 78, 12, 4, GC(GLOW));
    }
    for (i = 0; i < 11; i++) {                        /* the names, 4 a row, 12 px apart */
        int lit = (i == HK_FILL && m->u.home.fill) || (i == HK_RESET && m->u.home.ask);
        x = 8 + (i & 3) * 56;
        grv_int(t, i + 1, 1);
        x = grv_text(x, 84 + (i >> 2) * 12, &FONT_XS, t, GC(MUTED));   /* ("9 CLR PAT": 4 px to "10 QUANT") */
        grv_text(x + 4, 84 + (i >> 2) * 12, &FONT_XS, FN[i], lit ? GC(GLOW) : GC(TEXT));
    }
    x = 8;                                            /* where the layer's other keys lead */
    if (!sp)
        x = grv_hint(x, 120, "OCT-", "SOLO");
    x = grv_hint(x, 120, "OCT+", sp ? "MUTES" : "SOUNDS");
    grv_hint(x, 120, "SAVE", "PROJECTS");
}

/* the count-in: the beats left as a big digit (a 3 x 5 cell font, 12 px cells), the bar's beats under it */
static void grv_page_count(const scr_main_t *m)
{
    static const uint16_t DIG[10] = {0x7B6F, 0x749A, 0x73E7, 0x79E7, 0x49ED, 0x79CF, 0x7BCF, 0x4927, 0x7BEF,
                                     0x79EF};   /* rows */
    uint32_t left = m->u.count.left < 100u ? m->u.count.left : 99u, nb = m->u.count.beats, k, g;
    uint32_t bar = m->u.count.bar ? m->u.count.bar : 4u;
    int32_t r, c, pitch = nb <= 14u ? 16 : (int32_t)(224u / nb) & ~1, bw = pitch > 4 ? pitch - 4 : 2;
    grv_title("COUNT-IN", "REC FROM STEP 1", 0, 0, 0u);
    for (g = 0; g < (left >= 10u ? 2u : 1u); g++) {   /* (a bar of more than 9 beats: two digits) */
        uint32_t bits = left >= 10u ? DIG[g ? left % 10u : left / 10u] : left ? DIG[left] : 0u;
        int32_t x0 = left >= 10u ? 78 + (int32_t)g * 48 : 102;
        for (r = 0; r < 5; r++)
            for (c = 0; c < 3; c++)
                if (bits >> (r * 3 + c) & 1u)
                    grv_rect(x0 + c * 12, 44 + r * 12, 12, 12, GP);
    }
    for (k = 0; k < nb && k < 32u; k++) {   /* the beats: the ones left lit, a bar's first taller */
        int32_t x = 120 - (int32_t)nb * pitch / 2 + (int32_t)k * pitch;
        int32_t h = (nb - k) % bar == 0u ? 12 : 8;
        if (nb - k <= m->u.count.left)
            grv_rect(x, 132 - h, bw, h, GC(V2));
        else
            grv_outline(x, 132 - h, bw, h, GC(CAP));
    }
}

/* the step-FX lane editor (FX layer + SEQ): the punch-in's steps on this page (its own filled, another one's
 * checkered, held ones white, the playhead outlined), the knobs' hint */
static void grv_page_lane(const scr_main_t *m)
{
    char t[4];
    int32_t i, x;
    x = grv_chip("STEP FX");
    grv_text(x, 32, &FONT_XS, GRV_FXP[m->u.punch.cur % FXP_COUNT], GP);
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

/* the punch-in layer (FX held, or latched; 0.3.11): the target in large type (ALGORITHM turns it), the page's 16
 * punch-ins by key and name (sounding: glow; the one K1-K4 edit: underlined), and what the layer's other controls
 * do: black 7, SEQ, OCT- / OCT+, and FX while it is latched */
static void grv_page_punch(const scr_main_t *m, const scr_live_t *l)
{
    static const char ALG[] = "ALGORITHM = TARGET";
    char t[4];
    int32_t i, x, pg = m->u.punch.page ? (int32_t)FXP_PAGE : 0;
    if (m->u.punch.edit) {
        grv_page_lane(m);
        return;
    }
    x = grv_chip("PUNCH-IN");
    grv_text(x - 2, 32, &FONT_XS, m->u.punch.page ? "PAGE 2" : "PAGE 1", GC(TEXT));
    if (m->u.punch.latched) {         /* the layer stays open with FX up (a tap of FX closes it) */
        grv_rect(146, 31, 48, 14, GC(GLOW));
        grv_text_c(146, 48, 32, &FONT_XS, "LATCHED", GC(BLACK));
    }
    grv_rect(196, 31, 34, 14, GC(BLACK));             /* REC while playing: written to the step-FX lane */
    grv_text(201, 32, &FONT_XS, "REC", m->u.punch.writing ? GC(LAMPON) : GC(LAMPOFF));
    grv_text(10, 48, &FONT_XS, "TARGET", GC(MUTED));
    grv_text(52, 46, &FONT_B, m->u.punch.target, GP);
    grv_text(230 - text_w(&FONT_XS, ALG), 48, &FONT_XS, ALG, GC(MUTED));
    for (i = 0; i < 16; i++) {
        /* (four columns of 56, 58, 56 and 54 px: a key's number right-aligned in 12, 2 px, a name of 7 letters at
         * most; the second is the widest for REVERSE left of 11, the last holds 6 letters) */
        static const uint8_t COL[4] = {8, 64, 122, 178};
        int32_t lx = COL[i & 3], y = 62 + (i >> 2) * 12, w = text_w(&FONT_XS, GRV_FXP[pg + i]);
        grv_int(t, i + 1, 1);         /* (the key's place: its page is in the title) */
        grv_text(lx + 12 - text_w(&FONT_XS, t), y, &FONT_XS, t, GC(MUTED));
        grv_text(lx + 14, y, &FONT_XS, GRV_FXP[pg + i], l->hits >> i & 1u ? GC(GLOW) : GC(TEXT));
        if (i == m->u.punch.sel)      /* the one K1-K4 edit */
            grv_rect(lx + 14, y + 10, w - 2, 2, GC(TEXT));
    }
    x = grv_hint(8, 110, "BLK 7", "CLEAR STEP FX");
    grv_hint(x, 110, "SEQ", "STEPS");
    x = grv_hint(8, 122, m->u.punch.page ? "OCT-" : "OCT+", m->u.punch.page ? "PAGE 1" : "PAGE 2");
    if (m->u.punch.latched)
        grv_hint(x, 122, "FX", "CLOSE");
    else
        grv_hint(x, 122, "HOLD FX", "LATCH");
}

static void grv_page_project(const scr_main_t *m)
{
    char t[4];
    int32_t i;
    static const char *const DO[4] = {"LOAD", "SAVE", "NEW", "CLEAR"};
    int lose = m->u.prj.ask && m->u.prj.action != 3u; /* LOAD or NEW asked: there is unsaved work */
    if (m->u.prj.ask) {               /* asked once: "CLEAR 03? SAVE = YES", "LOAD 02? SAVE = YES" (the title's own
                                       * colours) */
        char q[24];
        uint32_t k = 0, c;
        for (c = 0; DO[m->u.prj.action & 3u][c]; c++)
            q[k++] = DO[m->u.prj.action & 3u][c];
        q[k++] = ' ';
        q[k++] = (char)('0' + (m->u.prj.slot + 1u) / 10u), q[k++] = (char)('0' + (m->u.prj.slot + 1u) % 10u);
        grv_copy(q + k, "? SAVE = YES", sizeof q - k);
        grv_title("PROJECT", q, 0, 0, 0u);
    } else {
        grv_title("PROJECT", "TAP SAVE TO RUN", 0, 0, 0u);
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
    if (m->u.prj.saved.bpm) {
        const projfile_info_t *p = &m->u.prj.saved;
        char buf[8];
        grv_text(10, 90, &FONT_XS, p->name[0] ? p->name : "UNTITLED", GC(TEXT));
        grv_int(buf, p->bpm, 1);
        grv_kv(78, 90, "BPM", buf, GC(TEXT));
        project_pattern_name(p->pat, buf);
        grv_kv(154, 90, "PLAY", buf, GC(TEXT));
        grv_int(buf, p->count, 1);
        grv_kv(10, 104, "PATTERNS", buf, GC(TEXT));
        grv_int(buf, p->free, 1);
        grv_kv(106, 104, "FREE BYTES", buf, GC(TEXT));
    } else
        grv_text(10, 94, &FONT_XS, m->u.prj.used >> m->u.prj.slot & 1u ? "CHECK BACKUP BEFORE REPLACING" :
                 "EMPTY SLOT", GC(MUTED));
    if (lose)
        grv_text(10, 122, &FONT_XS, m->u.prj.action == PA_SAVE ? "REPLACE THIS SAVED PROJECT?" :
                 "UNSAVED CHANGES WILL BE LOST", GC(HOT));
    else if (m->u.prj.action == PA_SAVE) {
        grv_kv(10, 122, "NAME", m->u.prj.draft, GP);
        grv_rect(40 + m->u.prj.pos * 6, 134, 6, 2, GP);
        grv_text(114, 122, &FONT_XS, "K3 MOVE  K4 LETTER", GC(MUTED));
    } else
        grv_text(10, 122, &FONT_XS, "BACKUP AND EXPORT: ON A COMPUTER", GC(MUTED));
}

static void grv_page_name(const scr_main_t *m)
{
    char t[4];
    int32_t i;
    grv_title("NAME", "TAP SAVE TO STORE", 0, 0, 0u);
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

/* the live rectangle of each kind (w 0: none): what grv_live_push pushes when it has no finer way */
static void grv_live_rect(const scr_main_t *m, int32_t *r)
{
    r[0] = 8, r[2] = 224, r[1] = r[3] = 0;
    switch (m->kind) {
    case GRV_MK_SOUND: r[1] = 116, r[3] = 14; break;
    case GRV_MK_ARP: r[1] = 48, r[3] = m->u.arp.kit ? 32 : 82; break;   /* the keys, the names and the cycle */
    case GRV_MK_ENV: r[1] = 44, r[3] = m->bank >= 2u ? 88 : 0; break;
    case GRV_MK_LFO: r[1] = 58, r[3] = 74; break;
    case GRV_MK_HOME: r[1] = 78, r[3] = 4; break;
    case GRV_MK_SOUNDS: r[1] = 94, r[3] = 4; break;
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
                                    "CPU HIGH", "LOW BATTERY", "UNSAVED", "RESET ALL?"};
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
    grv_scr.pc = grv_pc(m);
    grv_body(0, 24, 240, 120, 0);
    grv_box(4, 28, 232, 106);
    switch (m->kind) {
    case GRV_MK_SOUND: grv_page_sound(m, l); break;
    case GRV_MK_KIT: grv_page_kit(m, l); break;
    case GRV_MK_ENV: grv_page_env(m, l); break;
    case GRV_MK_LFO: grv_page_lfo(m, l); break;
    case GRV_MK_FX: grv_page_fx(m); break;
    case GRV_MK_GLO: grv_page_glo(m); break;
    case GRV_MK_EDIT: grv_page_edit(m); break;
    case GRV_MK_ARP: grv_page_arp(m, l); break;
    case GRV_MK_PICK: grv_page_pick(&m->u.pick); break;
    case GRV_MK_HOME: grv_page_home(m, l); break;
    case GRV_MK_HINT: grv_page_hint(m); break;
    case GRV_MK_PUNCH: grv_page_punch(m, l); break;
    case GRV_MK_PROJECT: grv_page_project(m); break;
    case GRV_MK_COUNT: grv_page_count(m); break;
    case GRV_MK_SOUNDS: grv_page_sounds(m, l); break;
    case GRV_MK_MIX: grv_page_mix(m, &v->met); break;
    default: grv_page_name(m); break;
    }
    if (v->toast.msg[0][0] && grv_hit(7, 31, 226, 38))
        grv_toast(&v->toast);
}

/* A picture's tiles (8 across, 9 down: 28 x 10 px, the last row 6) in the canvas, which holds the region x, y, w, h
 * of the screen: each tile the region holds whole is hashed (FNV-1a over its pixels, folded to 16 bits) and the hash
 * kept as what the panel shows there; a tile it holds only part of is forgotten (its hash turned over: the next
 * picture push sends it). dirty (or 0): a byte a tile, set where the hash changed; returns how many did. The rows
 * start at 44, 64 and 104 with a page change's strips, so a wipe leaves every tile known */
#define GRV_PIC_TILES 72u
static uint16_t grv_pic_hash[GRV_PIC_TILES] PLAT_SPARE;   /* (plat.h: the spare room outside the SRAM budget; every
                                                           * push of a picture page's main box writes them before
                                                           * a picture push reads them) */
static uint32_t grv_pic_tiles(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t *dirty)
{
    uint32_t t, n = 0;
    for (t = 0; t < GRV_PIC_TILES; t++) {
        int32_t tx = 8 + (int32_t)(t & 7u) * 28, ty = 44 + (int32_t)(t >> 3) * 10, th = t >= 64u ? 6 : 10, i, j;
        if (dirty)
            dirty[t] = 0;
        if (tx >= x && tx + 28 <= x + w && ty >= y && ty + th <= y + h) {
            uint32_t hs = 2166136261u;
            for (j = 0; j < th; j++) {
                const uint16_t *p = cv_px + (uint32_t)(ty - y + j) * cv_w + (uint32_t)(tx - x);
                for (i = 0; i < 28; i++)
                    hs = (hs ^ p[i]) * 16777619u;
            }
            hs = (hs ^ hs >> 16) & 0xFFFFu;
            if (dirty && hs != grv_pic_hash[t])
                dirty[t] = 1, n++;
            grv_pic_hash[t] = (uint16_t)hs;
        } else if (tx < x + w && tx + 28 > x && ty < y + h && ty + th > y) {
            grv_pic_hash[t] = (uint16_t)~grv_pic_hash[t];
        }
    }
    return n;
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
    if (y < 130 && y + h > 44 && grv_pic(&v->main))
        grv_pic_tiles(x, y, w, h, 0);   /* (what this push leaves of a picture on the panel) */
    grv_end();
}

/* A picture page's picture alone (its values or what it moves with changed): all of it into the canvas, then only
 * the tiles whose pixels differ from the ones on the panel are sent, neighbours in a row as one transfer. A run of
 * tiles is not one stretch of the canvas, so it is copied into the canvas's rows under the picture first (each run
 * its own place: a transfer reads its pixels after lcd_blit returns); more tiles than fit there (34, nearly half
 * the picture): the whole picture in one transfer */
static void grv_pic_push(const screen_view_t *v)
{
    uint8_t dirty[GRV_PIC_TILES + 1u];
    uint32_t t, n, sent = 224u * 86u;
    uint16_t *spare = cv_px + 224u * 86u;
    grv_begin(8, 44, 224, 86);
    grv_main(v);
    cv_oy = 0;
    n = grv_pic_tiles(8, 44, 224, 86, dirty);
    dirty[GRV_PIC_TILES] = 0;
    if (n > 34u) {
        cv_blit(8, 44);
    } else {
        for (sent = 0, t = 0; t < GRV_PIC_TILES; t++) {
            uint32_t c0 = t & 7u, len = 0, th = t >= 64u ? 6u : 10u, i, j;
            while (c0 + len < 8u && dirty[t + len])
                len++;
            if (!len)
                continue;
            for (j = 0; j < th; j++)
                for (i = 0; i < len * 28u; i++)
                    spare[sent + j * len * 28u + i] = cv_px[((t >> 3) * 10u + j) * 224u + c0 * 28u + i];
            lcd_blit(8u + c0 * 28u, 44u + (t >> 3) * 10u, len * 28u, th, spare + sent);
            sent += len * 28u * th;
            t += len - 1u;
        }
    }
    grv_scr.pushed += sent;
#ifdef PLAT_HOST
    grv_px[GRV_PX_LIVE] += sent;
#endif
}

/* a live dot moved from a to b (6 x 6 px corners; 0: none): what it left and took, one push when they are close */
static void grv_dot_move(const screen_view_t *v, const int32_t *a, const int32_t *b)
{
    if (a && b && a[0] - b[0] <= 10 && b[0] - a[0] <= 10 && a[1] - b[1] <= 10 && b[1] - a[1] <= 10) {
        int32_t x = grv_min(a[0], b[0]), y = grv_min(a[1], b[1]);
        if (a[0] != b[0] || a[1] != b[1])
            grv_region(v, x, y, grv_max(a[0], b[0]) + 6 - x, grv_max(a[1], b[1]) + 6 - y);
        return;
    }
    if (a)
        grv_region(v, a[0], a[1], 6, 6);
    if (b)
        grv_region(v, b[0], b[1], 6, 6);
}

/* the keys of a keyboard (grv_keys) whose sounding turned, each pushed alone */
static void grv_keys_move(const screen_view_t *v, int32_t y, int32_t h, uint32_t lo, const uint32_t *a,
                          const uint32_t *b)
{
    uint32_t s;
    for (s = 0; s < 36u; s++) {
        uint32_t n = lo + s;
        if ((a[n >> 5 & 3u] ^ b[n >> 5 & 3u]) >> (n & 31u) & 1u)
            grv_region(v, grv_key_x(lo, s), y, 10, h);
    }
}

/* What moved with the sound since the view shown (s; the same page and values: only scr_live_t differs), as the
 * pixels that changed and no more (0.2.16; until then each page pushed its whole live rectangle, up to 224 x 88 px
 * 25 times a second: half a second of SPI a second on the envelopes). Pages without a case push their rectangle. */
static void grv_live_push(const screen_view_t *v, const screen_view_t *s)
{
    const scr_main_t *m = &v->main;
    const scr_live_t *a = &s->live, *b = &v->live;
    int32_t r[4], p[2], q[2], k;
    switch (m->kind) {
    case GRV_MK_SOUND:                /* the keys */
        grv_keys_move(v, 118, 12, m->u.snd.lo, a->notes, b->notes);
        return;
    case GRV_MK_ENV:                  /* the two envelopes' stage dots */
        if (m->bank >= NAV_ENV_PITCH) {   /* (PITCH ENV: its one dot) */
            grv_penv_dot(m, a->t[0], p);
            grv_penv_dot(m, b->t[0], q);
            grv_dot_move(v, a->stage[0] ? p : 0, b->stage[0] ? q : 0);
            return;
        }
        for (k = 0; k < 2 && m->bank >= 2u; k++) {
            const int16_t *e = k ? m->u.env.ae : m->u.env.fe;
            int o = grv_env_dot(10, 44 + k * 44, 42, e, a->stage[k], a->t[k], a->lvl[k], p);
            int n = grv_env_dot(10, 44 + k * 44, 42, e, b->stage[k], b->t[k], b->lvl[k], q);
            grv_dot_move(v, o ? p : 0, n ? q : 0);
        }
        return;
    case GRV_MK_LFO:                  /* a random shape's columns written since, the dot */
        for (k = 0; k < 54 && m->u.lfo.random; k++)
            if (a->u.scope[k] != b->u.scope[k])
                grv_region(v, 12 + k * 4, 60, 4, 70);
        grv_lfo_dot(m, a, p);
        grv_lfo_dot(m, b, q);
        grv_dot_move(v, p, q);
        return;
    case GRV_MK_ARP:
        if (m->u.arp.kit)             /* (a kit's page: nothing of it moves) */
            return;
        if (a->an == b->an && !grv_differ(a->anote, b->anote, sizeof a->anote + sizeof a->chord)) {
            /* the same notes held: the keys whose sounding turned, LATCH's lamp, the cycle when it moved on */
            grv_keys_move(v, 48, 32, m->u.arp.lo, a->notes, b->notes);
            if (a->alatch != b->alatch)
                grv_region(v, 216, 84, 14, 14);
            if (a->acur != b->acur || a->alast != b->alast) {
                /* the bar that sounded and the one sounding (grv_page_arp_live's places), or the strip when the
                 * cycle's window of 16 moved on */
                uint32_t len = b->an * (m->u.arp.loct ? m->u.arp.loct : 1u), rnd = LIVE_ARP_RANDOM(m->u.arp.lmode);
                uint32_t cyc = rnd ? len : live_arp_cycle(m->u.arp.lmode, len), n = cyc < 16u ? cyc : 16u;
                uint32_t c0 = rnd ? a->alast : a->acur, c1 = rnd ? b->alast : b->acur;
                if (!n || c0 / n != c1 / n) {
                    grv_region(v, 12, 100, 216, 28);
                } else {
                    int32_t w = (216 / (int32_t)n) & ~1;
                    grv_region(v, 12 + (int32_t)(c0 % n) * w, 100, w, 28);
                    grv_region(v, 12 + (int32_t)(c1 % n) * w, 100, w, 28);
                }
            }
            return;
        }
        break;
    default:
        break;
    }
    grv_live_rect(m, r);
    if (r[2] > 0 && r[3] > 0)
        grv_region(v, r[0], r[1], r[2], r[3]);
}

/* a meter column's rows lo..hi (2 px each, from its foot), pushed alone (its place: grv_page_mix's) */
static void grv_met_span(const scr_met_t *m, uint32_t i, int32_t lo, int32_t hi)
{
    int32_t x = 24 + (int32_t)i * 18;
    if (hi <= lo)
        return;
    grv_begin(x, 118 - hi * 2, 4, (hi - lo) * 2);
    grv_meter(x, 4, m->bar[i], m->pk[i]);
    grv_end();
}

/* a meter moved from a to b: the rows the bar's end crossed, the rows the tick left and took (one push when they are
 * near each other, else two) */
static void grv_met_move(const scr_met_t *a, const scr_met_t *b, uint32_t i)
{
    int32_t lo = grv_min(a->bar[i], b->bar[i]), hi = grv_max(a->bar[i], b->bar[i]);
    if (a->pk[i] != b->pk[i]) {
        int32_t p0 = a->pk[i] & 127, p1 = b->pk[i] & 127, tl, th;
        p0 = p0 ? p0 : p1, p1 = p1 ? p1 : p0;       /* (no tick: no rows of its own) */
        tl = grv_max(grv_min(p0, p1) - 1, 0), th = grv_max(p0, p1);
        if (hi <= lo)
            lo = tl, hi = th;
        else if (tl <= hi + 4 && th + 4 >= lo)
            lo = grv_min(lo, tl), hi = grv_max(hi, th);
        else
            grv_met_span(b, i, tl, th);
    }
    grv_met_span(b, i, lo, hi);
}

#ifdef PLAT_HOST
/* The host's check of an envelope's live dot (expect envdotK: 0 FILTER, 1 AMP, 2 PITCH; a KIT's SEL page: 3 the
 * selected sound's level, 4 its pitch), on the panel's own pixels:
 * -1 no dot; 0 the dot's middle (2 x 2 px) is on lit pixels of the curve as drawn without it; 1 within 1 px of
 * them; 8 the panel has no dot where it should be; 9 the dot is off the line */
static int grv_envdot_check(int k)
{
    static screen_view_t c;
    const screen_view_t *v = &grv_scr.shown;
    const scr_main_t *m = &v->main;
    int32_t p[2], i, j;
    uint16_t line, px;
    int best = 9;
    if (m->kind == GRV_MK_KIT) {
        if (k < 3 || k > 4 || !pic_kit_dot(m, &v->live.u.pic, k - 3, p))
            return -1;
        line = k == 3 ? GP : GC(V3);
    } else if (m->kind == GRV_MK_LFO) {
        if (k != 5)
            return -1;
        grv_lfo_dot(m, &v->live, p);
        line = GP;
    } else if (m->kind != GRV_MK_ENV || m->bank < 2u || k > 2) {
        return -1;
    } else if (m->bank >= NAV_ENV_PITCH) {
        if (k != 2 || !v->live.stage[0])
            return -1;
        grv_penv_dot(m, v->live.t[0], p);
        line = GP;
    } else {
        if (k < 0 || k > 1 || !grv_env_dot(10, 44 + k * 44, 42, k ? m->u.env.ae : m->u.env.fe, v->live.stage[k],
                                           v->live.t[k], v->live.lvl[k], p))
            return -1;
        line = (k ? m->bank >= 4u : m->bank < 4u) ? GP : GC(DIM);
    }
    px = fb[(p[1] + 2) * 240 + p[0] + 2];
    if ((uint16_t)(px >> 8 | px << 8) != GC(GLOW))
        return 8;
    c = *v;
    c.live.stage[0] = c.live.stage[1] = 0;
    if (k == 5)                                        /* (an LFO's is always there: half a cycle away) */
        c.live.ph = (uint8_t)(c.live.ph + 128u), c.live.out = 0;
    else if (k > 2)                                    /* (a kit's: neither dot) */
        c.live.u.pic.x = c.live.u.pic.y = c.live.u.pic.rsv = 0xFF;
    grv_region(&c, p[0] - 2, p[1] - 2, 10, 10);       /* the picture there without its dots .. */
    for (j = 1; j < 5; j++)
        for (i = 1; i < 5; i++) {
            px = fb[(p[1] + j) * 240 + p[0] + i];
            px = (uint16_t)(px >> 8 | px << 8);
            /* (a handle sits on the line; PITCH: the note's rule is the line where the envelope has landed) */
            /* (a kit's level under its pitch's line where the two cross: lit all the same) */
            if (px == line || px == GC(TEXT) || (k == 2 && j >= 2 && j <= 3 && px == GC(BEVHI))
                || (k == 3 && px == GC(V3))) {
                int d = i >= 2 && i <= 3 && j >= 2 && j <= 3 ? 0 : 1;
                best = d < best ? d : best;
            }
        }
    grv_region(v, p[0] - 2, p[1] - 2, 10, 10);        /* .. and as it was */
    return best;
}
#endif

/* draw what changed (force: everything); now: ms, for the paces */
static void screen_draw(const screen_view_t *v, int force, uint32_t now)
{
    screen_view_t *s = &grv_scr.shown;
    uint32_t pace = grv_scr.settle ? 0u : GRV_ANIM_MS << grv_scr.lvl, i;
    int main = force || grv_differ(&v->main, &s->main, sizeof v->main);
    int page = v->main.kind != s->main.kind || v->main.page != s->main.page;
    int toast = grv_differ(&v->toast, &s->toast, sizeof v->toast);
    int live = grv_differ(&v->live, &s->live, sizeof v->live);
    uint32_t pic = force ? 0u : grv_pic(&v->main);
    int frame = pic && (v->main.kind != s->main.kind || grv_differ(&v->main, &s->main, pic));   /* its frame changed */
    grv_scr.pushed = 0;
    if (force || grv_differ(&v->head, &s->head, sizeof v->head)) {
        GRV_CAT(HEAD);
        grv_region(v, 0, 0, 240, 24);
        s->head = v->head;
    }
    GRV_CAT(MAIN);
    if (grv_scr.wipe && (force || grv_scr.settle)) {  /* no waiting for a wipe's other strips: its rows at once */
        if (!main)
            grv_region(s, 0, 24 + 40 * grv_scr.wipe, 240, 120 - 40 * grv_scr.wipe);
        grv_scr.wipe = 0;
    }
    if (grv_scr.wipe && !(main && page)) {
        /* a page change under way: its next strip when it is due, from the view it began with (what changed since
         * waits for its end, at most 80 ms; another page change starts over, below) */
        if (now - grv_scr.wipe_at >= GRV_WIPE_MS) {
            grv_region(s, 0, 24 + 40 * grv_scr.wipe, 240, 40);
            grv_scr.wipe = (uint8_t)(grv_scr.wipe < 2u ? grv_scr.wipe + 1u : 0u);
            grv_scr.wipe_at = now;
        }
    } else if (pic && !frame) {
        /* a picture page whose frame holds (the same title, bank and overlay state: only the picture's values or
         * what it moves with differ): the picture alone, at its own pace (a knob's turn at once) */
        if (toast) {
            grv_region(v, 0, 30, 240, 40);
            s->toast = v->toast;
        }
        if (main || (live && (grv_scr.settle || now - grv_scr.live_at >= GRV_PIC_MS << grv_scr.lvl))) {
            GRV_CAT(LIVE);
            grv_pic_push(v);
            s->main = v->main, s->live = v->live;
            grv_scr.live_at = now;
        }
    } else if (main) {
        /* a page change (another page, an overlay opened or closed): the first of three strips, the others to
         * follow; anything else, or no time for motion: the whole box in one push */
        int cut = force || !page || grv_scr.settle || grv_scr.lvl >= 2u;
        s->main = v->main, s->live = v->live, s->toast = v->toast, s->met = v->met;
        grv_region(v, 0, 24, 240, cut ? 120 : 40);
        grv_scr.wipe = (uint8_t)!cut;
        grv_scr.live_at = grv_scr.wipe_at = grv_scr.met_at = now;
    } else {
        if (toast) {
            grv_region(v, 0, 30, 240, 40);
            s->toast = v->toast;
        }
        if (live && (grv_scr.settle || now - grv_scr.live_at >= GRV_LIVE_MS << grv_scr.lvl)) {   /* (else it
                                                                         * waits: the change is still there) */
            GRV_CAT(LIVE);
            grv_live_push(v, s);
            grv_put(&s->live, &v->live, sizeof v->live);
            grv_scr.live_at = now;
        }
        if (grv_differ(&v->met, &s->met, sizeof v->met) && now - grv_scr.met_at >= pace) {
            GRV_CAT(MET);
            for (i = 0; i < GROOVE_TRACKS; i++)
                grv_met_move(&s->met, &v->met, i);
            s->met = v->met;
            grv_scr.met_at = now;
        }
    }
    if (force || grv_differ(&v->steps, &s->steps, sizeof v->steps)) {
        int32_t was = s->steps.step;
        s->steps.step = v->steps.step;
        if (!force && !grv_differ(&v->steps, &s->steps, sizeof v->steps)) {
            GRV_CAT(CELL);                            /* only the playhead moved on: the step it left, the one it took */
            if (was >= 0)
                grv_region(v, 8 + was * 14, 164, 12, 18);
            if (v->steps.step >= 0)
                grv_region(v, 8 + v->steps.step * 14, 164, 12, 18);
        } else {
            GRV_CAT(STEPS);
            grv_region(v, 0, 144, 240, 48);
            s->steps = v->steps;
        }
    }
    if (force || grv_differ(&v->knobs, &s->knobs, sizeof v->knobs)) {
        GRV_CAT(KNOBS);
        grv_region(v, 0, 192, 240, 48);
        s->knobs = v->knobs;
    }
}
