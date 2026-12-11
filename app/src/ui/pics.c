/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The SOUND page's pictures (0.2.17, docs/DESIGN.md § UI; the owner's mockups in docs/mockups/screens/lcd-sounds.js):
 * the instrument the track plays, drawn from its knobs' values and from the notes sounding now. Part of screen.c
 * (it includes this file after its primitives). A picture fills the main box's rows 44..129 (224 x 86 px: grv_rect
 * keeps to them while grv_scr.clip is set) from rectangles, 2 px rows of ellipses and convex polygons, and the blur
 * a sounding string fills: no bitmaps. What it shows:
 *
 *   the knobs' values   scr_main_t.u.snd.x.p: the engine's parameters as the knob strip has them (app.c grv_pval)
 *   the sound           scr_pic_t (scr_live_t.u.pic): the track's newest voices, each with its note, whether its
 *                       key is down and its level now (0..15 over 36 dB, read from the voice's own output by app.c
 *                       grv_view_pic), and a few bytes a picture reads its own way (the bow's place ..)
 *
 * Nothing here moves by itself: a picture is a function of those two, so the screen redraws it only when one of them
 * changed (screen.c grv_pic_push: the whole picture into the canvas, then only its 4-row bands whose pixels differ
 * from the ones last sent go to the panel).
 *
 * A new engine's picture: a function here, its line in PIC_FN, a shot in tests/host/ui_pages.txt and a pair in
 * tests/host/ui_motion.txt. Shared: pic_band (a string), pic_ell, pic_poly, pic_shapes / pic_body (shape lists; a
 * body is a rim around a darker face so both it and its strings read), pic_fret, pic_pluck (a hand), pic_singer. */

#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "engines/horn.h"
#include "engines/acid.h"

#define PIC_VOICES 6u
#define PIC_HELD 0x80u                /* scr_pic_t.lvl: the voice's key is down */
#define PIC_LVL(l, k) ((int32_t)((l)->lvl[k] & 15u))

#define PS(v) (((v) + 1) & ~1)        /* onto the 2 px grid (the nearest even; an odd one up) */

static void pic_ell(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c)
{
    int32_t y;
    ry = grv_max(2, ry & ~1);
    for (y = -ry; y < ry; y += 2) {
        float yy = (float)(y + 1) / (float)ry;
        int32_t hw = PS((int32_t)((float)rx * grv_sqrtf(1.0f - yy * yy)));
        grv_rect(cx - hw, cy + y, hw * 2, 2, c);
    }
}

/* a filled convex polygon in 2 px rows; p: its n corners, x then y */
static void pic_poly(const int16_t *p, uint32_t n, uint16_t c)
{
    int32_t y0 = 999, y1 = -999, y;
    uint32_t i, j;
    for (i = 0; i < n; i++)
        y0 = grv_min(y0, p[i * 2u + 1u]), y1 = grv_max(y1, p[i * 2u + 1u]);
    for (y = PS(y0); y < y1; y += 2) {
        int32_t xa = 999, xb = -999;
        for (i = 0, j = n - 1u; i < n; j = i++) {
            int32_t ax = p[j * 2u], ay = p[j * 2u + 1u], bx = p[i * 2u], by = p[i * 2u + 1u];
            if ((ay <= y + 1) != (by <= y + 1)) {
                int32_t x = ax + (y + 1 - ay) * (bx - ax) / (by - ay);
                xa = grv_min(xa, x), xb = grv_max(xb, x);
            }
        }
        grv_rect(PS(xa), y, PS(xb) - PS(xa), 2, c);
    }
}

static void pic_quad(int32_t ax, int32_t ay, int32_t bx, int32_t by, int32_t cx, int32_t cy, int32_t dx, int32_t dy,
                     uint16_t c)
{
    int16_t p[8];
    p[0] = (int16_t)ax, p[1] = (int16_t)ay, p[2] = (int16_t)bx, p[3] = (int16_t)by;
    p[4] = (int16_t)cx, p[5] = (int16_t)cy, p[6] = (int16_t)dx, p[7] = (int16_t)dy;
    pic_poly(p, 4, c);
}

/* A shape list: 5 bytes a shape (its kind and colour, then x y w h; an ellipse: its centre and radii), 0xFF ends
 * it. Colours 29 and 30 are the caller's two (a singer's hair and skin). pic_shapes draws it at an offset, each
 * shape shrunk by inset px a side, in its own colours (one == 0) or all in one */
enum { PK_RECT = 0x00, PK_ELL = 0x20, PK_VA = 29, PK_VB = 30, PK_END = 0xFF };
#define PR(c, x, y, w, h) GRV_CO_##c, x, y, w, h
#define PE(c, x, y, rx, ry) GRV_CO_##c | PK_ELL, x, y, rx, ry
typedef char grv_pic_colours[GRV_CO_N <= PK_VA ? 1 : -1];

static void pic_shapes(const uint8_t *s, int32_t ox, int32_t oy, int32_t inset, uint16_t one, uint16_t va,
                       uint16_t vb)
{
    for (; s[0] != PK_END; s += 5) {
        uint32_t ci = s[0] & 31u;
        uint16_t c = one ? one : ci == PK_VA ? va : ci == PK_VB ? vb : GRV_C[ci];
        if (s[0] & PK_ELL)
            pic_ell(ox + s[1], oy + s[2], s[3] - inset, s[4] - inset, c);
        else
            grv_rect(ox + s[1] + inset, oy + s[2] + inset, s[3] - 2 * inset, s[4] - 2 * inset, c);
    }
}

/* an instrument's body from a shape list: its rim, then the darker face 2 px inside (theme.h: the rim reads on
 * the box, the strings read on the face) */
static void pic_body(const uint8_t *s, uint16_t rim, uint16_t face)
{
    pic_shapes(s, 0, 0, 0, rim, 0, 0);
    pic_shapes(s, 0, 0, 2, face, 0, 0);
}

/* where a string of length len from the nut is stopped for semis semitones (1 - 2^(-semis / 12), x 256) */
static int32_t pic_fret(int32_t nut, int32_t len, int32_t semis)
{
    static const uint8_t F[25] = {0,   14,  28,  41,  53,  64,  75,  85,  95,  104, 112, 120, 128,
                                  135, 142, 148, 154, 160, 165, 171, 175, 180, 184, 188, 192};
    return PS(nut + (len * F[semis < 0 ? 0 : semis > 24 ? 24 : semis] >> 8));
}

static int32_t pic_tri(int32_t u, int32_t p)   /* a triangle over 0..256 with its top at p (x 256) */
{
    p = p < 5 ? 5 : p > 251 ? 251 : p;
    return u < p ? (u << 8) / p : ((256 - u) << 8) / (256 - p);
}

/* The blur a sounding string fills from a0 to a1 along it; base its row at rest (vert: its column). pf: where it
 * was plucked, a share of its length from a0 (x 256): the parallelogram a plucked string sweeps (up at the pluck
 * point, down at its mirror); pf < 0: bowed (two parabolas). amp: px at its widest (0: at rest, a line). soft
 * (x 256) rounds the shape toward the fundamental (a darker string). cE the edge, cF the checker inside */
static void pic_band(int32_t a0, int32_t a1, int32_t base, int32_t pf, int32_t amp, int vert, uint16_t cE,
                     uint16_t cF, int32_t soft)
{
    int32_t a, r, n = a1 - a0;
    a0 = PS(a0);
    for (a = a0; a < a1 && n >= 4; a += 2) {
        int32_t u = ((a - a0 + 1) << 8) / n, up, dn, hi, lo;
        u = u > 256 ? 256 : u;
        if (pf < 0) {
            up = dn = u * (256 - u) >> 6;
        } else {
            up = pic_tri(u, pf), dn = pic_tri(u, 256 - pf);
            if (soft) {
                int32_t s = (int32_t)(256.0f * grv_sinf(3.14159265f / 256.0f * (float)u));
                up += (s - up) * soft >> 8, dn += (s - dn) * soft >> 8;
            }
        }
        hi = PS(up * amp >> 8), lo = PS(dn * amp >> 8);
        for (r = -hi; r <= lo; r += 2)
            if (r == -hi || r == lo || (((a + r) >> 1) & 1)) {
                uint16_t c = r == -hi || r == lo ? cE : cF;
                if (vert)
                    grv_rect(base + r, a, 2, 2, c);
                else
                    grv_rect(a, base + r, 2, 2, c);
            }
    }
}

/* the hand that plucked a string, under it (vert: beside it) at hs along it */
static void pic_pluck(int32_t hs, int32_t base, int vert)
{
    static const int8_t H[3][4] = {{-2, 2, 4, 4}, {-6, 6, 12, 12}, {-6, 16, 12, 2}};
    uint32_t k;
    for (k = 0; k < 3u; k++) {
        int32_t a = hs + H[k][0], b = base + H[k][1];
        uint16_t c = k == 2u ? GC(SKIN2) : GC(SKIN1);
        if (vert)
            grv_rect(b, k == 2u ? hs + 4 : a, k == 2u ? 12 : H[k][3], k == 2u ? 2 : H[k][2], c);
        else
            grv_rect(a, b, H[k][2], H[k][3], c);
    }
}

/* a fingerboard from the nut, w long and 24 or 28 high around row cy: black, edged so it reads on the box and on
 * a body, with its nut; frets (len: the string's length for them, 0: none: a bowed neck) */
static void pic_board(int32_t nut, int32_t cy, int32_t w, int32_t hh, int32_t len)
{
    int32_t f;
    grv_rect(nut, cy - hh, w, hh * 2, GC(BLACK));
    grv_rect(nut, cy - hh, w, 2, GC(MUTED));
    grv_rect(nut, cy + hh - 2, w, 2, GC(MUTED));
    for (f = 1; f <= 12 && len; f++)
        grv_rect(pic_fret(nut, len, f), cy - hh + 2, 2, hh * 2 - 4, GC(CAP));
    grv_rect(nut - 2, cy - hh, 2, hh * 2, GC(TEXT));
}

/* -------------------------------------------------------------------- BASS --- */
/* The bass from the front: head left, body right, four strings in fourths (the low one on top). The string of the
 * newest note is silent behind the finger that stops it and a blur in front of it, as wide as its level now.
 * PLUCK and PICKUP have handles over the strings; MUTE is the palm's edge at the bridge; STYLE the hand's shape */
static const uint8_t PIC_SOLID[] = {PE(WOOD, 180, 88, 44, 36), PR(WOOD, 134, 62, 46, 52), PE(WOOD, 134, 62, 14, 8),
                                    PE(WOOD, 138, 114, 14, 8), PK_END};   /* (the electric's body too) */

static void pic_bass(const scr_main_t *m, const scr_pic_t *l)
{
    enum { NUT = 34, BR = 194, LEN = BR - NUT, CY = 88 };
    const int16_t *p = m->u.snd.x.p;
    int32_t plx = PS(BR - ((13 + 115 * p[BASS_PLUCK] / 100) * LEN >> 8));
    int32_t pux = PS(BR - ((72 - 56 * p[BASS_PICKUP] / 100) * LEN >> 8));
    int32_t mute = PS(p[BASS_MUTE] * 8 / 100), si = 0, semis = 0, stop = NUT, a = 0, i, sy, py, tip;
    int on = l->n != 0u, hit = on && l->hit;
    if (on) {
        int32_t e = (int32_t)l->note[0] + 12 * p[BASS_OCT] - 28;
        si = e < 0 ? 0 : e > 19 ? 3 : e / 5;
        semis = e - 5 * si;
        stop = pic_fret(NUT, LEN, semis);
        a = PIC_LVL(l, 0);
    }
    sy = CY - 10 + si * 6;
    pic_body(PIC_SOLID, GC(WOOD), GC(WOODDK));
    pic_board(NUT, CY, 110, 14, LEN);
    pic_quad(8, 80, NUT - 2, CY - 14, NUT - 2, CY + 14, 14, 100, GC(WOODLT));   /* the head */
    grv_rect(pux - 4, CY - 16, 8, 32, GC(BLACK));     /* the pickup, across the strings */
    grv_outline(pux - 4, CY - 16, 8, 32, GC(CAP));
    grv_rect(BR, CY - 16, 4, 32, GC(TEXT));           /* bridge */
    for (i = 0; i < 4; i++) {
        int32_t y = CY - 10 + i * 6;
        if (on && i == si) {
            grv_rect(NUT, y, stop - NUT, 2, GC(MUTED));
            pic_band(stop, BR, y, ((plx - stop) << 8) / (BR - stop), (a + 2) / 4, 0, a ? GC(GLOW) : GC(MUTED), GC(CAP),
                     0);
        } else {
            grv_rect(NUT, y, LEN, 2, GC(MUTED));
        }
    }
    if (on && semis > 0 && (l->lvl[0] & PIC_HELD))
        grv_rect(stop - 6, sy - 4, 6, 10, GC(SKIN1)); /* the stopping finger */
    if (mute)
        grv_rect(BR - 6 - mute, CY - 14, 2 + mute, 28, GC(SKIN2));   /* the palm's edge on the strings */
    grv_rect(pux - 2, CY - 22, 4, 4, GC(TEXT));       /* PICKUP's handle */
    grv_rect(plx - 2, CY - 22, 4, 4, GC(TEXT));       /* PLUCK's, over the plucking finger */
    py = sy + 14;                                     /* the hand under the strings */
    if (p[BASS_STYLE] == 2) {                         /* SLAP: side on, the thumb */
        tip = hit ? sy - 2 : sy + 6;
        grv_rect(plx + 4, py, 24, 14, GC(SKIN1));
        grv_rect(plx + 4, py + 14, 24, 2, GC(SKIN2));
        pic_quad(plx + 14, py + 2, plx + 8, py + 8, plx - 4, tip + 4, plx + 2, tip, GC(SKIN1));
        return;
    }
    grv_rect(plx - 10, py, 20, 14, GC(SKIN1));        /* the palm (PICK: the fist) */
    grv_rect(plx - 10, py + 14, 20, 2, GC(SKIN2));
    if (p[BASS_STYLE] == 1) {                         /* PICK */
        grv_rect(plx - 4, py - 4, 8, 4, GC(SKIN1));
        pic_quad(plx - 4, py - 4, plx + 4, py - 4, plx, hit ? sy - 2 : sy + 2, plx, hit ? sy - 2 : sy + 2, GC(WHITE));
        return;
    }
    for (i = 0; i < 2; i++) {                         /* FINGER: two, taking turns */
        tip = hit && (int32_t)l->alt == i ? sy - 2 : sy + 4;
        grv_rect(plx - 6 + i * 8, tip, 4, py - tip, GC(SKIN1));
    }
}

/* ----------------------------------------------------------------- STRINGS --- */
/* BOWED and PIZZ: the instrument from the front, SIZE its size (violin .. double bass, and their open strings).
 * Each sounding note: its string stopped by a finger and a blur as wide as its level. BOWED: the bow crosses at POS,
 * as wide on the string as BRIGHT presses it; it travels while a note is held and turns on every new note
 * (scr_pic_t.x: its place, app.c). PIZZ: the hand at POS on the string plucked last */
static void pic_viol_body(int32_t lx, int32_t ux, int32_t lb, int32_t hb, int32_t d, uint16_t c)
{
    int32_t wh = PS(hb * 148 >> 8);
    pic_ell(lx, 88, (lb * 77 >> 8) - d, hb - d, c);
    pic_ell(ux, 88, (lb * 67 >> 8) - d, PS(hb * 210 >> 8) - d, c);
    grv_rect(ux, 88 - wh + d, lx - ux, wh * 2 - 2 * d, c);
}

static __attribute__((noinline)) void pic_viol(const scr_main_t *m, const scr_pic_t *l)
{
    static const uint8_t OPEN[4] = {55, 48, 36, 28};  /* the lowest string: violin, viola, cello, double bass */
    enum { CY = 88, BL = 150 };
    const int16_t *p = m->u.snd.x.p;
    int32_t sz = p[STR_SIZE], lb = PS(64 + 56 * sz / 100), hb = PS(22 + 16 * sz / 100), ls = PS(104 + 52 * sz / 100);
    int32_t nut = PS(120 - (ls + 14 + PS(lb * 92 >> 8)) / 2) + 14, br = nut + ls, body_r = br + PS(lb * 92 >> 8);
    int32_t ux = body_r - lb + PS(lb * 67 >> 8), lx = body_r - PS(lb * 77 >> 8);
    int32_t open = OPEN[sz * 4 / 101], step = sz < 75 ? 7 : 5, i, k, bsi = 1;
    int32_t amp[4] = {0, 0, 0, 0}, stop[4], held = 0, pf = 256 - (15 + 102 * p[STR_POS] / 100);
    int bowed = p[STR_MODE] == STR_BOWED;
    pic_viol_body(lx, ux, lb, hb, 0, GC(WOOD));
    pic_viol_body(lx, ux, lb, hb, 2, GC(WOODDK));
    grv_rect(br - 8, CY - hb + 6, 2, 8, GC(BLACK));   /* the f-holes */
    grv_rect(br - 8, CY + hb - 14, 2, 8, GC(BLACK));
    pic_board(nut, CY, PS(ls * 179 >> 8), 12, 0);
    grv_rect(nut - 14, CY - 8, 12, 16, GC(WOOD));     /* pegbox, scroll, pegs */
    grv_rect(nut - 18, CY - 4, 4, 8, GC(WOOD));
    for (i = 0; i < 4; i++)
        grv_rect(nut - 12 + (i & 1) * 4, i < 2 ? CY - 12 : CY + 8, 2, 4, GC(CAP));
    pic_quad(br + 8, CY - 8, body_r - 4, CY - 4, body_r - 4, CY + 4, br + 8, CY + 8, GC(BLACK));   /* tailpiece */
    grv_rect(br, CY - 14, 2, 28, GC(WOODLT));         /* bridge */
    for (i = 0; i < 4; i++)
        stop[i] = nut;
    for (k = (int32_t)l->n - 1; k >= 0; k--) {        /* (the newest last: it wins a string) */
        int32_t e = (int32_t)l->note[k] + 12 * p[STR_OCT] - open, si = e < 0 ? 0 : e / step > 3 ? 3 : e / step;
        amp[si] = PIC_LVL(l, k);
        stop[si] = pic_fret(nut, ls, e - step * si);
        held = (held & ~(1 << si)) | ((l->lvl[k] & PIC_HELD) ? 1 << si : 0);
        bsi = si;
    }
    for (i = 0; i < 4; i++) {
        int32_t y = CY - 10 + i * 6;
        grv_rect(nut, y, stop[i] - nut, 2, GC(MUTED));
        pic_band(stop[i], br, y, bowed ? -1 : pf, (amp[i] + 2) / 4, 0, amp[i] ? GC(GLOW) : GC(MUTED), GC(CAP), 0);
        grv_rect(br + 2, y, 6, 2, GC(CAP));
        if ((held >> i & 1) && stop[i] > nut + 1)
            grv_rect(stop[i] - 6, y - 4, 6, 10, GC(SKIN1));
    }
    if (!bowed) {
        if (l->n)
            pic_pluck(PS(br - ((256 - pf) * (br - stop[bsi]) >> 8)), CY - 10 + bsi * 6, 0);
        return;
    }
    {
        int32_t cyb = CY - 10 + bsi * 6, bx = PS(br - ((10 + 56 * p[STR_POS] / 100) * ls >> 8));
        int32_t hw = 2 + 2 * ((p[STR_BRIGHT] + 25) / 50), s = l->x;
        int32_t tx = bx + (BL * s >> 8) / 10, ty = cyb - (BL * s >> 8);
        int32_t fx = bx - (BL * (255 - s) >> 8) / 10, fy = cyb + (BL * (255 - s) >> 8);
        pic_quad(tx + hw + 2, ty, tx + hw + 4, ty, fx + hw + 4, fy, fx + hw + 2, fy, GC(WOODLT));   /* the stick */
        pic_quad(tx, ty, tx + hw, ty, fx + hw, fy, fx, fy, GC(TEXT));                               /* the hair */
        grv_rect(PS(fx) - 2, fy - 12, hw + 8, 12, GC(BLACK));                                       /* the frog */
        grv_rect(PS(fx), fy - 8, 2, 2, GC(TEXT));
        grv_rect(PS(tx), ty, hw + 4, 4, GC(WOODLT));                                                /* the tip */
    }
}

/* The plucked instruments: NYLON and STEEL (six strings over a sound hole), ELECTRIC (a solid body, two pickups),
 * HARP (14 strings, the C strings red and the F strings blue as on the instrument), KOTO (13 strings, each over its
 * movable bridge). A sounding note's string is a blur as wide as its level, shaped by POS (where it was plucked)
 * and BRIGHT; the hand is on the string that began to sound last (scr_pic_t.y: its note), so a STRUM crosses */
static const uint8_t PIC_NYLON[] = {PE(WOOD, 182, 88, 40, 40), PE(WOOD, 128, 88, 30, 30), PR(WOOD, 128, 62, 54, 52),
                                    PK_END};
static const uint8_t PIC_STEEL[] = {PE(WOOD, 180, 88, 44, 42), PE(WOOD, 126, 88, 32, 34), PR(WOOD, 126, 58, 54, 60),
                                    PK_END};
static const uint8_t PIC_NYLON_ON[] = {PE(CAP, 146, 88, 14, 14),   PE(BLACK, 146, 88, 10, 10),   /* the sound hole */
                                       PR(WOODLT, 10, 74, 22, 28), PR(BLACK, 14, 80, 14, 4),     /* the slotted head */
                                       PR(BLACK, 14, 92, 14, 4),   PR(BLACK, 194, 70, 6, 36),    /* bridge, saddle */
                                       PR(WOODLT, 194, 74, 2, 28), PK_END};
static const uint8_t PIC_STEEL_ON[] = {PE(CAP, 146, 88, 14, 14), PE(BLACK, 146, 88, 10, 10), PE(BLACK, 158, 108, 10, 6),
                                       PR(BLACK, 194, 72, 6, 32), PR(WOODLT, 194, 76, 2, 24), PK_END};   /* a pickguard */
static const uint8_t PIC_ELEC_ON[] = {PR(BLACK, 150, 74, 6, 28), PR(BLACK, 170, 74, 6, 28), PR(TEXT, 194, 74, 4, 28),
                                      PK_END};   /* two pickups, the bridge */
static const uint8_t PIC_HARP[] = {PR(WOOD, 24, 46, 6, 82), PR(WOOD, 18, 124, 30, 6), PK_END};   /* column, foot */
static const int16_t PIC_HARP_NECK[] = {24, 46, 212, 46, 212, 54, 24, 52};
static const int16_t PIC_HARP_BOARD[] = {34, 130, 46, 130, 216, 58, 208, 54};
static const int16_t PIC_HEAD[] = {8, 82, 32, 74, 32, 102, 14, 104};   /* a solid head (STEEL, ELECTRIC) */
static const int16_t PIC_KOTO[] = {10, 58, 230, 54, 230, 118, 10, 114, 12, 60, 228, 56, 228, 116, 12, 112};

static __attribute__((noinline)) void pic_plucked(const scr_main_t *m, const scr_pic_t *l)
{
    static const uint8_t GTR[6] = {40, 45, 50, 55, 59, 64}, WI[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    const int16_t *p = m->u.snd.x.p;
    int32_t mode = p[STR_MODE], n = mode == STR_HARP ? 14 : mode == STR_KOTO ? 13 : 6, amp[14], i, k, last = -1;
    int32_t pfb = 15 + 102 * p[STR_POS] / 100, soft = 256 - p[STR_BRIGHT] * 256 / 100, wide = mode == STR_HARP ? 4 : 2;
    if (mode == STR_HARP) {
        pic_shapes(PIC_HARP, 0, 0, 0, 0, 0, 0);
        pic_poly(PIC_HARP_NECK, 4, GC(WOOD));
        pic_poly(PIC_HARP_BOARD, 4, GC(WOOD));
    } else if (mode == STR_KOTO) {
        pic_poly(PIC_KOTO, 4, GC(WOOD));
        pic_poly(PIC_KOTO + 8, 4, GC(WOODDK));
        grv_rect(10, 58, 6, 56, GC(WOODLT));
        grv_rect(224, 54, 6, 64, GC(WOODLT));
    } else {
        if (mode == STR_ELEC)
            pic_body(PIC_SOLID, GC(V4), GC(TEALDK));
        else
            pic_body(mode == STR_STEEL ? PIC_STEEL : PIC_NYLON, GC(WOOD), GC(WOODDK));
        pic_shapes(mode == STR_ELEC ? PIC_ELEC_ON : mode == STR_STEEL ? PIC_STEEL_ON : PIC_NYLON_ON, 0, 0, 0, 0, 0, 0);
        pic_board(34, 88, 104, 12, 160);
        if (mode != STR_NYLON)
            pic_poly(PIC_HEAD, 4, GC(WOODLT));
    }
    for (i = 0; i < n; i++)
        amp[i] = 0;
    for (k = (int32_t)l->n - 1; k >= 0; k--) {        /* each note's string: by its pitch, the next one down if taken */
        int32_t e = (int32_t)l->note[k] + 12 * p[STR_OCT], si = 0;
        if (mode == STR_HARP)
            si = (e / 12 - 4) * 7 + WI[e % 12];
        else if (mode == STR_KOTO)
            si = (e - 50) / 2;
        else
            for (i = 1; i < 6; i++)
                si += e >= GTR[i];
        si = si < 0 ? 0 : si >= n ? n - 1 : si;
        while (si > 0 && amp[si])
            si--;
        amp[si] = PIC_LVL(l, k) | 0x100;              /* (0x100: taken, though it may be silent yet) */
        if (l->note[k] == l->y)
            last = si;
    }
    for (i = 0; i < n; i++) {
        int32_t a0 = 34, a1 = 194, base = 78 + i * 4, a = amp[i] & 15, hs;
        uint16_t c = GC(MUTED);
        if (mode == STR_HARP) {
            base = 42 + i * 12, a0 = 54, a1 = PS(126 - (i * 12 * 105 >> 8));
            c = i % 7 == 0 ? GC(LAMPON) : i % 7 == 3 ? GC(V2) : c;
        } else if (mode == STR_KOTO) {
            a0 = 70 + i * 9, a1 = 222, base = 60 + i * 4;
            grv_rect(16, base, a0 - 16, 2, GC(MUTED));   /* the string behind its bridge */
        }
        pic_band(a0, a1, base, 256 - pfb, (a * wide + 7) / 15, mode == STR_HARP, a ? GC(GLOW) : c, GC(CAP), soft);
        if (mode == STR_KOTO)
            grv_rect(a0 - 2, base - 2, 4, 6, GC(SKIN1));   /* its movable bridge */
        if (i == last) {
            hs = PS(a1 - (pfb * (a1 - a0) >> 8));
            pic_pluck(hs, base, mode == STR_HARP);
        }
    }
}

static void pic_strings(const scr_main_t *m, const scr_pic_t *l)
{
    if (m->u.snd.x.p[STR_MODE] <= STR_PLUCKED)
        pic_viol(m, l);
    else
        pic_plucked(m, l);
}

/* ------------------------------------------------------------------- CHOIR --- */
/* SIZE singers; GENDER how many of them are women; VOWEL the mouth's shape (OO OH AH EH EE MM), as open as the
 * section's level now. Every singer's eyes are on one row. A singer is a shape list around x 24 (hair: colour A,
 * skin: colour B) */
static const uint8_t PIC_SINGER[] = {PR(TEXT, 18, 98, 12, 2), PR(TEXT, 20, 100, 8, 2), PR(TEXT, 22, 102, 4, 2),   /* collar */
                                     PK_VB, 20, 92, 8, 6,                                  /* neck */
                                     PK_VA | PK_ELL, 24, 68, 16, 12,                       /* hair */
                                     PK_VB | PK_ELL, 24, 78, 12, 16,                       /* the face */
                                     PK_END};
static const uint8_t PIC_FACE[] = {PR(BLACK, 14, 70, 6, 2), PR(BLACK, 28, 70, 6, 2),       /* brows */
                                   PR(WHITE, 14, 74, 6, 2), PR(BLACK, 16, 74, 2, 2),       /* eyes */
                                   PR(WHITE, 28, 74, 6, 2), PR(BLACK, 30, 74, 2, 2),
                                   PR(SHADE, 22, 80, 4, 2), PK_END};                       /* nose */
static const int16_t PIC_ROBE[] = {2, 130, 6, 104, 18, 98, 30, 98, 42, 104, 46, 130};

static void pic_singer(int32_t cx, int fem, uint16_t hair, uint16_t skin, int32_t mw, int32_t mh, int teeth)
{
    int16_t robe[12];
    int32_t i, top;
    for (i = 0; i < 12; i++)
        robe[i] = (int16_t)(PIC_ROBE[i] + ((i & 1) ? 0 : cx - 24));
    pic_poly(robe, 6, GC(V3));
    if (fem)
        grv_rect(cx - 16, 66, 32, 30, hair);          /* long hair behind */
    pic_shapes(PIC_SINGER, cx - 24, 0, 0, 0, hair, skin);
    if (fem)
        grv_rect(cx - 10, 62, 20, 4, hair);           /* a fringe */
    pic_shapes(PIC_FACE, cx - 24, 0, 0, 0, 0, 0);
    if (mh < 4) {                                     /* closed (silent, or MM hummed) */
        grv_rect(cx - 4, 86, 8, 2, GC(BLACK));
        return;
    }
    top = 84 + PS((8 - mh) / 2);
    grv_rect(cx - mw / 2, top, mw, mh, GC(BLACK));
    if (teeth && mw >= 8)
        grv_rect(cx - mw / 2 + 2, top, mw - 4, 2, GC(WHITE));
}

static void pic_choir(const scr_main_t *m, const scr_pic_t *l)
{
    static const uint8_t VW[6] = {4, 8, 12, 12, 16, 8}, VH[6] = {4, 8, 8, 6, 4, 2};   /* the mouth: OO OH AH EH EE MM */
    static const uint8_t HAIR[4] = {GRV_CO_WOOD, GRV_CO_CAP, GRV_CO_TAN, GRV_CO_MUTED};
    static const uint8_t SKIN[4] = {GRV_CO_SKIN1, GRV_CO_SKIN3, GRV_CO_SKIN2, GRV_CO_SKIN1}, FEM[4] = {1, 3, 0, 2};
    const int16_t *p = m->u.snd.x.p;
    int32_t n = p[CHR_SIZE] < 1 ? 1 : p[CHR_SIZE] > 4 ? 4 : p[CHR_SIZE], lev = 0, i, j, k;
    int32_t pv = p[CHR_VOWEL] * 5, vi = pv >= 500 ? 4 : pv / 100, fr = pv - vi * 100, mw, mh, fem;
    for (k = 0; k < (int32_t)l->n; k++)
        lev = grv_max(lev, PIC_LVL(l, k));
    mw = ((VW[vi] * (100 - fr) + VW[vi + 1] * fr + 200) / 400) * 4;
    mh = PS((VH[vi] * (100 - fr) + VH[vi + 1] * fr) * grv_min(lev, 11) / 1100);
    if (pv > 460 && lev > 2)
        mh = 2;                                       /* MM: the lips stay shut */
    fem = (p[CHR_GENDER] * n + 50) / 100;
    for (i = 0; i < n; i++) {
        int f = 0, cnt = 0;
        for (j = 0; j < 4 && cnt < fem; j++)
            if (FEM[j] < n)
                cnt++, f |= FEM[j] == i;
        pic_singer(120 - n * 26 + i * 52 + 26, f, GRV_C[HAIR[i]], GRV_C[SKIN[i]], mw, mh, pv > 320 && pv <= 460);
    }
}

/* ------------------------------------------------------------------- ORGAN --- */
/* The nine drawbars, each pulled out as far as its value (a stripe a step), their caps in the instrument's three
 * colours and their footages under them (bright: the bank on the knobs); under them the wave this registration
 * makes, as tall as the level sounding (flat and grey while no key is down) */
static void pic_organ(const scr_main_t *m, const scr_pic_t *l)
{
    static const char FEET[9][4] = {"16", "5.3", "8", "4", "2.6", "2", "1.6", "1.3", "1"};
    static const uint8_t RATIO[9] = {1, 3, 2, 4, 6, 8, 10, 12, 16};   /* the drawbars' harmonics, x 2 */
    static const uint8_t CAPC[9] = {0, 0, 1, 1, 2, 1, 2, 2, 1};       /* cap colours: brown, white, black */
    const int16_t *p = m->u.snd.x.p;
    int32_t i, y, x, tot = 0, lev = 0, py = 118, k;
    grv_rect(10, 46, 220, 4, GC(CAP));                /* the rail the bars come out of */
    for (i = 0; i < 9; i++) {
        int32_t cx = 24 + i * 24, d = p[i] < 0 ? 0 : p[i] > 8 ? 8 : p[i];
        tot += d;
        for (y = 0; y < d; y++) {
            grv_rect(cx - 4, 50 + y * 4, 8, 2, GC(MUTED));
            grv_rect(cx - 4, 52 + y * 4, 8, 2, GC(SHADE));
        }
        y = 50 + d * 4;
        grv_rect(cx - 8, y, 16, 10, CAPC[i] == 0 ? GC(WOOD) : CAPC[i] == 1 ? GC(TEXT) : GC(BLACK));
        if (CAPC[i] == 2)
            grv_outline(cx - 8, y, 16, 10, GC(CAP));
        else
            grv_rect(cx - 8, y + 8, 16, 2, CAPC[i] ? GC(MUTED) : GC(WOODDK));
        grv_text_c(cx - 12, 24, 94, &FONT_XS, FEET[i], (uint32_t)(i >> 2) == m->bank ? GC(TEXT) : GC(DIM));
    }
    for (k = 0; k < (int32_t)l->n; k++)
        lev = grv_max(lev, PIC_LVL(l, k));
    for (x = 12; x <= 226; x += 2) {
        float s = 0.0f, ph = (float)(x - 12) * (6.2831853f / 214.0f);
        for (i = 0; i < 9; i++)
            if (p[i] > 0)
                s += (float)p[i] * grv_sinf((float)RATIO[i] * ph);
        s = s * 1.8f / (float)(tot > 8 ? tot : 8);
        s = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
        y = 118 - PS((int32_t)(s * (float)(lev * 8) * (1.0f / 15.0f) + 64.5f) - 64);
        grv_vrun(x, x > 12 ? py : y, y, lev ? GC(GLOW) : GC(CAP));
        py = y;
    }
}

/* --------------------------------------------------------------------- KIT --- */
/* The kit as a row of small pads (the one on the knobs in the page's colour, white while it sounds, outlined in
 * voice 2 with trigs on the page), and the selected sound: its instrument (pic_drum below: sized by TUNE, the part
 * that is struck lit with each hit as far as the level left), beside the curves its knobs make on a steady time
 * axis (0 .. 1.5 s): the level (DECAY: its T60) and, for a model with a sweep, the pitch (PITCH above TUNE, falling
 * with PTIME: 20 Hz .. 8 kHz).
 * The hit sounding is a dot on each, always on its line (pic_kit_dot): the pitch's at the hit's age, the level's at
 * the place where the curve has the level the hit has now (app.c grv_view_pic works both out) */
/* The selected sound's instrument (0.2.19): one picture a KIND of instrument, every model of the kind sharing it
 * (PIC_DRUM: each of the 71 models' kind, by what the model is: its General MIDI note says the same, but for SNAP,
 * which General MIDI has no note for). A kind is three shape lists around the picture's middle (50, 94), drawn at
 * the sound's size (the model's own, and smaller as TUNE goes up):
 *   still   the instrument
 *   lit     the part that is struck, in white while the hit sounds, as far as its level has left it (four sizes)
 *   move    the part that moves: a stick, a hand, the other cymbal. PM_STRIKE: down on the instrument while the hit
 *           is new (0.1 s), back by its travel after; PM_LEVEL: displaced by its travel as far as the level (a
 *           shaker's throw, a scraper's stroke); PM_FIXED: always at its travel (an open hat's top cymbal).
 *           PM_RIDE: the lit part is on it (a hat's top cymbal, the shaker itself)
 * A shape is 5 bytes: kind and colour, then x y w h for a rectangle (its top left), centre and radii for an
 * ellipse, a start and a run (dx dy) for a 2 px line. All from the hit's real age and level: a silent sound's
 * picture is still. Materials as the instruments' (theme.h): a drum is a hoop around a darker head, bronze a tan
 * rim around a wood face, wood its rim around its dark face (the woodblock a lighter wood, for its black slot):
 * the white of a hit reads on each face */
enum { DK_ELL = 0x20, DK_LINE = 0x40 };
#define DR(c, x, y, w, h) GRV_CO_##c, x, y, w, h
#define DE(c, x, y, rx, ry) (int8_t)(GRV_CO_##c | DK_ELL), x, y, rx, ry
#define DL(c, x, y, dx, dy) (int8_t)(GRV_CO_##c | DK_LINE), x, y, dx, dy
#define DEND (int8_t)PK_END

/* a list at (ox, oy), sized sz / 16; one: all in that colour (else each shape's own); grow 0..4: every shape that
 * much of its size about its own middle (a hit's light going down; 0: nothing) */
static void pic_dshapes(const int8_t *s, int32_t sz, int32_t ox, int32_t oy, uint16_t one, int32_t grow)
{
    for (; s && grow && (uint8_t)s[0] != PK_END; s += 5) {
        uint32_t k = (uint8_t)s[0];
        uint16_t c = one ? one : GRV_C[k & 31u];
        int32_t x = ox + (s[1] * sz >> 4), y = oy + (s[2] * sz >> 4), w = s[3] * sz >> 4, h = s[4] * sz >> 4;
        if (k & DK_LINE) {            /* (2 x 2 blocks along its run, a block a 2 px step of its longer side) */
            int32_t n = grv_max(w < 0 ? -w : w, h < 0 ? -h : h) / 2, i = n * (4 - grow) >> 3, e = n - i;
            for (; i <= e; i++)
                grv_rect(PS(x + w * i / (n ? n : 1)), PS(y + h * i / (n ? n : 1)), 2, 2, c);
        } else if (k & DK_ELL) {
            pic_ell(PS(x), PS(y), w * grow >> 2, h * grow >> 2, c);
        } else {
            int32_t gw = w * grow >> 2, gh = h * grow >> 2;
            grv_rect(PS(x + (w - gw) / 2), PS(y + (h - gh) / 2), PS(gw), PS(gh), c);
        }
    }
}

enum { PM_STRIKE, PM_LEVEL, PM_FIXED, PM_RIDE = 4 };
typedef struct {
    const int8_t *still, *move, *lit;
    int8_t bx, by, mx, my;            /* the mover: where its list's origin goes on the instrument, its travel */
    uint8_t mode, pair;               /* PM_*; pair: two of the instrument, this far either side (bongos, timbales) */
} pic_drum_t;

/* a stick striking at its list's origin, up to the right; one lying across a rim; a hand flat on a head */
static const int8_t PD_STICK[] = {DL(SKIN1, 0, 0, 18, -18), DL(SKIN1, 2, 0, 18, -18), DEND};
static const int8_t PD_RIMSTICK[] = {DL(SKIN1, -26, -2, 52, -6), DL(SKIN1, -26, 0, 52, -6), DEND};
static const int8_t PD_HAND[] = {DR(SKIN1, -4, -8, 18, 6), DR(SKIN2, -4, -2, 18, 2), DEND};
/* KICK: the bass drum front on, on its legs: hoop, head, eight lugs */
static const int8_t PD_KICK[] = {DL(CAP, -22, 22, -6, 12), DL(CAP, 20, 22, 6, 12), DE(CAP, 0, 0, 32, 32),
                                 DE(HEAD, 0, 0, 28, 28),   DR(TEXT, 26, 9, 4, 4),  DR(TEXT, 9, 26, 4, 4),
                                 DR(TEXT, -13, 26, 4, 4),  DR(TEXT, -30, 9, 4, 4), DR(TEXT, -30, -13, 4, 4),
                                 DR(TEXT, -13, -30, 4, 4), DR(TEXT, 9, -30, 4, 4), DR(TEXT, 26, -13, 4, 4), DEND};
static const int8_t PD_KICK_LIT[] = {DE(TEXT, 0, 0, 26, 26), DEND};
/* SNARE (and RIM): a shallow drum from a little above: shell, batter head, three lugs, the wires under it */
static const int8_t PD_SNARE[] = {DR(CAP, -30, -8, 60, 24),  DR(HEAD, -28, -6, 56, 20), DE(CAP, 0, -8, 30, 7),
                                  DE(HEAD, 0, -8, 28, 5),    DR(MUTED, -26, 18, 52, 2), DR(TEXT, -20, -2, 2, 10),
                                  DR(TEXT, -2, 0, 2, 10),    DR(TEXT, 16, -2, 2, 10),   DEND};
static const int8_t PD_SNARE_LIT[] = {DE(TEXT, 0, -8, 24, 3), DEND};
static const int8_t PD_RIM_LIT[] = {DR(TEXT, 22, -14, 8, 4), DEND};
/* TOM (and TIMBALE, a pair): a deeper drum on legs */
static const int8_t PD_TOM[] = {DL(CAP, -18, 20, -4, 12),  DL(CAP, 16, 20, 4, 12),   DR(CAP, -22, -10, 44, 32),
                                DR(HEAD, -20, -8, 40, 28), DE(CAP, 0, -10, 22, 7),   DE(HEAD, 0, -10, 20, 5),
                                DR(TEXT, -12, 2, 2, 10),   DR(TEXT, 10, 2, 2, 10),   DEND};
static const int8_t PD_TOM_LIT[] = {DE(TEXT, 0, -10, 18, 3), DEND};
/* CONGA (and BONGO, a pair): a tall wooden drum, a hand on its head */
static const int8_t PD_CONGA[] = {DR(WOOD, -14, -14, 28, 46), DR(WOODDK, -12, -12, 24, 42), DR(WOOD, -14, 4, 28, 2),
                                  DE(CAP, 0, -14, 14, 5),     DE(HEAD, 0, -14, 12, 3),      DEND};
static const int8_t PD_CONGA_LIT[] = {DE(TEXT, 0, -14, 10, 2), DEND};
/* CLAP: two hands, the right one coming in; SNAP: a hand, its finger coming down on the palm */
static const int8_t PD_CLAP[] = {DR(SKIN1, -24, -12, 18, 30), DR(SKIN2, -24, 16, 18, 2), DR(SKIN1, -10, -20, 4, 10),
                                 DEND};
static const int8_t PD_CLAP_R[] = {DR(SKIN1, 0, -12, 18, 30), DR(SKIN2, 0, 16, 18, 2), DR(SKIN1, 0, -20, 4, 10), DEND};
static const int8_t PD_CLAP_LIT[] = {DR(TEXT, -4, -34, 2, 10), DR(TEXT, -14, -32, 4, 6), DR(TEXT, 6, -32, 4, 6),
                                     DEND};
static const int8_t PD_SNAP[] = {DR(SKIN1, -16, -2, 28, 24), DR(SKIN2, -16, 20, 28, 2), DR(SKIN1, -22, -10, 8, 14),
                                 DEND};
static const int8_t PD_SNAP_F[] = {DR(SKIN1, 0, -24, 6, 26), DEND};
static const int8_t PD_SNAP_LIT[] = {DR(TEXT, 12, -26, 4, 8), DR(TEXT, 20, -18, 8, 4), DEND};
/* the HATS: two cymbals on a stand, the top one the mover (down on the other: closed; up: open); CYMBAL: one */
static const int8_t PD_HAT[] = {DR(CAP, -1, -6, 2, 30), DL(CAP, 0, 22, -8, 12), DL(CAP, 0, 22, 8, 12),
                                DE(TAN, 0, -6, 30, 5),  DE(WOOD, 0, -6, 28, 3), DEND};
static const int8_t PD_HAT_TOP[] = {DE(TAN, 0, 0, 30, 5), DE(WOOD, 0, 0, 28, 3), DR(TAN, -3, -8, 6, 4), DEND};
static const int8_t PD_HAT_LIT[] = {DE(TEXT, 0, 0, 24, 2), DEND};
static const int8_t PD_CYMBAL[] = {DR(CAP, -1, -10, 2, 34), DL(CAP, 0, 22, -8, 12), DL(CAP, 0, 22, 8, 12),
                                   DE(TAN, 0, -14, 38, 8),  DE(WOOD, 0, -14, 36, 6), DR(TAN, -4, -24, 8, 4), DEND};
static const int8_t PD_CYMBAL_LIT[] = {DE(TEXT, 0, -14, 30, 3), DEND};
/* COWBELL: its body, the mouth's lip to the right, the handle; WOODBLOCK: a block and its slot; CLAVE: one stick
 * lying, the other striking it */
static const int8_t PD_COWBELL[] = {DR(TAN, -18, -10, 34, 22), DR(WOOD, -16, -8, 30, 18), DR(TAN, 16, -12, 4, 26),
                                    DR(CAP, -26, -2, 8, 4),    DEND};
static const int8_t PD_COWBELL_LIT[] = {DR(TEXT, -12, -5, 22, 12), DEND};
static const int8_t PD_BLOCK[] = {DR(WOODLT, -26, -8, 52, 24), DR(WOOD, -24, -6, 48, 20), DR(BLACK, -20, 6, 40, 4),
                                  DEND};
static const int8_t PD_BLOCK_LIT[] = {DR(TEXT, -14, -4, 28, 8), DEND};
static const int8_t PD_CLAVE[] = {DR(WOOD, -30, 4, 60, 10), DR(WOODDK, -28, 6, 56, 6), DEND};
static const int8_t PD_CLAVE_2[] = {DL(SKIN1, -2, 0, 12, -28), DL(SKIN1, 0, 0, 12, -28), DL(SKIN1, 2, 0, 12, -28),
                                    DL(SKIN1, 4, 0, 12, -28), DEND};
static const int8_t PD_CLAVE_LIT[] = {DR(TEXT, -10, 6, 20, 6), DEND};
/* TAMBOURINE: its frame, its head, four jingles in their slots; TRIANGLE: its three sides, a beater inside it */
static const int8_t PD_TAMB[] = {DE(WOOD, 0, 0, 30, 30),    DE(HEAD, 0, 0, 22, 22),    DR(BLACK, -5, -30, 10, 8),
                                 DR(TAN, -3, -28, 6, 4),    DR(BLACK, -5, 22, 10, 8),  DR(TAN, -3, 24, 6, 4),
                                 DR(BLACK, -30, -5, 8, 10), DR(TAN, -28, -3, 4, 6),    DR(BLACK, 22, -5, 8, 10),
                                 DR(TAN, 24, -3, 4, 6),     DEND};
static const int8_t PD_TAMB_LIT[] = {DE(TEXT, 0, 0, 18, 18), DEND};
static const int8_t PD_TRI[] = {DL(MUTED, 0, -30, -26, 46), DL(MUTED, 2, -30, 24, 42), DR(MUTED, -26, 16, 44, 2),
                                DEND};
static const int8_t PD_BEATER[] = {DL(SKIN1, 0, 0, 6, -14), DEND};
/* SHAKER: a maraca, thrown as far as its level; CABASA: a cylinder of beads on a handle, turned as far; GUIRO: a
 * ridged gourd and the scraper that runs along it */
static const int8_t PD_SHAKER[] = {DR(SKIN1, -2, 4, 4, 26), DE(WOOD, 0, -10, 14, 18), DE(WOODDK, 0, -10, 12, 16), DEND};
static const int8_t PD_SHAKER_LIT[] = {DE(TEXT, 0, -10, 8, 10), DEND};
static const int8_t PD_CABASA[] = {DR(WOOD, -3, 6, 6, 24),     DR(MUTED, -16, -20, 32, 26), DR(BLACK, -14, -18, 28, 22),
                                   DR(MUTED, -14, -14, 28, 2), DR(MUTED, -14, -8, 28, 2),   DR(MUTED, -14, -2, 28, 2),
                                   DEND};
static const int8_t PD_CABASA_LIT[] = {DR(TEXT, -14, -11, 28, 2), DEND};
static const int8_t PD_GUIRO[] = {DE(WOOD, 0, 6, 36, 12),  DE(WOODDK, 0, 6, 34, 10), DR(WOODLT, -20, 0, 2, 12),
                                  DR(WOODLT, -10, -2, 2, 16), DR(WOODLT, 0, -4, 2, 20), DR(WOODLT, 10, -2, 2, 16),
                                  DR(WOODLT, 20, 0, 2, 12), DEND};
static const int8_t PD_SCRAPER[] = {DL(SKIN1, 0, 0, 6, -26), DL(SKIN1, 2, 0, 6, -26), DEND};
/* the FX family (0.3.12). RAY: an emitter and its grip, the beam it throws lit by the level (LASER, RISER); HORN: a
 * tube opening into a bell mouth, the mouth and the air before it lit (SIREN, AIRHORN, ALARM; the HORN engine); BLIP: a small game
 * screen with its pad and buttons, three blocks climbing on it lit (ARCADE) */
static const int8_t PD_RAY[] = {DR(MUTED, -30, -8, 26, 14), DR(CAP, -28, -6, 22, 10), DR(MUTED, -26, 6, 8, 16),
                                DR(TAN, -4, -5, 6, 8),      DE(TAN, -16, -10, 6, 3),  DEND};
static const int8_t PD_RAY_LIT[] = {DL(TEXT, 4, -4, 26, -18), DL(TEXT, 4, -2, 26, -18), DL(TEXT, 4, 0, 26, -18), DEND};
static const int8_t PD_HORN[] = {DE(CAP, -28, 0, 6, 8),    DR(TAN, -26, -4, 22, 8),  DR(WOOD, -24, -2, 18, 4),
                                 DR(TAN, -8, -8, 14, 16),  DR(WOOD, -6, -6, 10, 12), DE(TAN, 12, 0, 12, 22),
                                 DE(WOODDK, 14, 0, 8, 18), DEND};
static const int8_t PD_HORN_LIT[] = {DE(TEXT, 14, 0, 6, 14), DR(TEXT, 28, -8, 2, 16), DEND};
static const int8_t PD_BLIP[] = {DR(MUTED, -24, -26, 48, 54), DR(BLACK, -20, -22, 40, 30), DR(CAP, -18, 16, 12, 4),
                                 DR(CAP, -14, 12, 4, 12),     DR(TAN, 4, 18, 6, 6),        DR(TAN, 12, 12, 6, 6),
                                 DEND};
static const int8_t PD_BLIP_LIT[] = {DR(TEXT, -14, -4, 6, 6), DR(TEXT, -4, -10, 6, 6), DR(TEXT, 6, -16, 6, 6), DEND};

enum { PD_K_KICK, PD_K_SNARE, PD_K_RIM, PD_K_CLAP, PD_K_SNAP, PD_K_CHAT, PD_K_OHAT, PD_K_CYMBAL, PD_K_TOM,
       PD_K_TIMBALE, PD_K_CONGA, PD_K_BONGO, PD_K_COWBELL, PD_K_CLAVE, PD_K_BLOCK, PD_K_TAMB, PD_K_SHAKER,
       PD_K_CABASA, PD_K_GUIRO, PD_K_TRI, PD_K_RAY, PD_K_HORN, PD_K_BLIP, PD_KINDS };
static const pic_drum_t PIC_KIND[PD_KINDS] = {
    {PD_KICK, 0, PD_KICK_LIT, 0, 0, 0, 0, PM_STRIKE, 0},
    {PD_SNARE, PD_STICK, PD_SNARE_LIT, 4, -10, -2, -8, PM_STRIKE, 0},
    {PD_SNARE, PD_RIMSTICK, PD_RIM_LIT, 0, -8, 0, -6, PM_STRIKE, 0},
    {PD_CLAP, PD_CLAP_R, PD_CLAP_LIT, -6, 0, 10, 0, PM_STRIKE, 0},
    {PD_SNAP, PD_SNAP_F, PD_SNAP_LIT, 2, 0, 0, -8, PM_STRIKE, 0},
    {PD_HAT, PD_HAT_TOP, PD_HAT_LIT, 0, -10, 0, 0, PM_FIXED | PM_RIDE, 0},
    {PD_HAT, PD_HAT_TOP, PD_HAT_LIT, 0, -10, 0, -10, PM_FIXED | PM_RIDE, 0},
    {PD_CYMBAL, PD_STICK, PD_CYMBAL_LIT, 16, -18, -2, -8, PM_STRIKE, 0},
    {PD_TOM, PD_STICK, PD_TOM_LIT, 2, -12, -2, -8, PM_STRIKE, 0},
    {PD_TOM, PD_STICK, PD_TOM_LIT, 2, -12, -2, -8, PM_STRIKE, 20},
    {PD_CONGA, PD_HAND, PD_CONGA_LIT, 0, -14, 0, -8, PM_STRIKE, 0},
    {PD_CONGA, PD_HAND, PD_CONGA_LIT, 0, -14, 0, -8, PM_STRIKE, 18},
    {PD_COWBELL, PD_STICK, PD_COWBELL_LIT, 0, -10, -2, -8, PM_STRIKE, 0},
    {PD_CLAVE, PD_CLAVE_2, PD_CLAVE_LIT, 0, 4, -2, -6, PM_STRIKE, 0},
    {PD_BLOCK, PD_STICK, PD_BLOCK_LIT, 0, -8, -2, -8, PM_STRIKE, 0},
    {PD_TAMB, 0, PD_TAMB_LIT, 0, 0, 0, 0, PM_STRIKE, 0},
    {0, PD_SHAKER, PD_SHAKER_LIT, -6, 2, 14, -6, PM_LEVEL | PM_RIDE, 0},
    {0, PD_CABASA, PD_CABASA_LIT, -4, 0, 10, 0, PM_LEVEL | PM_RIDE, 0},
    {PD_GUIRO, PD_SCRAPER, 0, -22, 0, 38, 0, PM_LEVEL, 0},
    {PD_TRI, PD_BEATER, PD_TRI, 10, 6, 6, 0, PM_STRIKE, 0},   /* (all of it rings: its own list, in white) */
    {PD_RAY, 0, PD_RAY_LIT, 0, 0, 0, 0, PM_STRIKE, 0},
    {PD_HORN, 0, PD_HORN_LIT, 0, 0, 0, 0, PM_STRIKE, 0},
    {PD_BLIP, 0, PD_BLIP_LIT, 0, 0, 0, 0, PM_STRIKE, 0},
};

/* each drum model's kind (low 5 bits) and its size: 16 less 2 x the top 3 bits, sixteenths (a high tom, a bongo) */
#define PD(k, n) (uint8_t)(PD_K_##k | (n) << 5)
static const uint8_t PIC_DRUM[DRUM_COUNT] = {
    /* CLASSIC */ PD(KICK, 0), PD(SNARE, 0), PD(CLAP, 0), PD(CHAT, 0), PD(OHAT, 0), PD(SHAKER, 0), PD(TOM, 0),
    PD(TOM, 1), PD(TOM, 2), PD(CONGA, 0), PD(BONGO, 3), PD(COWBELL, 0), PD(CLAVE, 0), PD(RIM, 0), PD(TAMB, 0),
    PD(TIMBALE, 3), PD(GUIRO, 0), PD(CABASA, 0), PD(TRI, 0), PD(BLOCK, 0), PD(SNAP, 0),
    /* ANALOG: THUMP, BOOM, KNOCK (the second kick), SMACK, HANDS, TOCK, THUD, CLANG, CLACK, RATTLE, TIGHT, LOOSE,
     * WASH */
    PD(KICK, 0), PD(KICK, 0), PD(KICK, 1), PD(SNARE, 0), PD(CLAP, 0), PD(RIM, 0), PD(TOM, 0), PD(COWBELL, 0),
    PD(CLAVE, 0), PD(SHAKER, 0), PD(CHAT, 0), PD(OHAT, 0), PD(CYMBAL, 0),
    /* FM DRUM: ZAP, BEND, SPARK, CHIP, GLASS, SHEEN */
    PD(KICK, 0), PD(TOM, 0), PD(SNARE, 0), PD(CHAT, 0), PD(OHAT, 0), PD(CYMBAL, 0),
    /* MODAL: SKIN, SHELL, TAUT, SEEDS, EDGE, BRONZE */
    PD(KICK, 0), PD(TOM, 1), PD(SNARE, 0), PD(SHAKER, 0), PD(RIM, 0), PD(CYMBAL, 0),
    /* FX: LASER, SIREN, HORN, RISER, ARCADE, ALARM, IMPACT (a big drum) */
    PD(RAY, 0), PD(HORN, 1), PD(HORN, 0), PD(RAY, 1), PD(BLIP, 0), PD(HORN, 2), PD(KICK, 0),
    /* CIRCUIT: PUNCH, BITE, SLAP, SWOOP, STICK, PUCK (a smaller kick), SNIP (a smaller snare) */
    PD(KICK, 0), PD(SNARE, 0), PD(CLAP, 0), PD(TOM, 1), PD(RIM, 0), PD(KICK, 1), PD(SNARE, 1),
    /* BONK (a low tom), BLOOM, SHOT, CROWD, DONK, PLUNK, PALM (a conga) */
    PD(TOM, 0), PD(KICK, 0), PD(SNARE, 0), PD(CLAP, 0), PD(COWBELL, 0), PD(TOM, 1), PD(CONGA, 0),
    /* (0.5.9) SNICK, FIZZ, CHICK, SWISH: a closed and an open hat each */
    PD(CHAT, 0), PD(OHAT, 0), PD(CHAT, 0), PD(OHAT, 0)};

/* the selected sound's instrument: q its level now (0..15 against the hit's peak), hit: the hit is new */
static void pic_drum(const scr_main_t *m, int32_t q, int hit)
{
    const pic_drum_t *D = &PIC_KIND[(m->u.kit.kind & 31u) % PD_KINDS];
    int32_t sz = (16 - 2 * (int32_t)(m->u.kit.kind >> 5)) * (4080 - 6 * (int32_t)m->u.kit.tune) / 4080;
    int32_t f = (D->mode & 3u) == PM_LEVEL ? q : (D->mode & 3u) == PM_FIXED ? 15 : hit ? 0 : 15;
    int32_t ox = 50 + D->pair, mx = ox + (D->bx * sz >> 4) + D->mx * f / 15;
    int32_t my = 94 + (D->by * sz >> 4) + D->my * f / 15;
    int ride = (D->mode & PM_RIDE) != 0;
    if (D->pair)
        pic_dshapes(D->still, sz, 50 - D->pair, 94, 0, 4);
    pic_dshapes(D->still, sz, ox, 94, 0, 4);
    pic_dshapes(D->move, sz, mx, my, 0, 4);
    /* (the light over the mover: a stick's tip ends in the white it makes, never a pale tip on white) */
    pic_dshapes(D->lit, sz, ride ? mx : ox, ride ? my : 94, GC(TEXT), (q + 3) / 4);
}

static int32_t pic_kit_tx(int32_t ms)                 /* the time axis: 0 .. 1.5 s, the square root of it */
{
    return 100 + PS((int32_t)(124.0f * grv_sqrtf((float)(ms > 1500 ? 1500 : ms) * (1.0f / 1500.0f))));
}

static int32_t pic_kit_fy(const scr_main_t *m, float ms)   /* the pitch at ms into the hit, as a row */
{
    float f = (float)m->u.kit.hz * (1.0f + (grv_exp2f((float)m->u.kit.pst * (1.0f / 12.0f)) - 1.0f)
                                               * grv_exp2f(-1.4427f * ms / (float)(m->u.kit.pt ? m->u.kit.pt : 1u)));
    float u = grv_log2f(f * (1.0f / 20.0f)) * (1.0f / 8.644f);
    return 124 - PS((int32_t)((u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u) * 62.0f));
}

static int32_t pic_kit_ly(const scr_main_t *m, float ms)   /* the level at ms, as a row */
{
    return 124 - PS((int32_t)(grv_exp2f(-9.966f * ms / (float)(m->u.kit.dec ? m->u.kit.dec : 1u)) * 60.0f));
}

/* The hit's two dots. Their places on the time axis come as 12 bits each in the picture's own bytes (x and y's low
 * half: the level's; y's high half and rsv: the pitch's; ms, PIC_KIT_NONE: no dot). At first a dot's place was the
 * hit's age and the level's height the voice's level as measured, each on its own: off the line whenever the sound
 * was not the drawn decay (a held model, a length in beats, a locked step, a swell) and a column to the side. Now a
 * place is all a dot has, and its height is read off the function its curve is drawn from, in the column whose run
 * covers the place (grv_dot_at, as the envelopes'). The 6 x 6 px corner into p; 0: none */
#define PIC_KIT_NONE 0xFFFu
static void grv_dot_at(int32_t x0, float xf, int32_t yy, int32_t *p);

static int pic_kit_dot(const scr_main_t *m, const scr_pic_t *l, int pitch, int32_t *p)
{
    uint32_t ms = pitch ? (uint32_t)(l->y >> 4) | (uint32_t)l->rsv << 4 : l->x | (uint32_t)(l->y & 15u) << 8;
    if (!l->n || ms > 1500u || !m->u.kit.dec || (pitch && !(m->u.kit.pt && m->u.kit.hz)))
        return 0;
    grv_dot_at(100, 124.0f * grv_sqrtf((float)ms * (1.0f / 1500.0f)),
               pitch ? pic_kit_fy(m, (float)ms) : pic_kit_ly(m, (float)ms), p);
    return 1;
}

static __attribute__((noinline)) void pic_kit(const scr_main_t *m, const scr_live_t *live)
{
    const scr_pic_t *l = &live->u.pic;
    int32_t i, x, py = 0, d[2];
    int32_t q = l->n ? PIC_LVL(l, 0) : 0;
    int sweep = m->u.kit.pt && m->u.kit.hz;
    for (i = 0; i < 11; i++) {
        int sel = i == m->u.kit.sel, hit = live->hits >> i & 1u;
        x = GRV_PAD_X[i];
        if (hit || sel)
            grv_rect(x, 46, 16, 8, hit ? GC(TEXT) : GP);
        if (!hit || sel)
            grv_outline(x, 46, 16, 8, sel ? GP : m->u.kit.trigs >> i & 1u ? GC(V2) : GC(CAP));
    }
    pic_drum(m, q, l->n && l->hit);
    grv_rect(98, 62, 2, 66, GC(CAP));                 /* the axes: time along, 0.1 s, 0.5 s and 1 s marked */
    grv_rect(98, 126, 130, 2, GC(CAP));
    for (i = 0; i < 3; i++)
        grv_rect(pic_kit_tx(i == 0 ? 100 : i * 500), 128, 2, 2, GC(CAP));
    for (i = 0; i < (sweep ? 2 : 1); i++)             /* the level's curve, then the pitch's over it */
        for (x = 100; x <= 226 && m->u.kit.dec; x += 2) {
            float ms = 1500.0f * (float)((x - 100) * (x - 100)) * (1.0f / 15376.0f);
            int32_t y = i ? pic_kit_fy(m, ms) : pic_kit_ly(m, ms);
            grv_vrun(x, x > 100 ? py : y, y, i ? GC(V3) : GP);
            py = y;
        }
    if (sweep) {                                      /* PITCH's handle (where the sweep starts), PTIME's */
        grv_rect(100, pic_kit_fy(m, 0.0f) - 2, 4, 4, GC(TEXT));
        grv_rect(pic_kit_tx(m->u.kit.pt) - 2, pic_kit_fy(m, (float)m->u.kit.pt) - 2, 4, 4, GC(TEXT));
    }
    if (m->u.kit.dec)                                 /* DECAY's: where the level is gone */
        grv_rect(pic_kit_tx(m->u.kit.dec) - 2, 124, 4, 4, GC(TEXT));
    for (i = 1; i >= 0; i--)                          /* the hit sounding, on both curves (the level's on top) */
        if (pic_kit_dot(m, l, i, d))
            grv_rect(d[0], d[1], 6, 6, GC(GLOW));
}

/* ------------------------------------------------------------------- PIANO --- */
/* The upright from the player's side: 14 white keys that follow the keys that are down (app.c moves the window two
 * keys a frame at most: scr_pic_t.x, its first white key), each key the string it sounds (OCT in). A key is bright
 * up, half way while its note rings on after the key, dark down, with the strike on it while it is new: as tall as
 * the hit is loud, solid from bare hammers, striped and then dithered as FELT comes between. Above each key its
 * string (a blur as wide as the note's level) and its damper: on the string at rest, lifted while the key is down,
 * further the more PEDAL (the travel that makes the note-off's noise); the top octave and a half has none, as on
 * the instrument */
static const uint8_t PIC_PN_WIDX[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
static const uint8_t PIC_PN_BLK[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};

static int32_t pic_piano_note(const scr_main_t *m, int32_t note)   /* the key a note sounds: OCT in, A0 .. C8 */
{
    note += 12 * m->u.snd.x.p[PNO_OCT];
    while (note > 108)
        note -= 12;
    while (note < 21)
        note += 12;
    return note;
}

/* the window's next place (its first white key; win < 0: none yet): where the keys held are, two keys at most from
 * where it is */
static int32_t pic_piano_win(const scr_main_t *m, const scr_pic_t *l, int32_t win)
{
    int32_t lo = 999, hi = -1, k, n, target;
    for (k = 0; k < (int32_t)l->n; k++)
        if (l->lvl[k] & PIC_HELD) {
            n = pic_piano_note(m, l->note[k]);
            lo = grv_min(lo, n / 12 * 7 + PIC_PN_WIDX[n % 12]);
            hi = grv_max(hi, n / 12 * 7 + PIC_PN_WIDX[n % 12] + PIC_PN_BLK[n % 12]);
        }
    if (win < 0)
        win = hi >= 0 ? lo - 1 : 27;
    target = hi < 0 ? win : lo < win ? lo - 1 : hi > win + 13 ? hi - 12 : win;
    return win + grv_max(-2, grv_min(2, target - win));
}

/* a key's string and damper at cx; its depth (0 up, 1 its note ringing on, 2 down) and, in *hit, the strike's height
 * while its hit is new */
static int32_t pic_piano_key(const scr_main_t *m, const scr_pic_t *l, int32_t note, int32_t cx, int32_t *hit)
{
    int32_t k, lev, held;
    for (k = 0; k < (int32_t)l->n; k++)
        if (pic_piano_note(m, l->note[k]) == note)
            break;
    lev = k < (int32_t)l->n ? PIC_LVL(l, k) : 0;
    held = k < (int32_t)l->n && (l->lvl[k] & PIC_HELD);
    *hit = held && !k && l->hit ? PS(4 + lev * 12 / 15) : 0;
    pic_band(46, 60, cx, 128, (lev * 3 + 7) / 15, 1, lev ? GC(GLOW) : GC(CAP), GC(CAP), 0);
    if (note <= 91)                   /* (above G6: no dampers) */
        grv_rect(cx - 2, held ? 52 - PS(m->u.snd.x.p[PNO_PEDAL] * 6 / 100) : 54, 6, 4, held ? GC(MUTED) : GC(TEXT));
    return held ? 2 : k < (int32_t)l->n ? 1 : 0;
}

/* the strike on a key that is down: w wide, its top h above y */
static void pic_piano_strike(const scr_main_t *m, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t felt = m->u.snd.x.p[PNO_FELT], i, j;
    for (j = 0; j < h; j += 2)
        for (i = 0; i < w; i += 2)
            if (felt < 34 || (felt < 67 ? !(j & 2) : !((i ^ j) & 2)))
                grv_rect(x + i, y - h + j, 2, 2, GC(GLOW));
}

static void pic_piano(const scr_main_t *m, const scr_pic_t *l)
{
    static const uint8_t WNOTE[7] = {0, 2, 4, 5, 7, 9, 11};
    int32_t cur = l->x, w, x, n, d, h;
    grv_rect(8, 60, 224, 4, GC(WOOD));                /* the fallboard's edge, the key slip, the gaps between keys */
    grv_rect(8, 126, 224, 4, GC(WOOD));
    grv_rect(8, 64, 224, 62, GC(BLACK));
    for (w = cur - 1; w < cur + 14; w++) {            /* white keys: bright up, darker and lipless down */
        x = 8 + (w - cur) * 16;
        n = w / 7 * 12 + WNOTE[w % 7];
        d = pic_piano_key(m, l, n, x + 6, &h);
        grv_rect(x, 64, 14, 58 + d * 2, d == 0 ? GC(TEXT) : d == 1 ? GC(MUTED) : GC(CAP));
        if (d < 2)
            grv_rect(x, 122 + d * 2, 14, 4 - d * 2, d ? GC(CAP) : GC(MUTED));
        pic_piano_strike(m, x + 2, 120, 10, h);       /* (on the key once it is down: taller the harder) */
    }
    for (w = cur - 1; w < cur + 14; w++) {            /* black keys over them: down, they lose their shine */
        if (w % 7 == 2 || w % 7 == 6)
            continue;
        x = 8 + (w - cur) * 16 + 10;
        n = w / 7 * 12 + WNOTE[w % 7] + 1;
        d = pic_piano_key(m, l, n, x + 4, &h);
        grv_rect(x, 64, 10, d == 2 ? 40 : 38, GC(BLACK));
        if (d < 2) {
            grv_rect(x + 2, 66, 2, 30, d ? GC(BEVHI) : GC(CAP));
            grv_rect(x, d ? 100 : 98, 10, d ? 2 : 4, GC(BEVHI));
        }
        pic_piano_strike(m, x + 2, 100, 6, h);
    }
}

/* -------------------------------------------------------------------- HORN --- */
/* The HORN engine (0.4.0): the KIT's horn (PD_HORN), one a reed (VOICES): the note's in the middle, the second up
 * and to the right, the third down and to the left, as far apart as SPREAD; each mouth lit by the level sounding */
static void pic_horn(const scr_main_t *m, const scr_pic_t *l)
{
    const int16_t *p = m->u.snd.x.p;
    int32_t nv = p[HORN_VOICES] < 1 ? 1 : p[HORN_VOICES] > 3 ? 3 : p[HORN_VOICES], i, k, lev = 0;
    int32_t d = PS(44 + p[HORN_SPREAD] * 28 / 100);
    for (k = 0; k < (int32_t)l->n; k++)
        lev = grv_max(lev, PIC_LVL(l, k));
    for (i = nv; i-- > 0;) {
        int32_t x = 116 + (i == 1 ? d : i == 2 ? -d : 0), y = 88 + (i == 1 ? -14 : i == 2 ? 14 : 0), sz = i ? 12 : 16;
        pic_dshapes(PD_HORN, sz, x, y, 0, 4);
        pic_dshapes(PD_HORN_LIT, sz, x, y, GC(TEXT), (lev + 3) / 4);
    }
}

/* -------------------------------------------------------------------- ACID --- */
/* The ACID engine (0.5.6): a little bass box. On its left a window with the wave (SAW's ramps, SQR's steps); on its
 * right the filter's answer: flat, the resonance's hump at the corner (RES), then the fall; the corner sits at CUTOFF
 * and, while a note sounds, opens by ENVMOD as far as the level heard (the sweep). Lit while it sounds */
static void pic_acid(const scr_main_t *m, const scr_pic_t *l)
{
    const int16_t *p = m->u.snd.x.p;
    int32_t k, x, lev = 0, sq = p[ACID_WAVE] == ACID_SQR;
    float uc, res = (float)grv_max(grv_min(p[ACID_RES], 100), 0) * 0.01f;
    uint16_t lit;
    for (k = 0; k < (int32_t)l->n; k++)
        lev = grv_max(lev, PIC_LVL(l, k));
    lit = lev ? GC(TEXT) : GC(MUTED);
    grv_rect(12, 46, 216, 82, GC(MUTED));            /* the box: a rim, a darker face */
    grv_rect(16, 50, 208, 74, GC(SHADE));
    grv_rect(24, 60, 44, 48, GC(BLACK));             /* the wave's window */
    for (k = 0; k < 2; k++) {                         /* two cycles of it */
        int32_t x0 = 28 + k * 18;
        if (!sq) {
            for (x = 0; x < 18; x += 2)
                grv_rect(x0 + x, 96 - x * 2, 2, 2, lit);
            grv_rect(x0 + 16, 62, 2, 36, lit);
        } else {
            grv_rect(x0, 96, 10, 2, lit);
            grv_rect(x0 + 8, 64, 2, 34, lit);
            grv_rect(x0 + 8, 64, 10, 2, lit);
            grv_rect(x0 + 16, 64, 2, 34, lit);
        }
    }
    grv_rect(76, 58, 140, 58, GC(BLACK));            /* the filter's window: log frequency across */
    uc = 0.08f + 0.72f * (float)grv_max(grv_min(p[ACID_CUTOFF], 127), 0) * (1.0f / 127.0f)
         + 0.25f * (float)grv_max(grv_min(p[ACID_ENVMOD], 100), 0) * 0.01f * (float)lev * (1.0f / 15.0f);
    for (x = 78; x < 214; x += 2) {
        float u = (float)(x - 78) * (1.0f / 136.0f), d = u - uc;
        int32_t y = 92 - (int32_t)(30.0f * res * grv_exp2f(-d * d * 400.0f)) + (d > 0.0f ? (int32_t)(d * 160.0f) : 0);
        y = grv_max(grv_min(y, 112), 60) & ~1;
        grv_rect(x, y + 2, 2, 114 - y - 2 > 0 ? 114 - y - 2 : 0, GC(TEALDK));
        grv_rect(x, y, 2, 2, lev ? GC(GLOW) : GC(V3));
    }
}

/* each engine's picture (0: none yet: its page shows its banks' map and the keyboard) */
typedef void (*pic_fn)(const scr_main_t *m, const scr_pic_t *l);
static const pic_fn PIC_FN[ENG_COUNT] = {[ENG_BASS] = pic_bass, [ENG_STRINGS] = pic_strings, [ENG_CHOIR] = pic_choir,
                                         [ENG_ORGAN] = pic_organ,
                                         [ENG_PIANO] = pic_piano, [ENG_HORN] = pic_horn, [ENG_ACID] = pic_acid};
