/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's parameter tables, one per drum model (kit.h). Wide ranges: every knob is audible end to end; the render
 * blocks only instability and runaway level. Defaults are a hip-hop kit: a deep round kick with a little knock, a
 * cracking snare with body, a wide clap, crisp hats. Exponential knobs have 128 steps (0..127); a default's raw value
 * is 127 * ln(def / lo) / ln(hi / lo). */
#include "kit.h"

#define HZ(nm, d, lo, hi) {nm, 0, 127, d, PF_HZ, PC_EXP, 0, 0, 0, lo, hi}
#define MS(nm, d, lo, hi) {nm, 0, 127, d, PF_MS, PC_EXP, 0, 0, 0, lo, hi}
#define PCT(nm, d) {nm, 0, 100, d, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f}
#define QX(nm, d, lo, hi) {nm, 0, 127, d, PF_PCT, PC_EXP, 0, 0, 0, lo, hi}   /* a filter's Q, shown as a % */
#define ST(nm, mn, mx, d) {nm, mn, mx, d, PF_ST, PC_LIN, 0, 0, 0, (float)(mn), (float)(mx)}
#define INT(nm, mn, mx, d) {nm, mn, mx, d, PF_INT, PC_LIN, 0, 0, 0, (float)(mn), (float)(mx)}

/* KICK: TUNE the tail's pitch, DECAY its T60, PITCH and PTIME the sweep (start interval, time constant), CLICK and
 * TONE the beater click (level, low-pass 500 Hz..14 kHz), PUNCH a hold at full level (0..150 ms) before the decay,
 * KNOCK a second harmonic that rides the sweep (the mid knock) */
static const param_def_t KICK[] = {
    HZ("TUNE", 47, 28.0f, 120.0f), MS("DECAY", 71, 40.0f, 4000.0f), ST("PITCH", 0, 48, 22),
    MS("PTIME", 58, 2.0f, 300.0f), PCT("CLICK", 40), PCT("TONE", 45), PCT("PUNCH", 10), PCT("KNOCK", 20),
};
/* SNARE: TUNE the shell, DECAY the wires' T60, BODY shell against wires, SNAP the wires' high-pass (300 Hz..5 kHz),
 * TONE their low-pass (1.5..14 kHz), BDECAY the shell's T60, PITCH its drop, CRACK the attack's boost */
static const param_def_t SNARE[] = {
    HZ("TUNE", 64, 110.0f, 420.0f), MS("DECAY", 62, 50.0f, 1500.0f), PCT("BODY", 45), PCT("SNAP", 35),
    PCT("TONE", 40), MS("BDECAY", 60, 30.0f, 900.0f), ST("PITCH", 0, 24, 4), PCT("CRACK", 40),
};
/* CLAP: TUNE the band, DECAY the tail's T60, SPREAD the burst spacing, COUNT the bursts, RES the band's Q, TAIL the
 * tail's level, SNAP the unfiltered top, BURST each burst's length */
static const param_def_t CLAP[] = {
    HZ("TUNE", 54, 500.0f, 3500.0f), MS("DECAY", 73, 40.0f, 2000.0f), MS("SPREAD", 61, 3.0f, 30.0f),
    INT("COUNT", 1, 6, 4), QX("RES", 61, 0.6f, 6.0f), PCT("TAIL", 60), PCT("SNAP", 25), MS("BURST", 64, 1.0f, 12.0f),
};
/* HATS: TUNE the metal (semitones), DECAY, METAL metal against noise, COLOR the band, RES its Q, TICK the stick's
 * attack, SPREAD the metal's inharmonicity, VARY a per-hit humanise (level, tune, decay) */
static const param_def_t CHAT[] = {
    ST("TUNE", -12, 12, 0), MS("DECAY", 80, 15.0f, 700.0f), PCT("METAL", 55), HZ("COLOR", 87, 3000.0f, 15000.0f),
    QX("RES", 43, 0.5f, 5.0f), PCT("TICK", 35), PCT("SPREAD", 20), PCT("VARY", 15),
};
static const param_def_t OHAT[] = {
    ST("TUNE", -12, 12, 0), MS("DECAY", 65, 100.0f, 5000.0f), PCT("METAL", 55), HZ("COLOR", 72, 3000.0f, 15000.0f),
    QX("RES", 43, 0.5f, 5.0f), PCT("TICK", 20), PCT("SPREAD", 20), PCT("VARY", 15),
};
/* NOISE family: TUNE the band, DECAY, RES its Q, ATTACK a swell, GRAIN how much the noise comes in beads / ticks,
 * RATE 0 random beads, else a tick train 6..160 Hz (the guiro's scrape), TONE the unfiltered air, VARY a humanise */
#define NOISE_TAB(t, tl, th, d, dl, dh, q, ql, qh, a, al, ah, g, rt, tn, vy)                                    \
    {HZ("TUNE", t, tl, th), MS("DECAY", d, dl, dh), QX("RES", q, ql, qh), MS("ATTACK", a, al, ah), PCT("GRAIN", g), \
     PCT("RATE", rt), PCT("TONE", tn), PCT("VARY", vy)}
static const param_def_t SHAKER[] = NOISE_TAB(77, 2000.0f, 14000.0f, 65, 30.0f, 900.0f, 38, 0.5f, 5.0f, 80, 0.5f,
                                              80.0f, 35, 0, 30, 25);
static const param_def_t TAMB[] = NOISE_TAB(82, 3000.0f, 15000.0f, 67, 60.0f, 2000.0f, 72, 0.5f, 8.0f, 42, 0.3f,
                                            40.0f, 65, 0, 35, 20);
static const param_def_t GUIRO[] = NOISE_TAB(72, 1000.0f, 9000.0f, 75, 80.0f, 1500.0f, 59, 0.5f, 6.0f, 94, 2.0f,
                                             200.0f, 90, 55, 20, 15);
static const param_def_t CABASA[] = NOISE_TAB(91, 3000.0f, 15000.0f, 58, 30.0f, 900.0f, 32, 0.5f, 5.0f, 55, 0.5f,
                                              60.0f, 45, 0, 45, 20);
static const param_def_t SNAP[] = NOISE_TAB(67, 800.0f, 5000.0f, 64, 20.0f, 600.0f, 59, 0.5f, 6.0f, 30, 0.2f, 20.0f,
                                            10, 0, 25, 15);
/* MODAL family: TUNE the first mode, DECAY its T60, PITCH the drop at the hit, CLICK the stick, TONE the upper
 * modes' level, DAMP how much sooner they die, SHAPE the mode ratios (between two sets per model), VARY */
#define MODAL_TAB(t, tl, th, d, dl, dh, p, c, tn, dm, sh)                                                         \
    {HZ("TUNE", t, tl, th), MS("DECAY", d, dl, dh), ST("PITCH", 0, 24, p), PCT("CLICK", c), PCT("TONE", tn),     \
     PCT("DAMP", dm), PCT("SHAPE", sh), PCT("VARY", 10)}
static const param_def_t LTOM[] = MODAL_TAB(45, 50.0f, 250.0f, 71, 80.0f, 3000.0f, 7, 25, 35, 45, 20);
static const param_def_t MTOM[] = MODAL_TAB(46, 70.0f, 350.0f, 66, 80.0f, 2500.0f, 7, 25, 35, 45, 20);
static const param_def_t HTOM[] = MODAL_TAB(52, 90.0f, 450.0f, 67, 60.0f, 2000.0f, 6, 25, 35, 45, 20);
static const param_def_t CONGA[] = MODAL_TAB(72, 150.0f, 600.0f, 62, 50.0f, 1500.0f, 3, 40, 30, 50, 30);
static const param_def_t BONGO[] = MODAL_TAB(65, 250.0f, 900.0f, 59, 40.0f, 1000.0f, 3, 45, 30, 50, 30);
static const param_def_t COWBELL[] = MODAL_TAB(55, 300.0f, 1200.0f, 64, 50.0f, 2000.0f, 0, 20, 60, 30, 30);
static const param_def_t CLAVE[] = MODAL_TAB(73, 1200.0f, 4000.0f, 65, 15.0f, 500.0f, 0, 25, 20, 40, 20);
static const param_def_t RIM[] = MODAL_TAB(67, 300.0f, 2000.0f, 62, 10.0f, 400.0f, 0, 60, 55, 30, 30);
static const param_def_t TIMBALE[] = MODAL_TAB(61, 200.0f, 900.0f, 77, 80.0f, 2500.0f, 2, 35, 45, 20, 30);
static const param_def_t WOODBL[] = MODAL_TAB(60, 400.0f, 2500.0f, 63, 15.0f, 500.0f, 1, 40, 25, 40, 20);
static const param_def_t TRIANGLE[] = MODAL_TAB(58, 600.0f, 3500.0f, 82, 200.0f, 6000.0f, 0, 15, 65, 25, 20);

const param_def_t *const KIT_TABLES[DRUM_COUNT] = {
    KICK, SNARE, CLAP, CHAT, OHAT, SHAKER, LTOM, MTOM, HTOM, CONGA, BONGO, COWBELL, CLAVE, RIM, TAMB, TIMBALE, GUIRO,
    CABASA, TRIANGLE, WOODBL, SNAP,
};

void kit_register(void)
{
    uint32_t m;
    for (m = 0; m < DRUM_COUNT; m++)
        params_register(PG_DRUM, m, KIT_TABLES[m], KIT_PARAMS);
}
