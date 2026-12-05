/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's newer families, one suite each (ANALOG, FM DRUM, MODAL, FX: engines/kit_analog.c, kit_fm.c, kit_modal.c,
 * kit_fx.c):
 * every model at every knob's ends is finite, under full scale and ends; every knob is audible (its two ends sound
 * apart); the family's models are told apart at their defaults; each model keeps its level and length at 22 and
 * 11 kHz (the rate contract; their pitch: tests/unit/test_rate.c); the hats choke each other (engine.h DRUM_CHOKE;
 * the pool's fade: test_voice.c); the factory kits of each family write only values that differ from the defaults.
 * test_kit.c sweeps every model too (random mixes, DECAY's reach). FX besides: its long models last the beats
 * their DECAY says at the tempo and the bar the note-on is told, and a RISER is loudest at its length's end. */
#include <math.h>
#include "t.h"
#include "engines/kit.h"
#include "store/preset.h"
#include "groove.h"
#include "fastmath.h"

void test_kit_analog(void);
void test_kit_fm(void);
void test_kit_modal(void);
void test_kit_fx(void);

typedef struct { int32_t p[128]; } fctx_t;

static int32_t fget(const void *c, uint32_t id) { return ((const fctx_t *)c)->p[id & 127u]; }

static void fdefaults(fctx_t *c, uint32_t m)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    c->p[KP_MODEL] = (int32_t)m;
    for (i = 0; i < KIT_PARAMS; i++)
        c->p[PID_DRUM + i] = KIT_TABLES[m][i].def;
}

#define FCAP (44118u * 2u)            /* the first 2 s at 44.1 kHz */
#define FMAX (44118u * 12u)
static float grv_fa[FCAP], grv_fb[FCAP];

typedef struct {
    float peak;
    uint32_t frames;                  /* at the voice's rate, until it said it was done */
    int bad, ended;
} fstat_t;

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
    uint32_t m, i, j, bad = 0, mute = 0, alike = 0, rate = 0;
    for (m = m0; m < m1; m++) {
        fstat_t a, b;
        for (i = 0; i < KIT_PARAMS; i++) {
            const param_def_t *d = &KIT_TABLES[m][i];
            fdefaults(&c, m);
            c.p[PID_DRUM + i] = d->min;
            a = frun(&c, 0, grv_fa);
            c.p[PID_DRUM + i] = d->max;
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
            /* (at 11 kHz a hat's or a shaker's band is mostly over the Nyquist: only a sound there, not its level) */
            if (b.bad || !b.ended || b.peak < (j == 1u ? 0.4f * a.peak : 0.01f) || b.peak >= 1.0f || lr < 0.75f
                || lr > 1.33f) {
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
                    if (fd->pv[i].id1 - 1u >= PID_DRUM && fd->pv[i].id1 - 1u < PID_DRUM + KIT_PARAMS)
                        CHECK(fd->pv[i].v != KIT_TABLES[fd->model][fd->pv[i].id1 - 1u - PID_DRUM].def);
            }
            found += own == GROOVE_KIT_SOUNDS;
        }
        CHECK(found == kits);         /* one kit of the family alone (FX: none, its kit has a beat under it) */
    }
    printf("  %s: %u models, %u knobs at both ends, at 3 rates: %u bad, %u not audible, %u alike, %u off-rate\n",
           name, (unsigned)(m1 - m0), (unsigned)((m1 - m0) * KIT_PARAMS), (unsigned)bad, (unsigned)mute,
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

void test_kit_fx(void)
{
    static const uint32_t LONG[4] = {DRUM_SIREN, DRUM_HORN, DRUM_RISER, DRUM_ALARM};
    /* (90 and 140 BPM in 4/4, 120 in 3/4: frames a 16th = GROOVE_SR * 15 / BPM) */
    static const struct { float bpm; int32_t bar; } TP[3] = {{90.0f, 16}, {140.0f, 16}, {120.0f, 12}};
    static const float STEPS[6] = {1.0f, 2.0f, 4.0f, 6.0f, 8.0f, 12.0f};
    bctx_t c;
    uint32_t m, k, t, r, s, bad = 0, sfx = 0;
    family("FX", DRUM_FX0, DRUM_COUNT, 0);
    for (m = DRUM_FX0; m < DRUM_COUNT; m++)
        CHECK(!DRUM_CHOKE[m] && drum_group(m) == DRUM_GRP_FX);
    CHECK(drum_group(DRUM_BRONZE) == DRUM_GRP_MODAL);
    CHECK(DRUM_LASER == 46 && DRUM_IMPACT == 52 && DRUM_COUNT == 53);   /* stored ids: appended, in this order */
    /* the long models' DECAY is in beats, the short ones' a time */
    for (m = DRUM_FX0; m < DRUM_COUNT; m++) {
        int lng = m == DRUM_SIREN || m == DRUM_HORN || m == DRUM_RISER || m == DRUM_ALARM;
        CHECK(kit_decay_beats(m) == lng && (KIT_TABLES[m][1].fmt == PF_MS) == !lng);
    }
    CHECK(!kit_decay_beats(DRUM_KICK) && !kit_decay_beats(DRUM_COUNT));
    CHECK(kit_len_steps(0, 16) == 1 && kit_len_steps(5, 16) == 12 && kit_len_steps(6, 16) == 16);
    CHECK(kit_len_steps(7, 16) == 32 && kit_len_steps(6, 12) == 12 && kit_len_steps(7, 14) == 28);
    CHECK(kit_len_steps(6, 0) == 16 && kit_len_steps(-3, 16) == 1 && kit_len_steps(99, 16) == 32);
    /* each lasts what its DECAY says: every choice, at two tempos and in 3/4, at each rate. The sound is there to
     * the length's end (its last block over -40 dB within 12 ms before it and 150 ms after: the release) */
    for (k = 0; k < 4u; k++)
        for (t = 0; t < 3u; t++)
            for (s = 0; s < 8u; s++)
                for (r = 0; r < ENGINE_RATES; r += (s == 6u ? 1u : 2u)) {
                    double want, tol = 12.0e-3 * (double)GROOVE_SR;
                    blen_t o;
                    m = LONG[k];
                    fdefaults(&c.c, m);
                    c.c.p[PID_DRUM + 1] = (int32_t)s;
                    if (m == DRUM_SIREN)
                        c.c.p[PID_DRUM + 7] = 0;      /* FADE off: full to the end */
                    if (m == DRUM_ALARM)
                        c.c.p[PID_DRUM + 6] = 100;    /* DUTY full: no gap at the end */
                    if (m == DRUM_RISER)
                        c.c.p[PID_DRUM + 4] = 100;    /* TONE full: the level to the frame (noise has no steady peak) */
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
    /* .. with its tremolo full and its sweep falling too, and with no tempo told: 120 BPM in 4/4 */
    fdefaults(&c.c, DRUM_RISER);
    c.c.p[PID_DRUM + 2] = -48, c.c.p[PID_DRUM + 4] = 100, c.c.p[PID_DRUM + 5] = 100;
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
    /* the SFX factory kit: the last one, the seven models once each, a kick first */
    {
        const factory_kit_t *K = &FACTORY_KITS[KIT_FACTORY - 1u];
        CHECK(K->name[0] == 'S' && K->name[1] == 'F' && K->name[2] == 'X' && !K->name[3]);
        CHECK(K->s[0].model == DRUM_KICK);
        for (m = DRUM_FX0; m < DRUM_COUNT; m++) {
            uint32_t cnt = 0;
            for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
                cnt += K->s[s].model == m;
            sfx += cnt == 1u;
        }
        CHECK(sfx == 7u);
    }
}
