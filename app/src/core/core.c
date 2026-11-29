/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "core.h"
#include "fastmath.h"

/* ------------------------------------------------------------ parameters --- */
static const param_def_t MIX_PARAMS[] = {
    {"VOL", 0, 127, 100, PF_INT, PC_LIN, 7, 0, 0, 0.0f, 0.0f},
    {"PAN", -50, 50, 0, PF_PAN, PC_LIN, 10, 0, 0, 0.0f, 0.0f},
    {"SEND A", 0, 127, 0, PF_INT, PC_LIN, 91, 0, 0, 0.0f, 0.0f},
    {"SEND B", 0, 127, 0, PF_INT, PC_LIN, 93, 0, 0, 0.0f, 0.0f},
};
static const param_def_t KIT_PARAMS[] = {
    {"MODEL", 0, DRUM_COUNT - 1, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK, DRUM_NAMES, 0.0f, 0.0f},
    {"LEVEL", 0, 127, 100, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"PAN", -50, 50, 0, PF_PAN, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"SEND A", 0, 127, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"SEND B", 0, 127, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
};

void core_register_params(void)
{
    params_reset();
    engine_register_params();
    params_register(PG_MIX, 0, MIX_PARAMS, sizeof MIX_PARAMS / sizeof MIX_PARAMS[0]);
    params_register(PG_KIT, 0, KIT_PARAMS, sizeof KIT_PARAMS / sizeof KIT_PARAMS[0]);
}

static uint32_t L(core_t *c) { return c->hk.lock ? c->hk.lock() : 0u; }
static void U(core_t *c, uint32_t f)
{
    if (c->hk.unlock)
        c->hk.unlock(f);
}

pattern_t *core_pat(core_t *c) { return c->slot[c->seq.cur & 1u]; }

static int unpack_into(core_t *c, pattern_t *p, uint32_t idx)
{
    uint32_t len, f;
    const uint8_t *b = project_bank_get(c->prj, idx, &len);
    int r;
    f = L(c);
    r = pattern_unpack(p, b, len);
    U(c, f);
    return r;
}

void core_init(core_t *c, project_t *prj, pattern_t *a, pattern_t *b, uint8_t *undo, uint8_t *clip,
               const core_hooks_t *hk)
{
    uint8_t *p = (uint8_t *)c;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *c; i++)
        p[i] = 0;
    c->prj = prj;
    c->slot[0] = a;
    c->slot[1] = b;
    c->undo = undo;
    c->clip = clip;
    if (hk)
        c->hk = *hk;
    seq_init(&c->seq, prj, a, b);
    pattern_clear(b);
    c->pat_cur = prj->pattern < GROOVE_PATTERNS ? prj->pattern : 0u;
    c->pat_queued = CORE_NONE;
    c->rec_lane = CORE_NONE;
    if (unpack_into(c, a, c->pat_cur))
        pattern_clear(a);
}

void core_demo(core_t *c)
{
    /* a boom-bap starter on the kit (track 1): kick, snare on 2 and 4, closed hats on the 8ths */
    static const uint8_t KICK[] = {0, 7, 10}, SNARE[] = {4, 12};
    uint32_t lane0 = project_lane0(c->prj, 0), i;
    if (!project_is_kit(c->prj, 0))
        return;
    for (i = 0; i < sizeof KICK; i++)
        core_step_toggle(c, 0, lane0 + 0, KICK[i], 110);
    for (i = 0; i < sizeof SNARE; i++)
        core_step_toggle(c, 0, lane0 + 1, SNARE[i], 105);
    for (i = 0; i < 16u; i += 2u)
        core_step_toggle(c, 0, lane0 + 3, i, i % 4u ? 70 : 95);
    core_commit(c);
}

/* ---------------------------------------------------------------- render --- */
static int32_t pget(const void *ctx, uint32_t pid)
{
    const core_pctx_t *x = (const core_pctx_t *)ctx;
    return seq_value(&x->c->seq, x->track, x->lane, pid);
}

static void midi3(core_t *c, uint32_t st, uint32_t d1, uint32_t d2)
{
    if (c->hk.midi)
        c->hk.midi((st >> 4) | st << 8 | (d1 & 127u) << 16 | (d2 & 127u) << 24);
}

static void midi_rt(core_t *c, uint32_t b)
{
    if (c->hk.midi)
        c->hk.midi(0x0Fu | b << 8);
}

static int midi_track(const core_t *c, uint32_t t)
{
    const track_t *k = &c->prj->trk[t & 7u];
    return k->route == ROUTE_MIDI || k->engine == ENG_MIDI;
}

static uint32_t midi_note(const core_t *c, const seq_ev_t *e)
{
    const project_t *p = c->prj;
    if (e->lane >= GROOVE_TRACKS && project_is_kit(p, e->track)) {
        int32_t m = p->ks[p->trk[e->track].kit][e->note % GROOVE_KIT_SOUNDS].p[KP_MODEL - PID_DRUM];
        return DRUM_GM_NOTE[m >= 0 && m < DRUM_COUNT ? m : 0];
    }
    return e->note;
}

static void pan_gains(float pan, float g, float *gl, float *gr)   /* pan -1..1, constant power */
{
    float x = fm_clampf((pan + 1.0f) * 0.5f, 0.0f, 1.0f);
    *gl = fm_sqrtf(1.0f - x) * g;
    *gr = fm_sqrtf(x) * g;
}

static void voice_on(core_t *c, const seq_ev_t *e)
{
    uint32_t t = e->track & 7u, i, pick = CORE_VOICES;
    core_voice_t *v;
    core_pctx_t ctx;
    engine_note_t n;
    float vol, pan, lvl = 1.0f;
    int kit = e->lane >= GROOVE_TRACKS;
    for (i = 0; i < CORE_VOICES && pick == CORE_VOICES; i++)   /* a free voice */
        if (!c->v[t][i].on)
            pick = i;
    for (i = 0; i < CORE_VOICES && pick == CORE_VOICES; i++)   /* else the oldest released one */
        if (!c->v[t][i].gate) {
            uint32_t k;
            pick = i;
            for (k = i + 1u; k < CORE_VOICES; k++)
                if (!c->v[t][k].gate && c->v[t][k].age < c->v[t][pick].age)
                    pick = k;
        }
    if (pick == CORE_VOICES)          /* else the oldest */
        for (pick = 0, i = 1; i < CORE_VOICES; i++)
            if (c->v[t][i].age < c->v[t][pick].age)
                pick = i;
    v = &c->v[t][pick];
    ctx.c = c;
    ctx.track = (uint8_t)t;
    ctx.lane = e->lane;
    n.note = e->note;
    n.vel = e->vel;
    n.accent = e->pid;
    n.kit = (uint8_t)kit;
    n.lane = (uint8_t)(kit ? e->note : 0u);
    n.rsv[0] = n.rsv[1] = n.rsv[2] = 0;
    n.get = pget;
    n.ctx = &ctx;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        v->st[i] = 0;
    engine_ops(c->prj->trk[t].engine)->note_on(v->st, &n);
    vol = (float)seq_value(&c->seq, t, e->lane, PID_VOL) * (1.0f / 100.0f);
    pan = (float)seq_value(&c->seq, t, e->lane, PID_PAN) * (1.0f / 50.0f);
    if (kit) {
        lvl = (float)seq_value(&c->seq, t, e->lane, KP_LEVEL) * (1.0f / 100.0f);
        pan += (float)seq_value(&c->seq, t, e->lane, KP_PAN) * (1.0f / 50.0f);
    }
    pan_gains(pan, vol * lvl, &v->gl, &v->gr);
    v->on = 1;
    v->gate = 1;
    v->track = (uint8_t)t;
    v->lane = e->lane;
    v->note = e->note;
    v->age = ++c->vage;
    c->int_notes++;
}

static void voice_off(core_t *c, const seq_ev_t *e)
{
    uint32_t t = e->track & 7u, i, best = CORE_VOICES;
    for (i = 0; i < CORE_VOICES; i++) {   /* the oldest held voice of that note */
        core_voice_t *w = &c->v[t][i];
        if (w->on && w->gate && w->lane == e->lane && w->note == e->note && (best == CORE_VOICES
                                                                               || w->age < c->v[t][best].age))
            best = i;
    }
    if (best < CORE_VOICES) {
        c->v[t][best].gate = 0;
        engine_ops(c->prj->trk[t].engine)->note_off(c->v[t][best].st);
    }
}

static void dispatch(core_t *c, const seq_ev_t *e)
{
    const project_t *p = c->prj;
    uint32_t t = e->track & 7u;
    switch (e->type) {
    case EV_NOTE_ON:
        if (midi_track(c, t)) {
            uint32_t v = e->pid ? (e->vel + 20u > 127u ? 127u : e->vel + 20u) : e->vel;
            midi3(c, 0x90u | p->trk[t].chan, midi_note(c, e), v ? v : 1u);
            c->midi_notes++;
        } else {
            voice_on(c, e);
        }
        break;
    case EV_NOTE_OFF:
        if (midi_track(c, t))
            midi3(c, 0x80u | p->trk[t].chan, midi_note(c, e), 0);
        else
            voice_off(c, e);
        break;
    case EV_LOCK:
        if (midi_track(c, t)) {       /* a lock of a parameter with a CC: the CC, before the note */
            param_sel_t sel = project_sel(p, t, e->lane >= GROOVE_TRACKS ? (uint32_t)(e->lane - GROOVE_TRACKS)
                                                                                 % GROOVE_KIT_SOUNDS
                                                                           : 0u);
            const param_def_t *d = params_def(&sel, e->pid);
            if (d && d->cc) {
                midi3(c, 0xB0u | p->trk[t].chan, d->cc, params_cc_value(d, e->value));
                c->midi_ccs++;
            }
        }
        break;
    case EV_CLOCK:
        midi_rt(c, 0xF8);
        break;
    case EV_START:
        midi_rt(c, 0xFA);
        break;
    case EV_STOP:
        midi_rt(c, 0xFC);
        break;
    default:
        break;
    }
}

static void render_voices(core_t *c, float *l, float *r, uint32_t from, uint32_t to)
{
    uint32_t t, i, k, n = to - from;
    if (!n)
        return;
    for (t = 0; t < GROOVE_TRACKS; t++)
        for (i = 0; i < CORE_VOICES; i++) {
            core_voice_t *v = &c->v[t][i];
            if (!v->on)
                continue;
            for (k = 0; k < n; k++)
                c->tmp[k] = 0.0f;
            if (!engine_ops(c->prj->trk[t].engine)->render(v->st, c->tmp, n))
                v->on = 0;
            for (k = 0; k < n; k++) {
                l[from + k] += c->tmp[k] * v->gl;
                r[from + k] += c->tmp[k] * v->gr;
            }
        }
}

void core_render(core_t *c, float *l, float *r, uint32_t n)
{
    uint32_t got, i, pos = 0;
    if (n > GROOVE_BLOCK)
        n = GROOVE_BLOCK;
    for (i = 0; i < n; i++)
        l[i] = r[i] = 0.0f;
    got = seq_block(&c->seq, n, c->ev, SEQ_QUEUE);
    for (i = 0; i < got; i++) {       /* the voices render up to each event's frame, then it applies */
        uint32_t at = (uint32_t)c->ev[i].at;
        if (at > pos) {
            render_voices(c, l, r, pos, at);
            pos = at;
        }
        dispatch(c, &c->ev[i]);
    }
    render_voices(c, l, r, pos, n);
}

static uint32_t kit_sound_of(const core_t *c, uint32_t t, uint32_t note)
{
    const project_t *p = c->prj;
    uint32_t s;
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
        int32_t m = p->ks[p->trk[t].kit][s].p[KP_MODEL - PID_DRUM];
        if (m >= 0 && m < DRUM_COUNT && DRUM_GM_NOTE[m] == note)
            return s;
    }
    return note % GROOVE_KIT_SOUNDS;
}

void core_midi_in(core_t *c, uint32_t pkt)
{
    uint32_t st = pkt >> 8 & 0xFFu, d1 = pkt >> 16 & 127u, d2 = pkt >> 24 & 127u, t = c->sel_track & 7u;
    if (st >= 0xF8u) {
        seq_midi_rt(&c->seq, st, 0);
        return;
    }
    if ((st & 0xF0u) == 0x90u || (st & 0xF0u) == 0x80u) {   /* any channel plays the selected track */
        uint32_t vel = (st & 0xF0u) == 0x90u ? d2 : 0u, lane = t, note = d1;
        if (project_is_kit(c->prj, t)) {
            uint32_t s = kit_sound_of(c, t, d1);
            lane = project_lane0(c->prj, t) + s;
            note = s;
        }
        seq_note_now(&c->seq, t, lane, note, vel);
        if ((uint8_t)(c->rin_w - c->rin_r) < 16u) {
            c->rin[c->rin_w % 16u] = d1 | vel << 8;
            c->rin_w = (uint8_t)(c->rin_w + 1u);
        }
    }
}

/* -------------------------------------------------------------- main loop --- */
int core_take_midi_note(core_t *c, uint32_t *note, uint32_t *vel)
{
    uint32_t e;
    if (c->rin_r == c->rin_w)
        return 0;
    e = c->rin[c->rin_r % 16u];
    c->rin_r++;
    *note = e & 127u;
    *vel = e >> 8 & 127u;
    return 1;
}

static int commit_from(core_t *c, const pattern_t *pat, uint32_t idx)
{
    uint8_t *at;
    int n = pattern_packed_size(pat);
    if (project_bank_resize(c->prj, idx, (uint32_t)n, &at))
        return -1;
    if (pattern_pack(pat, at, (uint32_t)n) == n)
        return 0;
    project_bank_resize(c->prj, idx, PATTERN_PACK_EMPTY, &at);   /* (never: the size is exact) a valid entry */
    pattern_pack_empty(at);
    return -1;
}

int core_commit(core_t *c) { return commit_from(c, core_pat(c), c->pat_cur); }

void core_poll(core_t *c)
{
    if (c->pat_queued != CORE_NONE && !seq_queued(&c->seq)) {
        /* the queued pattern took over: the old slot (now the spare) goes back to the bank */
        const pattern_t *old = c->slot[(c->seq.cur ^ 1u) & 1u];
        commit_from(c, old, c->pat_cur);
        c->pat_cur = c->pat_queued;
        c->prj->pattern = c->pat_cur;
        c->pat_queued = CORE_NONE;
        c->seq.queue_on = 0;
        c->undo_len = 0;
    }
}

int core_pick_pattern(core_t *c, uint32_t idx)
{
    pattern_t *spare;
    uint32_t blen;
    const uint8_t *blob;
    if (idx >= GROOVE_PATTERNS)
        return -1;
    core_poll(c);
    if (!c->seq.tp.playing && !c->seq.tp.req_play) {
        if (idx == c->pat_cur)
            return 0;
        if (core_commit(c))
            return -1;
        c->pat_queued = CORE_NONE;
        seq_req_unqueue(&c->seq);
        if (unpack_into(c, core_pat(c), idx))
            pattern_clear(core_pat(c));
        c->pat_cur = (uint8_t)idx;
        c->prj->pattern = (uint8_t)idx;
        c->undo_len = 0;
        return 0;
    }
    seq_req_unqueue(&c->seq);         /* the render will not take the spare over while it is rewritten */
    c->pat_queued = CORE_NONE;
    if (idx == c->pat_cur)
        return 0;
    spare = c->slot[(c->seq.cur ^ 1u) & 1u];
    blob = project_bank_get(c->prj, idx, &blen);
    if (pattern_unpack(spare, blob, blen))
        pattern_clear(spare);
    c->pat_queued = (uint8_t)idx;
    seq_req_queue(&c->seq);
    return 1;
}

void core_play(core_t *c) { transport_req_toggle(&c->seq.tp); }

void core_set_bpm(core_t *c, int32_t bpm)
{
    c->prj->bpm = (uint16_t)transport_clamp_bpm(bpm);
    transport_req_bpm(&c->seq.tp, c->prj->bpm);
}

void core_toggle_mute(core_t *c, uint32_t t) { c->seq.mute = (uint8_t)(c->seq.mute ^ (1u << (t & 7u))); }
void core_toggle_solo(core_t *c, uint32_t t) { c->seq.solo = (uint8_t)(c->seq.solo ^ (1u << (t & 7u))); }

uint32_t core_lane(const core_t *c, uint32_t track, uint32_t sound)
{
    return project_is_kit(c->prj, track) ? project_lane0(c->prj, track) + sound % GROOVE_KIT_SOUNDS : track & 7u;
}

void core_live(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel)
{
    int kit = project_is_kit(c->prj, track);
    seq_live(&c->seq, track, core_lane(c, track, sound), kit ? sound : note, vel);
}

int core_set_engine(core_t *c, uint32_t track, uint32_t engine)
{
    uint32_t f = L(c);
    int r = project_set_engine(c->prj, track, engine);
    U(c, f);
    return r;
}

/* ------------------------------------------------------------------ edits --- */
void core_undo_mark(core_t *c)
{
    int n = pattern_pack(core_pat(c), c->undo, GROOVE_UNDO_BYTES);
    c->undo_len = (uint16_t)(n > 0 ? n : 0);   /* too big to keep: no undo for this edit */
}

int core_undo(core_t *c)
{
    uint32_t f;
    int r;
    if (!c->undo_len)
        return -1;
    f = L(c);
    r = pattern_unpack(core_pat(c), c->undo, c->undo_len);
    U(c, f);
    c->undo_len = 0;
    return r;
}

void core_step_toggle(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t vel)
{
    pattern_t *p = core_pat(c);
    step_t *st = pattern_step(p, lane, step);
    if (st->flags & SF_TRIG) {
        st->flags = (uint8_t)(st->flags & ~SF_TRIG);
        return;
    }
    st->vel = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel);
    if (lane < GROOVE_TRACKS) {       /* a new melodic trig plays the track's note */
        uint8_t *n = pattern_notes(p, lane, step);
        if (n[0] == 60u && n[1] == GROOVE_NOTE_NONE)
            n[0] = c->prj->trk[track & 7u].note;
    }
    st->flags |= SF_TRIG;
}

int core_lock_set(core_t *c, uint32_t lane, uint32_t step, uint32_t pid, int32_t v)
{
    uint32_t f = L(c);
    int r = pattern_lock_set(core_pat(c), lane, step, pid, v);
    U(c, f);
    return r;
}

uint32_t core_lock_clear(core_t *c, uint32_t lane, int step, uint32_t pid)
{
    uint32_t f = L(c), n;
    n = step < 0 ? pattern_lock_clear_range(core_pat(c), lane, 0, GROOVE_MAX_STEPS, (int)pid)
                 : (uint32_t)pattern_lock_clear(core_pat(c), lane, (uint32_t)step, pid);
    U(c, f);
    return n;
}

void core_copy_step(core_t *c, uint32_t lane, uint32_t step)
{
    pattern_copy_steps(core_pat(c), (pclip_t *)(void *)c->clip, lane, 1, step, 1);
    c->clip_kind = CLIP_STEP;
}

void core_copy_page(core_t *c, uint32_t track, uint32_t page)
{
    pattern_copy_steps(core_pat(c), (pclip_t *)(void *)c->clip, project_lane0(c->prj, track),
                       project_lanes(c->prj, track), page * GROOVE_PAGE_STEPS, GROOVE_PAGE_STEPS);
    c->clip_kind = CLIP_PAGE;
    c->clip_track = (uint8_t)track;
}

int core_copy_pattern(core_t *c)
{
    int n = pattern_pack(core_pat(c), c->clip, GROOVE_UNDO_BYTES);
    if (n < 0) {
        c->clip_kind = CLIP_NONE;
        return -1;
    }
    c->clip_len = (uint16_t)n;
    c->clip_kind = CLIP_PATTERN;
    return 0;
}

int core_paste(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t page)
{
    pclip_t *k = (pclip_t *)(void *)c->clip;
    uint32_t f, nl;
    int r = 0;
    switch (c->clip_kind) {
    case CLIP_STEP:
        f = L(c);
        pattern_paste_steps(core_pat(c), k, lane, step);
        U(c, f);
        return 0;
    case CLIP_PAGE: {
        uint8_t keep = k->nlanes, keep_notes = k->has_notes;
        nl = project_lanes(c->prj, track);
        k->nlanes = (uint8_t)(keep < nl ? keep : nl);   /* a kit page onto a melodic track: its first sound only */
        if (project_is_kit(c->prj, track))
            k->has_notes = 0;
        f = L(c);
        pattern_paste_steps(core_pat(c), k, project_lane0(c->prj, track), page * GROOVE_PAGE_STEPS);
        U(c, f);
        k->nlanes = keep;
        k->has_notes = keep_notes;
        return 0;
    }
    case CLIP_PATTERN:
        f = L(c);
        r = pattern_unpack(core_pat(c), c->clip, c->clip_len);
        U(c, f);
        return r;
    default:
        return -1;
    }
}

void core_double(core_t *c)
{
    uint32_t t, f = L(c);
    for (t = 0; t < GROOVE_TRACKS; t++)
        pattern_double_track(core_pat(c), t, project_lane0(c->prj, t), project_lanes(c->prj, t));
    U(c, f);
}

void core_clear_track(core_t *c, uint32_t track)
{
    uint32_t l, f = L(c);
    for (l = 0; l < project_lanes(c->prj, track); l++)
        pattern_clear_lane(core_pat(c), project_lane0(c->prj, track) + l);
    U(c, f);
}

void core_set_len(core_t *c, uint32_t track, uint32_t len)
{
    core_pat(c)->trk[track & 7u].len = (uint8_t)(len < 1u ? 1u : len > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : len);
}

/* where a note played now lands: the track's step and the offset in 1/24 steps (quantised: 0) */
static uint32_t rec_pos(const core_t *c, uint32_t track, int32_t *micro)
{
    const pattern_t *p = c->slot[c->seq.now_slot & 1u];
    uint32_t len = p->trk[track & 7u].len, step = c->seq.now_pstep;
    float spp = seq_spp(&c->seq), frac = (float)c->seq.now_frames / (spp > 1.0f ? spp : 1.0f);
    int32_t m = (int32_t)(frac * 24.0f + 0.5f);
    if (m > STEP_MICRO_MAX) {         /* past half way: the next step, early */
        step++;
        m -= 24;
    }
    *micro = c->prj->quant ? 0 : m;
    return step % (len ? len : 16u);
}

int core_rec_step(const core_t *c, uint32_t track)
{
    int32_t m;
    if (!c->seq.tp.playing)
        return -1;
    return (int)rec_pos(c, track, &m);
}

int core_record(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel)
{
    pattern_t *p = core_pat(c);
    int32_t micro;
    uint32_t step, lane = core_lane(c, track, sound), k;
    step_t *st;
    if (!c->seq.tp.playing)
        return -1;
    step = rec_pos(c, track, &micro);
    st = pattern_step(p, lane, step);
    if (lane < GROOVE_TRACKS) {
        uint8_t *n = pattern_notes(p, lane, step);
        /* a second note on the same step in the same pass: the chord grows (up to 4) */
        if (c->rec_lane == lane && c->rec_step == step && c->seq.tp.step - c->rec_gstep <= 1u
            && (st->flags & SF_TRIG)) {
            for (k = 0; k < GROOVE_CHORD && n[k] != GROOVE_NOTE_NONE && n[k] != note; k++)
                ;
            if (k < GROOVE_CHORD)
                n[k] = (uint8_t)note;
        } else {
            n[0] = (uint8_t)note;
            n[1] = n[2] = n[3] = GROOVE_NOTE_NONE;
        }
        c->prj->trk[track & 7u].note = (uint8_t)note;
    }
    st->vel = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel);
    st->micro = (int8_t)micro;
    st->flags |= SF_TRIG;
    c->rec_lane = (uint8_t)lane;
    c->rec_step = (uint8_t)step;
    c->rec_gstep = c->seq.tp.step;
    return (int)step;
}

void core_record_len(core_t *c, uint32_t lane, uint32_t step, uint32_t frames)
{
    float spp = seq_spp(&c->seq);
    uint32_t len = (uint32_t)((float)frames * (float)STEP_LEN_UNIT / (spp > 1.0f ? spp : 1.0f) + 0.5f);
    pattern_step(core_pat(c), lane, step)->len = (uint8_t)(len < 1u ? 1u : len > STEP_LEN_MAX ? STEP_LEN_MAX : len);
}
