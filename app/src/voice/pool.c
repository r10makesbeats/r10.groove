/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "pool.h"
#include "chain.h"
#include "../engines/bass.h"
#include "../engines/keys.h"
#include "../engines/strings.h"
#include "../engines/sub.h"
#include "../engines/organ.h"
#include "../engines/flute.h"
#include "../engines/choir.h"
#include "../engines/piano.h"
#include "../engines/va.h"
#include "../engines/fm2.h"
#include "../engines/mallets.h"
#include "../engines/acid.h"
#include "fastmath.h"
#include "cost_tables.h"

/* caps and costs: docs/DESIGN.md § Voices (the CPU bench, tools/bench.sh). Caps: every chord engine holds a six-note
 * chord (0.4.2: VA, FM2, SUB, FLUTE and HORN went from 4 to 6) but STRINGS, a slot each: 4, groove.h;
 * BASS has a string each; SUB 6 in POLY (one voice in LEGATO and RETRIG: cap_of); ORGAN 8 (gospel chords). Costs: a
 * voice with the filter bypassed, per mille of one device core (an estimate); the filter on adds VPOOL_FILTER_PM.
 * The retired id 14 (WAVETABLE until 0.5.2) has no voice: cap 0 */
const uint8_t VPOOL_CAP[ENG_COUNT] = {16, GROOVE_BASS_LINES, 6, 6, GROOVE_STRINGS_SLOTS, GROOVE_BRASS_SLOTS, 6, 0,
                                      6, 8, 6, 6, 6, GROOVE_CHOIR_SLOTS, 0, 1, GROOVE_PIANO_SLOTS, 6, 6};
const uint16_t VPOOL_COST_PM[ENG_COUNT] = CT_VPOOL_COST_PM;   /* the dearest model (voice/cost_tables.h, measured on
                                                * the FM-1: tools/calibrate.py): STRINGS plucked, KEYS reed, ORGAN with
                                                * a drawbar above 2' out, SUB with all on re-struck (a lone voice: its
                                                * track's share in it), CHOIR four singers, TEXTURE (one voice: its
                                                * track's share in it) */
/* the models' own (the on-device bench's rows, docs/DESIGN.md § CPU budget): KIT by the sound's MODEL, KEYS by
 * KEYS_MODEL, STRINGS by STR_MODE, ORGAN by its top drawbar (up to 2': the recurrence stops at harmonic 8 of f / 2),
 * VA and FM2 lean (VA two saws, no sync, sub or noise; FM2 no feedback, a sine modulator) or not, SUB in POLY */
static const uint8_t KIT_PM[DRUM_COUNT] = CT_KIT_PM;
static const uint8_t KIT_LOW_PM[ENGINE_RATES - 1][DRUM_COUNT] = CT_KIT_LOW_PM;
static const uint8_t KEYS_PM[KEYS_MODELS] = CT_KEYS_PM;        /* TINE REED CLAV TOY */
static const uint8_t STR_PM[2] = CT_STR_PM;                    /* BOWED PLUCKED */
static const uint8_t MAL_PM[MAL_MODELS] = CT_MALLETS_PM;       /* (0.4.4: CHIMES and BELL a phasor more) */
#define ORGAN_LOW_PM CT_ORGAN_LOW_PM                           /* no 1 3/5', 1 1/3' or 1' out */
#define CHOIR_PM_BASE CT_CHOIR_PM_BASE                         /* CHOIR: + CHOIR_PM_SINGER a singer (SIZE) */
#define CHOIR_PM_SINGER CT_CHOIR_PM_SINGER

/* a voice's cost at 22 / 11 kHz, % of its full rate's, by engine (the bench's marginal voice at each rate); and a
 * track's lowered set's own (its interpolators), per mille a tick's block, once a track and rate with CLEAN voices */
const uint8_t VPOOL_RATE_PCT[ENG_COUNT][ENGINE_RATES] = CT_VPOOL_RATE_PCT;
const uint8_t VPOOL_SET_PM[ENGINE_RATES] = CT_VPOOL_SET_PM;

/* RATE is a ceiling even for an explicit track setting, a lock or a modulation.
 * Keep it here so admission and the render cannot disagree about the rule. */
static uint32_t resolve_rate(const project_t *P, uint32_t raw)
{
    uint32_t ceiling = P->lofi.rate < ENGINE_RATES ? P->lofi.rate : 0u;
    uint32_t sh = raw > TRATE_GLOBAL && raw < TRATE_N ? raw - TRATE_44 : ceiling;
    return sh > ceiling ? sh : ceiling;
}

static uint32_t note_rate(const vpool_t *p, uint32_t t, uint32_t lane)
{
    float raw = vpool_value(p, t, lane, PID_RATE);
    return resolve_rate(p->seq->prj, (uint32_t)fm_clampf(raw + 0.5f, 0.0f, (float)(TRATE_N - 1)));
}

uint32_t vpool_rate(const seq_t *s, uint32_t t, uint32_t lane, uint32_t *grit)
{
    if (grit) {
        int32_t g = seq_value(s, t, lane, PID_GRIT);
        *grit = g > TGRIT_GLOBAL && g < TGRIT_N ? g == TGRIT_GRIT : s->prj->lofi.grit == LG_GRIT;
    }
    return resolve_rate(s->prj, (uint32_t)seq_value(s, t, lane, PID_RATE));
}

static uint32_t rate_pm(uint32_t pm, uint32_t engine, uint32_t sh)
{
    return sh && engine < ENG_COUNT ? (pm * VPOOL_RATE_PCT[engine][sh] + 50u) / 100u : pm;
}

/* The kit's measured rows already exclude the shared CLEAN set cost at the two lower rates. */
static uint32_t kit_pm(uint32_t model, uint32_t sh)
{
    if (model >= DRUM_COUNT)
        return VPOOL_COST_PM[ENG_KIT];
    return sh ? KIT_LOW_PM[sh - 1u][model] : KIT_PM[model];
}

/* a melodic voice's cost at the full rate, by its engine (and model) */
static uint32_t full_pm(const seq_t *s, uint32_t t, uint32_t lane, uint32_t engine)
{
    int32_t m;
    if (engine == ENG_KEYS) {
        m = seq_value(s, t, lane, PID_ENGINE + KEYS_MODEL);
        return m >= 0 && m < KEYS_MODELS ? KEYS_PM[m] : VPOOL_COST_PM[ENG_KEYS];
    }
    if (engine == ENG_STRINGS) {
        m = seq_value(s, t, lane, PID_ENGINE + STR_MODE);
        return m == STR_BOWED ? STR_PM[0] : m > 0 && m < STR_MODES ? STR_PM[1] : VPOOL_COST_PM[ENG_STRINGS];   /* (the
                                                                                                        * plucked
                                                                                                        * instruments
                                                                                                        * (0.2.15):
                                                                                                        * the plucked
                                                                                                        * string's) */
    }
    if (engine == ENG_CHOIR) {
        m = seq_value(s, t, lane, PID_ENGINE + CHR_SIZE);
        return CHOIR_PM_BASE + CHOIR_PM_SINGER * (uint32_t)(m >= 1 && m <= 4 ? m : 4);
    }
    if (engine == ENG_MALLETS) {
        m = seq_value(s, t, lane, PID_ENGINE + MAL_MODEL);
        return m >= 0 && m < MAL_MODELS ? MAL_PM[m] : VPOOL_COST_PM[ENG_MALLETS];
    }
    if (engine == ENG_VA)
        return seq_value(s, t, lane, PID_ENGINE + VA_WAVE1) == VA_SAW && seq_value(s, t, lane, PID_ENGINE + VA_WAVE2) == VA_SAW
                       && seq_value(s, t, lane, PID_ENGINE + VA_SYNC) == 0 && seq_value(s, t, lane, PID_ENGINE + VA_SUB) == 0
                       && seq_value(s, t, lane, PID_ENGINE + VA_NOISE) == 0
                   ? CT_VA_LEAN_PM
                   : VPOOL_COST_PM[ENG_VA];
    if (engine == ENG_FM2)
        return seq_value(s, t, lane, PID_ENGINE + FM2_FEEDBK) == 0 && seq_value(s, t, lane, PID_ENGINE + FM2_MWAVE) == FM2_SINE
                   ? CT_FM2_LEAN_PM
                   : VPOOL_COST_PM[ENG_FM2];
    if (engine == ENG_SUB && seq_value(s, t, lane, PID_ENGINE + SUB_MODE) == SUB_POLY)
        return CT_SUB_POLY_PM;
    if (engine == ENG_ORGAN)
        return seq_value(s, t, lane, PID_ENGINE + ORGAN_DB135) > 0 || seq_value(s, t, lane, PID_ENGINE + ORGAN_DB113) > 0
                       || seq_value(s, t, lane, PID_ENGINE + ORGAN_DB1) > 0
                   ? VPOOL_COST_PM[ENG_ORGAN]
                   : ORGAN_LOW_PM;
    return VPOOL_COST_PM[engine < ENG_COUNT ? engine : 0];
}

uint32_t vpool_voice_pm(const seq_t *s, uint32_t t, uint32_t lane, uint32_t engine)
{
    uint32_t sh = vpool_rate(s, t, lane, 0);
    if (engine == ENG_KIT)
        return kit_pm((uint32_t)seq_value(s, t, lane, KP_MODEL), sh);
    return rate_pm(full_pm(s, t, lane, engine), engine, sh);
}

/* full_pm for this block's notes on the lane: once a block and lane (0.2.13: the split asked it for every note-on
 * and the note-on again, up to ten value reads each: a four-note chord's eight are one). The lane's locks are the
 * block's (the sequencer ran before the first note), so the figure holds for it */
static uint32_t lane_full(vpool_t *p, uint32_t t, uint32_t lane, uint32_t engine)
{
    vc_lane_t *L = &p->lc[lane % GROOVE_LANES];
    uint32_t c;
    if (p->blk && L->fblk == p->blk && L->feng == engine)
        return L->fpm;
    c = full_pm(p->seq, t, lane, engine);
    L->fpm = (uint16_t)(c > 65535u ? 65535u : c);
    L->feng = (uint8_t)engine;
    L->fblk = p->blk;
    return c;
}

uint32_t vpool_note_pm(vpool_t *p, uint32_t t, uint32_t lane, uint32_t engine)
{
    uint32_t sh = note_rate(p, t, lane);
    if (engine == ENG_KIT)
        return kit_pm((uint32_t)seq_value(p->seq, t, lane, KP_MODEL), sh);
    return rate_pm(lane_full(p, t, lane, engine), engine, sh);
}
#define VPOOL_FILTER_PM CT_VPOOL_FILTER_PM
vpool_prof_t *vpool_prof;             /* (the bench's stage profile: pool.h) */
#define TAIL_K 0.9955f
#define VPOOL_ALL ((1u << GROOVE_VOICES) - 1u)   /* every voice's bit (a group's mask is 32 bits) */
typedef char grv_vpool_mask_fits[GROOVE_VOICES < 32u ? 1 : -1];                /* a stolen voice's tail: about 5 ms */

typedef struct {
    const vpool_t *p;
    uint8_t track, lane;
} vc_ctx_t;

/* -------------------------------------------------------------- values --- */
/* seq_value inline where it is only the project's base (no lock active on the lane: nearly always): the control
 * tick reads some 20 values a lane and 10-15 a voice (docs/DESIGN.md § CPU budget) */
typedef char grv_vpool_lfos[VPOOL_LFOS == 3u ? 1 : -1];   /* (vpool_value's test of the three) */
GRV_INLINE int32_t live_value(const seq_t *s, uint32_t t, uint32_t lane, uint32_t pid)
{
    const project_t *P;
    const track_t *T;
    if (lane < GROOVE_LANES && s->nact[lane])
        return seq_value(s, t, lane, pid);
    P = s->prj;
    T = &P->trk[GROOVE_TRK(t)];
    if (pid < PID_TRACK_COUNT)
        return T->p[pid];
    /* (the lane's own sound: flat. Its model's parameter 9, id 120, shares a word with MODEL, seq/project.h ks_get:
     * with the rest below) */
    if (pid < PID_COUNT && pid != PID_KIT && T->kit < GROOVE_KIT_SLOTS && lane >= GROOVE_TRACKS && lane < GROOVE_LANES)
        return (&P->ks[0][0])[lane - GROOVE_TRACKS].p[pid - PID_DRUM];
    return seq_value(s, t, lane, pid);   /* (the rest: as seq_value has it) */
}

GRV_INLINE float value_of(const vpool_t *p, uint32_t t, uint32_t lane, uint32_t pid)
{
    float v = (float)live_value(p->seq, t, lane, pid);
    uint32_t k;
    t = GROOVE_TRK(t);
    if (!(p->mod[t][0].on | p->mod[t][1].on | p->mod[t][2].on))
        return v;
    for (k = 0; k < VPOOL_LFOS; k++) {
        const vc_mod_t *m = &p->mod[t][k];
        if (m->on && (uint32_t)m->dest == pid)
            v = fm_clampf(v + m->amt, m->lo, m->hi);
    }
    return v;
}
float vpool_value(const vpool_t *p, uint32_t t, uint32_t lane, uint32_t pid) { return value_of(p, t, lane, pid); }

static float ctx_getf(const void *ctx, uint32_t pid)
{
    const vc_ctx_t *x = (const vc_ctx_t *)ctx;
    if (pid >= PID_COUNT)             /* (not a parameter: the tempo and the bar, engine.h ENGINE_Q_*; a kit
                                       * sound's MODEL) */
        return pid == ENGINE_Q_STEP ? seq_spp(x->p->seq) : pid == ENGINE_Q_BAR ? (float)seq_bar(x->p->seq)
               : pid == KP_MODEL ? (float)seq_value(x->p->seq, x->track, x->lane, KP_MODEL) : 0.0f;
    return value_of(x->p, x->track, x->lane, pid);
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
        w[i] = value_of(p, t, lane, RAW_IDS[i]);
        same &= w[i] == L->raw[i];
    }
    L->stamp = tick;
    L->lk = (uint8_t)(lane < GROOVE_LANES && p->seq->nact[lane] != 0u);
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
    float bar16 = (float)seq_bar(p->seq) * (1.0f / 16.0f);   /* (SYNC's 8 .. 1 BAR: the playing pattern's bar) */
    int started = p->seq->tp.playing && !G->was_playing;
    uint32_t t, k;
    G->was_playing = p->seq->tp.playing;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        param_sel_t sel = {0, 0, {0, 0}};
        int have_sel = 0;
        if (p->grp[t] != gi)          /* the other group's track (its core runs its LFOs) */
            continue;
        if (!p->seq->nact[t] && !p->mod[t][0].on && !p->mod[t][1].on && !p->mod[t][2].on
            && !P->trk[t].p[PID_LFO1 + CH_DEPTH] && !P->trk[t].p[PID_LFO1 + 8u + CH_DEPTH]
            && !P->trk[t].p[PID_LFO1 + 16u + CH_DEPTH])
            continue;                 /* every depth 0 (no lock, no LFO on another's): all three off, as below */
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
            if (sync) {               /* (16 steps and up are the rates named in bars; 4/4: a factor of exactly 1) */
                float steps = LFO_SYNC_STEPS[sync];
                if (steps >= 16.0f)
                    steps *= bar16;
                inc = (float)GROOVE_CTL / (steps * fm_maxf(spp, 1.0f));
            }
            else
                inc = pv(p, t, t, b + CH_RATE, &CH_LFO[k][CH_RATE]) * ((float)GROOVE_CTL / GROOVE_SR);
            if (started && sync && mode == LFO_FREE)   /* a synced free LFO sits on the bar */
                lfo_restart(&p->lfo[t][k], vpool_value(p, t, t, b + CH_PHASE) * 0.01f);
            out = lfo_run(&p->lfo[t][k], shape, mode, inc);
            if (!have_sel) {
                sel = project_sel(P, t, 0);
                have_sel = 1;
            }
            /* (a DRUM / KIT id moves that parameter of every sound of a kit track, its range sound 1's; on another
             * track it is nothing: a stale id left by an engine change, core_set_engine remaps those) */
            d = dest >= 0 && (dest < (int32_t)PID_DRUM || P->trk[t].kit < GROOVE_KIT_SLOTS) ? params_def(&sel, (uint32_t)dest)
                                                                                            : 0;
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
/* The pitch envelope (0.3.13, chain.h CH_PE_*): a note's own, set at its note-on from the lane's values (the trig's
 * locks in: the note keeps them past its step) and added to the tuning the engine is handed (engine_note), at the
 * note-on and on every control tick while it runs (1.45 ms: the engine eases between, as it does a vibrato). A kit
 * voice has none; AMOUNT 0: pe_amt stays 0 and nothing below runs */
static void penv_start(const vpool_t *p, vc_voice_t *v)
{
    const seq_t *s = p->seq;
    int32_t amt, atk;
    v->pe_amt = 0.0f;
    if (v->kit || (amt = live_value(s, v->track, v->lane, PID_TRACK + CH_PE_AMT)) == 0)
        return;
    atk = live_value(s, v->track, v->lane, PID_TRACK + CH_PE_ATK);
    v->pe_amt = fm_clampf((float)amt, -(float)CH_PE_ST, (float)CH_PE_ST);
    /* ATTACK at its minimum: none, the note starts AMOUNT away (the drop or the rise into the note) */
    v->pe_ra = atk <= CH_TRACK[CH_PE_ATK].min ? 0.0f
                                              : 1000.0f / (params_phys(&CH_TRACK[CH_PE_ATK], atk) * GROOVE_SR);
    v->pe_rd = 1000.0f / (params_phys(&CH_TRACK[CH_PE_DEC], live_value(s, v->track, v->lane, PID_TRACK + CH_PE_DEC))
                          * GROOVE_SR);
    v->pe_k = env_k((float)live_value(s, v->track, v->lane, PID_TRACK + CH_PE_CRV));
    v->pe_x = v->pe_ra > 0.0f ? 0.0f : 1.0f;
}

/* its offset now, semitones (env.h's bend: the rise 1 - bend(1 - t), the way back bend(1 - t)) */
GRV_INLINE float penv_at(const vc_voice_t *v)
{
    float x = v->pe_x, u = x < 1.0f ? 1.0f - x : 2.0f - x, b;
    if (u <= 0.0f)
        return 0.0f;
    b = u / (u + v->pe_k * (1.0f - u));
    return v->pe_amt * (x < 1.0f ? 1.0f - b : b);
}

/* .. `frames` on (the attack's rest carried into the decay); past its end it is off */
GRV_INLINE void penv_step(vc_voice_t *v, float frames)
{
    if (v->pe_x < 1.0f) {
        float left = (1.0f - v->pe_x) / v->pe_ra;
        if (frames < left) {
            v->pe_x += frames * v->pe_ra;
            return;
        }
        frames -= left;
        v->pe_x = 1.0f;
    }
    v->pe_x += frames * v->pe_rd;
    if (v->pe_x >= 2.0f)
        v->pe_amt = 0.0f;
}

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
    n->legato = ENGINE_LEGATO_NONE, n->rsv[0] = (uint8_t)(v->track + 1u), n->rsv[1] = 0;
    n->get = ctx_get;
    n->getf = ctx_getf;
    n->ctx = x;
    engine_note_rate(n, v->rsh);
    /* the track's tuning: PITCH + FINE, the lane's lock and the LFOs in (engines/engine.h) */
    n->pitch = value_of(p, v->track, v->lane, PID_PITCH) + 0.01f * value_of(p, v->track, v->lane, PID_FINE);
    if (v->pe_amt != 0.0f) {          /* the pitch envelope on top, inside the notes a PITCH of +-24 could already
                                       * reach from the keys (no engine is handed a pitch it never saw) */
        float at = (float)v->note + n->pitch;
        n->pitch += fm_clampf(at + penv_at(v), fm_minf(at, -24.0f), fm_maxf(at, 151.0f)) - at;
    }
    /* the amp REL in ms, the trig's lock in (the lane's chain values are read after the engine's note-on: its own
     * mapping here): engine.h ENGINE_REL_MS */
    n->rel = params_physf(&CH_AENV[CH_REL], value_of(p, v->track, v->lane, PID_AENV + CH_REL));
}

/* engines whose control hook is a function of the voice's engine values only (its note and rate fixed at the
 * note-on): with those unchanged since the hook last ran, running it again sets the same targets, so it is skipped.
 * FM2's runs its index envelope a tick (and KIT and MIDI have none) */
static const uint8_t ENG_PURE_CTL[] = {0, 1, 1, 2, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};   /* (HORN's 0.4.4;
                                                                           * 2: FM2's, pure while it sustains) */
typedef char grv_vpool_pure[sizeof ENG_PURE_CTL == ENG_COUNT ? 1 : -1];   /* (an engine each: a new one says) */

/* the ids a pure hook's targets follow: the engine's 16, then the track's tuning (engine_note_t.pitch) */
GRV_INLINE uint32_t eng_pid(uint32_t i) { return i < 16u ? PID_ENGINE + i : i == 16u ? PID_PITCH : PID_FINE; }
typedef char grv_vpool_eraw[VPOOL_ERAW == 18u ? 1 : -1];

/* the lane's engine values' generation this tick (0: the hook must run: not a pure engine, or an LFO on one of the
 * track's engine values or its PITCH / FINE, which moves it every tick) */
static uint32_t eng_gen(vpool_t *p, uint32_t tick, uint32_t t, uint32_t lane, uint32_t engine)
{
    vc_lane_t *L = &p->lc[lane % GROOVE_LANES];
    uint32_t i, moved = 0;
    t = GROOVE_TRK(t);
    if (engine >= ENG_COUNT || !ENG_PURE_CTL[engine])
        return 0u;
    for (i = 0; i < VPOOL_LFOS; i++)  /* (an LFO on an engine value or the tuning moves it every tick; on the
                                       * chain's: no matter) */
        if (p->mod[t][i].on && ((p->mod[t][i].dest >= (int16_t)PID_ENGINE && p->mod[t][i].dest < (int16_t)(PID_ENGINE + 16))
                                || p->mod[t][i].dest == (int16_t)PID_PITCH || p->mod[t][i].dest == (int16_t)PID_FINE))
            return 0u;
    if (L->estamp != tick || !L->egen) {
        L->estamp = tick;
        for (i = 0; i < VPOOL_ERAW; i++) {
            int32_t v = live_value(p->seq, t, lane, eng_pid(i));
            if (v != L->eraw[i]) {    /* (a value outside a byte, which no registered range is, reads as moved
                                       * every tick: the hook runs, nothing is missed) */
                L->eraw[i] = (int8_t)v;
                moved = 1;
            }
        }
        if (moved || !L->egen)
            L->egen = L->egen + 1u ? L->egen + 1u : 1u;
    }
    return L->egen;
}

/* the voice's control for the next frames (a tick, or what is left of it): envelopes, targets, ramps.
 * first: a new voice (start at the targets, but the amp, which ramps up from 0) */
static void control(vpool_t *p, uint32_t tick, vc_voice_t *v, uint32_t frames, const engine_note_t *first)
{
    const vc_lane_t *L = lane_values(p, tick, v->track, v->lane);
    engine_control_fn ctl = engine_control(v->engine);
    uint32_t sh = v->rsh, vs = (GROOVE_CTL >> sh) - ((GROOVE_CTL - frames) >> sh);   /* its frames to the tick's end */
    float fr = (float)frames, inv = 1.0f / (float)(vs ? vs : 1u), a, fe, oct, vg;
    svf_coef_t c;
    int pe = v->pe_amt != 0.0f;       /* the pitch envelope runs: the hook is handed its pitch, whatever the skip */
    if (pe && !first)
        penv_step(v, fr);             /* (to the tick's end, as the envelopes below) */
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
        float key = v->kit ? 0.0f : (float)v->note - 60.0f;
        if (v->engine == ENG_VA)      /* (a VA glide: the key tracking follows the pitch on its way) */
            key += ((const va_t *)(const void *)v->st)->goff;
        oct = L->cut_oct + L->keytrk * key + L->envamt * fe
              + L->velamt * ((float)v->vel * (1.0f / 127.0f) - 1.0f);
        svf_coef_sr(&c, fm_exp2f(fm_clampf(oct, 4.0f, 14.3f)), L->k, ENGINE_SR[sh], ENGINE_DT[sh]);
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
        uint32_t gen = eng_gen(p, tick, v->track, v->lane, v->engine);
        if (first) {                  /* (a note-on: the note it just built, 0.2.13) */
            ctl(v->st, first);
        } else if (!gen || gen != v->cgen || pe || (ENG_PURE_CTL[v->engine] == 2u && !fm2_still(v->st))) {
            /* (the same values as when it last ran: the same targets) */
            engine_note_t n;
            vc_ctx_t x;
            engine_note(v, &n, &x, p);
            ctl(v->st, &n);
        }
        v->cgen = gen;
    }
    if (pe && first)
        penv_step(v, fr);             /* (the note began at the envelope's start: these frames of it are behind) */
}

/* a tick's count of the group's voices (the busy mask, those sounding, their estimate, the lowered sets counted) */
typedef struct {
    uint32_t busy, act, pm, sets;
} vc_acc_t;

static uint32_t tick_next(vc_grp_t *G)
{
    G->tick++;                        /* (the lanes' cache is stamped with it: 0 never matches; both groups count
                                       * the same ticks, so a lane that changes group keeps a stamp that cannot match) */
    if (!G->tick)
        G->tick = 1u;
    return G->tick;
}

/* voice i at a tick: a silent one ends, a sounding one runs its control. a: count it (the group's last tick in a
 * span; NULL: a tick the span crosses before that, whose count the next one replaces) */
static void voice_tick(vpool_t *p, uint32_t tick, uint32_t i, vc_acc_t *a)
{
    vc_voice_t *v = &p->v[i];
    uint32_t c, bit = 1u << i;
    if (a && (v->tl != 0.0f || v->tr != 0.0f))
        a->busy |= bit;
    if (!v->on)
        return;
    if ((v->aenv.stage == ENV_IDLE || (v->choke && v->chk <= 0.0f)) && v->amp < 1e-6f) {   /* silent */
        v->on = 0;
        return;
    }
    {
        uint32_t t1 = PROF_T();
        control(p, tick, v, GROOVE_CTL, 0);
        PROF_ADD(PF_CTL, t1);
    }
    if (!a)
        return;
    a->busy |= bit;
    a->act++;
    c = v->cpm + (v->fbyp ? 0u : rate_pm(VPOOL_FILTER_PM, v->engine, v->rsh));
    if (v->rsh && !v->grit && !(a->sets >> (2u * (GROOVE_TRK(v->track)) + v->rsh - 1u) & 1u)) {
        a->sets |= 1u << (2u * (GROOVE_TRK(v->track)) + v->rsh - 1u);   /* (the set's interpolators: once a track and
                                                                          * rate) */
        c += VPOOL_SET_PM[v->rsh < ENGINE_RATES ? v->rsh : 0u];
    }
    a->pm += c;
    p->trk_pm[GROOVE_TRK(v->track)] += c;
}

static void trk_pm_zero(vpool_t *p, uint32_t gi)
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (p->grp[t] == gi)
            p->trk_pm[t] = 0;
}

static void acc_keep(vc_grp_t *G, const vc_acc_t *a)
{
    G->busy = a->busy;
    G->active = (uint8_t)a->act;
    G->pm = a->pm;
}

/* a whole tick at once, every voice of the group: a note-on's at a tick's first frame (the render's own ticks run
 * per run of voices: render_span) */
static void tick_all(vpool_t *p, uint32_t gi)
{
    vc_grp_t *G = &p->g[gi];
    vc_acc_t a = {0, 0, 0, 0};
    uint32_t i, mk, tick = tick_next(G);
    lfo_tick(p, gi);
    trk_pm_zero(p, gi);
    for (i = 0, mk = G->mask & G->busy; mk; i++, mk >>= 1)   /* (the group's voices that may sound) */
        if (mk & 1u)
            voice_tick(p, tick, i, &a);
    acc_keep(G, &a);
}

static void ensure_tick(vpool_t *p, uint32_t gi)
{
    vc_grp_t *G = &p->g[gi];
    if (G->pos == 0 && !G->ticked) {
        uint32_t t0 = PROF_T();
        tick_all(p, gi);
        PROF_ADD(PF_TICK, t0);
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
    p->g[0].busy = p->g[1].busy = VPOOL_ALL;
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

/* a track's voice cap at a note: its engine's, SUB, FLUTE and ACID by their MODE (one voice but in POLY) */
static uint32_t cap_of(const vpool_t *p, uint32_t t, uint32_t lane, uint32_t engine)
{
    if (engine == ENG_SUB && seq_value(p->seq, t, lane, PID_ENGINE + SUB_MODE) != SUB_POLY)
        return 1u;
    if (engine == ENG_FLUTE && seq_value(p->seq, t, lane, PID_ENGINE + FL_MODE) != FL_POLY)
        return 1u;
    if (engine == ENG_VA && seq_value(p->seq, t, lane, PID_ENGINE + VA_GLIDE) > 0)
        return 1u;                    /* (VA with GLIDE up: one voice, sliding; at 0 its six) */
    if (engine == ENG_ACID && seq_value(p->seq, t, lane, PID_ENGINE + ACID_MODE) != ACID_POLY)
        return 1u;                    /* (ACID: one voice but in POLY) */
    return VPOOL_CAP[engine < ENG_COUNT ? engine : 0];
}

/* legato (engines/engine.h ENGINE_LEGATO_*): how a new note on the lane takes the track's sounding voice. BASS with
 * its GLIDE up, SUB LEGATO, FLUTE LEGATO and VA with its GLIDE up (G MODE LEGATO) slide the newest held one
 * (SLIDE); SUB RETRIG and VA's G MODE RETRIG take the newest sounding one, held or releasing (RETRIG: a new attack
 * from the pitch it had). GROOVE_VOICES: none (a fresh voice) */
static uint32_t legato_voice(const vpool_t *p, uint32_t mask, uint32_t t, uint32_t lane, uint32_t engine,
                             uint32_t *how)
{
    uint32_t i, best = GROOVE_VOICES, held = 1;
    if (engine == ENG_BASS) {
        if (seq_value(p->seq, t, lane, PID_ENGINE + BASS_GLIDE) <= 0)
            return GROOVE_VOICES;
        *how = ENGINE_LEGATO_SLIDE;
    } else if (engine == ENG_SUB) {
        int32_t m = seq_value(p->seq, t, lane, PID_ENGINE + SUB_MODE);
        if (m == SUB_POLY)
            return GROOVE_VOICES;
        *how = m == SUB_RETRIG ? ENGINE_LEGATO_RETRIG : ENGINE_LEGATO_SLIDE;
        held = m != SUB_RETRIG;
    } else if (engine == ENG_FLUTE) {
        if (seq_value(p->seq, t, lane, PID_ENGINE + FL_MODE) == FL_POLY)
            return GROOVE_VOICES;
        *how = ENGINE_LEGATO_SLIDE;   /* LEGATO: an overlapping note slurs (a fresh one if none is held) */
    } else if (engine == ENG_ACID) {  /* (0.5.6) LEGATO: a held note slides, one still sounding after a gap is
                                       * attacked again on the same voice (its filter and accent charge carry on);
                                       * RETRIG: every note a new attack on the sounding voice */
        int32_t m = seq_value(p->seq, t, lane, PID_ENGINE + ACID_MODE);
        if (m == ACID_POLY)
            return GROOVE_VOICES;
        for (i = 0; i < GROOVE_VOICES; i++) {
            const vc_voice_t *v = &p->v[i];
            if ((mask >> i & 1u) && v->on && !v->choke && v->track == t && v->engine == engine && !v->kit
                && (best == GROOVE_VOICES || v->age > p->v[best].age))
                best = i;
        }
        if (best < GROOVE_VOICES)
            *how = m == ACID_LEGATO && p->v[best].gate ? ENGINE_LEGATO_SLIDE : ENGINE_LEGATO_RETRIG;
        return best;
    } else if (engine == ENG_VA) {    /* GLIDE up: G MODE's LEGATO (from a held note) or RETRIG (from what sounds) */
        if (seq_value(p->seq, t, lane, PID_ENGINE + VA_GLIDE) <= 0)
            return GROOVE_VOICES;
        held = seq_value(p->seq, t, lane, PID_ENGINE + VA_GMODE) != VA_RETRIG;
        *how = held ? ENGINE_LEGATO_SLIDE : ENGINE_LEGATO_RETRIG;
    } else {
        return GROOVE_VOICES;
    }
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        if ((mask >> i & 1u) && v->on && (v->gate || !held) && !v->choke && v->track == t && v->engine == engine
            && !v->kit && (best == GROOVE_VOICES || v->age > p->v[best].age))
            best = i;
    }
    return best;
}

/* a fresh voice's legato: HELD when another note of the track is held and has begun to sound (its amp has risen:
 * the notes of one chord come in one frame, before any of them renders), else NONE */
static uint32_t held_on(const vpool_t *p, uint32_t mask, uint32_t t)
{
    uint32_t i;
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        if ((mask >> i & 1u) && v->on && v->gate && !v->kit && v->track == t && v->amp > 0.0f)
            return ENGINE_LEGATO_HELD;
    }
    return ENGINE_LEGATO_NONE;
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

/* a melodic note struck again while its last voice still rings out (released, its tail in the release): that voice,
 * taken over (its last output fades under the new attack, as a steal's). One voice a note, like one tine or string a
 * key: a repeated note re-strikes, never piles a voice a strike into what sounds like one held note (a one-note live
 * arp at GATE 50 % under a long release). A held one is left alone (two keys, or a chord and the arp, on one note).
 * GROOVE_VOICES: none */
static uint32_t restrike_voice(const vpool_t *p, uint32_t mask, uint32_t t, uint32_t lane, uint32_t note)
{
    uint32_t i, best = GROOVE_VOICES;
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        if ((mask >> i & 1u) && v->on && !v->gate && !v->kit && !v->choke && v->track == t && v->lane == lane
            && v->note == note && (best == GROOVE_VOICES || v->age > p->v[best].age))
            best = i;
    }
    return best;
}

/* a note-on's lane values: this tick's were read before the note's trig set its locks, so they are read again; mapped
 * again only where a value moved (lane_values: the curves cost a log and an exp each), and not at all when no lock
 * was on the lane then and none is now: the same values (0.2.13: the stamp was zeroed, so every note-on mapped the
 * lane from scratch, each note of a chord again) */
GRV_INLINE void lane_again(vpool_t *p, uint32_t tick, uint32_t lane)
{
    vc_lane_t *L = &p->lc[lane % GROOVE_LANES];
    if (L->stamp == tick && (L->lk || (lane < GROOVE_LANES && p->seq->nact[lane])))
        L->stamp = tick ^ 0x80000000u;   /* (not this tick's, and not 0 but once in 2^31 ticks: a full map then) */
}

/* RETRIG and ONE SHOT LFOs restart on a note of the track */
static void lfo_retrig(vpool_t *p, uint32_t t)
{
    uint32_t i;
    for (i = 0; i < VPOOL_LFOS; i++) {
        uint32_t b = PID_LFO1 + 8u * i;
        uint32_t mode = (uint32_t)seq_value(p->seq, t, t, b + CH_MODE);
        if (mode == LFO_RETRIG || mode == LFO_ONESHOT)
            lfo_restart(&p->lfo[t][i], (float)seq_value(p->seq, t, t, b + CH_PHASE) * 0.01f);
    }
}

/* (0.5.6, shared spec § 4) the engines whose note-on reads no accent of its own hear a step's ACCENT as +20
 * velocity, as a MIDI track sends it; the others keep their own accent (louder, brighter: each engine's note-on) */
#define ACC_VEL_ENGINES (1u << ENG_ORGAN | 1u << ENG_FLUTE | 1u << ENG_CHOIR | 1u << ENG_TEXTURE | 1u << ENG_HORN)
#define ACC_VEL 20u

void vpool_note_on(vpool_t *p, uint32_t t, uint32_t lane, uint32_t note, uint32_t vel, uint32_t accent)
{
    const project_t *P = p->seq->prj;
    uint32_t engine = P->trk[GROOVE_TRK(t)].engine, i, n = 0, pick = GROOVE_VOICES, ns = 0, gi, mask, how = 0, leg;
    int kit = lane >= GROOVE_TRACKS, again = 0;
    vc_grp_t *G;
    vc_voice_t *v;
    engine_note_t en;
    vc_ctx_t x;
    float tl, tr;
    uint32_t pt;                      /* (the bench's profile of a note-on's parts: pool.h PF_NO_*) */
    t = GROOVE_TRK(t);
    if (accent && !kit && engine < 32u && (ACC_VEL_ENGINES >> engine & 1u))
        vel += ACC_VEL;
    gi = p->grp[t] & 1u;              /* the track's group: only its voices (the other core has the rest) */
    G = &p->g[gi];
    mask = G->mask;
    ensure_tick(p, gi);
    pt = PROF_T();
    if (!kit && engine < ENG_COUNT && (pick = legato_voice(p, mask, t, lane, engine, &how)) < GROOVE_VOICES) {
        v = &p->v[pick];              /* legato: the same voice, its state kept: the engine slides */
        v->note = (uint8_t)note;
        v->vel = (uint8_t)(vel > 127u ? 127u : vel);
        v->accent = (uint8_t)(accent != 0u);
        v->age = ++G->vage;
        if (how == ENGINE_LEGATO_RETRIG) {   /* a new attack: the envelopes again, from their level (no click) */
            v->gate = 1;
            env_start(&v->aenv);
            env_start(&v->fenv);
            lfo_retrig(p, t);
            lane_again(p, G->tick, lane);
            penv_start(p, v);         /* (and the pitch envelope with them; a SLIDE lets all three run on) */
        }
        engine_note(v, &en, &x, p);
        en.legato = (uint8_t)how;
        engine_ops(engine)->note_on(v->st, &en);
        v->cgen = 0;                  /* (a new note: its hook runs at the next tick) */
        return;
    }
    pick = GROOVE_VOICES;
    if (kit) {
        int32_t m = seq_value(p->seq, t, lane, KP_MODEL);
        choke(p, mask, t, lane, (uint32_t)(m < 0 ? 0 : m));
    } else {
        pick = restrike_voice(p, mask, t, lane, note);
        again = pick < GROOVE_VOICES;
    }
    if (!again) {
        for (i = 0; i < GROOVE_VOICES; i++)
            if ((mask >> i & 1u) && p->v[i].on && p->v[i].track == t) {
                n++;
                ns += p->v[i].lane == lane;
            }
        if (kit && ns >= VPOOL_PER_SOUND)
            pick = victim(p, mask, (int)t, (int)lane);
        else if (n >= cap_of(p, t, lane, engine))
            pick = victim(p, mask, (int)t, -1);
    }
    for (i = 0; i < GROOVE_VOICES && pick == GROOVE_VOICES; i++)
        if ((mask >> i & 1u) && !p->v[i].on)
            pick = i;
    if (pick == GROOVE_VOICES)
        pick = victim(p, mask, -1, -1);
    if (pick == GROOVE_VOICES)        /* (a group with no voice: vpool_split does not leave one with notes so) */
        return;
    leg = kit ? ENGINE_LEGATO_NONE : held_on(p, mask, t);
    PROF_ADD(PF_NO_SCAN, pt);
    pt = PROF_T();
    v = &p->v[pick];
    tl = v->tl;
    tr = v->tr;
    if (v->on) {                      /* stolen (or its own note struck again): its last output fades under it */
        tl += v->ol;
        tr += v->orr;
        G->steals += again ? 0u : 1u;
    }
    {
        uint8_t *b = (uint8_t *)v;
        for (i = 0; i < (uint32_t)sizeof *v; i++)
            b[i] = 0;
    }
    v->tl = tl;
    v->tr = tr;
    v->on = 1;
    G->busy |= 1u << pick;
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
    PROF_ADD(PF_NO_ZERO, pt);
    pt = PROF_T();
    {   /* its rate and GRIT (a lock: this note's), and its cost there */
        uint32_t gr = (uint32_t)fm_clampf(vpool_value(p, t, lane, PID_GRIT) + 0.5f, 0.0f, (float)(TGRIT_N - 1));
        v->rsh = (uint8_t)note_rate(p, t, lane);
        v->grit = (uint8_t)(gr == TGRIT_GLOBAL ? P->lofi.grit == LG_GRIT : gr == TGRIT_GRIT);
    }
    {
        uint32_t c = kit ? kit_pm(v->model, v->rsh) : rate_pm(lane_full(p, t, lane, engine), engine, v->rsh);
        v->cpm = (uint8_t)(c > 255u ? 255u : c);
    }
    v->age = ++G->vage;
    PROF_ADD(PF_NO_COST, pt);
    pt = PROF_T();
    lfo_retrig(p, t);
    lane_again(p, G->tick, lane);     /* the trig's locks: read again */
    PROF_ADD(PF_NO_LFO, pt);
    pt = PROF_T();
    env_start(&v->aenv);
    env_start(&v->fenv);
    penv_start(p, v);
    engine_note(v, &en, &x, p);
    en.legato = (uint8_t)leg;
    engine_ops(engine)->note_on(v->st, &en);
    PROF_ADD(PF_NO_ENG, pt);
    if (vpool_prof) {                 /* (profiled: the lane's values apart, which the control below then finds
                                       * read; the same calls otherwise) */
        pt = PROF_T();
        (void)lane_values(p, G->tick, t, lane);
        PROF_ADD(PF_NO_LANE, pt);
    }
    pt = PROF_T();
    en.legato = ENGINE_LEGATO_NONE;   /* (the control hook's note: as a tick builds it) */
    control(p, G->tick, v, GROOVE_CTL - G->pos, &en);
    PROF_ADD(PF_NO_CTL, pt);
}

void vpool_note_off(vpool_t *p, uint32_t t, uint32_t lane, uint32_t note)
{
    uint32_t i, best = GROOVE_VOICES, mask = p->g[p->grp[GROOVE_TRK(t)] & 1u].mask;
    for (i = 0; i < GROOVE_VOICES; i++) {   /* the oldest held voice of that note */
        const vc_voice_t *w = &p->v[i];
        if ((mask >> i & 1u) && w->on && w->gate && w->track == (GROOVE_TRK(t)) && w->lane == lane && w->note == note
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
        engine_ops(v->engine)->note_off(v->st);   /* (the KIT: a sound the note holds lets go: kit.c kit_off) */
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
        b->used = (uint16_t)(b->used | bit);
    }
    if (!y)
        return 0;
    if (stereo && !(b->stereo & bit)) {
        for (i = 0; i < b->n; i++)
            y[i] = x[i];
        b->stereo = (uint16_t)(b->stereo | bit);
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

/* ---------------------------------------------------------- RAM code --- */
/* The chain's per-frame loops (groove.h GRV_RAM: from RAM on the FM-1, out of the flash cache's way): the filter, and
 * a voice's gains into its track. State in locals, fields copied one by one (a struct copy is a memcpy call, which
 * RAM code may not make); the same arithmetic as before, frame for frame */
GRV_INLINE void svf_loop(svf_coef_t *cc, const svf_coef_t *dc, svf_t *ff, float *x, uint32_t n, const uint32_t type)
{
    svf_coef_t c;
    svf_t f;
    float d1 = dc->a1, d2 = dc->a2, d3 = dc->a3, dk = dc->k;
    uint32_t i;
    c.a1 = cc->a1, c.a2 = cc->a2, c.a3 = cc->a3, c.k = cc->k;
    f.ic1 = ff->ic1, f.ic2 = ff->ic2;
    for (i = 0; i < n; i++) {
        c.a1 += d1;
        c.a2 += d2;
        c.a3 += d3;
        c.k += dk;
        x[i] = svf_tick(&f, &c, x[i], type);
    }
    cc->a1 = c.a1, cc->a2 = c.a2, cc->a3 = c.a3, cc->k = c.k;
    ff->ic1 = f.ic1, ff->ic2 = f.ic2;
}

GRV_RAM static void svf_run(svf_coef_t *c, const svf_coef_t *dc, svf_t *f, float *x, uint32_t n, uint32_t type)
{
    if (type == SVF_LP)               /* (a loop a type: no choice a frame) */
        svf_loop(c, dc, f, x, n, SVF_LP);
    else if (type == SVF_BP)
        svf_loop(c, dc, f, x, n, SVF_BP);
    else
        svf_loop(c, dc, f, x, n, type);
}

/* a centred voice into a mono track: o += x * g (g ramping by dg), plus its stolen tail t (decaying by tk) */
GRV_RAM static void add_mono(float *o, const float *x, uint32_t n, float *gp, float dg, float *tp, float tk)
{
    float g = *gp, t = *tp;
    uint32_t i;
    if (t == 0.0f) {
        for (i = 0; i < n; i++) {
            g += dg;
            o[i] += x[i] * g;
        }
    } else {
        for (i = 0; i < n; i++) {
            g += dg;
            o[i] += x[i] * g + t;
            t *= tk;
        }
    }
    *gp = g, *tp = t;
}

/* .. into a stereo track: each side its gain and tail */
GRV_RAM static void add_stereo(float *ol, float *orr, const float *x, uint32_t n, float *glp, float dl, float *grp,
                               float dr, float *tlp, float *trp, float tk)
{
    float gl = *glp, gr = *grp, tl = *tlp, tr = *trp;
    uint32_t i;
    if (tl == 0.0f && tr == 0.0f) {
        for (i = 0; i < n; i++) {
            gl += dl;
            gr += dr;
            ol[i] += x[i] * gl;
            orr[i] += x[i] * gr;
        }
    } else {
        for (i = 0; i < n; i++) {
            gl += dl;
            gr += dr;
            ol[i] += x[i] * gl + tl;
            orr[i] += x[i] * gr + tr;
            tl *= tk;
            tr *= tk;
        }
    }
    *glp = gl, *grp = gr, *tlp = tl, *trp = tr;
}

/* the voice's frames to the full-rate track */
/* the engine's n frames (at the voice's rate) into x, then the filter: 0 once the engine has ended */
static int voice_src(float *x, vc_voice_t *v, uint32_t n)
{
    uint32_t i, t0 = PROF_T();
    int alive;
    for (i = 0; i < n; i++)
        x[i] = 0.0f;
    PROF_ADD(PF_ZERO, t0);
    t0 = PROF_T();
    alive = engine_ops(v->engine)->render(v->st, x, n);
    PROF_ADD(PF_ENG, t0);
    v->xin = x[n - 1u];
    if (!v->fbyp) {
        t0 = PROF_T();
        GRV_FAR(svf_run)(&v->c, &v->dc, &v->f, x, n, v->ftype);
        v->f.ic1 = fm_flush(v->f.ic1);
        v->f.ic2 = fm_flush(v->f.ic2);
        PROF_ADD(PF_SVF, t0);
    }
    return alive;
}

/* the export's lane masks (vpool_t quiet, nosend): VQ_QUIET the voice's output is zeroed after its source (its state
 * runs on), VQ_NOSEND its own sends are dropped; 0 on the FM-1 */
enum { VQ_QUIET = 1, VQ_NOSEND = 2 };
static uint32_t vq_of(const vpool_t *p, const vc_voice_t *v)
{
    uint32_t w = (v->lane >> 5) & 1u, bit = 1u << (v->lane & 31u);
    return ((p->quiet[w] & bit) ? (uint32_t)VQ_QUIET : 0u) | ((p->nosend[w] & bit) ? (uint32_t)VQ_NOSEND : 0u);
}

static void vq_zero(float *x, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        x[i] = 0.0f;
}

/* x: the track's (mono or left) buffer at the chunk, y its right one or NULL (mono: the voice is centred) */
static void render_voice(float *tmp, vc_voice_t *v, vpool_bus_t *b, uint32_t from, uint32_t n, uint32_t vq)
{
    float *x = tmp, amp = v->amp, gl = v->gl, gr = v->gr, tl = v->tl, tr = v->tr, y;
    float *ol, *orr;
    uint32_t i, t0;
    int alive, panned = gl != gr || v->dgl != v->dgr || tl != tr;
    alive = voice_src(x, v, n);
    t0 = PROF_T();
    if (vq & VQ_QUIET)
        vq_zero(x, n);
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
            GRV_FAR(add_mono)(ol, x, n, &gl0, dl, &tl, TAIL_K);
            gr0 = gl0;
            tr = tl;
        } else {
            GRV_FAR(add_stereo)(ol, orr, x, n, &gl0, dl, &gr0, dr, &tl, &tr, TAIL_K);
        }
        if ((v->sa > 0.0f || v->sb > 0.0f) && b->sa[0] && !(vq & VQ_NOSEND)) {   /* a kit sound's own sends: after
                                                                                     * its level and pan */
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
    PROF_ADD(PF_ADD, t0);
    v->amp = amp < 1e-7f ? 0.0f : amp;   /* (a ramp to 0 may end a hair below) */
    v->gl = gl;
    v->gr = gr;
    v->tl = fm_fabsf(tl) < 1e-6f ? 0.0f : tl;
    v->tr = fm_fabsf(tr) < 1e-6f ? 0.0f : tr;
    if (!alive)                       /* the engine ended (a drum hit): its output already was silent */
        v->on = 0;
}

static void render_tail(vc_voice_t *v, vpool_bus_t *b, uint32_t from, uint32_t n, uint32_t vq)
{
    float tl = v->tl, tr = v->tr, *l, *r;
    uint32_t i;
    if (vq & VQ_QUIET) {              /* (the export: its decay only) */
        for (i = 0; i < n; i++)
            tl *= TAIL_K, tr *= TAIL_K;
        v->tl = fm_fabsf(tl) < 1e-6f ? 0.0f : tl;
        v->tr = fm_fabsf(tr) < 1e-6f ? 0.0f : tr;
        return;
    }
    r = bus_track(b, v->track, tl != tr);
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

/* ------------------------------------------------------------ lo-fi rate --- */
/* where a lowered voice adds its frames (docs/DESIGN.md § Lo-fi rate): its left (mono) and right (NULL: centred)
 * outputs and its sends (sa[0] NULL: none), each frame written rep times (GRIT: 2 or 4; CLEAN: once, into the set's
 * scratch), its stolen tail decaying by tk a frame */
typedef struct {
    float *l, *r, *sa[2], *sb[2];
    uint32_t rep;
    float tk;
} vc_dst_t;

static const float TAIL_KR[ENGINE_RATES] = {TAIL_K, TAIL_K * TAIL_K, TAIL_K * TAIL_K * TAIL_K * TAIL_K};

/* render_voice's gains for a lowered voice: its ramps step per voice frame (control set them so), its frames
 * repeated d->rep times */
static void render_lo(float *tmp, vc_voice_t *v, const vc_dst_t *d, uint32_t n, uint32_t vq)
{
    float *x = tmp, amp = v->amp, gl = v->gl, gr = v->gr, tl = v->tl, tr = v->tr, tk = d->tk;
    float fn = (float)n, a1 = amp + v->damp * fn, l1 = gl + v->dgl * fn, r1 = gr + v->dgr * fn;
    float gl0 = amp * gl, gr0 = amp * gr, dl = (a1 * l1 - gl0) / fn, dr = (a1 * r1 - gr0) / fn;
    float sl0 = gl0, sr0 = gr0, *ol = d->l, *orr = d->r, y;
    uint32_t i, j, rep = d->rep, t0;
    int alive = voice_src(x, v, n);
    t0 = PROF_T();
    if (vq & VQ_QUIET)
        vq_zero(x, n);
    if (!orr) {                       /* centred */
        tl = 0.5f * (tl + tr);
        for (i = 0; i < n; i++) {
            float o;
            gl0 += dl;
            o = x[i] * gl0 + tl;
            tl *= tk;
            for (j = 0; j < rep; j++)
                ol[i * rep + j] += o;
        }
        gr0 = gl0;
        tr = tl;
    } else {
        for (i = 0; i < n; i++) {
            float o, q;
            gl0 += dl;
            gr0 += dr;
            o = x[i] * gl0 + tl;
            q = x[i] * gr0 + tr;
            tl *= tk;
            tr *= tk;
            for (j = 0; j < rep; j++) {
                ol[i * rep + j] += o;
                orr[i * rep + j] += q;
            }
        }
    }
    if ((v->sa > 0.0f || v->sb > 0.0f) && d->sa[0] && !(vq & VQ_NOSEND)) {   /* a kit sound's own sends: after its
                                                                               * level and pan */
        float ka = v->sa, kb = v->sb;
        for (i = 0; i < n; i++) {
            float sl, sr;
            sl0 += dl;
            sr0 += dr;
            sl = x[i] * sl0;
            sr = x[i] * sr0;
            for (j = 0; j < rep; j++) {
                d->sa[0][i * rep + j] += sl * ka;
                d->sa[1][i * rep + j] += sr * ka;
                d->sb[0][i * rep + j] += sl * kb;
                d->sb[1][i * rep + j] += sr * kb;
            }
        }
    }
    y = x[n - 1u];
    v->ol = y * gl0;
    v->orr = y * gr0;
    v->amp = a1 < 1e-7f ? 0.0f : a1;
    v->gl = l1;
    v->gr = r1;
    v->tl = fm_fabsf(tl) < 1e-6f ? 0.0f : tl;
    v->tr = fm_fabsf(tr) < 1e-6f ? 0.0f : tr;
    if (!alive)
        v->on = 0;
    PROF_ADD(PF_LOADD, t0);
}

/* a GRIT voice: its frames repeated 2 or 4 times straight into the track's buffers (no image filter) */
static void render_grit(float *tmp, vc_voice_t *v, vpool_bus_t *b, uint32_t from, uint32_t n, uint32_t vq)
{
    uint32_t sh = v->rsh, lo = from >> sh, k = ((from + n) >> sh) - lo, at = lo << sh;
    int panned = v->gl != v->gr || v->dgl != v->dgr || v->tl != v->tr;
    vc_dst_t d;
    if (!k)                           /* (no frame of its rate in this chunk) */
        return;
    d.r = bus_track(b, v->track, panned);
    d.l = b->x[v->track] + at;
    if (d.r)
        d.r += at;
    d.sa[0] = d.sa[1] = d.sb[0] = d.sb[1] = 0;
    if ((v->sa > 0.0f || v->sb > 0.0f) && b->sa[0]) {
        bus_sends(b);
        d.sa[0] = b->sa[0] + at, d.sa[1] = b->sa[1] + at, d.sb[0] = b->sb[0] + at, d.sb[1] = b->sb[1] + at;
    }
    d.rep = 1u << sh;
    d.tk = TAIL_KR[sh];
    render_lo(tmp, v, &d, k, vq);
}

/* the halfbands (equiripple: a linear program on the odd phase, 16 and 6 taps, its coefficients outer to inner;
 * the even phase is the input itself, so the DC gain is 1 exactly): every image 51 dB down or more (the stopband from
 * 0.3 of the output rate: 22 kHz content up to 8.8 kHz), flat to 8 kHz, -1.3 dB at 10 kHz (CLEAN is a touch darker);
 * the 11 kHz path's second stage 48 dB down from 16.5 kHz (its input already under 5.5 kHz) */
static const float UPA[VPOOL_UPA / 2u] = {-0.003994991f, 0.009400001f, -0.018566640f, 0.034471971f, -0.059292740f,
                                          0.103114617f, -0.196621614f, 0.631489397f};
static const float UPB[VPOOL_UPB / 2u] = {0.024707241f, -0.126939788f, 0.602232547f};

/* 2x: n inputs x into 2n outputs y (written), the history h (its last 2M inputs) kept. Output 2j is the input M
 * frames back, 2j + 1 the halfway point between it and the next */
GRV_RAM static void up2_a(float *h, const float *x, uint32_t n, float *y)
{
    float w[VPOOL_UPA + VPOOL_LO];
    uint32_t i, j;
    for (i = 0; i < VPOOL_UPA; i++)
        w[i] = h[i];
    for (j = 0; j < n; j++) {         /* (each input stored as the frame that first needs it comes) */
        const float *q = w + j + 1u;
        w[VPOOL_UPA + j] = x[j];
        y[2u * j] = q[7];
        y[2u * j + 1u] = UPA[0] * (q[0] + q[15]) + UPA[1] * (q[1] + q[14]) + UPA[2] * (q[2] + q[13])
                         + UPA[3] * (q[3] + q[12]) + UPA[4] * (q[4] + q[11]) + UPA[5] * (q[5] + q[10])
                         + UPA[6] * (q[6] + q[9]) + UPA[7] * (q[7] + q[8]);
    }
    for (i = 0; i < VPOOL_UPA; i++)
        h[i] = w[n + i];
}

GRV_RAM static void up2_b(float *h, const float *x, uint32_t n, float *y)
{
    float w[VPOOL_UPB + VPOOL_LO];
    uint32_t i, j;
    for (i = 0; i < VPOOL_UPB; i++)
        w[i] = h[i];
    for (j = 0; j < n; j++) {
        const float *q = w + j + 1u;
        w[VPOOL_UPB + j] = x[j];
        y[2u * j] = q[2];
        y[2u * j + 1u] = UPB[0] * (q[0] + q[5]) + UPB[1] * (q[1] + q[4]) + UPB[2] * (q[2] + q[3]);
    }
    for (i = 0; i < VPOOL_UPB; i++)
        h[i] = w[n + i];
}

/* one channel of a set: its n frames at 2^sh lower back to the full rate, added into out (and into out2: a mono set
 * on a stereo track) */
GRV_RAM static void up_add(float *h, uint32_t sh, const float *x, uint32_t n, float *out, float *out2)
{
    float y[GROOVE_CTL], m[VPOOL_LO];
    uint32_t i, k = n << sh;
    if (sh == 1u) {
        up2_a(h, x, n, y);
    } else {
        up2_a(h, x, n, m);            /* 11 -> 22 kHz, then 22 -> 44.1 */
        up2_b(h + VPOOL_UPA, m, 2u * n, y);
    }
    for (i = 0; i < k; i++)
        out[i] += y[i];
    if (out2)
        for (i = 0; i < k; i++)
            out2[i] += y[i];
}

static uint8_t count_down(uint8_t c, uint32_t n) { return (uint8_t)(c > n ? c - n : 0u); }

/* track t's CLEAN voices at 2^sh below the full rate, this pass: summed at their rate in the group's scratch (a kit
 * set's right and sends: the pool's one copy), then through the track's interpolators into its buffers (and a kit
 * track's pair and sends) */
static void render_set(vpool_t *p, vc_grp_t *G, vpool_bus_t *b, uint32_t t, uint32_t sh, uint32_t from, uint32_t n)
{
    vc_set_t *S = &p->set[t][sh - 1u];
    uint32_t lo = from >> sh, k = ((from + n) >> sh) - lo, at = lo << sh, i, c, has = 0, pan = 0, snd = 0;
    uint32_t slot = p->seq->prj->trk[t].kit;
    /* the set's histories at its rate's length (SET_HN floats: what up_add reads), its kit slot's right and sends
     * (a kit track only: SET_KIT), and each channel's sum at its rate. Worked out where they are used, not kept:
     * this function is inlined into the deepest render path, and a value held across its calls is stack on both
     * cores */
#define SET_KIT (slot < GROOVE_KIT_SLOTS)   /* a kit track: its slot's right and sends are there */
#define SET_HN (sh == 1u ? VPOOL_UPA : VPOOL_UPH)
#define SET_H (sh == 1u ? p->h22[t] : p->h11[t])
#define SET_HX(c) (sh == 1u ? p->x22[slot][c] : p->x11[slot][c])
#define SET_CH(c) ((c) == VPOOL_LO_L ? G->lo : p->lo_kit[(c) - 1u])
    int stereo, sends;
    vc_dst_t d;
    float *r;
    uint32_t t0;
    if (!k)
        return;
    t0 = PROF_T();
    if (!b->y[t])                     /* (no right buffer: not a kit track's set, whatever its slot says) */
        slot = GROOVE_KIT_SLOTS;
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        if (!(G->mask >> i & 1u) || !v->on || v->track != t || v->rsh != sh || v->grit)
            continue;
        has = 1;
        pan |= v->gl != v->gr || v->dgl != v->dgr || v->tl != v->tr;
        snd |= v->sa > 0.0f || v->sb > 0.0f;
    }
    if (!SET_KIT)                     /* (a melodic track: centred, no sends of its own) */
        pan = snd = 0;
    if (pan && !S->rlive)             /* the right channel has been the left: it starts from the left's history */
        for (i = 0; i < SET_HN; i++)
            SET_HX(0)[i] = SET_H[i];
    if (snd && !S->slive)
        for (c = 1; c < VPOOL_LO_N - 1u; c++)
            for (i = 0; i < SET_HN; i++)
                SET_HX(c)[i] = 0.0f;
    if (has)
        S->live = VPOOL_FLUSH;
    if (pan)
        S->rlive = VPOOL_FLUSH;
    if (snd)
        S->slive = VPOOL_FLUSH;
    /* (SET_KIT: a track that left the KIT while its right or sends still flushed has no slot's histories any
     * more, and the shared channels are the kits' group's alone: mono, no sends, from here) */
    stereo = SET_KIT && S->rlive != 0u;
    sends = SET_KIT && S->slive != 0u && b->sa[0];
    for (c = 0; c < VPOOL_LO_N; c++)
        if (c == VPOOL_LO_L || (c == VPOOL_LO_R && stereo) || (c >= VPOOL_LO_SA && sends))
            for (i = 0; i < k; i++)
                SET_CH(c)[i] = 0.0f;
    d.l = SET_CH(VPOOL_LO_L);
    d.r = stereo ? SET_CH(VPOOL_LO_R) : 0;
    d.sa[0] = sends ? SET_CH(VPOOL_LO_SA) : 0, d.sa[1] = SET_CH(VPOOL_LO_SA + 1);
    d.sb[0] = SET_CH(VPOOL_LO_SB), d.sb[1] = SET_CH(VPOOL_LO_SB + 1);
    d.rep = 1;
    d.tk = TAIL_KR[sh];
    PROF_ADD(PF_SET, t0);
    for (i = 0; i < GROOVE_VOICES && has; i++) {
        vc_voice_t *v = &p->v[i];
        if ((G->mask >> i & 1u) && v->on && v->track == t && v->rsh == sh && !v->grit)
            render_lo(G->tmp, v, &d, k, vq_of(p, v));
    }
    t0 = PROF_T();
    r = bus_track(b, t, stereo);      /* (the right buffer once the track is stereo: a mono set adds there too) */
    GRV_FAR(up_add)(SET_H, sh, SET_CH(VPOOL_LO_L), k, b->x[t] + at, r && !stereo ? r + at : 0);
    if (stereo)                       /* (stereo: the slot's histories and r are there) */
        GRV_FAR(up_add)(SET_HX(0), sh, SET_CH(VPOOL_LO_R), k, r + at, 0);
    if (sends) {
        bus_sends(b);
        GRV_FAR(up_add)(SET_HX(1), sh, SET_CH(VPOOL_LO_SA), k, b->sa[0] + at, 0);
        GRV_FAR(up_add)(SET_HX(2), sh, SET_CH(VPOOL_LO_SA + 1), k, b->sa[1] + at, 0);
        GRV_FAR(up_add)(SET_HX(3), sh, SET_CH(VPOOL_LO_SB), k, b->sb[0] + at, 0);
        GRV_FAR(up_add)(SET_HX(4), sh, SET_CH(VPOOL_LO_SB + 1), k, b->sb[1] + at, 0);
    }
    PROF_ADD(PF_UP, t0);
    if (!has)
        S->live = count_down(S->live, k);
    if (!pan)
        S->rlive = count_down(S->rlive, k);
    if (!snd)
        S->slive = count_down(S->slive, k);
#undef SET_KIT
#undef SET_HN
#undef SET_H
#undef SET_HX
#undef SET_CH
}

/* ------------------------------------------------------------ the span --- */
/* A span: the group's frames between two of its events (docs/DESIGN.md § Render), cut where its ticks fall into
 * chunks of at most GROOVE_CTL frames. Its voices render run by run: a run is one engine's voices (and the lowered sets
 * they play in), each through the whole span, so an engine's code comes into the chip's instruction cache once a span
 * rather than once a tick (0.2.8: a song of ten engines read about 1.7 x the sum of its parts). Within a run the
 * chunks go in order, its voices' controls on each tick's first frame as before, so the lanes' cache still serves a
 * chord once a tick. The group's LFOs run first, for every tick the span crosses (they read nothing a voice writes);
 * what a control reads of them (each LFO's on and offset) is kept a tick (vpool_t son, samt) and put back on the
 * run's tracks before its voices tick. Only the sum's order changes (float noise) */
typedef struct {
    uint32_t n, last, lfo;            /* chunks; the chunk of the span's last tick (VPOOL_SPAN: none); tracks with an
                                       * LFO on at one of its ticks */
    uint16_t at[VPOOL_SPAN];          /* each chunk's first frame (from the span's) */
    uint8_t m[VPOOL_SPAN], tick[VPOOL_SPAN];   /* its frames; a tick starts it */
    uint32_t no[VPOOL_SPAN];          /* its tick's number (the lanes' cache stamp) */
} vc_span_t;
typedef char grv_vpool_span[VPOOL_SPAN * GROOVE_CTL - (GROOVE_CTL - 1u) >= GROOVE_BLOCK ? 1 : -1];   /* (a block
                                                                                 * from anywhere in a tick: one span) */

/* the chunks, the ticks counted and the LFOs run for each (their outputs kept); the group's place moved to the end */
static void span_plan(vpool_t *p, uint32_t gi, uint32_t n, vc_span_t *s)
{
    vc_grp_t *G = &p->g[gi];
    uint32_t pos = G->pos, ticked = G->ticked, o = 0, t, k;
    s->n = s->lfo = 0;
    s->last = VPOOL_SPAN;
    while (o < n) {                   /* (n <= VPOOL_SPAN * GROOVE_CTL - pos: VPOOL_SPAN chunks at most) */
        uint32_t c = s->n++, m = GROOVE_CTL - pos;
        if (m > n - o)
            m = n - o;
        s->at[c] = (uint16_t)o;
        s->m[c] = (uint8_t)m;
        s->tick[c] = (uint8_t)(pos == 0 && !ticked);
        if (s->tick[c]) {
            uint32_t t0 = PROF_T();
            tick_next(G);
            lfo_tick(p, gi);
            for (t = 0; t < GROOVE_TRACKS; t++) {
                uint32_t on = 0;
                if (p->grp[t] != gi)
                    continue;
                for (k = 0; k < VPOOL_LFOS; k++) {
                    on |= (uint32_t)(p->mod[t][k].on != 0u) << k;
                    p->samt[c][t][k] = p->mod[t][k].amt;
                }
                p->son[c][t] = (uint8_t)on;
                s->lfo |= on ? 1u << t : 0u;
            }
            s->last = c;
            ticked = 1;
            PROF_ADD(PF_TICK, t0);
        }
        s->no[c] = G->tick;
        pos += m;
        o += m;
        if (pos >= GROOVE_CTL) {
            pos = 0;
            ticked = 0;
        }
    }
    G->pos = (uint8_t)pos;
    G->ticked = (uint8_t)ticked;
}

/* the LFOs as they were on chunk c's tick, on the tracks given (a bit each) */
static void span_mods(vpool_t *p, uint32_t c, uint32_t tracks)
{
    uint32_t t, k;
    for (t = 0; tracks; t++, tracks >>= 1)
        if (tracks & 1u)
            for (k = 0; k < VPOOL_LFOS; k++) {
                p->mod[t][k].on = (uint8_t)(p->son[c][t] >> k & 1u);
                p->mod[t][k].amt = p->samt[c][t][k];
            }
}

/* a run through the span: its voices (a bit each) and its sets (a bit per track and lowered rate: those its CLEAN
 * voices play in, and with no voice, the ones still flushing). a: the span's last tick's count */
static void render_run(vpool_t *p, uint32_t gi, vpool_bus_t *b, uint32_t from, const vc_span_t *s, uint32_t run,
                       uint32_t sets, vc_acc_t *a)
{
    vc_grp_t *G = &p->g[gi];
    uint32_t c, i, t, mk, tracks = 0, tk = p->ticks ? p->ticks() : 0u;
    for (i = 0, mk = run; mk; i++, mk >>= 1)
        if (mk & 1u)
            tracks |= 1u << GROOVE_TRK(p->v[i].track);
    tracks &= s->lfo;                 /* (a track whose LFOs stayed off: nothing to put back) */
    for (c = 0; c < s->n; c++) {
        uint32_t at = from + s->at[c], m = s->m[c], low = 0;   /* low: the sets with CLEAN voices this chunk */
        if (s->tick[c] && run) {
            uint32_t t0 = PROF_T();
            if (tracks)
                span_mods(p, c, tracks);
            for (i = 0, mk = run; mk; i++, mk >>= 1)
                if (mk & 1u)
                    voice_tick(p, s->no[c], i, c == s->last ? a : 0);
            PROF_ADD(PF_TICK, t0);
            if (p->ticks)             /* (the per-track profile leaves the ticks out, as it did) */
                tk = p->ticks();
        }
        for (i = 0, mk = run; mk; i++, mk >>= 1) {
            vc_voice_t *v = &p->v[i];
            if (!(mk & 1u))
                continue;
            if (v->on && v->rsh && !v->grit) {
                low |= 1u << (2u * (GROOVE_TRK(v->track)) + v->rsh - 1u);
                continue;
            } else if (v->on && v->rsh)
                render_grit(G->tmp, v, b, at, m, vq_of(p, v));
            else if (v->on)
                render_voice(G->tmp, v, b, at, m, vq_of(p, v));
            else if (v->tl != 0.0f || v->tr != 0.0f)
                render_tail(v, b, at, m, vq_of(p, v));
            else
                continue;
            if (p->ticks) {           /* (the per-track profile: one read a voice rendered) */
                uint32_t t2 = p->ticks();
                p->trk_tk[GROOVE_TRK(v->track)] += t2 - tk;
                tk = t2;
            }
        }
        for (t = 0, mk = sets; mk; t++, mk >>= 2) {
            for (i = 1; i < ENGINE_RATES; i++)
                if ((mk >> (i - 1u) & 1u) && ((low >> (2u * t + i - 1u) & 1u) || p->set[t][i - 1u].live)) {
                    render_set(p, G, b, t, i, at, m);
                    if (p->ticks) {   /* (a lowered rate's voices render in their set) */
                        uint32_t t2 = p->ticks();
                        p->trk_tk[t] += t2 - tk;
                        tk = t2;
                    }
                }
        }
    }
}

static void render_span(vpool_t *p, uint32_t gi, vpool_bus_t *b, uint32_t from, uint32_t n)
{
    vc_grp_t *G = &p->g[gi];
    vc_span_t s;
    vc_acc_t a = {0, 0, 0, 0};
    uint8_t key[GROOVE_VOICES];
    uint32_t i, j, t, mk = G->mask & G->busy, todo = mk, owned = 0, flush = 0;
    span_plan(p, gi, n, &s);
    if (s.last < VPOOL_SPAN)
        trk_pm_zero(p, gi);
    /* each voice's run: its engine (0xFF: an ended voice's stolen tail); a CLEAN lowered voice its set's, the run of
     * the set's first voice (a set renders once a chunk, all its voices in one run: a track's old engine's voices
     * may share it with the new one's) */
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &p->v[i];
        if (!(mk >> i & 1u))
            continue;
        key[i] = v->on ? v->engine : 0xFFu;
        if (v->on && v->rsh && !v->grit)
            for (j = 0; j < i; j++) {
                const vc_voice_t *w = &p->v[j];
                if ((mk >> j & 1u) && w->on && w->rsh == v->rsh && !w->grit && w->track == v->track) {
                    key[i] = key[j];
                    break;
                }
            }
    }
    while (todo) {                    /* the runs, in their first voices' order */
        uint32_t run = 0, sets = 0, k;
        for (i = 0; !(todo >> i & 1u); i++)
            ;
        k = key[i];
        for (j = i; j < GROOVE_VOICES; j++)
            if ((todo >> j & 1u) && key[j] == k) {
                const vc_voice_t *v = &p->v[j];
                run |= 1u << j;
                if (v->on && v->rsh && !v->grit)
                    sets |= 1u << (2u * (GROOVE_TRK(v->track)) + v->rsh - 1u);
            }
        todo &= ~run;
        owned |= sets;
        render_run(p, gi, b, from, &s, run, sets, &a);
    }
    for (t = 0; t < GROOVE_TRACKS; t++)   /* the sets still flushing with no voice: a run of their own */
        if (p->grp[t] == gi)
            for (i = 1; i < ENGINE_RATES; i++)
                if (p->set[t][i - 1u].live && !(owned >> (2u * t + i - 1u) & 1u))
                    flush |= 1u << (2u * t + i - 1u);
    if (flush)
        render_run(p, gi, b, from, &s, 0, flush, 0);
    if (s.last < VPOOL_SPAN) {
        acc_keep(G, &a);
        span_mods(p, s.last, s.lfo);   /* the LFOs as the last tick left them (a note-on, the next span) */
    }
}

void vpool_render_grp(vpool_t *p, uint32_t gi, vpool_bus_t *b, uint32_t from, uint32_t n)
{
    gi &= 1u;
    while (n) {                       /* (a longer call than a block: in spans of VPOOL_SPAN ticks) */
        uint32_t m = VPOOL_SPAN * GROOVE_CTL - p->g[gi].pos;
        if (m > n)
            m = n;
        p->g[gi].spans++;
        render_span(p, gi, b, from, m);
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
static const uint8_t ENG_CLASS[ENG_COUNT] = {VPOOL_CLASS_KIT, 2u, 0u, 0u, 4u, 8u, 16u, 0u,
                                             0u, 0u, 32u, 0u, 0u, 64u, 0u, 0u, 128u, 0u, 0u};   /* (MALLETS: its tremolo
                                                                                     * motor's phase; CHOIR, PIANO:
                                                                                     * their slots. The byte is full:
                                                                                     * the next class widens it) */

static uint32_t eng_class(uint32_t e) { return e < ENG_COUNT ? ENG_CLASS[e] : 0u; }

void vpool_units(const vpool_t *p, uint8_t unit[GROOVE_TRACKS], uint8_t cls[GROOVE_TRACKS],
                 const uint8_t *link)
{
    uint32_t i, t, u, again = 1;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        cls[t] = (uint8_t)eng_class(p->seq->prj->trk[t].engine);
        unit[t] = (uint8_t)t;
    }
    for (i = 0; i < GROOVE_VOICES; i++) {   /* a voice still sounding where the track changed its engine */
        const vc_voice_t *v = &p->v[i];
        if (v->on || v->tl != 0.0f || v->tr != 0.0f)
            cls[GROOVE_TRK(v->track)] |= (uint8_t)(v->kit ? VPOOL_CLASS_KIT : eng_class(v->engine));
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
    for (t = 0; link && t < GROOVE_TRACKS; t++) {   /* the caller's pairs (a FOLLOW DUCK and its source): their
                                                      * units one, under the lower number */
        uint8_t a = unit[t], b, lo, hi;
        if (link[t] >= GROOVE_TRACKS)
            continue;
        b = unit[link[t]];
        lo = a < b ? a : b;
        hi = a < b ? b : a;
        for (u = 0; u < GROOVE_TRACKS; u++)
            if (unit[u] == hi)
                unit[u] = lo;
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
            p->g[p->grp[GROOVE_TRK(v->track)]].mask |= 1u << i;
    }
    A->busy = B->busy = A->mask | B->mask;   /* (the free voices join busy at their note-ons) */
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
    p->g[0].busy |= p->g[1].busy;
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

uint32_t vpool_cut(vpool_t *p, uint32_t mask, int held)
{
    uint32_t i, best = GROOVE_VOICES, br = 4u, c;
    vc_voice_t *v;
    for (i = 0; i < GROOVE_VOICES; i++) {   /* rank: released melodic, released kit, held melodic, held kit */
        const vc_voice_t *w = &p->v[i];
        uint32_t r;
        if (!(mask >> i & 1u) || !w->on || (w->gate && !held))
            continue;
        r = (w->gate ? 2u : 0u) + (w->kit ? 1u : 0u);
        if (r < br || (r == br && w->age < p->v[best].age)) {
            best = i;
            br = r;
        }
    }
    if (best == GROOVE_VOICES)
        return 0u;
    v = &p->v[best];
    c = v->cpm + (v->fbyp ? 0u : rate_pm(VPOOL_FILTER_PM, v->engine, v->rsh));
    v->tl += v->ol;                   /* (as a note-on's steal: the last frame out decays under TAIL_K, render_tail) */
    v->tr += v->orr;
    v->on = 0;
    p->cuts++;
    return c + 1u;
}

uint32_t vpool_tracks_mask(const vpool_t *p, uint32_t tracks)
{
    uint32_t i, m = 0;
    for (i = 0; i < GROOVE_VOICES; i++)
        if (p->v[i].on && (tracks >> GROOVE_TRK(p->v[i].track) & 1u))
            m |= 1u << i;
    return m;
}

int vpool_note_adds(const vpool_t *p, uint32_t t, uint32_t lane, uint32_t note, uint32_t engine, uint32_t more)
{
    uint32_t i, n = more, how = 0;
    t = GROOVE_TRK(t);
    if (lane >= GROOVE_TRACKS) {      /* a drum struck again: its ringing hit is choked */
        for (i = 0; i < GROOVE_VOICES; i++)
            if (p->v[i].on && p->v[i].kit && !p->v[i].choke && p->v[i].track == t && p->v[i].lane == lane)
                return 0;
        return 1;
    }
    if (engine < ENG_COUNT && legato_voice(p, VPOOL_ALL, t, lane, engine, &how) < GROOVE_VOICES)
        return 0;
    if (restrike_voice(p, VPOOL_ALL, t, lane, note) < GROOVE_VOICES)
        return 0;
    for (i = 0; i < GROOVE_VOICES; i++)
        n += p->v[i].on && p->v[i].track == t;
    return n < cap_of(p, t, lane, engine);
}

void vpool_mute(vpool_t *p)
{
    uint32_t i;
    for (i = 0; i < GROOVE_VOICES; i++) {
        p->v[i].on = 0;
        p->v[i].tl = p->v[i].tr = 0.0f;
    }
    for (i = 0; i < GROOVE_TRACKS; i++)   /* (nothing sounds: the estimates the next split reads) */
        p->trk_pm[i] = 0;
    p->g[0].pm = p->g[1].pm = 0;
    p->g[0].active = p->g[1].active = 0;
    totals(p);
}

uint32_t vpool_voices(const vpool_t *p) { return p->active; }
uint32_t vpool_cpu_pm(const vpool_t *p) { return p->cpu_pm; }
