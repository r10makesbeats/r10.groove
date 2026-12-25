/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "core.h"
#include "fastmath.h"
#include "../voice/chain.h"

typedef char grv_mix_counts[DUCK_SOURCES == 1u + GROOVE_TRACKS + GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS ? 1 : -1];
typedef char grv_mix_sfx_ids[FXP_COUNT == 32u ? 1 : -1];   /* (a bit each in lane_on, key_on) */

#define SILENT FXI_SILENT          /* -90 dBFS (fx.h): a send bus's input and return under it are silence */

/* ------------------------------------------------------------- values --- */
typedef struct { const core_t *c; uint32_t t; } mctx_t;

/* a kit track's sound lane with pid locked now to other than its base (GROOVE_LANES: none): its sounds' lanes in
 * their order, both sections of a SIZE 22 kit (project_track_lane's: section A's 11 from project_lane0, then on round
 * the kit lanes). Out of line (the faders' code stays as small as with one kit size); a lane with no lock active costs
 * a byte's test, no call and no divide (it runs 4-5 times a kit track a block, for each of its 11 or 22 lanes; 0.2.3
 * called project_track_lane, two divides, for each) */
static __attribute__((noinline)) uint32_t kit_locked(const core_t *c, uint32_t t, uint32_t pid)
{
    const track_t *T = &c->prj->trk[GROOVE_TRK(t)];
    uint32_t n = T->kit22 ? GROOVE_KIT_MAX : GROOVE_KIT_SOUNDS, l, i;
    int32_t base;
    if (T->kit >= GROOVE_KIT_SLOTS)   /* (tval asks only for a kit track) */
        return GROOVE_LANES;
    base = project_base(c->prj, t, 0, pid);
    l = GROOVE_TRACKS + (uint32_t)T->kit * GROOVE_KIT_SOUNDS;
    for (i = 0; i < n; i++) {
        if (c->seq.nact[l] && seq_value(&c->seq, t, l, pid) != base)
            return l;
        if (++l == GROOVE_LANES)      /* (section B of a SIZE 22 kit in slot 2: slot 1's lanes) */
            l = GROOVE_TRACKS;
    }
    return GROOVE_LANES;
}

/* a track-level parameter's live value: the base or the track lane's lock, plus the LFOs; a kit track's from the
 * first of its sounds' lanes with that parameter locked now (else its base) */
static float tval(const core_t *c, uint32_t t, uint32_t pid)
{
    if (project_is_kit(c->prj, t)) {
        uint32_t l = kit_locked(c, t, pid);
        if (l < GROOVE_LANES)
            return vpool_value(&c->vp, t, l, pid);
    }
    return vpool_value(&c->vp, t, t, pid);
}

static float tget(const void *ctx, uint32_t pid)
{
    const mctx_t *x = (const mctx_t *)ctx;
    return tval(x->c, x->t, pid);
}


/* track t's track-level values are the project's own right now: no LFO on, no lock active on its lane (a kit track:
 * on any of its sounds' lanes), so tval is the base value itself. The usual track: its values then come straight from
 * the project (0.2.9: until then every insert slot's eight values came through tval every block, most of what the
 * block's begin cost live over the bench's). Out of line, as kit_locked is: the faders' code stays small */
static __attribute__((noinline)) int trk_plain(const core_t *c, uint32_t t)
{
    const track_t *T = &c->prj->trk[t];
    const vc_mod_t *m = c->vp.mod[t];
    if ((m[0].on | m[1].on | m[2].on) || c->seq.nact[t])
        return 0;
    if (T->kit < GROOVE_KIT_SLOTS) {  /* (kit_locked's lanes) */
        uint32_t n = T->kit22 ? GROOVE_KIT_MAX : GROOVE_KIT_SOUNDS, l = GROOVE_TRACKS + (uint32_t)T->kit * GROOVE_KIT_SOUNDS;
        uint32_t i;
        for (i = 0; i < n; i++) {
            if (c->seq.nact[l])
                return 0;
            if (++l == GROOVE_LANES)
                l = GROOVE_TRACKS;
        }
    }
    return 1;
}

/* --------------------------------------------------------------- init --- */
void mix_init(core_t *c)
{
    mix_t *m = &c->mix;
    uint8_t *mem = (uint8_t *)c->fxmem;
    int ok = mem && c->fxbytes >= MIX_MEM_BYTES;
    uint32_t t, s, i;
    for (t = 0; t < GROOVE_TRACKS; t++)
        for (s = 0; s < 2u; s++) {
            fxi_init(&m->ins[t][s], ok ? mem : 0, FXI_MEM_BYTES);
            if (ok)
                mem += FXI_MEM_BYTES;
        }
    fxm_init(&m->mst, ok ? mem : 0, ok ? mem + FXI_MEM_BYTES : 0, FXI_MEM_BYTES);
    if (ok)
        mem += 2u * FXI_MEM_BYTES;
    fxd_init(&m->dly, ok ? mem : 0, FXD_MEM_BYTES);
    if (ok)
        mem += FXD_MEM_BYTES;
    fxr_init(&m->rev, ok ? mem : 0, FXR_MEM_BYTES);
    if (ok)
        mem += FXR_MEM_BYTES;
    fxp_init(&m->pin, ok ? mem : 0, FXP_MEM_BYTES);
    if (ok)
        mem += FXP_MEM_BYTES;
    for (t = 0; t < GROOVE_TRACKS; t++) {   /* the engines' post blocks (reset when a track's engine wants one) */
        m->post_mem[t] = ok ? mem + t * ENGINE_POST_BYTES : 0;
        m->post_eng[t] = 0xFFu;
        m->post_live[t] = 0;
    }
    m->buf = c->bufs;
    for (t = 0; t < GROOVE_TRACKS; t++)
        for (i = 0; i < 4u; i++)
            m->g[t][i] = 0.0f;
    m->idle[0] = m->idle[1] = MIX_SEND_IDLE;
    for (t = 0; t < GROOVE_TRACKS; t++)
        m->trk_fx[t] = 0;
    m->live[0] = m->live[1] = m->wide[0] = m->wide[1] = 0;
    m->fm_g[0] = m->fm_g[1] = 0;
    m->fx1_pm = m->pre_pm = m->ser_pm = 0;
    m->tail_pm = m->tail_c2 = 0;
    m->throw_peak = m->throw_dry = m->throw_sum = 0.0f;
    m->throw_gain = 1.0f;
    m->lane_on = 0;
    m->npev = 0;
    m->key_on = 0;
    m->arm_req = 0;
    {
        fxp_send_t z = {{0.0f, 0.0f}, {0.0f, 0.0f}, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, -1.0f, -1, 0.0f, 0.0f, -1.0f};
        m->ps = z;
        m->tl.ps = z;
    }
    m->mk.note = -1;
    m->mk.nhit[0] = m->mk.nhit[1] = 0;
    m->tl.mk = m->mk;
    m->tl.state = MIX_ST_EMPTY;
    m->tl.npev = 0;
    if (m->buf) {                     /* LOW LAT's three sets of send buses (mix.h mix_snd_t) */
        mix_bufs_t *B = m->buf;
        float **q = m->snd.set[0];
        q[0] = B->sa[0], q[1] = B->sa[1], q[2] = B->sb[0], q[3] = B->sb[1];
        q = m->snd.set[1];
        q[0] = B->st.sa[0], q[1] = B->st.sa[1], q[2] = B->st.sb[0], q[3] = B->st.sb[1];
        q = m->snd.set[2];
        q[0] = B->st.key[0], q[1] = B->st.key[1], q[2] = B->sh[0], q[3] = B->sh[1];
    }
    m->snd.is = 1, m->snd.iw[0] = 0, m->snd.iw[1] = 2;
    m->snd.ran = m->snd.wet = m->snd.job = 0;
    m->snd.pm = 0;
    m->snd.ps = m->ps;
    m->fad_g[0] = m->fad_g[1] = 0;
    m->dry1 = 0;
    mix_sends_rest(m);
    if (m->buf)                       /* (a load: nothing stashed sounds on) */
        for (i = 0; i < GROOVE_BLOCK; i++)
            m->buf->st.l[i] = m->buf->st.r[i] = 0.0f;
    m->overload = m->over = m->over_hold = m->warn = 0;
    m->fx_pm = m->total_pm = m->path_pm = 0;
    m->quiet = m->no_master = m->noshed = 0;
    mix_meter_reset(m);
}

void mix_sends_rest(mix_t *m)
{
    m->snd.pend = m->snd.sends = 0;
    m->snd.wet = 0;
    m->idle[0] = m->idle[1] = MIX_SEND_IDLE;
}

void mix_hold(core_t *c)
{
    mix_t *m = &c->mix;
    m->tl.state = MIX_ST_EMPTY;
    m->tl.npev = 0;
    m->tl.mk.note = -1;
    m->tl.mk.nhit[0] = m->tl.mk.nhit[1] = 0;
    m->mk.note = -1;
    m->mk.nhit[0] = m->mk.nhit[1] = 0;
    m->npev = 0;
    m->tail_c2 = 0;
    m->snd.ran = 0;
    mix_sends_rest(m);
    m->warn = MIX_WARN_BLOCKS;
}

void mix_meter_reset(mix_t *m)
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        m->trk_peak[t] = 0.0f;
#if MIX_INS_METER
        m->ins_gmin[t] = 1.0f;
#endif
    }
    m->send_in[0] = m->send_in[1] = m->out_peak = 0.0f;
    m->click.peak = 0.0f;
}

/* the click: 2 kHz on a bar's first beat, 1 kHz on the others (quieter), about 40 ms long; CLICK LVL squared */
#define CLICK_HZ_HI 2000.0f
#define CLICK_HZ_LO 1000.0f
void mix_click(core_t *c, uint32_t at, uint32_t accent)
{
    mix_t *m = &c->mix;
    float lv = (float)c->prj->rec.click_lvl * 0.01f, f = (accent ? CLICK_HZ_HI : CLICK_HZ_LO) * (1.0f / GROOVE_SR);
    m->click.c = 1.0f;
    m->click.s = 0.0f;
    m->click.ks = fm_sin_turns(f);
    m->click.kc = fm_sin_turns(f + 0.25f);
    m->click.env = lv * lv * (accent ? 0.5f : 0.3f);
    m->click.dec = 1.0f - 1.0f / (0.008f * GROOVE_SR);   /* (-60 dB in about 55 ms) */
    m->click.at = (int32_t)(at < GROOVE_BLOCK ? at : GROOVE_BLOCK - 1u);
    m->click.hits++;
}

static void click_run(mix_t *m, float *l, float *r, uint32_t n)
{
    float c = m->click.c, s = m->click.s, kc = m->click.kc, ks = m->click.ks, e = m->click.env, d = m->click.dec;
    float pk = m->click.peak;
    uint32_t i = m->click.at > 0 ? (uint32_t)m->click.at : 0u;
    m->click.at = -1;
    if (e < 1e-4f)
        return;
    for (; i < n; i++) {
        float v = s * e, c2 = c * kc - s * ks;
        s = s * kc + c * ks;
        c = c2;
        e *= d;
        l[i] += v;
        r[i] += v;
        pk = fm_maxf(pk, fm_fabsf(v));
    }
    m->click.c = c, m->click.s = s, m->click.env = e < 1e-4f ? 0.0f : e, m->click.peak = pk;
}

/* The picker changes only the running effect, never the project's type, locks or LFO destinations.
 * Invalidate a stale request in the render too, before the next panel poll. */
static uint32_t audition_word(const core_t *c)
{
    uint32_t a = c->mix.audition;
    return a && ((uint8_t)(a >> 16) != c->set_gen || ((a >> 24) && !c->seq.tp.playing)) ? 0 : a;
}

static void audition_type(fxi_t *f, uint32_t a)
{
    if (f->type != (uint8_t)a)
        fxi_type(f, (uint8_t)a);
}

/* -------------------------------------------------------------- block --- */
void mix_begin(core_t *c, uint32_t n)
{
    mix_t *m = &c->mix;
    const project_t *P = c->prj;
    vpool_bus_t *b = &m->bus;
    uint32_t t, duck = 0, audition = audition_word(c), pick = (uint8_t)(audition >> 8);
    if (!m->buf)
        return;
    b->n = n;
    b->used = b->stereo = b->sends = 0;
    m->live[0] = m->live[1] = m->wide[0] = m->wide[1] = 0;
    m->fm_g[0] = m->fm_g[1] = 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const int16_t *tp = P->trk[t].p;
        m->trk_lvl[t] = m->trk_lvl[t] > 1e-4f ? m->trk_lvl[t] * MIX_METER_FALL : 0.0f;   /* (the meters' release) */
        b->x[t] = m->buf->trk[t];
        b->y[t] = P->trk[t].kit < GROOVE_KIT_SLOTS ? m->buf->rt[t] : 0;
        if (pick && (pick - 1u) / 2u == t) {
            uint32_t slot = (pick - 1u) & 1u;
            mctx_t x;
            x.c = c;
            x.t = t;
            audition_type(&m->ins[t][slot], audition);
            fxi_control(&m->ins[t][slot ^ 1u], tget, &x, slot ? PID_INS1 : PID_INS2);
        } else if (trk_plain(c, t)) {        /* the project's own values: an empty slot that stays empty is two tests */
            if (tp[PID_INS1] != FX_NONE || m->ins[t][0].type != FX_NONE)
                fxi_values(&m->ins[t][0], &tp[PID_INS1]);
            if (tp[PID_INS2] != FX_NONE || m->ins[t][1].type != FX_NONE)
                fxi_values(&m->ins[t][1], &tp[PID_INS2]);
        } else {                      /* a lock or an LFO somewhere on the track: each value as it is now */
            mctx_t x;
            x.c = c;
            x.t = t;
            fxi_control(&m->ins[t][0], tget, &x, PID_INS1);
            fxi_control(&m->ins[t][1], tget, &x, PID_INS2);
        }
        duck |= (uint32_t)(m->ins[t][0].type == FX_DUCK) << (2u * t) | (uint32_t)(m->ins[t][1].type == FX_DUCK) << (2u * t + 1u);
    }
    m->ducks = duck;                  /* (the tracks' DUCK slots this block: mix_note's) */
    {   /* the send buses this block's voices and faders write (mix.h: LOW LAT's sets change roles a block) */
        mix_snd_t *q = &m->snd;
        float **ss;
        uint32_t i, k;
        q->ran = q->wet = q->job = 0;
        m->dry1 = 0;
        m->fad_g[0] = m->fad_g[1] = 0;
        if (c->pmode == CORE_CPU_LOWLAT) {
            if (m->tl.state != MIX_ST_EMPTY) {   /* POWER's last tail still to play (its buffers: the stash set
                                                 * and the partial sum): this block on one core (core_split), from
                                                 * the set POWER wrote; nothing of LOW LAT's is stashed yet */
                q->pend = 0;
                q->is = 1, q->iw[0] = 0, q->iw[1] = 2;
            }
        } else {                      /* POWER: the first set, always. A block LOW LAT left stashed is still run and
                                       * heard this block (mix_end); out of POWER's set first, if it is there */
            if (q->pend && q->is == 0u) {
                for (k = 0; k < 4u; k++)
                    for (i = 0; i < GROOVE_BLOCK; i++)
                        q->set[1][k][i] = q->set[0][k][i];
                q->is = 1;
            }
            q->iw[0] = 0;
            q->iw[1] = q->pend && q->is == 2u ? 1u : 2u;
            if (!q->pend)
                q->is = 1;
        }
        ss = q->set[q->iw[0]];
        b->sa[0] = ss[0], b->sa[1] = ss[1], b->sb[0] = ss[2], b->sb[1] = ss[3];
    }
    /* (the send buses' and the master's values: their runner's, on its core; the send punch-ins' work: mix_end, or
     * the tail when the MASTER is their target) */
    m->npev = 0;
    m->tail_c2 = 0;
}

void mix_split_buses(core_t *c, uint32_t kitg)
{
    mix_t *m = &c->mix;
    vpool_bus_t *b = &m->bus, *b2 = &m->bus2;
    *b2 = *b;                         /* group 1's flags of its own */
    b2->sends = 0;
    if (c->pmode == CORE_CPU_LOWLAT) {   /* each group its own set: the kits' group's voices write theirs */
        float **ss = m->snd.set[m->snd.iw[1]];
        b2->sa[0] = ss[0], b2->sa[1] = ss[1], b2->sb[0] = ss[2], b2->sb[1] = ss[3];
    }
    if (kitg)
        b->sa[0] = b->sa[1] = b->sb[0] = b->sb[1] = 0;
    else
        b2->sa[0] = b2->sa[1] = b2->sb[0] = b2->sb[1] = 0;
}

/* the master's values (its runner's core: they are its FX) */
static void master_values(core_t *c)
{
    mix_t *m = &c->mix;
    const project_t *P = c->prj;
    uint32_t i;
    uint32_t audition = audition_word(c);
    for (i = 0; i < 2u; i++)
        if ((uint8_t)(audition >> 8) == 1u + 2u * GROOVE_TRACKS + i)
            audition_type(&m->mst.ins[i], audition);
        else
            fxi_values(&m->mst.ins[i], P->fx.mins[i]);
    for (i = 0; i < MST_N; i++)
        fxm_set(&m->mst, i, (float)P->fx.mst[i]);
}

/* the send buses' values (their runner's core), the send punch-ins' (DUB THROW, WASH, ECHO OUT) on the DELAY's and
 * REVERB's while they sound */
static void send_values(core_t *c, const fxp_send_t *ps)
{
    mix_t *m = &c->mix;
    const project_t *P = c->prj;
    uint32_t i;
    for (i = 0; i < DLY_N; i++)
        fxd_set(&m->dly, i, (float)P->fx.dly[i]);
    for (i = 0; i < REV_N; i++)
        fxr_set(&m->rev, i, (float)P->fx.rev[i]);
    if (ps->wd > 0.0f) {
        float w = ps->wd;
        fxd_set(&m->dly, DLY_FDBK, (float)P->fx.dly[DLY_FDBK] + w * (ps->fdbk - (float)P->fx.dly[DLY_FDBK]));
        if (ps->lp >= 0.0f)
            fxd_set(&m->dly, DLY_LP, (float)P->fx.dly[DLY_LP] + w * (ps->lp - (float)P->fx.dly[DLY_LP]));
    }
    if (ps->dtime >= 0)
        fxd_set(&m->dly, DLY_TIME, (float)ps->dtime);
    if (ps->wr > 0.0f) {
        float w = ps->wr;
        fxr_set(&m->rev, REV_DECAY, (float)P->fx.rev[REV_DECAY] + w * (ps->decay - (float)P->fx.rev[REV_DECAY]));
        if (ps->damp >= 0.0f)
            fxr_set(&m->rev, REV_DAMP, (float)P->fx.rev[REV_DAMP] + w * (ps->damp - (float)P->fx.rev[REV_DAMP]));
    }
}

static uint32_t duck_mode(const fxi_t *f) { return (uint32_t)(int32_t)(f->p[DUCK_MODE] + 0.5f); }

/* a slot that must run this block: a type, awake (fx.h FXI_IDLE_FRAMES), or a DUCK whose key moves (a note of its
 * source this block, or its source track's audio: used, the same test as its key below). Out of line: inlined twice
 * in the faders' loop its early outs laid out as backward jumps there (a cost bound twice as high, nothing run) */
static __attribute__((noinline)) int slot_live(const fxi_t *f, uint32_t used)
{
    uint32_t src;
    if (f->type == FX_NONE)
        return 0;
    if (!fxi_asleep(f))
        return 1;
    if (f->type != FX_DUCK)
        return 0;
    if (f->nhit)
        return 1;
    src = fxi_duck_source(f);
    return duck_mode(f) == DUCK_FOLLOW && src >= 1u && src <= GROOVE_TRACKS && (used >> (src - 1u) & 1u);
}

static int duck_match(const fxi_t *f, uint32_t track, uint32_t lane)
{
    uint32_t src = fxi_duck_source(f);
    if (!src)
        return 0;
    return src == track + 1u ? duck_mode(f) == DUCK_TRIG
                             : lane >= GROOVE_TRACKS && src == 1u + GROOVE_TRACKS + (lane - GROOVE_TRACKS);
}                                     /* (a kit sound has no audio of its own: FOLLOW keys from its hits too) */

static void duck_hit(fxi_t *f, uint32_t track, uint32_t lane, uint32_t at)
{
    if (duck_match(f, track, lane))
        fxi_duck_hit(f, at);
}

uint32_t mix_duck_link(const core_t *c, uint32_t t)
{
    uint32_t s;
    for (s = 0; s < 2u; s++) {
        const fxi_t *f = &c->mix.ins[t][s];
        uint32_t src = fxi_duck_source(f);
        if (f->type == FX_DUCK && duck_mode(f) == DUCK_FOLLOW && src >= 1u && src <= GROOVE_TRACKS && src != t + 1u)
            return src - 1u;
    }
    return 0xFFu;
}

void mix_note(core_t *c, uint32_t track, uint32_t lane, uint32_t at, uint32_t note)
{
    mix_t *m = &c->mix;
    uint32_t t, k;
    if (lane < GROOVE_TRACKS && track < GROOVE_TRACKS) {   /* RING KEY: the track's notes (a kit lane's is its
                                                             * sound); the master's from any track */
        fxi_note(&m->ins[track][0], note);
        fxi_note(&m->ins[track][1], note);
        m->mk.note = (int16_t)(note & 127u);   /* (the master's: its tail's, on the tail's core) */
    }
    /* (0.2.13: the DUCK slots from the block's begin, where every slot is visited anyway; each note-on walked the
     * 24 slots for them before, most projects having one or none) */
    for (t = m->ducks, k = 0; t; t >>= 1, k++)
        if (t & 1u)
            duck_hit(&m->ins[k >> 1][k & 1u], track, lane, at);
    for (t = 0; t < 2u; t++)          /* (fxi_duck_hit's 4 at most) */
        if (m->mst.ins[t].type == FX_DUCK && duck_match(&m->mst.ins[t], track, lane) && m->mk.nhit[t] < 4u)
            m->mk.hit[t][m->mk.nhit[t]++] = (uint16_t)(at > 0xFFFFu ? 0xFFFFu : at);
}

static void pev_push(mix_t *m, uint32_t at, uint32_t id, uint32_t on, const uint8_t *v)
{
    uint32_t k;
    mix_pev_t *e;
    if (m->npev >= MIX_PEV)
        return;
    e = &m->pev[m->npev++];
    e->at = (uint16_t)at;
    e->id = (uint8_t)id;
    e->on = (uint8_t)on;
    for (k = 0; k < 4u; k++)
        e->v[k] = v ? v[k] : 0u;
}

void mix_step(core_t *c, uint32_t ring, uint32_t at)
{
    mix_t *m = &c->mix;
    const pattern_t *p = c->slot[c->seq.sring[ring & 7u].slot & 1u];   /* (the seq's step ring: 8) */
    uint32_t ml = pattern_master_len(p), id, k, ps = c->seq.sring[ring & 7u].pstep;
    const sfx_t *e = &p->sfx[pattern_sfx_step(ml, ps)];
    float spp = seq_spp(&c->seq);
    for (k = 1; k <= 4u; k++) {       /* a SCRATCH or BACKSPIN up to 4 steps on: the capture keeps a pre-roll */
        uint32_t nid = p->sfx[pattern_sfx_step(ml, ps + k)].id;
        if (nid == FXP_SCRATCH + 1u || nid == FXP_BACKSPIN + 1u)
            m->arm_req = (uint32_t)(int32_t)((float)(k + 1u) * spp);   /* (mix_end hands it on: the punch-ins may be
                                                                         * the second core's now, POWER's tail) */
    }
    if (!e->id || e->id > FXP_COUNT)
        return;
    id = e->id - 1u;
    if (m->key_on >> id & 1u)         /* held on its key right now: the hand plays it */
        return;
    pev_push(m, at, id, 1, e->v);
    m->lane_on |= 1u << id;
    m->lane_hits++;
    m->lane_left[id] = (int32_t)at + (int32_t)((float)e->len * spp * (1.0f / (float)SFX_LEN_UNIT) + 0.5f);
}

/* RAM code (groove.h GRV_RAM): the mix's per-frame loops, every block through them. The same arithmetic as the
 * fastmath helpers they replace (spelled out: RAM code calls nothing) */
#if MIX_INS_METER                     /* (one buffer's peak: the tests' insert meter is its only reader) */
GRV_RAM static float peak1_ram(const float *x, uint32_t n)
{
    float p = 0.0f;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float a = x[i] < 0.0f ? -x[i] : x[i];
        p = p > a ? p : a;
    }
    return p;
}
static float peak1(const float *x, uint32_t n) { return GRV_FAR(peak1_ram)(x, n); }
#endif
/* .. of a pair in one pass (a send bus, the master's output: 0.2.12, two passes each before) */
GRV_RAM static float peak2_ram(const float *x, const float *y, uint32_t n)
{
    float p = 0.0f;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float a = x[i] < 0.0f ? -x[i] : x[i], b = y[i] < 0.0f ? -y[i] : y[i];
        a = a > b ? a : b;
        p = p > a ? p : a;
    }
    return p;
}
static float peak2(const float *x, const float *y, uint32_t n) { return GRV_FAR(peak2_ram)(x, y, n); }

/* a track's fader: x (and yy: x again on a mono track) by the ramping gains into the master sum (keep: 0 for an
 * export's other stem), x and wr left holding the faded signal for the sends; returns its peak (from pk) */
GRV_RAM static float fader_ram(float *x, const float *yy, float *wr, float *l, float *r, uint32_t n, float a, float dgl,
                               float b, float dgr, float keep, float pk)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        float ol, orr, al, ar, m;
        a += dgl;
        b += dgr;
        ol = x[i] * a;
        orr = yy[i] * b;
        x[i] = ol;                    /* (kept for the sends below) */
        wr[i] = orr;
        l[i] += ol * keep;
        r[i] += orr * keep;
        al = ol < 0.0f ? -ol : ol;
        ar = orr < 0.0f ? -orr : orr;
        m = al > ar ? al : ar;
        pk = pk > m ? pk : m;
    }
    return pk;
}

/* fader_ram for a mono track with no sends this block (the usual one): x read once, the right side not kept (no send
 * reads it), no export mask: nine live values, so nothing spills to the stack a frame (the in-order core pays a
 * cycle or more an instruction, and fader_ram's twelve spill two). The same arithmetic, frame for frame */
GRV_RAM static float fader_mono_ram(float *x, float *l, float *r, uint32_t n, float a, float dgl, float b, float dgr,
                                    float pk)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        float o, q, ao, aq, m;
        a += dgl;
        b += dgr;
        o = x[i] * a;
        q = x[i] * b;
        x[i] = o;                     /* (the faded track: a later DUCK's key) */
        l[i] += o;
        r[i] += q;
        ao = o < 0.0f ? -o : o;
        aq = q < 0.0f ? -q : q;
        m = ao > aq ? ao : aq;
        pk = pk > m ? pk : m;
    }
    return pk;
}

/* the faded track into both send buses, each by its ramping level */
GRV_RAM static void sends_ram(const float *x, const float *wr, float *al, float *ar, float *bl, float *br, uint32_t n,
                              float ka, float dsa, float kb, float dsb)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        ka += dsa;
        kb += dsb;
        al[i] += x[i] * ka;
        ar[i] += wr[i] * ka;
        bl[i] += x[i] * kb;
        br[i] += wr[i] * kb;
    }
}

/* The faders at rest (0.2.9: 12 tracks' faders cost about 100 per mille of a block, the chip some 9-14 cycles a float
 * operation): a track whose gains hold over the block needs no ramp, no faded copy and (mono, no sends) one peak of
 * its input. The sums' bits are fader_ram's, fader_mono_ram's and sends_ram's (the same products, added in the same
 * order); the peak too, taken as the input's peak times the larger gain (both multiply by a gain >= 0, which keeps
 * the order).
 * fade_mono_k_ram: a mono track into l, r by a, b; returns its input's peak */
GRV_RAM static float fade_mono_k_ram(const float *x, float *l, float *r, uint32_t n, float a, float b)
{
    float p = 0.0f;
    uint32_t i;
    if (a == b) {                     /* (centred: one product for both sides) */
        for (i = 0; i < n; i++) {
            float v = x[i], o = v * a, m = v < 0.0f ? -v : v;
            l[i] += o;
            r[i] += o;
            p = p > m ? p : m;
        }
        return p;
    }
    for (i = 0; i < n; i++) {
        float v = x[i], m = v < 0.0f ? -v : v;
        l[i] += v * a;
        r[i] += v * b;
        p = p > m ? p : m;
    }
    return p;
}

/* .. a stereo track (x, y) into l, r by a, b; returns its output's peak (from pk) */
GRV_RAM static float fade_st_k_ram(const float *x, const float *y, float *l, float *r, uint32_t n, float a, float b,
                                   float pk)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        float ol = x[i] * a, orr = y[i] * b, al, ar, m;
        l[i] += ol;
        r[i] += orr;
        al = ol < 0.0f ? -ol : ol;
        ar = orr < 0.0f ? -orr : orr;
        m = al > ar ? al : ar;
        pk = pk > m ? pk : m;
    }
    return pk;
}

/* .. a track with sends (x, y: x again on a mono track) into l, r by a, b and its faded signal on into one send bus
 * (pl, pr by kp) or two (ql, qr by kq too; NULL: one): the fader and the sends in one pass, the faded signal never
 * stored. The same products in the same order as fader_ram then sends_ram: (x * a) * k. Returns the peak (from pk) */
GRV_RAM static float fade_send_k_ram(const float *x, const float *y, float *l, float *r, uint32_t n, float a, float b,
                                     float pk, float *pl, float *pr, float kp, float *ql, float *qr, float kq)
{
    uint32_t i;
    if (!ql) {
        for (i = 0; i < n; i++) {
            float ol = x[i] * a, orr = y[i] * b, al, ar, m;
            l[i] += ol;
            r[i] += orr;
            pl[i] += ol * kp;
            pr[i] += orr * kp;
            al = ol < 0.0f ? -ol : ol;
            ar = orr < 0.0f ? -orr : orr;
            m = al > ar ? al : ar;
            pk = pk > m ? pk : m;
        }
        return pk;
    }
    for (i = 0; i < n; i++) {
        float ol = x[i] * a, orr = y[i] * b, al, ar, m;
        l[i] += ol;
        r[i] += orr;
        pl[i] += ol * kp;
        pr[i] += orr * kp;
        ql[i] += ol * kq;
        qr[i] += orr * kq;
        al = ol < 0.0f ? -ol : ol;
        ar = orr < 0.0f ? -orr : orr;
        m = al > ar ? al : ar;
        pk = pk > m ? pk : m;
    }
    return pk;
}

/* a send's return into the master sum */
GRV_RAM static void sum2_ram(float *l, float *r, const float *bl, const float *br, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        l[i] += bl[i];
        r[i] += br[i];
    }
}

static void zero(float *x, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        x[i] = 0.0f;
}

/* the send punch-ins: x, y (the target) into a bus by a gain ramping g0 -> g1 */
static void throw_into(float *bl, float *br, const float *x, const float *y, uint32_t n, float g0, float g1)
{
    float d = (g1 - g0) / (float)n;
    uint32_t i;
    if (g0 <= 0.0f && g1 <= 0.0f)
        return;
    for (i = 0; i < n; i++) {
        g0 += d;
        bl[i] += x[i] * g0;
        br[i] += y[i] * g0;
    }
}
static void gain_ramp(float *x, float *y, uint32_t n, float g0, float g1)
{
    float d = (g1 - g0) / (float)n;
    uint32_t i;
    if (g0 >= 1.0f && g1 >= 1.0f)
        return;
    for (i = 0; i < n; i++) {
        g0 += d;
        x[i] *= g0;
        y[i] *= g0;
    }
}
static int sends_busy(const fxp_send_t *s)
{
    return s->thr[0] > 0.0f || s->thr0[0] > 0.0f || s->thr[1] > 0.0f || s->thr0[1] > 0.0f || s->dry < 1.0f
           || s->dry0 < 1.0f || s->bus < 1.0f || s->bus0 < 1.0f;
}

/* the punch-ins on x, y, split at the block's step-FX engages and releases (pev, *npev: taken) */
static void pin_run(mix_t *m, const mix_pev_t *pev, uint8_t *npev, float *x, float *y, uint32_t n, float spp,
                    uint32_t bar, float gpos)
{
    uint32_t pos = 0, k;
    fxp_bar(&m->pin, bar);            /* (the punch-ins' BAR times: with the tempo, the same block's) */
    for (k = 0; k < *npev; k++) {
        const mix_pev_t *e = &pev[k];
        uint32_t at = e->at < n ? e->at : n;
        if (at > pos) {
            fxp_clock(&m->pin, gpos < 0.0f ? -1.0f : gpos + (float)pos / spp);
            fxp_process(&m->pin, x + pos, y + pos, at - pos, spp);
            pos = at;
        }
        if (e->on)
            fxp_engage(&m->pin, e->id, e->v);
        else
            fxp_release(&m->pin, e->id);
    }
    *npev = 0;
    if (pos < n) {
        fxp_clock(&m->pin, gpos < 0.0f ? -1.0f : gpos + (float)pos / spp);
        fxp_process(&m->pin, x + pos, y + pos, n - pos, spp);
    }
}

/* the lane's releases due in this block (a stop releases them all), in time order with its engages */
static void pev_prepare(core_t *c, uint32_t n)
{
    mix_t *m = &c->mix;
    uint32_t id, i, k;
    for (id = 0; id < FXP_COUNT; id++) {
        uint32_t bit = 1u << id;
        if (!(m->lane_on & bit))
            continue;
        if (m->key_on & bit) {        /* the key took it over */
            m->lane_on &= ~bit;
            continue;
        }
        if (!c->seq.tp.playing || m->lane_left[id] < (int32_t)n) {
            pev_push(m, c->seq.tp.playing && m->lane_left[id] > 0 ? (uint32_t)m->lane_left[id] : 0u, id, 0, 0);
            m->lane_on &= ~bit;
        } else {
            m->lane_left[id] -= (int32_t)n;
        }
    }
    for (i = 1; i < m->npev; i++)     /* (a handful: insertion sort; a release before an engage at the same frame) */
        for (k = i; k > 0 && (m->pev[k].at < m->pev[k - 1u].at
                              || (m->pev[k].at == m->pev[k - 1u].at && !m->pev[k].on && m->pev[k - 1u].on));
             k--) {
            mix_pev_t e = m->pev[k];
            m->pev[k] = m->pev[k - 1u];
            m->pev[k - 1u] = e;
        }
}

/* a set of send buses ready to add into: zeroed at its first write of the block (b: the bus whose flag says so) */
static void set_ready(vpool_bus_t *b, float *const *ss, uint32_t n)
{
    if (b->sends)
        return;
    zero(ss[0], n);
    zero(ss[1], n);
    zero(ss[2], n);
    zero(ss[3], n);
    b->sends = 1;
}

/* the grid's place at this block's first frame (the seq ran: its next step is next frames past the block's end) */
static float grid_pos(const core_t *c, uint32_t n)
{
    float spp = seq_spp(&c->seq);
    return c->seq.tp.playing && spp > 0.0f ? (float)c->seq.gnext - (c->seq.next + (float)n) / spp : 0.0f;
}

void mix_tracks(core_t *c, uint32_t g, uint32_t n)
{
    mix_t *m = &c->mix;
    mix_bufs_t *B = m->buf;
    vpool_bus_t *bus = g ? &m->bus2 : &m->bus;
    const project_t *P = c->prj;
    float spp = seq_spp(&c->seq), gpos = grid_pos(c, n);
    uint32_t t, s, i, fm = 0, live = 0, wide = 0, t0 = PROF_T(), play = c->seq.tp.playing != 0;
    uint32_t bar = seq_bar(&c->seq);  /* (the playing pattern's: the synced rates named in bars) */
    if (!B)
        return;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        uint32_t bit = 1u << t, fm0 = fm;
        fxi_t *f0 = &m->ins[t][0], *f1 = &m->ins[t][1];
        int ins = f0->type != FX_NONE || f1->type != FX_NONE;
        float *x = B->trk[t], *y;
#if MIX_INS_METER
        float pre = 0.0f, post;
#endif
        uint32_t eng = P->trk[t].engine;
        const engine_post_t *pe;
        int pon = 0;
        if (c->vp.grp[t] != g)        /* (the other group's: its core's) */
            continue;
        m->trk_fx[t] = 0;
        pe = m->post_mem[t] ? engine_post(eng) : 0;
        if (pe) {                     /* the engine's post hook: from scratch when the track's engine came to it */
            if (m->post_eng[t] != eng) {
                pe->reset(m->post_mem[t]);
                m->post_eng[t] = (uint8_t)eng;
                m->post_live[t] = 0;
            }
            pon = (bus->used & bit) || m->post_live[t];
        }
        if (!(bus->used & bit)) {
            if (!pon && !(ins && (slot_live(f0, bus->used) || slot_live(f1, bus->used))))
                continue;             /* nothing sounds and nothing makes sound (no slot, or each asleep with no
                                       * key: as if empty): free (a silent track's slots asked only when it has one) */
            zero(x, n);
            if (bus->y[t])
                zero(bus->y[t], n);
            bus->used = (uint16_t)(bus->used | bit);
        }
        y = (bus->stereo & bit) ? bus->y[t] : 0;
        if (pon) {                    /* after the voices, before the inserts: the track is stereo from here */
            mctx_t px0;
            px0.c = c;
            px0.t = t;
            if (!y)
                y = B->rt[t];
            m->post_live[t] = (uint8_t)(pe->run(m->post_mem[t], x, y, n, tget, &px0) != 0);
            fm += pe->pm;
        }
#if MIX_INS_METER
        if (ins)
            pre = fm_maxf(peak1(x, n), y ? peak1(y, n) : 0.0f);
#endif
        for (s = 0; s < 2u; s++) {
            fxi_t *f = &m->ins[t][s];
            if (f->type == FX_NONE)
                continue;
            if (f->type == FX_PHASER || f->type == FX_GATE || f->type == FX_RING) {   /* their grid, swing, PITCH */
                const ptrack_t *pt = &core_pat(c)->trk[t];
                fxi_clock(f, gpos, spp, bar, play, pt->swing ? pt->swing : P->swing,
                          f->type == FX_RING ? (int32_t)fm_floorf(tval(c, t, PID_PITCH) + 0.5f) : 0);
            }
            if (f->type == FX_DUCK && duck_mode(f) == DUCK_FOLLOW) {   /* (its source: this group's, mix_duck_link) */
                uint32_t src = fxi_duck_source(f);
                if (src >= 1u && src <= GROOVE_TRACKS && (bus->used >> (src - 1u) & 1u))
                    fxi_duck_key(f, B->trk[src - 1u]);
            }
            if (!y && fxi_widens(f)) {   /* from here on the track is stereo */
                y = B->rt[t];
                for (i = 0; i < n; i++)
                    y[i] = x[i];
            }
            if (y)
                fxi_process(f, x, y, n);
            else
                fxi_process_mono(f, x, n);
            fm += fxi_cost_pm(f, y != 0);
        }
#if MIX_INS_METER
        if (ins && pre > 1e-4f) {     /* (a meter for the tests: what the inserts did to the level) */
            post = fm_maxf(peak1(x, n), y ? peak1(y, n) : 0.0f);
            m->ins_gmin[t] = fm_minf(m->ins_gmin[t], post / pre);
        }
#endif
        m->trk_fx[t] = (uint16_t)(fm - fm0 > 65535u ? 65535u : fm - fm0);
        live |= bit;
        if (y)
            wide |= bit;
    }
    m->live[g & 1u] = (uint16_t)live;
    m->wide[g & 1u] = (uint16_t)wide;
    m->fm_g[g & 1u] = fm;
    PROF_ADD(PF_TRACKS, t0);
}

/* the tracks a master FOLLOW DUCK keys from (a bit a track): the tail reads them faded */
static uint32_t mix_keyed(const mix_t *m)
{
    uint32_t i, keyed = 0;
    for (i = 0; i < 2u; i++) {
        const fxi_t *f = &m->mst.ins[i];
        if (f->type == FX_DUCK) {
            uint32_t src = fxi_duck_source(f);
            if (src >= 1u && src <= GROOVE_TRACKS)
                keyed |= 1u << (src - 1u);
        }
    }
    return keyed;
}

/* track t's fader: volume, pan (constant power; a stereo track's balance) into l, r, the sends after it into the
 * set ss (bus: whose flag says the set is written). x its buffer, y its right one (NULL: mono). On whichever core
 * runs it: it touches the track's own buffers, gains and meter, and the sum and set it is given */
static __attribute__((noinline)) void fade_run(core_t *c, uint32_t t, float *x, float *y, float *l, float *r,
                                               float *const *ss, vpool_bus_t *bus, uint32_t n, uint32_t keyed)
{
    mix_t *m = &c->mix;
    const project_t *P = c->prj;
    float *rt = m->buf->rt[t], vol, pan, px, gl, gr, sa, sb, dgl, dgr, dsa, dsb, *g = m->g[t], inv = 1.0f / (float)n;
    if (trk_plain(c, t)) {            /* (the project's own values: tval's, without its walk) */
        const int16_t *tp = P->trk[t].p;
        vol = (float)tp[PID_VOL] * (1.0f / 100.0f);
        pan = (float)tp[PID_PAN] * (1.0f / 50.0f);
        sa = (float)tp[PID_SEND_A] * (1.0f / 127.0f);
        sb = (float)tp[PID_SEND_B] * (1.0f / 127.0f);
    } else {
        vol = tval(c, t, PID_VOL) * (1.0f / 100.0f);
        pan = tval(c, t, PID_PAN) * (1.0f / 50.0f);
        sa = tval(c, t, PID_SEND_A) * (1.0f / 127.0f);
        sb = tval(c, t, PID_SEND_B) * (1.0f / 127.0f);
    }
    px = fm_clampf((pan + 1.0f) * 0.5f, 0.0f, 1.0f);
    gl = fm_sqrtf(1.0f - px) * vol;
    gr = fm_sqrtf(px) * vol;
    if (gl == g[0] && gr == g[1] && sa == g[2] && sb == g[3] && gl >= 0.0f && gr >= 0.0f
        && !((m->quiet | keyed) >> t & 1u)) {
        /* at rest (nearly every track, nearly every block): no ramp, nothing stored back (fade_mono_k_ram's note).
         * Not an export's muted stem, nor a master FOLLOW DUCK's key track (the tail reads it faded): those take
         * the ramping path below, which is the same sum */
        if (sa > 0.0f || sb > 0.0f) { /* (a bus at 0 gets nothing: left out) */
            const float *yy = y ? y : x;
            float *al = sa > 0.0f ? ss[0] : ss[2], *ar = sa > 0.0f ? ss[1] : ss[3];
            int two = sa > 0.0f && sb > 0.0f;
            set_ready(bus, ss, n);
            m->trk_peak[t] = GRV_FAR(fade_send_k_ram)(x, yy, l, r, n, gl, gr, m->trk_peak[t], al, ar,
                                                      sa > 0.0f ? sa : sb, two ? ss[2] : 0, two ? ss[3] : 0, sb);
        } else if (y) {
            m->trk_peak[t] = GRV_FAR(fade_st_k_ram)(x, y, l, r, n, gl, gr, m->trk_peak[t]);
        } else {
            float pk = GRV_FAR(fade_mono_k_ram)(x, l, r, n, gl, gr) * (gl > gr ? gl : gr);
            m->trk_peak[t] = pk > m->trk_peak[t] ? pk : m->trk_peak[t];
        }
        return;
    }
    dgl = (gl - g[0]) * inv;
    dgr = (gr - g[1]) * inv;
    dsa = (sa - g[2]) * inv;
    dsb = (sb - g[3]) * inv;
    {
        const float *yy = y ? y : x;
        float a = g[0], b = g[1], pk = m->trk_peak[t];
        int qt = (int)(m->quiet >> t & 1u);   /* (the export: another track's stem; 0 on the FM-1) */
        float keep = qt ? 0.0f : 1.0f;   /* (its chain ran, its DUCK keys, its state: only its sum stays out) */
        if (!y && !qt && !(sa > 0.0f || g[2] > 0.0f || sb > 0.0f || g[3] > 0.0f))
            pk = GRV_FAR(fader_mono_ram)(x, l, r, n, a, dgl, b, dgr, pk);
        else                          /* (the right side's faded signal into the track's own right buffer: the sends') */
            pk = GRV_FAR(fader_ram)(x, yy, rt, l, r, n, a, dgl, b, dgr, keep, pk);
        m->trk_peak[t] = pk;
        if (!qt && (sa > 0.0f || g[2] > 0.0f || sb > 0.0f || g[3] > 0.0f)) {
            set_ready(bus, ss, n);
            GRV_FAR(sends_ram)(x, rt, ss[0], ss[1], ss[2], ss[3], n, g[2], dsa, g[3], dsb);
        }
    }
    g[0] = gl;
    g[1] = gr;
    g[2] = sa;
    g[3] = sb;
}

/* the fader (fade_run) and the track's level for the mixer's meters (0.2.16, mix_t.trk_lvl): the fader's loops keep
 * the peak since the reset, so it runs on a peak of 0 and gives the block's own, which goes into the level and back
 * into the peak (the same maximum as before). Around the fader, not in it, and both out of line: the fader's code
 * and its callers' stay as the compiler had laid them out (tests/target_budget.txt counts their shape) */
static __attribute__((noinline)) void fade_track(core_t *c, uint32_t t, float *x, float *y, float *l, float *r,
                                                 float *const *ss, vpool_bus_t *bus, uint32_t n, uint32_t keyed)
{
    mix_t *m = &c->mix;
    float was = m->trk_peak[t], blk;
    m->trk_peak[t] = 0.0f;
    fade_run(c, t, x, y, l, r, ss, bus, n, keyed);
    blk = m->trk_peak[t];
    if (blk > m->trk_lvl[t])
        m->trk_lvl[t] = blk;
    if (was > blk)
        m->trk_peak[t] = was;
}

/* the punch-ins' target track (1..GROOVE_TRACKS; 0: the MASTER) */
static uint32_t pin_target(const core_t *c)
{
    return c->prj->fx.pin_target <= GROOVE_TRACKS ? c->prj->fx.pin_target : 0u;
}

void mix_fade(core_t *c, uint32_t g, float *l, float *r, uint32_t n)
{
    mix_t *m = &c->mix;
    mix_bufs_t *B = m->buf;
    vpool_bus_t *bus = g ? &m->bus2 : &m->bus;
    uint32_t t, fm = 0, tgt, keyed, live, wide;
    float *const *ss;
    if (!B || c->pmode != CORE_CPU_LOWLAT)   /* (POWER: the faders after the join, mix_sum) */
        return;
    g &= 1u;
    tgt = pin_target(c);
    keyed = mix_keyed(m);
    live = m->live[g];
    wide = m->wide[g];
    ss = m->snd.set[m->snd.iw[g]];
    if (g) {                          /* the second group's partial sum (the first core adds it after the join) */
        l = B->st.l;
        r = B->st.r;
    }
    for (t = 0; t < GROOVE_TRACKS; t++) {
        uint32_t bit = 1u << t;
        if (!(live & bit) || tgt == t + 1u)   /* (the punch-ins' target: after the join, with them: mix_sum) */
            continue;
        if (g && !m->dry1) {
            zero(l, n);
            zero(r, n);
            m->dry1 = 1;
        }
        fade_track(c, t, B->trk[t], (wide & bit) ? B->rt[t] : 0, l, r, ss, bus, n, keyed);
        fm += MIX_FADER_PM;
        m->trk_fx[t] = (uint16_t)(m->trk_fx[t] + MIX_FADER_PM);   /* (the split's weight of the track) */
    }
    m->fad_g[g] = fm;
}

/* The dry and the sum use the same 250 ms decay. Integrate both channels
 * before taking the ratio, so a wide tail keeps its balance. */
static float throw_meter(const float *x, const float *y, uint32_t n, float *energy)
{
    float peak = 0.0f, sum = 0.0f;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float l = x[i], r = y[i];
        peak = fm_maxf(peak, fm_maxf(fm_fabsf(l), fm_fabsf(r)));
        sum += l * l + r * r;
    }
    *energy += (sum - (float)n * *energy) * (4.0f / GROOVE_SR);
    return peak;
}

/* A track throw needs the same LEVEL and PAN ramps as the normal sends.
 * The keyed fader path keeps that stereo pair. The sum is still dry here:
 * measure it before backing just the target out of the sum and its sends. */
static __attribute__((noinline)) void track_throws(mix_t *m, float *l, float *r, float *const *ss, uint32_t n,
                                                    uint32_t t, float sa, float sb)
{
    const fxp_send_t *p = &m->ps;
    float *x = m->buf->trk[t], *y = m->buf->rt[t], inv = 1.0f / (float)n;
    float g = 1.0f - p->dry0, dg = (p->dry0 - p->dry) * inv;
    float da = (m->g[t][2] - sa) * inv, db = (m->g[t][3] - sb) * inv;
    uint32_t i;
    if (!m->no_master && (p->thr[0] > 0.0f || p->thr[1] > 0.0f)
        && (m->throw_peak > 0.0f || peak2(x, y, n) > 0.0f))
        m->throw_peak = fm_maxf(m->throw_peak, throw_meter(l, r, n, &m->throw_dry));
    set_ready(&m->bus, ss, n);
    throw_into(ss[0], ss[1], x, y, n, p->thr0[0], p->thr[0]);
    throw_into(ss[2], ss[3], x, y, n, p->thr0[1], p->thr[1]);
    for (i = 0; i < n; i++) {
        float a, b;
        g += dg;
        a = x[i] * g;
        b = y[i] * g;
        l[i] -= a;
        r[i] -= b;
        x[i] -= a;
        y[i] -= b;
        sa += da;
        sb += db;
        ss[0][i] -= a * sa;
        ss[1][i] -= b * sa;
        ss[2][i] -= a * sb;
        ss[3][i] -= b * sb;
    }
}

/* after both groups (the first core): the arm and the step FX handed on, the punch-ins on a track, and the faders
 * left to do here: all of them (POWER), or the punch-ins' target track's (LOW LAT: the others ran in the legs,
 * mix_fade), into l, r (the sum) and the first group's set of send buses; the tail's target and whether the
 * punch-ins sound into m->tl. Its own cost (each track faded here, the punch-ins on a track), per mille */
static uint32_t mix_sum(core_t *c, float *l, float *r, uint32_t n, int all)
{
    mix_t *m = &c->mix;
    mix_bufs_t *B = m->buf;
    vpool_bus_t *bus = &m->bus;
    float *const *ss = m->snd.set[m->snd.iw[0]];
    float spp = seq_spp(&c->seq), gpos = grid_pos(c, n);
    uint32_t t, i, fm = 0, tgt, pin_live, t0 = PROF_T(), play = c->seq.tp.playing != 0, live, wide;
    uint32_t keyed = mix_keyed(m), send_track = GROOVE_TRACKS;
    float sa = 0.0f, sb = 0.0f;
    if (m->arm_req) {                 /* the lane's pre-roll wish (mix_step): the punch-ins' now (no tail runs) */
        m->pin.arm_lane = m->arm_req;
        m->arm_req = 0;
    }
    pev_prepare(c, n);
    tgt = pin_target(c);
    if (tgt != m->pin_tgt) {          /* a new target: the punch-ins start over there */
        fxp_reset(&m->pin);
        m->pin_tgt = (uint8_t)tgt;
    }
    if (tgt)                          /* the send punch-ins' work on a track (the MASTER's: its tail's) */
        fxp_sends(&m->pin, n, spp, &m->ps);
    pin_live = fxp_sounding(&m->pin) || m->pin.req_on || m->pin.req_off || m->npev || m->pin.arm
               || m->pin.arm_lane;
    m->tl.tgt = (uint8_t)tgt;
    m->tl.pin_live = (uint8_t)(pin_live != 0u);
    live = (uint32_t)(m->live[0] | m->live[1]);
    wide = (uint32_t)(m->wide[0] | m->wide[1]);
    for (t = 0; t < GROOVE_TRACKS; t++) {
        uint32_t bit = 1u << t;
        int here = pin_live && tgt == t + 1u;
        float *x = B->trk[t], *y, *rt = B->rt[t];
        if (!all && tgt != t + 1u)    /* (LOW LAT: faded in its group's leg) */
            continue;
        if (!(live & bit)) {
            if (!here)
                continue;             /* (mix_tracks skipped it: free) */
            zero(x, n);               /* (the punch-ins' target, silent: they still sound on it) */
            bus->used = (uint16_t)(bus->used | bit);
        }
        y = (wide & bit) ? rt : 0;
        if (here) {                   /* the punch-ins on this track, after its inserts */
            if (!y) {
                y = rt;
                for (i = 0; i < n; i++)
                    y[i] = x[i];
            }
            pin_run(m, m->pev, &m->npev, x, y, n, spp, seq_bar(&c->seq),
                    play && spp > 0.0f && gpos >= 0.0f ? gpos : -1.0f);
            fm += fxp_cost_pm(&m->pin);
            if (sends_busy(&m->ps) && !(m->quiet & bit)) {
                keyed |= bit;         /* keep this track's faded stereo pair */
                send_track = t;
                sa = m->g[t][2];
                sb = m->g[t][3];
            }
        }
        fade_track(c, t, x, y, l, r, ss, bus, n, keyed);
        fm += MIX_FADER_PM;           /* (the fader's own cost: the first core's serial part, mix_end) */
    }
    if (!all && m->dry1)              /* the second group's faded tracks (mix_fade) */
        GRV_FAR(sum2_ram)(l, r, B->st.l, B->st.r, n);
    if (send_track < GROOVE_TRACKS)
        track_throws(m, l, r, ss, n, send_track, sa, sb);
    m->pin.arm_lane = m->pin.arm_lane > n ? m->pin.arm_lane - n : 0u;
    PROF_ADD(PF_TRACKS, t0);
    return fm;
}

/* the block's tail inputs into m->tl: its timing, the step FX and the master keys it carries, its buffers (its send
 * buses: the first group's set); stash (POWER): copied into the stash, whose output (the last block's) goes into l,
 * r in place of the sum. The first core, with no tail running (the job back, or none) */
static void tail_take(core_t *c, float *l, float *r, uint32_t n, int stash)
{
    float *const *ss = c->mix.snd.set[c->mix.snd.iw[0]];
    mix_t *m = &c->mix;
    mix_bufs_t *B = m->buf;
    mix_tail_t *s = &m->tl;
    uint32_t k, i;
    s->n = (uint16_t)n;
    s->spp = seq_spp(&c->seq);
    s->bar = (uint8_t)seq_bar(&c->seq);
    s->gpos = grid_pos(c, n);
    s->play = (uint8_t)(c->seq.tp.playing != 0);
    s->swing = c->prj->swing;
    s->ps = m->ps;                    /* (a track the target: the work done there; the MASTER: the tail's own) */
    s->npev = 0;
    if (!s->tgt) {                    /* the MASTER's step-FX engages: the tail's */
        for (k = 0; k < m->npev; k++)
            s->pev[k] = m->pev[k];
        s->npev = m->npev;
    }
    m->npev = 0;
    s->mk = m->mk;
    m->mk.note = -1;
    m->mk.nhit[0] = m->mk.nhit[1] = 0;
    for (k = 0; k < 2u; k++) {        /* a master FOLLOW DUCK's key: its source track, faded (the next block's
                                       * render writes the track buffers while a stashed tail runs: a copy) */
        const fxi_t *f = &m->mst.ins[k];
        uint32_t src = fxi_duck_source(f);
        s->key[k] = 0;
        if (f->type == FX_DUCK && duck_mode(f) == DUCK_FOLLOW && src >= 1u && src <= GROOVE_TRACKS
            && (m->bus.used >> (src - 1u) & 1u)) {
            const float *x = B->trk[src - 1u];
            if (stash) {
                for (i = 0; i < n; i++)
                    B->st.key[k][i] = x[i];
                x = B->st.key[k];
            }
            s->key[k] = x;
        }
    }
    s->sends = (uint8_t)(m->bus.sends != 0);
    if (!stash) {
        s->l = l, s->r = r;
        s->sa[0] = ss[0], s->sa[1] = ss[1], s->sb[0] = ss[2], s->sb[1] = ss[3];
        return;
    }
    s->l = B->st.l, s->r = B->st.r;
    s->sa[0] = B->st.sa[0], s->sa[1] = B->st.sa[1], s->sb[0] = B->st.sb[0], s->sb[1] = B->st.sb[1];
    if (s->sends)                     /* (the voices of the next block write the live buses: a copy) */
        for (k = 0; k < 2u; k++)
            for (i = 0; i < n; i++) {
                B->st.sa[k][i] = ss[k][i];
                B->st.sb[k][i] = ss[2u + k][i];
            }
    for (i = 0; i < n; i++) {         /* this block's sum in, the last block's output out */
        float a = B->st.l[i], b = B->st.r[i];
        B->st.l[i] = l[i];
        B->st.r[i] = r[i];
        l[i] = a;
        r[i] = b;
    }
}

static void tail_ready(mix_tail_t *s)   /* the tail's buses ready to add into (zeroed: nothing was sent) */
{
    if (s->sends)
        return;
    zero(s->sa[0], s->n);
    zero(s->sa[1], s->n);
    zero(s->sb[0], s->n);
    zero(s->sb[1], s->n);
    s->sends = 1;
}

/* Send punch-ins add a delayed copy outside the ordinary insert guard.
 * Keep the dry peak since engage (a repeat belongs to an earlier beat).
 * A linked gain sees one chunk ahead within the block, attacks before
 * the peak, and recovers over ~100 ms. After release leave the tails alone. */
static int throw_active(const mix_tail_t *s)
{
    return s->ps.thr[0] > 0.0f || s->ps.thr[1] > 0.0f;
}

static __attribute__((noinline)) void throw_guard(mix_t *m, mix_tail_t *s)
{
    float g = m->throw_gain, peak = 0.95f * m->throw_peak;   /* leave 0.45 dB for the master filters */
    float out, ref, target = 1.0f;
    uint32_t i, n = s->n;
    if (!throw_active(s) || peak <= 0.0f) {
        m->throw_peak = m->throw_dry = m->throw_sum = 0.0f;
        if (g < 1.0f)
            gain_ramp(s->l, s->r, n, g, 1.0f);
        m->throw_gain = 1.0f;
        return;
    }
    out = throw_meter(s->l, s->r, n, &m->throw_sum);
    /* Reserve up to 0.9 dB as the returns build between hits. A repeating
     * note can reinforce its delay even more than a diffuse reverb. */
    ref = m->throw_dry * (1.0f - 0.18f * fm_maxf(s->ps.thr[0], s->ps.thr[1]));
    if (m->throw_sum > ref && m->throw_sum > 1e-18f)
        target = fm_sqrtf(ref / m->throw_sum);
    if (target > g)
        target = g + (target - g) * ((float)n * (10.0f / GROOVE_SR));
    if (out <= peak) {
        gain_ramp(s->l, s->r, n, g, target);
        m->throw_gain = target;
        return;
    }
    /* Each chunk's gain ceiling bounds both its ends. Its start is also
     * the preceding chunk's end, so the attack anticipates the peak. */
    {
        float step = (target - g) / (float)n;
        float pk = peak2(s->l, s->r, n < 16u ? n : 16u);
        float limit = pk > peak ? peak / pk : 1.0f;
        g = fm_minf(g, limit);
        for (i = 0; i < n; i += 16u) {
            uint32_t count = n - i < 16u ? n - i : 16u, left = n - i - count;
            /* A peak may already have pulled g below the energy target. */
            float next = fm_minf(limit, fm_maxf(fm_minf(g, target), g + step * (float)count));
            if (left) {
                pk = peak2(s->l + i + count, s->r + i + count, left < 16u ? left : 16u);
                limit = pk > peak ? peak / pk : 1.0f;
                next = fm_minf(next, limit);
            }
            gain_ramp(s->l + i, s->r + i, count, g, next);
            g = next;
        }
    }
    m->throw_gain = g;
}

/* the master on a tail's sum, in place: its values and keys, the punch-ins (target MASTER), its slots, EQ, glue
 * COMP, LIMITER and meter. Its core owns the master FX meanwhile (and the punch-ins when the MASTER is their target).
 * Its cost, per mille. st: the stage profile's punch-ins and master words (core.h CP_PINS, CP_MASTER; NULL: timed
 * whole outside) */
static uint32_t tail_master(core_t *c, mix_tail_t *s, uint32_t *st)
{
    mix_t *m = &c->mix;
    uint32_t n = s->n, k, j, fm = 0, t0 = PROF_T(), c0 = st ? CORE_T(c) : 0u, c1;
    float *l = s->l, *r = s->r;
    master_values(c);
    if (s->mk.note >= 0) {            /* the master's RING KEY and DUCK TRIG keys from the block's notes */
        fxi_note(&m->mst.ins[0], (uint32_t)s->mk.note);
        fxi_note(&m->mst.ins[1], (uint32_t)s->mk.note);
    }
    for (k = 0; k < 2u; k++) {
        if (m->mst.ins[k].type == FX_DUCK)
            for (j = 0; j < s->mk.nhit[k]; j++)
                fxi_duck_hit(&m->mst.ins[k], s->mk.hit[k][j]);
        s->mk.nhit[k] = 0;
    }
    s->mk.note = -1;
    if (!m->no_master) {              /* (the export's stems: the sum before the master chain; never on the FM-1) */
        if (m->throw_peak > 0.0f || m->throw_gain < 1.0f)
            throw_guard(m, s);
        if (!s->tgt && s->pin_live) {
            pin_run(m, s->pev, &s->npev, l, r, n, s->spp, s->bar,
                    s->play && s->spp > 0.0f && s->gpos >= 0.0f ? s->gpos : -1.0f);
            fm += fxp_cost_pm(&m->pin);
            c1 = st ? CORE_T(c) : 0u;
            if (st)
                st[0] += c1 - c0;
            c0 = c1;
        }
        for (k = 0; k < 2u; k++) {
            fxi_t *f = &m->mst.ins[k];
            fxi_clock(f, s->gpos, s->spp, s->bar, s->play, s->swing, 0);
            if (s->key[k] && f->type == FX_DUCK && duck_mode(f) == DUCK_FOLLOW)
                fxi_duck_key(f, s->key[k]);
        }
        fxm_process(&m->mst, l, r, n);
        fm += fxm_cost_pm(&m->mst);
        if (m->mst.ran)               /* (skipped at rest: the sum was silent, and so is its output) */
            m->out_peak = fm_maxf(m->out_peak, peak2(l, r, n));
        PROF_ADD(PF_MASTER, t0);
        if (st)
            st[1] += CORE_T(c) - c0;
    }
    s->npev = 0;
    return fm;
}

/* the send punch-ins on the MASTER (DUB THROW, WASH, ECHO OUT), on the tail's dry sum so far and its send buses */
static void tail_throws(mix_t *m, mix_tail_t *s)
{
    uint32_t n = s->n;
    if (s->tgt || m->no_master || !sends_busy(&s->ps))
        return;
    if (throw_active(s))
        m->throw_peak = fm_maxf(m->throw_peak, throw_meter(s->l, s->r, n, &m->throw_dry));
    tail_ready(s);
    gain_ramp(s->sa[0], s->sa[1], n, s->ps.bus0, s->ps.bus);   /* (ECHO OUT: the tracks' sends cut too) */
    gain_ramp(s->sb[0], s->sb[1], n, s->ps.bus0, s->ps.bus);
    throw_into(s->sa[0], s->sa[1], s->l, s->r, n, s->ps.thr0[0], s->ps.thr[0]);
    throw_into(s->sb[0], s->sb[1], s->l, s->r, n, s->ps.thr0[1], s->ps.thr[1]);
    gain_ramp(s->l, s->r, n, s->ps.dry0, s->ps.dry);
}

/* a send bus through its FX, in place (k 0 the DELAY, 1 the REVERB; lag: the frames late its block reaches it,
 * fx.h): its input's peak into the meter (written 0: nothing was sent, no pass), the FX, the bus's sleep (asleep
 * after MIX_SEND_IDLE blocks of input and return under SILENT; the return's peak is looked at only when the input
 * was silent: 0.2.12, four peak passes a bus a block before). Its cost, per mille */
static uint32_t send_run(mix_t *m, uint32_t k, float *bl, float *br, uint32_t n, float spp, uint32_t bar,
                         uint32_t lag, int written)
{
    float in = written ? peak2(bl, br, n) : 0.0f;
    uint32_t fm;
    m->send_in[k] = fm_maxf(m->send_in[k], in);
    if (k) {
        fxr_process(&m->rev, bl, br, n, lag);
        fm = fxr_cost_pm(&m->rev);
    } else {
        fxd_bar(&m->dly, bar);        /* (with its tempo: the same block's) */
        fxd_process(&m->dly, bl, br, n, spp, lag);
        fm = fxd_cost_pm(&m->dly);
    }
    if (in >= SILENT || peak2(bl, br, n) >= SILENT)
        m->idle[k] = 0;
    else if (m->idle[k] < MIX_SEND_IDLE)
        m->idle[k]++;
    return fm;
}

/* POWER's tail (core/mix.h) on s's buffers, in place: the send punch-ins on the MASTER, the send buses in their own
 * block (no lag) into the sum, then the master. Its core owns the send and master FX meanwhile. Its cost, per mille
 * (kept: the split's next weight). st: the stage profile's sends, punch-ins and master words to add its ticks to
 * (core.h CP_SENDS..; NULL: timed whole outside) */
static uint32_t tail_run(core_t *c, mix_tail_t *s, uint32_t *st)
{
    mix_t *m = &c->mix;
    uint32_t n = s->n, k, fm = 0, t0 = PROF_T(), c0 = st ? CORE_T(c) : 0u;
    float *l = s->l, *r = s->r;
    if (!s->tgt)                      /* the MASTER's send punch-ins: their work from where its last tail left them */
        fxp_sends(&m->pin, n, s->spp, &s->ps);
    send_values(c, &s->ps);
    tail_throws(m, s);
    /* the send buses: 100 % wet, the returns into the master sum */
    for (k = 0; k < 2u; k++) {
        float *bl = k ? s->sb[0] : s->sa[0], *br = k ? s->sb[1] : s->sa[1];
        int written = s->sends != 0u;
        if (!s->sends && m->idle[k] >= MIX_SEND_IDLE)
            continue;
        tail_ready(s);
        fm += send_run(m, k, bl, br, n, s->spp, s->bar, 0, written);
        GRV_FAR(sum2_ram)(l, r, bl, br, n);
    }
    PROF_ADD(PF_SENDS, t0);
    if (st)
        st[0] += CORE_T(c) - c0;
    fm += tail_master(c, s, st ? st + 1 : 0);
    m->tail_pm = (uint16_t)(fm > 65535u ? 65535u : fm);
    return fm;
}

void mix_sends_job(core_t *c, int job)
{
    mix_t *m = &c->mix;
    mix_snd_t *q = &m->snd;
    uint32_t n = c->blk_n, k, i, fm = 0, t0 = PROF_T();
    float *const *ss;
    if (!m->buf || !q->pend || q->ran)
        return;
    ss = q->set[q->is];
    q->job = (uint8_t)(job != 0);
    send_values(c, &q->ps);
    for (k = 0; k < 2u; k++) {
        float *bl = ss[2u * k], *br = ss[2u * k + 1u];
        if (!q->sends && m->idle[k] >= MIX_SEND_IDLE)
            continue;                 /* asleep, and nothing sent */
        if (!q->sends) {              /* nothing was sent into the stashed block: silence in (both buses, once) */
            for (i = 0; i < 4u; i++)
                zero(ss[i], n);
            q->sends = 2;
        } else if (q->sends == 1u && q->n < n) {   /* (a shorter block before this one: the rest silence) */
            zero(bl + q->n, n - q->n);
            zero(br + q->n, n - q->n);
        }
        fm += send_run(m, k, bl, br, n, q->spp, q->bar, GROOVE_BLOCK, q->sends == 1u);
        q->wet = (uint8_t)(q->wet | 1u << k);
    }
    q->pm = (uint16_t)(fm > 65535u ? 65535u : fm);
    q->ran = 1;
    PROF_ADD(PF_SENDS, t0);
}

void mix_tail_job(core_t *c)
{
    mix_t *m = &c->mix;
    uint32_t fm;
    if (!m->buf || m->tl.state != MIX_ST_PEND)
        return;
    fm = tail_run(c, &m->tl, 0);
    m->tail_c2 = (uint16_t)(fm > 65535u ? 65535u : fm);
    m->tl.state = MIX_ST_READY;
}

void mix_end(core_t *c, float *l, float *r, uint32_t n)
{
    mix_t *m = &c->mix;
    mix_bufs_t *B = m->buf;
    mix_tail_t *s = &m->tl;
    mix_snd_t *q = &m->snd;
    int measured_hot, low = c->pmode == CORE_CPU_LOWLAT, pipe = !low && n == GROOVE_BLOCK;
    uint32_t fm, t1 = 0, t2, i, total, t0, k, snd1 = 0, snd2 = 0;
    if (!B)
        return;
    t2 = m->tail_c2;
    if (s->state == MIX_ST_PEND) {    /* the last block's tail, which no job ran (one core this block, or it dropped
                                       * the job): here, first (before this block's faders move the punch-ins). The
                                       * split's estimate keeps it the second core's, as it does its group's voices
                                       * redone here (a refusal or a drop is a block's, then one core for good) */
        uint32_t tt = CORE_T(c), x = tail_run(c, s, 0);
        c->prof.blk[CP_TAIL1] += CORE_T(c) - tt;
        if (c->split)
            t2 += x;
        else
            t1 += x;
        s->state = MIX_ST_READY;
    }
    t0 = CORE_T(c);
    fm = mix_sum(c, l, r, n, !low);
    c->prof.blk[CP_FADERS] += CORE_T(c) - t0;
    t0 = CORE_T(c);
    if (q->pend && !q->ran)           /* the stashed block's send FX, which no job ran (one core, a job refused or
                                       * dropped; the first POWER block after LOW LAT): here */
        mix_sends_job(c, 0);
    if (q->ran) {                     /* (the split's estimate keeps them the second core's, as it does its group's
                                       * voices redone here: a refusal or a drop is a block's) */
        if (c->split)
            snd2 = q->pm;
        else
            snd1 = q->pm;
    }
    if (low) {                        /* LOW LAT (0.2.12, mix.h): the groups' send sets into one, the master's send
                                       * punch-ins on this block's sum and set, the last block's returns in, the
                                       * master; then this block's set is the stash the FX run on next block */
        uint32_t was = s->state;
        if (c->split && m->bus2.sends) {   /* the second group sent: its set is the block's, or joins the first's */
            if (!m->bus.sends) {
                uint8_t w = q->iw[0];
                q->iw[0] = q->iw[1];
                q->iw[1] = w;
                m->bus.sends = 1;
            } else {
                float *const *a = q->set[q->iw[0]], *const *b = q->set[q->iw[1]];
                GRV_FAR(sum2_ram)(a[0], a[1], b[0], b[1], n);
                GRV_FAR(sum2_ram)(a[2], a[3], b[2], b[3], n);
            }
        }
        tail_take(c, l, r, n, 0);
        if (!s->tgt)                  /* the MASTER's send punch-ins: their work, then on the dry sum */
            fxp_sends(&m->pin, n, s->spp, &s->ps);
        tail_throws(m, s);
        for (k = 0; k < 2u; k++)      /* the returns of the block before (100 % wet) into the sum */
            if (q->pend && (q->wet >> k & 1u))
                GRV_FAR(sum2_ram)(l, r, q->set[q->is][2u * k], q->set[q->is][2u * k + 1u], n);
        c->prof.blk[CP_SENDS] += CORE_T(c) - t0;
        i = tail_master(c, s, &c->prof.blk[CP_PINS]);
        t1 += i;
        m->tail_pm = (uint16_t)(i + snd1 + snd2 > 65535u ? 65535u : i + snd1 + snd2);
        s->state = MIX_ST_EMPTY;
        if (was == MIX_ST_READY) {    /* out of POWER: the last block's output crossfaded into this one's */
            float kf = 1.0f / (float)n;
            for (i = 0; i < n; i++) {
                float w = (float)(i + 1u) * kf;
                l[i] = B->st.l[i] + w * (l[i] - B->st.l[i]);
                r[i] = B->st.r[i] + w * (r[i] - B->st.r[i]);
            }
        }
        {   /* this block's set to the stash, the stash's (its returns are in) to the first group */
            uint8_t w = q->iw[0];
            q->iw[0] = q->is;
            q->is = w;
            q->pend = 1;
            q->sends = (uint8_t)(s->sends != 0u);
            q->n = (uint16_t)n;
            q->spp = s->spp;
            q->bar = s->bar;
            q->ps = s->ps;
        }
    } else {
        if (q->pend) {                /* a block LOW LAT left stashed: its returns into this block's sum, as it
                                       * would have had them; POWER's own sends follow in their blocks */
            for (k = 0; k < 2u; k++)
                if (q->wet >> k & 1u)
                    GRV_FAR(sum2_ram)(l, r, q->set[q->is][2u * k], q->set[q->is][2u * k + 1u], n);
            q->pend = 0;
            c->prof.blk[CP_SENDS] += CORE_T(c) - t0;
        }
        if (pipe && s->state == MIX_ST_READY) {   /* POWER: this block's tail is the next job's; out: the last one's */
            tail_take(c, l, r, n, 1);
            s->state = MIX_ST_PEND;
        } else {
            tail_take(c, l, r, n, 0); /* this block's tail now, here */
            t1 += tail_run(c, s, &c->prof.blk[CP_SENDS]);
            s->state = MIX_ST_EMPTY;
            if (pipe) {               /* into POWER (LOW LAT a block ago, or a fresh start): this block's output
                                       * plays twice, fading out now and in next block (no step, a block's dip) */
                for (i = 0; i < n; i++) {
                    float w = (float)(i + 1u) * (1.0f / (float)GROOVE_BLOCK);
                    B->st.l[i] = l[i] * w;
                    B->st.r[i] = r[i] * w;
                    l[i] -= B->st.l[i];
                    r[i] -= B->st.r[i];
                }
                s->state = MIX_ST_READY;
            }
        }
    }
    i = CORE_T(c);
    if (!m->no_master)
        click_run(m, l, r, n);        /* the metronome: on the output, after the master chain and its meter */
    c->prof.blk[CP_CLICK] += CORE_T(c) - i;
    t0 = PROF_T();
    /* the CPU estimate and its governor: over one core, the oldest released voices fade out fast, one a block;
     * with none left to shed, the meter flashes (docs/DESIGN.md § CPU budget) */
    m->fx1_pm = (uint16_t)(fm > 65535u ? 65535u : fm);   /* (the first core's own before the tail: the faders') */
    /* + the tails run (either core) + each group's tracks (mix_tracks) and faders (mix_fade) + the send FX run */
    fm += t1 + t2 + m->fm_g[0] + m->fm_g[1] + m->fad_g[0] + m->fad_g[1] + snd1 + snd2;
    total = vpool_cpu_pm(&c->vp) + fm + MIX_BASE_PM;
    m->fx_pm = (uint16_t)(fm > 65535u ? 65535u : fm);
    m->total_pm = (uint16_t)(total > 65535u ? 65535u : total);
    if (m->overload) {
        m->overload = 0;
        m->over_hold = MIX_OVER_BLOCKS;
    }
    /* The UI needs time to show even a single spike. Once the render has
     * recovered, spare new releases while the meter is still flashing. */
    measured_hot = m->over_hold > MIX_OVER_BLOCKS - MIX_SHED_BLOCKS;
    if (c->split) {                   /* two cores: each one's share (each its group's voices and tracks; the first the
                                       * faders, and the tail where it ran: LOW LAT here, POWER the job's) */
        /* (0.2.12, LOW LAT: each leg its group's faders too; the job the send FX it ran; the serial part the faders
         * left to it, the master, and the send FX when no job ran them) */
        uint32_t pre = c->vp.g[0].pm + m->fm_g[0] + m->fad_g[0] + MIX_BASE_PM, ser = m->fx1_pm + t1 + snd1;
        uint32_t p0 = pre + ser, p1 = c->vp.g[1].pm + m->fm_g[1] + m->fad_g[1] + t2 + snd2;
        /* the governor's test (0.2.9): what must fit a block is the longer of the two legs that run side by side
         * (this core's part up to its wait; the machine's fixed work before the hand-over, then the job) plus what
         * this core runs alone after the join; each at its measured ratio (core/govern.h). A leg whose path is over
         * the budget sheds its group's oldest released voice; when the serial part alone is the trouble, both do.
         * Until 0.2.8 each core's whole estimate was held to the budget on its own: the job's leg never counted the
         * tail that follows it, so core 2 at 640 with 355 of tail behind it read fine */
        uint32_t q0 = gov_scale(&c->gov, GOV_C1, pre);
        uint32_t q1 = gov_scale(&c->gov, GOV_C1, MIX_BASE_PM) + gov_scale(&c->gov, GOV_C2, p1);
        uint32_t qs = gov_scale(&c->gov, GOV_SER, ser) + (c->non_avg >> 4);   /* (0.2.13: and the note-ons' own cost a
                                                                              * block, averaged: core.h non_avg) */
        int hot0 = q0 + qs > MIX_CORE_PM, hot1 = q1 + qs > MIX_CORE_PM, s0 = 0, s1 = 0;
        if (measured_hot) {           /* measured over: shed on the longer leg */
            if (q1 > q0)
                hot1 = 1;
            else
                hot0 = 1;
        }
        if (m->noshed)                /* (the bench's song rows: the project as written, nothing shed) */
            hot0 = hot1 = 0;
        if (hot0)
            s0 = vpool_shed_grp(&c->vp, 0);
        if (hot1)
            s1 = vpool_shed_grp(&c->vp, 1);
        if (hot0 != hot1 && !s0 && !s1) {   /* the long leg had none to shed: the other's (the next block's split
                                             * deals what is left between the legs again) */
            if (hot0)
                s0 = vpool_shed_grp(&c->vp, 1);
            else
                s1 = vpool_shed_grp(&c->vp, 0);
        }
        m->over = (uint8_t)((hot0 && !s0) || (hot1 && !s1));
        m->pre_pm = (uint16_t)(pre > 65535u ? 65535u : pre);
        m->ser_pm = (uint16_t)(ser > 65535u ? 65535u : ser);
        m->core_pm[0] = (uint16_t)(p0 > 65535u ? 65535u : p0);
        m->core_pm[1] = (uint16_t)(p1 > 65535u ? 65535u : p1);
        q0 = (q0 > q1 ? q0 : q1) + qs;
        m->path_pm = (uint16_t)(q0 > 65535u ? 65535u : q0);
        m->cores = 2;
    } else {
        uint32_t q = gov_scale(&c->gov, GOV_C1, total) + (c->non_avg >> 4);
        if ((q > MIX_CORE_PM || measured_hot) && !m->noshed)
            m->over = (uint8_t)!vpool_shed(&c->vp);
        else
            m->over = 0;
        m->pre_pm = m->total_pm;
        m->ser_pm = 0;
        m->core_pm[0] = m->total_pm;
        m->core_pm[1] = 0;
        m->path_pm = (uint16_t)(q > 65535u ? 65535u : q);
        m->cores = 1;
    }
    if (m->over_hold)
        m->over_hold--;
    if (m->warn)
        m->warn--;
    PROF_ADD(PF_TAIL, t0);
}
