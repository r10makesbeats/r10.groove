/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Live chords and the live arp (docs/DESIGN.md § Live chords and arp): each chord type's notes in a few scales, the
 * voicings and inversions; the arp's order in every mode, its octaves, gate, swing, latch and clocks (the render's
 * events); live record of what is heard (a chord onto its step, arp notes one by one, a fast arp as the step's own
 * arp); the keys through the control map */
#include "t.h"
#include "fixture.h"
#include "seq/live.h"
#include "engines/strings.h"
#include "plat.h"

static int notes_are(const uint8_t *got, uint32_t n, const uint8_t *want, uint32_t wn)
{
    uint32_t i;
    if (n != wn)
        return 0;
    for (i = 0; i < n; i++)
        if (got[i] != want[i])
            return 0;
    return 1;
}

static int chord_is(uint32_t root, const uint8_t *want, uint32_t wn)
{
    uint8_t o[LIVE_CHORD_MAX];
    uint32_t n = live_chord(&F_prj, 2, (int32_t)root, o);
    if (!notes_are(o, n, want, wn))
        printf("  chord of %u: %u notes %u %u %u %u %u %u\n", root, n, o[0], n > 1 ? o[1] : 0, n > 2 ? o[2] : 0,
               n > 3 ? o[3] : 0, n > 4 ? o[4] : 0, n > 5 ? o[5] : 0);
    return notes_are(o, n, want, wn);
}

static void chords(void)
{
    project_live_t *L = &F_prj.live[2];
    fx_reset();
    /* OFF: the note alone; a KIT ignores CHORD */
    {
        static const uint8_t ONE[] = {60};
        uint8_t o[LIVE_CHORD_MAX];
        CHECK(chord_is(60, ONE, 1));
        F_prj.live[0].chord = CHD_MAJ7;
        CHECK(live_chord(&F_prj, 0, 60, o) == 1 && o[0] == 60);
    }
    /* IN KEY: stacked thirds of the scale. C major: C, Dm, G7, Cmaj9 (0.4.2: with its 5th) */
    F_prj.scale = SCALE_MAJOR, F_prj.root = 0;
    L->chord = CHD_TRIAD;
    {
        static const uint8_t C[] = {60, 64, 67}, DM[] = {62, 65, 69}, BDIM[] = {59, 62, 65};
        CHECK(chord_is(60, C, 3) && chord_is(62, DM, 3) && chord_is(59, BDIM, 3));
    }
    L->chord = CHD_7TH;
    {
        static const uint8_t G7[] = {67, 71, 74, 77}, CM7[] = {60, 64, 67, 71};
        CHECK(chord_is(67, G7, 4) && chord_is(60, CM7, 4));
    }
    L->chord = CHD_9TH;
    {
        static const uint8_t C9[] = {60, 64, 67, 71, 74}, D9[] = {62, 65, 69, 72, 76};
        CHECK(chord_is(60, C9, 5) && chord_is(62, D9, 5));
    }
    /* 11TH (0.4.2): the six stacked thirds; on a major third under a perfect 11th (I, V) the third is left out
     * (Dm11 whole; F's 11th is the scale's B, a sharp 11: whole) */
    L->chord = CHD_11TH;
    {
        static const uint8_t C11[] = {60, 67, 71, 74, 77}, D11[] = {62, 65, 69, 72, 76, 79};
        static const uint8_t F11[] = {65, 69, 72, 76, 79, 83}, G11[] = {67, 74, 77, 81, 84};
        CHECK(chord_is(60, C11, 5) && chord_is(62, D11, 6) && chord_is(65, F11, 6) && chord_is(67, G11, 5));
    }
    /* 13TH: root 3rd 5th 7th 9th 13th (the 11th left out) */
    L->chord = CHD_13TH;
    {
        static const uint8_t C13[] = {60, 64, 67, 71, 74, 81}, G13[] = {67, 71, 74, 77, 81, 88};
        static const uint8_t D13[] = {62, 65, 69, 72, 76, 83};
        CHECK(chord_is(60, C13, 6) && chord_is(67, G13, 6) && chord_is(62, D13, 6));
    }
    /* A minor: Am, Bm7b5, and E minor's on G: G B D */
    F_prj.scale = SCALE_MINOR, F_prj.root = 9;
    L->chord = CHD_TRIAD;
    {
        static const uint8_t AM[] = {57, 60, 64}, G[] = {55, 59, 62};
        CHECK(chord_is(57, AM, 3) && chord_is(55, G, 3));
    }
    L->chord = CHD_7TH;
    {
        static const uint8_t BM7B5[] = {59, 62, 65, 69};
        CHECK(chord_is(59, BM7B5, 4));
    }
    /* a pentatonic stacks in its parent: A minor pentatonic's C is a C major triad (not C D G) */
    F_prj.scale = SCALE_MINPENTA;
    L->chord = CHD_TRIAD;
    {
        static const uint8_t C[] = {60, 64, 67};
        CHECK(chord_is(60, C, 3));
    }
    /* no scale: the major family on every key */
    F_prj.scale = SCALE_OFF;
    {
        static const uint8_t DB[] = {61, 65, 68}, DB7[] = {61, 65, 68, 72}, DB9[] = {61, 65, 68, 72, 75};
        static const uint8_t DB11[] = {61, 68, 72, 75, 78}, DB13[] = {61, 65, 68, 72, 75, 82};
        CHECK(chord_is(61, DB, 3));
        L->chord = CHD_7TH;
        CHECK(chord_is(61, DB7, 4));
        L->chord = CHD_9TH;
        CHECK(chord_is(61, DB9, 5));
        L->chord = CHD_11TH;
        CHECK(chord_is(61, DB11, 5));
        L->chord = CHD_13TH;
        CHECK(chord_is(61, DB13, 6));
    }
    /* SHAPES: the same on any key, whatever the scale */
    F_prj.scale = SCALE_DORIAN, F_prj.root = 2;
    {
        static const struct { uint8_t type, n, notes[LIVE_CHORD_MAX]; } S[] = {
            {CHD_MAJ, 3, {60, 64, 67}},      {CHD_MIN, 3, {60, 63, 67}},      {CHD_MAJ7, 4, {60, 64, 67, 71}},
            {CHD_MIN7, 4, {60, 63, 67, 70}}, {CHD_DOM7, 4, {60, 64, 67, 70}}, {CHD_MIN9, 5, {60, 63, 67, 70, 74}},
            {CHD_SUS2, 3, {60, 62, 67}},     {CHD_SUS4, 3, {60, 65, 67}},     {CHD_POWER, 3, {60, 67, 72}},
            {CHD_OCT, 2, {60, 72}},
            /* 0.4.2 */
            {CHD_ADD9, 4, {60, 64, 67, 74}},          {CHD_MADD9, 4, {60, 63, 67, 74}},
            {CHD_6, 4, {60, 64, 67, 69}},             {CHD_MIN6, 4, {60, 63, 67, 69}},
            {CHD_MAJ9, 5, {60, 64, 67, 71, 74}},      {CHD_DOM9, 5, {60, 64, 67, 70, 74}},
            {CHD_DOM11, 5, {60, 67, 70, 74, 77}},     {CHD_MIN11, 6, {60, 63, 67, 70, 74, 77}},
            {CHD_MAJ13, 6, {60, 64, 67, 71, 74, 81}}, {CHD_DOM13, 6, {60, 64, 67, 70, 74, 81}},
            {CHD_MIN13, 6, {60, 63, 67, 70, 74, 81}}};
        uint32_t i, k, seen = 1u << CHD_OFF | 1u << CHD_TRIAD | 1u << CHD_7TH | 1u << CHD_9TH | 1u << CHD_11TH
                              | 1u << CHD_13TH;
        for (i = 0; i < sizeof S / sizeof S[0]; i++) {
            uint8_t up[LIVE_CHORD_MAX];
            for (k = 0; k < LIVE_CHORD_MAX; k++)
                up[k] = (uint8_t)(S[i].notes[k] + 1);
            L->chord = S[i].type;
            seen |= 1u << S[i].type;
            CHECK(chord_is(60, S[i].notes, S[i].n));
            CHECK(chord_is(61, up, S[i].n));
            /* NOTES 1..6: the first of them from the root up; past the chord's own count: all of it */
            for (k = 1; k <= LIVE_NOTES_MAX; k++) {
                live_set_notes(L, k);
                CHECK(live_notes(L) == k && live_voicing(L) == CV_CLOSE);
                CHECK(chord_is(60, S[i].notes, k < S[i].n ? k : S[i].n));
            }
        }
        CHECK(seen == (1u << CHD_COUNT) - 1u && CHD_COUNT == 27u);   /* (every chord has its row here or above) */
        /* the stored ids up to 0.4.1 mean what they did */
        CHECK(CHD_TRIAD == 1 && CHD_9TH == 3 && CHD_MAJ == 4 && CHD_MIN9 == 9 && CHD_OCT == 13 && CHD_11TH == 14);
    }
    /* NOTES comes before INVERT and VOICING: the first three of Cm11 (C Eb G), then turned; NOTES 1 is the root,
     * the bass note, whatever the chord; in key too. NOTES sits in VOICING's byte without touching it */
    {
        static const uint8_t I1[] = {63, 67, 72}, SP[] = {60, 67, 75}, ROOT[] = {60}, G3[] = {67, 71, 74};
        static const uint8_t SP6[] = {60, 67, 74, 75, 82, 89};   /* C Eb G Bb D F: the 2nd, 4th and 6th up */
        L->chord = CHD_MIN11;
        live_set_notes(L, 3);
        L->invert = 1;
        CHECK(chord_is(60, I1, 3));
        L->invert = 0;
        live_set_voicing(L, CV_SPREAD);
        CHECK(chord_is(60, SP, 3) && live_notes(L) == 3u && live_voicing(L) == CV_SPREAD);
        live_set_notes(L, 6);
        CHECK(chord_is(60, SP6, 6) && L->voicing == CV_SPREAD);   /* (all six: the byte as it always was) */
        live_set_voicing(L, CV_CLOSE);
        live_set_notes(L, 1);
        CHECK(chord_is(60, ROOT, 1) && project_valid(&F_prj));
        L->chord = CHD_13TH, F_prj.scale = SCALE_MAJOR, F_prj.root = 0;
        live_set_notes(L, 3);
        CHECK(chord_is(67, G3, 3));
        live_set_notes(L, 6);
        CHECK(L->voicing == 0u);
        L->voicing = 0x60;            /* (seven notes left out: no such NOTES) */
        CHECK(!project_valid(&F_prj));
        L->voicing = 0;
        F_prj.scale = SCALE_DORIAN, F_prj.root = 2;
    }
    /* INVERT: + the lowest up an octave per step, - the highest down; an inverted OCT folds onto itself */
    L->chord = CHD_MAJ;
    {
        static const uint8_t I1[] = {64, 67, 72}, I2[] = {67, 72, 76}, M1[] = {55, 60, 64}, M3[] = {48, 52, 55};
        static const uint8_t O1[] = {72};
        L->invert = 1;
        CHECK(chord_is(60, I1, 3));
        L->invert = 2;
        CHECK(chord_is(60, I2, 3));
        L->invert = -1;
        CHECK(chord_is(60, M1, 3));
        L->invert = -3;
        CHECK(chord_is(60, M3, 3));
        L->chord = CHD_OCT, L->invert = 1;
        CHECK(chord_is(60, O1, 1));
        L->invert = 0;
    }
    /* VOICING: SPREAD the 2nd and 4th up an octave, DROP the second from the top down */
    L->chord = CHD_MAJ7;
    {
        static const uint8_t SP[] = {60, 67, 76, 83}, DR[] = {55, 60, 64, 71}, SP3[] = {60, 67, 76};
        static const uint8_t D1[] = {59, 64, 67, 72};   /* the first inversion E G B C, its B dropped */
        L->voicing = CV_SPREAD;
        CHECK(chord_is(60, SP, 4));
        L->voicing = CV_DROP;
        CHECK(chord_is(60, DR, 4));
        L->invert = 1;
        CHECK(chord_is(60, D1, 4));
        L->invert = 0;
        L->chord = CHD_MAJ, L->voicing = CV_SPREAD;
        CHECK(chord_is(60, SP3, 3));
    }
    /* the top of MIDI's range folds down by octaves */
    L->chord = CHD_MAJ, L->voicing = CV_CLOSE;
    {
        static const uint8_t TOP[] = {116, 119, 124};   /* 124 128 131: the two past 127 an octave down */
        CHECK(chord_is(124, TOP, 3));
    }
}

/* the arp's note-ons on a lane since event e0: their notes and frames */
static uint32_t arp_ons(uint32_t e0, uint32_t lane, uint8_t *note, uint32_t *t, uint32_t max)
{
    uint32_t i, k = 0;
    for (i = e0; i < F_nev && k < max; i++)
        if (F_ev[i].e.type == EV_NOTE_ON && F_ev[i].e.lane == lane) {
            note[k] = F_ev[i].e.note;
            t[k++] = F_ev[i].t;
        }
    return k;
}

static void hold(uint32_t t, const uint8_t *nt, uint32_t n, uint32_t vel)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        seq_live_arp(&F_core.seq, t, nt[i], vel);
}

static void arp_modes(void)
{
    static const uint8_t HELD[3] = {64, 60, 67};   /* as played: E C G */
    static const struct { uint8_t mode, oct, n, want[8]; } M[] = {
        {ARP_UP, 1, 7, {60, 64, 67, 60, 64, 67, 60}},
        {ARP_DOWN, 1, 7, {67, 64, 60, 67, 64, 60, 67}},
        {ARP_UPDOWN, 1, 8, {60, 64, 67, 64, 60, 64, 67, 64}},
        {ARP_ORDER, 1, 7, {64, 60, 67, 64, 60, 67, 64}},
        {ARP_UP, 2, 8, {60, 64, 67, 72, 76, 79, 60, 64}},
        {ARP_DOWN, 2, 7, {79, 76, 72, 67, 64, 60, 79}},
        {ARP_ORDER, 3, 8, {64, 60, 67, 76, 72, 79, 88, 84}}};
    uint8_t note[16];
    uint32_t at[16], i, k, n;
    float spp;
    for (i = 0; i < sizeof M / sizeof M[0]; i++) {
        fx_reset();
        F_prj.live[2].arp = LA_ON, F_prj.live[2].mode = M[i].mode, F_prj.live[2].oct = M[i].oct;
        F_prj.live[2].rate = AR_16;
        spp = fx_spp();
        hold(2, HELD, 3, 90);
        fx_run((uint32_t)((float)M[i].n * spp - 0.5f * spp), 256);
        n = arp_ons(0, 2, note, at, 16);
        CHECK(n == M[i].n && notes_are(note, n, M[i].want, M[i].n));
        if (n != M[i].n || !notes_are(note, n, M[i].want, M[i].n))
            printf("  arp mode %u oct %u: %u notes, %u %u %u %u %u %u\n", M[i].mode, M[i].oct, n, note[0], note[1],
                   note[2], note[3], note[4], note[5]);
        /* stopped: its own clock at the tempo, the first note at once, a 1/16 a step apart */
        CHECK(n && at[0] < 256u);
        for (k = 1; k < n; k++)
            CHECK_NEAR((float)(at[k] - at[0]), (float)k * spp, 2.0f);
    }
    /* RANDOM: every note one of the held, from its own dice (the pattern's run still repeats) */
    fx_reset();
    F_prj.live[2].arp = LA_ON, F_prj.live[2].mode = ARP_RANDOM;
    hold(2, HELD, 3, 90);
    {
        uint32_t seed = F_core.seq.rng, hit[3] = {0, 0, 0};
        fx_run((uint32_t)(15.5f * fx_spp()), 256);
        n = arp_ons(0, 2, note, at, 16);
        CHECK(n == 16u && F_core.seq.rng == seed);
        for (k = 0; k < n; k++) {
            CHECK(note[k] == 60 || note[k] == 64 || note[k] == 67);
            hit[note[k] == 60 ? 0 : note[k] == 64 ? 1 : 2]++;
        }
        CHECK(hit[0] && hit[1] && hit[2]);
    }
}

static void arp_timing(void)
{
    static const uint8_t TWO[2] = {60, 64};
    uint8_t note[32];
    uint32_t at[32], n, i;
    float spp;
    /* the rates, stopped: 1/4 1/8 1/8T 1/16T 1/32 apart */
    {
        static const struct { uint8_t rate; float steps; } R[] = {
            {AR_4, 4.0f}, {AR_8, 2.0f}, {AR_8T, 4.0f / 3.0f}, {AR_16T, 2.0f / 3.0f}, {AR_32, 0.5f}};
        for (i = 0; i < sizeof R / sizeof R[0]; i++) {
            fx_reset();
            F_prj.live[2].arp = LA_ON, F_prj.live[2].rate = R[i].rate;
            spp = fx_spp();
            hold(2, TWO, 2, 100);
            fx_run((uint32_t)(R[i].steps * 4.5f * spp), 256);
            n = arp_ons(0, 2, note, at, 32);
            CHECK(n == 5u);
            CHECK(n >= 5u && note[0] == 60 && note[1] == 64 && note[2] == 60);
            CHECK(n >= 5u && at[4] - at[0] >= (uint32_t)(4.0f * R[i].steps * spp) - 3u
                  && at[4] - at[0] <= (uint32_t)(4.0f * R[i].steps * spp) + 3u);
        }
    }
    /* GATE: the note-off that share of its slot later; 100 %: legato, after the next note's on */
    fx_reset();
    F_prj.live[2].arp = LA_ON, F_prj.live[2].gate = 25;
    spp = fx_spp();
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(2.5f * spp), 256);
    {
        const fx_ev_t *on = fx_nth(EV_NOTE_ON, 2, 1), *off = fx_nth(EV_NOTE_OFF, 2, 1);
        CHECK(on && off && off->e.note == on->e.note);
        CHECK(on && off && (float)(off->t - on->t) > 0.25f * spp - 2.0f && (float)(off->t - on->t) < 0.25f * spp + 2.0f);
    }
    fx_reset();
    F_prj.live[2].arp = LA_ON, F_prj.live[2].gate = 100;
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(2.5f * fx_spp()), 256);
    {
        const fx_ev_t *on1 = fx_nth(EV_NOTE_ON, 2, 1), *off0 = fx_nth(EV_NOTE_OFF, 2, 0);
        CHECK(on1 && off0 && off0->t >= on1->t && off0->t <= on1->t + 2u && off0->e.note == 60);
    }
    /* the velocity: the key's (KEY VEL FIXED gives every key LEVEL: the control map's) */
    CHECK(fx_nth(EV_NOTE_ON, 2, 0)->e.vel == 100u);

    /* playing: on the grid. The first note at once, the next on the next 16th at least half a note later; the
     * off-beat 16ths take the track's swing, as the steps do */
    fx_reset();
    F_prj.live[2].arp = LA_ON;
    fx_pat()->trk[2].swing = 75;
    fx_play();
    spp = fx_spp();
    fx_run((uint32_t)(3.3f * spp), 256);            /* 30 % into step 3 */
    hold(2, TWO, 2, 100);
    {
        uint32_t e0 = F_nev, k;
        fx_run((uint32_t)(5.0f * spp), 256);
        n = arp_ons(e0, 2, note, at, 32);
        CHECK(n == 6u);
        CHECK(at[0] - (uint32_t)(3.3f * spp) < 300u);   /* at once (the next block) */
        /* steps 4 5 6 7 8: even on the grid, odd half a step late (swing 75) */
        for (k = 1; k < n; k++) {
            float want = (float)(3u + k) * spp + ((3u + k) & 1u ? 0.5f * spp : 0.0f);
            CHECK_NEAR((float)at[k], want, 2.0f);
        }
    }
    /* stopped again: its own clock, still a step apart */
    fx_play();
    {
        uint32_t e0 = F_nev;
        fx_run((uint32_t)(4.0f * spp), 256);
        n = arp_ons(e0, 2, note, at, 32);
        CHECK(n >= 3u && n <= 5u);
        for (i = 2; i < n; i++)
            CHECK_NEAR((float)(at[i] - at[i - 1u]), spp, 2.0f);
    }
}

static void arp_latch(void)
{
    static const uint8_t TWO[2] = {60, 64}, G = 67;
    uint8_t note[32];
    uint32_t at[32], n, e0, i;
    float spp;
    /* ARP ON: letting go stops it */
    fx_reset();
    F_prj.live[2].arp = LA_ON;
    spp = fx_spp();
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(1.5f * spp), 256);
    hold(2, TWO, 2, 0);
    e0 = F_nev;
    fx_run((uint32_t)(4.0f * spp), 256);
    CHECK(arp_ons(e0, 2, note, at, 32) == 0u && F_core.seq.arp[2].n == 0u);
    /* LATCH: it runs on after the keys go; the next keys replace the notes (from the start) */
    F_prj.live[2].arp = LA_LATCH;
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(1.5f * spp), 256);
    hold(2, TWO, 2, 0);
    e0 = F_nev;
    fx_run((uint32_t)(4.0f * spp), 256);
    n = arp_ons(e0, 2, note, at, 32);
    CHECK(n == 4u && F_core.seq.arp[2].n == 2u && !F_core.seq.arp[2].held);
    hold(2, &G, 1, 100);
    e0 = F_nev;
    fx_run((uint32_t)(3.5f * spp), 256);
    n = arp_ons(e0, 2, note, at, 32);
    CHECK(n == 4u);
    for (i = 0; i < n; i++)
        CHECK(note[i] == 67);
    /* a second key while one is held adds to it (no restart) */
    hold(2, TWO, 1, 100);
    fx_run((uint32_t)(2.0f * spp), 256);
    CHECK(F_core.seq.arp[2].n == 2u && F_core.seq.arp[2].held == 2u);
    /* LATCH off: what it kept goes once no key holds it */
    hold(2, &G, 1, 0);
    hold(2, TWO, 1, 0);
    fx_run(256, 256);
    CHECK(F_core.seq.arp[2].n == 2u);
    F_prj.live[2].arp = LA_ON;
    fx_run(256, 256);
    CHECK(F_core.seq.arp[2].n == 0u);
    /* ARP OFF stops it, a KIT never runs one */
    F_prj.live[2].arp = LA_ON;
    hold(2, TWO, 2, 100);
    fx_run(512, 256);
    CHECK(F_core.seq.arp[2].n == 2u);
    F_prj.live[2].arp = LA_OFF;
    e0 = F_nev;
    fx_run((uint32_t)(3.0f * spp), 256);
    CHECK(F_core.seq.arp[2].n == 0u && arp_ons(e0, 2, note, at, 32) == 0u);
    F_prj.live[0].arp = LA_ON;
    core_live_arp(&F_core, 0, 36, 100);
    fx_run(512, 256);
    CHECK(F_core.seq.arp[0].n == 0u && fx_count(EV_NOTE_ON, 0) == 0u);
}

static void record(void)
{
    static const uint8_t TWO[2] = {60, 64};
    pattern_t *p;
    float spp;
    uint32_t s;
    /* slow (1/16): each arp note onto its own step, at GATE's length, no step arp */
    fx_reset();
    p = fx_pat();
    F_prj.live[2].arp = LA_ON, F_prj.live[2].gate = 50;
    core_set_rec(&F_core, 1);
    fx_play();
    spp = fx_spp();
    fx_run((uint32_t)(1.9f * spp), 256);            /* just before step 2 */
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(4.6f * spp), 256);            /* at once (step 2), then on steps 3 4 5 6 */
    hold(2, TWO, 2, 0);
    CHECK(core_record_arps(&F_core) == 5u);
    for (s = 2; s <= 6; s++)
        CHECK((p->mel[2][s].flags & SF_TRIG) && p->mel[2][s].arp == 0u && p->mel[2][s].len == 4u
              && p->note[2][s][0] == (s & 1u ? 64 : 60) && p->note[2][s][1] == GROOVE_NOTE_NONE);
    CHECK(!(p->mel[2][7].flags & SF_TRIG) && !(p->mel[2][1].flags & SF_TRIG));
    /* not recording: nothing goes in (the render keeps no notes for it) */
    core_set_rec(&F_core, 0);
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(3.0f * spp), 256);
    hold(2, TWO, 2, 0);
    CHECK(core_record_arps(&F_core) == 0u);

    /* fast (1/32): one step with its own arp, the held notes its chord, UP x2, as long as the run */
    fx_reset();
    p = fx_pat();
    F_prj.live[2].arp = LA_ON, F_prj.live[2].rate = AR_32;
    core_set_rec(&F_core, 1);
    fx_play();
    spp = fx_spp();
    fx_run((uint32_t)(4.0f * spp), 256);
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(4.0f * spp), 256);
    hold(2, TWO, 2, 0);
    core_record_arps(&F_core);
    CHECK((p->mel[2][4].flags & SF_TRIG) && ARP_MODE(p->mel[2][4].arp) == ARP_UP && ARP_RATE(p->mel[2][4].arp) == 1u);
    CHECK(p->note[2][4][0] == 60 && p->note[2][4][1] == 64 && p->note[2][4][2] == GROOVE_NOTE_NONE);
    CHECK(p->mel[2][4].len >= 28u && p->mel[2][4].len <= 36u);   /* about 4 steps */
    for (s = 5; s < 9; s++)
        CHECK(!(p->mel[2][s].flags & SF_TRIG));
    /* .. and it plays back the same: 60 64 60 64 .. 2 a step from step 4 */
    {
        uint8_t note[16];
        uint32_t at[16], n, e0, k;
        core_set_rec(&F_core, 0);
        fx_play();
        fx_run(512, 256);
        fx_play();
        e0 = F_nev;
        fx_run((uint32_t)(6.0f * spp), 256);
        n = arp_ons(e0, 2, note, at, 16);
        CHECK(n >= 4u && note[0] == 60 && note[1] == 64 && note[2] == 60 && note[3] == 64);
        for (k = 1; k < n && k < 4u; k++)
            CHECK_NEAR((float)(at[k] - at[k - 1u]), 0.5f * spp, 2.0f);
    }
    /* 1/16T with OCTAVES 2 and DOWN: x1.5, the chord filled an octave up */
    fx_reset();
    p = fx_pat();
    F_prj.live[2].arp = LA_ON, F_prj.live[2].rate = AR_16T, F_prj.live[2].mode = ARP_DOWN, F_prj.live[2].oct = 2;
    core_set_rec(&F_core, 1);
    fx_play();
    spp = fx_spp();
    fx_run((uint32_t)(2.0f * spp), 256);
    hold(2, TWO, 2, 100);
    fx_run((uint32_t)(2.0f * spp), 256);
    core_record_arps(&F_core);
    CHECK(ARP_MODE(p->mel[2][2].arp) == ARP_DOWN && ARP_RATE(p->mel[2][2].arp) == ARP_RATE_X1_5);
    CHECK(p->note[2][2][0] == 60 && p->note[2][2][1] == 64 && p->note[2][2][2] == 72 && p->note[2][2][3] == 76);
}

static void keys(void)
{
    static nav_t NV;
    nav_t *N = &NV;
    pattern_t *p;
    uint32_t i, ms = 0;
    fx_reset();
    p = fx_pat();
    nav_init(N, &F_core);
    nav_turn(N, EN_ALGO, 2);          /* track 3 (KEYS) */
    nav_buttons(N, 1u << B_SEQ);
    nav_buttons(N, 0);
    CHECK(!N->stepmode);
    /* CHORD MIN7 from the ARP page's CHORD bank (its first): K1, in the list's order */
    nav_buttons(N, 1u << B_ARP);
    nav_buttons(N, 0);
    {
        nav_cell_t c[4];
        nav_cells(N, c);
        CHECK(c[0].label[0] == 'C' && c[1].label[0] == 'N' && c[2].label[0] == 'V' && c[3].label[0] == 'I');
    }
    nav_turn(N, EN_K1, (int32_t)nav_chord_order(CHD_MIN7));
    CHECK(F_prj.live[2].chord == CHD_MIN7 && N->pick_on);
    /* a key sounds the chord (4 live notes), its let-go all four off */
    {
        uint8_t w0 = F_core.seq.live_w;
        nav_key(N, 7, 1, 90, ms += 10);   /* C4 */
        CHECK((uint8_t)(F_core.seq.live_w - w0) == 4u && F_prj.trk[2].note == 60u);
        CHECK(N->live_chord[0] == 60 && N->live_chord[1] == 63 && N->live_chord[2] == 67 && N->live_chord[3] == 70);
        nav_key(N, 7, 0, 0, ms += 10);
        CHECK((uint8_t)(F_core.seq.live_w - w0) == 8u);
    }
    /* recording: the chord onto the step */
    nav_buttons(N, 1u << B_PLAY);
    nav_buttons(N, 0);
    nav_buttons(N, 1u << B_REC);
    nav_buttons(N, 0);
    fx_run((uint32_t)(5.0f * fx_spp()), 256);
    nav_key(N, 7, 1, 90, ms += 10);
    fx_run((uint32_t)(1.0f * fx_spp()), 256);
    nav_key(N, 7, 0, 0, ms += 10);
    CHECK((p->mel[2][5].flags & SF_TRIG) && p->note[2][5][0] == 60 && p->note[2][5][1] == 63
          && p->note[2][5][2] == 67 && p->note[2][5][3] == 70);
    /* ARP on (the ARP bank's K1): the key's chord goes into the arp, not out as notes; nav_frame records its notes */
    nav_turn(N, EN_SELECT, 2);
    nav_turn(N, EN_K1, 1);
    CHECK(F_prj.live[2].arp == LA_ON);
    F_prj.perf.key_vel = KV_FIXED, F_prj.perf.key_lvl = 70;
    nav_key(N, 7, 1, 90, ms += 10);
    fx_run((uint32_t)(0.2f * fx_spp()), 256);
    CHECK(F_core.seq.arp[2].n == 4u && F_core.seq.arp[2].vel[0] == 70u);
    fx_run((uint32_t)(3.0f * fx_spp()), 256);
    nav_frame(N);
    nav_key(N, 7, 0, 0, ms += 10);
    fx_run(512, 256);
    CHECK(F_core.seq.arp[2].n == 0u);
    for (i = 0; i < 3u; i++)          /* (one by one onto the steps, at LEVEL) */
        CHECK(p->mel[2][i + 7u].flags & SF_TRIG && p->note[2][i + 7u][1] == GROOVE_NOTE_NONE
              && p->mel[2][i + 7u].vel == 70u);
    /* the ARP bank's MODE RATE OCTAVES, GATE in the next; a KIT track shows none of them */
    nav_turn(N, EN_K3, 1);
    nav_turn(N, EN_K4, 2);
    nav_turn(N, EN_SELECT, 1);
    nav_turn(N, EN_K1, -3);
    CHECK(F_prj.live[2].rate == AR_16T && F_prj.live[2].oct == 3u && F_prj.live[2].gate == 35u);
    nav_turn(N, EN_ALGO, -2);
    CHECK(nav_slot(N, 0).kind == NV_NONE);
    fx_reset();
}

/* KEYS SCALE (GLO PERFORM K4 since 0.3.11): the white keys play the scale in order from its root in octave 3; OCT moves them;
 * the black keys are silent on a melodic track; the live chord, live record work on the mapped note; a KIT is as
 * before; PIANO as before */
static void scale_keys(void)
{
    static nav_t NV;
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    nav_t *N = &NV;
    pattern_t *p;
    uint32_t ms = 0;
    uint8_t w0;
    fx_reset();
    p = fx_pat();
    F_prj.scale = SCALE_MINOR, F_prj.root = 9;   /* A minor: white 1 A3 (57), 2 B3, 3 C4 .. 8 A4, 16 B5 */
    CHECK(live_scale_key(&F_prj, 0, 0) == 57 && live_scale_key(&F_prj, 1, 0) == 59 && live_scale_key(&F_prj, 2, 0) == 60);
    CHECK(live_scale_key(&F_prj, 7, 0) == 69 && live_scale_key(&F_prj, 15, 0) == 83);
    CHECK(live_scale_key(&F_prj, 0, 1) == 69 && live_scale_key(&F_prj, 0, -1) == 45 && live_scale_key(&F_prj, 2, -3) == 24);
    F_prj.scale = SCALE_MINPENTA, F_prj.root = 0;   /* 5 notes: C3 Eb F G Bb C4 .. 3 octaves + 1 */
    CHECK(live_scale_key(&F_prj, 0, 0) == 48 && live_scale_key(&F_prj, 1, 0) == 51 && live_scale_key(&F_prj, 4, 0) == 58
          && live_scale_key(&F_prj, 5, 0) == 60 && live_scale_key(&F_prj, 15, 0) == 84);
    F_prj.scale = SCALE_OFF, F_prj.root = 2;   /* no scale: the major scale on D */
    CHECK(live_scale_key(&F_prj, 0, 0) == 50 && live_scale_key(&F_prj, 2, 0) == 54 && live_scale_key(&F_prj, 6, 0) == 61
          && live_scale_key(&F_prj, 7, 0) == 62);
    F_prj.scale = SCALE_BLUES, F_prj.root = 11;   /* B blues: the lowest B at or above C3 is B3 (59) */
    CHECK(live_scale_key(&F_prj, 0, 0) == 59 && live_scale_key(&F_prj, 1, 0) == 62);
    /* through the panel: GLO's PERFORM bank, K3 */
    F_prj.scale = SCALE_MINOR, F_prj.root = 9;
    nav_init(N, &F_core);
    nav_turn(N, EN_ALGO, 2);          /* track 3 (KEYS), play mode */
    nav_buttons(N, 1u << B_SEQ);
    nav_buttons(N, 0);
    nav_buttons(N, 1u << B_GLO);
    nav_buttons(N, 0);
    N->bank[PAGE_GLO] = NAV_GLO_PERF;
    CHECK(nav_slot(N, 3).kind == NV_GLOBAL && nav_slot(N, 3).id == GV_KEYS);   /* (K4 since 0.3.11) */
    nav_turn(N, EN_K4, 1);
    CHECK(F_prj.perf.keys == KK_SCALE);
    {
        nav_cell_t c[4];
        nav_cells(N, c);
        CHECK(c[3].label[0] == 'K' && c[3].label[3] == 'S' && c[3].value[0] == 'S');
    }
    w0 = F_core.seq.live_w;
    nav_key(N, WK[2], 1, 90, ms += 10);   /* white 3: C4 */
    CHECK((uint8_t)(F_core.seq.live_w - w0) == 1u && N->live_chord[0] == 60 && F_prj.trk[2].note == 60u);
    nav_key(N, WK[2], 0, 0, ms += 10);
    CHECK((uint8_t)(F_core.seq.live_w - w0) == 2u);
    nav_key(N, 1, 1, 90, ms += 10);   /* a black key: silent, and its release too */
    nav_key(N, 1, 0, 0, ms += 10);
    CHECK((uint8_t)(F_core.seq.live_w - w0) == 2u);
    nav_buttons(N, 1u << B_OCTUP);    /* OCT+: an octave up */
    nav_buttons(N, 0);
    nav_key(N, WK[0], 1, 90, ms += 10);
    CHECK(N->live_chord[0] == 69);
    nav_key(N, WK[0], 0, 0, ms += 10);
    nav_buttons(N, 1u << B_OCTDN);
    nav_buttons(N, 0);
    /* IN KEY's TRIAD on a mapped key: white 3 (C4) in A minor is C major */
    F_prj.live[2].chord = CHD_TRIAD;
    nav_key(N, WK[2], 1, 90, ms += 10);
    CHECK(N->live_chord[0] == 60 && N->live_chord[1] == 64 && N->live_chord[2] == 67);
    nav_key(N, WK[2], 0, 0, ms += 10);
    F_prj.live[2].chord = CHD_OFF;
    /* live record writes the note heard (white 5: E4) */
    nav_buttons(N, 1u << B_PLAY);
    nav_buttons(N, 0);
    nav_buttons(N, 1u << B_REC);
    nav_buttons(N, 0);
    fx_run((uint32_t)(5.0f * fx_spp()), 256);
    nav_key(N, WK[4], 1, 90, ms += 10);
    fx_run((uint32_t)(1.0f * fx_spp()), 256);
    nav_key(N, WK[4], 0, 0, ms += 10);
    CHECK((p->mel[2][5].flags & SF_TRIG) && p->note[2][5][0] == 64);
    /* PIANO: as before (white 3 is A3's key: F3 + 4 semitones = A3) */
    F_prj.perf.keys = KK_PIANO;
    nav_key(N, WK[2], 1, 90, ms += 10);
    CHECK(N->live_chord[0] == 57);
    nav_key(N, WK[2], 0, 0, ms += 10);
    /* a KIT track: its black keys still play its sounds */
    F_prj.perf.keys = KK_SCALE;
    nav_turn(N, EN_ALGO, -2);
    CHECK(project_is_kit(&F_prj, N->track));
    w0 = F_core.seq.live_w;
    nav_key(N, 1, 1, 90, ms += 10);
    CHECK((uint8_t)(F_core.seq.live_w - w0) == 1u);
    nav_key(N, 1, 0, 0, ms += 10);
    fx_reset();
}

/* STRUM through the machine (0.4.2, seq.c; docs/DESIGN.md § Strum): each note of the chord reaches the pool at its
 * own frame (what the governor and the split count is what sounds), on any engine: a chord of the keys (live notes)
 * and a step's chord. how 0: the keys, 1: a step */
typedef struct { float early, all; uint32_t first, voices, steals; } strum_take_t;
static strum_take_t strum_take(uint32_t track, uint32_t how, int32_t time, uint32_t n)
{
    static const uint8_t CH[6] = {45, 52, 57, 60, 64, 67};
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    strum_take_t t = {0.0f, 0.0f, 0, 0, 0};
    uint32_t b, i, at = 0;
    fx_reset();
    if (track == 5u) {
        project_set_base(&F_prj, 5, 0, PID_ENGINE + STR_MODE, STR_NYLON);
        project_set_base(&F_prj, 5, 0, PID_ENGINE + STR_ENSEM, 0);
    }
    project_set_base(&F_prj, track, 0, PID_STRUM + ST_TIME, time);
    F_core.sel_track = (uint8_t)track;
    if (how == 0u) {                  /* the keys: the chord's live notes in one block */
        for (i = 0; i < n; i++)
            core_live_chord(&F_core, track, CH[i], 100, i, n);
    } else {                          /* a step's chord, playing */
        uint8_t *nt = pattern_notes(fx_pat(), track, 0);
        fx_trig(track, 0, 100);
        pattern_step(fx_pat(), track, 0)->len = 32;
        for (i = 0; i < n; i++)
            nt[i] = CH[i];
        fx_play();
    }
    for (b = 0; b < 32u; b++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        if (b == 0u)
            t.first = vpool_voices(&F_core.vp);
        if (b == 15u) {               /* (a 60 ms strum is over: 2647 frames) */
            t.voices = vpool_voices(&F_core.vp);
            t.steals = F_core.vp.steals;
        }
        for (i = 0; i < GROOVE_BLOCK; i++, at++) {
            float e = l[i] * l[i] + r[i] * r[i];
            t.all += e;
            if (at < 600u)            /* (before the second note of a 60 ms strum of four: 882 frames) */
                t.early += e;
        }
    }
    return t;
}

static void strum(void)
{
    uint32_t how, e;
    for (e = 0; e < 2u; e++) {        /* STRINGS (track 6) and VA (track 4): every engine's */
        uint32_t track = e ? 3u : 5u;
        for (how = 0; how < 2u; how++) {
            strum_take_t a = strum_take(track, how, 0, 4), b = strum_take(track, how, 30, 4);
            CHECK(a.first == 4u && a.voices == 4u);                  /* together: four voices in the first block */
            CHECK(b.first == 1u && b.voices == 4u && !b.steals);     /* strummed: one, then the rest as they start */
            CHECK(a.early > 0.0f && b.early > 0.0f && b.early < a.early * 0.6f);
            CHECK(b.all > a.all * 0.5f && b.all < a.all * 1.3f);     /* the whole chord sounds */
        }
    }
    /* a six-note chord sounds in full on the engines that held four until 0.4.2 (STRINGS: its slots) */
    {
        static const uint8_t SIX[] = {ENG_VA, ENG_FM2, ENG_SUB, ENG_FLUTE, ENG_WAVETABLE, ENG_HORN, ENG_KEYS};
        strum_take_t a = strum_take(3, 0, 0, 6);
        CHECK(a.first == 6u && !a.steals);
        for (e = 0; e < sizeof SIX; e++)
            CHECK(VPOOL_CAP[SIX[e]] == 6u);
        CHECK(VPOOL_CAP[ENG_BASS] == 2u && VPOOL_CAP[ENG_STRINGS] == GROOVE_STRINGS_SLOTS);
        a = strum_take(5, 0, 0, 6);
        CHECK(a.first == GROOVE_STRINGS_SLOTS && a.steals == 6u - GROOVE_STRINGS_SLOTS);
    }
    /* STRINGS' own STRUM and DIR (ids 12, 13 until 0.4.1) carry to the track's: the same ms, low string first is
     * UP and high first DOWN, the engine's softening as TAPER; once (the old values go), and only a STRINGS track's */
    {
        int16_t *p;
        fx_reset();
        p = F_prj.trk[5].p;
        CHECK(F_prj.trk[5].engine == ENG_STRINGS && F_prj.trk[3].engine == ENG_VA);
        p[PID_ENGINE + 12] = 60, p[PID_ENGINE + 13] = 1;
        F_prj.trk[3].p[PID_ENGINE + 12] = 1;
        project_clamp(&F_prj);
        CHECK(p[PID_STRUM + ST_TIME] == 30 && p[PID_STRUM + ST_MODE] == STM_DOWN && p[PID_STRUM + ST_TAPER] == -35);
        CHECK(!p[PID_ENGINE + 12] && !p[PID_ENGINE + 13] && !p[PID_STRUM + ST_SHAPE] && !p[PID_STRUM + ST_HUMAN]);
        CHECK(!F_prj.trk[3].p[PID_STRUM + ST_TIME] && !F_prj.trk[3].p[PID_STRUM + ST_TAPER]);
        p[PID_STRUM + ST_TAPER] = 10;
        project_clamp(&F_prj);        /* (again: nothing left to carry, the player's own TAPER stays) */
        CHECK(p[PID_STRUM + ST_TIME] == 30 && p[PID_STRUM + ST_TAPER] == 10);
        fx_reset();
        p[PID_ENGINE + 12] = 80, p[PID_ENGINE + 13] = 2;
        project_clamp(&F_prj);
        CHECK(p[PID_STRUM + ST_TIME] == 40 && p[PID_STRUM + ST_MODE] == STM_ALT);
        fx_reset();
        p[PID_ENGINE + 13] = 2;       /* (a DIR with no STRUM never sounded: nothing to carry) */
        project_clamp(&F_prj);
        CHECK(!p[PID_STRUM + ST_TIME] && !p[PID_STRUM + ST_MODE] && !p[PID_STRUM + ST_TAPER] && !p[PID_ENGINE + 13]);
    }
    fx_reset();
}

void test_live(void)
{
    strum();
    chords();
    arp_modes();
    arp_timing();
    arp_latch();
    record();
    keys();
    scale_keys();
}
