/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* WCAG AA on the screen's colour pairs, as the panel shows them (RGB565), against the worst (lightest) background
 * each one sits on: 4.5:1 for text, 3:1 for large text (24 px+), outlines and dimmed text. A new pair on screen gets
 * a line here. (powf / doubles are fine on the host: this never builds for the device.) */
#include <math.h>
#include "t.h"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include "ui/theme.h"

static double lin(uint32_t c8)
{
    double c = (double)c8 / 255.0;
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
static double lum(uint32_t rgb)
{
    uint32_t q = th_q565(rgb);
    return 0.2126 * lin(q >> 16 & 0xFFu) + 0.7152 * lin(q >> 8 & 0xFFu) + 0.0722 * lin(q & 0xFFu);
}
static double ratio(uint32_t a, uint32_t b)
{
    double la = lum(a), lb = lum(b);
    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

void test_theme(void)
{
    static const struct { uint32_t fg, bg; double min; const char *what; } PAIRS[] = {
        {TH_TITLE, TH_MENU_TOP, 4.5, "title on the header strip"},
        {TH_TEXT, TH_MENU_TOP, 4.5, "values on menu boxes"},
        {TH_MUTED, TH_MENU_TOP, 4.5, "labels on menu boxes"},
        {TH_DIM, TH_MENU_TOP, 3.0, "dimmed text"},
        {TH_GLOW, TH_MENU_TOP, 4.5, "glow values"},
        {TH_CAP, TH_MENU_TOP, 3.0, "outlines, empty steps"},
        {TH_VOICE2, TH_MENU_TOP, 3.0, "step marks"},
        {TH_VOICE3, TH_MENU_TOP, 3.0, "voice 3"},
        {TH_VOICE4, TH_MENU_TOP, 3.0, "voice 4"},
        {TH_HOT, TH_MENU_TOP, 4.5, "warnings"},
        {TH_LAMP_ON, 0x000000u, 4.5, "lamp lit"},
        {TH_LAMP_ON, TH_MENU_TOP, 3.0, "solo marks on the mutes row"},
        {TH_TEXT, TH_MENU_TOP, 3.0, "held steps, the selected-step mark"},
        {TH_LAMP_OFF, 0x000000u, 4.5, "lamp off"},
        {0x000000u, TH_GLOW, 4.5, "black on glow"},
        /* the CANDY-32 pages (slice 6B) */
        {0x000000u, TH_VOICE2, 4.5, "black on voice 2: ratchet counts, unmuted keys, used slots"},
        {0x000000u, TH_TEXT, 4.5, "black on a held step, a kit sound sounding"},
        {0x000000u, TH_LAMP_ON, 4.5, "black on a solo"},
        {0x000000u, TH_VOICE3, 4.5, "black on voice 3: a GRIT track's rate on GLO's LO-FI bank"},
        {TH_GLOW, TH_MENU_TOP, 4.5, "the header's 22K / 11K tag of a lowered track"},
        {TH_GLOW, 0x000000u, 3.0, "the play lamp on its black chip"},
        {TH_GLOW, TH_MENU_TOP, 3.0, "graph lines, the playhead outline, the edited envelope"},
        {TH_DIM, TH_MENU_TOP, 3.0, "the envelope not on the knobs, the LFO at full depth"},
        {TH_TEXT, TH_MENU_TOP, 3.0, "graph handles, the knobs' LED bar"},
        {TH_VOICE2, TH_MENU_TOP, 3.0, "live dots (stage, LFO phase), send bars, chord notes"},
        {TH_VOICE3, TH_MENU_TOP, 3.0, "p-lock bars, the note length, the reverb tail"},
        {TH_HOT, TH_MENU_TOP, 3.0, "a warning's outline, the limiter's ceiling"},
        {TH_HOT, TH_MENU_TOP, 4.5, "CPU HIGH: the browse's hint, the header's CPU readout (0.2.4: the fixed cost)"},
        {TH_CAP, TH_MENU_TOP, 3.0, "white keys, node outlines, the knobs' unlit blocks"},
        /* ARP's LIVE banks: LATCH's lamp on its black chip (lit while it holds the arp), the note names, the cycle */
        {TH_LAMP_ON, 0x000000u, 3.0, "the LATCH lamp lit"},
        {TH_LAMP_OFF, 0x000000u, 3.0, "the LATCH lamp off"},
        {TH_GLOW, TH_MENU_TOP, 4.5, "the live chord's first note name"},
        {TH_GLOW, TH_MENU_TOP, 3.0, "the arp's note sounding in its cycle"},
        /* 0.2.16: the page colours (the header's rule, the title chip, the bank dot, the knobs' bars, a page's
         * selected value as text), the track colours (chips), the step strip, the meters */
        {TH_VOICE2, TH_MENU_TOP, 4.5, "ENV's colour: rules, dots, bars, text"},
        {TH_VOICE3, TH_MENU_TOP, 4.5, "LFO's colour (the destination's name)"},
        {TH_VOICE4, TH_MENU_TOP, 4.5, "FX's colour (the lit node's value)"},
        {TH_LEMON, TH_MENU_TOP, 4.5, "GLO's colour"},
        {TH_TAN, TH_MENU_TOP, 4.5, "EDIT's colour (the step's number)"},
        {TH_SKY, TH_MENU_TOP, 4.5, "ARP's colour"},
        {TH_TEXT, TH_MENU_TOP, 4.5, "the overlays' colour (HOME, SOUNDS, PROJECT, NAME)"},
        {TH_LAMP_ON, TH_MENU_TOP, 3.0, "the count-in's colour: its rule, its digit"},
        {0x000000u, TH_VOICE4, 4.5, "black on voice 4: FX's title chip, a track's chip"},
        {0x000000u, TH_LEMON, 4.5, "black on lemon: GLO's title chip, its chosen cell"},
        {0x000000u, TH_TAN, 4.5, "black on tan: EDIT's title chip"},
        {0x000000u, TH_SKY, 4.5, "black on sky: ARP's title chip"},
        {TH_MUTED, TH_MENU_TOP, 4.5, "the header's CPU readout at rest, a value's unit"},
        {TH_TEXT, TH_BEVEL_HI, 4.5, "a kit pad at rest: its number on the key"},
        {TH_VOICE2, TH_BEVEL_HI, 3.0, "a kit pad at rest: its trigs mark"},
        {TH_MUTED, TH_MENU_TOP, 3.0, "a kit pad at rest: its lit edges (the key's face alone is 1.7:1) .."},
        {TH_CAP, TH_MENU_TOP, 3.0, ".. and its shaded ones (the mock's black lightened: an edge all round)"},
        {TH_VOICE2, 0x000000u, 3.0, "a step's bar in its well, a fader's fill"},
        {TH_TEXT, 0x000000u, 3.0, "the step firing, a held step's frame, a meter's peak tick"},
        {TH_CAP, 0x000000u, 3.0, "an empty step's floor"},
        {TH_MUTED, 0x000000u, 3.0, "an empty step's floor on a beat"},
        {TH_GLOW, 0x000000u, 3.0, "the playhead on an empty step, a fader's fill, a meter's bar"},
        {TH_VOICE3, 0x000000u, 3.0, "a fader's fill (tracks 3, 7, 11)"},
        {TH_VOICE4, 0x000000u, 3.0, "a fader's fill (tracks 4, 8, 12)"},
        {TH_DIM, 0x000000u, 3.0, "a muted track's fader"},
        {TH_HOT, 0x000000u, 3.0, "a meter's peak tick near full scale"},
        {TH_DIM, TH_MENU_TOP, 3.0, "a muted track's number in its hollow chip"},
        /* the fill under the edited envelope is the mock's, kept dark: it never stands alone (the curve is its edge) */
        {TH_VOICE2, TH_ENV_FILL, 3.0, "the edited envelope's curve on its fill"},
        {TH_TEXT, TH_ENV_FILL, 3.0, "its handles on the fill"},
        {TH_GLOW, TH_ENV_FILL, 3.0, "the live dot on the fill"},
        {TH_GLOW, TH_MENU_TOP, 3.0, "live dots (the envelopes' stage, the LFO's phase), the playhead's block"},
    };
    unsigned i;
    for (i = 0; i < sizeof PAIRS / sizeof PAIRS[0]; i++) {
        double r = ratio(PAIRS[i].fg, PAIRS[i].bg);
        if (r < PAIRS[i].min)
            printf("  contrast %.2f < %.1f: %s\n", r, PAIRS[i].min, PAIRS[i].what);
        CHECK(r >= PAIRS[i].min);
    }
    /* the dithered menu pixel is darker still, so the top band is the worst case */
    CHECK(lum(th_scale(TH_MENU_TOP, TH_DITHER_DARK)) <= lum(TH_MENU_TOP));
    CHECK(th_565(0xFFFFFFu) == 0xFFFFu && th_565(0) == 0);
    CHECK(TH_ENV_FILL == th_mix(TH_VOICE2, TH_MENU, 184u));   /* (the token is that mix, written out) */
}
