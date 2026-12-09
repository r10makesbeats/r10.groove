/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ACID engine and a step's ACCENT / SLIDE (0.5.6, shared spec § 4): every knob at both ends and random mixes stay
 * finite and under full scale; every knob changes the sound; a slide moves the voice to the new note without a new
 * attack (and glides in GLIDE's time), a new attack does not; accents in a row open the filter further than one;
 * a SLIDE step holds into the next trig (legato, a tie on the same note) on any track, MIDI too, and ACCENT is +20
 * velocity on an engine with no accent of its own; a SLIDE survives a save, and a 0.5.5 project loads and plays as
 * it did. */
#include <string.h>
#include "eng_probe.h"
#include "fixture.h"
#include "engines/acid.h"
#include "engines/va.h"
#include "engines/osc.h"
#include "voice/chain.h"
#include "store/projfile.h"
#include "plat.h"

void test_acid(void);

#define AT 3u                         /* the tracks the tests put on ACID, and a second one */
#define BT 5u

/* the n-th note-on / note-off on lane (the seq's events), its frame; -1 none */
static int32_t ev_at(uint32_t type, uint32_t lane, uint32_t n)
{
    const fx_ev_t *e = fx_nth(type, (int)lane, n);
    return e ? (int32_t)e->t : -1;
}

/* the capture's brightness over [a, a + w): the mean squared first difference over the mean square */
static double bright(uint32_t a, uint32_t w)
{
    double d = 0.0, e = 1e-30;
    uint32_t i;
    for (i = a; i < a + w; i++) {
        double x = e_cap[i] - e_cap[i - 1u];
        d += x * x;
        e += (double)e_cap[i] * e_cap[i];
    }
    return d / e;
}

/* two notes on one voice: the first held 0.4 s, then the second as legato (SLIDE / RETRIG), 0.4 s more */
static void two(const ectx_t *c, uint8_t a, uint8_t b, uint32_t leg, uint8_t acc2)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0;
    engine_note_t n = enote(c, a, 100, 0);
    estat_t s = {0.0f, 0.0, 0.0, 0, 0, 0};
    const engine_ops_t *ops = engine_ops(ENG_ACID);
    ops->note_on(st, &n);
    estep(ENG_ACID, st, &n, &f, 17664u, &s, 100000u);
    n = enote(c, b, 100, 0);
    n.legato = (uint8_t)leg, n.accent = acc2;
    ops->note_on(st, &n);
    estep(ENG_ACID, st, &n, &f, 17664u, &s, 100000u);
    CHECK(!s.bad);
}

/* a slide: no new filter attack (the brightness right after it carries on from before), the pitch glides there over
 * GLIDE; a new attack (RETRIG) opens the filter again */
static void t_slide(void)
{
    ectx_t c;
    double rs, rr, f1, f2, ft;
    edefaults(&c, ACID_PARAMS, ACID_NPARAMS);
    c.p[PID_ENGINE + ACID_DECAY] = 40;
    two(&c, 36, 43, ENGINE_LEGATO_SLIDE, 0);
    rs = bright(17664u + 64u, 441u) / bright(17664u - 441u, 441u);
    f1 = efreq(17664u + 6000u, 4096u, ehz(43), 44117.647);
    two(&c, 36, 43, ENGINE_LEGATO_RETRIG, 0);
    rr = bright(17664u + 64u, 441u) / bright(17664u - 441u, 441u);
    printf("  acid: brightness after the second note / before: slide x%.2f, new attack x%.2f\n", rs, rr);
    CHECK(rr > 2.0 * rs && rr > 3.0);
    /* the glide: 60 ms (GLIDE's start): a fifth's way under way at 10 ms, there by 100 ms */
    c.p[PID_ENGINE + ACID_DECAY] = 127, c.p[PID_ENGINE + ACID_RES] = 0, c.p[PID_ENGINE + ACID_ENVMOD] = 0;
    c.p[PID_ENGINE + ACID_CUTOFF] = 127;
    two(&c, 36, 43, ENGINE_LEGATO_SLIDE, 0);
    ft = ehz(43);
    f2 = efreq(17664u + 4410u, 2048u, ft, 44117.647);
    f1 = efreq(17664u + 200u, 512u, ehz(39.5), 44117.647);
    printf("  acid: GLIDE 60 ms: %.1f Hz 10 ms in (%.1f .. %.1f), %.2f Hz after 100 ms (%.2f)\n", f1, ehz(36), ft, f2,
           ft);
    CHECK(f1 > ehz(36) * 1.02 && f1 < ft * 0.98 && fabs(1200.0 * log2(f2 / ft)) < 5.0);
}

/* accents in a row: each one's filter peak (the brightness at its attack) climbs over the first's; a lone accent is
 * louder than a plain note */
static void t_accent(void)
{
    ectx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, k, step = 5504u;   /* (16ths at 120 BPM, on the tick) */
    double b[4], pa, pn;
    estat_t s = {0.0f, 0.0, 0.0, 0, 0, 0};
    const engine_ops_t *ops = engine_ops(ENG_ACID);
    edefaults(&c, ACID_PARAMS, ACID_NPARAMS);
    c.p[PID_ENGINE + ACID_ACCENT] = 100;
    for (k = 0; k < 4u; k++) {
        engine_note_t n = enote(&c, 36, 100, 0);
        n.accent = 1, n.legato = k ? ENGINE_LEGATO_RETRIG : ENGINE_LEGATO_NONE;
        ops->note_on(st, &n);
        estep(ENG_ACID, st, &n, &f, step, &s, 100000u);
        b[k] = bright(k * step + 64u, 1349u);   /* (two cycles of the 36's: as many saw edges in each) */
    }
    printf("  acid: four accents in a row, the filter's peak (brightness) x%.2f x%.2f x%.2f of the first's\n",
           b[1] / b[0], b[2] / b[0], b[3] / b[0]);
    CHECK(b[1] > 1.15 * b[0] && b[3] > b[1] && !s.bad);
    {
        engine_note_t n = enote(&c, 36, 100, 0);
        uint32_t st2[ENGINE_VOICE_BYTES / 4u] = {0}, g = 0;
        estat_t q = {0.0f, 0.0, 0.0, 0, 0, 0};
        n.accent = 1;
        ops->note_on(st2, &n);
        estep(ENG_ACID, st2, &n, &g, 8832u, &q, 100000u);
        pa = q.peak;
        memset(st2, 0, sizeof st2), g = 0, q.peak = 0.0f;
        n.accent = 0;
        ops->note_on(st2, &n);
        estep(ENG_ACID, st2, &n, &g, 8832u, &q, 100000u);
        pn = q.peak;
    }
    printf("  acid: an accent's peak %.3f, a plain note's %.3f\n", pa, pn);
    CHECK(pa > 1.25 * pn);
}

/* MODE and GLIDE are heard over two notes (the probe plays one): LEGATO glides a slide, RETRIG glides every note,
 * POLY none; GLIDE's ends differ */
static void t_mode_glide(void)
{
    ectx_t c;
    static float a[EDIFF];
    uint32_t i;
    double d = 0.0, e = 1e-20;
    edefaults(&c, ACID_PARAMS, ACID_NPARAMS);
    c.p[PID_ENGINE + ACID_GLIDE] = 0;
    two(&c, 36, 48, ENGINE_LEGATO_SLIDE, 0);
    for (i = 0; i < EDIFF; i++)
        a[i] = e_cap[17664u - 2000u + i];
    c.p[PID_ENGINE + ACID_GLIDE] = 127;
    two(&c, 36, 48, ENGINE_LEGATO_SLIDE, 0);
    for (i = 0; i < EDIFF; i++) {
        double x = a[i] - e_cap[17664u - 2000u + i];
        d += x * x;
        e += (double)a[i] * a[i];
    }
    CHECK(d / e > 1e-2);
    /* RETRIG glides a new attack, LEGATO's new attack after a gap starts on its note */
    c.p[PID_ENGINE + ACID_GLIDE] = 127, c.p[PID_ENGINE + ACID_MODE] = ACID_RETRIG;
    two(&c, 36, 48, ENGINE_LEGATO_RETRIG, 0);
    d = emag(17664u + 300u, 2048u, ehz(48), 44117.647);
    c.p[PID_ENGINE + ACID_MODE] = ACID_LEGATO;
    two(&c, 36, 48, ENGINE_LEGATO_RETRIG, 0);
    e = emag(17664u + 300u, 2048u, ehz(48), 44117.647);
    printf("  acid: GLIDE 500 ms, a new attack's first 50 ms at its note: RETRIG %.4f, LEGATO %.4f\n", d, e);
    CHECK(d < 0.5 * e);
}

static void play(uint32_t blocks)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        core_poll(&F_core);
    }
}

static void put(uint32_t lane, uint32_t step, uint32_t note, uint32_t flags)
{
    uint8_t *nt = pattern_notes(fx_pat(), lane, step);
    fx_trig(lane, step, 100);
    nt[0] = (uint8_t)note;
    pattern_step(fx_pat(), lane, step)->flags |= (uint8_t)flags;
}

/* a SLIDE step on a track: its note-off comes after the next trig's note-on (legato: on ACID the voice slides, one
 * voice, no new attack), a slide onto the same note is a tie (no second note-on), the fallback ends a slide whose
 * next trig does not play; on MIDI out the same order; ACCENT is +20 velocity on ORGAN */
static void t_seq(void)
{
    int32_t on1, off0;
    uint32_t i, k;
    fx_reset();
    CHECK(core_set_engine(&F_core, AT, ENG_ACID) == 0 && F_prj.trk[AT].engine == ENG_ACID);
    CHECK(project_base(&F_prj, AT, 0, PID_AENV + CH_REL) == 30);   /* (its start: REL 10 ms) */
    put(AT, 0, 36, SF_SLIDE);
    put(AT, 2, 43, 0);
    put(AT, 4, 48, SF_SLIDE);
    put(AT, 6, 48, 0);                /* (the same note: a tie) */
    put(AT, 8, 50, SF_SLIDE | SF_ACCENT);   /* (no trig after it in LEN 16 but itself: the fallback, a LEN on) */
    fx_play();
    fx_run((uint32_t)(fx_spp() * 12.0f), GROOVE_BLOCK);
    on1 = ev_at(EV_NOTE_ON, AT, 1), off0 = ev_at(EV_NOTE_OFF, AT, 0);
    CHECK(on1 > 0 && off0 == on1 + 1);                 /* step 0's note let go a frame after step 2's starts */
    CHECK(fx_count(EV_NOTE_ON, (int)AT) == 4u);        /* 36, 43, 48 (tied to step 6's), 50 */
    CHECK(fx_nth(EV_NOTE_ON, (int)AT, 2)->e.note == 48 && fx_nth(EV_NOTE_ON, (int)AT, 3)->e.note == 50);
    CHECK(fx_nth(EV_NOTE_ON, (int)AT, 3)->e.pid == 1u);   /* (accented) */
    k = fx_count(EV_NOTE_OFF, (int)AT);
    for (i = 0; i < k; i++)            /* the 48's one note-off: step 6's end, after step 6's start */
        if (fx_nth(EV_NOTE_OFF, (int)AT, i)->e.note == 48)
            CHECK(fx_nth(EV_NOTE_OFF, (int)AT, i)->t > (uint32_t)(fx_spp() * 6.0f));
    /* rendered: one voice all along (the slides) */
    fx_reset();
    core_set_engine(&F_core, AT, ENG_ACID);
    put(AT, 0, 36, SF_SLIDE);
    put(AT, 1, 43, SF_SLIDE);
    put(AT, 2, 36, 0);
    fx_play();
    for (i = 0; i < 30u; i++) {
        play(1);
        CHECK(vpool_voices(&F_core.vp) <= 1u);
    }
    /* MIDI out: the same legato order */
    fx_reset();
    F_prj.clock_out = 0;
    core_set_route(&F_core, BT, 1);
    put(BT, 0, 60, SF_SLIDE);
    put(BT, 1, 62, 0);
    fx_play();
    play(60);
    {
        int32_t son = -1, soff = -1;
        for (i = 0; i < F_nmidi; i++) {
            uint32_t st = F_midi[i] >> 8 & 0xF0u, nn = F_midi[i] >> 16 & 127u, v = F_midi[i] >> 24;
            if (st == 0x90u && v && nn == 62 && son < 0)
                son = (int32_t)i;
            if ((st == 0x80u || (st == 0x90u && !v)) && nn == 60 && soff < 0)
                soff = (int32_t)i;
        }
        CHECK(son >= 0 && soff > son);   /* the 62 sounds before the 60 lets go */
    }
    /* ACCENT on ORGAN (no accent of its own): +20 velocity */
    fx_reset();
    core_set_engine(&F_core, BT, ENG_ORGAN);
    core_live(&F_core, BT, 0, 60, 100);
    play(2);
    for (i = 0, k = 0; i < GROOVE_VOICES; i++)
        k |= F_core.vp.v[i].on && F_core.vp.v[i].track == BT && F_core.vp.v[i].vel == 100u;
    CHECK(k);
    fx_reset();
    core_set_engine(&F_core, BT, ENG_ORGAN);
    put(BT, 0, 60, SF_ACCENT);
    fx_play();
    play(4);
    for (i = 0, k = 0; i < GROOVE_VOICES; i++)
        k |= F_core.vp.v[i].on && F_core.vp.v[i].track == BT && F_core.vp.v[i].vel == 120u;
    CHECK(k);
    /* SLIDE on VA with GLIDE: one sliding voice; on KEYS (no glide): legato, the next note before the last lets go */
    fx_reset();
    core_set_engine(&F_core, BT, ENG_VA);
    project_set_base(&F_prj, BT, 0, PID_ENGINE + VA_GLIDE, 40);
    put(BT, 0, 48, SF_SLIDE);
    put(BT, 1, 55, 0);
    fx_play();
    for (i = 0; i < 30u; i++) {
        play(1);
        CHECK(vpool_voices(&F_core.vp) <= 1u);
    }
}

/* a SLIDE survives the pack and a save; a 0.5.5 project (version 23) loads as it is and plays what it played */
static void t_store(void)
{
    static uint8_t b[sizeof(project_t)];
    static fx_ev_t ev[512];
    uint32_t len, n;
    fx_reset();
    core_set_engine(&F_core, AT, ENG_ACID);
    put(AT, 0, 36, SF_SLIDE | SF_ACCENT);
    put(AT, 2, 41, 0);
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(b, &F_prj, len);
    fx_reset();
    CHECK(projfile_read(&F_prj, b, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.trk[AT].engine == ENG_ACID);
    CHECK((pattern_step(fx_pat(), AT, 0)->flags & (SF_SLIDE | SF_ACCENT)) == (SF_SLIDE | SF_ACCENT));
    CHECK(!(pattern_step(fx_pat(), AT, 2)->flags & SF_SLIDE));
    /* version 23: a line as 0.5.5 saved it (no slides, no ACID; an accent, a long note over the next) */
    fx_reset();
    F_prj.clock_out = 0;
    put(1, 0, 40, SF_ACCENT);
    put(1, 4, 43, 0);
    pattern_step(fx_pat(), 1, 4)->len = 3u * STEP_LEN_UNIT;
    put(1, 6, 47, 0);
    put(2, 2, 60, 0);
    put(2, 10, 64, SF_ACCENT);
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(b, &F_prj, len);
    b[4] = 23, b[5] = 0;
    fx_play();
    fx_run((uint32_t)(fx_spp() * 32.0f), GROOVE_BLOCK);
    n = F_nev < 512u ? F_nev : 512u;
    memcpy(ev, F_ev, n * sizeof ev[0]);
    fx_reset();
    CHECK(projfile_read(&F_prj, b, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.version == 24u && PROJECT_VERSION == 24u);
    fx_play();
    fx_run((uint32_t)(fx_spp() * 32.0f), GROOVE_BLOCK);
    CHECK(n > 10u && F_nev >= n && !memcmp(F_ev, ev, n * sizeof ev[0]));
    CHECK(ENG_ACID == 18 && ENG_COUNT == 19 && ENG_TAKES(ENG_ACID) && SF_SLIDE == 0x40u);   /* (stored: appended) */
}

static int streq(const char *a, const char *b) { return !strcmp(a, b); }

/* the EDIT page's ACCENT+SLIDE bank on a melodic track: K1 ACCENT, K2 SLIDE on the selected step */
static void t_nav(void)
{
    static nav_t N;
    nav_cell_t c[4];
    fx_reset();
    core_set_engine(&F_core, AT, ENG_ACID);
    put(AT, 3, 40, 0);
    nav_init(&N, &F_core);
    N.track = AT, N.page = PAGE_EDIT, N.bank[PAGE_EDIT] = NAV_EDIT_ACC, N.sel_step = 3;
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "ACCENT") && streq(c[1].label, "SLIDE") && streq(c[1].value, "OFF") && c[1].used);
    nav_turn(&N, EN_K1, 1);
    nav_turn(&N, EN_K2, 1);
    nav_cells(&N, c);
    CHECK(streq(c[0].value, "ON") && streq(c[1].value, "ON"));
    CHECK((pattern_step(core_pat(&F_core), AT, 3)->flags & (SF_SLIDE | SF_ACCENT)) == (SF_SLIDE | SF_ACCENT));
    nav_turn(&N, EN_K2, -1);
    CHECK(!(pattern_step(core_pat(&F_core), AT, 3)->flags & SF_SLIDE));
}

void test_acid(void)
{
    osc_init();
    fx_reset();
    eextremes("acid", ENG_ACID, ACID_PARAMS, ACID_NPARAMS, 0, 1u << ACID_CUTOFF);   /* (closed on a high note: quiet) */
    eaudible("acid", ENG_ACID, ACID_PARAMS, ACID_NPARAMS, 36, 1u << ACID_GLIDE | 1u << ACID_MODE, 0);
    t_slide();
    t_accent();
    t_mode_glide();
    t_seq();
    t_store();
    t_nav();
}
