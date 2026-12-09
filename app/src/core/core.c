/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "core.h"
#include "../seq/udefs.h"
#include "fastmath.h"
#include "../voice/chain.h"
#include "../seq/live.h"
#include "../engines/strings.h"   /* (STR_MODE: rel_locks) */

/* ------------------------------------------------------------ parameters --- */
static const param_def_t MIX_PARAMS[] = {
    /* (the names are what the screen says, never stored: LEVEL was VOL, the sends SEND A / SEND B until 0.3.11: named
     * by where they go, the MIXER page's rows) */
    {"LEVEL", 0, 127, 100, PF_INT, PC_LIN, 7, 0, 0, 0.0f, 0.0f},
    {"PAN", -50, 50, 0, PF_PAN, PC_LIN, 10, 0, 0, 0.0f, 0.0f},
    {"DLY SEND", 0, 127, 0, PF_INT, PC_LIN, 91, 0, 0, 0.0f, 0.0f},
    {"REV SEND", 0, 127, 0, PF_INT, PC_LIN, 93, 0, 0, 0.0f, 0.0f},
};
static const param_def_t KIT_PARAMS[] = {
    {"MODEL", 0, DRUM_COUNT - 1, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK, DRUM_NAMES, 0.0f, 0.0f},
    {"LEVEL", 0, 127, 100, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"PAN", -50, 50, 0, PF_PAN, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"DLY SEND", 0, 127, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"REV SEND", 0, 127, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
};

void core_register_params(void)
{
    params_reset();
    engine_register_params();
    chain_register();
    fx_register_params();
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
uint32_t core_lock(core_t *c) { return L(c); }
void core_unlock(core_t *c, uint32_t f) { U(c, f); }

/* ---- the patterns' sound sets (0.4.0, seq/sset.h; docs/DESIGN.md § The pattern's sounds) ---- */
/* the staging head and the default set: one machine a process (the app's, a tool's, the tests' fixture) */
static uint32_t grv_sets[2][(SSET_HEAD + 3u) / 4u];

/* the player's defaults (0.4.1, seq/udefs.h; docs/DESIGN.md § Player defaults): the device's, not a project's, so
 * beside the default set and not in core_t (a load builds the core again). rec: the record as fixed; set: its sound
 * set packed against the default set, as a pattern's (slen 0: the default set itself), made once when the record
 * arrives and put on a head where a pattern never used takes its sounds: no third head */
#define UD_SET_MAX 640u
static struct {
    uint8_t on, rec[UDEFS_BYTES];
    uint16_t slen;
    uint8_t set[UD_SET_MAX];
} grv_ud;

static void ud_set(const core_t *c, project_t *w)
{
    sset_unpack(w, c->defs, grv_ud.set, grv_ud.slen, 0);
}

static int ud_is(const core_t *c, const project_t *w)
{
    return grv_ud.slen ? sset_same(w, c->defs, grv_ud.set, grv_ud.slen) : sset_equal(w, c->defs);
}

/* a pattern never used, as it starts (after pattern_clear): the player's LEN, and their time signature where the
 * stock 4/4 stood before (sig) */
static void ud_pat(pattern_t *p, int sig)
{
    if (grv_ud.on)
        udefs_pattern(grv_ud.rec, p, sig);
}

/* 1: the pattern holds nothing: no steps, and its tracks as long as a pattern never used has them */
static int ud_blank(const pattern_t *p)
{
    return grv_ud.on && grv_ud.rec[UD_LEN] != 16u ? pattern_blank_len(p, grv_ud.rec[UD_LEN]) : pattern_blank(p);
}

const uint8_t *core_udefs(void) { return grv_ud.on ? grv_ud.rec : 0; }

int core_udefs_put(core_t *c, const uint8_t *rec)
{
    uint32_t i;
    int n;
    if (!rec) {
        grv_ud.on = 0;
        grv_ud.slen = 0;
        return 0;
    }
    if (c->stage_on || c->pat_queued != CORE_NONE)
        return -1;                    /* (the stage holds a queued pattern's sounds) */
    for (i = 0; i < UDEFS_BYTES; i++)
        grv_ud.rec[i] = rec[i];
    grv_ud.on = 0;
    grv_ud.slen = 0;
    if (udefs_fix(grv_ud.rec) < 0)
        return -2;
    sset_copy(c->stage, c->defs);     /* (the stage: nothing is queued, the render leaves it alone) */
    udefs_set(grv_ud.rec, c->stage);
    n = sset_pack(c->stage, c->defs, grv_ud.set, UD_SET_MAX);
    if (n < 0)
        return -2;                    /* (never: twelve engines changed pack to less: tests/unit/test_udefs.c) */
    grv_ud.slen = (uint16_t)n;
    grv_ud.on = 1;
    return 0;
}

static const uint8_t *entry(const core_t *c, uint32_t idx, sentry_t *e)
{
    uint32_t len;
    return sset_bank_entry(c->prj, idx, &len, e);
}

static int unpack_into(core_t *c, pattern_t *p, uint32_t idx)
{
    sentry_t e;
    const uint8_t *b = entry(c, idx, &e);
    uint32_t f;
    int r;
    f = L(c);
    r = pattern_unpack(p, b, e.plen);
    U(c, f);
    return r;
}

/* entry idx's sounds into the head w: 1; 0: it has none of its own (a pattern from before 0.4.0: w untouched). A
 * reference to a pattern that holds no set, or a set that does not read: the default set */
static int set_of(const core_t *c, uint32_t idx, project_t *w)
{
    sentry_t e;
    const uint8_t *b = entry(c, idx, &e);
    int never = !c->prj->bank_len[idx];
    if (e.kind == SSK_NONE)
        return 0;
    if (e.kind == SSK_REF) {
        b = entry(c, e.ref, &e);
        if (e.kind != SSK_LIT)
            e.kind = SSK_DEFAULT;
    }
    if (e.kind == SSK_LIT)
        sset_unpack(w, c->defs, b + e.plen, e.slen, 1);
    else if (never && grv_ud.on)      /* (0.4.1) a pattern never used: the player's defaults. One that holds steps
                                       * and names the default set means the stock one, on any device */
        ud_set(c, w);
    else
        sset_copy(w, c->defs);
    return 1;
}

uint32_t core_set_kind(const core_t *c, uint32_t idx, uint32_t *bytes, uint32_t *ref)
{
    sentry_t e;
    uint32_t len;
    project_bank_get(c->prj, idx, &len);
    entry(c, idx, &e);
    if (bytes)
        *bytes = len - e.plen;
    if (ref)
        *ref = e.ref;
    return e.kind;
}

static int midi_track(const core_t *c, uint32_t t);
__attribute__((noinline)) static void notes_end(core_t *c, uint32_t t, int midi);

/* The working set replaced whole (the render's, or with it held off): set_before, the change, set_after. OUT is the
 * project's, but it follows a track that became a MIDI engine or stopped being one, as a change of engine by hand
 * does (project_set_engine); the notes sounding on the side a track left end there (core_set_route); the pattern's
 * tempo is the transport's from here */
typedef struct { uint16_t mt, me; } set_was_t;

__attribute__((noinline)) static void set_before(const core_t *c, set_was_t *w)
{
    uint32_t t;
    w->mt = w->me = 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        w->mt = (uint16_t)(w->mt | (uint32_t)midi_track(c, t) << t);
        w->me = (uint16_t)(w->me | (uint32_t)(c->prj->trk[t].engine == ENG_MIDI) << t);
    }
}

__attribute__((noinline)) static void set_after(core_t *c, const set_was_t *w)
{
    project_t *P = c->prj;
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        uint32_t me = P->trk[t].engine == ENG_MIDI;
        if (me != (w->me >> t & 1u))
            P->trk[t].route = (uint8_t)(me ? ROUTE_MIDI : ROUTE_INT);
        if ((uint32_t)midi_track(c, t) != (w->mt >> t & 1u))
            notes_end(c, t, (int)(w->mt >> t & 1u));
    }
    transport_set_bpm(&c->seq.tp, P->bpm);
}

/* the staged set and the working one change places */
/* (out of line: the render's hand-over and the main loop's calls share it; inlined, the size pass would build
 * the two differently: tools/check_size_pass.sh) */
__attribute__((noinline)) static void sets_land(core_t *c)
{
    set_was_t w;
    set_before(c, &w);
    sset_swap(c->prj, c->stage);
    set_after(c, &w);
    c->stage_on = 0;
}

static int sets_took(const core_t *c)
{
    return c->stage_on && c->seq.queue_on && c->seq.queue_done == c->seq.queue_gen;
}

/* render, each block after the sequencer: the queued pattern took over (seq.c process_step, half a 16th ahead of its
 * first step) and that step sounds in this block, or the transport stopped meanwhile: its sounds now. Before the
 * split and the second core's job: nothing renders while the set changes */
__attribute__((noinline)) static void sets_take(core_t *c)
{
    if (sets_took(c) && !c->set_hold && !(c->seq.tp.playing && c->seq.now_slot != c->seq.cur))
        sets_land(c);
}

void core_sets_take(core_t *c) { sets_take(c); }

/* main loop, before anything that works on the pattern and its sounds as one (a pick, a copy, a paste, a change of
 * engine): a pattern that took over and waits for its first step to bring its sounds gets them now */
static void sets_sync(core_t *c)
{
    uint32_t f;
    if (!sets_took(c))
        return;
    f = L(c);
    if (sets_took(c))
        sets_land(c);
    U(c, f);
}

/* bytes in[0..len) (a clipboard's or an undo's set; none: the default set) as the working set, the render held off */
static void set_put(core_t *c, const uint8_t *in, uint32_t len)
{
    set_was_t w;
    set_before(c, &w);
    sset_unpack(c->prj, c->defs, in, len, 0);
    set_after(c, &w);
    c->set_gen = (uint8_t)(c->set_gen + 1u);
}

static void bank_rev(uint8_t *b, uint32_t i, uint32_t j)
{
    for (; i + 1u < j; i++, j--) {
        uint8_t t = b[i];
        b[i] = b[j - 1u];
        b[j - 1u] = t;
    }
}

/* the bank's bytes [a, m) and [m, z) change places, in place */
static void bank_rot(uint8_t *b, uint32_t a, uint32_t m, uint32_t z)
{
    bank_rev(b, a, m);
    bank_rev(b, m, z);
    bank_rev(b, a, z);
}

/* Entry idx holds its set written out and that set is about to change or go: the first pattern that names it takes
 * the bytes over (moved inside the bank: no room needed, not a byte more or fewer), idx and every other pattern that
 * named it now name that one. Every pattern keeps the sounds it had */
static void set_hand_on(core_t *c, uint32_t idx)
{
    project_t *P = c->prj;
    sentry_t e, o;
    const uint8_t *bi = entry(c, idx, &e), *br = 0;
    uint32_t r, j, oi, orr, li, lr, x;
    if (e.kind != SSK_LIT)
        return;
    for (r = 0; r < GROOVE_PATTERNS; r++) {
        br = entry(c, r, &o);
        if (r != idx && o.kind == SSK_REF && o.ref == idx)
            break;
    }
    if (r == GROOVE_PATTERNS)
        return;
    oi = (uint32_t)(bi - P->bank), orr = (uint32_t)(br - P->bank);
    li = P->bank_len[idx], lr = P->bank_len[r];
    x = e.slen + 3u;                  /* the set and the three bytes behind it */
    if (orr > oi) {
        bank_rot(P->bank, oi + e.plen, oi + li, orr + lr - 1u);      /* the set to just before r's last byte */
        bank_rot(P->bank, oi + e.plen, orr + lr - 1u, orr + lr);     /* .. and that byte back to idx's end */
        P->bank[oi + e.plen] = (uint8_t)r;
    } else {
        bank_rot(P->bank, orr + lr - 1u, oi + e.plen, oi + li);      /* the set to where r's last byte was */
        bank_rot(P->bank, orr + lr - 1u + x, orr + lr + x, oi + li); /* .. and that byte on to idx's end */
        P->bank[oi + li - 1u] = (uint8_t)r;
    }
    P->bank_len[idx] = (uint16_t)(e.plen + 1u);
    P->bank_len[r] = (uint16_t)(lr - 1u + x);
    for (j = 0; j < GROOVE_PATTERNS; j++) {
        const uint8_t *b = entry(c, j, &o);
        if (j != r && j != idx && o.kind == SSK_REF && o.ref == idx)
            P->bank[(uint32_t)(b - P->bank) + P->bank_len[j] - 1u] = (uint8_t)r;
    }
}

/* another pattern that holds, written out, the set these slen bytes are (w NULL: the bytes at lit; else w packed):
 * its index, GROOVE_PATTERNS none */
static uint32_t set_find(const core_t *c, uint32_t but, const project_t *w, const uint8_t *lit, uint32_t slen)
{
    uint32_t j, k;
    for (j = 0; j < GROOVE_PATTERNS; j++) {
        sentry_t o;
        const uint8_t *b = entry(c, j, &o);
        if (j == but || o.kind != SSK_LIT || o.slen != slen)
            continue;
        if (w) {
            if (sset_same(w, c->defs, b + o.plen, slen))
                return j;
            continue;
        }
        for (k = 0; k < slen && b[o.plen + k] == lit[k]; k++)
            ;
        if (k == slen)
            return j;
    }
    return GROOVE_PATTERNS;
}

static void set_tail(uint8_t *at, uint32_t slen)
{
    at[0] = (uint8_t)(slen & 0xFFu);
    at[1] = (uint8_t)(slen >> 8);
    at[2] = SSET_T_LIT;
}

/* A project from before 0.4.0 had one sound set, and its bank's patterns (SSK_NONE) none of their own: each gets
 * that set, which the working one still is: the first holds it written out, the others name that pattern (a byte
 * each), so the song plays as it did and each pattern's sounds are its own from here. All or none: 0 done; -1 the
 * bank has no room (a bank filled to its end by an older firmware). They then stay as they are, play with the sounds
 * at hand as they always did, and are written as that firmware's until there is room (c->legacy) */
static int sets_migrate(core_t *c)
{
    project_t *P = c->prj;
    uint32_t i, n = 0, slen, first = GROOVE_PATTERNS;
    sentry_t e;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *b = entry(c, i, &e);
        n += e.kind == SSK_NONE && b[2] == PATTERN_LEGACY;
    }
    c->legacy = (uint8_t)(n != 0u);
    if (!n)
        return 0;
    slen = (uint32_t)sset_size(P, c->defs);
    if (n + (slen ? slen + 2u : 0u) > GROOVE_BANK_BYTES - project_bank_used(P))
        return -1;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *b = entry(c, i, &e);
        uint32_t len = P->bank_len[i];
        uint8_t *at;
        if (e.kind != SSK_NONE || b[2] != PATTERN_LEGACY)
            continue;
        if (len <= PATTERN_PACK_EMPTY) {   /* (an empty pattern some old path kept bytes for: an empty one) */
            project_bank_resize(P, i, 0, &at);
        } else if (slen && first == GROOVE_PATTERNS) {
            if (project_bank_resize(P, i, len + slen + 3u, &at))
                break;                /* (never: counted above) */
            sset_pack(P, c->defs, at + len, slen);
            set_tail(at + len + slen, slen);
            at[2] = (uint8_t)PATTERN_VERSION;
            first = i;
        } else {
            if (project_bank_resize(P, i, len + 1u, &at))
                break;
            at[len] = (uint8_t)(slen ? first : SSET_T_DEFAULT);
            at[2] = (uint8_t)PATTERN_VERSION;
        }
    }
    c->legacy = 0;
    return 0;
}

/* ---- the releases of a project from before 0.5.0 (engines/engine.h engine_damp; docs/DESIGN.md § Per-track voice
 * chain) ---- */
/* the locks of a pattern's track on lane (its values before, o; the REL it has now, rel) moved: on each step with a
 * lock on the amp REL or the old knob, the REL that plays that step's release (the step's values: its locks, else
 * the track's), the old knob's lock gone. A step whose STRINGS MODE is locked loses its REL lock: whether its note
 * was plucked is the lock's. The locks that changed */
static uint32_t rel_locks(core_t *c, pattern_t *pt, const track_t *o, uint32_t lane, int32_t rel)
{
    uint32_t st, ch = 0, f;
    engine_damp_t d;
    if (o->engine == ENG_KIT || !engine_damp(o->engine, o->p, &d))
        return 0;
    f = L(c);
    for (st = 0; st < GROOVE_MAX_STEPS; st++) {
        int ir = pattern_lock_find(pt, lane, st, PID_AENV + CH_REL), io = -1, ic;
        int32_t ra, to, cv, r;
        if (d.old)
            io = pattern_lock_find(pt, lane, st, PID_ENGINE + d.slot);
        if (ir < 0 && io < 0)
            continue;
        ch++;
        if (!d.old && pattern_lock_find(pt, lane, st, PID_ENGINE + STR_MODE) >= 0) {
            pattern_lock_clear(pt, lane, st, PID_AENV + CH_REL);
            c->rel_dropped++;
            continue;
        }
        ra = ir >= 0 ? lock_value(pt->lock[ir]) : o->p[PID_AENV + CH_REL];
        to = io >= 0 ? lock_value(pt->lock[io]) : d.old ? o->p[PID_ENGINE + d.slot] : 0;
        ic = pattern_lock_find(pt, lane, st, PID_AENV + CH_DCRV);
        cv = ic >= 0 ? lock_value(pt->lock[ic]) : o->p[PID_AENV + CH_DCRV];
        r = engine_rel_match(&d, params_phys(&CH_AENV[CH_REL], params_clamp(&CH_AENV[CH_REL], ra)),
                             d.old ? params_phys(d.old, params_clamp(d.old, to)) : d.t_def,
                             (float)params_clamp(&CH_AENV[CH_DCRV], cv));
        if (io >= 0)
            pattern_lock_clear(pt, lane, st, PID_ENGINE + d.slot);
        if (r == rel)
            pattern_lock_clear(pt, lane, st, PID_AENV + CH_REL);   /* (the track's own now: no lock needed) */
        else
            pattern_lock_set(pt, lane, st, PID_AENV + CH_REL, r);   /* (never full: one went for it, or it was there) */
        c->rel_moved++;
    }
    U(c, f);
    return ch;
}

static int commit_from(core_t *c, const pattern_t *pat, uint32_t idx, const project_t *w);

/* a lock of a track that left the retired engine (seq/project.h project_retired_id) */
static int32_t retired_lock(void *ctx, uint32_t id, int32_t *v)
{
    (void)ctx;
    return project_retired_id(id, v);
}

static uint32_t retired_mask(const project_t *w)
{
    uint32_t t, m = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        m |= (uint32_t)(w->trk[t].engine == ENG_RETIRED14) << t;
    return m;
}

/* pattern idx's own sounds as the bank holds them (none moved): its tracks on the retired engine, a bit each */
static uint32_t retired_of(const core_t *c, uint32_t idx, project_t *w)
{
    sentry_t e;
    const uint8_t *b = entry(c, idx, &e);
    if (e.kind == SSK_REF)
        b = entry(c, e.ref, &e);
    if (e.kind != SSK_LIT || sset_unpack(w, c->defs, b + e.plen, e.slen, 0))
        return 0;                     /* (a stock or a player's default set: no such track) */
    return retired_mask(w);
}

/* A project from before 0.5.2 (projfile_read's chain.mig): every pattern's sounds and locks, then the working set,
 * moved. PRJ_MIG_RETIRED (0.5.2): a track on the retired engine id 14 goes to VA (seq/project.h project_retired),
 * its locks on that engine's knobs with it (project_retired_id: OCT to VA's, the others gone). PRJ_MIG_REL (0.5.0):
 * the releases carried to the amp REL (project_rel_track, rel_locks). Each pattern is written back as it was written
 * (its sounds written out, named or the default: commit_from). Stopped, at a load: the spare slot is the scratch, the
 * stage the pattern's sounds. A pattern the bank has no room for stays as it was (its release plays a little
 * differently; its sounds move as they are read, sset_unpack, its locks on the retired engine's knobs stay) */
static void old_migrate(core_t *c)
{
    project_t *P = c->prj, *w = c->stage;
    pattern_t *s = c->slot[1];
    uint32_t i, t, mig = P->chain.mig;
    c->rel_moved = c->rel_dropped = 0;
    if (!mig) {
        project_retired(P);           /* (none in a file of this version: one the editor wrote, say) */
        return;
    }
    P->chain.mig = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t ch = 0, rt = 0;
        int own;
        if (!P->bank_len[i] || unpack_into(c, s, i))
            continue;                 /* (never used: the default sounds, no locks) */
        if (mig & PRJ_MIG_RETIRED)
            rt = retired_of(c, i, w);
        own = set_of(c, i, w);        /* (its tracks on VA now: sset_unpack) */
        if (!own) {                   /* (a pattern from before 0.4.0: the working set's sounds, not yet moved) */
            sset_copy(w, P);
            rt = (mig & PRJ_MIG_RETIRED) ? retired_mask(w) : 0u;
            project_retired(w);
        }
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (rt >> t & 1u)
                ch += 1u + pattern_lock_map(s, project_track_lane(w, t, 0), retired_lock, 0);
        for (t = 0; (mig & PRJ_MIG_REL) && t < GROOVE_TRACKS; t++) {
            track_t o = w->trk[t];
            ch += (uint32_t)project_rel_track(w, t);
            ch += rel_locks(c, s, &o, project_track_lane(w, t, 0), w->trk[t].p[PID_AENV + CH_REL]);
        }
        if (ch)
            commit_from(c, s, i, own ? w : 0);
    }
    pattern_clear(s);
    project_retired(P);               /* the working set: the playing pattern's sounds */
    for (t = 0; (mig & PRJ_MIG_REL) && t < GROOVE_TRACKS; t++)
        project_rel_track(P, t);
    if (unpack_into(c, c->slot[0], c->pat_cur))   /* (its locks as the bank now holds them) */
        pattern_clear(c->slot[0]);
}

/* before pattern idx is picked or queued: 0 go on; -1 the bank still holds patterns from before 0.4.0 with no room
 * to give them sounds, and idx is not one of them (its own sounds would replace the one set they all play with) */
static int sets_ready(core_t *c, uint32_t idx)
{
    sentry_t e;
    if (!c->legacy || !sets_migrate(c))
        return 0;
    entry(c, idx, &e);
    return e.kind == SSK_NONE ? 0 : -1;
}

/* ---- MUTES PATTERN (docs/DESIGN.md § Mutes): the playing pattern's own mutes are what is wanted ---- */
static uint16_t *pat_mutes(pattern_t *p, uint32_t k) { return k ? &p->kmute[k - 1u] : &p->mute; }

/* a pattern took over with its own mutes (seq.c mutes_take): what plays now is that pattern's and what is wanted,
 * with nothing waiting; the pattern left keeps what it ended with (a change that waited never sounded there). The
 * render lands nothing on these words until mseen follows. Before anything reads or writes want */
static void mutes_sync(core_t *c)
{
    seq_t *s = &c->seq;
    uint32_t k, f;
    if (s->mtake == s->mseen)
        return;
    f = L(c);
    {
        pattern_t *now = core_pat(c), *old = c->slot[(s->cur ^ 1u) & 1u];
        for (k = 0; k < SM_PAT_N; k++) {
            uint32_t w = SM_PAT_W(k);
            *pat_mutes(old, k) = s->mleft[k];
            *pat_mutes(now, k) = s->on[w];
            s->want[w] = s->on[w];
            s->at_bar[w] = s->at_pat[w] = 0;
        }
        s->mseen = s->mtake;
    }
    U(c, f);
}

/* the playing pattern's own mutes as what is wanted, at once (a pick while stopped, a paste, CLEAR PATTERN, an UNDO
 * of those): the change first, then its timing off */
static void mutes_from_pat(core_t *c)
{
    uint32_t k;
    mutes_sync(c);
    if (c->prj->mutes != MM_PATTERN)
        return;
    for (k = 0; k < SM_PAT_N; k++) {
        uint32_t w = SM_PAT_W(k);
        c->seq.want[w] = *pat_mutes(core_pat(c), k);
        c->seq.at_bar[w] = c->seq.at_pat[w] = 0;
    }
}

/* .. and word w of what is wanted into the playing pattern (a tap) */
static void mutes_to_pat(core_t *c, uint32_t w)
{
    if (c->prj->mutes == MM_PATTERN && SM_PAT(w))
        *pat_mutes(core_pat(c), w == SM_MUTE ? 0u : w - SM_KMUTE + 1u) = c->seq.want[w];
}

void core_set_mutes(core_t *c, uint32_t mode)
{
    uint32_t k, f;
    mutes_sync(c);
    mode = mode == MM_PATTERN ? MM_PATTERN : MM_PROJECT;
    if (mode == c->prj->mutes)
        return;
    f = L(c);
    if (mode == MM_PATTERN)           /* the mutes on now: the playing pattern's from here on */
        for (k = 0; k < SM_PAT_N; k++)
            *pat_mutes(core_pat(c), k) = c->seq.want[SM_PAT_W(k)];
    c->prj->mutes = (uint8_t)mode;    /* (to PROJECT: what is wanted stays; the patterns keep theirs, unread) */
    U(c, f);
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
    c->ev = c->seq.q;                 /* (never NULL: blk_ev is 0 until the first block) */
    vpool_init(&c->vp, &c->seq);
    gov_init(&c->gov);
    for (i = 0; i < FXP_COUNT; i++)
        c->sfx_at[i] = 0xFF;
    for (i = 0; i < GROOVE_TRACKS * CORE_MNOTES * 2u; i++)
        (&c->mnote[0][0][0])[i] = 0xFF;
    for (i = 0; i < GROOVE_TRACKS; i++) {
        c->mbend[i] = 8192u;          /* (a receiver starts centred) */
        c->mchan[i] = 0xFF;
    }
    pattern_clear(b);
    c->stage = (project_t *)(void *)grv_sets[0];
    c->defs = (project_t *)(void *)grv_sets[1];
    for (i = 0; i < SSET_HEAD; i++)
        ((uint8_t *)c->stage)[i] = ((uint8_t *)c->defs)[i] = 0;
    project_set_defaults(c->defs);
    {
        sentry_t e;
        for (i = 0; i < GROOVE_PATTERNS; i++) {
            const uint8_t *bk = entry(c, i, &e);
            c->legacy |= (uint8_t)(e.kind == SSK_NONE && bk[2] == PATTERN_LEGACY);
        }
    }
    c->pat_cur = prj->pattern < GROOVE_PATTERNS ? prj->pattern : 0u;
    c->pat_queued = CORE_NONE;
    c->chain_pos = c->chain_to = CORE_NONE;
    c->pc_at = c->pat_cur;            /* (a start, a load: the pattern it opens on is not announced) */
    c->rec_lane = CORE_NONE;
    c->cpu_mode = c->pmode = CORE_CPU_LOWLAT;   /* (the app sets the device's setting: POWER unless chosen) */
    if (unpack_into(c, a, c->pat_cur))
        pattern_clear(a);
    if (!prj->bank_len[c->pat_cur] && grv_ud.on && ud_is(c, prj))
        ud_pat(a, 1);                 /* (a pattern never used, saved with the player's sounds: their LEN and time
                                       * signature too. A new project gets them from core_udefs_new) */
}

void core_udefs_new(core_t *c)
{
    set_was_t w;
    uint32_t f;
    if (!grv_ud.on)
        return;
    f = L(c);
    udefs_project(grv_ud.rec, c->prj);
    set_before(c, &w);
    ud_set(c, c->prj);
    set_after(c, &w);
    ud_pat(core_pat(c), 1);
    U(c, f);
    c->set_gen = (uint8_t)(c->set_gen + 1u);
}

/* a phrase step of the starter: the step, its length in steps, velocity, up to 6 notes (0: none) */
typedef struct { uint8_t step, len, vel, n[GROOVE_CHORD]; } demo_step_t;

static void demo_phrase(core_t *c, uint32_t t, uint32_t engine, const demo_step_t *d, uint32_t n)
{
    pattern_t *p = core_pat(c);
    uint32_t i, k;
    if (c->prj->trk[t].engine != engine || project_is_kit(c->prj, t))
        return;
    for (i = 0; i < n; i++) {
        step_t *st = pattern_step(p, t, d[i].step);
        uint8_t *nt = pattern_notes(p, t, d[i].step);
        uint32_t len = (uint32_t)d[i].len * STEP_LEN_UNIT;
        core_step_toggle(c, t, t, d[i].step, d[i].vel);
        for (k = 0; k < GROOVE_CHORD; k++)
            nt[k] = d[i].n[k] ? d[i].n[k] : GROOVE_NOTE_NONE;
        st->len = (uint8_t)(len > STEP_LEN_MAX ? STEP_LEN_MAX : len);
    }
}

void core_reload(core_t *c)
{
    project_t *prj = c->prj;
    pattern_t *a = c->slot[0], *b = c->slot[1];
    uint8_t *undo = c->undo, *clip = c->clip;
    core_hooks_t hk = c->hk;
    void *fxmem = c->fxmem;
    uint32_t fxbytes = c->fxbytes;
    mix_bufs_t *bufs = c->bufs;
    gov_t gov = c->gov;               /* (the chip is the same after a load: its correction stays) */
    uint8_t mode = c->cpu_mode;       /* (the device's setting, not the project's) */
    uint8_t valve = c->vlv.on;        /* (the app's: armed on the device) */
    uint16_t hold = c->mq.hold;       /* (the app's: the output path) */
    int8_t ofs = c->clk_ofs;          /* (the device's setting) */
    uint8_t prg = c->prg;             /* (the device's setting) */
    core_midi_flush(c);               /* (what MIDI out still held: a note-off must not go with the old core) */
    project_bank_repack(prj, b);      /* (an older firmware's patterns as this one's: the bank shrinks; b is
                                       * cleared by core_init next) */
    {   /* .. and the MIDI tracks' notes still sounding out there (a key held over a LOAD, NEW or CLEAR: its release
         * finds another project): their note-offs now, to the notes and the channel they went out on */
        uint32_t t, k;
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (k = 0; k < CORE_MNOTES; k++)
                if (c->mnote[t][k][0] != 0xFFu && c->mchan[t] != 0xFFu && hk.midi)
                    hk.midi(0x08u | (0x80u | c->mchan[t]) << 8 | (uint32_t)(c->mnote[t][k][1] & 127u) << 16);
    }
    core_init(c, prj, a, b, undo, clip, &hk);
    c->gov = gov;
    c->cpu_mode = mode;
    c->vlv.on = valve;
    c->mq.hold = hold;
    c->clk_ofs = ofs;
    c->prg = prg;
    core_attach(c, fxmem, fxbytes, bufs);
    sets_migrate(c);                  /* (a project from before 0.4.0: its one sound set to each of its patterns) */
    old_migrate(c);                   /* (a project from before 0.5.2: the retired engine's tracks to VA; from
                                       * before 0.5.0: the releases to the amp REL) */
    {   /* the saved mutes and solos, as they play (stopped: nothing waits) */
        uint32_t i;
        uint16_t m[SM_N];
        m[SM_MUTE] = prj->mute;
        m[SM_SOLO] = prj->solo;
        for (i = 0; i < GROOVE_KIT_SLOTS; i++) {
            m[SM_KMUTE + i] = prj->perf.kmute[i];
            m[SM_KSOLO + i] = prj->perf.ksolo[i];
        }
        if (prj->mutes == MM_PATTERN)   /* (.. the playing pattern's own) */
            for (i = 0; i < SM_PAT_N; i++)
                m[SM_PAT_W(i)] = *pat_mutes(core_pat(c), i);
        for (i = 0; i < SM_N; i++)
            c->seq.want[i] = c->seq.on[i] = c->seq.shown[i] = m[i];
    }
}

void core_attach(core_t *c, void *fxmem, uint32_t bytes, mix_bufs_t *bufs)
{
    c->fxmem = fxmem;
    c->fxbytes = bytes;
    c->bufs = bufs;
    mix_init(c);
}

void core_overload(core_t *c) { c->mix.overload = 1; }

/* ------------------------------------------------------ LFO destinations --- */
const char *const CORE_DEST_GROUPS[CD_GROUPS] = {"TRACK", "ENGINE", "FILTER", "F ENV", "AMP ENV", "LFO 1", "LFO 2",
                                                 "LFO 3", "INSERT 1", "INSERT 2", "MIXER", "DRUM", "KIT"};

uint32_t core_dest_group(uint32_t id)
{
    uint32_t g = params_group(id);
    return g == PG_TRACK ? CD_TRACK : g < PG_TRACK ? g + 1u : g;
}

int core_dest_ok(const project_t *p, uint32_t track, uint32_t sound, int32_t id)
{
    param_sel_t sel;
    const param_def_t *d;
    if (id < 0 || id >= (int32_t)PID_COUNT || (PID_IS_KIT(id) && !project_is_kit(p, track))
        || ((uint32_t)id < 16u && p->trk[GROOVE_TRK(track)].engine == ENG_MIDI))   /* (MIDI's own ids: the test voice's) */
        return 0;
    sel = project_sel(p, track, sound);
    d = params_def(&sel, (uint32_t)id);
    return d && !(d->flags & (PF_NOLOCK | PF_NOMOD));
}

uint32_t core_dests(const project_t *p, uint32_t track, uint32_t sound, uint8_t *ids)
{
    static const uint8_t FIRST[4] = {PID_PITCH, PID_FINE, PID_RATE, PID_GRIT};   /* the tuning first */
    uint32_t n = 0, i, id;
    for (i = 0; i < 4u; i++)
        if (core_dest_ok(p, track, sound, FIRST[i]))
            ids[n++] = FIRST[i];
    for (id = PID_TRACK; id < PID_TRACK_COUNT; id++)
        if (id != PID_PITCH && id != PID_FINE && id != PID_RATE && id != PID_GRIT && core_dest_ok(p, track, sound, (int32_t)id))
            ids[n++] = (uint8_t)id;
    for (id = 0; id < PID_COUNT; id++)
        if ((id < PID_TRACK || id >= PID_TRACK_COUNT) && core_dest_ok(p, track, sound, (int32_t)id))
            ids[n++] = (uint8_t)id;
    return n;
}

/* An engine or an insert type changed (docs/DESIGN.md § Per-track voice chain): every LFO DEST and p-lock of the
 * track on an id the change took away moves to the new table's parameter of the same name (TONE -> TONE; an
 * engine's or a drum's PITCH or TUNE with no namesake -> the track's PITCH), its value carried by its place in the
 * range (unless the ranges agree), else the DEST turns OFF and the lock goes */
typedef struct {
    param_sel_t o, n;                 /* the track's selectors before and after (sound 1's for the DRUM ids) */
    uint8_t okit, nkit, ins, midi;    /* ins: 0 an engine change, 1 / 2 that insert slot's type; midi: now ENG_MIDI */
} remap_t;

static int same_name(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; a[i] == b[i]; i++)
        if (!a[i])
            return 1;
    return 0;
}

static const param_def_t *rdef(const param_sel_t *s, int kit, int midi, uint32_t id)
{
    const param_def_t *d;
    if ((PID_IS_KIT(id) && !kit) || (id < 16u && midi))
        return 0;
    d = params_def(s, id);
    return d && !(d->flags & PF_NOLOCK) ? d : 0;
}

static int32_t rvalue(const param_def_t *d, const param_def_t *e, int32_t v)
{
    if ((d->min == e->min && d->max == e->max) || (d->fmt == PF_ST && e->fmt == PF_ST))
        return params_clamp(e, v);
    return e->min + (int32_t)(params_unit(d, v) * (float)(e->max - e->min) + 0.5f);
}

static int32_t remap_id(void *ctx, uint32_t id, int32_t *v)
{
    const remap_t *x = (const remap_t *)ctx;
    uint32_t g = params_group(id), k;
    const param_def_t *d, *e;
    /* (the TRACK group up to NOTE: PITCH ENV's ATTACK, DECAY and CURVE are no namesakes of an engine's) */
    static const uint8_t SPAN[4][2] = {{PID_ENGINE, 16}, {PID_DRUM, 16}, {PID_TRACK, CH_PE_AMT}, {PID_MIX, 8}};
    if (x->ins ? g != PG_INS1 + x->ins - 1u : g != PG_ENGINE && g != PG_DRUM && g != PG_KIT)
        return (int32_t)id;           /* (not a table the change swapped) */
    d = x->ins ? params_def(&x->o, id) : rdef(&x->o, x->okit, 0, id);
    if (!d)
        return -1;                    /* (already pointing at nothing) */
    e = x->ins ? params_def(&x->n, id) : rdef(&x->n, x->nkit, x->midi, id);
    if (e && same_name(e->name, d->name)) {
        *v = rvalue(d, e, *v);
        return (int32_t)id;
    }
    if (x->ins) {                     /* an insert: its own slot's ids only */
        uint32_t f = params_first(g);
        for (k = f + 1u; k < f + 8u; k++)
            if ((e = params_def(&x->n, k)) != 0 && !(e->flags & PF_NOLOCK) && same_name(e->name, d->name)) {
                *v = rvalue(d, e, *v);
                return (int32_t)k;
            }
        return -1;
    }
    for (g = 0; g < 4u; g++)
        for (k = SPAN[g][0]; k < (uint32_t)(SPAN[g][0] + SPAN[g][1]); k++)
            if ((e = rdef(&x->n, x->nkit, x->midi, k)) != 0 && same_name(e->name, d->name)) {
                *v = rvalue(d, e, *v);
                return (int32_t)k;
            }
    if ((same_name(d->name, "PITCH") || same_name(d->name, "TUNE")) && (e = rdef(&x->n, 0, 0, PID_PITCH)) != 0) {
        *v = rvalue(d, e, *v);
        return PID_PITCH;
    }
    return -1;
}

static int commit_from(core_t *c, const pattern_t *pat, uint32_t idx, const project_t *w);

/* the track's DESTs and its melodic lane's locks in the playing pattern and the queued one (the render held off) */
static void remap_track(core_t *c, uint32_t t, remap_t *x)
{
    project_t *P = c->prj;
    uint32_t k;
    for (k = 0; k < VPOOL_LFOS; k++) {
        int16_t *d = &P->trk[t].p[PID_LFO1 + 8u * k + CH_DEST];
        int32_t v = 0, to;
        if (*d < 0)
            continue;
        to = remap_id(x, (uint32_t)*d, &v);
        *d = (int16_t)(to >= 0 && core_dest_ok(P, t, 0, to) ? to : -1);
    }
    if (pattern_lock_map(core_pat(c), t, remap_id, x))
        c->undo_len = 0;              /* (UNDO would bring the old ids back) */
    if (c->legacy && c->pat_queued != CORE_NONE)   /* (0.4.0: the queued pattern has its own engines, but one from
                                                    * before, which plays with these) */
        pattern_lock_map(c->slot[(c->seq.cur ^ 1u) & 1u], t, remap_id, x);
}

/* .. and every other pattern of the bank, when none is queued (the render running: they are worked on in the spare
 * slot, which it does not read while nothing is queued; core_pick_pattern fills it the same way). A pattern queued
 * meanwhile keeps its stale ids (flagged: the spare is in use).
 * Locks under other ids can take more bytes (the pack writes an id as its rise over the one before: MIDI's three
 * knobs as BASS's are 17 B more on 48 locks), so a remapped pattern may not fit a full bank. dry: nothing is
 * written, the patterns that grow are counted against the bank's room (those that shrink not credited: every commit
 * of the real pass then fits, in any order). 0; -1 no room (dry), a commit refused (never after a dry run's 0) */
static int remap_bank(core_t *c, uint32_t t, remap_t *x, int dry)
{
    project_t *P = c->prj;
    pattern_t *sp = c->slot[(c->seq.cur ^ 1u) & 1u];
    uint32_t i, room = GROOVE_BANK_BYTES - project_bank_used(P);
    int r = 0;
    /* (0.4.0: an engine or insert is the playing pattern's own, and no other pattern's locks move. Only a bank of
     * patterns from before, which all play with this one set, is walked as it always was) */
    if (!c->legacy || c->pat_queued != CORE_NONE)
        return 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len, n;
        const uint8_t *b;
        sentry_t e;
        if (i == c->pat_cur)
            continue;
        b = entry(c, i, &e);
        len = P->bank_len[i];
        if (e.kind != SSK_NONE || len <= PATTERN_PACK_EMPTY || pattern_unpack(sp, b, len)
            || !pattern_lock_map(sp, t, remap_id, x))
            continue;
        if (!dry) {
            r |= commit_from(c, sp, i, 0);
            continue;
        }
        n = (uint32_t)pattern_packed_size(sp);
        if (n > len && n - len > room) {
            r = -1;
            break;
        }
        room -= n > len ? n - len : 0u;
    }
    pattern_clear(sp);
    return r;
}

static void remap_begin(const core_t *c, uint32_t t, remap_t *x, uint32_t ins)
{
    x->o = project_sel(c->prj, t, 0);
    x->okit = (uint8_t)project_is_kit(c->prj, t);
    x->ins = (uint8_t)ins;
}

/* a change about to be made (x: remap_begin's, and n, nkit, midi as the change will leave them): -1 when the bank
 * has no room for its other patterns' locks under the new ids. Nothing is changed either way */
static int remap_fits(core_t *c, uint32_t t, remap_t *x) { return remap_bank(c, t, x, 1); }

static void remap_end(core_t *c, uint32_t t, remap_t *x)
{
    x->n = project_sel(c->prj, t, 0);
    x->nkit = (uint8_t)project_is_kit(c->prj, t);
    x->midi = (uint8_t)(c->prj->trk[t].engine == ENG_MIDI);
    remap_track(c, t, x);
}

int core_set_insert(core_t *c, uint32_t track, uint32_t slot, uint32_t type)
{
    uint32_t f, was;
    remap_t x;
    sets_sync(c);
    was = track < GROOVE_TRACKS ? (uint32_t)c->prj->trk[track].p[slot ? PID_INS2 : PID_INS1] : type;
    if (track < GROOVE_TRACKS && type != was) {   /* (the bank's room first: project_set_insert's type) */
        remap_begin(c, track, &x, (slot & 1u) + 1u);
        x.n = x.o;
        x.n.ins[slot ? 1 : 0] = (uint8_t)(type >= FX_INSERT_COUNT ? FX_NONE : type);
        x.nkit = x.okit;
        x.midi = (uint8_t)(c->prj->trk[track].engine == ENG_MIDI);
        if (remap_fits(c, track, &x))
            return -2;
    }
    f = L(c);
    if (track < GROOVE_TRACKS)
        remap_begin(c, track, &x, (slot & 1u) + 1u);
    project_set_insert(c->prj, track, slot, type);
    if (track < GROOVE_TRACKS && type != was)
        remap_end(c, track, &x);
    U(c, f);
    if (track < GROOVE_TRACKS && type != was && remap_bank(c, track, &x, 0))
        c->mem |= CORE_MEM_SAY;       /* (never: checked above) */
    return 0;
}

/* the step a punch-in pressed now goes on: the master length's step playing, the next one past half way */
static uint32_t sfx_pos(const core_t *c)
{
    const pattern_t *p = c->slot[c->seq.now_slot & 1u];
    uint32_t ml = pattern_master_len(p), step = c->seq.now_pstep;
    float spp = seq_spp(&c->seq);
    if ((float)c->seq.now_frames > 0.5f * spp)
        step++;
    return pattern_sfx_step(ml, step);
}

void core_sfx_clear(core_t *c)
{
    uint32_t f = L(c);
    pattern_sfx_clear(core_pat(c));
    U(c, f);
}

static uint32_t sfx_span(const sfx_t *e) { return (e->len + SFX_LEN_UNIT - 1u) / SFX_LEN_UNIT; }   /* steps */

int core_sfx_find(const core_t *c, uint32_t id, uint32_t step)
{
    const pattern_t *p = core_pat((core_t *)c);
    uint32_t s;
    if (id >= FXP_COUNT || step >= GROOVE_MAX_STEPS)
        return -1;
    for (s = step + 1u; s-- > 0u;)    /* (the nearest of id at or before it: a later engage cuts an earlier one) */
        if (p->sfx[s].id == id + 1u)
            return s + sfx_span(&p->sfx[s]) > step ? (int)s : -1;
    return -1;
}

void core_sfx_put(core_t *c, uint32_t step, uint32_t id, uint32_t len, const uint8_t *v)
{
    pattern_t *p = core_pat(c);
    uint32_t f, k, s, end;
    sfx_t *e;
    if (id >= FXP_COUNT || step >= GROOVE_MAX_STEPS)
        return;
    len = len < 1u ? 1u : len > 255u ? 255u : len;
    end = step + (len + SFX_LEN_UNIT - 1u) / SFX_LEN_UNIT;
    f = L(c);
    e = &p->sfx[step];
    for (k = 0; k < FXP_NPAR; k++)
        e->v[k] = v ? v[k] : c->prj->pin[id][k];
    e->len = (uint8_t)len;
    e->id = (uint8_t)(id + 1u);
    for (s = step + 1u; s < end && s < GROOVE_MAX_STEPS; s++)   /* (inside its span: the same one, once) */
        if (p->sfx[s].id == id + 1u)
            p->sfx[s].id = 0;
    U(c, f);
}

void core_sfx_del(core_t *c, uint32_t step)
{
    if (step < GROOVE_MAX_STEPS)
        core_pat(c)->sfx[step].id = 0;   /* (one byte: the render reads id first) */
}

void core_sfx_value(core_t *c, uint32_t step, uint32_t k, int32_t raw)
{
    sfx_t *e;
    const param_def_t *d;
    if (step >= GROOVE_MAX_STEPS || k >= FXP_NPAR)
        return;
    e = &core_pat(c)->sfx[step];
    if (!e->id || e->id > FXP_COUNT || !fxp_has(e->id - 1u, k))
        return;
    d = &FXP_PARAMS[e->id - 1u][k];
    e->v[k] = (uint8_t)(params_clamp(d, raw) - d->min);   /* (one byte: the next engage plays it) */
}

void core_sfx_cover(const core_t *c, uint32_t id, uint32_t step0, uint16_t *mine, uint16_t *other)
{
    const pattern_t *p = core_pat((core_t *)c);
    uint32_t ml = pattern_sfx_len(pattern_master_len(p)), s, t, end;
    *mine = *other = 0;
    for (s = 0; s < ml; s++) {
        const sfx_t *e = &p->sfx[s];
        if (!e->id || e->id > FXP_COUNT)
            continue;
        end = s + sfx_span(e);
        for (t = s + 1u; t < end && t < ml; t++)   /* (cut where the next of its own engages) */
            if (p->sfx[t].id == e->id)
                end = t;
        for (t = s; t < end && t < ml; t++)
            if (t >= step0 && t < step0 + 16u) {
                if (e->id == id + 1u)
                    *mine |= (uint16_t)(1u << (t - step0));
                else
                    *other |= (uint16_t)(1u << (t - step0));
            }
    }
}

void core_punch(core_t *c, uint32_t id, int on, int rec)
{
    uint32_t bit = 1u << id, k;
    if (id >= FXP_COUNT)
        return;
    if (on) {
        c->mix.key_on |= bit;
        fxp_engage(&c->mix.pin, id, c->prj->pin[id]);   /* (the project's values: the knobs') */
        c->sfx_at[id] = 0xFF;
        if (rec && c->seq.tp.playing && !c->seq.counting) {   /* into the lane: the values, its length when let go */
            uint32_t st = sfx_pos(c);
            sfx_t *e = &core_pat(c)->sfx[st];
            e->id = 0;                /* (the render reads id last: a half-written entry never plays) */
            e->len = SFX_LEN_UNIT;
            for (k = 0; k < FXP_NPAR; k++)
                e->v[k] = c->prj->pin[id][k];
            e->id = (uint8_t)(id + 1u);
            c->sfx_at[id] = (uint8_t)st;
            c->sfx_t0[id] = c->seq.frames;
        }
        return;
    }
    fxp_release(&c->mix.pin, id);
    c->mix.key_on &= ~bit;
    if (c->sfx_at[id] != 0xFF) {
        sfx_t *e = &core_pat(c)->sfx[c->sfx_at[id]];
        float spp = seq_spp(&c->seq);
        uint32_t q = (uint32_t)((float)(c->seq.frames - c->sfx_t0[id]) * (float)SFX_LEN_UNIT / fm_maxf(spp, 1.0f)
                                + 0.5f);
        if (e->id == id + 1u) {       /* its length, and the values it ended on (a knob turned while held) */
            e->len = (uint8_t)(q < 1u ? 1u : q > 255u ? 255u : q);
            for (k = 0; k < FXP_NPAR; k++)
                e->v[k] = c->prj->pin[id][k];
        }
        c->sfx_at[id] = 0xFF;
    }
}

void core_pin_value(core_t *c, uint32_t id, uint32_t k, int32_t raw)
{
    const param_def_t *d;
    if (!fxp_has(id, k))
        return;
    d = &FXP_PARAMS[id][k];
    raw = params_clamp(d, raw);
    c->prj->pin[id][k] = (uint8_t)(raw - d->min);
    fxp_set(&c->mix.pin, id, k, (float)raw);   /* live: a punch-in sounding follows (it ramps) */
}

int32_t core_pin_raw(const core_t *c, uint32_t id, uint32_t k)
{
    if (id >= FXP_COUNT || k >= FXP_NPAR)
        return 0;
    return FXP_PARAMS[id][k].min + (int32_t)c->prj->pin[id][k];
}

void core_store_mutes(core_t *c)
{
    uint32_t i;
    mutes_sync(c);
    c->prj->mute = c->seq.want[SM_MUTE];
    c->prj->solo = c->seq.want[SM_SOLO];
    for (i = 0; i < GROOVE_KIT_SLOTS; i++) {
        c->prj->perf.kmute[i] = c->seq.want[SM_KMUTE + i];
        c->prj->perf.ksolo[i] = c->seq.want[SM_KSOLO + i];
    }
}

void core_demo(core_t *c)
{
    /* the first boot: a lo-fi beat. The kit (track 1): kick, snare on 2 and 4, closed hats on the 8ths, the last
     * one open (the next closed hat chokes it); a bass line (2); minor-ninth chords on the keys (3). Phrases wait
     * muted on the VA lead (4), FM2 bells (5), strings pad (6) and brass stabs (7): unmute them (HOME + white) */
    static const uint8_t KICK[] = {0, 7, 10}, SNARE[] = {4, 12};
    static const demo_step_t BASS[] = {{0, 1, 100, {36}}, {3, 1, 100, {36}}, {6, 1, 100, {39}},
                                       {8, 1, 100, {43}}, {10, 1, 100, {41}}, {14, 1, 100, {34}}};
    static const demo_step_t KEYS[] = {{0, 6, 80, {48, 51, 55, 58}}, {8, 6, 76, {53, 56, 60, 63}}};
    static const demo_step_t LEAD[] = {{2, 1, 90, {67}}, {3, 1, 80, {70}}, {6, 2, 95, {72}}, {11, 1, 80, {70}},
                                       {14, 2, 85, {67}}};
    static const demo_step_t BELL[] = {{0, 2, 70, {72}}, {5, 2, 60, {75}}, {10, 3, 66, {79}}};
    static const demo_step_t PAD[] = {{0, 8, 70, {60, 63, 67}}, {8, 8, 70, {56, 60, 65}}};
    static const demo_step_t STAB[] = {{4, 1, 100, {60, 63, 67}}, {12, 1, 95, {58, 62, 65}}};
    uint32_t lane0 = project_lane0(c->prj, 0), i;
    if (project_is_kit(c->prj, 0)) {
        for (i = 0; i < sizeof KICK; i++)
            core_step_toggle(c, 0, lane0 + 0, KICK[i], 110);
        for (i = 0; i < sizeof SNARE; i++)
            core_step_toggle(c, 0, lane0 + 1, SNARE[i], 105);
        for (i = 0; i < 14u; i += 2u)
            core_step_toggle(c, 0, lane0 + 3, i, i % 4u ? 70 : 95);
        core_step_toggle(c, 0, lane0 + 4, 14, 80);
    }
    demo_phrase(c, 1, ENG_BASS, BASS, sizeof BASS / sizeof BASS[0]);
    demo_phrase(c, 2, ENG_KEYS, KEYS, sizeof KEYS / sizeof KEYS[0]);
    demo_phrase(c, 3, ENG_VA, LEAD, sizeof LEAD / sizeof LEAD[0]);
    demo_phrase(c, 4, ENG_FM2, BELL, sizeof BELL / sizeof BELL[0]);
    demo_phrase(c, 5, ENG_STRINGS, PAD, sizeof PAD / sizeof PAD[0]);
    demo_phrase(c, 6, ENG_BRASS, STAB, sizeof STAB / sizeof STAB[0]);
    {   /* the mix: headroom for all seven at once (the master's glue COMP and LIMITER catch the rest). The FX, kept
         * light: a little reverb on the keys, the pad and the bells, a delay on the lead (and a touch on the bells);
         * the master's glue at its defaults (RMS, 2:1 from -10 dB) */
        static const uint8_t VOL[7] = {90, 85, 62, 70, 100, 62, 62};
        static const uint8_t SEND_A[7] = {0, 0, 0, 42, 22, 0, 0}, SEND_B[7] = {0, 0, 28, 18, 34, 40, 20};
        for (i = 0; i < 7u; i++)
            if (!project_is_kit(c->prj, i) || i == 0u) {
                project_set_base(c->prj, i, 0, PID_VOL, VOL[i]);
                project_set_base(c->prj, i, 0, PID_SEND_A, SEND_A[i]);
                project_set_base(c->prj, i, 0, PID_SEND_B, SEND_B[i]);
            }
        c->prj->fx.rev[REV_DECAY] = 38;   /* (a shorter room than the default: the starter is dry boom bap) */
    }
    /* the lo-fi rate (docs/DESIGN.md § Lo-fi rate): the keys and the pad at 22 kHz, CLEAN (the project's GRIT):
     * a touch darker, about half their voices' CPU */
    project_set_base(c->prj, 2, 0, PID_RATE, TRATE_22);
    project_set_base(c->prj, 5, 0, PID_RATE, TRATE_22);
    c->seq.want[SM_MUTE] = (uint16_t)(1u << 3 | 1u << 4 | 1u << 5 | 1u << 6);
    core_commit(c);
}

/* ---------------------------------------------------------------- render --- */
/* MIDI out through the hold (core.h core_mq_t): at: the packet's frame in this block */
static void mq_put(core_t *c, uint32_t pkt, uint32_t at)
{
    core_mq_t *q = &c->mq;
    if (!c->hk.midi)
        return;
    if (!q->delay && q->r == q->w) {  /* no wait, nothing before it: now (the export, the tests, no render-ahead) */
        c->hk.midi(pkt);
        return;
    }
    if ((uint16_t)(q->w - q->r) >= CORE_MQ) {   /* full: the oldest leaves early (in order, nothing dropped) */
        c->hk.midi(q->pkt[q->r % CORE_MQ]);
        q->r++;
        q->early++;
    }
    q->pkt[q->w % CORE_MQ] = pkt;
    q->due[q->w % CORE_MQ] = (uint16_t)(q->now + (at < c->blk_n ? at : c->blk_n ? c->blk_n - 1u : 0u) + q->delay);
    q->w++;
}

/* a block's start: its wait (the hold; INT clock: and CLK OFS, as far earlier as the hold goes); EXT clock: CLK OFS
 * is the sequencer's (seq_t.ext_ofs: the steps against the clock in) */
static void mq_begin(core_t *c)
{
    int32_t ofs = (int32_t)c->clk_ofs * 44118 / 1000, d = (int32_t)c->mq.hold;   /* (ms to frames at GROOVE_SR) */
    int ext = c->prj->clock == CLOCK_EXT;
    d += ext ? 0 : ofs;
    c->mq.delay = (uint16_t)(d < 0 ? 0 : d);
    c->seq.ext_ofs = ext ? ofs : 0;
}

/* a block's end (n frames): what is due inside it leaves, in the order queued */
static void mq_run(core_t *c, uint32_t n)
{
    core_mq_t *q = &c->mq;
    while (q->r != q->w && (int16_t)(uint16_t)(q->due[q->r % CORE_MQ] - q->now) < (int32_t)n) {
        if (c->hk.midi)               /* (no MIDI out any more, the bench's: let go) */
            c->hk.midi(q->pkt[q->r % CORE_MQ]);
        q->r++;
    }
    q->now = (uint16_t)(q->now + n);
}

void core_midi_flush(core_t *c)
{
    core_mq_t *q = &c->mq;
    while (q->r != q->w) {
        if (c->hk.midi)
            c->hk.midi(q->pkt[q->r % CORE_MQ]);
        q->r++;
    }
}

static void midi3(core_t *c, uint32_t st, uint32_t d1, uint32_t d2, uint32_t at)
{
    mq_put(c, (st >> 4) | st << 8 | (d1 & 127u) << 16 | (d2 & 127u) << 24, at);
}

static void midi_rt(core_t *c, uint32_t b, uint32_t at) { mq_put(c, 0x0Fu | b << 8, at); }

/* the pattern playing is now pat: its program change out (PRG CHG OUT / BOTH; not one a program change in asked
 * for: no echo), through the hold like every MIDI out */
static void pc_tell(core_t *c, uint32_t pat, uint32_t at)
{
    if (pat == c->pc_at)
        return;
    c->pc_at = (uint8_t)pat;
    if (c->pc_quiet == pat + 1u)
        c->pc_quiet = 0;
    else if (c->prg & CORE_PRG_OUT)
        midi3(c, 0xC0u | CORE_PRG_CHAN, pat, 0, at);
}

static int midi_track(const core_t *c, uint32_t t)
{
    const track_t *k = &c->prj->trk[GROOVE_TRK(t)];
    return k->route == ROUTE_MIDI || k->engine == ENG_MIDI;
}

static uint32_t midi_note(const core_t *c, const seq_ev_t *e)
{
    const project_t *p = c->prj;
    if (e->lane >= GROOVE_TRACKS && project_is_kit(p, e->track)) {   /* (any of a SIZE 22 kit's sounds) */
        uint32_t m = ks_model(project_lane_ks(p, e->lane)->p);
        return DRUM_GM_NOTE[m < DRUM_COUNT ? m : 0u];
    }
    return e->note;
}

/* A MIDI track's tuning (docs/DESIGN.md § Tracks): PITCH's base or lock, rounded, transposes the notes; the rest
 * (its fraction, the LFOs' moves, FINE) goes out as pitch bend over BEND RANGE. A kit's drum notes are not moved */
static int32_t midi_semis(const core_t *c, uint32_t t, uint32_t lane)
{
    int32_t v = seq_value(&c->seq, t, lane, PID_PITCH);
    return v < -24 ? -24 : v > 24 ? 24 : v;
}

static uint32_t midi_bend_of(const core_t *c, uint32_t t, uint32_t lane)
{
    float st = vpool_value(&c->vp, t, lane, PID_PITCH) - (float)midi_semis(c, t, lane)
               + 0.01f * vpool_value(&c->vp, t, lane, PID_FINE);
    float b = 8192.0f + 8192.0f * st / (float)(c->prj->bend ? c->prj->bend : PROJECT_BEND_DEFAULT);
    return (uint32_t)fm_clampf(b + 0.5f, 0.0f, 16383.0f);
}

/* the bend out when it moved (by 2 of its 16384 steps: a still LFO does not chatter) */
static void midi_bend(core_t *c, uint32_t t, uint32_t lane, int force, uint32_t at)
{
    uint32_t b = midi_bend_of(c, t, lane), o = c->mbend[t];
    if (!force && (b > o ? b - o : o - b) < 2u)
        return;
    if (b == o)
        return;
    c->mbend[t] = (uint16_t)b;
    midi3(c, 0xE0u | c->prj->trk[t].chan, b & 127u, b >> 7, at);
    c->midi_bends++;
}

/* the note a MIDI track's note goes out as (on: remembered for its note-off; off: the one it went out as) */
static uint32_t midi_out_note(core_t *c, const seq_ev_t *e, int on)
{
    uint32_t t = GROOVE_TRK(e->track), n = midi_note(c, e), k, f = CORE_MNOTES;
    int32_t x;
    if (e->lane >= GROOVE_TRACKS && project_is_kit(c->prj, t))
        return n;                     /* (a drum's General MIDI note: not transposed) */
    for (k = 0; k < CORE_MNOTES; k++) {
        if (c->mnote[t][k][0] == n) {
            uint32_t s = c->mnote[t][k][1];
            if (!on) {
                c->mnote[t][k][0] = c->mnote[t][k][1] = 0xFF;
                return s;
            }
            f = k;                    /* (the same note again: its slot) */
            break;
        }
        if (c->mnote[t][k][0] == 0xFF && f == CORE_MNOTES)
            f = k;
    }
    x = (int32_t)n + midi_semis(c, t, e->lane);
    x = x < 0 ? 0 : x > 127 ? 127 : x;
    if (on) {
        if (f == CORE_MNOTES)
            f = n % CORE_MNOTES;      /* (all 16 held: one gives way) */
        c->mnote[t][f][0] = (uint8_t)n;
        c->mnote[t][f][1] = (uint8_t)x;
    }
    return (uint32_t)x;
}

static void voice_on(core_t *c, const seq_ev_t *e)
{
    vpool_note_on(&c->vp, GROOVE_TRK(e->track), e->lane, e->note, e->vel, e->pid);   /* (its DUCK and RING keys:
                                                                                        * mix_keys, before) */
    c->int_notes++;
}

static void voice_off(core_t *c, const seq_ev_t *e) { vpool_note_off(&c->vp, GROOVE_TRK(e->track), e->lane, e->note); }

static void dispatch(core_t *c, const seq_ev_t *e)
{
    const project_t *p = c->prj;
    uint32_t t = GROOVE_TRK(e->track), at = (uint32_t)(e->at > 0 ? e->at : 0);
    switch (e->type) {
    case EV_NOTE_ON:
        if (midi_track(c, t)) {
            uint32_t v = e->pid ? (e->vel + 20u > 127u ? 127u : e->vel + 20u) : e->vel;
            if (!(e->lane >= GROOVE_TRACKS && project_is_kit(p, t)))
                midi_bend(c, t, e->lane, 1, at);   /* (the bend before the note it bends) */
            midi3(c, 0x90u | p->trk[t].chan, midi_out_note(c, e, 1), v ? v : 1u, at);
            c->mchan[t] = p->trk[t].chan;
            c->midi_notes++;
        } else {
            voice_on(c, e);
        }
        break;
    case EV_NOTE_OFF:
        if (midi_track(c, t))         /* (to the channel its note-on went out on) */
            midi3(c, 0x80u | (c->mchan[t] != 0xFFu ? c->mchan[t] : p->trk[t].chan), midi_out_note(c, e, 0), 0, at);
        else
            voice_off(c, e);
        break;
    case EV_LOCK:
        if (midi_track(c, t)) {       /* a lock of a parameter with a CC: the CC, before the note */
            param_sel_t sel = project_sel(p, t, project_lane_sound(p, e->lane));
            const param_def_t *d = params_def(&sel, e->pid);
            if (d && d->cc) {
                midi3(c, 0xB0u | p->trk[t].chan, d->cc, params_cc_value(d, e->value), at);
                c->midi_ccs++;
            }
        }
        break;
    case EV_STEP:
        mix_step(c, (uint32_t)e->value, (uint32_t)(e->at > 0 ? e->at : 0));
        if (c->seq.sring[e->value & 7].slot != c->pc_slot) {   /* the queued pattern took over on this step: its
                                                                 * program change with its first sound (the main
                                                                 * loop knows a step sooner: the steps are worked
                                                                 * out ahead; pc_pat is this slot's own) */
            c->pc_slot = c->seq.sring[e->value & 7].slot;
            pc_tell(c, c->pc_pat[c->pc_slot & 1u], at);
        }
        break;
    case EV_CLOCK:
        midi_rt(c, 0xF8, at);
        break;
    case EV_START:
        midi_rt(c, 0xFA, at);
        break;
    case EV_STOP:
        midi_rt(c, 0xFC, at);
        break;
    case EV_CLICK:                    /* the metronome: the mix's output only (no voice, no MIDI, no pattern) */
        mix_click(c, (uint32_t)(e->at > 0 ? e->at : 0), e->pid);
        break;
    default:
        break;
    }
}

static void render_voices(core_t *c, uint32_t from, uint32_t to)
{
    if (to > from && c->bufs) {
        uint32_t t = CORE_T(c);
        vpool_render(&c->vp, &c->mix.bus, from, to - from);
        c->prof.blk[CP_VOICES] += CORE_T(c) - t;   /* (the stage profile: the dispatch is the loop's rest) */
    }
}

static void render_grp0(core_t *c, uint32_t from, uint32_t n)   /* group 0's voices, from frame from, n frames */
{
    uint32_t t = CORE_T(c);
    vpool_render_grp(&c->vp, 0, &c->mix.bus, from, n);
    c->prof.blk[CP_VOICES] += CORE_T(c) - t;
}

/* -------------------------------------------------------------- the split --- */
/* docs/DESIGN.md § Render: two groups of tracks, each with its own voices this block (vpool_split), group 1 on the
 * second core. A voice event belongs to its track's group; everything else (MIDI out, the step FX, DUCK's note
 * keys, the counters) stays on the first core, which also runs the mix after both */
static int voice_event(const core_t *c, const seq_ev_t *e)
{
    return (e->type == EV_NOTE_ON || e->type == EV_NOTE_OFF) && !midi_track(c, GROOVE_TRK(e->track));
}

void core_block_events(const core_t *c, uint8_t n[4])
{
    uint32_t i;
    n[0] = n[1] = n[2] = n[3] = 0;
    for (i = 0; i < c->blk_ev; i++) {
        const seq_ev_t *e = &c->ev[i];
        if (voice_event(c, e)) {
            uint8_t *k = &n[(e->type == EV_NOTE_ON ? 0u : 2u) + (c->split ? c->vp.grp[GROOVE_TRK(e->track)] & 1u : 0u)];
            *k = (uint8_t)(*k < 255u ? *k + 1u : 255u);
        }
    }
}

/* a group's voices over the block: rendered up to each of its events' frames, the event applied (on either core:
 * it reads the events, the project and the seq, which nothing writes meanwhile, and writes only its own voices,
 * lanes, LFOs and tracks' buffers) */
static void grp_voices(core_t *c, uint32_t g)
{
    vpool_bus_t *b = g ? &c->mix.bus2 : &c->mix.bus;
    uint32_t i, pos = 0, n = c->blk_n;
    for (i = 0; i < c->blk_ev; i++) {
        /* (c->ev, read as what it is, the seq's queue head: an address off c, not a pointer held across the render
         * calls. This is the deepest path of the second core's job and of the audio interrupt: a held value is 16
         * bytes of both stacks. Unit suite core checks the two are one) */
        const seq_ev_t *e = &c->seq.q[i];
        uint32_t at = (uint32_t)e->at;
        if (!voice_event(c, e) || c->vp.grp[GROOVE_TRK(e->track)] != g)
            continue;
        if (at > n)
            at = n;
        if (at > pos) {
            vpool_render_grp(&c->vp, g, b, pos, at - pos);
            pos = at;
        }
        if (e->type == EV_NOTE_ON)
            vpool_note_on(&c->vp, GROOVE_TRK(e->track), e->lane, e->note, e->vel, e->pid);
        else
            vpool_note_off(&c->vp, GROOVE_TRK(e->track), e->lane, e->note);
    }
    if (n > pos)
        vpool_render_grp(&c->vp, g, b, pos, n - pos);
}

/* plat_ticks24 ticks (24 MHz) in a thousandth of a 256-frame block (5.80 ms); the bias's bound, per mille */
#define CORE_TICKS_PM 139u
#define CORE_BIAS_MAX 250

static core_t *grv_job_core;          /* the machine the second core's job renders (one at a time) */

static void core_job(uint32_t arg)    /* the second core's job: group 1's voices, then its tracks' post hooks and
                                       * inserts (LOW LAT: and faders), then the last block's tail (POWER) or send
                                       * buses (LOW LAT). Its stages on the clock (one register read: hk.ticks,
                                       * plat_ticks24), into the profile's job words (tracks: the faders in it;
                                       * tail: the send FX in LOW LAT) */
{
    core_t *c = grv_job_core;
    uint32_t *j = c->prof.job, t0 = CORE_T(c), t1, t2, t3;
    (void)arg;
    j[CP_J_HAND - CP_CORE1] = t0 - c->prof.t_run;
    grp_voices(c, 1);
    t1 = CORE_T(c);
    mix_tracks(c, 1, c->blk_n);
    mix_fade(c, 1, 0, 0, c->blk_n);   /* (LOW LAT, 0.2.12: its tracks' faders, into its partial sum) */
    t2 = CORE_T(c);
    mix_tail_job(c);                  /* (POWER: the last block's tail) */
    mix_sends_job(c, 1);              /* (LOW LAT, 0.2.12: the send FX on the last block's send buses) */
    t3 = CORE_T(c);
    j[CP_J_VOICES - CP_CORE1] = t1 - t0;
    j[CP_J_TRACKS - CP_CORE1] = t2 - t1;
    j[CP_J_TAIL - CP_CORE1] = t3 - t2;
    j[CP_J_TOTAL - CP_CORE1] = t3 - t0;
}

/* the block's stages into the window (the worst block's each); a take hands the window over to the main loop */
static void prof_block(core_t *c)
{
    core_prof_t *p = &c->prof;
    uint32_t k;
    for (k = 0; k < CP_N; k++) {
        uint32_t v = k < CP_CORE1 ? p->blk[k] : p->job[k - CP_CORE1];
        p->win.sum[k] += v;
        if (v > p->win.max[k])
            p->win.max[k] = v;
    }
    {   /* each track's voices: their time (voice/pool.h trk_tk), how many sound */
        uint8_t nv[GROOVE_TRACKS];
        for (k = 0; k < GROOVE_TRACKS; k++)
            nv[k] = 0;
        for (k = 0; k < GROOVE_VOICES; k++)
            if (c->vp.v[k].on && GROOVE_TRK(c->vp.v[k].track) < GROOVE_TRACKS)
                nv[GROOVE_TRK(c->vp.v[k].track)]++;
        for (k = 0; k < GROOVE_TRACKS; k++) {
            uint32_t v = c->vp.trk_tk[k];
            p->win.trk_sum[k] += v;
            if (v > p->win.trk_max[k])
                p->win.trk_max[k] = v;
            p->win.vsum[k] += nv[k];
            if (nv[k] > p->win.vmax[k])
                p->win.vmax[k] = nv[k];
        }
    }
    p->win.n++;
    if (p->take) {
        p->out = p->win;
        for (k = 0; k < CP_N; k++)
            p->win.sum[k] = p->win.max[k] = 0;
        for (k = 0; k < GROOVE_TRACKS; k++)
            p->win.trk_sum[k] = p->win.trk_max[k] = p->win.vsum[k] = p->win.vmax[k] = 0;
        p->win.n = 0;
        p->seq++;
        p->take = 0;
    }
}

/* every internal note-on's DUCK and RING keys (mix_note), before the voices and the job: the slots they write are
 * the groups' (mix_tracks) once the job runs */
static void mix_keys(core_t *c)
{
    uint32_t i;
    for (i = 0; i < c->blk_ev; i++) {
        const seq_ev_t *e = &c->ev[i];
        if (e->type == EV_NOTE_ON && voice_event(c, e))
            mix_note(c, GROOVE_TRK(e->track), e->lane, (uint32_t)(e->at > 0 ? e->at : 0), e->note);
    }
}

/* a FOLLOW DUCK's source track for each track (0xFF none: mix_duck_link); only a DUCK slot is asked (two bytes'
 * test a track otherwise: the split runs every block) */
static void split_links(const core_t *c, uint8_t link[GROOVE_TRACKS])
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        link[t] = c->mix.ins[t][0].type == FX_DUCK || c->mix.ins[t][1].type == FX_DUCK ? (uint8_t)mix_duck_link(c, t)
                                                                                         : 0xFFu;
}

/* the units (vpool_units) kept from block to block (0.2.9: the split cost 8 per mille of a block with nothing
 * playing, most of it this walk): they hold while every track keeps its engine and its FOLLOW link and no voice of
 * an engine its track has left still sounds (stale: such a voice's class joins its track's until it ends, so the
 * walk runs every block meanwhile). The same units as a fresh walk gives */
static void split_units(core_t *c, const uint8_t link[GROOVE_TRACKS])
{
    core_units_t *u = &c->units;
    const project_t *P = c->prj;
    const vpool_t *vp = &c->vp;
    uint32_t t, i, same = u->ok && !u->stale;
    for (t = 0; same && t < GROOVE_TRACKS; t++)
        same = u->eng[t] == P->trk[t].engine && u->link[t] == link[t];
    if (same)
        return;
    vpool_units(vp, u->unit, u->cls, link);
    u->stale = 0;
    for (i = 0; i < GROOVE_VOICES; i++) {   /* a voice whose engine is not its track's now */
        const vc_voice_t *v = &vp->v[i];
        uint32_t e = P->trk[GROOVE_TRK(v->track)].engine;
        if ((v->on || v->tl != 0.0f || v->tr != 0.0f) && (v->engine != e || (v->kit && e != ENG_KIT)))
            u->stale = 1;
    }
    for (t = 0; t < GROOVE_TRACKS; t++) {
        u->eng[t] = P->trk[t].engine;
        u->link[t] = link[t];
    }
    u->ok = 1;
}

/* this block's note-ons, by unit (unit NULL: all in [0]): each one's steady cost when it takes a voice more
 * (vpool_note_adds: a note that takes over a sounding voice moves nothing) into add[], and its own cost into non[]
 * (0.2.13, cost_tables.h CT_NOTEON_*: the device's noteon rows read 25-65 per mille for the first note of an engine
 * in a block, its code out of the cache, and 8-23 for the next ones; a chord block's 9 + 7 notes cost 316 that no
 * estimate held). Returns the tracks struck */
static const uint8_t NOTEON_COLD_PM[ENG_COUNT] = CT_NOTEON_COLD_PM;
static const uint8_t NOTEON_WARM_PM[ENG_COUNT] = CT_NOTEON_WARM_PM;
static uint32_t notes_cost(core_t *c, const uint8_t *unit, uint32_t *add, uint32_t *non)
{
    const project_t *P = c->prj;
    uint32_t i, hit = 0, seen = 0, room = GROOVE_VOICES + 1u;
    uint8_t more[GROOVE_TRACKS] = {0};   /* each track's notes of this block that took a voice more so far */
    for (i = 0; i < c->blk_ev; i++) {
        const seq_ev_t *e = &c->ev[i];
        uint32_t t = GROOVE_TRK(e->track), eng = P->trk[t].engine, u = unit ? unit[t] : 0u, k;
        if (e->type != EV_NOTE_ON || !voice_event(c, e))
            continue;
        if (room > GROOVE_VOICES) {   /* (the first note: the pool's free voices; a note past them takes one over) */
            room = GROOVE_VOICES;
            for (k = 0; k < GROOVE_VOICES; k++)
                room -= c->vp.v[k].on;
        }
        if (room && vpool_note_adds(&c->vp, t, e->lane, e->note, eng, more[t])) {
            add[u] += vpool_note_pm(&c->vp, t, e->lane, eng);
            more[t]++;
            room--;
        }
        if (eng < ENG_COUNT) {
            non[u] += seen >> eng & 1u ? NOTEON_WARM_PM[eng] : NOTEON_COLD_PM[eng];
            seen |= 1u << eng;
        }
        hit |= 1u << t;
    }
    return hit;
}

GRV_INLINE uint16_t sat16(uint32_t v) { return (uint16_t)(v > 65535u ? 65535u : v); }

/* The admission (0.2.13; docs/DESIGN.md § CPU budget): before a block renders, its path as the estimate has it with
 * the block's new notes in it, against the governor's two lines (mix.h): the steady path (the new voices in, the
 * note-ons' own cost at its running average) to MIX_CORE_PM, and this one block with its note-ons' own cost to
 * MIX_CHORD_PM. Over either, voices are stolen until it fits (vpool_cut: released ones first, then the oldest held;
 * off at once under a note-on steal's fade), from the leg that is over: the new notes always sound (r10's rule),
 * and the meter flashes (mix_t.warn). It acts (act) on a block with notes, or when the governor found the path over
 * with no released voice left to shed (mix_t.over: held notes alone are over the line); a path that drifts over
 * with released voices sounding is the shed's, one a block (mix_end). Nothing when the bench plays the project as
 * written (mix_t.noshed), and never in the export (its ratios are 0: every figure here is).
 * leg: each leg's estimate at its ratio, this block's note-ons' own cost (nn) in it (one core: leg[1] 0); hs: what
 * runs before and after the legs; trk: each leg's tracks */
static void admit(core_t *c, uint32_t leg[2], const uint32_t nn[2], const uint32_t trk[2], uint32_t hs, int act)
{
    mix_t *m = &c->mix;
    uint32_t k, avg = c->non_avg >> 4, cut = 0, mask[2] = {0, 0}, st = 0, ch = 0;
    int have = 0;
    for (k = 0;; k++) {
        uint32_t s0 = leg[0] - nn[0], s1 = leg[1] - nn[1], g, e, x;
        st = hs + (s0 > s1 ? s0 : s1);
        ch = hs + (leg[0] > leg[1] ? leg[0] : leg[1]);
        if ((st + avg <= MIX_CORE_PM && ch <= MIX_CHORD_PM) || !act || m->noshed || k >= GROOVE_VOICES)
            break;
        if (!have) {
            mask[0] = vpool_tracks_mask(&c->vp, trk[0]);
            mask[1] = vpool_tracks_mask(&c->vp, trk[1]);
            have = 1;
        }
        g = st + avg > MIX_CORE_PM ? s1 > s0 : leg[1] > leg[0];
        e = vpool_cut(&c->vp, mask[g], 1);
        if (!e)                       /* (the long leg has none left: its fixed work is over the line; the meter
                                       * flashes: mix_end's over) */
            break;
        x = gov_scale(&c->gov, g ? GOV_C2 : GOV_C1, e - 1u);
        leg[g] -= x < leg[g] - nn[g] ? x : leg[g] - nn[g];
        cut++;
    }
    c->adm_st = sat16(st);
    c->adm_ch = sat16(ch);
    {   /* the note-ons' own cost on the path, a block, averaged (x 16; a 64th of the way a block) */
        int32_t d = (int32_t)((ch - st) * 16u) - (int32_t)c->non_avg;
        c->non_avg = (uint16_t)((int32_t)c->non_avg + d / 64);
    }
    if (cut) {
        c->admits += cut;
        m->warn = MIX_WARN_BLOCKS;
    }
}

/* one core this block: the whole estimate (the last block's, the new voices in) is the path */
static void admit_one(core_t *c)
{
    uint32_t add = 0, non = 0, leg[2], nn[2], trk[2], hit = notes_cost(c, 0, &add, &non);
    nn[0] = gov_scale(&c->gov, GOV_C1, non);
    nn[1] = 0;
    leg[0] = gov_scale(&c->gov, GOV_C1, c->mix.total_pm + add) + nn[0];
    leg[1] = 0;
    trk[0] = (1u << GROOVE_TRACKS) - 1u;
    trk[1] = 0;
    c->non_pm[0] = sat16(non);
    c->non_pm[1] = 0;
    admit(c, leg, nn, trk, 0, hit || c->mix.over);
}

/* this block's split: units of tracks that share an engine's state (vpool_units), weighed by their voices' estimate
 * and this block's new notes (their voices, and since 0.2.13 the note-ons' own cost), dealt greedily, dearest first,
 * to the lighter leg of what runs side by side (0.2.9):
 * from the job's hand-over on, the first core's group (its voices and tracks) against the second core's job (its
 * group's; POWER: the stashed tail too). Neither leg has a head start in the estimate: the machine's fixed work (the
 * block's begin, the sequencer, this split) comes before both, and what the first core runs alone after the join
 * (the faders; LOW LAT: the sends and the master) follows whichever ends last. Until 0.2.8 the first core started
 * with that serial work and the cores' whole blocks were balanced: with the tail a third of a block, it then idled
 * 155 per mille of every block waiting for a job a quarter longer than its own part (docs/CPU-STATUS.md). The legs'
 * estimated difference is kept (split_d) for the timing's trim (core_render). Then the admission on the legs as
 * dealt (*admitted 1: it ran here). 0: one core this block */
static int split_two(core_t *c, int *admitted)
{
    vpool_t *vp = &c->vp;
    const project_t *P = c->prj;
    const uint8_t *unit = c->units.unit, *cls = c->units.cls;
    uint8_t grp[GROOVE_TRACKS], ug[GROOVE_TRACKS], link[GROOVE_TRACKS];
    uint32_t done = 0, hit, g1 = 0;
    uint32_t cost[GROOVE_TRACKS], non[GROOVE_TRACKS], need[VPOOL_GROUPS] = {0, 0}, load[VPOOL_GROUPS], t, i, kitg = 0;
    if (!c->bufs || !c->hk.cpu2_on || !c->hk.cpu2_run || !c->hk.cpu2_wait || !c->hk.cpu2_on())
        return 0;
    if (c->pmode == CORE_CPU_LOWLAT && c->mix.tl.state != MIX_ST_EMPTY)
        return 0;                     /* (out of POWER: its last tail still holds the buffers the second group's
                                       * faders and sends would use: one core for this block, mix_begin) */
    split_links(c, link);             /* (a FOLLOW DUCK reads its source's buffer: one core) */
    split_units(c, link);
    for (t = 0; t < GROOVE_TRACKS; t++)
        cost[t] = non[t] = 0;
    hit = notes_cost(c, unit, cost, non);
    for (t = 0; t < GROOVE_TRACKS; t++) {   /* each track's voices, post hook and inserts (the last block's; a
                                             * track that ran none and has a note now: its slots' types' figures) */
        uint32_t fx = c->mix.trk_fx[t];
        if (!fx && (hit >> t & 1u)) {
            const engine_post_t *pe = engine_post(P->trk[t].engine);
            fx = fx_cost_est(c->mix.ins[t][0].type) + fx_cost_est(c->mix.ins[t][1].type) + (pe ? pe->pm : 0u)
                 + (c->pmode == CORE_CPU_LOWLAT ? MIX_FADER_PM : 0u);   /* (LOW LAT: its fader in its leg) */
        }
        cost[unit[t]] += vp->trk_pm[t] + fx;
    }
    /* each leg's start: nothing, but what the second's job runs beside its group: the stashed tail (POWER), or the
     * send FX on the last block's buses (LOW LAT, 0.2.12: at their last cost; 0 asleep); at its measured ratio */
    load[0] = 0;
    load[1] = c->pmode == CORE_CPU_POWER ? (c->mix.tl.state == MIX_ST_PEND ? gov_scale(&c->gov, GOV_C2, c->mix.tail_pm) : 0u)
                                         : (c->mix.snd.pend ? gov_scale(&c->gov, GOV_C2, c->mix.snd.pm) : 0u);
    if (c->bias > 0)                  /* the timing's trim of the estimate (core_render) */
        load[0] += (uint32_t)c->bias;
    else
        load[1] += (uint32_t)-c->bias;
    for (;;) {                        /* the dearest unit left to the lighter leg */
        uint32_t best = GROOVE_TRACKS, g;
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (unit[t] == t && !(done >> t & 1u) && (best == GROOVE_TRACKS || cost[t] + non[t] > cost[best] + non[best]))
                best = t;
        if (best == GROOVE_TRACKS)
            break;
        g = load[1] < load[0];
        ug[best] = (uint8_t)g;
        load[g] += gov_scale(&c->gov, g ? GOV_C2 : GOV_C1, cost[best] + non[best]);
        done |= 1u << best;
    }
    if (load[1] <= (c->bias < 0 ? (uint32_t)-c->bias : 0u))   /* nothing to hand over */
        return 0;
    {   /* the admission (above), on the legs without the trim */
        uint32_t b[2], leg[2], nn[2] = {0, 0}, raw[2] = {0, 0}, trk[2] = {0, 0};
        b[0] = c->bias > 0 ? (uint32_t)c->bias : 0u;
        b[1] = c->bias < 0 ? (uint32_t)-c->bias : 0u;
        for (t = 0; t < GROOVE_TRACKS; t++) {
            uint32_t g = ug[unit[t]];
            trk[g] |= 1u << t;
            if (unit[t] == t) {
                nn[g] += gov_scale(&c->gov, g ? GOV_C2 : GOV_C1, non[t]);
                raw[g] += non[t];
            }
        }
        for (i = 0; i < 2u; i++) {
            leg[i] = load[i] - b[i];
            if (nn[i] > leg[i])       /* (each unit's sum was rounded once, its notes' part again) */
                nn[i] = leg[i];
            c->non_pm[i] = sat16(raw[i]);
        }
        admit(c, leg, nn, trk, gov_scale(&c->gov, GOV_C1, MIX_BASE_PM) + gov_scale(&c->gov, GOV_SER, c->mix.ser_pm),
              hit || c->mix.over);
        load[0] = leg[0] + b[0];
        load[1] = leg[1] + b[1];
        *admitted = 1;
    }
    for (t = 0; t < GROOVE_TRACKS; t++) {
        grp[t] = ug[unit[t]];
        if (cls[t] & VPOOL_CLASS_KIT)
            kitg = grp[t];
        g1 |= grp[t];
    }
    for (i = 0; i < c->blk_ev; i++) {
        const seq_ev_t *e = &c->ev[i];
        if (e->type == EV_NOTE_ON && voice_event(c, e))
            need[grp[GROOVE_TRK(e->track)]]++;
    }
    if (!g1)                          /* (POWER: the second core has only the tail: every free voice the first's) */
        need[0] = GROOVE_VOICES;
    if (vpool_split(vp, grp, need))
        return 0;
    c->split_d = (int32_t)load[0] - (int32_t)load[1];   /* (the first core's leg less the job, as estimated) */
    c->split_sum = load[0] + load[1];
    /* group 1's flags of its own; the kit sounds' own sends write the buses: only the group with the kits has them */
    mix_split_buses(c, kitg);
    return 1;
}

static int core_split(core_t *c)
{
    int admitted = 0, two = split_two(c, &admitted);
    if (!admitted)
        admit_one(c);
    if (!two && admitted) {           /* (dealt, then one core after all: its note-ons are the first core's) */
        c->non_pm[0] = sat16((uint32_t)c->non_pm[0] + c->non_pm[1]);
        c->non_pm[1] = 0;
    }
    return two;
}

/* the edit-time CPU warning (core.h): a track's fixed FX at its types' figures (a CHORUS widens what follows; a post
 * hook makes the whole track stereo) */
static uint32_t fixed_track(const core_t *c, uint32_t t, int32_t slot, int32_t value, uint32_t *sends)
{
    const project_t *P = c->prj;
    uint32_t eng = slot < 0 && (uint32_t)value < ENG_COUNT ? (uint32_t)value : P->trk[t].engine, s, pm = 0, st;
    const engine_post_t *pe = engine_post(eng);
    if (eng == ENG_MIDI)              /* (no audio: its slots never wake) */
        return 0;
    st = pe != 0;
    pm += pe ? pe->pm : 0u;
    for (s = 0; s < 2u; s++) {
        int32_t ty = slot == (int32_t)s ? value : project_base(P, t, 0, s ? PID_INS2 : PID_INS1);
        if (ty <= 0 || ty >= (int32_t)FX_INSERT_COUNT)
            continue;
        pm += fx_cost_est2((uint32_t)ty, (int)st);
        st |= ty == FX_CHORUS;
    }
    if (project_base(P, t, 0, PID_SEND_A) > 0 || project_base(P, t, 0, PID_SEND_B) > 0)
        *sends = 1;
    return pm;
}

void core_fixed_pm(const core_t *c, uint32_t t, int32_t slot, int32_t value, uint32_t pm[2])
{
    const project_t *P = c->prj;
    uint32_t cost[GROOVE_TRACKS], load[2], done = 0, sends = 0, i, s, tail, ser, power, fad = 0, snd = 0;
    int two = c->hk.cpu2_on && c->hk.cpu2_on(), low = c->cpu_mode != CORE_CPU_POWER;
    for (i = 0; i < GROOVE_TRACKS; i++) {
        cost[i] = fixed_track(c, i, i == t ? slot : 0x7F, value, &sends);
        if ((i == t && slot < 0 && (uint32_t)value < ENG_COUNT ? (uint32_t)value : P->trk[i].engine) != ENG_MIDI) {
            if (low)                  /* (its fader: in its leg in LOW LAT, 0.2.12; after the join in POWER) */
                cost[i] += CT_MIX_FADER_PM;
            else
                fad += CT_MIX_FADER_PM;
        }
    }
    tail = CT_FXM_BASE_PM + CT_FXM_BAND_PM * (uint32_t)((P->fx.mst[MST_LOW] != 0) + (P->fx.mst[MST_MID] != 0)
                                                        + (P->fx.mst[MST_HIGH] != 0));
    for (s = 0; s < 2u; s++) {        /* the master's slots, stereo */
        int32_t ty = t == GROOVE_TRACKS && slot == (int32_t)s ? value : P->fx.mins[s][0];
        if (ty > 0 && ty < (int32_t)FX_INSERT_COUNT)
            tail += fx_cost_est2((uint32_t)ty, 1);
    }
    if (sends)
        snd = CT_FXD_COST_PM + CT_FXR_COST_PM;
    /* the render's model (core_split, mix_end): the machine's fixed work first, then the tracks dealt between the
     * first core's leg and the second core's job (POWER: the sends and the master in it; LOW LAT, 0.2.12: the
     * sends), then the first core's serial part after the join (POWER: the faders; LOW LAT: the master): a path
     * through each leg */
    power = two && !low;
    load[0] = 0;
    load[1] = power ? tail + snd : snd;
    ser = fad + (power ? 0u : tail);
    if (!two) {                       /* (one core: all of it the first's, at its one ratio) */
        load[0] += ser + load[1];
        load[1] = 0;
    }
    for (;;) {                        /* the dearest track left to the lighter leg (one core: all on the first) */
        uint32_t best = GROOVE_TRACKS, g;
        for (i = 0; i < GROOVE_TRACKS; i++)
            if (!(done >> i & 1u) && cost[i] && (best == GROOVE_TRACKS || cost[i] > cost[best]))
                best = i;
        if (best == GROOVE_TRACKS)
            break;
        g = two && load[1] < load[0];
        load[g] += cost[best];
        done |= 1u << best;
    }
    pm[0] = gov_scale(&c->gov, GOV_C1, load[0] + MIX_BASE_PM);
    pm[1] = 0;
    if (two) {
        ser = gov_scale(&c->gov, GOV_SER, ser);
        pm[0] += ser;
        pm[1] = gov_scale(&c->gov, GOV_C1, MIX_BASE_PM) + gov_scale(&c->gov, GOV_C2, load[1]) + ser;
    }
}

int core_cpu_high(const core_t *c, uint32_t t, int32_t slot, int32_t value)
{
    uint32_t pm[2];
    core_fixed_pm(c, t, slot, value, pm);
    return pm[0] > CORE_FIXED_HIGH_PM || pm[1] > CORE_FIXED_HIGH_PM;
}

static void core_merge(core_t *c)     /* after both groups: one bus again, for the mix */
{
    vpool_bus_t *b = &c->mix.bus, *b2 = &c->mix.bus2;
    b->used = (uint16_t)(b->used | b2->used);
    b->stereo = (uint16_t)(b->stereo | b2->stereo);
    if (c->pmode == CORE_CPU_POWER) { /* (one set of send buses; LOW LAT: a set a group, joined in mix_end) */
        b->sends |= b2->sends;
        b->sa[0] = c->bufs->sa[0];
        b->sa[1] = c->bufs->sa[1];
        b->sb[0] = c->bufs->sb[0];
        b->sb[1] = c->bufs->sb[1];
    }
    vpool_join(&c->vp);
}

/* docs/DESIGN.md § Render: the requests and the sequencer (seq_block), the voices into their tracks' buffers
 * chunked at the events (split across the two cores when the second one runs), then the mix (core/mix.h): inserts,
 * faders, sends, the master chain */
/* ------------------------------------------------------- the debt valve --- */
/* core.h core_valve_t. A muted block: the sequencer keeps its time and MIDI goes out (the clock, the MIDI tracks'
 * notes); no voice starts, nothing of the pool or the mix runs (their state rests: mix_hold), the output is the
 * silence core_render cleared */
static void mute_block(core_t *c, uint32_t n)
{
    uint32_t got = seq_block_view(&c->seq, n, &c->ev), i;
    c->blk_n = n;
    sets_take(c);
    for (i = 0; i < got; i++) {
        const seq_ev_t *e = &c->ev[i];
        if (!voice_event(c, e) && e->type != EV_STEP && e->type != EV_CLICK)
            dispatch(c, e);
    }
    c->blk_ev = 0;                    /* (no voice event took place) */
    c->split = 0;
    c->job_ticks = c->wait_ticks = 0;
    c->non_pm[0] = c->non_pm[1] = 0;
    c->mix.warn = MIX_WARN_BLOCKS;    /* (the meter flashes through it) */
    c->acc.mute++;
    mq_run(c, n);                     /* (MIDI out keeps its time through the mute) */
    if (!--c->vlv.hold) {
        c->vlv.fadein = 1;
        c->vlv.calm = 0;
    }
}

/* after a block: its time on the clock into the debt, then the step the debt asks for (core.h) */
static void valve(core_t *c, float *l, float *r, uint32_t n, uint32_t ticks)
{
    core_valve_t *v = &c->vlv;
    mix_t *m = &c->mix;
    uint32_t pm = ticks / CORE_TICKS_PM, debt = v->debt + pm, st = pm, want, lim, raw, got = 0, k, i;
    int deep;
    debt = debt > CORE_BLOCK_PM ? debt - CORE_BLOCK_PM : 0u;
    v->debt = (uint16_t)(debt > CORE_DEBT_MAX ? CORE_DEBT_MAX : debt);
    v->run = (uint16_t)(!debt ? 0u : v->run < 65535u ? v->run + 1u : v->run);
    if (v->calm < 65535u)
        v->calm++;
    if (v->debt > v->debt_max)
        v->debt_max = v->debt;
    if (!debt)
        return;
    if (debt >= CORE_DEBT_MUTE || v->run >= CORE_RUN_MUTE) {   /* the last resort: silence, and time for the rest */
        float kf = 1.0f / (float)(n ? n : 1u);
        uint32_t len = v->next && v->calm < CORE_MUTE_CALM ? 2u * v->next : CORE_MUTE_BLOCKS;
        for (i = 0; i < n; i++) {     /* this block's output down to nothing (no step into the silence) */
            float w = (float)(n - 1u - i) * kf;
            l[i] *= w;
            r[i] *= w;
        }
        vpool_mute(&c->vp);
        mix_hold(c);
        v->hold = v->next = (uint16_t)(len > CORE_MUTE_MAX ? CORE_MUTE_MAX : len);
        v->debt = v->run = 0;
        v->mutes++;
        return;
    }
    if (m->noshed)                    /* (the bench's livex: the project as written; the mute alone stays armed) */
        return;
    deep = debt >= CORE_DEBT_DEEP;
    if (!deep && debt < CORE_DEBT_FAST && v->run < CORE_RUN_FAST)
        return;
    if (c->adm_ch > c->adm_st)        /* the block's steady share: a chord block's note-ons are not the next one's */
        st = pm * c->adm_st / c->adm_ch;
    if (deep) {
        want = st > CORE_DEEP_PM ? st - CORE_DEEP_PM : 1u;
        lim = GROOVE_VOICES;
    } else {                          /* an eighth of the debt a block is to come back: what the steady block's own
                                       * margin under the budget does not give is stolen (a steady block at the
                                       * governor's line gives 80: a chord block's planned debt costs no voice) */
        want = debt / 8u + st;
        if (want <= CORE_BLOCK_PM)
            return;
        want -= CORE_BLOCK_PM;
        lim = CORE_FAST_VOICES;
    }
    /* what a stolen voice gives back: its estimate at this block's own measure (the steady time over the raw
     * estimate of the path: no ratio of the main loop's, which may not have run), half of it on two cores (the next
     * split deals what is left between the legs) */
    raw = m->cores == 2u ? (m->pre_pm > MIX_BASE_PM + m->core_pm[1] ? m->pre_pm : MIX_BASE_PM + m->core_pm[1]) + m->ser_pm
                         : m->total_pm;
    raw = raw ? raw : 1u;
    for (k = 0; k < lim && got < want; k++) {
        uint32_t e = vpool_cut(&c->vp, ~0u, 1);
        if (!e)
            break;
        got += (e - 1u) * st / raw / (m->cores == 2u ? 2u : 1u) + 1u;
    }
    if (k) {
        if (deep)
            v->deep += k;
        else
            v->fast += k;
        m->warn = MIX_WARN_BLOCKS;
    }
}

void core_render(core_t *c, float *l, float *r, uint32_t n)
{
    uint32_t got, i, pos = 0, t_run = 0, t_wait = 0, *pb = c->prof.blk, tb = CORE_T(c), ts, tv, pre = 0;
    int on2 = 0;
    uint32_t t0 = PROF_T();
    for (i = 0; i < CP_CORE1; i++)    /* (the stage profile: this block's, core.h) */
        pb[i] = 0;
    for (i = 0; i < CP_N - CP_CORE1; i++)
        c->prof.job[i] = 0;
    for (i = 0; i < GROOVE_TRACKS; i++)
        c->vp.trk_tk[i] = 0;
    c->vp.g[0].spans = c->vp.g[1].spans = 0;   /* (the spans each group renders this block: the bench's live rows) */
    c->vp.ticks = c->hk.ticks;        /* (each track's voice time: voice/pool.h) */
    c->vp.blk = c->vp.blk + 1u ? c->vp.blk + 1u : 1u;   /* (what the pool keeps for a block: voice/pool.h) */
    if (n > GROOVE_BLOCK)
        n = GROOVE_BLOCK;
    c->pmode = c->cpu_mode;           /* (a change takes effect at a block's start: mix_end fades it over the block) */
    c->blk_n = n;
    mq_begin(c);
    if (!c->seq.tp.playing)           /* a pattern picked while stopped (playing, a hand-over is on a step: EV_STEP) */
        pc_tell(c, c->pat_cur, 0);
    for (i = 0; i < n; i++)
        l[i] = r[i] = 0.0f;
    PROF_ADD(PF_CLEAR, t0);
    if (c->vlv.hold) {                /* the debt valve's mute (core.h): silence, the sequencer and MIDI only */
        mute_block(c, n);
        pb[CP_TOTAL] = CORE_T(c) - tb;
        prof_block(c);
        return;
    }
    t0 = PROF_T();
    mix_begin(c, n);
    PROF_ADD(PF_BEGIN, t0);
    ts = CORE_T(c);
    pb[CP_BEGIN] = ts - tb;
    t0 = PROF_T();
    got = seq_block_view(&c->seq, n, &c->ev);
    PROF_ADD(PF_SEQ, t0);
    t0 = PROF_T();
    tv = CORE_T(c);
    pb[CP_SEQ] = tv - ts;
    c->blk_n = n;
    c->blk_ev = got;
    sets_take(c);                     /* (a pattern's sounds on its first step: before anything reads them) */
    mix_keys(c);
    c->split = (uint8_t)core_split(c);
    ts = CORE_T(c);
    pb[CP_SPLIT] = ts - tv;
    if (!c->split) {
        vpool_unsplit(&c->vp);
        c->bias = (int16_t)(c->bias - c->bias / 16);   /* (no legs to compare: the trim fades, not kept from a time
                                                         * the load was another) */
        for (i = 0; i < got; i++) {   /* the voices render up to each event's frame, then it applies */
            uint32_t at = (uint32_t)c->ev[i].at;
            if (at > n)
                at = n;
            if (at > pos) {
                render_voices(c, pos, at);
                pos = at;
            }
            dispatch(c, &c->ev[i]);
        }
        render_voices(c, pos, n);
        c->job_ticks = c->wait_ticks = 0;
        PROF_ADD(PF_VOICES, t0);
        tv = CORE_T(c);
        pb[CP_DISPATCH] = tv - ts - pb[CP_VOICES];
        mix_tracks(c, 0, n);          /* every track (one core: all in group 0) */
        ts = CORE_T(c);
        pb[CP_TRACKS] = ts - tv;
        mix_fade(c, 0, l, r, n);      /* (LOW LAT: their faders) */
        pb[CP_FADERS] = CORE_T(c) - ts;
    } else {
        grv_job_core = c;
        t_run = c->hk.ticks ? c->hk.ticks() : 0u;
        c->prof.t_run = t_run;
        on2 = c->hk.cpu2_run(core_job, 0);
        tv = CORE_T(c);
        pb[CP_SPLIT] += tv - ts;      /* (the hand-over call) */
        ts = tv;
        for (i = 0; i < got; i++) {   /* here: group 0's voices at their events, and every other event */
            const seq_ev_t *e = &c->ev[i];
            uint32_t at = (uint32_t)e->at;
            if (!voice_event(c, e)) {
                dispatch(c, e);
                continue;
            }
            if (c->vp.grp[GROOVE_TRK(e->track)]) {   /* group 1's note: its voice is the job's (its keys: mix_keys) */
                if (e->type == EV_NOTE_ON)
                    c->int_notes++;
                continue;
            }
            if (at > n)
                at = n;
            if (at > pos) {
                render_grp0(c, pos, at - pos);
                pos = at;
            }
            dispatch(c, e);
        }
        if (n > pos)
            render_grp0(c, pos, n - pos);
        tv = CORE_T(c);
        pb[CP_DISPATCH] = tv - ts - pb[CP_VOICES];
        mix_tracks(c, 0, n);          /* group 0's tracks here while the job runs group 1's */
        ts = CORE_T(c);
        pb[CP_TRACKS] = ts - tv;
        mix_fade(c, 0, l, r, n);      /* (LOW LAT, 0.2.12: and their faders, in this leg) */
        t_wait = c->hk.ticks ? c->hk.ticks() : 0u;
        pb[CP_FADERS] = t_wait - ts;
        if (on2 && c->hk.cpu2_wait() == 0) {
            uint32_t t1 = c->hk.ticks ? c->hk.ticks() : 0u;
            pb[CP_WAIT] = t1 - t_wait;
            c->job_ticks = t1 - t_run;   /* the job's time at most (exact when this core waited for it) */
            c->wait_ticks = t1 - t_wait;
            c->jobs2++;
            pre = t_wait - tb;        /* this core's parallel part: the block's start to its wait (core_govern) */
            if (c->hk.ticks) {
                /* the timing's trim of the split (0.2.9): the legs' real difference (this core's time from the
                 * hand-over to its wait, less the job's from the hand-over to its end: the job stamps its own
                 * stages on the same clock) against the difference the split dealt for (split_d, the trim in it).
                 * The trim moves an eighth of the way to what would have made the two agree, so it learns what the
                 * estimate misses between the cores (this core's events, a cache-heavy mix of engines on one side)
                 * and not the uneven deal itself (whole tracks: the legs rarely come out equal, and chasing that
                 * would toss a track from core to core). Until 0.2.8: -wait/2 a block when this core waited, +2
                 * when not, which a single chord change's wait swung by 100 or more */
                const uint32_t *j = c->prof.job;
                uint32_t mine = t_wait - t_run, its = j[CP_J_HAND - CP_CORE1] + j[CP_J_TOTAL - CP_CORE1];
                int32_t m = ((int32_t)mine - (int32_t)its) / (int32_t)CORE_TICKS_PM;
                int32_t b = c->bias + (m - c->split_d) / 8;
                /* (a clock that does not tell the estimate's time trims nothing: the host simulator's, a computer a
                 * hundred times the chip; there the trim fades. The chip's legs take 0.7 .. 3 x their estimate) */
                if ((mine + its) / CORE_TICKS_PM * 4u < c->split_sum)
                    b = c->bias - c->bias / 16;
                c->bias = (int16_t)(b > CORE_BIAS_MAX ? CORE_BIAS_MAX : b < -CORE_BIAS_MAX ? -CORE_BIAS_MAX : b);
            }
        } else {                      /* it would not take the job, or dropped it (cpu2_fallback): here */
            uint32_t t1 = CORE_T(c), t2;
            pb[CP_WAIT] = t1 - t_wait;
            for (i = 0; i < CP_N - CP_CORE1; i++)   /* (a dropped job's words: not the second core's) */
                c->prof.job[i] = 0;
            c->job_ticks = c->wait_ticks = 0;
            grp_voices(c, 1);
            t2 = CORE_T(c);
            pb[CP_VOICES] += t2 - t1;
            mix_tracks(c, 1, n);
            mix_fade(c, 1, 0, 0, n);
            pb[CP_TRACKS] += CORE_T(c) - t2;
            c->redo2++;
        }
        core_merge(c);
        PROF_ADD(PF_VOICES, t0);      /* (the bench profiles one core: the split's stages are not apart) */
    }
    if (++c->mbend_blk >= CORE_BEND_BLOCKS) {   /* a MIDI track's bend follows its LFOs (and FINE's knob) */
        c->mbend_blk = 0;
        for (i = 0; i < GROOVE_TRACKS; i++)
            if (midi_track(c, i) && !project_is_kit(c->prj, i))
                midi_bend(c, i, i, 0, 0);
    }
    mix_end(c, l, r, n);
    {   /* the governor's sums (core_govern): the job's time only where this core waited for it (then exact) */
        core_acc_t *a = &c->acc;
        a->n++;
        /* (0.2.13: each leg's estimate with the block's note-ons' own cost, which its time has too) */
        a->est[0] += (uint32_t)c->mix.core_pm[0] + c->non_pm[0];
        a->est[1] += (uint32_t)c->mix.core_pm[1] + c->non_pm[1];
        if (c->split && c->job_ticks) {
            a->wait += c->wait_ticks;
            if (c->wait_ticks > CORE_TICKS_PM / 8u) {
                a->jobn++;
                a->job += c->job_ticks;
                a->jest += (uint32_t)c->mix.core_pm[1] + c->non_pm[1];
            }
            if (c->hk.ticks) {        /* this core's parallel part by the clock, against its estimate */
                a->pren++;
                a->pre += pre;
                a->pest += (uint32_t)c->mix.pre_pm + c->non_pm[0];
            }
        }
    }
    if (c->vlv.fadein) {              /* the first block after a mute: in from nothing */
        float kf = 1.0f / (float)(n ? n : 1u);
        for (i = 0; i < n; i++) {
            float w = (float)(i + 1u) * kf;
            l[i] *= w;
            r[i] *= w;
        }
        c->vlv.fadein = 0;
    }
    mq_run(c, n);                     /* MIDI out: what is due in this block leaves (core.h core_mq_t) */
    pb[CP_TOTAL] = CORE_T(c) - tb;
    if (c->vlv.on && c->hk.ticks)
        valve(c, l, r, n, pb[CP_TOTAL]);
    prof_block(c);
}

void core_govern(core_t *c, uint32_t cpu_pct, float dt, int playing)
{
    core_acc_t now, *s = &c->acc_seen;
    uint32_t f = L(c), n, jn, pn;
    now.n = c->acc.n, now.est[0] = c->acc.est[0], now.est[1] = c->acc.est[1], now.wait = c->acc.wait;
    now.jobn = c->acc.jobn, now.job = c->acc.job, now.jest = c->acc.jest;
    now.pren = c->acc.pren, now.pre = c->acc.pre, now.pest = c->acc.pest;
    now.mute = c->acc.mute;
    U(c, f);
    n = now.n - s->n;
    jn = now.jobn - s->jobn;
    pn = now.pren - s->pren;
    if (n && playing && now.mute == s->mute) {   /* (a window with muted blocks: no reading, core.h) */
        float fn = (float)n, wait = (float)(now.wait - s->wait) / fn * (1.0f / (float)CORE_TICKS_PM);
        float m0 = (float)cpu_pct * 10.0f - wait;   /* the first core's own work: its time less its wait */
        float e0 = (float)(now.est[0] - s->est[0]) / fn;
        if (m0 < 0.0f)                /* (a whole per cent is the platform's grain: a render far under it, the host
                                       * simulator's, reads 0 and waits a hair: nothing, not a reading to skip, so
                                       * the ratios move the same way every run there) */
            m0 = 0.0f;
        if (pn == n) {                /* every block split and on the clock: its parallel part (the block's start to
                                       * its wait) and its serial part (the rest of its work: the faders, the tail,
                                       * the platform's own) each against its estimate */
            float pre = (float)(now.pre - s->pre) / fn * (1.0f / (float)CORE_TICKS_PM);
            float pe = (float)(now.pest - s->pest) / fn;
            gov_feed(&c->gov, GOV_C1, pre, pe, dt);
            gov_feed(&c->gov, GOV_SER, m0 > pre ? m0 - pre : 0.0f, e0 - pe, dt);
        } else if (!pn) {             /* one core, or no clock: its whole block against its whole estimate, and the
                                       * serial part scaled like the rest (as before 0.2.9) */
            gov_feed(&c->gov, GOV_C1, m0, e0, dt);
            c->gov.ratio[GOV_SER] = c->gov.ratio[GOV_C1];
        }                             /* (a window of both kinds: no reading) */
        if (jn)
            gov_feed(&c->gov, GOV_C2, (float)(now.job - s->job) / (float)jn * (1.0f / (float)CORE_TICKS_PM),
                     (float)(now.jest - s->jest) / (float)jn, dt);
    }
    s->n = now.n, s->est[0] = now.est[0], s->est[1] = now.est[1], s->wait = now.wait;
    s->jobn = now.jobn, s->job = now.job, s->jest = now.jest;
    s->pren = now.pren, s->pre = now.pre, s->pest = now.pest;
    s->mute = now.mute;
}

static uint32_t kit_sound_of(const core_t *c, uint32_t t, uint32_t note)
{
    const project_t *p = c->prj;
    uint32_t s, n = project_lanes(p, t);
    for (s = 0; s < n; s++) {         /* (all 22 of a SIZE 22 kit: its General MIDI notes, MIDI out's) */
        int32_t m = project_base(p, t, s, KP_MODEL);
        if (m >= 0 && m < DRUM_COUNT && DRUM_GM_NOTE[m] == note)
            return s;
    }
    return note % n;
}

void core_midi_in(core_t *c, uint32_t pkt)
{
    uint32_t st = pkt >> 8 & 0xFFu, d1 = pkt >> 16 & 127u, d2 = pkt >> 24 & 127u, t = GROOVE_TRK(c->sel_track);
    if (st >= 0xF8u) {
        seq_midi_rt(&c->seq, st, 0);
        return;
    }
    if ((st & 0xF0u) == 0x90u || (st & 0xF0u) == 0x80u) {   /* any channel plays the selected track */
        uint32_t vel = (st & 0xF0u) == 0x90u ? d2 : 0u, lane = t, note = d1;
        if (project_is_kit(c->prj, t)) {
            uint32_t s = kit_sound_of(c, t, d1);
            lane = project_track_lane(c->prj, t, s);
            note = s;
        }
        seq_note_now(&c->seq, t, lane, note, vel);
        if ((uint8_t)(c->rin_w - c->rin_r) < 16u) {
            c->rin[c->rin_w % 16u] = d1 | vel << 8;
            c->rin_w = (uint8_t)(c->rin_w + 1u);
        }
    } else if ((st & 0xF0u) == 0xC0u && (c->prg & CORE_PRG_IN) && d1 < GROOVE_PATTERNS) {
        c->pc_in = (uint8_t)(d1 + 1u);   /* a pattern asked for (any channel, as the notes): the main loop picks it */
    }
}

int core_take_pc(core_t *c)
{
    int p = (int)c->pc_in - 1;
    c->pc_in = 0;
    if (p >= 0 && (uint32_t)p != c->pat_cur)
        c->pc_quiet = (uint8_t)(p + 1);
    return p;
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

/* a pattern never written (no bytes in the bank) takes the time signature of the pattern it is picked from
 * (docs/DESIGN.md § Sequencer): beats, unit that pattern's */
static void sig_inherit(pattern_t *p, uint32_t blen, uint32_t beats, uint32_t unit)
{
    if (!blen) {
        p->beats = (uint8_t)beats;
        p->unit = (uint8_t)unit;
    }
}

/* A pattern and its sounds into the bank (w: the head that holds them). The sounds: nothing for the default set, a
 * byte naming another pattern that holds the very same set written out, else written out here; a set other patterns
 * name is handed on to one of them before it changes (set_hand_on). 0; -1 no room: the pattern's entry holds what it
 * held. w NULL, or a bank of patterns from before 0.4.0 (c->legacy): the pattern alone, as that firmware wrote it */
static int commit_from(core_t *c, const pattern_t *pat, uint32_t idx, const project_t *w)
{
    uint8_t *at;
    uint32_t n = pattern_blank(pat) ? 0u : (uint32_t)pattern_packed_size(pat);   /* (an empty pattern: no bytes, as
                                                    * one never written; a time signature alone is not content) */
    uint32_t slen = 0, tail = 0, ref = GROOVE_PATTERNS, own = 0;
    sentry_t e;
    const uint8_t *b;
    /* (0.4.1) under a player's defaults an entry of no bytes is a pattern never used, which starts from them: only
     * a pattern that holds no steps, their LEN and their sounds is written so. Any other is written as what it
     * holds against the stock defaults (the stock set itself: its one byte, even with no steps before it), and reads
     * the same on a device without them */
    int ud = grv_ud.on && !c->legacy && w;
    if (ud && ud_blank(pat) && ud_is(c, w)) {
        set_hand_on(c, idx);
        return project_bank_resize(c->prj, idx, 0, &at) ? -1 : 0;
    }
    if (c->legacy || !w) {
        if (project_bank_resize(c->prj, idx, n, &at))
            return -1;
        if (n && pattern_pack(pat, at, n) == (int)n)
            at[2] = PATTERN_LEGACY;
        return 0;
    }
    b = entry(c, idx, &e);
    if (!sset_equal(w, c->defs)) {
        slen = (uint32_t)sset_size(w, c->defs);
        own = e.kind == SSK_LIT && e.slen == slen && sset_same(w, c->defs, b + e.plen, slen);
        if (!own)
            ref = set_find(c, idx, w, 0, slen);
    }
    if (e.kind == SSK_LIT && !own)
        set_hand_on(c, idx);
    tail = !slen ? (n || ud ? 1u : 0u) : ref < GROOVE_PATTERNS ? 1u : slen + 3u;
    if (project_bank_resize(c->prj, idx, n + tail, &at))
        return -1;
    if (n)
        pattern_pack(pat, at, n);     /* (the size is exact) */
    if (!slen) {
        if (tail)
            at[n] = SSET_T_DEFAULT;
    } else if (ref < GROOVE_PATTERNS) {
        at[n] = (uint8_t)ref;
    } else {
        sset_pack(w, c->defs, at + n, slen);
        set_tail(at + n + slen, slen);
    }
    return 0;
}

/* the head that holds the queued pattern's sounds: the stage's, or (a pattern from before 0.4.0) the working set */
static const project_t *queued_set(const core_t *c) { return c->q_set ? c->stage : c->prj; }

/* the pattern waiting in the spare slot with edits the bank had no room for (CORE_MEM_OWED: core_poll) into the bank
 * now: 0 done, or none waits; -1 still no room (it stays there, queued) */
static int settle(core_t *c)
{
    if (!(c->mem & CORE_MEM_OWED))
        return 0;
    if (c->pat_queued != CORE_NONE && commit_from(c, c->slot[(c->seq.cur ^ 1u) & 1u], c->pat_queued, queued_set(c)))
        return -1;
    c->mem = (uint8_t)(c->mem & ~CORE_MEM_OWED);
    return 0;
}

int core_commit(core_t *c)
{
    sets_sync(c);
    return settle(c) ? -1 : commit_from(c, core_pat(c), c->pat_cur, c->prj);
}

int core_take_full(core_t *c)
{
    int r = (c->mem & CORE_MEM_SAY) != 0;
    c->mem = (uint8_t)(c->mem & ~CORE_MEM_SAY);
    return r;
}

/* while playing: pattern idx into the spare slot, to take over at the end of the one playing (1); the one playing
 * itself: nothing queued (0). The pattern playing goes to the bank first (0.3.6: the hand-over's commit came too
 * late to refuse anything): -1 the bank has no room for it as it is, and nothing changes, as for a pick while
 * stopped: it plays on with its edits, and a pattern already queued stays queued */
static int queue_pattern(core_t *c, uint32_t idx)
{
    pattern_t *spare;
    sentry_t e;
    const uint8_t *blob;
    if (c->mem & CORE_MEM_OWED) {     /* (the spare holds the only copy of the pattern queued: it stays) */
        if (idx == c->pat_queued)
            return 1;
        if (settle(c))
            return -1;
    }
    if (idx != c->pat_cur && sets_ready(c, idx))
        return -1;
    seq_req_unqueue(&c->seq);         /* the render will not take the spare over while it is rewritten */
    if (idx != c->pat_cur && commit_from(c, core_pat(c), c->pat_cur, c->prj)) {
        if (c->pat_queued != CORE_NONE && c->seq.queue_gen != c->seq.queue_done)
            seq_req_queue(&c->seq);   /* (the one that waited: still to come, its sounds still staged) */
        return -1;
    }
    c->stage_on = c->q_set = 0;       /* (nothing is queued now: the stage is the main loop's) */
    c->pat_queued = CORE_NONE;
    if (idx == c->pat_cur)
        return 0;
    spare = c->slot[(c->seq.cur ^ 1u) & 1u];
    blob = entry(c, idx, &e);
    if (pattern_unpack(spare, blob, e.plen))
        pattern_clear(spare);
    if (!c->prj->bank_len[idx])
        ud_pat(spare, 0);
    sig_inherit(spare, c->prj->bank_len[idx], pattern_beats(core_pat(c)), core_pat(c)->unit);
    c->q_set = (uint8_t)set_of(c, idx, c->stage);   /* its sounds wait with it: the render takes both at the end */
    c->stage_on = c->q_set;
    c->pat_queued = (uint8_t)idx;
    c->pc_pat[(c->seq.cur ^ 1u) & 1u] = (uint8_t)idx;
    seq_req_queue(&c->seq);
    return 1;
}

/* ---- the pattern chain (docs/DESIGN.md § Sequencer): every hand-over is the queue's, at the pattern's end ---- */
/* the chain's first entry holding pat from entry `from` on, round the list (CORE_CHAIN_PAUSED: it holds none) */
static uint8_t chain_place(const core_t *c, uint32_t pat, uint32_t from)
{
    const project_chain_t *h = &c->prj->chain;
    uint32_t i;
    for (i = 0; i < h->n; i++)
        if (h->pat[(from + i) % h->n] == pat)
            return (uint8_t)((from + i) % h->n);
    return CORE_CHAIN_PAUSED;
}

uint32_t core_picked(const core_t *c)
{
    return c->pat_queued != CORE_NONE && c->chain_to == CORE_NONE ? c->pat_queued : c->pat_cur;
}

void core_chain_changed(core_t *c)
{
    if (c->chain_pos == CORE_NONE)
        return;
    sets_sync(c);
    core_poll(c);                     /* (a hand-over that happened is taken in first) */
    if (c->chain_pos == CORE_NONE)
        return;
    if (c->chain_to != CORE_NONE && c->pat_queued != CORE_NONE) {   /* (the chain's own hand-over, armed for the list
                                                                     * as it was: off) */
        seq_req_unqueue(&c->seq);
        c->stage_on = c->q_set = 0;
        c->pat_queued = CORE_NONE;
    }
    /* running: from the pattern playing's place in the list as it is now; core_poll arms what follows */
    c->chain_pos = chain_place(c, c->pat_cur, c->chain_pos < c->prj->chain.n ? c->chain_pos : 0u);
    c->chain_to = CORE_NONE;
}

static int undo_into(core_t *c, pattern_t *p);

void core_poll(core_t *c)
{
    const project_chain_t *h = &c->prj->chain;
    int took = 0;
    mutes_sync(c);                    /* (before the pattern left is committed, before another is queued) */
    if (c->pat_queued != CORE_NONE && !seq_queued(&c->seq) && !c->stage_on) {
        /* the queued pattern took over, and its sounds with its first step (stage_on: the render's sets_take): the
         * old slot (now the spare) goes back to the bank with the sounds it left (now the stage's) */
        const pattern_t *old = c->slot[(c->seq.cur ^ 1u) & 1u];
        uint8_t was = c->pat_cur;
        mutes_sync(c);                /* (it took over since the look above: the pattern left's mutes first) */
        c->mem = (uint8_t)(c->mem & ~CORE_MEM_OWED);   /* (one that waited in the spare for room: it plays now) */
        c->pat_cur = c->pat_queued;
        c->prj->pattern = c->pat_cur;
        c->pat_queued = CORE_NONE;
        c->seq.queue_on = 0;
        if (c->gen_pend && c->undo_len)   /* (a GEN preview pending: the pattern leaves as it was before it) */
            (void)undo_into(c, c->slot[(c->seq.cur ^ 1u) & 1u]);
        c->undo_len = c->gen_pend = 0;
        took = 1;
        if (c->q_set)
            c->set_gen = (uint8_t)(c->set_gen + 1u);
        if (commit_from(c, old, was, queued_set(c))) {
            /* no room for it as its last edits left it (they came after it was queued: queue_pattern put it in
             * the bank then). It stays in the spare slot as it is, queued to come back at the end of this one,
             * and MEMORY FULL is said: nothing is dropped, and nothing else gets the slot until the bank has
             * room for it (settle) */
            c->pat_queued = was;
            c->pc_pat[(c->seq.cur ^ 1u) & 1u] = was;
            c->chain_to = CORE_NONE;  /* (not the chain's own hand-over) */
            c->mem |= CORE_MEM_OWED | CORE_MEM_SAY;
            c->stage_on = c->q_set;   /* (its sounds wait in the stage, to come back with it) */
            seq_req_queue(&c->seq);
        } else {
            c->q_set = 0;
        }
    }
    if (!h->on || !h->n || !(c->seq.tp.playing || c->seq.tp.req_play)) {
        /* stopped, or CHAIN off: not followed, and its own armed hand-over is off (the pattern playing stays; one
         * picked by hand stays queued, as without a chain) */
        if (c->chain_to != CORE_NONE && c->pat_queued != CORE_NONE && !sets_took(c)) {
            seq_req_unqueue(&c->seq);
            c->stage_on = c->q_set = 0;
            c->pat_queued = CORE_NONE;
        }
        c->chain_pos = c->chain_to = CORE_NONE;
        c->mem = (uint8_t)(c->mem & ~CORE_MEM_HELD);
        c->seq.last_arm = 0;          /* (LAST: only a queue then) */
        return;
    }
    if (c->chain_pos == CORE_NONE) {  /* CHAIN went on while playing, or the clock in started it: from the pattern
                                       * playing's place (PLAY sets the first entry itself: core_play) */
        c->chain_pos = chain_place(c, c->pat_cur, 0);
        c->chain_to = CORE_NONE;
    } else if (took) {                /* the chain's own next, or a pattern picked by hand: on from its place in
                                       * the list after the entry that played; not in the list: paused */
        c->chain_pos = c->chain_to < h->n && h->pat[c->chain_to] == c->pat_cur
                           ? c->chain_to
                           : chain_place(c, c->pat_cur, c->chain_pos < h->n ? c->chain_pos + 1u : 0u);
        c->chain_to = CORE_NONE;
    } else if (c->chain_to < h->n && c->pat_queued == CORE_NONE && c->seq.ends != c->chain_ends) {
        c->chain_pos = c->chain_to;   /* the pattern followed itself: the next entry is it again */
        c->chain_to = CORE_NONE;
    }
    /* what follows the entry playing, armed once its first step is out (a pattern queued before step 0 would take
     * over on it) and no pattern picked by hand waits: its pattern queued, or (the same pattern again) the next
     * end waited for */
    if (c->chain_pos < h->n && c->chain_to == CORE_NONE && c->pat_queued == CORE_NONE && c->seq.tp.playing
        && c->seq.pnext && !((c->mem & CORE_MEM_HELD) && c->seq.ends == c->chain_ends)) {
        c->chain_to = (uint8_t)((c->chain_pos + 1u) % h->n);
        /* LAST: the pass of the entry armed ends in another pattern when the entry after it is one (latched by the
         * render as that pass starts: its first step comes before this poll could queue what follows it) */
        c->seq.last_arm = (uint8_t)(h->pat[(c->chain_to + 1u) % h->n] != h->pat[c->chain_to]);
        if (queue_pattern(c, h->pat[c->chain_to]) < 0) {
            /* no room in the bank for the pattern playing: the chain waits on it (it plays again), MEMORY FULL
             * is said the first time, and the next is tried again a pass later */
            if (!(c->mem & CORE_MEM_HELD))
                c->mem |= CORE_MEM_SAY;
            c->mem |= CORE_MEM_HELD;
            c->chain_to = CORE_NONE;
            c->seq.last_arm = 0;
        } else {
            c->mem = (uint8_t)(c->mem & ~CORE_MEM_HELD);
        }
        c->chain_ends = c->seq.ends;
    }
}

int core_pick_pattern(core_t *c, uint32_t idx)
{
    if (idx >= GROOVE_PATTERNS)
        return -1;
    (void)core_gen_back(c);           /* (a GEN preview pending: the pattern left goes as it was before it) */
    sets_sync(c);
    core_poll(c);
    if (!c->seq.tp.playing && !c->seq.tp.req_play) {
        uint32_t f;
        if (idx == c->pat_cur)
            return 0;
        if ((c->mem & CORE_MEM_OWED) && idx == c->pat_queued) {
            /* the pattern waiting in the spare slot for room: that copy is the one to go to (the bank's is older),
             * and its sounds, which wait in the stage */
            if (commit_from(c, core_pat(c), c->pat_cur, c->prj))
                return -1;
            seq_req_unqueue(&c->seq);
            f = L(c);
            *core_pat(c) = *c->slot[(c->seq.cur ^ 1u) & 1u];
            if (c->q_set)
                sets_land(c);
            U(c, f);
            if (c->q_set)
                c->set_gen = (uint8_t)(c->set_gen + 1u);
            c->stage_on = c->q_set = 0;
            c->mem = (uint8_t)(c->mem & ~CORE_MEM_OWED);
            c->pat_queued = CORE_NONE;
            c->pat_cur = (uint8_t)idx;
            c->prj->pattern = (uint8_t)idx;
            c->undo_len = 0;
            mutes_from_pat(c);
            return 0;
        }
        if (sets_ready(c, idx) || core_commit(c))
            return -1;
        c->pat_queued = CORE_NONE;
        seq_req_unqueue(&c->seq);
        c->stage_on = c->q_set = 0;
        {
            uint32_t beats = pattern_beats(core_pat(c)), unit = core_pat(c)->unit;
            if (unpack_into(c, core_pat(c), idx))
                pattern_clear(core_pat(c));
            if (!c->prj->bank_len[idx])
                ud_pat(core_pat(c), 0);
            sig_inherit(core_pat(c), c->prj->bank_len[idx], beats, unit);
        }
        if (set_of(c, idx, c->stage)) {   /* its own sounds, at once (the stage: nothing is queued) */
            f = L(c);
            sets_land(c);
            U(c, f);
            c->set_gen = (uint8_t)(c->set_gen + 1u);
        }
        c->pat_cur = (uint8_t)idx;
        c->prj->pattern = (uint8_t)idx;
        c->undo_len = 0;
        mutes_from_pat(c);            /* (MUTES PATTERN: its own, at once; an empty pattern: nothing muted) */
        return 0;
    }
    c->chain_to = CORE_NONE;          /* (a pick by hand: not the chain's own hand-over; core_poll finds its place,
                                       * and arms the chain's own next again when the pick is taken back) */
    return queue_pattern(c, idx);
}

void core_play(core_t *c)
{
    const project_t *P = c->prj;
    /* from stopped with REC armed: the count-in first (INT clock only: an EXT clock's start is the clock's) */
    int start = !(c->seq.tp.req_play ? c->seq.tp.req_play == 1u : c->seq.tp.playing);
    if (start && P->chain.on && P->chain.n && core_pick_pattern(c, P->chain.pat[0]) == 0)
        c->chain_pos = 0;             /* CHAIN: PLAY starts at its first entry (stopped: picked at once); core_poll
                                       * arms the second once the first step is out */
    if (start)                        /* LAST: the first pass ends in another pattern when the chain's second entry
                                       * is one (seq.c start latches it) */
        c->seq.last_arm = (uint8_t)(P->chain.on && P->chain.n > 1u && c->chain_pos == 0u
                                    && P->chain.pat[1] != P->chain.pat[0]);
    /* (COUNT-IN bars of the pattern about to play: its bar's steps, 128 at most) */
    c->seq.tp.req_pre = (uint8_t)(start && c->seq.rec && P->clock == CLOCK_INT && P->rec.count_in < CI_COUNT
                                  ? P->rec.count_in * pattern_bar(core_pat(c)) : 0u);
    transport_req_toggle(&c->seq.tp);
}

void core_set_rec(core_t *c, int on) { c->seq.rec = (uint8_t)(on != 0); }

uint32_t core_lock_seed(const core_t *c, uint32_t track)
{
    uint32_t sd = c->seq.lk_cap[GROOVE_TRK(track)];
    return sd ? sd : c->prj->seed | 1u;   /* (nothing played yet: the dice as PLAY starts them) */
}

void core_set_lock(core_t *c, uint32_t track, int on)
{
    track_t *k = &c->prj->trk[GROOVE_TRK(track)];
    uint32_t f;
    if ((k->lock != 0u) == (on != 0))
        return;
    f = L(c);                         /* (the seed's two words and the flag together: the render reads them so) */
    project_set_lock_seed(c->prj, GROOVE_TRK(track), on ? core_lock_seed(c, track) : 0u);
    k->lock = (uint8_t)(on != 0);
    U(c, f);
}

uint32_t core_count_beat(const core_t *c)
{
    float bt = (float)pattern_beat(core_pat((core_t *)c)) * seq_spp(&c->seq);   /* (the signature's beat) */
    int32_t rem = (int32_t)(c->seq.cnt_at - c->seq.frames);
    if (!c->seq.counting || !c->seq.tp.playing)
        return 0;
    return rem <= 1 ? 1u : (uint32_t)((float)(rem - 1) / bt) + 1u;
}

uint32_t core_count_beats(const core_t *c, uint32_t *bar)
{
    const pattern_t *p = core_pat((core_t *)c);
    uint32_t n = c->prj->rec.count_in < CI_COUNT ? c->prj->rec.count_in : 0u;
    if (bar)
        *bar = pattern_beats(p);
    return n * pattern_beats(p);
}

void core_set_bpm(core_t *c, int32_t bpm)
{
    c->prj->bpm = (uint16_t)transport_clamp_bpm(bpm);
    transport_req_bpm(&c->seq.tp, c->prj->bpm);
}

static void mute_flip(core_t *c, uint32_t w, uint32_t bit, uint32_t tm)   /* the timing first, then the change */
{
    uint32_t b = 1u << bit;
    c->seq.at_bar[w] = (uint16_t)(tm == MT_BAR ? c->seq.at_bar[w] | b : c->seq.at_bar[w] & ~b);
    c->seq.at_pat[w] = (uint16_t)(tm == MT_PAT ? c->seq.at_pat[w] | b : c->seq.at_pat[w] & ~b);
    c->seq.want[w] = (uint16_t)(c->seq.want[w] ^ b);
    mutes_to_pat(c, w);
}

void core_toggle_mute(core_t *c, uint32_t t)
{
    mutes_sync(c);
    mute_flip(c, SM_MUTE, GROOVE_TRK(t), MT_NOW);
}
void core_toggle_solo(core_t *c, uint32_t t) { mute_flip(c, SM_SOLO, GROOVE_TRK(t), MT_NOW); }

/* (a pattern that just took over with its own mutes, before core_poll has followed: what plays, nothing waiting) */
static int mutes_stale(const seq_t *s, uint32_t w) { return SM_PAT(w) && s->mtake != s->mseen; }

uint32_t core_mute_waiting(const core_t *c, uint32_t w)
{
    const seq_t *s = &c->seq;
    if (w >= SM_N || mutes_stale(s, w))
        return 0;
    return (uint32_t)((s->want[w] ^ s->shown[w]) & (s->at_bar[w] | s->at_pat[w]));
}

uint32_t core_mute_view(const core_t *c, uint32_t w)
{
    const seq_t *s = &c->seq;
    uint32_t now;
    if (w >= SM_N)
        return 0;
    if (mutes_stale(s, w))
        return s->shown[w];
    now = (uint32_t)((s->want[w] ^ s->shown[w]) & ~(s->at_bar[w] | s->at_pat[w]));
    return (s->shown[w] ^ now) & 0xFFFFu;
}

int core_mute_tap(core_t *c, uint32_t w, uint32_t bit, int inv)
{
    uint32_t tm = c->prj->perf.mute_tm < MT_COUNT ? c->prj->perf.mute_tm : MT_NOW;
    if (w >= SM_N || bit >= 16u)
        return CORE_MT_NOW;
    mutes_sync(c);                    /* (MUTES PATTERN: the tap is the playing pattern's) */
    if (core_mute_waiting(c, w) >> bit & 1u) {   /* tapped again before it landed: it does not happen */
        c->seq.want[w] = (uint16_t)(c->seq.want[w] ^ (1u << bit));
        mutes_to_pat(c, w);
        return CORE_MT_CANCEL;
    }
    if (inv)
        tm = tm == MT_NOW ? MT_PAT : MT_NOW;
    if (!c->seq.tp.playing)           /* stopped: at once (the render lands everything while stopped anyway) */
        tm = MT_NOW;
    mute_flip(c, w, bit, tm);
    return tm == MT_NOW ? CORE_MT_NOW : CORE_MT_QUEUED;
}

uint32_t core_lane(const core_t *c, uint32_t track, uint32_t sound) { return project_track_lane(c->prj, track, sound); }

void core_live(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel)
{
    int kit = project_is_kit(c->prj, track);
    seq_live(&c->seq, track, core_lane(c, track, sound), kit ? sound : note, vel);
}

void core_live_chord(core_t *c, uint32_t track, uint32_t note, uint32_t vel, uint32_t k, uint32_t n)
{
    if (!project_is_kit(c->prj, track))
        seq_live_chord(&c->seq, track, core_lane(c, track, 0), note, vel, k, n);
}

void core_live_arp(core_t *c, uint32_t track, uint32_t note, uint32_t vel)
{
    if (!project_is_kit(c->prj, track))
        seq_live_arp(&c->seq, track, note, vel);
}

int core_set_engine(core_t *c, uint32_t track, uint32_t engine)
{
    uint32_t f, t = GROOVE_TRK(track), was;
    remap_t x;
    int r;
    sets_sync(c);                     /* (a pattern that just took over: the engine changed is its own) */
    was = c->prj->trk[t].engine;
    /* the bank's room first, against the selectors the change will leave (a KIT with no slot left: refused below as
     * that) */
    if (engine != was && engine < ENG_COUNT
        && !(engine == ENG_KIT && project_kit_used(c->prj) == (1u << GROOVE_KIT_SLOTS) - 1u)) {
        remap_begin(c, t, &x, 0);
        x.n = project_sel_engine(c->prj, track, engine);
        x.nkit = (uint8_t)(engine == ENG_KIT);
        x.midi = (uint8_t)(engine == ENG_MIDI);
        if (remap_fits(c, t, &x))
            return -2;
    }
    f = L(c);
    remap_begin(c, t, &x, 0);
    r = project_set_engine(c->prj, track, engine);
    if (!r && engine != was)
        remap_end(c, t, &x);
    U(c, f);
    if (!r && engine != was && remap_bank(c, t, &x, 0))
        c->mem |= CORE_MEM_SAY;       /* (never: checked above) */
    return r;
}

int core_set_kit_size(core_t *c, uint32_t track, uint32_t sounds)
{
    uint32_t f = L(c);
    int r = project_set_kit_size(c->prj, track, sounds);
    U(c, f);
    return r;
}

/* ------------------------------------------------------------------ edits --- */
void core_undo_mark(core_t *c)
{
    int n = pattern_pack(core_pat(c), c->undo, GROOVE_UNDO_BYTES);
    c->undo_len = (uint16_t)(n > 0 ? n : 0);   /* too big to keep: no undo for this edit */
    c->undo_whole = 0;
    c->undo_set = 0;
    c->gen_pend = 0;                  /* (another edit after a GEN preview: the preview stays, committed) */
}

/* the snapshot into p: its mutes as they are (they are not an edit's to undo), but an UNDO that puts a whole pattern
 * back (CLEAR PATTERN, a pattern's paste) brings its own, and a pattern's paste undone the sounds it replaced */
static int undo_into(core_t *c, pattern_t *p)
{
    uint16_t keep[SM_PAT_N];
    uint32_t f, k;
    int r;
    for (k = 0; k < SM_PAT_N; k++)
        keep[k] = *pat_mutes(p, k);
    f = L(c);
    r = pattern_unpack(p, c->undo, c->undo_len);
    if (c->undo_whole && c->undo_set)
        set_put(c, c->undo + c->undo_len, c->undo_slen);
    if (!c->undo_whole)
        for (k = 0; k < SM_PAT_N; k++)
            *pat_mutes(p, k) = keep[k];
    U(c, f);
    return r;
}

int core_undo(core_t *c)
{
    int r;
    c->gen_pend = 0;
    if (!c->undo_len)
        return -1;
    mutes_sync(c);
    sets_sync(c);
    r = undo_into(c, core_pat(c));
    c->undo_len = 0;
    if (c->undo_whole)
        mutes_from_pat(c);
    c->undo_whole = c->undo_set = 0;
    return r;
}

int core_gen_back(core_t *c)
{
    if (!c->gen_pend || !c->undo_len) {
        c->gen_pend = 0;
        return 0;
    }
    (void)core_undo(c);
    return 1;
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
            n[0] = c->prj->trk[GROOVE_TRK(track)].note;
    }
    st->flags |= SF_TRIG;
}

int32_t core_lock_base(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t pid)
{
    int32_t low = pid == PID_NOTE ? pattern_low_note(core_pat(c), lane, step) : -1;
    return low >= 0 ? low : project_lane_base(c->prj, track, lane, pid);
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

/* a page's lanes: the melodic track's, a KIT's 11 of lane's section (a SIZE 22 kit's page is a section's) */
static uint32_t page_lane0(const core_t *c, uint32_t track, uint32_t lane, uint32_t *n)
{
    if (!project_is_kit(c->prj, track) || lane < GROOVE_TRACKS || lane >= GROOVE_LANES) {
        *n = 1u;
        return project_is_kit(c->prj, track) ? project_lane0(c->prj, track) : GROOVE_TRK(track);
    }
    *n = GROOVE_KIT_SOUNDS;
    return GROOVE_TRACKS + (lane - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS * GROOVE_KIT_SOUNDS;
}

void core_copy_page(core_t *c, uint32_t track, uint32_t lane, uint32_t page)
{
    uint32_t n, l0 = page_lane0(c, track, lane, &n);
    if (project_is_kit(c->prj, track) && n == 1u)
        n = GROOVE_KIT_SOUNDS;
    pattern_copy_steps(core_pat(c), (pclip_t *)(void *)c->clip, l0, n, page * GROOVE_PAGE_STEPS, GROOVE_PAGE_STEPS);
    c->clip_kind = CLIP_PAGE;
    c->clip_track = (uint8_t)track;
}

/* the pattern and, behind its bytes, its sounds written out (0.4.0: a copy carries them; nothing for the default
 * set): -1 when both do not fit the clipboard */
int core_copy_pattern(core_t *c)
{
    int n, sl = -1;
    sets_sync(c);
    n = pattern_pack(core_pat(c), c->clip, GROOVE_UNDO_BYTES);
    if (n >= 0)
        sl = sset_pack(c->prj, c->defs, c->clip + n, GROOVE_UNDO_BYTES - (uint32_t)n);
    if (n < 0 || sl < 0) {
        c->clip_kind = CLIP_NONE;
        return -1;
    }
    c->clip_len = (uint16_t)n;
    c->clip_slen = (uint16_t)sl;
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
        uint32_t l0 = page_lane0(c, track, lane, &nl);
        if (project_is_kit(c->prj, track))
            nl = GROOVE_KIT_SOUNDS;   /* (onto lane's section) */
        k->nlanes = (uint8_t)(keep < nl ? keep : nl);   /* a kit page onto a melodic track: its first sound only */
        if (project_is_kit(c->prj, track))
            k->has_notes = 0;
        f = L(c);
        pattern_paste_steps(core_pat(c), k, l0, page * GROOVE_PAGE_STEPS);
        U(c, f);
        k->nlanes = keep;
        k->has_notes = keep_notes;
        return 0;
    }
    case CLIP_PATTERN:
        mutes_sync(c);
        sets_sync(c);
        if (c->legacy && sets_migrate(c)) {   /* (patterns from before 0.4.0 play with the set this would replace) */
            c->mem |= CORE_MEM_SAY;
            return -1;
        }
        c->undo_set = 0;
        if (c->undo_len) {            /* UNDO brings the sounds back with the steps: the set, behind the snapshot */
            int sl = sset_pack(c->prj, c->defs, c->undo + c->undo_len, GROOVE_UNDO_BYTES - c->undo_len);
            if (sl < 0)
                c->undo_len = 0;      /* (no room for both: no undo of this paste) */
            c->undo_slen = (uint16_t)(sl > 0 ? sl : 0);
            c->undo_set = 1;
        }
        f = L(c);
        r = pattern_unpack(core_pat(c), c->clip, c->clip_len);
        set_put(c, c->clip + c->clip_len, c->clip_slen);
        U(c, f);
        c->undo_whole = 1;
        mutes_from_pat(c);            /* (the pattern copied brings its own mutes: MUTES PATTERN plays them) */
        return r;
    default:
        return -1;
    }
}

/* a track's lanes (a KIT's every sound's, both sections of a SIZE 22): their count */
static uint32_t track_lanes(const core_t *c, uint32_t t, uint8_t *lanes)
{
    uint32_t n = project_lanes(c->prj, t), i;
    for (i = 0; i < n; i++)
        lanes[i] = (uint8_t)project_track_lane(c->prj, t, i);
    return n;
}

uint32_t core_double(core_t *c, uint32_t track)
{
    uint8_t lanes[GROOVE_KIT_MAX];
    uint32_t t, f = L(c), n = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (track >= GROOVE_TRACKS || t == track)
            n += (uint32_t)pattern_double_track(core_pat(c), t, lanes, track_lanes(c, t, lanes));
    U(c, f);
    return n;
}

void core_clear_track(core_t *c, uint32_t track)
{
    uint8_t lanes[GROOVE_KIT_MAX];
    uint32_t l, n = track_lanes(c, track, lanes), f = L(c);
    for (l = 0; l < n; l++)
        pattern_clear_lane(core_pat(c), lanes[l]);
    U(c, f);
}

void core_clear_pattern(core_t *c)
{
    pattern_t *p;
    ptrack_t keep[GROOVE_TRACKS];
    uint32_t t, f, beats, unit;
    mutes_sync(c);
    sets_sync(c);
    p = core_pat(c);
    beats = p->beats, unit = p->unit;
    f = L(c);
    for (t = 0; t < GROOVE_TRACKS; t++)
        keep[t] = p->trk[t];
    pattern_clear(p);                 /* (the step-FX lane and its own mutes too: an empty pattern; UNDO brings
                                       * it all back) */
    for (t = 0; t < GROOVE_TRACKS; t++)
        p->trk[t] = keep[t];          /* (the lengths, RESETs, SPEEDs and swings stay, and the time signature) */
    p->beats = (uint8_t)beats;
    p->unit = (uint8_t)unit;
    U(c, f);
    c->undo_whole = 1;
    mutes_from_pat(c);                /* (MUTES PATTERN: nothing muted, at once) */
}

int core_reset_all(core_t *c)
{
    uint32_t t, k, f, pass;
    int r;
    mutes_sync(c);
    sets_sync(c);
    f = L(c);
    pattern_clear(core_pat(c));
    ud_pat(core_pat(c), 1);
    for (k = 0; k < SM_N; k++)
        c->seq.want[k] = c->seq.at_bar[k] = c->seq.at_pat[k] = 0;
    U(c, f);
    c->undo_len = 0;                  /* (the snapshot and the clipboard were the old engines') */
    c->undo_whole = 0;
    c->clip_kind = CLIP_NONE;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (project_lanes(c->prj, t) > GROOVE_KIT_SOUNDS)
            core_set_kit_size(c, t, GROOVE_KIT_SOUNDS);
    for (pass = 0; pass < 2u; pass++)   /* (the tracks that stop being a KIT first: a slot free for the one that is) */
        for (t = 0; t < GROOVE_TRACKS; t++) {
            uint32_t e = grv_ud.on ? grv_ud.rec[UD_ENG + t] : project_default_engine(t);   /* (0.4.1) */
            if ((e == ENG_KIT) == (pass != 0u) && (r = core_set_engine(c, t, e)) != 0)
                return r;
        }
    for (t = 0; t < GROOVE_TRACKS; t++)
        for (k = 0; k < 2u; k++)
            if ((r = core_set_insert(c, t, k, FX_NONE)) != 0)
                return r;
    f = L(c);
    project_reset_sounds(c->prj);
    {   /* (0.4.0: the tempo, swing and key are the pattern's too: the whole default set, as a pattern never used) */
        set_was_t w;
        set_before(c, &w);
        if (grv_ud.on)
            ud_set(c, c->prj);        /* (0.4.1: .. which under a player's defaults starts from those) */
        else
            sset_copy(c->prj, c->defs);
        set_after(c, &w);
    }
    U(c, f);
    c->set_gen = (uint8_t)(c->set_gen + 1u);
    return 0;
}

int core_quantize(core_t *c, uint32_t track, const uint8_t *steps, uint32_t nsteps)
{
    pattern_t *p = core_pat(c);
    uint8_t sel[GROOVE_MAX_STEPS], lanes[GROOVE_KIT_MAX];
    uint32_t grid = QG_STEPS(c->prj->quant), l, i, moved = 0, f, len = p->trk[GROOVE_TRK(track)].len, n;
    if (!grid)
        return -1;
    for (i = 0; i < GROOVE_MAX_STEPS; i++)
        sel[i] = 0;
    for (i = 0; i < nsteps; i++)
        if (steps[i] < GROOVE_MAX_STEPS)
            sel[steps[i]] = 1;
    n = track_lanes(c, track, lanes);
    f = L(c);
    for (l = 0; l < n; l++)
        moved += pattern_quantize(p, lanes[l], len, nsteps ? sel : 0, grid, c->prj->rec.qstr);
    U(c, f);
    return (int)moved;
}

/* MAP's and BREAK's lanes (docs/DESIGN.md § Sequencer, GEN): on a KIT each part on the first sound of its kind (a
 * kick, a snare before a clap, a closed hat before an open one: gen_part's rank by the model's General MIDI note), but
 * the selected sound takes its own kind's part (one of no kind: HATS), so any sound can be pointed at a part; a
 * melodic lane plays the KICK part. to[part]: its lane, GROOVE_LANES none. The selected lane's part */
uint32_t core_gen_parts(const core_t *c, uint32_t track, uint32_t lane, uint8_t *to)
{
    uint32_t n = project_lanes(c->prj, track), i, l, m, sel = GP_KICK, best[GP_COUNT] = {99, 99, 99};
    for (i = 0; i < GP_COUNT; i++)
        to[i] = GROOVE_LANES;
    if (!project_is_kit(c->prj, track)) {
        to[GP_KICK] = (uint8_t)lane;
        return GP_KICK;
    }
    for (i = 0; i < n; i++) {
        const ksound_t *k;
        l = project_track_lane(c->prj, track, i);
        k = project_lane_ks(c->prj, l);
        m = k ? ks_model(k->p) : DRUM_COUNT;
        m = gen_part(m < DRUM_COUNT ? DRUM_GM_NOTE[m] : 0u);
        if (l == lane)
            sel = m == GEN_NONE ? GP_HATS : m & 3u;
        else if (m != GEN_NONE && m >> 2 < best[m & 3u]) {
            best[m & 3u] = m >> 2;
            to[m & 3u] = (uint8_t)l;
        }
    }
    to[sel] = (uint8_t)lane;
    return sel;
}

int core_gen(core_t *c, uint32_t track, uint32_t lane, gen_t *g)
{
    pattern_t *p = core_pat(c);
    uint32_t t = GROOVE_TRK(track), f, i, r = 0, ty = g->k[GK_TYPE];
    uint8_t to[GP_COUNT];
    gen_lane_t o;                     /* (960 B of the main loop's stack) */
    g->note = c->prj->trk[t].note;
    g->scale = c->prj->scale;
    g->root = c->prj->root;
    if (g->op == GK_TYPE && (ty == GT_MAP || ty == GT_BREAK))
        (void)core_gen_parts(c, track, lane, to);
    else
        to[0] = (uint8_t)lane, to[1] = to[2] = GROOVE_LANES;
    for (i = 0; i < GP_COUNT; i++) {  /* (a lane at a time: one image on the stack) */
        if (to[i] >= GROOVE_LANES)
            continue;
        g->part = (uint8_t)i;
        r = gen_run(p, to[i], p->trk[t].len, g, &o);
        if (!r)
            return 0;
        f = L(c);
        gen_put(p, to[i], &o);
        U(c, f);
    }
    return (int)r;
}

void core_set_len(core_t *c, uint32_t track, uint32_t len)
{
    core_pat(c)->trk[GROOVE_TRK(track)].len = (uint8_t)(len < 1u ? 1u : len > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : len);
}

void core_set_reset(core_t *c, uint32_t track, uint32_t reset)
{
    core_pat(c)->trk[GROOVE_TRK(track)].reset = (uint8_t)(reset > PTRACK_RESET_MAX ? PTRACK_RESET_MAX : reset);
}

/* OUT (0.3.13): the render sends each note event where the track plays at that moment (dispatch), so a note sounding
 * when OUT flips got its note-off on the other side and hung. Under the lock: the track's voices let go (their
 * release), or the notes it has out over MIDI ended on the channel they went out on, then the byte */
__attribute__((noinline)) static void notes_end(core_t *c, uint32_t t, int midi)
{
    const track_t *k = &c->prj->trk[t];
    uint32_t i;
    if (midi) {
        for (i = 0; i < CORE_MNOTES; i++)
            if (c->mnote[t][i][0] != 0xFFu) {
                midi3(c, 0x80u | (c->mchan[t] != 0xFFu ? c->mchan[t] : k->chan), c->mnote[t][i][1], 0, 0);
                c->mnote[t][i][0] = c->mnote[t][i][1] = 0xFF;
            }
    } else {
        for (i = 0; i < GROOVE_VOICES; i++) {
            const vc_voice_t *v = &c->vp.v[i];
            if (v->on && v->gate && v->track == t)
                vpool_note_off(&c->vp, t, v->lane, v->note);
        }
    }
}

void core_set_route(core_t *c, uint32_t track, uint32_t route)
{
    uint32_t t = GROOVE_TRK(track), f;
    track_t *k = &c->prj->trk[t];
    route = route == ROUTE_MIDI ? ROUTE_MIDI : ROUTE_INT;
    if (k->route == route)
        return;
    f = L(c);
    notes_end(c, t, midi_track(c, t));
    k->route = (uint8_t)route;
    U(c, f);
}

/* a pattern that holds nothing: no steps and the default sounds (the one playing: as it is in RAM; another: its
 * bank entry; one from before 0.4.0 has no sounds of its own to count) */
int core_pattern_empty(const core_t *c, uint32_t idx)
{
    sentry_t e;
    if (idx == c->pat_cur)
        return ud_blank(c->slot[c->seq.cur & 1u])
               && (c->legacy || (grv_ud.on ? ud_is(c, c->prj) : sset_equal(c->prj, c->defs)));
    entry(c, idx, &e);
    return e.plen <= PATTERN_PACK_EMPTY && (e.kind == SSK_DEFAULT || e.kind == SSK_NONE);
}

/* the clipboard's pattern (core_copy_pattern) into the next empty pattern after the one playing, wrapping over all 64
 * (not the one PRESETS stands on: it may wait in the spare slot), with its sounds: named, when another pattern
 * holds the very same set written out, else written out. The pattern written; -1: none is empty; -2: the bank has
 * no room (nothing changed) */
int core_dup_pattern(core_t *c)
{
    uint32_t k, idx, f, n, sl, i, ref;
    uint8_t *at;
    const uint8_t *src = (const uint8_t *)c->clip;
    if (c->clip_kind != CLIP_PATTERN)
        return -1;
    for (k = 1; k < GROOVE_PATTERNS; k++) {
        idx = (c->pat_cur + k) % GROOVE_PATTERNS;
        if (idx != core_picked(c) && core_pattern_empty(c, idx))
            break;
    }
    if (k == GROOVE_PATTERNS)
        return -1;
    if (c->legacy && sets_migrate(c))
        return -2;
    n = c->clip_len > PATTERN_PACK_EMPTY ? c->clip_len : 0u;   /* (no steps: no pattern bytes) */
    sl = c->clip_slen;
    ref = sl ? set_find(c, idx, 0, src + c->clip_len, sl) : GROOVE_PATTERNS;
    f = L(c);
    if (project_bank_resize(c->prj, idx, n + (!sl ? (n ? 1u : 0u) : ref < GROOVE_PATTERNS ? 1u : sl + 3u), &at)) {
        U(c, f);
        return -2;
    }
    for (i = 0; i < n; i++)
        at[i] = src[i];
    if (!sl) {
        if (n)
            at[n] = SSET_T_DEFAULT;
    } else if (ref < GROOVE_PATTERNS) {
        at[n] = (uint8_t)ref;
    } else {
        for (i = 0; i < sl; i++)
            at[n + i] = src[c->clip_len + i];
        set_tail(at + n + sl, sl);
    }
    U(c, f);
    return (int)idx;
}

void core_set_speed(core_t *c, uint32_t track, uint32_t speed)
{
    core_pat(c)->trk[GROOVE_TRK(track)].speed = (uint8_t)(speed < SPD_COUNT ? speed : SPD_1);   /* (one byte: the
                                       * render places the track's next step at the new speed, seq.c speed_fire) */
}

void core_set_sig(core_t *c, uint32_t beats, uint32_t unit)
{
    uint32_t f = L(c);                /* (the signature and the lengths together) */
    pattern_set_sig(core_pat(c), beats, unit);
    U(c, f);
}

/* COND (0.5.5): the playing pattern's conductor, chord i set (i at the count: one added after the last), or removed
 * (the ones after it close up). Several bytes move: under the lock hook */
int core_cnd_set(core_t *c, uint32_t i, uint32_t root, uint32_t type, uint32_t len)
{
    pcond_t *d = &core_pat(c)->cnd;
    uint32_t f;
    if (i > d->n || i >= CND_MAX)
        return -1;
    f = L(c);
    cnd_put(d, i, root, type, len);
    if (i == d->n)
        d->n = (uint8_t)(i + 1u);
    U(c, f);
    return 0;
}

void core_cnd_del(core_t *c, uint32_t i)
{
    pcond_t *d = &core_pat(c)->cnd;
    uint32_t f, k;
    if (i >= d->n)
        return;
    f = L(c);
    for (k = i; k + 1u < d->n; k++)
        d->c[k][0] = d->c[k + 1u][0], d->c[k][1] = d->c[k + 1u][1];
    d->n--;
    d->c[d->n][0] = d->c[d->n][1] = 0;
    U(c, f);
}

/* a tick on the pattern's grid (1/24 of a 16th from its step 0) as the track's (1/24 of ITS step): its step where
 * it is then (its LEN, RESET and SPEED) and the part of the step gone; a count-in's (negative) scaled to the
 * track's steps */
static int32_t track_tick(const ptrack_t *pt, int32_t tick)
{
    uint32_t in, d = ptrack_ticks(pt), st;
    if (tick < 0)
        return d == PTICKS ? tick : -(int32_t)(((uint32_t)-tick * PTICKS + d / 2u) / d);
    st = ptrack_at(pt, (uint32_t)tick, 0, &in);
    return (int32_t)(st * QUANT_TICKS + (d == PTICKS ? in : (in * PTICKS + d / 2u) / d));
}

/* where a note played now is in the track's loop, in 1/24-step ticks (0: not to be recorded). During a count-in
 * only its last half step counts: a note there is early for step 0 (a negative tick, at most 11 early) */
static int rec_tick(const core_t *c, uint32_t track, int32_t *tick, uint32_t *len)
{
    const pattern_t *p = c->slot[c->seq.now_slot & 1u];
    const ptrack_t *pt = &p->trk[GROOVE_TRK(track)];
    float spp = seq_spp(&c->seq), frac;
    *len = ptrack_span(pt);           /* (a RESET under the length: the loop it plays) */
    if (!c->seq.tp.playing)
        return 0;
    spp = spp > 1.0f ? spp : 1.0f;
    if (pt->speed)                    /* (the track's own step: its frames) */
        spp *= SPD_MULT[pt->speed < SPD_COUNT ? pt->speed : 0u];
    if (c->seq.counting) {
        float rem = (float)(int32_t)(c->seq.cnt_at - c->seq.frames);
        int32_t t;
        if (rem > 0.5f * spp)
            return 0;
        t = -(int32_t)(rem * (float)QUANT_TICKS / spp + 0.5f);
        *tick = t < 1 - STEP_MICRO_MAX ? 1 - STEP_MICRO_MAX : t;
        return 1;
    }
    if (pt->speed) {                  /* another SPEED: the step it is on at this tick, and the frames into it */
        uint32_t in, d = ptrack_ticks(pt), st;
        float g = (float)c->seq.now_frames * (float)PTICKS * SPD_MULT[pt->speed < SPD_COUNT ? pt->speed : 0u] / spp, gi;
        uint32_t k = g > 0.0f ? (uint32_t)g : 0u;
        gi = g - (float)k;
        st = ptrack_at(pt, c->seq.now_pstep * PTICKS + k, 0, &in);
        *tick = (int32_t)(st * QUANT_TICKS) + (int32_t)(((float)in + gi) * (float)QUANT_TICKS / (float)d + 0.5f);
        return 1;
    }
    frac = (float)c->seq.now_frames / spp;
    *tick = (int32_t)ptrack_step(pt, c->seq.now_pstep, 0) * QUANT_TICKS
          + (int32_t)(frac * (float)QUANT_TICKS + 0.5f);
    return 1;
}

int core_rec_step(const core_t *c, uint32_t track)
{
    int32_t t, m;
    uint32_t len;
    if (!rec_tick(c, track, &t, &len))
        return -1;
    return (int)quant_split(t, len, &m);
}

/* a note into the steps at tick (1/24 steps in the track's loop of len), quantised: its step */
static uint32_t rec_put(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel, int32_t tick,
                        uint32_t len)
{
    pattern_t *p = core_pat(c);
    int32_t micro;
    uint32_t step, lane = core_lane(c, track, sound), k;
    step_t *st;
    tick = quant_tick(tick, len, QG_STEPS(c->prj->quant), c->prj->rec.qstr);
    step = quant_split(tick, len, &micro);
    st = pattern_step(p, lane, step);
    if (lane < GROOVE_TRACKS) {
        uint8_t *n = pattern_notes(p, lane, step);
        /* a second note on the same step in the same pass: the chord grows (up to 6) */
        if (c->rec_lane == lane && c->rec_step == step && c->seq.tp.step - c->rec_gstep <= 1u
            && (st->flags & SF_TRIG)) {
            for (k = 0; k < GROOVE_CHORD && n[k] != GROOVE_NOTE_NONE && n[k] != note; k++)
                ;
            if (k < GROOVE_CHORD)
                n[k] = (uint8_t)note;
        } else {
            n[0] = (uint8_t)note;
            for (k = 1; k < GROOVE_CHORD; k++)
                n[k] = GROOVE_NOTE_NONE;
        }
        c->prj->trk[GROOVE_TRK(track)].note = (uint8_t)note;
    }
    st->vel = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel);
    st->micro = (int8_t)micro;
    st->flags |= SF_TRIG;
    c->rec_lane = (uint8_t)lane;
    c->rec_step = (uint8_t)step;
    c->rec_gstep = c->seq.tp.step;
    return step;
}

int core_record(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel)
{
    int32_t tick;
    uint32_t len, lane = core_lane(c, track, sound), k, st;
    if (!rec_tick(c, track, &tick, &len))
        return -1;
    /* STRUM's join (seq.c strum_join): a note within 30 ms of the last one recorded on a track with STRUM TIME was
     * heard as part of its chord: it goes onto that chord's step, whatever the grid says, and the step's strum
     * plays them back */
    if (lane < GROOVE_TRACKS && lane == c->rec_lane && c->prj->trk[GROOVE_TRK(track)].p[PID_STRUM + ST_TIME] > 0
        && c->seq.frames - c->rec_at <= SEQ_STRUM_JOIN && c->seq.tp.step - c->rec_gstep <= 1u
        && (pattern_step(core_pat(c), lane, c->rec_step)->flags & SF_TRIG)) {
        uint8_t *n = pattern_notes(core_pat(c), lane, c->rec_step);
        for (k = 0; k < GROOVE_CHORD && n[k] != GROOVE_NOTE_NONE && n[k] != note; k++)
            ;
        if (k < GROOVE_CHORD)
            n[k] = (uint8_t)note;
        c->rec_at = c->seq.frames;
        return (int)c->rec_step;
    }
    st = rec_put(c, track, sound, note, vel, tick, len);
    c->rec_at = c->seq.frames;
    return (int)st;
}

static uint8_t len8(float steps)      /* a length in steps as step_t.len (1/8 steps, 1..STEP_LEN_MAX) */
{
    int32_t v = (int32_t)(steps * (float)STEP_LEN_UNIT + 0.5f);
    return (uint8_t)(v < 1 ? 1 : v > (int32_t)STEP_LEN_MAX ? (int32_t)STEP_LEN_MAX : v);
}

/* a fast arp's step: its chord from the arp's notes as played (up to 6; with OCTAVES, the room left filled an
 * octave up), its mode and rate */
static void arec_chord(core_t *c, uint32_t track, uint32_t step, const project_live_t *L)
{
    const seq_arp_t *a = &c->seq.arp[GROOVE_TRK(track)];
    uint8_t *nt = pattern_notes(core_pat(c), GROOVE_TRK(track), step), got[GROOVE_CHORD];
    uint32_t n = a->n < SEQ_ARP_NOTES ? a->n : SEQ_ARP_NOTES, k = 0, i, o;
    for (i = 0; i < n && k < GROOVE_CHORD; i++)
        got[k++] = a->note[i];
    for (o = 1; o < L->oct && k < GROOVE_CHORD; o++)
        for (i = 0; i < n && k < GROOVE_CHORD; i++)
            if (got[i] + 12u * o <= 127u)
                got[k++] = (uint8_t)(got[i] + 12u * o);
    if (!k)
        return;                       /* (the arp stopped since: the step keeps its note) */
    for (i = 0; i < GROOVE_CHORD; i++)
        nt[i] = i < k ? got[i] : GROOVE_NOTE_NONE;
    pattern_step(core_pat(c), GROOVE_TRK(track), step)->arp
        = ARP_MAKE(L->mode, live_rate_step_arp_at(L->rate, ptrack_ticks(&core_pat(c)->trk[GROOVE_TRK(track)])));
}

uint32_t core_record_arps(core_t *c)
{
    seq_arec_t e;
    uint32_t got = 0;
    while (seq_take_arec(&c->seq, &e)) {
        uint32_t t = GROOVE_TRK(e.track), len = ptrack_span(&core_pat(c)->trk[t]), step;
        const project_live_t *L = &c->prj->live[t];
        const ptrack_t *pt = &core_pat(c)->trk[t];
        /* (the arp runs on the 16th grid: its interval in the track's own steps) */
        float iv = pt->speed ? live_rate_steps(L->rate) / SPD_MULT[pt->speed < SPD_COUNT ? pt->speed : 0u]
                             : live_rate_steps(L->rate);
        int32_t tick = track_tick(pt, e.tick);
        step_t *st;
        got++;
        if (project_is_kit(c->prj, t) || tick < 1 - STEP_MICRO_MAX)
            continue;                 /* (a count-in's: only its last half step records, as a played note's) */
        if (live_rate_step_arp_at(L->rate, ptrack_ticks(pt)) == 0xFFu) {   /* one note a step or slower (or a rate
                                       * a step's arp has not, at the track's SPEED): each note onto its step */
            step = rec_put(c, t, 0, e.note, e.vel, tick, len);
            st = pattern_step(core_pat(c), t, step);
            st->arp = 0;
            step_set_ratchet(st, 1);
            st->len = len8(iv * (float)L->gate * 0.01f);
            c->arec_on = 0;
            continue;
        }
        /* faster than a step: the run's first note starts a step of its own arp, which grows with the run (up to
         * 16 steps, or the loop); the loop coming round, a new run or more than that starts the next */
        if (!c->arec_on || c->arec_track != t || (e.flags & ARF_START) || tick < c->arec_tick0
            || (float)(tick - c->arec_tick0) / (float)QUANT_TICKS + iv
                   > (float)(len < STEP_LEN_MAX / STEP_LEN_UNIT ? len : STEP_LEN_MAX / STEP_LEN_UNIT)) {
            step = rec_put(c, t, 0, e.note, e.vel, tick, len);
            st = pattern_step(core_pat(c), t, step);
            step_set_ratchet(st, 1);
            st->len = len8(iv);
            arec_chord(c, t, step, L);
            c->arec_on = 1;
            c->arec_track = (uint8_t)t;
            c->arec_step = (uint8_t)step;
            c->arec_tick0 = tick;
            continue;
        }
        st = pattern_step(core_pat(c), t, c->arec_step);
        st->len = len8((float)(tick - c->arec_tick0) / (float)QUANT_TICKS + iv);
        if (e.flags & ARF_CHG)        /* the notes held changed: the step's chord follows */
            arec_chord(c, t, c->arec_step, L);
    }
    return got;
}

void core_record_len(core_t *c, uint32_t lane, uint32_t step, uint32_t frames)
{
    float spp = seq_spp(&c->seq);
    uint32_t trk = project_lane_track(c->prj, lane), len;
    const ptrack_t *pt = &core_pat(c)->trk[GROOVE_TRK(trk < GROOVE_TRACKS ? trk : 0u)];
    if (trk < GROOVE_TRACKS && pt->speed)   /* (a length is in the track's own steps) */
        spp *= SPD_MULT[pt->speed < SPD_COUNT ? pt->speed : 0u];
    len = (uint32_t)((float)frames * (float)STEP_LEN_UNIT / (spp > 1.0f ? spp : 1.0f) + 0.5f);
    pattern_step(core_pat(c), lane, step)->len = (uint8_t)(len < 1u ? 1u : len > STEP_LEN_MAX ? STEP_LEN_MAX : len);
}
