/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "nav.h"
#include "plat.h"                     /* (the panel's enums and key layout only) */

static const uint8_t WHITE[16] = PLAT_WHITE_KEYS, BLACK[11] = PLAT_BLACK_KEYS;
static const char *const ENG_NAMES[ENG_COUNT] = ENGINE_NAMES;
static const char *const PAGE_NAMES[PAGE_COUNT] = {"SOUND", "ENV", "LFO", "FX", "GLOBAL", "EDIT", "ARP"};
static const char *const ARP_NAMES[ARP_MODES] = {"OFF", "UP", "DOWN", "UPDN", "RAND", "ORDER"};
static const char *const RATE_NAMES[ARP_RATES] = {"x1", "x2", "x3", "x4", "x6", "x8"};
#define SLOT(k, i) {k, i}
#define NONE_ SLOT(NV_NONE, 0)

static int white_of(uint32_t key)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        if (WHITE[i] == key)
            return (int)i;
    return -1;
}

static int black_of(uint32_t key)
{
    uint32_t i;
    for (i = 0; i < 11u; i++)
        if (BLACK[i] == key)
            return (int)i;
    return -1;
}

static void say(nav_t *n, const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 15u && a[i]; i++)
        n->msg[0][i] = a[i];
    n->msg[0][i] = 0;
    for (i = 0; i < 15u && b && b[i]; i++)
        n->msg[1][i] = b[i];
    n->msg[1][i] = 0;
    n->msg_new = 1;
}

static void two_digits(char *o, uint32_t v)
{
    o[0] = (char)('0' + v / 10u % 10u);
    o[1] = (char)('0' + v % 10u);
    o[2] = 0;
}

static int is_kit(const nav_t *n) { return project_is_kit(n->c->prj, n->track); }
uint32_t nav_lane(const nav_t *n) { return core_lane(n->c, n->track, n->sound[n->track]); }
int nav_home(const nav_t *n) { return (n->btn >> B_HOME & 1u) != 0u; }
static uint32_t track_len(const nav_t *n) { return core_pat(n->c)->trk[n->track].len; }
static uint32_t pages_of(const nav_t *n) { return (track_len(n) + GROOVE_PAGE_STEPS - 1u) / GROOVE_PAGE_STEPS; }

void nav_init(nav_t *n, core_t *c)
{
    uint8_t *p = (uint8_t *)n;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *n; i++)
        p[i] = 0;
    n->c = c;
    n->stepmode = 1;
    for (i = 0; i < 27u; i++)
        n->key_rec[i] = 0xFF;
    c->sel_track = 0;
}

/* ------------------------------------------------------------------ pages --- */
uint32_t nav_banks(const nav_t *n)
{
    static const uint8_t BANKS[PAGE_COUNT] = {4, 6, 6, 4, 4, 2, 2};
    return BANKS[n->page];
}

const char *nav_page_name(const nav_t *n) { return PAGE_NAMES[n->page]; }

nav_slot_t nav_slot(const nav_t *n, uint32_t k)
{
    static const nav_slot_t KIT_SOUND[4][4] = {
        {SLOT(NV_PARAM, PID_DRUM), SLOT(NV_PARAM, PID_DRUM + 1), SLOT(NV_PARAM, PID_DRUM + 2), SLOT(NV_PARAM, PID_DRUM + 3)},
        {SLOT(NV_PARAM, PID_DRUM + 4), SLOT(NV_PARAM, PID_DRUM + 5), SLOT(NV_PARAM, PID_DRUM + 6), SLOT(NV_PARAM, PID_DRUM + 7)},
        {SLOT(NV_PARAM, KP_MODEL), SLOT(NV_PARAM, KP_LEVEL), SLOT(NV_PARAM, KP_PAN), NONE_},
        {SLOT(NV_PARAM, KP_SEND_A), SLOT(NV_PARAM, KP_SEND_B), NONE_, NONE_}};
    static const nav_slot_t GLO[4][4] = {
        {SLOT(NV_PARAM, PID_VOL), SLOT(NV_PARAM, PID_PAN), SLOT(NV_PARAM, PID_SEND_A), SLOT(NV_PARAM, PID_SEND_B)},
        {SLOT(NV_TRACK, TV_LEN), SLOT(NV_TRACK, TV_SWING), SLOT(NV_TRACK, TV_ENGINE), SLOT(NV_TRACK, TV_ROUTE)},
        {SLOT(NV_TRACK, TV_CHAN), SLOT(NV_GLOBAL, GV_QUANT), SLOT(NV_GLOBAL, GV_CLOCK), SLOT(NV_GLOBAL, GV_CLKOUT)},
        {SLOT(NV_GLOBAL, GV_BPM), SLOT(NV_GLOBAL, GV_SWING), SLOT(NV_GLOBAL, GV_SCALE), SLOT(NV_GLOBAL, GV_ROOT)}};
    static const nav_slot_t EDIT[2][4] = {
        {SLOT(NV_STEP, SV_VEL), SLOT(NV_STEP, SV_LEN), SLOT(NV_STEP, SV_MICRO), SLOT(NV_STEP, SV_PROB)},
        {SLOT(NV_STEP, SV_COND), SLOT(NV_STEP, SV_RATCH), SLOT(NV_STEP, SV_RAMP), SLOT(NV_STEP, SV_ACCENT)}};
    static const nav_slot_t ARP[2][4] = {
        {SLOT(NV_STEP, SV_NOTE1), SLOT(NV_STEP, SV_NOTE2), SLOT(NV_STEP, SV_NOTE3), SLOT(NV_STEP, SV_NOTE4)},
        {SLOT(NV_STEP, SV_ARP), SLOT(NV_STEP, SV_RATE), NONE_, NONE_}};
    static const uint8_t FIRST[PAGE_COUNT] = {PID_ENGINE, PID_FILTER, PID_LFO1, PID_INS1, 0, 0, 0};
    nav_slot_t s = NONE_;
    uint32_t b = n->bank[n->page];
    k &= 3u;
    if (nav_home(n)) {
        s.kind = NV_HOME;
        s.id = (uint8_t)k;
        return s;
    }
    switch (n->page) {
    case PAGE_SOUND:
        if (is_kit(n))
            return KIT_SOUND[b & 3u][k];
        /* fall through: an engine's ids 0..15 */
    case PAGE_ENV:
    case PAGE_LFO:
    case PAGE_FX:
        s.kind = NV_PARAM;
        s.id = (uint8_t)(FIRST[n->page] + b * 4u + k);
        return s;
    case PAGE_GLO:
        return GLO[b & 3u][k];
    case PAGE_EDIT:
        return EDIT[b & 1u][k];
    case PAGE_ARP:
        return is_kit(n) ? s : ARP[b & 1u][k];
    default:
        return s;
    }
}

/* the steps a step value or a lock goes to: the held ones, else the selected one */
static uint32_t target_steps(const nav_t *n, uint8_t *out)
{
    uint32_t i, k = 0;
    for (i = 0; i < 16u; i++)
        if (n->held >> i & 1u)
            out[k++] = (uint8_t)(n->steppage * GROOVE_PAGE_STEPS + i);
    return k;
}

static const param_def_t *pdef(const nav_t *n, uint32_t id)
{
    param_sel_t sel = project_sel(n->c->prj, n->track, n->sound[n->track]);
    return params_def(&sel, id);
}

static int32_t base_of(const nav_t *n, uint32_t id)
{
    return project_base(n->c->prj, n->track, n->sound[n->track], id);
}

/* a knob turn; an LFO's DEST steps over the ids that have a lockable parameter on this track (OFF below them) */
static int32_t pstep(const nav_t *n, const param_def_t *d, int32_t v, int32_t det)
{
    if (d->fmt != PF_DEST)
        return params_step(d, v, det);
    while (det) {
        int32_t dir = det > 0 ? 1 : -1, x = v;
        const param_def_t *t;
        do {
            x += dir;
            t = x >= 0 && x <= d->max ? pdef(n, (uint32_t)x) : 0;
        } while (x >= 0 && x <= d->max && (!t || (t->flags & PF_NOLOCK)));
        if (x > d->max)
            break;
        v = x < 0 ? -1 : x;
        det -= dir;
    }
    return v;
}

/* a value as the knob strip shows it: an LFO's DEST by its destination's name */
static void pformat(const nav_t *n, const param_def_t *d, int32_t v, char *out)
{
    const param_def_t *t = d->fmt == PF_DEST && v >= 0 ? pdef(n, (uint32_t)v) : 0;
    static const char PRE[PG_COUNT] = {0, 0, 'F', 'A', '1', '2', '3', 0, 0, 0, 0, 0, 0};   /* the envelopes, LFOs */
    uint32_t i = 0, k, g;
    if (!t) {
        params_format(d, v, out);
        return;
    }
    g = params_group((uint32_t)v);
    if (PRE[g]) {                     /* ATK of which envelope, RATE of which LFO */
        out[i++] = PRE[g];
        out[i++] = ' ';
    }
    for (k = 0; i < 7u && t->name[k]; k++)
        out[i++] = t->name[k];
    out[i] = 0;
}

/* ------------------------------------------------------------------ cells --- */
static void copy_txt(char *d, const char *s, uint32_t max)
{
    uint32_t i;
    for (i = 0; i + 1u < max && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static int32_t step_value(const nav_t *n, uint32_t id, uint32_t step)
{
    pattern_t *p = core_pat(n->c);
    uint32_t lane = nav_lane(n);
    const step_t *st = pattern_step(p, lane, step);
    const uint8_t *nt = pattern_notes(p, lane, step);
    switch (id) {
    case SV_VEL: return st->vel;
    case SV_LEN: return st->len;
    case SV_MICRO: return st->micro;
    case SV_PROB: return st->prob;
    case SV_COND: return st->cond;
    case SV_RATCH: return (int32_t)step_ratchet(st);
    case SV_RAMP: return st->ramp;
    case SV_ACCENT: return (st->flags & SF_ACCENT) != 0u;
    case SV_ARP: return (int32_t)ARP_MODE(st->arp);
    case SV_RATE: return (int32_t)ARP_RATE(st->arp);
    default:
        if (id >= SV_NOTE1 && id <= SV_NOTE4 && nt)
            return nt[id - SV_NOTE1] == GROOVE_NOTE_NONE ? -1 : nt[id - SV_NOTE1];
        return 0;
    }
}

static void cell(nav_cell_t *c, const char *label, const char *value, int used)
{
    copy_txt(c->label, label, sizeof c->label);
    copy_txt(c->value, value, sizeof c->value);
    c->used = (uint8_t)used;
    c->locked = 0;
}

static void fmt_len(char *o, int32_t len)   /* 1/8 steps as steps, two decimals: 6 -> 0.75 */
{
    int32_t h = len * 100 / 8;
    params_int_text(h / 100, o);
    while (*o)
        o++;
    *o++ = '.';
    two_digits(o, (uint32_t)(h % 100));
}

void nav_cells(const nav_t *n, nav_cell_t out[4])
{
    static const char *const STEP_LABEL[] = {"VEL", "LEN", "MICRO", "PROB", "COND", "RATCH", "RAMP", "ACCENT",
                                             "NOTE 1", "NOTE 2", "NOTE 3", "NOTE 4", "ARP", "RATE"};
    static const char *const TRACK_LABEL[] = {"LEN", "SWING", "ENGINE", "OUT", "CHAN"};
    static const char *const GLOBAL_LABEL[] = {"BPM", "SWING", "SCALE", "ROOT", "CLOCK", "CLK OUT", "QUANT"};
    static const char *const HOME_LABEL[] = {"BPM", "SWING", "PATTERN", "LEN"};
    const project_t *P = n->c->prj;
    uint32_t k;
    char v[8];
    uint8_t steps[16];
    uint32_t nst = target_steps(n, steps);
    for (k = 0; k < 4u; k++) {
        nav_slot_t s = nav_slot(n, k);
        nav_cell_t *c = &out[k];
        int32_t x;
        v[0] = 0;
        switch (s.kind) {
        case NV_PARAM: {
            const param_def_t *d = pdef(n, s.id);
            if (!d) {
                cell(c, "--", "--", 0);
                break;
            }
            x = base_of(n, s.id);
            c->locked = 0;
            if (nst) {
                int i = pattern_lock_find(core_pat(n->c), nav_lane(n), steps[0], s.id);
                if (i >= 0)
                    x = lock_value(core_pat(n->c)->lock[i]);
                pformat(n, d, x, v);
                cell(c, d->name, v, 1);
                c->locked = i >= 0;
                break;
            }
            pformat(n, d, x, v);
            cell(c, d->name, v, 1);
            break;
        }
        case NV_STEP: {
            uint32_t st = nst ? steps[0] : n->sel_step;
            x = step_value(n, s.id, st);
            switch (s.id) {
            case SV_LEN: fmt_len(v, x); break;
            case SV_MICRO:
                if (x > 0)
                    v[0] = '+', params_int_text(x, v + 1);
                else
                    params_int_text(x, v);
                break;
            case SV_PROB: params_int_text(x, v); copy_txt(v + (x >= 100 ? 3 : x >= 10 ? 2 : 1), "%", 2); break;
            case SV_COND: cond_text((uint32_t)x, v); break;
            case SV_RATCH: v[0] = 'x', params_int_text(x, v + 1); break;
            case SV_RAMP:
                if (x > 0)
                    v[0] = '+', params_int_text(x, v + 1);
                else
                    params_int_text(x, v);
                break;
            case SV_ACCENT: copy_txt(v, x ? "ON" : "OFF", 8); break;
            case SV_ARP: copy_txt(v, ARP_NAMES[x < ARP_MODES ? x : 0], 8); break;
            case SV_RATE: copy_txt(v, RATE_NAMES[x < (int32_t)ARP_RATES ? x : 0], 8); break;
            case SV_NOTE1: case SV_NOTE2: case SV_NOTE3: case SV_NOTE4:
                if (x < 0)
                    copy_txt(v, "--", 8);
                else
                    params_note_text(x, v);
                break;
            default: params_int_text(x, v); break;
            }
            cell(c, STEP_LABEL[s.id], v, 1);
            break;
        }
        case NV_TRACK: {
            const track_t *t = &P->trk[n->track];
            switch (s.id) {
            case TV_LEN: params_int_text((int32_t)track_len(n), v); break;
            case TV_SWING:
                x = core_pat(n->c)->trk[n->track].swing;
                if (x)
                    params_int_text(x, v);
                else
                    copy_txt(v, "GLB", 8);
                break;
            case TV_ENGINE: copy_txt(v, ENG_NAMES[t->engine < ENG_COUNT ? t->engine : 0], 8); break;
            case TV_ROUTE: copy_txt(v, t->route == ROUTE_MIDI || t->engine == ENG_MIDI ? "MIDI" : "INT", 8); break;
            default: params_int_text(t->chan + 1, v); break;
            }
            cell(c, TRACK_LABEL[s.id], v, 1);
            break;
        }
        case NV_GLOBAL:
            switch (s.id) {
            case GV_BPM: params_int_text(P->bpm, v); break;
            case GV_SWING: params_int_text(P->swing, v); break;
            case GV_SCALE: copy_txt(v, SCALE_NAMES[P->scale < SCALE_COUNT ? P->scale : 0], 8); break;
            case GV_ROOT: copy_txt(v, ROOT_NAMES[P->root % 12u], 8); break;
            case GV_CLOCK: copy_txt(v, P->clock == CLOCK_EXT ? "EXT" : "INT", 8); break;
            case GV_CLKOUT: copy_txt(v, P->clock_out ? "ON" : "OFF", 8); break;
            default: copy_txt(v, P->quant ? "ON" : "OFF", 8); break;
            }
            cell(c, GLOBAL_LABEL[s.id], v, 1);
            break;
        case NV_HOME:
            switch (s.id) {
            case HV_BPM: params_int_text(P->bpm, v); break;
            case HV_SWING: params_int_text(P->swing, v); break;
            case HV_PATTERN:
                two_digits(v, (n->c->pat_queued != CORE_NONE ? n->c->pat_queued : n->c->pat_cur) + 1u);
                break;
            default: params_int_text((int32_t)track_len(n), v); break;
            }
            cell(c, HOME_LABEL[s.id], v, 1);
            break;
        default:
            cell(c, "--", "--", 0);
            break;
        }
    }
}

/* ------------------------------------------------------------------ edits --- */
static void mark(nav_t *n)            /* the first edit after a press: what UNDO goes back to */
{
    if (n->undo_armed) {
        core_undo_mark(n->c);
        n->undo_armed = 0;
    }
}

static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static void turn_step(nav_t *n, uint32_t id, int32_t det)
{
    pattern_t *p = core_pat(n->c);
    const project_t *P = n->c->prj;
    uint32_t lane = nav_lane(n), i, cnt;
    uint8_t steps[16];
    cnt = target_steps(n, steps);
    if (!cnt) {
        steps[0] = n->sel_step;
        cnt = 1;
    }
    if (id >= SV_NOTE1 && id <= SV_RATE && lane >= GROOVE_TRACKS)
        return;                       /* (chords and arps are for melodic tracks) */
    mark(n);
    n->held_used = 1;
    for (i = 0; i < cnt; i++) {
        step_t *st = pattern_step(p, lane, steps[i]);
        uint8_t *nt = pattern_notes(p, lane, steps[i]);
        switch (id) {
        case SV_VEL: st->vel = (uint8_t)clampi(st->vel + det, 1, 127); break;
        case SV_LEN: st->len = (uint8_t)clampi(st->len + det, 1, (int32_t)STEP_LEN_MAX); break;
        case SV_MICRO: st->micro = (int8_t)clampi(st->micro + det, -STEP_MICRO_MAX, STEP_MICRO_MAX); break;
        case SV_PROB: st->prob = (uint8_t)clampi(st->prob + det, 0, 100); break;
        case SV_COND: st->cond = (uint8_t)clampi(st->cond + det, 0, (int32_t)COND_COUNT - 1); break;
        case SV_RATCH: step_set_ratchet(st, (uint32_t)clampi((int32_t)step_ratchet(st) + det, 1, 8)); break;
        case SV_RAMP: st->ramp = (int8_t)clampi(st->ramp + det * 5, -100, 100); break;
        case SV_ACCENT: st->flags = (uint8_t)(det > 0 ? st->flags | SF_ACCENT : st->flags & ~SF_ACCENT); break;
        case SV_ARP:
            st->arp = ARP_MAKE((uint32_t)clampi((int32_t)ARP_MODE(st->arp) + det, 0, ARP_MODES - 1), ARP_RATE(st->arp));
            break;
        case SV_RATE:
            st->arp = ARP_MAKE(ARP_MODE(st->arp), (uint32_t)clampi((int32_t)ARP_RATE(st->arp) + det, 0, ARP_RATES - 1));
            break;
        default: {                    /* NOTE 1..4: along the scale in in-key mode; 2..4 turn off below 0 */
            uint32_t k = id - SV_NOTE1;
            int32_t x = nt[k] == GROOVE_NOTE_NONE ? -1 : nt[k];
            if (x < 0) {
                if (det > 0 && k)
                    x = scale_move(P->scale, P->root, nt[0], det);
            } else {
                x = scale_move(P->scale, P->root, x, det);
                if (k && det < 0 && x == 0)
                    x = -1;
            }
            if (!k && x < 0)
                x = 0;
            nt[k] = x < 0 ? GROOVE_NOTE_NONE : (uint8_t)x;
            if (!k)
                n->c->prj->trk[n->track].note = nt[0];
            break;
        }
        }
    }
}

static void turn_param(nav_t *n, uint32_t id, int32_t det)
{
    core_t *c = n->c;
    const param_def_t *d = pdef(n, id);
    uint32_t lane = nav_lane(n), i, cnt;
    uint8_t steps[16];
    if (!d)
        return;
    cnt = target_steps(n, steps);
    if (n->btn >> B_SAVE & 1u) {      /* SAVE + turn: that lock goes (the held steps', else the lane's) */
        uint32_t gone = 0;
        mark(n);
        n->save_used = 1;
        n->held_used = 1;
        if (cnt)
            for (i = 0; i < cnt; i++)
                gone += core_lock_clear(c, lane, steps[i], id);
        else
            gone = core_lock_clear(c, lane, -1, id);
        if (gone)
            say(n, "LOCK CLEARED", d->name);
        return;
    }
    if (cnt || (n->rec && c->seq.tp.playing)) {
        int rs;
        if (d->flags & PF_NOLOCK) {
            say(n, "NO LOCK", d->name);
            return;
        }
        if (!cnt) {                   /* recording: on the step playing */
            rs = core_rec_step(c, n->track);
            if (rs < 0)
                return;
            steps[0] = (uint8_t)rs;
            cnt = 1;
        }
        mark(n);
        n->held_used = 1;
        for (i = 0; i < cnt; i++) {
            pattern_t *p = core_pat(c);
            int li = pattern_lock_find(p, lane, steps[i], id);
            int32_t v = li >= 0 ? lock_value(p->lock[li]) : base_of(n, id);
            if (core_lock_set(c, lane, steps[i], id, pstep(n, d, v, det)))
                say(n, "LOCKS FULL", "");
            if (!(pattern_step(p, lane, steps[i])->flags & SF_TRIG))
                core_step_toggle(c, n->track, lane, steps[i], STEP_VEL_DEFAULT);
        }
        return;
    }
    {
        int32_t v = pstep(n, d, base_of(n, id), det);
        project_t *P = c->prj;
        if (id == KP_MODEL && v != base_of(n, id)) {   /* a new model: its own defaults, the mix kept */
            ksound_t *ks = &P->ks[P->trk[n->track].kit][n->sound[n->track]];
            int16_t keep[4];
            uint32_t k;
            for (k = 0; k < 4u; k++)
                keep[k] = ks->p[KP_LEVEL - PID_DRUM + k];
            project_reset_sound(P, P->trk[n->track].kit, n->sound[n->track], (uint32_t)v);
            for (k = 0; k < 4u; k++)
                ks->p[KP_LEVEL - PID_DRUM + k] = keep[k];
        } else {
            project_set_base(P, n->track, n->sound[n->track], id, v);
        }
    }
}

static void turn_track(nav_t *n, uint32_t id, int32_t det)
{
    core_t *c = n->c;
    track_t *t = &c->prj->trk[n->track];
    pattern_t *p = core_pat(c);
    switch (id) {
    case TV_LEN:
        mark(n);
        core_set_len(c, n->track, (uint32_t)clampi((int32_t)track_len(n) + det, 1, GROOVE_MAX_STEPS));
        if (n->steppage >= pages_of(n))
            n->steppage = (uint8_t)(pages_of(n) - 1u);
        break;
    case TV_SWING: {                  /* 49 stands for GLB: the project's swing */
        int32_t x = p->trk[n->track].swing ? p->trk[n->track].swing : 49;
        x = clampi(x + det, 49, 75);
        p->trk[n->track].swing = (uint8_t)(x == 49 ? 0 : x);
        break;
    }
    case TV_ENGINE: {
        int32_t e = clampi(t->engine + det, 0, ENG_COUNT - 1);
        if (e != t->engine && core_set_engine(c, n->track, (uint32_t)e))
            say(n, "2 KITS MAX", "");
        n->sound[n->track] = 0;
        break;
    }
    case TV_ROUTE:
        if (t->engine != ENG_MIDI)
            t->route = det > 0 ? ROUTE_MIDI : ROUTE_INT;
        break;
    default:
        t->chan = (uint8_t)clampi(t->chan + det, 0, 15);
        break;
    }
}

static void turn_global(nav_t *n, uint32_t id, int32_t det)
{
    project_t *P = n->c->prj;
    switch (id) {
    case GV_BPM: core_set_bpm(n->c, P->bpm + det); break;
    case GV_SWING: P->swing = (uint8_t)clampi(P->swing + det, 50, 75); break;
    case GV_SCALE: P->scale = (uint8_t)clampi(P->scale + det, 0, SCALE_COUNT - 1); break;
    case GV_ROOT: P->root = (uint8_t)((P->root + 12u + (uint32_t)(det % 12)) % 12u); break;
    case GV_CLOCK: P->clock = det > 0 ? CLOCK_EXT : CLOCK_INT; break;
    case GV_CLKOUT: P->clock_out = det > 0; break;
    default: P->quant = det > 0; break;
    }
}

static void pick_pattern(nav_t *n, int32_t det)
{
    core_t *c = n->c;
    int32_t from = c->pat_queued != CORE_NONE ? c->pat_queued : c->pat_cur, to = clampi(from + det, 0, 15);
    char t[4];
    int r;
    if (to == from)
        return;
    r = core_pick_pattern(c, (uint32_t)to);
    two_digits(t, (uint32_t)to + 1u);
    if (r < 0)
        say(n, "MEMORY FULL", "");
    else
        say(n, r ? "NEXT PATTERN" : "PATTERN", t);
    n->held = 0;
}

void nav_turn(nav_t *n, uint32_t enc, int32_t det)
{
    nav_slot_t s;
    if (!det)
        return;
    switch (enc) {
    case EN_ALGO:
        n->track = (uint8_t)clampi(n->track + det, 0, GROOVE_TRACKS - 1);
        n->c->sel_track = n->track;
        n->c->sel_sound = n->sound[n->track];
        n->held = 0;
        if (n->steppage >= pages_of(n))
            n->steppage = 0;
        return;
    case EN_PRESET:
        pick_pattern(n, det);
        return;
    case EN_SELECT:
        n->bank[n->page] = (uint8_t)clampi(n->bank[n->page] + det, 0, (int32_t)nav_banks(n) - 1);
        return;
    default:
        break;
    }
    if (enc < EN_K1 || enc > EN_K4)
        return;
    s = nav_slot(n, enc - EN_K1);
    switch (s.kind) {
    case NV_PARAM: turn_param(n, s.id, det); break;
    case NV_STEP: turn_step(n, s.id, det); break;
    case NV_TRACK: turn_track(n, s.id, det); break;
    case NV_GLOBAL: turn_global(n, s.id, det); break;
    case NV_HOME:
        if (s.id == HV_BPM)
            turn_global(n, GV_BPM, det);
        else if (s.id == HV_SWING)
            turn_global(n, GV_SWING, det);
        else if (s.id == HV_PATTERN)
            pick_pattern(n, det);
        else
            turn_track(n, TV_LEN, det);
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------- buttons --- */
void nav_buttons(nav_t *n, uint32_t held)
{
    static const uint8_t PAGE_OF[NB] = {PAGE_FX + 1, PAGE_SOUND + 1, PAGE_ENV + 1, PAGE_LFO + 1, PAGE_EDIT + 1,
                                        PAGE_GLO + 1, 0, 0, PAGE_ARP + 1, 0, 0, 0, 0, 0};
    uint32_t down = held & ~n->btn, up = n->btn & ~held, b;
    core_t *c = n->c;
    n->btn = held;
    for (b = 0; b < NB; b++) {
        if (down >> b & 1u) {
            n->undo_armed = 1;
            if (PAGE_OF[b]) {
                uint32_t pg = PAGE_OF[b] - 1u;
                if (n->page == pg)
                    n->bank[pg] = (uint8_t)((n->bank[pg] + 1u) % nav_banks(n));
                else
                    n->page = (uint8_t)pg;
            }
            switch (b) {
            case B_PLAY:
                if (c->prj->clock == CLOCK_EXT)
                    say(n, "EXT CLOCK", "");
                else
                    core_play(c);
                break;
            case B_REC:
                n->rec ^= 1u;
                say(n, n->rec ? "REC ON" : "REC OFF", "");
                break;
            case B_SEQ:
                n->stepmode ^= 1u;
                n->held = 0;
                say(n, n->stepmode ? "STEP ENTRY" : "PLAY KEYS", "");
                break;
            case B_OCTDN:
            case B_OCTUP: {
                int32_t d = b == B_OCTUP ? 1 : -1;
                if (n->stepmode)
                    n->steppage = (uint8_t)clampi(n->steppage + d, 0, (int32_t)pages_of(n) - 1);
                else
                    n->oct = (int8_t)clampi(n->oct + d, -3, 3);
                n->held = 0;
                break;
            }
            case B_SAVE:
                n->save_used = 0;
                break;
            default:
                break;
            }
        }
        if ((up >> b & 1u) && b == B_SAVE && !n->save_used)
            n->want_save = 1;         /* a tap of SAVE (not a SAVE + turn): the app saves, stopped only */
    }
}

/* ------------------------------------------------------------------- keys --- */
static void tap_tempo(nav_t *n, uint32_t ms)
{
    uint32_t i, sum = 0;
    if (n->ntap && ms - n->tap[n->ntap - 1u] > 2000u)
        n->ntap = 0;
    if (n->ntap == 4u) {
        for (i = 0; i < 3u; i++)
            n->tap[i] = n->tap[i + 1u];
        n->ntap = 3;
    }
    n->tap[n->ntap++] = ms;
    if (n->ntap >= 2u) {
        for (i = 1; i < n->ntap; i++)
            sum += n->tap[i] - n->tap[i - 1u];
        sum /= n->ntap - 1u;
        if (sum)
            core_set_bpm(n->c, (int32_t)((60000u + sum / 2u) / sum));
    }
    say(n, "TAP", "");
}

static void home_key(nav_t *n, int w, int bk, uint32_t ms)
{
    core_t *c = n->c;
    uint8_t steps[16];
    uint32_t cnt = target_steps(n, steps);
    char t[4];
    if (w >= 0 && w < 8) {
        core_toggle_mute(c, (uint32_t)w);
        two_digits(t, (uint32_t)w + 1u);
        say(n, c->seq.mute >> w & 1u ? "MUTE" : "UNMUTE", t);
        return;
    }
    if (w >= 8) {
        core_toggle_solo(c, (uint32_t)w - 8u);
        two_digits(t, (uint32_t)w - 7u);
        say(n, c->seq.solo >> (w - 8) & 1u ? "SOLO" : "UNSOLO", t);
        return;
    }
    switch (bk) {
    case HK_TAP:
        tap_tempo(n, ms);
        break;
    case HK_COPY:
        if (cnt) {
            core_copy_step(c, nav_lane(n), steps[0]);
            say(n, "COPY", "STEP");
        } else {
            core_copy_page(c, n->track, n->steppage);
            say(n, "COPY", "PAGE");
        }
        break;
    case HK_COPY_PAT:
        say(n, core_copy_pattern(c) ? "TOO BIG" : "COPY", "PATTERN");
        break;
    case HK_PASTE:
        core_undo_mark(c);
        if (core_paste(c, n->track, nav_lane(n), cnt ? steps[0] : n->sel_step, n->steppage))
            say(n, "NOTHING", "TO PASTE");
        else
            say(n, "PASTE", "");
        break;
    case HK_UNDO:
        if (core_undo(c))
            say(n, "NOTHING", "TO UNDO");
        else
            say(n, "UNDO", "");
        break;
    case HK_DOUBLE:
        core_undo_mark(c);
        core_double(c);
        say(n, "DOUBLE", "");
        break;
    case HK_CLEAR:
        core_undo_mark(c);
        core_clear_track(c, n->track);
        say(n, "CLEAR", "TRACK");
        break;
    case HK_FILL:
        c->seq.fill = (uint8_t)!c->seq.fill;
        say(n, c->seq.fill ? "FILL ON" : "FILL OFF", "");
        break;
    default:
        break;
    }
}

static void play_note(nav_t *n, uint32_t key, uint32_t sound, uint32_t note, uint32_t vel)
{
    core_t *c = n->c;
    n->key_track[key] = n->track;
    n->key_sound[key] = (uint8_t)sound;
    n->key_note[key] = (uint8_t)note;
    n->key_rec[key] = 0xFF;
    core_live(c, n->track, sound, note, vel);
    if (!is_kit(n))
        c->prj->trk[n->track].note = (uint8_t)note;
    if (n->rec && c->seq.tp.playing) {
        int st;
        mark(n);
        st = core_record(c, n->track, sound, note, vel);
        if (st >= 0) {
            n->sel_step = (uint8_t)st;            /* the EDIT / ARP pages show what was just played in */
            n->key_rec[key] = (uint8_t)st;
            n->key_lane[key] = (uint8_t)core_lane(c, n->track, sound);
            n->key_on[key] = c->seq.frames;
        }
    }
}

void nav_key(nav_t *n, uint32_t key, int down, uint32_t vel, uint32_t ms)
{
    int w = white_of(key), bk = black_of(key);
    core_t *c = n->c;
    if (key >= 27u)
        return;
    if (down) {
        n->keys |= 1u << key;
        n->key_vel[key] = (uint8_t)(vel ? vel : 100u);
        n->undo_armed = 1;
        if (nav_home(n)) {
            home_key(n, w, bk, ms);
            return;
        }
        if (n->stepmode) {
            if (w >= 0) {
                uint32_t step = n->steppage * GROOVE_PAGE_STEPS + (uint32_t)w;
                if (step >= track_len(n))
                    return;
                n->held |= (uint16_t)(1u << w);
                n->sel_step = (uint8_t)step;
                n->held_used = 0;
            } else if (bk >= 0 && is_kit(n)) {
                n->sound[n->track] = (uint8_t)bk;
                c->sel_sound = (uint8_t)bk;
            }
            return;
        }
        /* play mode */
        if (is_kit(n)) {
            int s = bk >= 0 ? bk : w < (int)GROOVE_KIT_SOUNDS ? w : -1;
            if (s < 0)
                return;
            n->sound[n->track] = (uint8_t)s;
            c->sel_sound = (uint8_t)s;
            play_note(n, key, (uint32_t)s, (uint32_t)s, n->key_vel[key]);
        } else {
            const project_t *P = c->prj;
            int32_t note = 53 + (int32_t)key + 12 * n->oct;   /* F3 = MIDI 53 */
            note = scale_snap(P->scale, P->root, note < 0 ? 0 : note > 127 ? 127 : note);
            play_note(n, key, 0, (uint32_t)note, n->key_vel[key]);
        }
        return;
    }
    /* up */
    if (!(n->keys >> key & 1u))
        return;
    n->keys &= ~(1u << key);
    if (n->stepmode && w >= 0 && (n->held >> w & 1u)) {
        uint32_t step = n->steppage * GROOVE_PAGE_STEPS + (uint32_t)w;
        n->held &= (uint16_t)~(1u << w);
        if (!n->held_used && !nav_home(n)) {   /* a tap (no knob turned meanwhile): the trig on / off */
            mark(n);
            core_step_toggle(c, n->track, nav_lane(n), step, n->key_vel[key]);
        }
        if (!n->held)
            n->held_used = 0;
        return;
    }
    if (!n->stepmode && (w >= 0 || bk >= 0) && !nav_home(n)) {
        core_live(c, n->key_track[key], n->key_sound[key], n->key_note[key], 0);
        if (n->key_rec[key] != 0xFF && n->key_lane[key] < GROOVE_TRACKS)
            core_record_len(c, n->key_lane[key], n->key_rec[key], c->seq.frames - n->key_on[key]);
        n->key_rec[key] = 0xFF;
    }
}

void nav_frame(nav_t *n)
{
    core_t *c = n->c;
    uint32_t note, vel;
    core_poll(c);
    while (core_take_midi_note(c, &note, &vel))   /* MIDI in already sounds (the render); here it records */
        if (vel && n->rec && c->seq.tp.playing) {
            uint32_t sound = 0;
            mark(n);
            if (is_kit(n))
                sound = c->sel_sound;
            core_record(c, n->track, sound, note, vel);
        }
}

/* ------------------------------------------------------------------- LEDs --- */
void nav_leds(const nav_t *n, nav_leds_t *o)
{
    static const uint8_t PAGE_BTN[PAGE_COUNT] = {B_SEL, B_ENV, B_LFO, B_FX, B_GLO, B_EDIT, B_ARP};
    const core_t *c = n->c;
    const pattern_t *p = c->slot[c->seq.cur & 1u];
    uint32_t i, lane = nav_lane(n), len = p->trk[n->track].len;
    o->btn = o->keys = o->dim_btn = o->dim_keys = 0;
    if (c->seq.tp.playing)
        o->btn |= 1u << B_PLAY;
    if (n->rec)
        o->btn |= 1u << B_REC;
    if (n->stepmode)
        o->btn |= 1u << B_SEQ;
    o->btn |= 1u << PAGE_BTN[n->page];
    if (nav_home(n))
        o->btn |= 1u << B_HOME;
    if (n->stepmode ? n->steppage > 0u : n->oct < 0)
        o->btn |= 1u << B_OCTDN;
    if (n->stepmode ? n->steppage + 1u < pages_of(n) : n->oct > 0)
        o->btn |= 1u << B_OCTUP;
    o->dim_btn = ((1u << NB) - 1u) & ~o->btn;
    if (nav_home(n)) {                /* the shift layer: mutes, solos, the functions */
        for (i = 0; i < 8u; i++) {
            if (c->seq.mute >> i & 1u)
                o->dim_keys |= 1u << WHITE[i];
            else
                o->keys |= 1u << WHITE[i];
            if (c->seq.solo >> i & 1u)
                o->keys |= 1u << WHITE[8 + i];
        }
        for (i = 0; i <= HK_FILL; i++)
            o->dim_keys |= 1u << BLACK[i];
        if (c->seq.fill)
            o->keys |= 1u << BLACK[HK_FILL];
        return;
    }
    if (n->stepmode) {
        uint32_t ph = c->seq.tp.playing ? seq_track_step(&c->seq, n->track) : 0xFFu;
        for (i = 0; i < 16u; i++) {
            uint32_t s = n->steppage * GROOVE_PAGE_STEPS + i;
            if (s >= len)
                continue;
            if (s == ph || (n->held >> i & 1u))
                o->keys |= 1u << WHITE[i];
            else if (pattern_step_c(p, lane, s)->flags & SF_TRIG)
                o->dim_keys |= 1u << WHITE[i];
        }
    }
    if (is_kit(n)) {                  /* the sounds: the selected one bright, the ones with trigs here dim */
        uint32_t l0 = project_lane0(c->prj, n->track), s, k;
        for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
            if (s == n->sound[n->track]) {
                o->keys |= 1u << BLACK[s];
                continue;
            }
            for (k = 0; k < 16u; k++)
                if (pattern_step_c(p, l0 + s, n->steppage * GROOVE_PAGE_STEPS + k)->flags & SF_TRIG) {
                    o->dim_keys |= 1u << BLACK[s];
                    break;
                }
        }
    }
    if (!n->stepmode)
        o->keys |= n->keys;           /* the keys being played */
}
