/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The PIANO engine: silent without its slots; the sizes it is given are pinned; every knob's ends, low and high
 * notes, soft and hard and random mixes at every rate stay finite and under full scale; in tune in every register
 * (the first partial on the note); the partials where the string's inharmonicity puts them (the table's B); the
 * two-stage decay (a fast first stage, the twin's long tail); velocity brightens; FELT darkens, rounds the onset and
 * shortens; AGE puts a key off, always the same way, different keys differently; HAMMER and PEDAL at 0 add nothing,
 * up they add the knock and the note-off's noise; the damper ends a note in the amp REL's time, the top has none; the
 * track's tuning turns a held note; no DC; six notes have a slot each, a seventh takes the oldest note's, a voice
 * the pool ended gives its slot up first; every knob changes the sound. */
#include <string.h>
#include "eng_probe.h"
#include "engines/piano.h"

void test_piano(void);

static piano_slot_t grv_tp_slots[GROOVE_PIANO_SLOTS];

static void plain(ectx_t *c)          /* the strings alone: no mix-ins, no drift */
{
    edefaults(c, PIANO_PARAMS, PIANO_NPARAMS);
    c->p[PNO_AGE] = 0;
    c->p[PNO_HAMMER] = 0;
    c->p[PNO_PEDAL] = 0;
}

static double lvl(uint32_t a, uint32_t w, double f) { return edb(emag(a, w, f, GROOVE_SR)); }
static double cents(double f, double ref) { return 1200.0 * log2(f / ref); }

static void t_tables(void)
{
    uint32_t tw;
    CHECK(PIANO_SLOT_BYTES == 200u && PIANO_MODES == 12u && piano_slots() == GROOVE_PIANO_SLOTS);
    CHECK(sizeof grv_tp_slots == 1200u);
    CHECK(fabs(piano_inharm(21.0f) / 6e-4 - 1.0) < 0.01 && fabs(piano_inharm(57.0f) / 2.5e-4 - 1.0) < 0.01);
    CHECK(fabs(piano_inharm(69.0f) / 6.5e-4 - 1.0) < 0.01 && fabs(piano_inharm(105.0f) / 1.5e-2 - 1.0) < 0.01);
    CHECK(piano_inharm(108.0f) > piano_inharm(105.0f) && piano_inharm(45.0f) < piano_inharm(21.0f));
    CHECK(fabs(piano_t60(21.0f) - 8.0) < 0.05 && fabs(piano_t60(69.0f) - 2.4) < 0.02 && piano_t60(108.0f) < 0.7f);
    CHECK(piano_partials(30.0f, &tw) == 10u && tw == 0u);
    CHECK(piano_partials(48.0f, &tw) == 8u && tw == 2u);
    CHECK(piano_partials(60.0f, &tw) == 6u && tw == 3u);
    CHECK(piano_partials(96.0f, &tw) == 4u && tw == 2u);
}

/* the first partial on the note in every register, and the upper ones where B says */
static void t_tune(void)
{
    static const uint8_t NOTES[7] = {28, 36, 48, 60, 72, 84, 100};
    uint32_t i, k, bad = 0;
    ectx_t c;
    plain(&c);
    for (i = 0; i < 7u; i++) {
        double f0 = ehz(NOTES[i]), B = piano_inharm((float)NOTES[i]), f, worst = 0.0;
        uint32_t w = NOTES[i] < 40u ? 16384u : 8192u, np = piano_partials((float)NOTES[i], 0);
        erun(ENG_PIANO, &c, NOTES[i], 100, 100000u, 3u * w, 0);
        if (NOTES[i] >= 29u) {        /* (below it the first partial is left out: piano.c) */
            f = efreq(2000u, w, f0, GROOVE_SR);
            if (fabs(cents(f, f0)) > 1.0)
                bad++, printf("  piano: note %u partial 1 %+.2f cents\n", NOTES[i], cents(f, f0));
        }
        for (k = 2; k <= (np < 6u ? np : 6u); k++) {
            double want = k * f0 * sqrt((1.0 + B * k * k) / (1.0 + B)), d;
            if (want > 0.4 * GROOVE_SR || emag(2000u, w, want, GROOVE_SR) < 1e-4)
                continue;
            d = cents(efreq(2000u, w, want, GROOVE_SR), want);
            worst = fabs(d) > worst ? fabs(d) : worst;
            if (fabs(d) > 2.0)
                bad++, printf("  piano: note %u partial %u %+.2f cents off the stiff string's\n", NOTES[i], k, d);
        }
        if (NOTES[i] == 60u) {        /* the sixth partial of middle C: ten cents over the harmonic */
            double h6 = cents(efreq(2000u, w, 6.0 * f0 * sqrt((1.0 + 36.0 * B) / (1.0 + B)), GROOVE_SR), 6.0 * f0);
            printf("  piano: middle C, B %.2e: partial 6 %+.1f cents over the harmonic; partials within %.2f cents\n",
                   B, h6, worst);
            CHECK(h6 > 7.0 && h6 < 13.0);
        }
    }
    CHECK(bad == 0u);
}

/* the two stages: the first partial falls fast, then the twin's tail takes over, three times slower */
static void t_decay(void)
{
    ectx_t c;
    double f0 = ehz(60), a, b, d, e;
    plain(&c);
    c.p[PNO_AGE] = 25;                /* (the twin a hair off: no beat inside these windows worth the name) */
    c.p[PNO_DECAY] = 19;              /* (x0.4: both stages inside three seconds; DECAY 0 is x0.16 since 0.2.23) */
    c.p[PNO_FELT] = 0;
    erun(ENG_PIANO, &c, 60, 100, 200000u, ECAP, 0);
    a = lvl(4410u, 4410u, f0);
    b = lvl(26470u, 4410u, f0);
    d = lvl(97058u, 4410u, f0);
    e = lvl(119117u, 4410u, f0);
    printf("  piano: the first partial falls %.1f dB in 0.5 s at first, %.1f dB in 0.5 s two seconds on (the tail at "
           "%.0f dB)\n", a - b, d - e, d);
    CHECK(a - b > 15.0 && d - e > 3.0 && a - b > 2.0 * (d - e) && d > -95.0);
    /* DECAY: the same strike rings longer */
    c.p[PNO_DECAY] = 100;
    erun(ENG_PIANO, &c, 60, 100, 200000u, 30000u, 0);
    CHECK(lvl(4410u, 4410u, f0) - lvl(26470u, 4410u, f0) < 0.3 * (a - b));
}

static double bright(const ectx_t *c, uint8_t note, uint8_t vel)   /* partial 3 over partial 1, dB, 50 ms in */
{
    double f0 = ehz(note), B = piano_inharm((float)note);
    erun(ENG_PIANO, c, note, vel, 100000u, 12000u, 0);
    return lvl(2205u, 4410u, 3.0 * f0 * sqrt((1.0 + 9.0 * B) / (1.0 + B))) - lvl(2205u, 4410u, f0);
}

static uint32_t rise(void)            /* frames to 90 % of the capture's first 50 ms peak */
{
    float pk = 0.0f;
    uint32_t i;
    for (i = 0; i < 2205u; i++)
        pk = fabsf(e_cap[i]) > pk ? fabsf(e_cap[i]) : pk;
    for (i = 0; i < 2205u; i++)
        if (fabsf(e_cap[i]) >= 0.9f * pk)
            break;
    return i;
}

static void t_felt_vel(void)
{
    ectx_t c;
    double soft, hard, bare, felt, f0 = ehz(48), d0, d1;
    uint32_t r0, r1;
    plain(&c);
    c.p[PNO_VEL] = 100;
    soft = bright(&c, 60, 30);
    hard = bright(&c, 60, 127);
    c.p[PNO_VEL] = 0;
    printf("  piano: partial 3 over 1: %.1f dB soft, %.1f dB hard (VEL 100); %.1f / %.1f at VEL 0\n", soft, hard,
           bright(&c, 60, 30), bright(&c, 60, 127));
    CHECK(hard > soft + 8.0 && fabs(bright(&c, 60, 30) - bright(&c, 60, 127)) < 0.1);
    plain(&c);
    c.p[PNO_FELT] = 0;
    bare = bright(&c, 60, 100);
    r0 = rise();
    c.p[PNO_FELT] = 100;
    felt = bright(&c, 60, 100);
    r1 = rise();
    printf("  piano: partial 3 over 1: %.1f dB bare, %.1f dB under the felt; 90 %% of the strike in %.1f / %.1f ms\n",
           bare, felt, r0 * 1000.0 / GROOVE_SR, r1 * 1000.0 / GROOVE_SR);
    CHECK(bare > felt + 12.0 && r1 > r0);
    /* .. and the felt shortens the ring (to 0.6 x: the first second's fall grows by 1 / 0.6) */
    c.p[PNO_FELT] = 0;
    erun(ENG_PIANO, &c, 48, 100, 200000u, 60000u, 0);
    d0 = lvl(8820u, 4410u, f0) - lvl(52940u, 4410u, f0);
    c.p[PNO_FELT] = 100;
    erun(ENG_PIANO, &c, 48, 100, 200000u, 60000u, 0);
    d1 = lvl(8820u, 4410u, f0) - lvl(52940u, 4410u, f0);
    printf("  piano: C3's first partial falls %.1f dB a second bare, %.1f dB under the felt\n", d0, d1);
    CHECK(d1 > 1.4 * d0 && d1 < 1.9 * d0);
}

static uint32_t swells(const ectx_t *c)   /* times middle C's first partial rises 0.5 dB from a tenth of a second
                                          * to the next, over 2.5 s */
{
    double was = 1e9, l;
    uint32_t i, n = 0;
    erun(ENG_PIANO, c, 60, 100, 200000u, ECAP, 0);
    for (i = 0; i < 25u; i++) {
        l = lvl(4410u + i * 4410u, 4410u, ehz(60));
        n += l > was + 0.5;
        was = l;
    }
    return n;
}

/* AGE: a key's own offset (the bass notes: no twin beats in the reading) */
static void t_age(void)
{
    static const uint8_t NOTES[5] = {30, 31, 32, 33, 34};
    double off[5], lo = 1e9, hi = -1e9;
    uint32_t i;
    ectx_t c;
    plain(&c);
    for (i = 0; i < 5u; i++) {
        erun(ENG_PIANO, &c, NOTES[i], 100, 100000u, 60000u, 0);
        CHECK(fabs(cents(efreq(2000u, 16384u, ehz(NOTES[i]), GROOVE_SR), ehz(NOTES[i]))) < 0.5);
    }
    c.p[PNO_AGE] = 100;
    for (i = 0; i < 5u; i++) {
        double again;
        erun(ENG_PIANO, &c, NOTES[i], 100, 100000u, 60000u, 0);
        off[i] = cents(efreq(2000u, 16384u, ehz(NOTES[i]), GROOVE_SR), ehz(NOTES[i]));
        erun(ENG_PIANO, &c, NOTES[i], 60, 100000u, 60000u, 0);   /* (another strike of the same key) */
        again = cents(efreq(2000u, 16384u, ehz(NOTES[i]), GROOVE_SR), ehz(NOTES[i]));
        CHECK(fabs(again - off[i]) < 0.05 && fabs(off[i]) < 9.7);   /* (AGE 100: +-9.6 cents since 0.2.23) */
        lo = off[i] < lo ? off[i] : lo;
        hi = off[i] > hi ? off[i] : hi;
    }
    printf("  piano: AGE 100: F#1 .. A#1 off by %+.1f %+.1f %+.1f %+.1f %+.1f cents, each the same on every strike\n",
           off[0], off[1], off[2], off[3], off[4]);
    CHECK(hi - lo > 1.0);
    /* .. and the unison beats: the first partial of middle C swells again as it dies (the twin twelve cents off);
     * on a young instrument it only falls */
    CHECK(swells(&c) >= 1u);
    c.p[PNO_AGE] = 0;
    CHECK(swells(&c) == 0u);
}

/* the mix-ins: nothing at 0; HAMMER's knock at the strike, PEDAL's noise after the key */
static void t_mixins(void)
{
    ectx_t c;
    double k0, k1, e;
    uint32_t i, off = 13248u, same = 1;
    estat_t s;
    static float ref[30000];
    plain(&c);
    c.p[PID_AENV + CH_REL] = 57;      /* (0.5.0: the amp REL sets the damper: 85 ms, a 25 ms damper) */
    erun(ENG_PIANO, &c, 96, 100, 100000u, 8000u, 0);
    k0 = lvl(0u, 2646u, 105.0);
    c.p[PNO_HAMMER] = 100;
    erun(ENG_PIANO, &c, 96, 100, 100000u, 8000u, 0);
    k1 = lvl(0u, 2646u, 105.0);
    printf("  piano: the case's 105 Hz in a C7's first 60 ms: %.0f dB at HAMMER 0, %.0f dB at 100\n", k0, k1);
    CHECK(k1 > k0 + 30.0 && k1 > -40.0);
    /* PEDAL 0: after the key and the damper (REL short) the voice is over, and exactly silent */
    c.p[PNO_HAMMER] = 0;
    s = erun(ENG_PIANO, &c, 60, 100, off, 30000u, 0);
    CHECK(s.ended && ems(off + 8820u, 4410u) == 0.0);
    for (i = 0; i < 30000u; i++)
        ref[i] = e_cap[i];
    c.p[PNO_PEDAL] = 100;
    erun(ENG_PIANO, &c, 60, 100, off, 30000u, 0);
    for (i = 0; i < off; i++)
        same &= ref[i] == e_cap[i];
    e = 10.0 * log10(ems(off + 441u, 4410u) + 1e-30);
    printf("  piano: PEDAL 100: the note-off's thud %.0f dB (rms, its first 100 ms); the same samples before it: %s\n",
           e, same ? "yes" : "no");
    CHECK(same && e > -50.0 && ems(off + 2205u, 2205u) > 0.0);
}

/* the damper (the amp REL's): its T60 is the first partial's's T60 in the middle; the top octave and a half has none */
static void t_damper(void)
{
    ectx_t c;
    double f0 = ehz(60), a, b, top;
    uint32_t off = 22016u;
    plain(&c);
    c.p[PID_AENV + CH_REL] = 89;      /* (0.5.0: REL 1,033 ms: a 300 ms damper in the middle) */
    erun(ENG_PIANO, &c, 60, 100, off, 44000u, 0);
    a = lvl(off + 441u, 1764u, f0);
    b = lvl(off + 7057u, 1764u, f0);
    printf("  piano: a 300 ms damper: middle C's first partial falls %.1f dB in 150 ms after the key (30.0 by its T60)\n",
           a - b);
    CHECK(a - b > 26.0 && a - b < 34.0);
    erun(ENG_PIANO, &c, 96, 100, off, 44000u, 0);
    top = lvl(off + 441u, 1764u, ehz(96)) - lvl(off + 7057u, 1764u, ehz(96));
    erun(ENG_PIANO, &c, 96, 100, 100000u, 44000u, 0);
    CHECK(fabs(top - (lvl(off + 441u, 1764u, ehz(96)) - lvl(off + 7057u, 1764u, ehz(96)))) < 0.5);   /* (no damper) */
    /* the bass strings take longer to stop */
    erun(ENG_PIANO, &c, 36, 100, off, 44000u, 0);
    CHECK(lvl(off + 2205u, 4410u, 2.0 * ehz(36)) - lvl(off + 8820u, 4410u, 2.0 * ehz(36)) < 0.7 * (a - b));
}

/* the track's tuning under a held note (the control hook): the partials turn there, the level kept */
static void t_retune(void)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0;
    ectx_t c;
    engine_note_t n;
    estat_t s = {0.0f, 0.0, 0.0, 0, 0, 0};
    double f0 = ehz(60), B = piano_inharm(60.0f), up = pow(2.0, 2.0 / 12.0), a, b;
    plain(&c);
    n = enote(&c, 60, 100, 0);
    engine_ops(ENG_PIANO)->note_on(st, &n);
    estep(ENG_PIANO, st, &n, &f, 13248u, &s, 200000u);
    n.pitch = 2.0f;
    estep(ENG_PIANO, st, &n, &f, 20000u, &s, 200000u);
    a = cents(efreq(15000u, 8192u, f0 * up, GROOVE_SR), f0 * up);
    b = cents(efreq(15000u, 8192u, 3.0 * f0 * up * sqrt((1.0 + 9.0 * B) / (1.0 + B)), GROOVE_SR),
              3.0 * f0 * up * sqrt((1.0 + 9.0 * B) / (1.0 + B)));
    printf("  piano: PITCH +2 under a held middle C: partial 1 %+.2f cents, partial 3 %+.2f cents off the new one\n",
           a, b);
    CHECK(fabs(a) < 1.0 && fabs(b) < 2.0 && lvl(15000u, 8192u, f0 * up) > lvl(4000u, 8192u, f0) - 6.0 && !s.bad);
}

static void t_dc(void)
{
    ectx_t c;
    double m = 0.0;
    uint32_t i;
    estat_t s;
    edefaults(&c, PIANO_PARAMS, PIANO_NPARAMS);
    c.p[PNO_HAMMER] = 100;
    c.p[PNO_PEDAL] = 100;
    s = erun(ENG_PIANO, &c, 45, 127, 13248u, 44000u, 0);
    for (i = 0; i < 44000u; i++)
        m += e_cap[i];
    CHECK(fabs(m / 44000.0) < 0.002 * s.peak && !s.bad);
}

/* the slots: six notes one each; a seventh takes the oldest note's; a voice the pool stopped rendering gives its
 * slot up before any that sounds; a voice that rang out frees its own */
static void t_slots(void)
{
    static uint32_t st[8][ENGINE_VOICE_BYTES / 4u];
    const engine_ops_t *ops = engine_ops(ENG_PIANO);
    float b[GROOVE_CTL];
    uint32_t i, k, t, live = 0;
    ectx_t c;
    engine_note_t n;
    plain(&c);
    piano_attach(grv_tp_slots, sizeof grv_tp_slots);
    memset(st, 0, sizeof st);
    for (i = 0; i < 6u; i++) {
        n = enote(&c, (uint8_t)(48u + 3u * i), 100, 0);
        ops->note_on(st[i], &n);
        for (k = 0; k <= i; k++)
            ops->render(st[k], b, GROOVE_CTL);
    }
    for (i = 0; i < 6u; i++)
        live += piano_voice_modes(st[i]) > 0u;
    CHECK(live == 6u);
    n = enote(&c, 72, 100, 0);
    ops->note_on(st[6], &n);          /* none free, none stale: the oldest note's */
    CHECK(piano_voice_modes(st[0]) == 0u && piano_voice_modes(st[6]) > 0u && piano_voice_modes(st[1]) > 0u);
    CHECK(ops->render(st[0], b, GROOVE_CTL) == 0);
    for (t = 0; t < 40u; t++)         /* voice 3 is no longer rendered (the pool ended it); the rest are */
        for (k = 1; k < 7u; k++)
            if (k != 3u)
                ops->render(st[k], b, GROOVE_CTL);
    n = enote(&c, 74, 100, 0);
    ops->note_on(st[7], &n);
    CHECK(piano_voice_modes(st[3]) == 0u && piano_voice_modes(st[7]) > 0u);
    for (k = 1; k < 8u; k++)
        CHECK(k == 3u || piano_voice_modes(st[k]) > 0u);
    /* voice 1 let go with a short damper: it rings out and frees its slot; the next note takes that one */
    ops->note_off(st[1]);             /* (its damper was the strike's: the default) */
    for (t = 0; t < 2000u && ops->render(st[1], b, GROOVE_CTL); t++)
        for (k = 2; k < 8u; k++)
            if (k != 3u)
                ops->render(st[k], b, GROOVE_CTL);
    CHECK(t < 2000u && piano_voice_modes(st[1]) == 0u);
    n = enote(&c, 76, 100, 0);
    ops->note_on(st[0], &n);
    live = 0;
    for (k = 0; k < 8u; k++)
        live += piano_voice_modes(st[k]) > 0u;
    CHECK(live == 6u && piano_voice_modes(st[0]) > 0u && piano_voice_modes(st[2]) > 0u);
}

void test_piano(void)
{
    ectx_t c;
    estat_t s;
    edefaults(&c, PIANO_PARAMS, PIANO_NPARAMS);
    piano_attach(0, 0);               /* no slots: silent, and over at once */
    s = erun(ENG_PIANO, &c, 60, 100, 4000u, 8000u, 0);
    CHECK(s.peak == 0.0f && s.ended && piano_slots() == 0u);
    piano_attach(grv_tp_slots, sizeof grv_tp_slots);
    t_tables();
    t_tune();
    t_decay();
    t_felt_vel();
    t_age();
    t_mixins();
    t_damper();
    t_retune();
    t_dc();
    t_slots();
    piano_attach(grv_tp_slots, sizeof grv_tp_slots);
    eextremes("piano", ENG_PIANO, PIANO_PARAMS, PIANO_NPARAMS, 0, 0u);
    eaudible("piano", ENG_PIANO, PIANO_PARAMS, PIANO_NPARAMS, 60, 0u, 0);
    /* a note ends: let go, it is over inside the damper's time and a little (the defaults) */
    edefaults(&c, PIANO_PARAMS, PIANO_NPARAMS);
    s = erun(ENG_PIANO, &c, 60, 100, 13248u, 60000u, 0);
    CHECK(s.ended && s.frames < 13248u + 30000u);
}
