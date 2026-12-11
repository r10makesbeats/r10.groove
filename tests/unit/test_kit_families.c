/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's newer families, one suite each (ANALOG, FM DRUM, MODAL, FX: engines/kit_analog.c, kit_fm.c, kit_modal.c,
 * kit_fx.c, CIRCUIT: kit_circuit.c):
 * every model at every knob's ends is finite, under full scale and ends; every knob is audible (its two ends sound
 * apart); the family's models are told apart at their defaults; each model keeps its level and length at 22 and
 * 11 kHz (the rate contract; their pitch: tests/unit/test_rate.c); the hats choke each other (engine.h DRUM_CHOKE;
 * the pool's fade: test_voice.c); the factory kits of each family write only values that differ from the defaults.
 * test_kit.c sweeps every model too (random mixes, DECAY's reach). FX besides: its long models last the beats
 * their DECAY says at the tempo and the bar the note-on is told, and a RISER is loudest at its length's end. */
#include <math.h>
#include <string.h>
#include "t.h"
#include "engines/kit.h"
#include "store/preset.h"
#include "store/projfile.h"
#include "core/core.h"
#include "groove.h"
#include "fastmath.h"

void test_kit_analog(void);
void test_kit_fm(void);
void test_kit_modal(void);
void test_kit_fx(void);
void test_kit_circuit(void);

typedef struct { int32_t p[128]; } fctx_t;

static int32_t fget(const void *c, uint32_t id) { return ((const fctx_t *)c)->p[id & 127u]; }

static void fdefaults(fctx_t *c, uint32_t m)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    c->p[KP_MODEL & 127u] = (int32_t)m;
    for (i = 0; i < kit_params(m); i++)
        c->p[pid_drum(i)] = KIT_TABLES[m][i].def;
}

#define FCAP (44118u * 2u)            /* the first 2 s at 44.1 kHz */
#define FMAX (44118u * 12u)
static float grv_fa[FCAP], grv_fb[FCAP];

typedef struct {
    float peak;
    uint32_t frames;                  /* at the voice's rate, until it said it was done */
    int bad, ended;
} fstat_t;

#define FHOLD 22016u                  /* a model the note holds (SIREN, AIRHORN): let go 0.5 s in */

/* one accented hit at rsh into buf (its first FCAP >> rsh frames; zeros after) */
static fstat_t frun(const fctx_t *c, uint32_t rsh, float *buf)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i, k = ENGINE_CTL(rsh), cap = FCAP >> rsh;
    float b[GROOVE_CTL];
    engine_note_t n;
    fstat_t s = {0.0f, 0, 0, 0};
    kit_seed_reset();                 /* every render the same noise: only the knob differs */
    n.note = 0, n.vel = 127, n.accent = 1, n.kit = 1, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = fget, n.getf = 0, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    KIT_OPS.note_on(st, &n);
    for (i = 0; i < cap; i++)
        buf[i] = 0.0f;
    while (f < (FMAX >> rsh)) {
        int alive;
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        if (f == FHOLD >> rsh && kit_held((uint32_t)c->p[KP_MODEL & 127u]))
            KIT_OPS.note_off(st);
        alive = KIT_OPS.render(st, b, k);
        for (i = 0; i < k; i++) {
            float a = fm_fabsf(b[i]);
            if (b[i] != b[i] || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            s.peak = fm_maxf(s.peak, a);
            if (f + i < cap)
                buf[f + i] = b[i];
        }
        f += k;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    s.frames = f;
    return s;
}

/* how far apart two renders are: the difference's energy over theirs (0 the same, 1 unrelated), over the first 2 s
 * or over the attack (the first 60 ms: a strike's knob changes only that, and an attack is what the ear hears
 * first), whichever is further */
static double fapart_n(uint32_t len)
{
    double d = 0.0, e = 1e-30;
    uint32_t i;
    for (i = 0; i < len; i++) {
        double x = (double)grv_fa[i], y = (double)grv_fb[i];
        d += (x - y) * (x - y);
        e += x * x + y * y;
    }
    return d / e;
}

static double fapart(void)
{
    double a = fapart_n(FCAP), b = fapart_n(2647u);
    return a > b ? a : b;
}

static void family(const char *name, uint32_t m0, uint32_t m1, uint32_t kits)
{
    fctx_t c;
    uint32_t m, i, j, bad = 0, mute = 0, alike = 0, rate = 0, knobs = 0;
    for (m = m0; m < m1; m++) {
        fstat_t a, b;
        for (i = 0; i < kit_params(m); i++) {
            const param_def_t *d = &KIT_TABLES[m][i];
            knobs++;
            fdefaults(&c, m);
            if (m == DRUM_LASER && i == 7u)
                c.p[pid_drum(6)] = 60;    /* (SWEEP moves a pulse's width: WIDTH past the sine) */
            if (m == DRUM_ARCADE && i == 9u)
                c.p[pid_drum(8)] = 12;    /* (J TIME is when JUMP comes: a JUMP to time) */
            c.p[pid_drum(i)] = d->min;
            a = frun(&c, 0, grv_fa);
            c.p[pid_drum(i)] = d->max;
            b = frun(&c, 0, grv_fb);
            if (a.bad || b.bad || !a.ended || !b.ended || a.peak >= 1.0f || b.peak >= 1.0f || a.peak < 0.01f
                || b.peak < 0.01f) {
                bad++;
                printf("  %s: %s %s ends: peak %g / %g, bad %d / %d, ended %d / %d\n", name, DRUM_NAMES[m], d->name,
                       (double)a.peak, (double)b.peak, a.bad, b.bad, a.ended, b.ended);
            }
            if (fapart() < 0.01) {    /* the knob's two ends sound the same: it does nothing */
                mute++;
                printf("  %s: %s %s is not audible (%.4f apart)\n", name, DRUM_NAMES[m], d->name, fapart());
            }
        }
        /* the rate contract: at 22 and 11 kHz the hit keeps its level and its length */
        fdefaults(&c, m);
        a = frun(&c, 0, grv_fa);
        for (j = 1; j < ENGINE_RATES; j++) {
            float lr;
            b = frun(&c, j, grv_fb);
            lr = (float)(b.frames << j) / (float)a.frames;
            /* (at 11 kHz a hat's or a shaker's band is mostly over the Nyquist: only a sound there, not its level;
             * CHICK's, a closed hat's from 5 to 20 kHz, is half over it at 22 kHz already: 0.3 there. At 22 kHz
             * never 3 dB louder: 0.5.9's CHICK and SWISH were 24 dB louder there, the guard squashing it to x 1.5
             * the peak, 0.5.10) */
            const float lo = j == 1u ? (m == DRUM_CHICK ? 0.3f : 0.4f) * a.peak : 0.01f;
            if (b.bad || !b.ended || b.peak < lo || (j == 1u && b.peak > 1.4f * a.peak) || b.peak >= 1.0f
                || lr < 0.75f || lr > 1.33f) {
                rate++;
                printf("  %s: %s at rate %u: peak %g (%g at 44 kHz), length x%.2f\n", name, DRUM_NAMES[m],
                       (unsigned)j, (double)b.peak, (double)a.peak, (double)lr);
            }
        }
    }
    /* the family's models are told apart at their defaults */
    for (m = m0; m < m1; m++)
        for (j = m + 1u; j < m1; j++) {
            fdefaults(&c, m);
            frun(&c, 0, grv_fa);
            fdefaults(&c, j);
            frun(&c, 0, grv_fb);
            if (fapart() < 0.2) {
                alike++;
                printf("  %s: %s and %s sound alike (%.3f apart)\n", name, DRUM_NAMES[m], DRUM_NAMES[j], fapart());
            }
        }
    CHECK(bad == 0);
    CHECK(mute == 0);
    CHECK(alike == 0);
    CHECK(rate == 0);
    /* the family's factory kits: its models, and only values that differ from the defaults */
    {
        uint32_t k, s, found = 0;
        for (k = 0; k < KIT_FACTORY; k++) {
            uint32_t own = 0;
            for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
                const factory_drum_t *fd = &FACTORY_KITS[k].s[s];
                own += fd->model >= m0 && fd->model < m1;
                if (fd->model < m0 || fd->model >= m1)
                    continue;
                for (i = 0; i < 8u && fd->pv[i].id1; i++)
                    if (pid_drum_k(fd->pv[i].id1 - 1u) >= 0)
                        CHECK(fd->pv[i].v != KIT_TABLES[fd->model][pid_drum_k(fd->pv[i].id1 - 1u)].def);
            }
            found += own == GROOVE_KIT_SOUNDS;
        }
        CHECK(found == kits);         /* one kit of the family alone (FX: none, its kit has a beat under it) */
    }
    printf("  %s: %u models, %u knobs at both ends, at 3 rates: %u bad, %u not audible, %u alike, %u off-rate\n",
           name, (unsigned)(m1 - m0), (unsigned)knobs, (unsigned)bad, (unsigned)mute,
           (unsigned)alike, (unsigned)rate);
}

void test_kit_analog(void)
{
    family("ANALOG", DRUM_ANALOG0, DRUM_FM0, 1);
    CHECK(DRUM_CHOKE[DRUM_TIGHT] && DRUM_CHOKE[DRUM_TIGHT] == DRUM_CHOKE[DRUM_LOOSE]);
    CHECK(DRUM_CHOKE[DRUM_TIGHT] == DRUM_CHOKE[DRUM_CHAT]);   /* one hi-hat a kit, whichever families */
    CHECK(!DRUM_CHOKE[DRUM_WASH] && !DRUM_CHOKE[DRUM_THUMP]);
}

void test_kit_fm(void)
{
    family("FM DRUM", DRUM_FM0, DRUM_MODAL0, 1);
    CHECK(DRUM_CHOKE[DRUM_CHIP] && DRUM_CHOKE[DRUM_CHIP] == DRUM_CHOKE[DRUM_GLASS]);
    CHECK(!DRUM_CHOKE[DRUM_SHEEN] && !DRUM_CHOKE[DRUM_ZAP]);
}

void test_kit_modal(void)
{
    uint32_t m;
    family("MODAL", DRUM_MODAL0, DRUM_FX0, 1);
    for (m = DRUM_MODAL0; m < DRUM_FX0; m++)
        CHECK(!DRUM_CHOKE[m]);
    /* the picklist's groups follow the ids (each family appended whole) */
    CHECK(drum_group(DRUM_SNAP) == DRUM_GRP_CLASSIC && drum_group(DRUM_THUMP) == DRUM_GRP_ANALOG);
    CHECK(drum_group(DRUM_WASH) == DRUM_GRP_ANALOG && drum_group(DRUM_ZAP) == DRUM_GRP_FM);
    CHECK(drum_group(DRUM_SHEEN) == DRUM_GRP_FM && drum_group(DRUM_SKIN) == DRUM_GRP_MODAL);
    CHECK(drum_group(DRUM_BRONZE) == DRUM_GRP_MODAL);
}

/* ---- FX: the beat lengths ---- */
/* a note-on told the tempo (frames a 16th at the full rate) and the bar (16ths), as the pool tells it (engine.h
 * ENGINE_Q_STEP / ENGINE_Q_BAR, through the note's get / getf) */
typedef struct { fctx_t c; float spp; int32_t bar; } bctx_t;

static int32_t bget(const void *c, uint32_t id)
{
    const bctx_t *b = (const bctx_t *)c;
    return id == ENGINE_Q_BAR ? b->bar : id == ENGINE_Q_STEP ? (int32_t)(b->spp + 0.5f) : b->c.p[id & 127u];
}

static float bgetf(const void *c, uint32_t id)
{
    return id == ENGINE_Q_STEP ? ((const bctx_t *)c)->spp : (float)bget(c, id);
}

/* one hit at rsh: the frames (at the full rate) to its loudest 64-frame block, to its last block over -40 dB of
 * that, and to the voice's end */
typedef struct { double peak_at, last_at, end; float peak; } blen_t;
#define BLK_MAX 8192u                 /* 11.9 s of 64-frame blocks */

static uint32_t grv_boff;             /* brun: the note is let go this many full-rate frames in (0: never) */

static blen_t brun(const bctx_t *c, uint32_t rsh)
{
    static float env[BLK_MAX];
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, nb = 0, i, k = ENGINE_CTL(rsh), at = 0;
    float b[GROOVE_CTL];
    engine_note_t n;
    blen_t o = {0.0, 0.0, 0.0, 0.0f};
    kit_seed_reset();
    n.note = 0, n.vel = 127, n.accent = 1, n.kit = 1, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = bget, n.getf = bgetf, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    KIT_OPS.note_on(st, &n);
    while (nb < BLK_MAX) {
        int alive;
        float p = 0.0f;
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        if (grv_boff && nb == grv_boff / GROOVE_CTL)
            KIT_OPS.note_off(st);
        alive = KIT_OPS.render(st, b, k);
        for (i = 0; i < k; i++)
            p = fm_maxf(p, fm_fabsf(b[i]));
        env[nb++] = p;
        if (!alive)
            break;
    }
    for (i = 0; i < nb; i++)
        if (env[i] > o.peak)
            o.peak = env[i], at = i;
    o.peak_at = (double)((at + 1u) * GROOVE_CTL);
    for (i = 0; i < nb; i++)
        if (env[i] > 0.01f * o.peak)
            o.last_at = (double)((i + 1u) * GROOVE_CTL);
    o.end = (double)(nb * GROOVE_CTL);
    return o;
}

/* the pitch of grv_fa between frames a and b: rising zero crossings, with sub-sample positions */
static double fpitch(uint32_t a, uint32_t b)
{
    double first = -1.0, last = 0.0;
    uint32_t i, cnt = 0;
    for (i = a + 1u; i < b; i++)
        if (grv_fa[i - 1u] < 0.0f && grv_fa[i] >= 0.0f) {
            double pos = (double)(i - 1u) + (double)(grv_fa[i - 1u] / (grv_fa[i - 1u] - grv_fa[i]));
            if (first < 0.0)
                first = pos;
            else
                cnt++;
            last = pos;
        }
    return cnt ? (double)cnt * (double)GROOVE_SR / (last - first) : 0.0;
}

void test_kit_fx(void)
{
    static const uint32_t LONG[2] = {DRUM_RISER, DRUM_ALARM};
    static const uint8_t COUNT[7] = {12, 12, 11, 10, 12, 10, 10};
    /* (90 and 140 BPM in 4/4, 120 in 3/4: frames a 16th = GROOVE_SR * 15 / BPM) */
    static const struct { float bpm; int32_t bar; } TP[3] = {{90.0f, 16}, {140.0f, 16}, {120.0f, 12}};
    static const float STEPS[6] = {1.0f, 2.0f, 4.0f, 6.0f, 8.0f, 12.0f};
    bctx_t c;
    uint32_t m, k, t, r, s, bad = 0, sfx = 0;
    family("FX", DRUM_FX0, DRUM_FX_END, 0);
    for (m = DRUM_FX0; m < DRUM_FX_END; m++)
        CHECK(!DRUM_CHOKE[m] && drum_group(m) == DRUM_GRP_FX);
    CHECK(drum_group(DRUM_BRONZE) == DRUM_GRP_MODAL);
    CHECK(DRUM_LASER == 46 && DRUM_HORN == 48 && DRUM_IMPACT == 52 && DRUM_FX_END == 53);   /* stored ids: as they were */
    /* twelve parameters a model at most (0.4.0): the FX family's 10 to 12, every other model's 8; ids 112..119, then
     * 120, 125, 126, 127 (LEVEL PAN and the sends between, where they were); registered for an FX model, nothing
     * there for a kick */
    CHECK(pid_drum(0) == 112u && pid_drum(7) == 119u && pid_drum(8) == 120u && pid_drum(9) == 125u && pid_drum(11) == 127u);
    CHECK(KP_LEVEL == 121 && KP_PAN == 122 && KP_SEND_A == 123 && KP_SEND_B == 124 && KP_MODEL >= PID_COUNT);
    for (k = 0; k < PID_COUNT + 4u; k++)
        CHECK(pid_drum_k(k) == (k >= 112u && k < 120u ? (int32_t)k - 112 : k == 120u ? 8 : k >= 125u && k < 128u
                                                                                      ? (int32_t)k - 116 : -1));
    for (m = 0; m < DRUM_COUNT; m++) {
        param_sel_t sel = {0, 0, {0, 0}};
        sel.drum = (uint8_t)m;
        CHECK(kit_params(m) == (m >= DRUM_FX0 && m < DRUM_FX_END ? COUNT[m - DRUM_FX0] : m == DRUM_BLOOM || m == DRUM_SNICK || m == DRUM_FIZZ ? 6u : m == DRUM_SHOT
                                                                                || m == DRUM_PLUNK || m == DRUM_PALM ? 7u : 8u));
        for (k = 0; k < PID_DRUM_N; k++) {
            const param_def_t *d = params_def(&sel, pid_drum(k));
            CHECK((d != 0) == (k < kit_params(m)) && (!d || (d == &KIT_TABLES[m][k] && d->name[0])));
        }
        CHECK(params_def(&sel, KP_LEVEL) && params_def(&sel, KP_SEND_B) && params_def(&sel, KP_MODEL)
              && (params_def(&sel, KP_MODEL)->flags & PF_NOLOCK));
    }
    CHECK(kit_params(DRUM_COUNT) == 0u);
    /* RISER's and ALARM's DECAY is in beats, LASER's, ARCADE's and IMPACT's a time; SIREN and AIRHORN are held by
     * the note and have none */
    for (m = DRUM_FX0; m < DRUM_FX_END; m++) {
        int lng = m == DRUM_RISER || m == DRUM_ALARM, held = m == DRUM_SIREN || m == DRUM_HORN;
        CHECK(kit_decay_beats(m) == lng && kit_held(m) == held && (KIT_TABLES[m][1].fmt == PF_MS) == (!lng && !held));
    }
    CHECK(!kit_decay_beats(DRUM_KICK) && !kit_decay_beats(DRUM_COUNT) && !kit_held(DRUM_KICK));
    CHECK(kit_len_steps(0, 16) == 1 && kit_len_steps(5, 16) == 12 && kit_len_steps(6, 16) == 16);
    CHECK(kit_len_steps(7, 16) == 32 && kit_len_steps(6, 12) == 12 && kit_len_steps(7, 14) == 28);
    CHECK(kit_len_steps(6, 0) == 16 && kit_len_steps(-3, 16) == 1 && kit_len_steps(99, 16) == 32);
    /* each lasts what its DECAY says: every choice, at two tempos and in 3/4, at each rate. The sound is there to
     * the length's end (its last block over -40 dB within 12 ms before it and 150 ms after: the release) */
    grv_boff = 0;
    for (k = 0; k < 2u; k++)
        for (t = 0; t < 3u; t++)
            for (s = 0; s < 8u; s++)
                for (r = 0; r < ENGINE_RATES; r += (s == 6u ? 1u : 2u)) {
                    double want, tol = 12.0e-3 * (double)GROOVE_SR;
                    blen_t o;
                    m = LONG[k];
                    fdefaults(&c.c, m);
                    c.c.p[PID_DRUM + 1] = (int32_t)s;
                    if (m == DRUM_ALARM)
                        c.c.p[PID_DRUM + 6] = 100;    /* DUTY full: no gap at the end */
                    if (m == DRUM_RISER)
                        c.c.p[PID_DRUM + 4] = 0;      /* NOISE none: the level to the frame (noise has no steady peak) */
                    c.spp = GROOVE_SR * 15.0f / TP[t].bpm;
                    c.bar = TP[t].bar;
                    want = (double)(s < 6u ? STEPS[s] : s == 6u ? (float)c.bar : 2.0f * (float)c.bar) * (double)c.spp;
                    o = brun(&c, r);
                    if (o.last_at < want - tol || o.last_at > want + 0.15 * (double)GROOVE_SR || o.end < want) {
                        bad++;
                        printf("  FX: %s DECAY %u at %g BPM bar %d rate %u: %.0f frames, sounds to %.0f, ends %.0f\n",
                               DRUM_NAMES[m], (unsigned)s, (double)TP[t].bpm, (int)c.bar, (unsigned)r, want, o.last_at,
                               o.end);
                    }
                    /* a RISER is loudest in its last 12 ms: a step a bar before a downbeat lands on it */
                    if (m == DRUM_RISER && (o.peak_at < want - tol || o.peak_at > want + (double)(2u * GROOVE_CTL))) {
                        bad++;
                        printf("  FX: RISER DECAY %u at %g BPM bar %d rate %u: peaks at %.0f of %.0f frames\n",
                               (unsigned)s, (double)TP[t].bpm, (int)c.bar, (unsigned)r, o.peak_at, want);
                    }
                }
    CHECK(bad == 0);
    /* .. with its tremolo full, its sweep falling and in REPEAT's restarts too, and with no tempo told: 120 BPM in
     * 4/4 */
    fdefaults(&c.c, DRUM_RISER);
    c.c.p[PID_DRUM + 2] = -48, c.c.p[PID_DRUM + 4] = 0, c.c.p[PID_DRUM + 5] = 100, c.c.p[pid_drum(8)] = 6;
    c.spp = GROOVE_SR * 15.0f / 90.0f, c.bar = 16;
    {
        blen_t o = brun(&c, 0);
        double want = 16.0 * (double)c.spp;
        CHECK(o.peak_at > want - 0.012 * (double)GROOVE_SR && o.peak_at <= want + (double)(2u * GROOVE_CTL));
        c.spp = 0.0f, c.bar = 0;
        o = brun(&c, 0);
        want = 16.0 * (double)GROOVE_SR * 15.0 / 120.0;
        CHECK(o.last_at > want - 0.012 * (double)GROOVE_SR && o.last_at < want + 0.15 * (double)GROOVE_SR);
    }
    /* SIREN and AIRHORN sound for as long as the note is held, then for their RELEASE: let go after 0.1, 0.5 and 2 s
     * (a short RELEASE: the sound is there to the note-off, at full level just before it, gone 250 ms after), at
     * every rate; never let go: the cap ends it (30 s and the release) */
    bad = 0;
    for (k = 0; k < 2u; k++)
        for (t = 0; t < 3u; t++)
            for (r = 0; r < ENGINE_RATES; r++) {
                static const uint32_t HOLD[3] = {4416u, 22080u, 88320u};
                blen_t o;
                m = k ? DRUM_HORN : DRUM_SIREN;
                fdefaults(&c.c, m);
                c.c.p[m == DRUM_SIREN ? PID_DRUM + 7u : pid_drum(8)] = 20;   /* RELEASE: 26 / 55 ms */
                if (m == DRUM_SIREN)
                    c.c.p[PID_DRUM + 6] = 0;          /* ATTACK at its shortest */
                c.spp = 0.0f, c.bar = 0;
                grv_boff = HOLD[t];
                o = brun(&c, r);
                if (o.last_at < (double)HOLD[t] || o.last_at > (double)HOLD[t] + 0.25 * (double)GROOVE_SR
                    || o.end < (double)HOLD[t] || o.end > (double)HOLD[t] + 0.5 * (double)GROOVE_SR || o.peak < 0.2f) {
                    bad++;
                    printf("  FX: %s held %u frames at rate %u: sounds to %.0f, ends %.0f, peak %g\n", DRUM_NAMES[m],
                           (unsigned)HOLD[t], (unsigned)r, o.last_at, o.end, (double)o.peak);
                }
            }
    grv_boff = 0;
    for (k = 0; k < 2u; k++) {
        uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i;
        float b[GROOVE_CTL], last = 0.0f;
        engine_note_t n;
        int alive = 1;
        m = k ? DRUM_HORN : DRUM_SIREN;
        fdefaults(&c.c, m);
        n.note = 0, n.vel = 127, n.accent = 1, n.kit = 1, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
        n.get = fget, n.getf = 0, n.ctx = &c.c;
        engine_note_rate(&n, 0);
        n.pitch = 0.0f, n.rel = 0.0f;
        KIT_OPS.note_on(st, &n);
        while (alive && f < 40u * 44118u) {
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            alive = KIT_OPS.render(st, b, GROOVE_CTL);
            if (f < 29u * 44118u)
                for (i = 0; i < GROOVE_CTL; i++)
                    last = fm_maxf(last, fm_fabsf(b[i]));
            f += GROOVE_CTL;
        }
        if (alive || f < 30u * 44100u || f > 35u * 44118u || last < 0.2f) {
            bad++;
            printf("  FX: %s never let go: ended %d after %u frames\n", DRUM_NAMES[m], !alive, (unsigned)f);
        }
        KIT_OPS.note_off(st);         /* (a note-off after its end, and on a one-shot: nothing) */
    }
    CHECK(bad == 0);
    /* LASER's DIVE: the pitch starts DIVE semitones from TUNE (P ATK at its lowest) and ends on TUNE: +24 two octaves
     * over it, -24 two under, +-48 four (held inside the pitch's floor and ceiling) */
    {
        static const int32_t DIVE[4] = {24, -24, 48, -48};
        fctx_t x;
        for (k = 0; k < 4u; k++) {
            double f0, f1, tune, want;
            fdefaults(&x, DRUM_LASER);
            x.p[PID_DRUM] = 60;       /* TUNE 343 Hz */
            x.p[PID_DRUM + 1] = 127, x.p[PID_DRUM + 2] = DIVE[k], x.p[PID_DRUM + 3] = 100;   /* P DEC 560 ms */
            x.p[PID_DRUM + 4] = 0, x.p[PID_DRUM + 6] = 0, x.p[pid_drum(10)] = 0;   /* P ATK none, a sine, no TICK */
            tune = (double)params_phys(&KIT_TABLES[DRUM_LASER][0], 60);
            (void)frun(&x, 0, grv_fa);
            f0 = fpitch(0, DIVE[k] < 0 ? 4410u : 882u);   /* (the first 20 ms; a low start: 100 ms) */
            f1 = fpitch(44118u, 66177u);
            want = tune * (double)fm_exp2f((float)DIVE[k] * (1.0f / 12.0f));
            want = want < 16.0 ? 16.0 : want;
            CHECK(f1 > tune * 0.99 && f1 < tune * 1.01);
            CHECK(DIVE[k] > 0 ? f0 > want * 0.80 && f0 < want * 1.02 : f0 < want * 1.45 && f0 > want * 0.98);
            if (!(f1 > tune * 0.99 && f1 < tune * 1.01))
                printf("  FX: LASER DIVE %d: starts %.1f Hz (%.1f), ends %.1f Hz (TUNE %.1f)\n", (int)DIVE[k], f0, want,
                       f1, tune);
        }
        CHECK(KIT_TABLES[DRUM_LASER][2].min == -48 && KIT_TABLES[DRUM_LASER][2].max == 48);
        /* P ATK: the pitch goes out to DIVE first (it starts on TUNE) */
        fdefaults(&x, DRUM_LASER);
        x.p[PID_DRUM] = 60, x.p[PID_DRUM + 1] = 127, x.p[PID_DRUM + 2] = 24, x.p[PID_DRUM + 3] = 100;
        x.p[PID_DRUM + 4] = 100, x.p[PID_DRUM + 6] = 0, x.p[pid_drum(10)] = 0;   /* P ATK 134 ms */
        (void)frun(&x, 0, grv_fa);
        CHECK(fpitch(0, 441u) < 343.0 * 1.25 && fpitch(5500u, 6300u) > 343.0 * 3.0);
    }
    /* ROLL: 200 rolls a model, each parameter inside its registered range (its recipe's part of it), every one
     * finite, under full scale, heard, and ending (a held model let go after 0.5 s); two rolls differ; not an FX
     * model: none */
    {
        fctx_t x;
        uint32_t rng = 20261206u, same = 0, n;
        int16_t v[PID_DRUM_N], w[PID_DRUM_N];
        bad = 0;
        for (m = DRUM_FX0; m < DRUM_FX_END; m++)
            for (k = 0; k < 200u; k++) {
                fstat_t a;
                fdefaults(&x, m);
                n = kit_roll(m, &rng, v);
                CHECK(n == kit_params(m));
                for (s = 0; s < n; s++) {
                    CHECK(v[s] >= KIT_TABLES[m][s].min && v[s] <= KIT_TABLES[m][s].max);
                    x.p[pid_drum(s)] = v[s];
                    same += k && v[s] == w[s];
                    w[s] = v[s];
                }
                a = frun(&x, 0, grv_fa);
                if (a.bad || !a.ended || a.peak >= 1.0f || a.peak < 0.02f) {
                    bad++;
                    printf("  FX: %s roll %u: peak %g, bad %d, ended %d\n", DRUM_NAMES[m], (unsigned)k, (double)a.peak,
                           a.bad, a.ended);
                }
            }
        CHECK(bad == 0 && same < 7u * 200u * 3u);
        CHECK(kit_roll(DRUM_KICK, &rng, v) == 0u && kit_roll(DRUM_COUNT, &rng, v) == 0u);
    }
    /* a value from before 0.4.0 in an FX sound's words (any 16-bit number): the voice still plays, bounded */
    {
        fctx_t x;
        uint32_t rng = 99u;
        bad = 0;
        for (m = DRUM_FX0; m < DRUM_FX_END; m++)
            for (k = 0; k < 60u; k++) {
                fstat_t a;
                fdefaults(&x, m);
                for (s = 0; s < PID_DRUM_N; s++) {
                    rng = rng * 1664525u + 1013904223u;
                    x.p[pid_drum(s)] = (int32_t)(rng >> 16) % 300 - 150;
                }
                a = frun(&x, 0, grv_fa);
                if (a.bad || !a.ended || a.peak >= 1.0f) {
                    bad++;
                    printf("  FX: %s wild %u: peak %g, bad %d, ended %d\n", DRUM_NAMES[m], (unsigned)k, (double)a.peak,
                           a.bad, a.ended);
                }
            }
        CHECK(bad == 0);
    }
    /* the SFX factory kit: the last one, the seven models once each, a kick first */
    {
        const factory_kit_t *K = &FACTORY_KITS[KIT_FACTORY - 1u];
        CHECK(K->name[0] == 'S' && K->name[1] == 'F' && K->name[2] == 'X' && !K->name[3]);
        CHECK(K->s[0].model == DRUM_KICK);
        for (m = DRUM_FX0; m < DRUM_FX_END; m++) {
            uint32_t cnt = 0;
            for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
                cnt += K->s[s].model == m;
            sfx += cnt == 1u;
        }
        CHECK(sfx == 7u);
    }
}

/* (0.5.9) the third kit's hats' shared blocks (kit_circuit.c KC_H8_BLOCKS, two): a hit takes a free one; with
 * none free, the block of its own track's hat (the hit chokes it) before another track's, and the voice whose block
 * was taken falls away from its last sample (no step) and ends within a few ms, while the other plays on as if alone;
 * a block whose voice the pool reused is taken first; a hit that ends gives its block back */
static uint32_t hb_run(uint32_t *st, float *b, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        b[i] = 0.0f;
    return (uint32_t)KIT_OPS.render(st, b, n);
}
static void hb_on(uint32_t *st, fctx_t *c, uint32_t m, uint32_t trk)
{
    engine_note_t n;
    uint32_t i;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
    fdefaults(c, m);
    n.note = 0, n.vel = 127, n.accent = 1, n.kit = 1, n.lane = 0, n.legato = 0;
    n.rsv[0] = (uint8_t)trk, n.rsv[1] = 0;
    n.get = fget, n.getf = 0, n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f, n.rel = 0.0f;
    KIT_OPS.note_on(st, &n);
}
static void hat_blocks(void)
{
    static uint32_t A[ENGINE_VOICE_BYTES / 4u], B[ENGINE_VOICE_BYTES / 4u], C[ENGINE_VOICE_BYTES / 4u];
    static float a[256], b[256], ref[256 * 8];
    fctx_t ca, cb, cc;
    uint32_t i, k, ends = 0;
    float last, jump = 0.0f, dev = 0.0f;
    /* B alone: what it plays undisturbed (8 blocks from its hit; A struck first and silent, for the same noise) */
    kit_seed_reset();
    hb_on(A, &ca, DRUM_SWISH, 1u);
    hb_on(B, &cb, DRUM_SWISH, 2u);
    for (k = 0; k < 8u; k++)
        hb_run(B, ref + 256u * k, 256u);
    /* A (track 1) and B (track 2) on the two blocks, 4 blocks in; then C, track 1's closed hat: it takes A's */
    kit_seed_reset();
    hb_on(A, &ca, DRUM_SWISH, 1u);
    hb_on(B, &cb, DRUM_SWISH, 2u);
    for (k = 0; k < 4u; k++) {
        hb_run(A, a, 256u);
        CHECK(hb_run(B, b, 256u));
        for (i = 0; i < 256u; i++)
            dev = fm_maxf(dev, fm_fabsf(b[i] - ref[256u * k + i]));
    }
    last = a[255];
    CHECK(fm_fabsf(last) > 1e-4f);   /* (A is sounding when its block goes) */
    hb_on(C, &cc, DRUM_CHICK, 1u);
    for (k = 4; k < 8u; k++) {
        uint32_t alive = hb_run(A, a, 256u);
        if (k == 4u)
            jump = fm_fabsf(a[0] - last);
        ends += !alive;
        CHECK(hb_run(B, b, 256u));
        for (i = 0; i < 256u; i++)
            dev = fm_maxf(dev, fm_fabsf(b[i] - ref[256u * k + i]));
        hb_run(C, a, 256u);
    }
    CHECK(jump < 0.05f * fm_fabsf(last) + 1e-6f);   /* A falls from where it was */
    CHECK(ends >= 2u && !hb_run(A, a, 256u));   /* .. and is over within its next two blocks */
    CHECK(dev == 0.0f);               /* B never heard any of it */
    /* B's voice memory taken by a new note (the pool reused it): its block is the next hit's, not C's */
    hb_on(B, &cb, DRUM_KICK, 2u);
    hb_on(A, &ca, DRUM_CHICK, 3u);
    CHECK(hb_run(C, a, 256u));        /* C plays on */
    while (hb_run(A, a, 256u))
        ;
    for (k = 0; k < 4000u && hb_run(C, a, 256u); k++)
        ;
    CHECK(k < 4000u);
    printf("  CIRCUIT hats' blocks: a taken block's voice falls %.5f from %.4f and ends; the other off by %g\n",
           (double)jump, (double)last, (double)dev);
    kit_seed_reset();
}

/* CIRCUIT (0.5.7): the family's sweep (every knob's ends, audible, the rate contract, the models told apart), the
 * ids appended after FX's as stored, its picklist group, a part for each by its General MIDI note, eight knobs a
 * model, no choke, no held model and no beat length; and each knob, at one end or the other, moves the render away from
 * the default's */
void test_kit_circuit(void)
{
    fctx_t c;
    uint32_t m, i, moved = 0;
    family("CIRCUIT", DRUM_CIRC0, DRUM_COUNT, 0);
    CHECK(DRUM_CIRC0 == 53 && DRUM_PUNCH == 53 && DRUM_SNIP == 59 && DRUM_BONK == 60 && DRUM_PALM == 66);   /* appended: stored ids */
    CHECK(DRUM_SNICK == 67 && DRUM_FIZZ == 68 && DRUM_CHICK == 69 && DRUM_SWISH == 70 && DRUM_COUNT == 71);   /* (0.5.9) */
    CHECK(DRUM_COUNT <= PARAM_KEYS);
    for (m = DRUM_CIRC0; m < DRUM_COUNT; m++) {
        /* (0.5.9: the four hats in the kit's one hi-hat group, as every family's are) */
        CHECK(drum_group(m) == DRUM_GRP_CIRCUIT && kit_params(m) >= KIT_PARAMS - 2u
              && DRUM_CHOKE[m] == (m >= DRUM_SNICK ? 1u : 0u));
        CHECK(!kit_held(m) && !kit_decay_beats(m) && DRUM_GM_NOTE[m] >= 35u && DRUM_GM_NOTE[m] <= 81u);
        CHECK(KIT_TABLES[m][0].name[0] == 'T' && KIT_TABLES[m][kit_params(m) - 1u].name[0]);
        for (i = 0; i < kit_params(m); i++) {   /* each knob, from its default to an end, changes what plays */
            const param_def_t *d = &KIT_TABLES[m][i];
            double far;
            fdefaults(&c, m);
            frun(&c, 0, grv_fa);
            c.p[pid_drum(i)] = d->min;
            frun(&c, 0, grv_fb);
            far = fapart();
            c.p[pid_drum(i)] = d->max;
            frun(&c, 0, grv_fb);
            far = far > fapart() ? far : fapart();
            if (far < 0.01) {
                moved++;
                printf("  CIRCUIT: %s %s barely moves from its default (%.4f apart)\n", DRUM_NAMES[m], d->name, far);
            }
        }
    }
    CHECK(moved == 0);
    CHECK(drum_group(DRUM_IMPACT) == DRUM_GRP_FX && drum_group(DRUM_SNIP) == DRUM_GRP_CIRCUIT);
    CHECK(!strcmp(DRUM_GROUP_NAMES[DRUM_GRP_CIRCUIT], "CIRCUIT"));
    {   /* a kit of the family saved and loaded: every sound's model and knobs as they were (no format change: the
         * ids are appended, a sound's model a byte) */
        static project_t A, B;
        uint32_t s, k;
        core_register_params();
        project_defaults(&A);
        for (s = 0; s < DRUM_COUNT - DRUM_CIRC0; s++) {   /* (both kit slots: 22 sounds) */
            project_reset_sound(&A, s / GROOVE_KIT_SOUNDS, s % GROOVE_KIT_SOUNDS, DRUM_CIRC0 + s);
            ks_set(A.ks[s / GROOVE_KIT_SOUNDS][s % GROOVE_KIT_SOUNDS].p, pid_drum(s % 6u),
                   KIT_TABLES[DRUM_CIRC0 + s][s % 6u].max);
        }
        CHECK(projfile_read(&B, (const uint8_t *)&A, projfile_len(&A)) == 0);
        for (s = 0; s < DRUM_COUNT - DRUM_CIRC0; s++) {
            const int16_t *a = A.ks[s / GROOVE_KIT_SOUNDS][s % GROOVE_KIT_SOUNDS].p;
            const int16_t *b = B.ks[s / GROOVE_KIT_SOUNDS][s % GROOVE_KIT_SOUNDS].p;
            CHECK(ks_model(b) == DRUM_CIRC0 + s);
            for (k = 0; k < KIT_PARAMS; k++)
                CHECK(ks_get(b, pid_drum(k)) == ks_get(a, pid_drum(k)));
        }
        CHECK(ks_get(B.ks[0][2].p, pid_drum(2)) == KIT_TABLES[DRUM_SLAP][2].max);
    }
    hat_blocks();
}
