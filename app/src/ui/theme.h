/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* CANDY-32 tokens for the 240 x 240 screen, SMOKE shell (the house shell for anything that is not one FX family).
 * Source values as 0xRRGGBB; the screen shows them as RGB565 (th_q565). Every colour on screen comes from here.
 * The WCAG AA pairs these must pass (4.5:1 text, 3:1 large text / outlines / dimmed) are checked on the quantised
 * colours by tests/unit/test_theme.c against the worst (lightest) menu band. Pure header: no platform calls. */
#pragma once
#include <stdint.h>

#define TH_BODY_TOP 0x5C6268u        /* the shell body: 12 hard bands, top to bottom (never text on it) */
#define TH_BODY_BOT 0x101214u
#define TH_BODY_BANDS 12u
#define TH_MENU 0x0A0E0Cu            /* menu boxes and the header / footer strips */
#define TH_MENU_TOP 0x141816u        /* their top band: menu + 4 % white (the worst background for text) */
#define TH_MENU_MID 0x0F1311u
#define TH_BEVEL_HI 0x3A4240u        /* box bevels: 2 px light top-left, dark bottom-right, 1 px black edge */
#define TH_BEVEL_LO 0x040605u
#define TH_EDGE 0x000000u
#define TH_TITLE 0xC5FF4Au           /* the product title (SMOKE title, q15) */
#define TH_GLOW 0xB8FF38u            /* values that matter, the playhead (black text on it) */
#define TH_HOT 0xFF7030u             /* warnings and limits only */
#define TH_CAP 0x687078u             /* outlines, rules */
#define TH_TEXT 0xE8ECECu            /* values */
#define TH_MUTED 0xA0A8AEu           /* labels */
#define TH_DIM 0x6E767Cu             /* "not in use" text (3:1) */
#define TH_LAMP_ON 0xFF5070u         /* status lamps switch colour, never opacity, on black */
#define TH_LAMP_OFF 0x9A9A9Au
#define TH_VOICE1 0xB8FF38u          /* data colours, in order (tell sounds / tracks apart) */
#define TH_VOICE2 0x7BD6FFu
#define TH_VOICE3 0xB58CFFu
#define TH_VOICE4 0x4AA5A5u
#define TH_LEMON 0xFFDE42u           /* the page colours beside the voice colours (0.2.16; docs/DESIGN.md § UI): GLO .. */
#define TH_TAN 0xB58C52u             /* .. EDIT .. */
#define TH_SKY 0x94B5DEu             /* .. ARP (each: a rule, a title chip with black text, dots, the knobs' bars) */
#define TH_ENV_FILL 0x294650u        /* under the edited envelope: voice 2 -> menu by 184/256. Too dark to stand alone
                                      * (1.8:1 on the menu): the curve is always its edge */
/* The sound pictures' inks (0.2.17; the brand kit's tan, white and shade, and mixes of them). An instrument's body
 * is a rim in a colour that reads on the box (3:1) around a darker face that its strings read on (3:1): the face
 * alone would not stand on the box. */
#define TH_WHITE 0xF7F7F7u           /* eyes, teeth, a pick */
#define TH_SHADE 0x3A4A5Au           /* a drawbar's shaft stripes (between lighter ones: never alone) */
#define TH_WOOD 0x81663Cu            /* a wooden body's rim, a harp's frame: tan -> menu by 77/256 */
#define TH_WOOD_DK 0x4A3D26u         /* .. its face: tan -> menu by 159/256 */
#define TH_WOOD_LT 0xC2A172u         /* a head, a bow's stick, bridges: tan -> white by 51/256 */
#define TH_TEAL_DK 0x265150u         /* the electric's face (its rim: voice 4): voice 4 -> menu by 141/256 */
#define TH_SKIN1 0xD2BC9Cu           /* hands and faces: tan -> white by 115/256 .. */
#define TH_SKIN2 0xBC9865u           /* .. by 31/256 (a hand's shaded edge too) .. */
#define TH_SKIN3 0x7E6139u           /* .. tan -> black by 77/256 */
#define TH_HEAD 0x515D69u            /* a drum's head at rest, inside its hoop: shade -> cap by 128/256 */
#define TH_565(c) ((uint16_t)(((((c) >> 19) & 0x1Fu) << 11) | ((((c) >> 10) & 0x3Fu) << 5) | (((c) >> 3) & 0x1Fu)))
#define TH_DITHER_DARK 232u          /* the 2 x 2 checker: every other pixel x 232/256 (black at 0.09) */
#define TH_SHADOW 166u               /* the 4 px hard drop: x 166/256 (black at 0.35) */

static inline uint32_t th_scale(uint32_t c, uint32_t k256)   /* each channel x k / 256 */
{
    return ((((c >> 16) & 0xFFu) * k256 >> 8) << 16) | ((((c >> 8) & 0xFFu) * k256 >> 8) << 8)
        | ((c & 0xFFu) * k256 >> 8);
}
static inline uint32_t th_mix(uint32_t a, uint32_t b, uint32_t t256)   /* a -> b by t / 256 */
{
    uint32_t r = (((a >> 16) & 0xFFu) * (256u - t256) + ((b >> 16) & 0xFFu) * t256) >> 8;
    uint32_t g = (((a >> 8) & 0xFFu) * (256u - t256) + ((b >> 8) & 0xFFu) * t256) >> 8;
    uint32_t bl = ((a & 0xFFu) * (256u - t256) + (b & 0xFFu) * t256) >> 8;
    return r << 16 | g << 8 | bl;
}
static inline uint16_t th_565(uint32_t c)                    /* 0xRRGGBB -> RGB565 */
{
    return (uint16_t)((((c >> 19) & 0x1Fu) << 11) | (((c >> 10) & 0x3Fu) << 5) | ((c >> 3) & 0x1Fu));
}
static inline uint32_t th_q565(uint32_t c)                   /* what the panel shows, back as 0xRRGGBB */
{
    uint32_t r = (c >> 19) & 0x1Fu, g = (c >> 10) & 0x3Fu, b = (c >> 3) & 0x1Fu;
    return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}
