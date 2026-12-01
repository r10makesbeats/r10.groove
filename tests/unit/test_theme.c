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
}
