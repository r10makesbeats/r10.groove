/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The factory kits (read only, in the image): 9 kits for hip hop (the factory sounds, 8 per engine, were dropped on
 * 2026-12-01 with the sound presets: a track starts from its engine's registered defaults). Each lists only what
 * differs from the registered defaults (engines/kit_tables.c), as raw values. Generic names only. */
#include "preset.h"
#include "../engines/engine.h"

#define P(id, v) {(uint8_t)((id) + 1u), (int16_t)(v)}
#define D(i, v) P((i) < 8 ? PID_DRUM + (i) : (i) == 8 ? PID_KIT : PID_KIT + (i) - 4, v)   /* (seq/params.h pid_drum) */
#define LV(v) P(KP_LEVEL, v)
#define PN(v) P(KP_PAN, v)

/* the kits, black key 1..11. Per model the parameters are (engines/kit_tables.c): KICK TUNE DECAY PITCH PTIME CLICK
 * TONE PUNCH KNOCK; SNARE TUNE DECAY BODY SNAP TONE BDECAY PITCH CRACK; CLAP TUNE DECAY SPREAD COUNT RES TAIL SNAP
 * BURST; HATS TUNE DECAY METAL COLOR RES TICK SPREAD VARY; the noise family TUNE DECAY RES ATTACK GRAIN RATE TONE
 * VARY; the modal family TUNE DECAY PITCH CLICK TONE DAMP SHAPE VARY */
const factory_kit_t FACTORY_KITS[KIT_FACTORY] = {
    {"BOOM", {   /* a long, deep kick with a slow sweep, a fat snare, a wide clap */
        {DRUM_KICK, {D(0, 36), D(1, 94), D(2, 24), D(3, 66), D(4, 22), D(5, 32), D(6, 28), LV(112)}},
        {DRUM_SNARE, {D(0, 56), D(1, 68), D(2, 58), D(3, 30), D(4, 36), D(5, 68), D(7, 46)}},
        {DRUM_CLAP, {D(1, 80), D(3, 4), D(5, 72)}},
        {DRUM_CHAT, {D(1, 74), D(3, 82)}},
        {DRUM_OHAT, {D(1, 72), D(3, 74)}},
        {DRUM_LTOM, {D(1, 80)}},
        {DRUM_MTOM, {D(1, 74)}},
        {DRUM_HTOM, {D(1, 72)}},
        {DRUM_RIM, {LV(90)}},
        {DRUM_COWBELL, {LV(80)}},
        {DRUM_SHAKER, {LV(85)}},
    }},
    {"DUSTY", {  /* dark and short: a knocking kick, a muffled snare, a snap, soft hats */
        {DRUM_KICK, {D(0, 50), D(1, 62), D(2, 16), D(4, 48), D(5, 22), D(6, 14), D(7, 40)}},
        {DRUM_SNARE, {D(0, 70), D(1, 56), D(2, 50), D(3, 24), D(4, 18), D(7, 30)}},
        {DRUM_SNAP, {D(1, 60)}},
        {DRUM_CHAT, {D(1, 70), D(3, 62), D(5, 20), D(7, 30), LV(85)}},
        {DRUM_OHAT, {D(1, 62), D(3, 58), LV(80)}},
        {DRUM_LTOM, {D(4, 25)}},
        {DRUM_HTOM, {D(4, 25)}},
        {DRUM_RIM, {D(3, 45), D(4, 40)}},
        {DRUM_SHAKER, {D(6, 15), LV(80)}},
        {DRUM_TAMB, {D(6, 20), LV(70)}},
        {DRUM_WOODBLOCK, {LV(85)}},
    }},
    {"CRISP", {  /* tight and bright: a clicky kick, a cracking snare, sharp hats */
        {DRUM_KICK, {D(0, 56), D(1, 56), D(2, 28), D(3, 44), D(4, 72), D(5, 78), D(6, 6), D(7, 26)}},
        {DRUM_SNARE, {D(0, 72), D(1, 50), D(2, 34), D(3, 58), D(4, 72), D(5, 50), D(7, 72)}},
        {DRUM_CLAP, {D(2, 55), D(5, 45), D(6, 50)}},
        {DRUM_CHAT, {D(1, 60), D(3, 104), D(5, 60), D(7, 10)}},
        {DRUM_OHAT, {D(1, 55), D(3, 100)}},
        {DRUM_LTOM, {D(3, 40)}},
        {DRUM_MTOM, {D(3, 40)}},
        {DRUM_HTOM, {D(3, 40)}},
        {DRUM_RIM, {D(3, 72)}},
        {DRUM_COWBELL, {LV(80)}},
        {DRUM_SHAKER, {D(6, 50)}},
    }},
    {"LATIN", {  /* hand percussion spread across the stereo field over a soft kick */
        {DRUM_KICK, {D(0, 44), D(1, 60), D(4, 20), D(5, 30), LV(95)}},
        {DRUM_RIM, {PN(-10)}},
        {DRUM_CLAVE, {PN(-20)}},
        {DRUM_CHAT, {D(1, 62), LV(80), PN(15)}},
        {DRUM_SHAKER, {PN(25)}},
        {DRUM_CONGA, {D(0, 55), PN(-25)}},
        {DRUM_CONGA, {D(0, 72), PN(-10)}},
        {DRUM_BONGO, {PN(20)}},
        {DRUM_TIMBALE, {PN(30)}},
        {DRUM_COWBELL, {LV(85), PN(-30)}},
        {DRUM_GUIRO, {LV(85), PN(10)}},
    }},
    /* the newer families (engines/kit_tables.c and each family's file for their parameters): ANALOG's THUMP TUNE
     * DECAY RAMP RTIME CLICK NOISE HARM CLIP, BOOM TUNE DECAY RAMP HOLD TICK NOISE DIRT DRIVE, KNOCK / THUD TUNE DECAY
     * RAMP RTIME DAMP CLICK DRIVE HPF, SMACK TUNE DECAY BDECAY BUMP SNAP WIRES RING CLIP, HANDS TUNE DECAY COUNT RATE
     * HARD RICH ROOM RES, TOCK TUNE DECAY RIM RTUNE RLEN TONE BODY DRIVE, CLANG TUNE DECAY TONE BODY DAMP BUMP BEAT
     * LINE, CLACK TUNE DECAY DUAL HARD SECOND RATIO CLICK BEND, RATTLE TUNE DECAY ATTACK RETURN GRAIN GLEN DAMP RES,
     * TIGHT / LOOSE TUNE DECAY GAP HPF LPF METAL TICK RING, WASH TUNE DECAY TOP TTUNE SIZE RICH PEAK TDEC; FM DRUM's
     * ZAP TUNE DECAY PITCH PTIME FM RATIO CLICK DRIVE (BEND: FILTER last), SPARK TUNE DECAY PITCH PTIME NOISE FILTER
     * RES CLICK, CHIP / GLASS TUNE DECAY FM RATIO NOISE FILTER RES CLICK, SHEEN TUNE DECAY FM1 RATIO1 FM2 RATIO2
     * FILTER NOISE; MODAL's SKIN TUNE DECAY TENS TTIME HAMMER STRIKE MODE2 DAMP, SHELL TUNE DECAY RATIO POS SIZE
     * SHELL DAMP HARD, TAUT TUNE DECAY TENS RING WIRES WDECAY HARD TONE, SEEDS TUNE DECAY GRAINS GLEN HARD ATTACK
     * HISS VARY, EDGE TUNE DECAY CRACK CTONE RIM HEAD SPREAD DAMP, BRONZE TUNE DECAY BRIGHT RING SPREAD NOISE GRAB
     * STRIKE */
    {"CIRCUIT", {  /* ANALOG: a long thumping kick with a little clip, a ringing snare, toms, a boom under it */
        {DRUM_THUMP, {D(0, 36), D(1, 74), D(2, 45), D(4, 60), D(7, 20), LV(110)}},
        {DRUM_SMACK, {D(0, 70), D(1, 70), D(4, 55), D(5, 70)}},
        {DRUM_HANDS, {D(2, 5), D(6, 65)}},
        {DRUM_TIGHT, {D(1, 40), D(5, 70)}},
        {DRUM_LOOSE, {D(1, 70), D(2, 80)}},
        {DRUM_THUD, {D(0, 30), D(1, 80)}},
        {DRUM_THUD, {D(0, 62)}},
        {DRUM_TOCK, {D(2, 70), LV(90)}},
        {DRUM_CLANG, {D(3, 70), LV(80)}},
        {DRUM_BOOM, {D(0, 40), D(3, 60), LV(100)}},
        {DRUM_WASH, {D(1, 80), LV(80)}},
    }},
    {"FM BITS", {  /* FM DRUM: a zapping kick, a bright snare, glassy hats, toms, a ringing cymbal */
        {DRUM_ZAP, {D(2, 36), D(4, 25), D(7, 15), LV(110)}},
        {DRUM_SPARK, {D(4, 70), D(5, 90), D(7, 50)}},
        {DRUM_SPARK, {D(0, 100), D(1, 50), D(4, 30), PN(20)}},
        {DRUM_CHIP, {D(1, 52), D(2, 70)}},
        {DRUM_GLASS, {D(1, 70), D(2, 70)}},
        {DRUM_BEND, {D(0, 40), D(2, 16)}},
        {DRUM_BEND, {D(0, 70), D(2, 16)}},
        {DRUM_ZAP, {D(0, 90), D(1, 30), D(4, 60), D(5, 19), LV(85)}},
        {DRUM_CHIP, {D(0, 100), D(2, 85), PN(-20)}},
        {DRUM_SHEEN, {D(1, 80), LV(80)}},
        {DRUM_GLASS, {D(0, 30), D(1, 100), D(6, 60), LV(75)}},
    }},
    {"MODAL", {    /* MODAL: a two-mode kick, a wired snare, shells, a rim, seeds and a bronze */
        {DRUM_SKIN, {D(0, 40), D(1, 80), D(2, 55), LV(110)}},
        {DRUM_TAUT, {D(4, 75), D(5, 80)}},
        {DRUM_EDGE, {D(2, 75)}},
        {DRUM_SEEDS, {D(1, 50), D(2, 65)}},
        {DRUM_SEEDS, {D(1, 90), D(3, 70), D(4, 50)}},
        {DRUM_SHELL, {D(0, 25), D(1, 85)}},
        {DRUM_SHELL, {D(0, 50)}},
        {DRUM_SHELL, {D(0, 75), D(1, 60)}},
        {DRUM_TAUT, {D(0, 100), D(1, 40), D(4, 20), PN(15)}},
        {DRUM_BRONZE, {D(1, 80), LV(80)}},
        {DRUM_SKIN, {D(0, 20), D(1, 110), D(5, 20), LV(100)}},
    }},
    {"MIXTAPE", {  /* the families mixed for a hip-hop kit: ANALOG kick and open hat, MODAL snare, FM closed hat
                    * (the two hats choke each other: one hi-hat) */
        {DRUM_THUMP, {D(0, 40), D(1, 80), D(4, 40), D(6, 25), LV(112)}},
        {DRUM_TAUT, {D(0, 70), D(4, 80), D(5, 70), D(6, 70)}},
        {DRUM_HANDS, {D(3, 70), D(6, 45)}},
        {DRUM_CHIP, {D(1, 50), D(5, 80), LV(85)}},
        {DRUM_LOOSE, {D(1, 60), LV(80)}},
        {DRUM_SKIN, {D(0, 25), D(1, 100), D(4, 80), LV(105)}},
        {DRUM_SHELL, {D(0, 55)}},
        {DRUM_EDGE, {LV(90)}},
        {DRUM_SEEDS, {PN(20)}},
        {DRUM_ZAP, {D(0, 80), D(1, 25), D(5, 12), PN(-15), LV(80)}},
        {DRUM_BRONZE, {D(2, 70), D(6, 40), LV(75)}},
    }},
    /* FX (engines/kit_fx.c; 0.4.0: up to twelve parameters, D(8) .. D(11) the last four): LASER TUNE DECAY DIVE P DEC
     * P ATK CURVE WIDTH SWEEP REPEAT FLUTTR TICK CRUSH, SIREN TUNE RATE DEPTH SHAPE SKEW WAVE ATTACK RELEASE SLIDE
     * DRIFT CRUSH NOISE, AIRHORN (DRUM_HORN) TUNE CHORD DETUNE BLAT SCOOP DROOP BRIGHT AIR RELEASE WOBBLE REED, RISER
     * TUNE DECAY RANGE RES NOISE TREM TRATE SWELL REPEAT CRUSH, ARCADE TUNE DECAY PATTRN SPEED WIDTH STEP VIB BLIP
     * JUMP J TIME SWEEP CRUSH, ALARM TUNE DECAY INTERV RATE WAVE BUZZ DUTY CHIRP SWEEP CRUSH, IMPACT TUNE DECAY DROP
     * COLOR NOISE SLAM RUMBLE SWELL PUNCH CRUSH (RISER's and ALARM's DECAY: 0 1/16 .. 7 2 BAR) */
    {"SFX", {      /* the seven sound effects at their defaults, under a kick, a snare, a hat and a clap */
        {DRUM_KICK, {D(0, 40), D(1, 80), LV(112)}},
        {DRUM_SNARE, {D(1, 56), D(7, 55)}},
        {DRUM_CHAT, {D(1, 70), LV(85)}},
        {DRUM_CLAP, {D(5, 45)}},
        {DRUM_LASER, {LV(85)}},
        {DRUM_SIREN, {LV(80)}},
        {DRUM_HORN, {LV(85)}},
        {DRUM_RISER, {LV(80)}},
        {DRUM_ARCADE, {LV(80)}},
        {DRUM_ALARM, {LV(70)}},
        {DRUM_IMPACT, {LV(105)}},
    }},
};
