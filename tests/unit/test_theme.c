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
        /* 0.2.17: the sound pictures (ui/pics.c). A body is a rim that reads on the box around a darker face that
         * its strings, hands and fittings read on; the face alone (1.7:1, the electric's 2.0:1) never stands on
         * the box. Not meaning: a robe's white collar, an eye's white on skin, a sound hole, a nose */
        {TH_WOOD, TH_MENU_TOP, 3.0, "a wooden body's rim, a harp's frame, a brown drawbar cap"},
        {TH_VOICE4, TH_MENU_TOP, 3.0, "the electric's rim"},
        {TH_WOOD_LT, TH_MENU_TOP, 3.0, "a head, a bow's stick and tip"},
        {TH_MUTED, TH_WOOD_DK, 3.0, "a string at rest on a wooden face"},
        {TH_GLOW, TH_WOOD_DK, 3.0, "a sounding string's edge on a wooden face"},
        {TH_MUTED, TH_TEAL_DK, 3.0, "a string at rest on the electric's face"},
        {TH_GLOW, TH_TEAL_DK, 3.0, "a sounding string's edge on the electric's face"},
        {TH_MUTED, 0x000000u, 3.0, "a string on the fingerboard, the board's edges"},
        {TH_CAP, 0x000000u, 3.0, "frets on the fingerboard, a black drawbar cap's outline"},
        {TH_WOOD_LT, TH_WOOD_DK, 3.0, "a bridge, a koto's ends on its face"},
        {TH_SKIN1, TH_WOOD_DK, 3.0, "a hand, a stopping finger, a koto's bridges on a wooden face"},
        {TH_SKIN1, TH_TEAL_DK, 3.0, "a hand on the electric's face"},
        {TH_SKIN2, TH_WOOD_DK, 3.0, "the palm's edge on the strings (MUTE)"},
        {TH_SKIN1, TH_MENU_TOP, 3.0, "a hand, a face on the box .."},
        {TH_SKIN2, TH_MENU_TOP, 3.0, ".. the second skin .."},
        {TH_SKIN3, TH_MENU_TOP, 3.0, ".. the third"},
        {0x000000u, TH_SKIN1, 3.0, "a mouth, brows on a face .."},
        {0x000000u, TH_SKIN2, 3.0, ".. on the second skin .."},
        {0x000000u, TH_SKIN3, 3.0, ".. on the third"},
        {TH_WHITE, 0x000000u, 3.0, "teeth in an open mouth"},
        {TH_WHITE, TH_WOOD_DK, 3.0, "a pick"},
        {TH_TEXT, TH_WOOD_DK, 3.0, "a bow's hair, a bridge, a handle over a body"},
        {TH_TEXT, TH_HEAD, 3.0, "a drum's lugs and its lit head on the head at rest (inside the hoop: its edge)"},
        {TH_MUTED, TH_MENU_TOP, 3.0, "a drawbar's shaft (its lighter stripes; the shade ones lie between)"},
        {TH_LAMP_ON, TH_MENU_TOP, 3.0, "a harp's C strings"},
        {TH_VOICE2, TH_MENU_TOP, 3.0, "a harp's F strings"},
        {TH_VOICE3, TH_MENU_TOP, 3.0, "a singer's robe, a drum's pitch curve"},
        /* 0.2.19: the kit's instruments. Bronze is a tan rim around a wood face, the woodblock a light rim around a
         * wood one, a drum's head and a tambourine's lie inside a hoop / a frame (their edge). Not a pair: a stick
         * where it crosses a hoop's or a rim's 2 px line (it reads on the box and on the face either side); under
         * a hit's white the tip is covered, never drawn pale on white */
        {TH_TAN, TH_MENU_TOP, 3.0, "bronze's rim (a cymbal, a hat, a cowbell)"},
        {TH_TEXT, TH_WOOD, 3.0, "a hit's white on bronze's face and on the woodblock's"},
        {TH_TEXT, TH_CAP, 3.0, "the kick's lugs on its hoop"},
        {TH_SKIN1, TH_HEAD, 3.0, "a stick's tip, a hand on a drum's head"},
        {0x000000u, TH_WOOD, 3.0, "the woodblock's slot, the jingles' slots in the tambourine's frame"},
        {TH_TAN, 0x000000u, 3.0, "a jingle in its slot"},
        {TH_TEXT, TH_MENU_TOP, 3.0, "a clap's and a snap's rays, the triangle ringing"},
        /* 0.2.20: the piano's keyboard. A white key is white up, muted while its note rings on after the key and
         * the cap grey down: each reads on the black between the keys (the lines above: text, muted and cap on
         * black), and the state is also the key's shape (down, it loses its lip and reaches the slip), its damper
         * and its string, so the greys never carry it alone (white / muted 2.0, muted / cap 2.1). Not meaning: a
         * black key's shine */
        {TH_GLOW, TH_CAP, 3.0, "the strike on a white key that is down"},
        {TH_GLOW, 0x000000u, 3.0, "the strike on a black key"},
        {TH_TEXT, 0x000000u, 3.0, "a white key at rest on the gaps"},
        /* 0.3.8: the header's right end. CPU and its % under one name, a rule, then the battery's group: a plug
         * mark on USB power, the cell (its wall and blocks) and its % right of it. All in the label colour; the
         * CPU's in the warning colour when it warns, the battery's on the cell at 15 % and under */
        {TH_MUTED, TH_MENU_TOP, 4.5, "the header's CPU label and its %"},
        {TH_HOT, TH_MENU_TOP, 4.5, "the header's CPU label and its % when it warns"},
        {TH_CAP, TH_MENU_TOP, 3.0, "the rule between the CPU's group and the battery's"},
        {TH_MUTED, TH_MENU_TOP, 4.5, "the battery's %"},
        {TH_MUTED, TH_MENU_TOP, 3.0, "the battery's cell and its plug mark"},
        {TH_HOT, TH_MENU_TOP, 4.5, "a low battery's %"},
        {TH_HOT, TH_MENU_TOP, 3.0, "a low battery's cell"},
        {TH_HOT, TH_MENU_TOP, 4.5, "LOW BATTERY: the message and its frame"},
        /* 0.3.11: the MIXER page (a tap of HOME), in GLO's colour. The 12 strips: a chip (the track's colour, the
         * lines above), under the four on the knobs their knob's name, the row's value as a bar in a black well
         * (LEVEL: the track's colour; a send: the bus's; the PAN row: the level dimmed, the rails lit), a meter */
        {TH_LEMON, TH_MENU_TOP, 4.5, "the MIXER: K1 .. K4 under the chips of the tracks on the knobs"},
        {TH_LEMON, TH_MENU_TOP, 3.0, "the MIXER's PAN row: the pan rails lit"},
        {TH_VOICE2, 0x000000u, 3.0, "the MIXER's DLY SEND row: a send's bar in its well"},
        {TH_VOICE3, 0x000000u, 3.0, "the MIXER's REV SEND row: a send's bar in its well"},
        {TH_DIM, 0x000000u, 3.0, "the MIXER's PAN row: the level's bar, dimmed"},
        {TH_TEXT, TH_MENU_TOP, 3.0, "the pan marks, the selected track's well frame"},
        {TH_DIM, TH_MENU_TOP, 3.0, "a MIDI track's knob in the MIXER's strip: MIDI, dimmed (nothing to mix)"},
        /* 0.3.11: the title's bank dots stand in their sections: the bank on the knobs in the page's colour (the
         * lines above), the rest of its section lighter than the other sections'. GLO's regrouped pictures: a
         * choice's cells (the chosen one black on lemon), MIDI in the page's colour on the ENGINE bank, CLK OFS's
         * mark on its rule; a knob the settings beside it switch off is dimmed in the strip */
        {TH_MUTED, TH_MENU_TOP, 3.0, "the bank dots of the section on show"},
        {TH_CAP, TH_MENU_TOP, 3.0, "the bank dots of the other sections"},
        {TH_DIM, TH_MENU_TOP, 3.0, "a choice's cells not chosen (MUTE AT, MUTES, CPU MODE): dimmed"},
        {TH_LEMON, TH_MENU_TOP, 4.5, "GLO's ENGINE bank: MIDI under a track out over MIDI"},
        {TH_MUTED, TH_MENU_TOP, 4.5, "GLO's ENGINE bank: INT, an engine's letters; DEVICE's two lines"},
        {TH_LEMON, TH_MENU_TOP, 3.0, "CLK OFS's mark on its rule, the swung steps"},
        {TH_DIM, TH_MENU_TOP, 3.0, "a knob switched off by the one beside it (LEVEL with CLICK OFF): dimmed"},
        /* 0.3.11: a KIT's bank named beside its dots; EDIT's note beside the step's number; REC's lock under way
         * in the knob strip, in glow like a held step's */
        {TH_MUTED, TH_MENU_TOP, 4.5, "a KIT's SEL bank's name (DRUM 1-4, DRUM 5-8, MIX, KIT)"},
        {TH_TEXT, TH_MENU_TOP, 4.5, "EDIT: the selected step's note"},
        {TH_GLOW, TH_MENU_TOP, 4.5, "the knob strip: a value REC is writing as locks"},
        /* 0.3.11: the HOME layer's bank keys (white 13-16: A B C D, the one in use black on white), RESET ALL's key
         * and name in glow while its question stands, the hint rows (a key in the label colour, what it does in
         * text); the punch-in layer's target in large type in the page's colour; the project list's warning */
        {0x000000u, TH_TEXT, 4.5, "HOME: the pattern's bank in use (A B C D)"},
        {TH_TEXT, TH_MENU_TOP, 4.5, "HOME: the other banks' letters, a hint's words"},
        {0x000000u, TH_GLOW, 4.5, "HOME: black 11 while RESET ALL? stands"},
        {TH_GLOW, TH_MENU_TOP, 4.5, "HOME: RESET's name while its question stands; a punch-in sounding"},
        {TH_MUTED, TH_MENU_TOP, 4.5, "a hint's key (OCT-, BLK 7, SEQ), a punch-in's key number, TARGET"},
        {TH_VOICE4, TH_MENU_TOP, 4.5, "the punch-ins' target in large type"},
        {TH_HOT, TH_MENU_TOP, 4.5, "the project list: UNSAVED CHANGES WILL BE LOST"},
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
    CHECK(TH_WOOD == th_mix(TH_TAN, TH_MENU, 77u) && TH_WOOD_DK == th_mix(TH_TAN, TH_MENU, 159u));
    CHECK(TH_WOOD_LT == th_mix(TH_TAN, TH_WHITE, 51u) && TH_TEAL_DK == th_mix(TH_VOICE4, TH_MENU, 141u));
    CHECK(TH_SKIN1 == th_mix(TH_TAN, TH_WHITE, 115u) && TH_SKIN2 == th_mix(TH_TAN, TH_WHITE, 31u));
    CHECK(TH_SKIN3 == th_mix(TH_TAN, 0u, 77u) && TH_HEAD == th_mix(TH_SHADE, TH_CAP, 128u));
    CHECK(TH_565(TH_GLOW) == th_565(TH_GLOW) && TH_565(0xFFFFFFu) == 0xFFFFu);   /* (the constant form: screen.c GRV_C) */
}
