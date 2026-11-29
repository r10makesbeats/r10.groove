/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "pool.h"
#include "chain.h"
#include "../engines/bass.h"
#include "../engines/keys.h"
#include "../engines/strings.h"
#include "fastmath.h"

/* caps and costs: docs/DESIGN.md § Voices (the CPU bench, tools/bench.sh). Caps: VA and FM2 hold a 4-note chord;
 * BASS has a string each. Costs: a voice with the filter bypassed, per mille of one device core (an estimate);
 * the filter on adds VPOOL_FILTER_PM */
const uint8_t VPOOL_CAP[ENG_COUNT] = {16, GROOVE_BASS_LINES, 4, 4, GROOVE_STRINGS_SLOTS, GROOVE_BRASS_SLOTS, 6, 0};
const uint16_t VPOOL_COST_PM[ENG_COUNT] = {32, 44, 33, 28, 99, 44, 49, 0};   /* the dearest model: STRINGS plucked,
                                                                                * KEYS clav */
/* the models' own (tools/bench.sh, docs/DESIGN.md § CPU budget): KEYS by KEYS_MODEL, STRINGS by STR_MODE */
static const uint8_t KEYS_PM[KEYS_MODELS] = {27, 33, 49, 20};   /* TINE REED CLAV TOY */
static const uint8_t STR_PM[2] = {52, 99};                      /* BOWED PLUCKED */

uint32_t vpool_voice_pm(const seq_t *s, uint32_t t, uint32_t lane, uint32_t engine)
{
    int32_t m;
    if (engine == ENG_KEYS) {
        m = seq_value(s, t, lane, PID_ENGINE + KEYS_MODEL);
        return m >= 0 && m < KEYS_MODELS ? KEYS_PM[m] : VPOOL_COST_PM[ENG_KEYS];
    }
    if (engine == ENG_STRINGS) {
        m = seq_value(s, t, lane, PID_ENGINE + STR_MODE);
        return m >= 0 && m < 2 ? STR_PM[m] : VPOOL_COST_PM[ENG_STRINGS];
    }
    return VPOOL_COST_PM[engine < ENG_COUNT ? engine : 0];
}
#define VPOOL_FILTER_PM 28u
#define TAIL_K 0.9955f
#define VPOOL_ALL ((1u << GROOVE_VOICES) - 1u)   /* every voice's bit (a group's mask is 32 bits) */
typedef char grv_vpool_mask_fits[GROOVE_VOICES < 32u ? 1 : -1];                /* a stolen voice's tail: about 5 ms */

typedef struct {
    const vpool_t *p;
    uint8_t track, lane;
} vc_ctx_t;

/* -------------------------------------------------------------- values --- */
float vpool_value(const vpool_t *p, uint32_t t, uint32_t lane, uint32_t pid)
{
    float v = (float)seq_value(p->seq, t, lane, pid);
    uint32_t k;
    t &= 7u;
    for (k = 0; k < VPOOL_LFOS; k++) {
        const vc_mod_t *m = &p->mod[t][k];
        if (m->on && (uint32_t)m->dest == pid)
            v = fm_clampf(v + m->amt, m->lo, m->hi);
    }
    return v;
}

static float ctx_getf(const void *ctx, uint32_t pid)
{
    const vc_ctx_t *x = (const vc_ctx_t *)ctx;
    return vpool_value(x->p, x->track, x->lane, pid);
}

static int32_t ctx_get(const void *ctx, uint32_t pid)
{
    float v = ctx_getf(ctx, pid);
    return (int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f));
}

static float pv(const vpool_t *p, uint32_t t, uint32_t lane, uint32_t pid, const param_def_t *d)
{
    return params_physf(d, vpool_value(p, t, lane, pid));
}

/* the chain's inputs of a lane, in the order lane_values maps them */
static const uint8_t RAW_IDS[VPOOL_RAWS] = {
    PID_FILTER + CH_CUTOFF, PID_FILTER + CH_RESO, PID_FILTER + CH_TYPE, PID_FILTER + CH_KEYTRK,
    PID_FILTER + CH_ENVAMT, PID_FILTER + CH_VELAMT, PID_FENV + CH_ATK, PID_FENV + CH_DEC, PID_FENV + CH_SUS,
    PID_FENV + CH_REL, PID_FENV + CH_ACRV, PID_FENV + CH_DCRV, PID_AENV + CH_ATK, PID_AENV + CH_DEC,
    PID_AENV + CH_SUS, PID_AENV + CH_REL, PID_AENV + CH_ACRV, PID_AENV + CH_DCRV, PID_AENV + CH_AVEL, KP_LEVEL,
    KP_PAN, KP_SEND_A, KP_SEND_B};

/* the lane's chain values for this tick (once a tick per lane; mapped again only when an input moved: the
 * exponential curves cost a log and an exp each) */
static const vc_lane_t *lane_values(vpool_t *p, uint32_t tick, uint32_t t, uint32_t lane)
{
    vc_lane_t *L = &p->lc[lane % GROOVE_LANES];
    float w[VPOOL_RAWS], res, vol, pan, x;
    const float *r = w;
    uint32_t i, n = lane >= GROOVE_TRACKS ? VPOOL_RAWS : VPOOL_RAWS - 4u, same = L->stamp != 0u;
    if (L->stamp == tick)
        return L;
    for (i = 0; i < n; i++) {
        w[i] = vpool_value(p, t, lane, RAW_IDS[i]);
        same &= w[i] == L->raw[i];
    }
    L->stamp = tick;
    if (same)
        return L;
    for (i = 0; i < n; i++)
        L->raw[i] = w[i];
    L->cut_oct = fm_log2f(params_physf(&CH_FILTER[CH_CUTOFF], r[0]));
    res = params_physf(&CH_FILTER[CH_RESO], r[1]);
    L->k = 2.0f - (2.0f - SVF_KMIN) * res;
    L->comp = 1.0f / (1.0f + res);    /* the resonant peak may ring, the level may not run away */
    L->type = (uint8_t)fm_clampf(r[2] + 0.5f, 0.0f, (float)(SVF_TYPES - 1));
    L->keytrk = params_physf(&CH_FILTER[CH_KEYTRK], r[3]) * (1.0f / 12.0f);
    L->envamt = params_physf(&CH_FILTER[CH_ENVAMT], r[4]) * CH_ENV_OCT;
    L->velamt = params_physf(&CH_FILTER[CH_VELAMT], r[5]) * CH_VEL_OCT;
    env_set(&L->fenv, params_physf(&CH_FENV[CH_ATK], r[6]), params_physf(&CH_FENV[CH_DEC], r[7]),
            params_physf(&CH_FENV[CH_SUS], r[8]), params_physf(&CH_FENV[CH_REL], r[9]), r[10], r[11]);
    env_set(&L->aenv, params_physf(&CH_AENV[CH_ATK], r[12]), params_physf(&CH_AENV[CH_DEC], r[13]),
            params_physf(&CH_AENV[CH_SUS], r[14]), params_physf(&CH_AENV[CH_REL], r[15]), r[16], r[17]);
    L->velsens = params_physf(&CH_AENV[CH_AVEL], r[18]);
    L->open = L->type == SVF_LP && L->cut_oct >= 14.05f && res <= 0.0f && L->envamt == 0.0f && L->velamt == 0.0f
              && L->keytrk == 0.0f;   /* 14.05: about 17 kHz and up: LP there does nothing audible */
    /* the track's volume, pan and sends are the mix's (after the inserts, core/mix.c). A kit sound's own level and
     * pan are here: constant power, scaled so the centre is 1 a side (the track's pan law then gives the old
     * single-stage law: a hard-panned sound at a centred track is 1 on its side) */
    L->sa = L->sb = 0.0f;
    if (lane >= GROOVE_TRACKS) {
        vol = r[19] * (1.0f / 100.0f);
        pan = r[20] * (1.0f / 50.0f);
        x = fm_clampf((pan + 1.0f) * 0.5f, 0.0f, 1.0f);
        L->gl = fm_sqrtf(2.0f - 2.0f * x) * vol;
        L->gr = fm_sqrtf(2.0f * x) * vol;
        L->sa = r[21] * (1.0f / 127.0f);
        L->sb = r[22] * (1.0f / 127.0f);
    } else {
        L->gl = L->gr = 1.0f;
    }
    return L;
}

/* ----------------------------------------------------------------- LFOs --- */
static void lfo_tick(vpool_t *p, uint32_t gi)
{
    const project_t *P = p->seq->prj;
    vc_grp_t *G = &p->g[gi];
    float spp = seq_spp(p->seq);
    int started = p->seq->tp.playing && !G->was_playing;
    uint32_t t, k;
    G->was_playing = p->seq->tp.playing;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        param_sel_t sel = {0, 0, {0, 0}};
        int have_sel = 0;
        if (p->grp[t] != gi)          /* the other group's track (its core runs its LFOs) */
            continue;
        for (k = 0; k < VPOOL_LFOS; k++) {
            uint32_t b = PID_LFO1 + 8u * k, shape, sync, mode;
            int32_t dest;
            float depth = vpool_value(p, t, t, b + CH_DEPTH) * 0.01f, inc, out;
            vc_mod_t *m = &p->mod[t][k];
            const param_def_t *d;
            if (depth == 0.0f) {      /* off: no cost (its phase waits) */
                m->on = 0;
                continue;
            }
            dest = seq_value(p->seq, t, t, b + CH_DEST);
            shape = (uint32_t)fm_clampf(vpool_value(p, t, t, b + CH_SHAPE) + 0.5f, 0.0f, (float)(LFO_SHAPES - 1));
            sync = (uint32_t)fm_clampf(vpool_value(p, t, t, b + CH_SYNC) + 0.5f, 0.0f, (float)(LFO_SYNCS - 1));
            mode = (uint32_t)fm_clampf(vpool_value(p, t, t, b + CH_MODE) + 0.5f, 0.0f, (float)(LFO_MODES - 1));
            if (sync)
                inc = (float)GROOVE_CTL / (LFO_SYNC_STEPS[sync] * fm_maxf(spp, 1.0f));
            else
                inc = pv(p, t, t, b + CH_RATE, &CH_LFO[k][CH_RATE]) * ((float)GROOVE_CTL / GROOVE_SR);
            if (started && sync && mode == LFO_FREE)   /* a synced free LFO sits on the bar */
                lfo_restart(&p->lfo[t][k], vpool_value(p, t, t, b + CH_PHASE) * 0.01f);
            out = lfo_run(&p->lfo[t][k], shape, mode, inc);
            if (!have_sel) {
                sel = project_sel(P, t, 0);
                have_sel = 1;
            }
            d = dest >= 0 ? params_def(&sel, (uint32_t)dest) : 0;
            m->on = (uint8_t)(d && !(d->flags & PF_NOLOCK) && depth != 0.0f && dest != (int32_t)(b + CH_DEST));
            m->dest = (int16_t)dest;
            if (m->on) {
                m->amt = out * depth * (float)(d->max - d->min);
                m->lo = (float)d->min;
                m->hi = (float)d->max;
            }
        }
    }
}

/* -------------------------------------------------------------- voices --- */
static void engine_note(vc_voice_t *v, engine_note_t *n, vc_ctx_t *x, const vpool_t *p)
{
    x->p = p;
    x->track = v->track;
    x->lane = v->lane;
    n->note = v->note;
    n->vel = v->vel;
    n->accent = v->accent;
    n->kit = v->kit;
    n->lane = (uint8_t)(v->kit ? (v->lane - GROOVE_TRACKS) % GROOVE_KIT_SOUNDS : 0u);
    n->rsv[0] = n->rsv[1] = n->rsv[2] = 0;
    n->get = ctx_get;
    n->getf = ctx_getf;
    n->ctx = x;
}

/* the voice's control for the next frames (a tick, or what is left of it): envelopes, targets, ramps.
 * first: a new voice (start at the targets, but the amp, which ramps up from 0) */
static void control(vpool_t *p, uint32_t tick, vc_voice_t *v, uint32_t frames, int first)
{
    const vc_lane_t *L = lane_values(p, tick, v->track, v->lane);
    engine_control_fn ctl = engine_control(v->engine);
    float fr = (float)frames, inv = 1.0f / fr, a, fe, oct, vg;
    svf_coef_t c;
    a = env_run(&v->aenv, &L->aenv, fr);
    fe = env_run(&v->fenv, &L->fenv, fr);
    vg = 1.0f - L->velsens * (1.0f - (float)v->vel * (1.0f / 127.0f));
    a *= vg;
    if (v->choke) {                   /* a straight fade to zero, then the voice ends */
        v->chk = fm_maxf(v->chk - fr * (1000.0f / (VPOOL_CHOKE_MS * GROOVE_SR)), 0.0f);
        a *= v->chk;
        if (v->chk <= 0.0f)
            v->aenv.stage = ENV_IDLE;
    }
    v->damp = (a - v->amp) * inv;
    /* filter */
    v->ftype = L->type;
    if (L->open && fe >= 0.0f) {
        v->fbyp = 1;
    } else {
        oct = L->cut_oct + L->keytrk * (v->kit ? 0.0f : (float)v->note - 60.0f) + L->envamt * fe
              + L->velamt * ((float)v->vel * (1.0f / 127.0f) - 1.0f);
        svf_coef(&c, fm_exp2f(fm_clampf(oct, 4.0f, 14.3f)), L->k);
        if (first || v->fbyp) {       /* start at the target; from a bypass, warm up on the input */
            if (v->fbyp && !first) {
                v->f.ic1 = 0.0f;
                v->f.ic2 = L->type == SVF_LP ? v->xin : 0.0f;
            }
            v->c = c;
            v->dc.a1 = v->dc.a2 = v->dc.a3 = v->dc.k = 0.0f;
        } else {
            v->dc.a1 = (c.a1 - v->c.a1) * inv;
            v->dc.a2 = (c.a2 - v->c.a2) * inv;
            v->dc.a3 = (c.a3 - v->c.a3) * inv;
            v->dc.k = (c.k - v->c.k) * inv;
        }
        v->fbyp = 0;
    }
    /* volume, pan (the filter's level compensation folded in) */
    {
        float comp = v->fbyp ? 1.0f : L->comp;
        if (first) {
            v->gl = L->gl * comp;
            v->gr = L->gr * comp;
            v->dgl = v->dgr = 0.0f;
        } else {
            v->dgl = (L->gl * comp - v->gl) * inv;
            v->dgr = (L->gr * comp - v->gr) * inv;
        }
        v->sa = L->sa;
        v->sb = L->sb;
    }
    if (ctl) {
        engine_note_t n;
        vc_ctx_t x;
        engine_note(v, &n, &x, p);
        ctl(v->st, &n);
    }
}

static void tick_all(vpool_t *p, uint32_t gi)
{
    vc_grp_t *G = &p->g[gi];
    uint32_t i, t, act = 0, pm = 0;
    G->tick++;                        /* (the lanes' cache is stamped with it: 0 never matches; both groups count
                                       * the same ticks, so a lane that changes group keeps a stamp that cannot match) */
    if (!G->tick)
        G->tick = 1u;
    lfo_tick(p, gi);
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (p->grp[t] == gi)
            p->trk_pm[t] = 0;
    for (i = 0; i < GROOVE_VOICES; i++) {
        vc_voice_t *v = &p->v[i];
        uint32_t c;
        if (!(G->mask >> i & 1u) || !v->on)
            continue;
        if ((v->aenv.stage == ENV_IDLE || (v->choke && v->chk <= 0.0f)) && v->amp < 1e-6f) {   /* silent */
            v->on = 0;
            continue;
        }
        control(p, G->tick, v, GROOVE_CTL, 0);
        act++;
        c = v->cpm + (v->fbyp ? 0u : VPOOL_FILTER_PM);
        pm += c;
        p->trk_pm[v->track & 7u] += c;
    }
    G->active = (uint8_t)act;
    G->pm = pm;
}

static void ensure_tick(vpool_t *p, uint32_t gi)
{
    vc_grp_t *G = &p->g[gi];
    if (G->pos == 0 && !G->ticked) {
        tick_all(p, gi);
        G->ticked = 1;
    }
}

/* the totals for the UI and the governor: both groups' */
static void totals(vpool_t *p)
{
    uint32_t pm = p->g[0].pm + p->g[1].pm;
    p->active = (uint8_t)(p->g[0].active + p->g[1].active);
    p->cpu_pm = (uint16_t)(pm > 65535u ? 65535u : pm);
    p->steals = p->g[0].steals + p->g[1].steals;
}

void vpool_init(vpool_t *p, const seq_t *s)
{
    uint8_t *b = (uint8_t *)p;
    uint32_t i, k;
    for (i = 0; i < (uint32_t)sizeof *p; i++)
        b[i] = 0;
    p->seq = s;
    p->g[0].mask = VPOOL_ALL;   /* one group: every voice */
    for (i = 0; i < GROOVE_TRACKS; i++)
        for (k = 0; k < VPOOL_LFOS; k++)
            lfo_init(&p->lfo[i][k], 0x9E3779B9u * (i * VPOOL_LFOS + k + 1u));
}

/* the oldest released voice among those that match, else the oldest; GROOVE_VOICES: none match */
static uint32_t victim(const vpool_t *p, uint32_t mask, int track, int lane)
{
    uint32_t i, best = GROOVE_VOICES, rel = 0;
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        int r;
        if (!(mask >> i & 1u) || !v->on || (track >= 0 && v->track != track) || (lane >= 0 && v->lane != lane))
            continue;
        r = !v->gate;
        if (best == GROOVE_VOICES || (r && !rel) || (r == (int)rel && v->age < p->v[best].age)) {
            best = i;
            rel = (uint32_t)r;
        }
    }
    return best;
}

/* BASS legato: the track's newest held BASS voice, when its GLIDE is up; GROOVE_VOICES: none */
static uint32_t legato_voice(const vpool_t *p, uint32_t mask, uint32_t t, uint32_t lane)
{
    uint32_t i, best = GROOVE_VOICES;
    if (seq_value(p->seq, t, lane, PID_ENGINE + BASS_GLIDE) <= 0)
        return GROOVE_VOICES;
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        if ((mask >> i & 1u) && v->on && v->gate && v->track == t && v->engine == ENG_BASS && !v->kit
            && (best == GROOVE_VOICES || v->age > p->v[best].age))
            best = i;
    }
    return best;
}

/* a kit hit fades out the sound's own ringing hit (one drum struck again), and the track's voices in its model's
 * choke group */
static void choke(vpool_t *p, uint32_t mask, uint32_t t, uint32_t lane, uint32_t model)
{
    uint32_t i, g = model < DRUM_COUNT ? DRUM_CHOKE[model] : 0u;
    for (i = 0; i < GROOVE_VOICES; i++) {
        vc_voice_t *v = &p->v[i];
        if ((mask >> i & 1u) && v->on && v->kit && v->track == t && !v->choke
            && (v->lane == lane || (g && v->model < DRUM_COUNT && DRUM_CHOKE[v->model] == g))) {
            v->choke = 1;
            v->chk = 1.0f;
        }
    }
}

void vpool_note_on(vpool_t *p, uint32_t t, uint32_t lane, uint32_t note, uint32_t vel, uint32_t accent)
{
    const project_t *P = p->seq->prj;
    uint32_t engine = P->trk[t & 7u].engine, i, n = 0, pick = GROOVE_VOICES, ns = 0, gi, mask;
    int kit = lane >= GROOVE_TRACKS;
    vc_grp_t *G;
    vc_voice_t *v;
    engine_note_t en;
    vc_ctx_t x;
    float tl, tr;
    t &= 7u;
    gi = p->grp[t] & 1u;              /* the track's group: only its voices (the other core has the rest) */
    G = &p->g[gi];
    mask = G->mask;
    ensure_tick(p, gi);
    if (engine == ENG_BASS && !kit && (pick = legato_voice(p, mask, t, lane)) < GROOVE_VOICES) {
        v = &p->v[pick];              /* legato: the same voice, its state kept: the engine slides */
        v->note = (uint8_t)note;
        v->vel = (uint8_t)(vel > 127u ? 127u : vel);
        v->accent = (uint8_t)(accent != 0u);
        v->age = ++G->vage;
        engine_note(v, &en, &x, p);
        engine_ops(engine)->note_on(v->st, &en);
        return;
    }
    pick = GROOVE_VOICES;
    if (kit) {
        int32_t m = seq_value(p->seq, t, lane, KP_MODEL);
        choke(p, mask, t, lane, (uint32_t)(m < 0 ? 0 : m));
    }
    for (i = 0; i < GROOVE_VOICES; i++)
        if ((mask >> i & 1u) && p->v[i].on && p->v[i].track == t) {
            n++;
            ns += p->v[i].lane == lane;
        }
    if (kit && ns >= VPOOL_PER_SOUND)
        pick = victim(p, mask, (int)t, (int)lane);
    else if (n >= VPOOL_CAP[engine < ENG_COUNT ? engine : 0])
        pick = victim(p, mask, (int)t, -1);
    for (i = 0; i < GROOVE_VOICES && pick == GROOVE_VOICES; i++)
        if ((mask >> i & 1u) && !p->v[i].on)
            pick = i;
    if (pick == GROOVE_VOICES)
        pick = victim(p, mask, -1, -1);
    if (pick == GROOVE_VOICES)        /* (a group with no voice: vpool_split does not leave one with notes so) */
        return;
    v = &p->v[pick];
    tl = v->tl;
    tr = v->tr;
    if (v->on) {                      /* stolen: its last output fades under the new note */
        tl += v->ol;
        tr += v->orr;
        G->steals++;
    }
    {
        uint8_t *b = (uint8_t *)v;
        for (i = 0; i < (uint32_t)sizeof *v; i++)
            b[i] = 0;
    }
    v->tl = tl;
    v->tr = tr;
    v->on = 1;
    v->gate = 1;
    v->track = (uint8_t)t;
    v->lane = (uint8_t)lane;
    v->note = (uint8_t)note;
    v->vel = (uint8_t)(vel > 127u ? 127u : vel);
    v->accent = (uint8_t)(accent != 0u);
    v->engine = (uint8_t)engine;
    v->kit = (uint8_t)kit;
    if (kit) {
        int32_t m = seq_value(p->seq, t, lane, KP_MODEL);
        v->model = (uint8_t)(m < 0 || m >= DRUM_COUNT ? 0 : m);
    }
    v->fbyp = 1;
    v->cpm = (uint8_t)vpool_voice_pm(p->seq, t, lane, engine);
    v->age = ++G->vage;
    for (i = 0; i < VPOOL_LFOS; i++) {   /* RETRIG and ONE SHOT LFOs restart on a note of the track */
        uint32_t b = PID_LFO1 + 8u * i;
        uint32_t mode = (uint32_t)seq_value(p->seq, t, t, b + CH_MODE);
        if (mode == LFO_RETRIG || mode == LFO_ONESHOT)
            lfo_restart(&p->lfo[t][i], (float)seq_value(p->seq, t, t, b + CH_PHASE) * 0.01f);
    }
    p->lc[lane % GROOVE_LANES].stamp = 0;   /* the trig's locks: read again */
    env_start(&v->aenv);
    env_start(&v->fenv);
    engine_note(v, &en, &x, p);
    engine_ops(engine)->note_on(v->st, &en);
    control(p, G->tick, v, GROOVE_CTL - G->pos, 1);
}

void vpool_note_off(vpool_t *p, uint32_t t, uint32_t lane, uint32_t note)
{
    uint32_t i, best = GROOVE_VOICES, mask = p->g[p->grp[t & 7u] & 1u].mask;
    for (i = 0; i < GROOVE_VOICES; i++) {   /* the oldest held voice of that note */
        const vc_voice_t *w = &p->v[i];
        if ((mask >> i & 1u) && w->on && w->gate && w->track == (t & 7u) && w->lane == lane && w->note == note
            && (best == GROOVE_VOICES || w->age < p->v[best].age))
            best = i;
    }
    if (best < GROOVE_VOICES) {
        vc_voice_t *v = &p->v[best];
        v->gate = 0;
        if (!v->kit) {                /* a kit voice's envelope is one-shot */
            env_release(&v->aenv);
            env_release(&v->fenv);
        }
        engine_ops(v->engine)->note_off(v->st);
    }
}

/* a track's buffers for this block: zeroed at the first write; stereo (the mono part copied right) when asked and
 * the track has a right buffer. Returns the right buffer, or NULL while the track is mono */
static float *bus_track(vpool_bus_t *b, uint32_t t, int stereo)
{
    uint32_t bit = 1u << t, i;
    float *x = b->x[t], *y = b->y[t];
    if (!(b->used & bit)) {
        for (i = 0; i < b->n; i++)
            x[i] = 0.0f;
        if (y)
            for (i = 0; i < b->n; i++)
                y[i] = 0.0f;
        b->used |= (uint8_t)bit;
    }
    if (!y)
        return 0;
    if (stereo && !(b->stereo & bit)) {
        for (i = 0; i < b->n; i++)
            y[i] = x[i];
        b->stereo |= (uint8_t)bit;
    }
    return (b->stereo & bit) ? y : 0;
}

static void bus_sends(vpool_bus_t *b)
{
    uint32_t i;
    if (b->sends)
        return;
    for (i = 0; i < b->n; i++)
        b->sa[0][i] = b->sa[1][i] = b->sb[0][i] = b->sb[1][i] = 0.0f;
    b->sends = 1;
}

/* x: the track's (mono or left) buffer at the chunk, y its right one or NULL (mono: the voice is centred) */
static void render_voice(float *tmp, vc_voice_t *v, vpool_bus_t *b, uint32_t from, uint32_t n)
{
    float *x = tmp, amp = v->amp, gl = v->gl, gr = v->gr, tl = v->tl, tr = v->tr, y;
    float *ol, *orr;
    uint32_t i;
    int alive, panned = gl != gr || v->dgl != v->dgr || tl != tr;
    for (i = 0; i < n; i++)
        x[i] = 0.0f;
    alive = engine_ops(v->engine)->render(v->st, x, n);
    v->xin = x[n - 1u];
    if (!v->fbyp) {
        svf_coef_t c = v->c;
        svf_t f = v->f;
        uint32_t type = v->ftype;
        for (i = 0; i < n; i++) {
            c.a1 += v->dc.a1;
            c.a2 += v->dc.a2;
            c.a3 += v->dc.a3;
            c.k += v->dc.k;
            x[i] = svf_tick(&f, &c, x[i], type);
        }
        v->c = c;
        v->f.ic1 = fm_flush(f.ic1);
        v->f.ic2 = fm_flush(f.ic2);
    }
    orr = bus_track(b, v->track, panned);
    ol = b->x[v->track] + from;
    if (orr)
        orr += from;
    {
        /* the gains a frame: amp x pan, each ramping straight over the tick; their product ramped straight too
         * (both move little in a tick: the straight line is within a hair of their product) */
        float fn = (float)n, a1 = amp + v->damp * fn, l1 = gl + v->dgl * fn, r1 = gr + v->dgr * fn;
        float gl0 = amp * gl, gr0 = amp * gr, dl = (a1 * l1 - gl0) / fn, dr = (a1 * r1 - gr0) / fn;
        float sl0 = gl0, sr0 = gr0;
        if (!orr) {                   /* a mono track: the voice is centred (gl = gr) */
            tl = 0.5f * (tl + tr);
            if (tl == 0.0f) {
                for (i = 0; i < n; i++) {
                    gl0 += dl;
                    ol[i] += x[i] * gl0;
                }
            } else {
                for (i = 0; i < n; i++) {
                    gl0 += dl;
                    ol[i] += x[i] * gl0 + tl;
                    tl *= TAIL_K;
                }
            }
            gr0 = gl0;
            tr = tl;
        } else if (tl == 0.0f && tr == 0.0f) {
            for (i = 0; i < n; i++) {
                gl0 += dl;
                gr0 += dr;
                ol[i] += x[i] * gl0;
                orr[i] += x[i] * gr0;
            }
        } else {
            for (i = 0; i < n; i++) {
                gl0 += dl;
                gr0 += dr;
                ol[i] += x[i] * gl0 + tl;
                orr[i] += x[i] * gr0 + tr;
                tl *= TAIL_K;
                tr *= TAIL_K;
            }
        }
        if ((v->sa > 0.0f || v->sb > 0.0f) && b->sa[0]) {   /* a kit sound's own sends: after its level and pan */
            float *al = b->sa[0] + from, *ar = b->sa[1] + from, *bl = b->sb[0] + from, *br = b->sb[1] + from;
            float ka = v->sa, kb = v->sb;
            bus_sends(b);
            for (i = 0; i < n; i++) {
                float sl, sr;
                sl0 += dl;
                sr0 += dr;
                sl = x[i] * sl0;
                sr = x[i] * sr0;
                al[i] += sl * ka;
                ar[i] += sr * ka;
                bl[i] += sl * kb;
                br[i] += sr * kb;
            }
        }
        y = x[n - 1u];
        v->ol = y * gl0;
        v->orr = y * gr0;
        amp = a1;
        gl = l1;
        gr = r1;
    }
    v->amp = amp < 1e-7f ? 0.0f : amp;   /* (a ramp to 0 may end a hair below) */
    v->gl = gl;
    v->gr = gr;
    v->tl = fm_fabsf(tl) < 1e-6f ? 0.0f : tl;
    v->tr = fm_fabsf(tr) < 1e-6f ? 0.0f : tr;
    if (!alive)                       /* the engine ended (a drum hit): its output already was silent */
        v->on = 0;
}

static void render_tail(vc_voice_t *v, vpool_bus_t *b, uint32_t from, uint32_t n)
{
    float tl = v->tl, tr = v->tr, *l, *r = bus_track(b, v->track, tl != tr);
    uint32_t i;
    l = b->x[v->track] + from;
    if (r) {
        r += from;
        for (i = 0; i < n; i++) {
            l[i] += tl;
            r[i] += tr;
            tl *= TAIL_K;
            tr *= TAIL_K;
        }
    } else {
        tl = 0.5f * (tl + tr);
        for (i = 0; i < n; i++) {
            l[i] += tl;
            tl *= TAIL_K;
        }
        tr = tl;
    }
    v->tl = fm_fabsf(tl) < 1e-6f ? 0.0f : tl;
    v->tr = fm_fabsf(tr) < 1e-6f ? 0.0f : tr;
}

void vpool_render_grp(vpool_t *p, uint32_t gi, vpool_bus_t *b, uint32_t from, uint32_t n)
{
    vc_grp_t *G = &p->g[gi & 1u];
    while (n) {
        uint32_t m = GROOVE_CTL - G->pos, i;
        if (m > n)
            m = n;
        ensure_tick(p, gi & 1u);
        for (i = 0; i < GROOVE_VOICES; i++) {
            vc_voice_t *v = &p->v[i];
            if (!(G->mask >> i & 1u))
                continue;
            if (v->on)
                render_voice(G->tmp, v, b, from, m);
            else if (v->tl != 0.0f || v->tr != 0.0f)
                render_tail(v, b, from, m);
        }
        G->pos = (uint8_t)(G->pos + m);
        if (G->pos >= GROOVE_CTL) {
            G->pos = 0;
            G->ticked = 0;
        }
        from += m;
        n -= m;
    }
}

void vpool_render(vpool_t *p, vpool_bus_t *b, uint32_t from, uint32_t n)
{
    vpool_render_grp(p, 0, b, from, n);
    vpool_render_grp(p, 1, b, from, n);   /* (unsplit: no voice, its tick kept in step) */
    totals(p);
}

/* engines whose voices share state across tracks (a class bit each): such tracks render in one group */
static const uint8_t ENG_CLASS[ENG_COUNT] = {VPOOL_CLASS_KIT, 2u, 0u, 0u, 4u, 8u, 16u, 0u};

static uint32_t eng_class(uint32_t e) { return e < ENG_COUNT ? ENG_CLASS[e] : 0u; }

void vpool_units(const vpool_t *p, uint8_t unit[GROOVE_TRACKS], uint8_t cls[GROOVE_TRACKS])
{
    uint32_t i, t, u, again = 1;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        cls[t] = (uint8_t)eng_class(p->seq->prj->trk[t].engine);
        unit[t] = (uint8_t)t;
    }
    for (i = 0; i < GROOVE_VOICES; i++) {   /* a voice still sounding where the track changed its engine */
        const vc_voice_t *v = &p->v[i];
        if (v->on || v->tl != 0.0f || v->tr != 0.0f)
            cls[v->track & 7u] |= (uint8_t)(v->kit ? VPOOL_CLASS_KIT : eng_class(v->engine));
    }
    while (again) {                   /* tracks that share a class: one unit (the lowest track's number) */
        again = 0;
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (u = t + 1u; u < GROOVE_TRACKS; u++)
                if ((cls[t] & cls[u]) && unit[u] != unit[t]) {
                    uint8_t lo = unit[t] < unit[u] ? unit[t] : unit[u];
                    cls[t] = cls[u] = (uint8_t)(cls[t] | cls[u]);
                    unit[t] = unit[u] = lo;
                    again = 1;
                }
    }
}

int vpool_split(vpool_t *p, const uint8_t grp[GROOVE_TRACKS], const uint32_t need[VPOOL_GROUPS])
{
    vc_grp_t *A = &p->g[0], *B = &p->g[1];
    uint32_t i, got[VPOOL_GROUPS] = {0, 0}, turn = 0;
    for (i = 0; i < GROOVE_TRACKS; i++)
        p->grp[i] = (uint8_t)(grp[i] & 1u);
    /* the groups walk the same frames: their ticks stay in step; a voice's age is compared across blocks */
    B->tick = A->tick;
    B->pos = A->pos;
    B->ticked = A->ticked;
    B->was_playing = A->was_playing;
    A->vage = B->vage = A->vage > B->vage ? A->vage : B->vage;
    A->mask = B->mask = 0;
    for (i = 0; i < GROOVE_VOICES; i++) {   /* a voice that sounds (or fades) stays with its track */
        const vc_voice_t *v = &p->v[i];
        if (v->on || v->tl != 0.0f || v->tr != 0.0f)
            p->g[p->grp[v->track & 7u]].mask |= 1u << i;
    }
    for (i = 0; i < GROOVE_VOICES; i++) {   /* the free ones: where this block's notes are, then in turn */
        uint32_t g;
        if ((A->mask | B->mask) >> i & 1u)
            continue;
        if (got[0] < need[0])
            g = 0;
        else if (got[1] < need[1])
            g = 1;
        else
            g = turn++ & 1u;
        got[g]++;
        p->g[g].mask |= 1u << i;
    }
    if ((need[0] && !A->mask) || (need[1] && !B->mask)) {   /* notes and not one voice to take: one group */
        vpool_unsplit(p);
        return -1;
    }
    return 0;
}

void vpool_unsplit(vpool_t *p)
{
    uint32_t i;
    for (i = 0; i < GROOVE_TRACKS; i++)
        p->grp[i] = 0;
    p->g[0].mask = VPOOL_ALL;
    p->g[1].mask = 0;
    p->g[0].vage = p->g[0].vage > p->g[1].vage ? p->g[0].vage : p->g[1].vage;
}

void vpool_join(vpool_t *p)
{
    vc_grp_t *A = &p->g[0], *B = &p->g[1];
    A->vage = B->vage = A->vage > B->vage ? A->vage : B->vage;
    totals(p);
}

static int shed_mask(vpool_t *p, uint32_t mask)
{
    uint32_t i, best = GROOVE_VOICES;
    for (i = 0; i < GROOVE_VOICES; i++) {   /* the oldest released voice not already fading */
        const vc_voice_t *v = &p->v[i];
        if ((mask >> i & 1u) && v->on && !v->gate && !v->choke && (best == GROOVE_VOICES || v->age < p->v[best].age))
            best = i;
    }
    if (best == GROOVE_VOICES)
        return 0;
    p->v[best].choke = 1;
    p->v[best].chk = 1.0f;
    p->sheds++;
    return 1;
}

int vpool_shed(vpool_t *p) { return shed_mask(p, VPOOL_ALL); }
int vpool_shed_grp(vpool_t *p, uint32_t g) { return shed_mask(p, p->g[g & 1u].mask); }

uint32_t vpool_voices(const vpool_t *p) { return p->active; }
uint32_t vpool_cpu_pm(const vpool_t *p) { return p->cpu_pm; }
