/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The editor's copy of the machine (0.5.0, docs/REMOTE.md § The editor), built for the browser by tools/build_wasm.sh
 * (--edit: OUT/edit.js + OUT/edit.wasm) from the firmware's own sources (app/src: the model, the control map, the
 * editor's protocol in core/edit.c). Nothing here draws: it answers what a view shows (as JSON) and turns an edit
 * into the frames that make it on the FM-1, by running the very calls the FM-1 runs on a copy and sending what
 * changed (POKE, LOCKS) or the call itself (VERB).
 *
 * Two roles, one an instance (each instance has its own memory: the core's statics are one machine's):
 *   editor  ew_init(0): the copy. The protocol module writes what the FM-1 sends straight into its regions
 *           (ew_region), then ew_sync; views: ew_json(J_*); edits: ew_set, ew_param, ew_step, ew_toggle, ew_note,
 *           ew_unlock, ew_unlock_range, ew_move, ew_add_note, ew_double, ew_verb -> frames (ew_frame / ew_frame_len), seq / gen / pat filled in by the sender
 *   device  ew_init(1): a stand-in FM-1 for the tests (tests/web/editor/): core/edit.c's side of the link on a
 *           machine that plays (the sequencer alone, no voices): ew_dev_in (a frame from the computer), ew_dev_run
 *           (ms of the device), ew_dev_out_* (what it sent), ew_dev_tel (its telemetry frame), and a hand on its
 *           panel (ew_dev_toggle, ew_dev_param, ew_dev_load)
 * The editor views (ew_json): J_TRACKS the 12 tracks; J_GRID the playing pattern's lanes and steps; J_PAGES a track's
 * pages laid out as the FM-1's knobs show them (every bank's four cells: label, value text, value, range, the LED's
 * 0..256, dimmed, a held step's lock, the list a choice steps along with its groups); J_MIXER the 12 strips; J_PATTERNS
 * the 64 patterns and the chain; J_SONG tempo, swing, key, time; J_LOCKS a step's locks. */
#include <emscripten.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "groove.h"
#include "plat.h"
#include "core/core.h"
#include "core/edit.h"
#include "core/remote.h"
#include "core/xfer.h"
#include "ctl/nav.h"
#include "fx/fx.h"
#include "engines/engine.h"
#include "seq/sset.h"

#define EW_KEEP EMSCRIPTEN_KEEPALIVE

/* ------------------------------------------------------------------ the machine --- */
static project_t prj;
static pattern_t pats[2];
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static core_t core;
static nav_t nav;
static int role;

/* frames out: the editor's for an edit, the device's to the computer */
#define EW_FRAMES 64u
static uint8_t outf[EW_FRAMES][ED_FRAME_MAX];
static uint32_t outn[EW_FRAMES], nout;
static void out_put(const uint8_t *f, uint32_t n)
{
    if (nout < EW_FRAMES && n <= ED_FRAME_MAX) {
        memcpy(outf[nout], f, n);
        outn[nout++] = n;
    }
}

/* ---- the device's side (role 1) ---- */
static ed_t dev_ed;
static uint32_t dev_ms = 1000u, dev_room = 384u, dev_sess = 1u, dev_frac;
static int dev_room_fn(uint32_t n) { return n <= dev_room && nout < EW_FRAMES; }
static void dev_send(const uint8_t *f, uint32_t n)
{
    out_put(f, n);
    dev_room -= n < dev_room ? n : dev_room;
}
static uint32_t dev_ms_fn(void) { return dev_ms; }
static uint32_t dev_sess_fn(void) { return dev_sess; }

EW_KEEP int ew_init(int r)
{
    static const core_hooks_t HK = {0, 0, 0, 0, 0, 0, 0};
    static const ed_io_t IO = {dev_room_fn, dev_send, dev_ms_fn, dev_sess_fn, 0};
    role = r;
    core_register_params();
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    (void)core_udefs_put(&core, 0);
    nav_init(&nav, &core);
    nout = 0;
    if (role == 1)
        ed_init(&dev_ed, &core, &nav, &IO, "0.5.0");
    return (int)sizeof(project_t);
}

/* ------------------------------------------------------------------ regions --- */
EW_KEEP uint8_t *ew_region(uint32_t r)
{
    return r == ED_R_HEAD ? (uint8_t *)&prj : r == ED_R_PAT ? (uint8_t *)core_pat(&core) : prj.bank;
}
EW_KEEP uint32_t ew_region_len(uint32_t r)
{
    return r == ED_R_HEAD ? ED_HEAD_BYTES : r == ED_R_PAT ? ED_PAT_BYTES : r == ED_R_BANK ? GROOVE_BANK_BYTES : 0u;
}
EW_KEEP uint32_t ew_bank_used(void) { return project_bank_used(&prj); }
EW_KEEP uint32_t ew_hash(uint32_t r, uint32_t n)
{
    return ed_hash(ew_region(r), n ? n : r == ED_R_BANK ? project_bank_used(&prj) : ew_region_len(r));
}
/* after the regions were written: the pattern they hold is pat (the FM-1's playing one) */
EW_KEEP void ew_sync(uint32_t pat)
{
    core.seq.cur = 0;                 /* (the copy's playing slot is always the first) */
    core.pat_cur = (uint8_t)(pat < GROOVE_PATTERNS ? pat : 0u);
    core.pat_queued = CORE_NONE;
    nav_fit(&nav);
}
EW_KEEP uint32_t ew_pat(void) { return core.pat_cur; }

static uint8_t fp[ED_FP_BYTES];
EW_KEEP uint8_t *ew_fp(void) { return fp; }
EW_KEEP uint32_t ew_fp_len(void) { return ed_fingerprint(fp, "", 0); }
EW_KEEP uint32_t ew_fp_cmp(void) { return ED_FP_CMP; }

EW_KEEP uint32_t ew_frames(void) { return nout; }
EW_KEEP uint8_t *ew_frame(uint32_t i) { return i < nout ? outf[i] : outf[0]; }
EW_KEEP uint32_t ew_frame_len(uint32_t i) { return i < nout ? outn[i] : 0u; }
EW_KEEP void ew_frames_clear(void) { nout = 0; }

/* ------------------------------------------------------------------- JSON --- */
static char *js;
static uint32_t jn, jcap;
static void jput(const char *s, uint32_t n)
{
    if (jn + n + 1u > jcap) {
        uint32_t cap = jcap ? jcap * 2u : 65536u;
        while (cap < jn + n + 1u)
            cap *= 2u;
        js = realloc(js, cap);
        jcap = cap;
    }
    memcpy(js + jn, s, n);
    jn += n;
    js[jn] = 0;
}
static void jc(const char *s) { jput(s, (uint32_t)strlen(s)); }
static void jf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void jf(const char *fmt, ...)
{
    char b[256];
    va_list a;
    int n;
    va_start(a, fmt);
    n = vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    jput(b, n < 0 ? 0u : n >= (int)sizeof b ? (uint32_t)sizeof b - 1u : (uint32_t)n);
}
static void jstr(const char *s)       /* a JSON string (the firmware's names: ASCII) */
{
    char b[2] = {0, 0};
    jc("\"");
    for (; s && *s; s++) {
        if (*s == '"' || *s == '\\')
            jc("\\");
        if ((unsigned char)*s < 32u)
            continue;
        b[0] = *s;
        jc(b);
    }
    jc("\"");
}
static void jbegin(void) { jn = 0; jput("", 0); }

/* ---------------------------------------------------------------- what is where --- */
static const char *const ENG[ENG_COUNT] = ENGINE_NAMES, *const ENGS[ENG_COUNT] = ENGINE_SHORT;
static const char *const FXN[FX_INSERT_COUNT] = FX_INSERT_NAMES;
static const char *const PAGE_NAMES[PAGE_COUNT] = {"SOUND", "ENV", "LFO", "FX", "GLOBAL", "EDIT", "ARP", "MIXER"};
/* the banks' titles as the FM-1's screen has them (app/src/ui/screen.c GRV_BANKS, GRV_KIT_BANKS: the UI is not in
 * this build; tests/web/editor/test_editor.mjs reads screen.c and fails when they part) */
static const char *const BANKS[PAGE_COUNT][NAV_GLO_BANKS] = {
    {"1", "2", "3", "4"},
    {"FILTER", "FILTER", "F ENV", "F ENV", "AMP ENV", "AMP ENV", "PITCH ENV"},
    {"LFO 1", "LFO 1", "LFO 2", "LFO 2", "LFO 3", "LFO 3"},
    {"INSERT 1", "INSERT 1", "INSERT 2", "INSERT 2", "DELAY", "DELAY", "REVERB", "REVERB"},
    {"TRACK", "ENGINE", "LO-FI", "TEMPO", "GROOVE", "FEEL", "KEY+TIME", "COND", "PERFORM", "MIDI", "MASTER 1",
     "MASTER 1", "MASTER 2", "MASTER 2", "EQ", "COMP", "COMP + LIMIT", "CHAIN", "DEVICE"},
    {"STEP", "STEP", "ACCENT+SLIDE", "GEN 1 RHYTHM", "GEN 2 MOVE", "GEN 3 NOTES"},   /* (the GEN three: the FM-1's, not
                                                                                       * listed here) */
    {"LIVE CHORD", "STRUM", "LIVE ARP", "GATE+TAPER", "FOLLOW"},
    {"LEVEL", "PAN", "DLY SEND", "REV SEND"}};
static const char *const KIT_BANKS[NAV_KIT_BANKS] = {"DRUM 1-4", "DRUM 5-8", "MIX", "KIT"};
enum { D_QUANT, D_CHORD, D_LMODE, D_LRATE, D_SPEED, D_ENGINE, D_SWTYPE, D_TSWTYPE };   /* nav_def's */

static void select_on(uint32_t t, uint32_t s, int32_t step)   /* the copy's panel on track t, sound s, step held */
{
    nav.btn = 0;
    nav.mode = NM_NONE;
    nav.br = NB_NONE;
    nav.fx_held = nav.fx_latched = 0;
    nav.home_latched = 0;
    nav.track = (uint8_t)(t < GROOVE_TRACKS ? t : 0u);
    nav.sound[nav.track] = (uint8_t)(s < project_lanes(&prj, nav.track) ? s : 0u);
    nav.held = 0;
    nav.rec = 0;
    if (step >= 0 && step < (int32_t)GROOVE_MAX_STEPS) {
        nav.steppage = (uint8_t)(step / (int32_t)GROOVE_PAGE_STEPS);
        nav.held = (uint16_t)(1u << (step % (int32_t)GROOVE_PAGE_STEPS));
        nav.sel_step = (uint8_t)step;
    } else {
        nav.steppage = 0;
        nav.sel_step = 0;
    }
}

static const param_def_t *fxg_def(uint32_t id)
{
    uint32_t g = id >> 4, i = id & 15u, ty;
    switch (g) {
    case FXG_DLY: return i < DLY_N ? &FXD_PARAMS[i] : 0;
    case FXG_REV: return i < REV_N ? &FXR_PARAMS[i] : 0;
    case FXG_MST: return i < MST_N ? &FXM_PARAMS[i] : 0;
    case FXG_MINS1: case FXG_MINS2:
        ty = (uint32_t)prj.fx.mins[g - FXG_MINS1][0];
        ty = ty < FX_INSERT_COUNT ? ty : FX_NONE;
        return i < FXI_COUNT[ty] ? &FXI_PARAMS[ty][i] : 0;
    default: return 0;
    }
}
static int16_t *fxg_ptr(uint32_t id)
{
    uint32_t g = id >> 4, i = id & 15u;
    switch (g) {
    case FXG_DLY: return i < DLY_N ? &prj.fx.dly[i] : 0;
    case FXG_REV: return i < REV_N ? &prj.fx.rev[i] : 0;
    case FXG_MST: return i < MST_N ? &prj.fx.mst[i] : 0;
    case FXG_MINS1: case FXG_MINS2: return i < PRJ_MINS_N ? &prj.fx.mins[g - FXG_MINS1][i] : 0;
    default: return 0;
    }
}

static const param_def_t *pdef(uint32_t t, uint32_t s, uint32_t id)
{
    param_sel_t sel = project_sel(&prj, t, s);
    return params_def(&sel, id);
}
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* a slot's value, as stored (a list's: its id), and its range; 0: no value here */
static int slot_value(uint32_t k, uint32_t id, uint32_t t, uint32_t s, int32_t step, int32_t *v, int32_t *lo, int32_t *hi)
{
    const pattern_t *p = core_pat(&core);
    const param_def_t *d;
    uint32_t lane = project_track_lane(&prj, t, s);
    *lo = 0, *hi = 1;
    switch (k) {
    case NV_PARAM:
        if (!(d = pdef(t, s, id)))
            return 0;
        *lo = d->min, *hi = d->max;
        if (step >= 0) {
            int i = pattern_lock_find(p, lane, (uint32_t)step, id);
            *v = i >= 0 ? lock_value(p->lock[i]) : core_lock_base(&core, t, lane, (uint32_t)step, id);
        } else {
            *v = project_base(&prj, t, s, id);
        }
        return 1;
    case NV_FXG:
        if (!(d = fxg_def(id)) || !fxg_ptr(id))
            return 0;
        *lo = d->min, *hi = d->max, *v = *fxg_ptr(id);
        return 1;
    case NV_STEP: {
        const step_t *st;
        if (step < 0)
            step = nav.sel_step;
        st = pattern_step_c(p, lane, (uint32_t)step);
        switch (id) {
        case SV_VEL: *lo = 1, *hi = 127, *v = st->vel; break;
        case SV_LEN: *lo = 1, *hi = STEP_LEN_MAX, *v = st->len; break;
        case SV_MICRO: *lo = -STEP_MICRO_MAX, *hi = STEP_MICRO_MAX, *v = st->micro; break;
        case SV_PROB: *lo = 0, *hi = 100, *v = st->prob; break;
        case SV_COND: *lo = 0, *hi = COND_COUNT - 1, *v = st->cond; break;
        case SV_RATCH: *lo = 1, *hi = 8, *v = (int32_t)step_ratchet(st); break;
        case SV_RAMP: *lo = -100, *hi = 100, *v = st->ramp; break;
        case SV_SLIDE: *lo = 0, *hi = 1, *v = (st->flags & SF_SLIDE) != 0u; break;
        default: *v = (st->flags & SF_ACCENT) != 0u; break;
        }
        return 1;
    }
    case NV_TRACK: {
        const ptrack_t *pt = &p->trk[t];
        switch (id) {
        case TV_LEN: *lo = 1, *hi = GROOVE_MAX_STEPS, *v = pt->len; break;
        case TV_SWING: *lo = 49, *hi = 75, *v = pt->swing ? pt->swing : 49; break;
        case TV_ENGINE: *hi = ENG_COUNT - 1, *v = prj.trk[t].engine; break;
        case TV_ROUTE: *v = prj.trk[t].route == ROUTE_MIDI || prj.trk[t].engine == ENG_MIDI; break;
        case TV_CHAN: *hi = 15, *v = prj.trk[t].chan; break;
        case TV_KSIZE: *lo = GROOVE_KIT_SOUNDS, *hi = GROOVE_KIT_MAX, *v = (int32_t)project_lanes(&prj, t); break;
        case TV_RESET: *hi = PTRACK_RESET_MAX, *v = pt->reset; break;
        case TV_SWTYPE: *hi = SWT_COUNT, *v = prj.trk[t].swtype; break;
        case TV_LOCK: *hi = 1, *v = prj.trk[t].lock; break;
        default: *hi = SPD_COUNT - 1, *v = (int32_t)spd_place(pt->speed); break;
        }
        return 1;
    }
    case NV_LIVE: {
        const project_live_t *L = &prj.live[t];
        switch (id) {
        case LV_CHORD: *hi = CHD_COUNT - 1, *v = L->chord; break;
        case LV_NOTES: *lo = 1, *hi = LIVE_NOTES_MAX, *v = (int32_t)live_notes(L); break;
        case LV_VOICING: *hi = CV_COUNT - 1, *v = (int32_t)live_voicing(L); break;
        case LV_INVERT: *lo = -LIVE_INV_MAX, *hi = LIVE_INV_MAX, *v = L->invert; break;
        case LV_ARP: *hi = LA_COUNT - 1, *v = L->arp; break;
        case LV_MODE: *lo = ARP_UP, *hi = ARP_MODES - 1, *v = L->mode; break;
        case LV_RATE: *hi = AR_COUNT - 1, *v = L->rate; break;
        case LV_OCT: *lo = 1, *hi = LIVE_OCT_MAX, *v = L->oct; break;
        default: *lo = LIVE_GATE_MIN, *hi = 100, *v = L->gate; break;
        }
        return 1;
    }
    case NV_GLOBAL:
        switch (id) {
        case GV_BPM: *lo = GROOVE_BPM_MIN, *hi = GROOVE_BPM_MAX, *v = prj.bpm; break;
        case GV_SWING: *lo = 50, *hi = 75, *v = prj.swing; break;
        case GV_SCALE: *hi = SCALE_COUNT - 1, *v = prj.scale; break;
        case GV_ROOT: *hi = 11, *v = prj.root; break;
        case GV_CLOCK: *v = prj.clock; break;
        case GV_CLKOUT: *v = prj.clock_out; break;
        case GV_QUANT: *hi = QG_COUNT - 1, *v = prj.quant; break;
        case GV_QSTR: *hi = 100, *v = prj.rec.qstr; break;
        case GV_COUNTIN: *hi = CI_COUNT - 1, *v = prj.rec.count_in; break;
        case GV_CLICK: *hi = CK_COUNT - 1, *v = prj.rec.click; break;
        case GV_CLICKLVL: *hi = 100, *v = prj.rec.click_lvl; break;
        case GV_RATE: *hi = LR_COUNT - 1, *v = prj.lofi.rate; break;
        case GV_GRIT: *v = prj.lofi.grit; break;
        case GV_MUTETM: *hi = MT_COUNT - 1, *v = prj.perf.mute_tm; break;
        case GV_KEYVEL: *hi = 127, *v = prj.perf.key_vel == KV_FIXED ? prj.perf.key_lvl : 0; break;
        case GV_KEYS: *v = prj.perf.keys; break;
        case GV_BEND: *lo = PROJECT_BEND_MIN, *hi = PROJECT_BEND_MAX, *v = prj.bend; break;
        case GV_SCOPE: *v = prj.scope; break;
        case GV_BEATS: *lo = 1, *hi = SIG_BEATS_MAX, *v = (int32_t)pattern_beats(p); break;
        case GV_UNIT: *hi = SIG_UNITS - 1, *v = p->unit < SIG_UNITS ? p->unit : 0; break;
        case GV_MUTES: *v = prj.mutes; break;
        case GV_CHAIN: *v = prj.chain.on; break;
        case GV_CHLEN: *hi = PRJ_CHAIN, *v = prj.chain.n; break;
        case GV_CHSTEP: *hi = prj.chain.n ? prj.chain.n - 1 : 0, *v = (int32_t)nav_chain_cur(&nav); break;
        case GV_CHPAT: *hi = GROOVE_PATTERNS - 1, *v = prj.chain.n ? prj.chain.pat[nav_chain_cur(&nav)] : 0; break;
        case GV_SWTYPE: *hi = SWT_COUNT - 1, *v = prj.lofi.swtype; break;
        case GV_CND: *hi = p->cnd.n < CND_MAX ? p->cnd.n : CND_MAX - 1, *v = (int32_t)nav_cnd_cur(&nav); break;
        case GV_CROOT:                /* (0.5.5) -1 OFF: the free place, or a chord taken out */
            *lo = -1, *hi = 11, *v = nav_cnd_cur(&nav) < p->cnd.n ? (int32_t)cnd_root(&p->cnd, nav_cnd_cur(&nav)) : -1;
            break;
        case GV_CTYPE:
            *lo = 1, *hi = CHD_COUNT - 1;
            *v = nav_cnd_cur(&nav) < p->cnd.n ? (int32_t)cnd_type(&p->cnd, nav_cnd_cur(&nav)) : CHD_TRIAD;
            break;
        case GV_CLEN:
            *lo = 4, *hi = CND_LEN_MAX;
            *v = nav_cnd_cur(&nav) < p->cnd.n ? (int32_t)cnd_len(&p->cnd, nav_cnd_cur(&nav)) : (int32_t)CND_LEN_DEFAULT;
            break;
        default: return 0;            /* (CPU MODE, CLK OFS, PRG CHG: the device's own settings, not the project's) */
        }
        return 1;
    default:
        return 0;
    }
}

/* ------------------------------------------------------------------- edits --- */
static uint8_t snap_head[ED_HEAD_BYTES], snap_pat[ED_PAT_BYTES];
static void snap(void)
{
    memcpy(snap_head, &prj, ED_HEAD_BYTES);
    memcpy(snap_pat, core_pat(&core), ED_PAT_BYTES);
}
static void unsnap(void)
{
    memcpy(&prj, snap_head, ED_HEAD_BYTES);
    memcpy(core_pat(&core), snap_pat, ED_PAT_BYTES);
}

static uint32_t mark_next;            /* fl bit 0: undo mark; bits 1..6: expected engine + 1 for sound POKE */
static void frame(uint32_t sub, const uint8_t *body, uint32_t n)   /* body after seq fl gen pat */
{
    uint8_t b[ED_FRAME_MAX], f[ED_FRAME_MAX];
    b[0] = 0, b[1] = (uint8_t)mark_next, b[2] = 0, b[3] = 0;   /* (seq, gen, pat: the sender's) */
    mark_next = 0;
    memcpy(b + 4, body, n);
    out_put(f, ed_frame(f, sub, b, n + 4u));
}

/* the copy before (snap) against now: the lock pool's changes as LOCKS frames, every other field that changed as
 * POKE frames (runs of whole fields, ED_POKE_MAX bytes at most) */
#define EW_RUN 480u
static void diff(void)
{
    const pattern_t *a = (const pattern_t *)(const void *)snap_pat, *b = core_pat(&core);
    uint8_t e[5u * ED_LOCKS_MAX + 1u];
    uint32_t i = 0, j = 0, n = 0, r;
    while (i < a->nlock || j < b->nlock) {   /* (both sorted by key) */
        uint32_t x = i < a->nlock ? a->lock[i] : 0u, y = j < b->nlock ? b->lock[j] : 0u, w = 0, clr = 0;
        if (j >= b->nlock || (i < a->nlock && LOCK_KEY(x) < LOCK_KEY(y)))
            w = x, clr = 1, i++;
        else if (i >= a->nlock || LOCK_KEY(y) < LOCK_KEY(x))
            w = y, j++;
        else {
            w = y, i++, j++;
            if (x == y)
                continue;
        }
        e[1u + 5u * n] = (uint8_t)(LOCK_LANE(w) | (clr ? 64u : 0u));
        e[2u + 5u * n] = (uint8_t)LOCK_STEP(w), e[3u + 5u * n] = (uint8_t)LOCK_PID(w);
        e[4u + 5u * n] = (uint8_t)((uint32_t)lock_value(w) & 127u);
        e[5u + 5u * n] = (uint8_t)((uint32_t)lock_value(w) >> 7 & 127u);
        if (++n == ED_LOCKS_MAX) {
            e[0] = (uint8_t)n;
            frame(ED_LOCKS, e, 1u + 5u * n);
            n = 0;
        }
    }
    if (n) {
        e[0] = (uint8_t)n;
        frame(ED_LOCKS, e, 1u + 5u * n);
    }
    for (r = ED_R_HEAD; r <= ED_R_PAT; r++) {
        const uint8_t *was = r ? snap_pat : snap_head, *now = r ? (const uint8_t *)b : (const uint8_t *)&prj;
        uint32_t len = r ? ED_PAT_BYTES : ED_HEAD_BYTES, o = 0, s, u, at = 0, run = 0;
        while (o <= len) {
            int ch = 0;
            u = o < len ? ed_unit(r, o, &s) : 0u;
            if (u && r == ED_R_PAT && (o < (uint32_t)offsetof(pattern_t, beats)
                                       || (o >= (uint32_t)offsetof(pattern_t, lock) && o < (uint32_t)offsetof(pattern_t, cnd))))
                ;                     /* (the version, the pool's count, the pool: LOCKS's; 0.5.5: the conductor after
                                       * it is POKE's) */
            else if (u) {
                uint32_t k = 0;
                int step = r == ED_R_PAT && u == sizeof(step_t);
                for (k = 0; k < u; k++)
                    if ((was[o + k] ^ now[o + k]) & (step && !k ? (uint8_t)~SF_LOCKS : 0xFFu))
                        ch = 1;
            }
            if (run && (!ch || o + u - at > EW_RUN)) {
                uint8_t body[8u + EW_RUN + EW_RUN / 7u + 1u];
                uint32_t q = 0;
                body[q++] = (uint8_t)r, body[q++] = (uint8_t)(at & 127u), body[q++] = (uint8_t)(at >> 7 & 127u);
                body[q++] = (uint8_t)(at >> 14);
                q += xf_pack7(now + at, run, body + q);
                frame(ED_POKE, body, q);
                run = 0;
            }
            if (ch) {
                if (!run)
                    at = o;
                run = o + u - at;
            }
            o += u ? u : 1u;
        }
    }
}

static void verb(uint32_t v, const uint8_t *args, uint32_t n)
{
    uint8_t b[24];
    b[0] = (uint8_t)v;
    memcpy(b + 1, args, n);
    frame(ED_VERB, b, n + 1u);
}

/* a verb on the copy too (its effect predicted; the FM-1's own bytes follow): 0, or the refusal's ACK code */
static int verb_here(uint32_t v, const uint8_t *args, uint32_t n)
{
    uint8_t b[24];
    uint32_t r;
    b[0] = (uint8_t)v;
    memcpy(b + 1, args, n);
    r = v == ED_V_PICK || v == ED_V_PLAY || v == ED_V_UNDO || v == ED_V_PUNCH ? ED_A_OK : ed_verb(&core, &nav, b, n + 1u);
                                      /* (a pick or the transport: the FM-1's alone, it may queue; UNDO: the FM-1's
                                       * history, the copy has none: what it takes back arrives as DATA; a punch-in: the
                                       * FM-1's sound, a recording arrives as DATA) */
    if (r != ED_A_OK && r != ED_A_CLAMPED)
        return (int)r;
    verb(v, args, n);
    return 0;
}

/* set slot (kind, id) of track t / sound s (step >= 0: that step's lock or value) to v on the copy: 1 the copy changed
 * (frames by diff), 2 a verb went out, < 0 refused (-ED_A_*) */
static int set_slot(uint32_t k, uint32_t id, uint32_t t, uint32_t s, int32_t step, int32_t v)
{
    pattern_t *p = core_pat(&core);
    uint32_t lane = project_track_lane(&prj, t, s);
    const param_def_t *d;
    uint8_t a[20];
    int r;
    if (t >= GROOVE_TRACKS)
        return -ED_A_BAD;
    switch (k) {
    case NV_PARAM:
        if (!(d = pdef(t, s, id)))
            return -ED_A_DENIED;
        v = d->fmt == PF_DEST ? clampi(v, -1, PID_COUNT - 1) : params_clamp(d, v);
        if (step >= 0) {
            if (step >= (int32_t)GROOVE_MAX_STEPS || (d->flags & PF_NOLOCK))
                return -ED_A_DENIED;
            if (core_lock_set(&core, lane, (uint32_t)step, id, v))
                return -ED_A_LOCKS_FULL;
            if (!(pattern_step(p, lane, (uint32_t)step)->flags & SF_TRIG))   /* (as the panel: a held step's lock, its
                                                                             * trig) */
                core_step_toggle(&core, t, lane, (uint32_t)step, STEP_VEL_DEFAULT);
            return 1;
        }
        if (id == PID_INS1 || id == PID_INS2) {
            a[0] = (uint8_t)t, a[1] = (uint8_t)(id == PID_INS2), a[2] = (uint8_t)v;
            return (r = verb_here(ED_V_INSERT, a, 3)) ? -r : 2;
        }
        if (id == KP_MODEL) {
            a[0] = (uint8_t)t, a[1] = (uint8_t)s, a[2] = (uint8_t)v;
            return (r = verb_here(ED_V_MODEL, a, 3)) ? -r : 2;
        }
        project_set_base(&prj, t, s, id, v);
        return 1;
    case NV_FXG:
        if (!(d = fxg_def(id)) || !fxg_ptr(id))
            return -ED_A_DENIED;
        if ((id >> 4) >= FXG_MINS1 && !(id & 15u)) {
            a[0] = GROOVE_TRACKS, a[1] = (uint8_t)((id >> 4) - FXG_MINS1), a[2] = (uint8_t)clampi(v, 0, FX_INSERT_COUNT - 1);
            return (r = verb_here(ED_V_INSERT, a, 3)) ? -r : 2;
        }
        *fxg_ptr(id) = (int16_t)params_clamp(d, v);
        return 1;
    case NV_STEP: {
        step_t *st;
        if (step < 0 || step >= (int32_t)GROOVE_MAX_STEPS)
            return -ED_A_BAD;
        st = pattern_step(p, lane, (uint32_t)step);
        switch (id) {
        case SV_VEL: st->vel = (uint8_t)clampi(v, 1, 127); break;
        case SV_LEN: st->len = (uint8_t)clampi(v, 1, STEP_LEN_MAX); break;
        case SV_MICRO: st->micro = (int8_t)clampi(v, -STEP_MICRO_MAX, STEP_MICRO_MAX); break;
        case SV_PROB: st->prob = (uint8_t)clampi(v, 0, 100); break;
        case SV_COND: st->cond = (uint8_t)clampi(v, 0, COND_COUNT - 1); break;
        case SV_RATCH: step_set_ratchet(st, (uint32_t)clampi(v, 1, 8)); break;
        case SV_RAMP: st->ramp = (int8_t)clampi(v, -100, 100); break;
        case SV_SLIDE: st->flags = (uint8_t)(v ? st->flags | SF_SLIDE : st->flags & ~SF_SLIDE); break;
        default: st->flags = (uint8_t)(v ? st->flags | SF_ACCENT : st->flags & ~SF_ACCENT); break;
        }
        return 1;
    }
    case NV_TRACK:
        switch (id) {
        case TV_LEN: case TV_RESET: case TV_SPEED: {   /* (SCOPE ALL: every track's, as the panel's turn_track) */
            uint32_t k;
            for (k = 0; k < GROOVE_TRACKS; k++)
                if (k == t || prj.scope == SCOPE_ALL) {
                    if (id == TV_LEN)
                        core_set_len(&core, k, (uint32_t)clampi(v, 1, GROOVE_MAX_STEPS));
                    else if (id == TV_RESET)
                        core_set_reset(&core, k, (uint32_t)clampi(v, 0, PTRACK_RESET_MAX));
                    else
                        core_set_speed(&core, k, SPD_ORDER[clampi(v, 0, SPD_COUNT - 1)]);
                }
            return 1;
        }
        case TV_SWING: v = clampi(v, 49, 75), p->trk[t].swing = (uint8_t)(v == 49 ? 0 : v); return 1;
        case TV_CHAN: prj.trk[t].chan = (uint8_t)clampi(v, 0, 15); return 1;
        case TV_SWTYPE: prj.trk[t].swtype = (uint8_t)clampi(v, 0, SWT_COUNT); return 1;
        case TV_LOCK: core_set_lock(&core, t, v != 0); return 1;   /* (the FM-1 takes its own seed: core/edit.c) */
        case TV_ENGINE:
            a[0] = (uint8_t)t, a[1] = (uint8_t)clampi(v, 0, ENG_COUNT - 1);
            return (r = verb_here(ED_V_ENGINE, a, 2)) ? -r : 2;
        case TV_ROUTE:
            a[0] = (uint8_t)t, a[1] = (uint8_t)(v ? ROUTE_MIDI : ROUTE_INT);
            return (r = verb_here(ED_V_ROUTE, a, 2)) ? -r : 2;
        default:
            a[0] = (uint8_t)t, a[1] = (uint8_t)(v > (int32_t)GROOVE_KIT_SOUNDS ? GROOVE_KIT_MAX : GROOVE_KIT_SOUNDS);
            return (r = verb_here(ED_V_KITSIZE, a, 2)) ? -r : 2;
        }
    case NV_LIVE: {
        project_live_t *L = &prj.live[t];
        switch (id) {
        case LV_CHORD: L->chord = (uint8_t)clampi(v, 0, CHD_COUNT - 1); break;
        case LV_NOTES: live_set_notes(L, (uint32_t)clampi(v, 1, LIVE_NOTES_MAX)); break;
        case LV_VOICING: live_set_voicing(L, (uint32_t)clampi(v, 0, CV_COUNT - 1)); break;
        case LV_INVERT: L->invert = (int8_t)clampi(v, -LIVE_INV_MAX, LIVE_INV_MAX); break;
        case LV_ARP: L->arp = (uint8_t)clampi(v, 0, LA_COUNT - 1); break;
        case LV_MODE: L->mode = (uint8_t)clampi(v, ARP_UP, ARP_MODES - 1); break;
        case LV_RATE: L->rate = (uint8_t)clampi(v, 0, AR_COUNT - 1); break;
        case LV_OCT: L->oct = (uint8_t)clampi(v, 1, LIVE_OCT_MAX); break;
        default: L->gate = (uint8_t)clampi(v, LIVE_GATE_MIN, 100); break;
        }
        return 1;
    }
    case NV_GLOBAL:
        switch (id) {
        case GV_BPM: v = clampi(v, GROOVE_BPM_MIN, GROOVE_BPM_MAX), a[0] = (uint8_t)(v & 127), a[1] = (uint8_t)(v >> 7);
            return (r = verb_here(ED_V_BPM, a, 2)) ? -r : 2;
        case GV_SWING: prj.swing = (uint8_t)clampi(v, 50, 75); return 1;
        case GV_SCALE: prj.scale = (uint8_t)clampi(v, 0, SCALE_COUNT - 1); return 1;
        case GV_ROOT: prj.root = (uint8_t)clampi(v, 0, 11); return 1;
        case GV_CLOCK: prj.clock = v ? CLOCK_EXT : CLOCK_INT; return 1;
        case GV_CLKOUT: prj.clock_out = v != 0; return 1;
        case GV_QUANT: prj.quant = (uint8_t)clampi(v, 0, QG_COUNT - 1); return 1;
        case GV_QSTR: prj.rec.qstr = (uint8_t)clampi(v, 0, 100); return 1;
        case GV_COUNTIN: prj.rec.count_in = (uint8_t)clampi(v, 0, CI_COUNT - 1); return 1;
        case GV_CLICK: prj.rec.click = (uint8_t)clampi(v, 0, CK_COUNT - 1); return 1;
        case GV_CLICKLVL: prj.rec.click_lvl = (uint8_t)clampi(v, 0, 100); return 1;
        case GV_RATE: prj.lofi.rate = (uint8_t)clampi(v, 0, LR_COUNT - 1); return 1;
        case GV_GRIT: prj.lofi.grit = v ? LG_GRIT : LG_CLEAN; return 1;
        case GV_MUTETM: prj.perf.mute_tm = (uint8_t)clampi(v, 0, MT_COUNT - 1); return 1;
        case GV_KEYVEL:
            v = clampi(v, 0, 127);
            prj.perf.key_vel = v ? KV_FIXED : KV_ON;
            if (v)
                prj.perf.key_lvl = (uint8_t)v;
            return 1;
        case GV_KEYS: prj.perf.keys = v ? KK_SCALE : KK_PIANO; return 1;
        case GV_BEND: prj.bend = (uint8_t)clampi(v, PROJECT_BEND_MIN, PROJECT_BEND_MAX); return 1;
        case GV_SCOPE: prj.scope = v ? SCOPE_ALL : SCOPE_TRACK; return 1;
        case GV_SWTYPE: prj.lofi.swtype = (uint8_t)clampi(v, 0, SWT_COUNT - 1); return 1;
        case GV_BEATS: case GV_UNIT:
            a[0] = (uint8_t)(id == GV_BEATS ? clampi(v, 1, SIG_BEATS_MAX) : (int32_t)pattern_beats(p));
            a[1] = (uint8_t)(id == GV_UNIT ? clampi(v, 0, SIG_UNITS - 1) : p->unit < SIG_UNITS ? p->unit : 0);
            return (r = verb_here(ED_V_SIG, a, 2)) ? -r : 2;
        case GV_MUTES: a[0] = (uint8_t)(v != 0); return (r = verb_here(ED_V_MUTES, a, 1)) ? -r : 2;
        case GV_CHAIN: case GV_CHLEN: case GV_CHPAT: {
            project_chain_t h = prj.chain;
            uint32_t i;
            if (id == GV_CHAIN)
                h.on = v != 0;
            else if (id == GV_CHLEN) {   /* (longer: the pattern playing joins the end, as the knob does) */
                v = clampi(v, 0, PRJ_CHAIN);
                while (h.n < (uint32_t)v)
                    h.pat[h.n++] = (uint8_t)core_picked(&core);
                h.n = (uint8_t)v;
            } else if (h.n)
                h.pat[nav_chain_cur(&nav)] = (uint8_t)clampi(v, 0, GROOVE_PATTERNS - 1);
            a[0] = h.on, a[1] = h.n;
            for (i = 0; i < h.n; i++)
                a[2 + i] = h.pat[i];
            return (r = verb_here(ED_V_CHAIN, a, 2u + h.n)) ? -r : 2;
        }
        case GV_CHSTEP: nav.chain_cur = (uint8_t)clampi(v, 0, PRJ_CHAIN - 1); return 0;
        case GV_CND: nav.cnd_cur = (uint8_t)clampi(v, 0, CND_MAX - 1); return 0;
        case GV_CROOT: case GV_CTYPE: case GV_CLEN: {   /* (0.5.5) the conductor, as the FM-1's COND bank: bytes */
            const pcond_t *cd = &p->cnd;
            uint32_t i = nav_cnd_cur(&nav), r, ty, len;
            if (i >= cd->n) {         /* the free place: a ROOT adds a chord (the last one's type), nothing else */
                if (id != GV_CROOT || v < 0)
                    return 0;
                return core_cnd_set(&core, i, (uint32_t)clampi(v, 0, 11), i ? cnd_type(cd, i - 1u) : CHD_TRIAD,
                                    CND_LEN_DEFAULT) ? -ED_A_DENIED : 1;
            }
            if (id == GV_CROOT && v < 0) {
                core_cnd_del(&core, i);
                return 1;
            }
            r = cnd_root(cd, i), ty = cnd_type(cd, i), len = cnd_len(cd, i);
            if (id == GV_CROOT)
                r = (uint32_t)clampi(v, 0, 11);
            else if (id == GV_CTYPE)
                ty = (uint32_t)clampi(v, 1, CHD_COUNT - 1);
            else
                len = (uint32_t)(clampi(v, 4, CND_LEN_MAX) + 2) / 4u * 4u;
            core_cnd_set(&core, i, r, ty, len);
            return 1;
        }
        default: return -ED_A_DENIED;
        }
    default:
        return -ED_A_DENIED;
    }
}

/* after an edit on the copy: its frames (or none, a refusal). The return: the frames (>= 0), or -ED_A_* */
static int finish(int r, uint32_t mark)
{
    if (r == 1) {
        mark_next = mark;
        diff();
        return (int)nout;
    }
    if (r < 0)
        unsnap();
    return r < 0 ? r : (int)nout;
}

EW_KEEP int ew_set(uint32_t k, uint32_t id, uint32_t t, uint32_t s, int32_t step, int32_t v, uint32_t mark)
{
    int r;
    nout = 0;
    mark_next = mark;
    snap();
    select_on(t, s, step);
    r = set_slot(k, id, t, s, step, v);
    return finish(r, mark);
}
EW_KEEP int ew_variation(void)
{
    return core_copy_pattern(&core) || core_pick_pattern(&core, 1) || core_paste(&core, 0, 0, 0, 0);
}
EW_KEEP int ew_home(void) { return core_pick_pattern(&core, 0); }

/* Local example projects use the same bank writer as a hardware save. */
EW_KEEP uint32_t ew_pack(void)
{
    if (core_commit(&core))
        return 0;
    core_store_mutes(&core);
    return ED_HEAD_BYTES + project_bank_used(&prj);
}

/* Replace the oscillator/model controls as a single checked POKE. The rest
 * of the sound, mixer and locks stay put. */
static int16_t program[PID_FILTER];
EW_KEEP int16_t *ew_program(void) { return program; }
EW_KEEP int ew_apply(uint32_t t, uint32_t engine, uint32_t n)
{
    uint8_t body[48];
    uint32_t off, i;
    nout = 0;
    if (t >= GROOVE_TRACKS || !n || n > PID_FILTER || prj.trk[t].engine != engine || project_is_kit(&prj, t)
        || engine == ENG_MIDI || prj.trk[t].route == ROUTE_MIDI)
        return -ED_A_DENIED;
    for (i = 0; i < n; i++) {
        const param_def_t *d = pdef(t, 0, i);
        if (!d || params_clamp(d, program[i]) != program[i])
            return -ED_A_BAD;
    }
    off = (uint32_t)((uint8_t *)prj.trk[t].p - (uint8_t *)&prj);
    memcpy(prj.trk[t].p, program, n * 2u);
    body[0] = ED_R_HEAD, body[1] = off & 127u, body[2] = off >> 7 & 127u, body[3] = off >> 14;
    mark_next = (engine + 1u) << 1;
    frame(ED_POKE, body, 4u + xf_pack7((const uint8_t *)program, n * 2u, body + 4));
    return (int)nout;
}
EW_KEEP int ew_param(uint32_t t, uint32_t s, uint32_t pid, int32_t step, int32_t v, uint32_t mark)
{
    return ew_set(NV_PARAM, pid, t, s, step, v, mark);
}
EW_KEEP int ew_step(uint32_t t, uint32_t s, int32_t step, uint32_t field, int32_t v, uint32_t mark)
{
    return ew_set(NV_STEP, field, t, s, step, v, mark);
}
/* a step's trig on / off (as the panel's tap: a new melodic trig plays the track's note) */
EW_KEEP int ew_toggle(uint32_t t, uint32_t s, uint32_t step, uint32_t vel, uint32_t mark)
{
    nout = 0;
    if (t >= GROOVE_TRACKS || step >= GROOVE_MAX_STEPS)
        return -ED_A_BAD;
    snap();
    core_step_toggle(&core, t, project_track_lane(&prj, t, s), step, vel);
    return finish(1, mark);
}
/* note k (0..5) of a melodic step: 0..127, or 255 none (the notes after it close up) */
EW_KEEP int ew_note(uint32_t t, uint32_t step, uint32_t k, uint32_t note, uint32_t mark)
{
    uint8_t *n;
    uint32_t i, j;
    nout = 0;
    if (t >= GROOVE_TRACKS || project_is_kit(&prj, t) || step >= GROOVE_MAX_STEPS || k >= GROOVE_CHORD)
        return -ED_A_BAD;
    snap();
    n = pattern_notes(core_pat(&core), t, step);
    n[k] = (uint8_t)(note > 127u ? GROOVE_NOTE_NONE : note);
    for (i = j = 0; i < GROOVE_CHORD; i++)   /* (a list: no gap before a note) */
        if (n[i] != GROOVE_NOTE_NONE)
            n[j++] = n[i];
    while (j < GROOVE_CHORD)
        n[j++] = GROOVE_NOTE_NONE;
    if (n[0] == GROOVE_NOTE_NONE)
        n[0] = prj.trk[t].note;       /* (a step always has its first note) */
    return finish(1, mark);
}
EW_KEEP int ew_unlock(uint32_t t, uint32_t s, uint32_t step, uint32_t pid, uint32_t mark)
{
    nout = 0;
    snap();
    if (!pattern_lock_clear(core_pat(&core), project_track_lane(&prj, t, s), step, pid))
        return 0;
    return finish(1, mark);
}
/* the locks of track t cleared as one edit (one UNDO; the diff sends them as LOCKS frames of ED_LOCKS_MAX entries):
 * s -1 every lane of the track (a KIT: every sound), step -1 every step, pid -1 every parameter. The return: the
 * frames, 0 none were there */
EW_KEEP int ew_unlock_range(uint32_t t, int32_t s, int32_t step, int32_t pid, uint32_t mark)
{
    pattern_t *p = core_pat(&core);
    uint32_t k, n = 0, lanes;
    nout = 0;
    if (t >= GROOVE_TRACKS || step >= (int32_t)GROOVE_MAX_STEPS)
        return -ED_A_BAD;
    snap();
    lanes = project_is_kit(&prj, t) ? project_lanes(&prj, t) : 1u;
    for (k = 0; k < lanes; k++)
        if (s < 0 || (uint32_t)s == k)
            n += pattern_lock_clear_range(p, project_track_lane(&prj, t, k), step < 0 ? 0u : (uint32_t)step,
                                          step < 0 ? GROOVE_MAX_STEPS : 1u, pid);
    if (!n)
        return 0;
    return finish(1, mark);
}
/* a melodic step moved to an empty step (the piano roll's sideways drag): its fields, notes and locks go with it, the
 * old one is left off and blank. -ED_A_DENIED: a kit, or the target plays already */
EW_KEEP int ew_move(uint32_t t, uint32_t from, uint32_t to, uint32_t mark)
{
    pattern_t *p = core_pat(&core);
    uint32_t i, n = 0, pid[64];
    int32_t v[64];
    nout = 0;
    if (t >= GROOVE_TRACKS || from >= GROOVE_MAX_STEPS || to >= GROOVE_MAX_STEPS)
        return -ED_A_BAD;
    if (project_is_kit(&prj, t) || (pattern_step(p, t, to)->flags & SF_TRIG))
        return -ED_A_DENIED;
    if (from == to)
        return 0;
    snap();
    for (i = pattern_lock_first(p, t, from); i < p->nlock && n < 64u && LOCK_LANE(p->lock[i]) == t
         && LOCK_STEP(p->lock[i]) == from; i++)
        pid[n] = LOCK_PID(p->lock[i]), v[n++] = lock_value(p->lock[i]);
    pattern_lock_clear_range(p, t, from, 1u, -1);
    pattern_lock_clear_range(p, t, to, 1u, -1);
    *pattern_step(p, t, to) = *pattern_step(p, t, from);
    pattern_step(p, t, to)->flags = (uint8_t)(pattern_step(p, t, to)->flags & ~SF_LOCKS);
    memcpy(pattern_notes(p, t, to), pattern_notes(p, t, from), GROOVE_CHORD);
    step_default(pattern_step(p, t, from));
    for (i = 0; i < n; i++)
        pattern_lock_set(p, t, to, pid[i], v[i]);
    return finish(1, mark);
}
/* DOUBLE (GLO's, as the panel does it: core_double): track t, or every track with t >= GROOVE_TRACKS (SCOPE ALL);
 * a track's steps, notes, fields and locks again after its LEN, LEN x 2. -ED_A_DENIED: none was 32 steps or fewer */
EW_KEEP int ew_double(uint32_t t, uint32_t mark)
{
    nout = 0;
    snap();
    if (!core_double(&core, t >= GROOVE_TRACKS ? GROOVE_TRACKS : t)) {
        unsnap();
        return -ED_A_DENIED;
    }
    return finish(1, mark);
}
/* the piano roll's click: note n added at step (a step that plays: one more chord note, -ED_A_DENIED when it has
 * GROOVE_CHORD already or has n; a step that does not: a new one, the stock fields, that note alone, no locks) */
EW_KEEP int ew_add_note(uint32_t t, uint32_t step, uint32_t note, uint32_t mark)
{
    pattern_t *p = core_pat(&core);
    step_t *st;
    uint8_t *nn;
    uint32_t k;
    nout = 0;
    if (t >= GROOVE_TRACKS || project_is_kit(&prj, t) || step >= GROOVE_MAX_STEPS || note > 127u)
        return -ED_A_BAD;
    st = pattern_step(p, t, step), nn = pattern_notes(p, t, step);
    snap();
    if (st->flags & SF_TRIG) {
        for (k = 0; k < GROOVE_CHORD && nn[k] != GROOVE_NOTE_NONE; k++)
            if (nn[k] == note)
                return -ED_A_DENIED;
        if (k >= GROOVE_CHORD)
            return -ED_A_DENIED;
        nn[k] = (uint8_t)note;
        return finish(1, mark);
    }
    pattern_lock_clear_range(p, t, step, 1u, -1);
    step_default(st);
    st->flags = SF_TRIG;
    for (k = 0; k < GROOVE_CHORD; k++)
        nn[k] = k ? GROOVE_NOTE_NONE : (uint8_t)note;
    return finish(1, mark);
}
/* a verb (ED_V_*: its args a, b, c, ...; CHAIN: on, n, then the patterns in list[]): applied to the copy where the
 * copy can tell (not a pick, not the transport) and sent */
static uint8_t vargs[24];
EW_KEEP uint8_t *ew_vargs(void) { return vargs; }
EW_KEEP int ew_verb(uint32_t v, uint32_t n)
{
    int r;
    nout = 0;
    if (n > sizeof vargs)
        return -ED_A_BAD;
    snap();
    r = verb_here(v, vargs, n);
    if (r) {
        unsnap();
        return -r;
    }
    return (int)nout;
}

/* ---- the step-FX lane (the editor's FX lane) and the punch-ins' values (its PUNCH view) ----
 * The lane's edits are the panel's own calls (core_sfx_put / core_sfx_del / core_sfx_value: one entry a step, another
 * one there replaced, its own punch-in's entries inside its span taken out) run on the copy, then sent as ONE POKE of
 * the entries from the first that changed to the last: the FM-1 checks each entry and writes them all with the render
 * held off, as core_sfx_put does (core/edit.c ed_poke), so a move never plays half made. */
static void sfx_poke(void)
{
    const uint8_t *was = snap_pat + offsetof(pattern_t, sfx), *now = (const uint8_t *)core_pat(&core)->sfx;
    uint32_t a = GROOVE_MAX_STEPS, z = 0, i, at, q = 0;
    uint8_t body[8u + GROOVE_MAX_STEPS * sizeof(sfx_t) * 8u / 7u + 8u];
    for (i = 0; i < GROOVE_MAX_STEPS; i++)
        if (memcmp(was + i * sizeof(sfx_t), now + i * sizeof(sfx_t), sizeof(sfx_t))) {
            a = a < i ? a : i;
            z = i;
        }
    if (a == GROOVE_MAX_STEPS)
        return;
    at = (uint32_t)offsetof(pattern_t, sfx) + a * (uint32_t)sizeof(sfx_t);
    body[q++] = ED_R_PAT, body[q++] = (uint8_t)(at & 127u), body[q++] = (uint8_t)(at >> 7 & 127u);
    body[q++] = (uint8_t)(at >> 14);
    q += xf_pack7(now + a * sizeof(sfx_t), (z - a + 1u) * (uint32_t)sizeof(sfx_t), body + q);
    frame(ED_POKE, body, q);
}
static int sfx_done(uint32_t mark)
{
    mark_next = mark;
    sfx_poke();
    return (int)nout;
}
/* an entry of punch-in id, len quarter steps, at step `to`; from >= 0: the entry there moved (or resized, or its type
 * changed): taken out first, its values kept when it stays the same punch-in. The frames, or -ED_A_BAD */
EW_KEEP int ew_sfx_set(int32_t from, uint32_t to, uint32_t id, uint32_t len, uint32_t mark)
{
    pattern_t *p = core_pat(&core);
    uint8_t v[FXP_NPAR];
    int keep = 0;
    nout = 0;
    if (to >= GROOVE_MAX_STEPS || id >= FXP_COUNT || !len || len > 255u || from >= (int32_t)GROOVE_MAX_STEPS)
        return -ED_A_BAD;
    snap();
    if (from >= 0 && p->sfx[from].id == id + 1u) {
        memcpy(v, p->sfx[from].v, FXP_NPAR);
        keep = 1;
    }
    if (from >= 0 && (uint32_t)from != to)
        core_sfx_del(&core, (uint32_t)from);
    core_sfx_put(&core, to, id, len, keep ? v : 0);
    return sfx_done(mark);
}
EW_KEEP int ew_sfx_del(uint32_t step, uint32_t mark)
{
    nout = 0;
    if (step >= GROOVE_MAX_STEPS)
        return -ED_A_BAD;
    snap();
    core_sfx_del(&core, step);
    return sfx_done(mark);
}
/* value k (its stored slot) of the entry at step, raw */
EW_KEEP int ew_sfx_value(uint32_t step, uint32_t k, int32_t raw, uint32_t mark)
{
    nout = 0;
    if (step >= GROOVE_MAX_STEPS || k >= FXP_NPAR)
        return -ED_A_BAD;
    snap();
    core_sfx_value(&core, step, k, raw);
    return sfx_done(mark);
}
/* a punch-in's value k (raw), the project's: a POKE into the head (the FM-1 sets it live, core/edit.c pin_live) */
EW_KEEP int ew_pin_value(uint32_t id, uint32_t k, int32_t raw, uint32_t mark)
{
    const param_def_t *d;
    nout = 0;
    if (!fxp_has(id, k))
        return -ED_A_DENIED;
    d = &FXP_PARAMS[id][k];
    snap();
    prj.pin[id][k] = (uint8_t)(params_clamp(d, raw) - d->min);
    return finish(1, mark);
}
/* the punch-ins' target: 0 MASTER, 1..12 a track (the project's, as ALGORITHM sets it in the layer) */
EW_KEEP int ew_pin_target(uint32_t v, uint32_t mark)
{
    nout = 0;
    snap();
    prj.fx.pin_target = (uint8_t)(v > GROOVE_TRACKS ? GROOVE_TRACKS : v);
    return finish(1, mark);
}
/* value k of punch-in id as its knob shows it */
EW_KEEP const char *ew_pin_text(uint32_t id, uint32_t k, int32_t raw)
{
    static char b[12];
    b[0] = 0;
    if (fxp_has(id, k))
        params_format(&FXP_PARAMS[id][k], params_clamp(&FXP_PARAMS[id][k], raw), b);
    return b;
}

/* would the playing pattern, as the copy has it now, still fit the bank with its sounds (MEMORY FULL, said by the
 * FM-1 when it next commits: at a pick, a hand-over, a save)? 1 fits, 0 not; -1 the bank is not known */
static project_t scratch;
EW_KEEP int ew_fits(void)
{
    project_t *keep = core.prj;
    int r;
    memcpy(&scratch, &prj, sizeof prj);
    core.prj = &scratch;
    r = core_commit(&core);
    core.prj = keep;
    return r ? 0 : 1;
}
EW_KEEP uint32_t ew_nlock(void) { return core_pat(&core)->nlock; }

/* ------------------------------------------------------------------- views --- */
/* the full list a choice steps along, as the FM-1's picklist shows it a window at a time (nav_pick): every row with
 * its value and heading */
static void jlist(const param_def_t *d, int32_t grouped, uint32_t t, uint32_t s, const uint8_t *ids, uint32_t nids)
{
    nav_pick_t o;
    int32_t cnt = grouped == NAV_PICK_DEST ? (int32_t)nids + 1 : grouped == NAV_PICK_ENGINE ? (int32_t)ENG_LISTED
                                                                : d->max - d->min + 1, w, i, first = 0;
    char grp[12] = "";
    select_on(t, s, -1);
    jc(",\"list\":[");
    for (w = 0; w < cnt; w += (int32_t)NAV_PICK_ROWS) {
        int32_t at = w + (int32_t)NAV_PICK_ROWS / 2 < cnt ? w + (int32_t)NAV_PICK_ROWS / 2 : cnt - 1, v;
        v = grouped == NAV_PICK_FX ? (int32_t)nav_fx_at((uint32_t)at) : grouped == NAV_PICK_ENGINE ? (int32_t)nav_eng_at((uint32_t)at)
            : grouped == NAV_PICK_CHORD ? (int32_t)nav_chord_at((uint32_t)at)
            : grouped == NAV_PICK_DEST ? (at ? ids[at - 1] : -1) : d->min + at;
        nav.pick_on = 1, nav.pick_def = d, nav.pick_val = (int16_t)v, nav.pick_grouped = (uint8_t)grouped;
        nav.br = NB_NONE, nav.mode = NM_NONE;
        nav_pick(&nav, &o);
        first = at - (int32_t)NAV_PICK_ROWS / 2;
        first = first > cnt - (int32_t)NAV_PICK_ROWS ? cnt - (int32_t)NAV_PICK_ROWS : first;
        first = first < 0 ? 0 : first;
        for (i = 0; i < o.n; i++) {
            int32_t pos = first + i, val;
            if (pos < w)
                continue;             /* (the last window, moved back: rows already listed) */
            if (o.group[i][0])
                memcpy(grp, o.group[i], sizeof grp - 2u), grp[sizeof grp - 2u] = 0;
            val = grouped == NAV_PICK_FX ? (int32_t)nav_fx_at((uint32_t)pos) : grouped == NAV_PICK_ENGINE ? (int32_t)nav_eng_at((uint32_t)pos)
                  : grouped == NAV_PICK_CHORD ? (int32_t)nav_chord_at((uint32_t)pos)
                  : grouped == NAV_PICK_DEST ? (pos ? ids[pos - 1] : -1) : d->min + pos;
            jf("%s[%d,", pos ? "," : "", (int)val);
            jstr(o.item[i]);
            jc(",");
            jstr(grp);
            jc("]");
        }
    }
    jc("]");
    nav.pick_on = 0;
}

/* a short list with no def of its own: each value's text as the knob shows it (the copy set to it, read, put back) */
static void jlist_by_text(uint32_t k, uint32_t id, uint32_t t, uint32_t s, int32_t lo, int32_t hi, uint32_t slot)
{
    nav_cell_t c[4];
    int32_t v;
    uint32_t keep = nout;             /* (a view makes no frames: the edit's, if any, stay as they were) */
    jc(",\"list\":[");
    for (v = lo; v <= hi; v++) {
        snap();
        (void)set_slot(k, id, t, s, -1, v);
        nav_cells(&nav, c);
        unsnap();
        jf("%s[%d,", v > lo ? "," : "", (int)v);
        jstr(c[slot].value);
        jc(",\"\"]");
    }
    jc("]");
    nout = keep;
}

/* a slot's default (what a double-click puts back in the editor): 1 and *v, or 0 none (an engine, a route, a channel,
 * a kit's SIZE: no default to go back to). The project's own settings: as a new project has them */
static project_t defp;
static int slot_default(uint32_t k, uint32_t id, uint32_t t, uint32_t s, int32_t *v)
{
    static const int16_t STEP_DEF[8] = {STEP_VEL_DEFAULT, STEP_LEN_DEFAULT, 0, 100, 0, 1, 0, 0};
    const param_def_t *d;
    int32_t lo, hi;
    int r;
    switch (k) {
    case NV_PARAM:
        if (!(d = pdef(t, s, id)) || id == KP_MODEL || id == PID_INS1 || id == PID_INS2)
            return 0;
        *v = d->def;
        return 1;
    case NV_FXG:
        if (!(d = fxg_def(id)) || ((id >> 4) >= FXG_MINS1 && !(id & 15u)))
            return 0;
        *v = d->def;
        return 1;
    case NV_STEP: *v = STEP_DEF[id & 7u]; return 1;
    case NV_TRACK:
        switch (id) {
        case TV_LEN: *v = 16; return 1;
        case TV_SWING: *v = 49; return 1;
        case TV_RESET: *v = 0; return 1;
        case TV_SPEED: *v = (int32_t)spd_place(0); return 1;
        default: return 0;
        }
    case NV_LIVE: case NV_GLOBAL:
        if (k == NV_GLOBAL && (id == GV_BEATS || id == GV_UNIT || id == GV_MUTES || id >= GV_CHAIN))
            return k == NV_GLOBAL && (id == GV_BEATS || id == GV_UNIT) ? (*v = id == GV_BEATS ? 4 : 0, 1) : 0;
        memcpy(&defp, &prj, sizeof prj);   /* (read as a new project has it, then the copy as it was) */
        project_defaults(&prj);
        r = slot_value(k, id, t, s, -1, v, &lo, &hi);
        memcpy(&prj, &defp, sizeof prj);
        return r;
    default:
        return 0;
    }
}

static void jcell(const nav_cell_t *c, nav_slot_t sl, uint32_t t, uint32_t s, int32_t step, uint32_t slot)
{
    int32_t v = 0, lo = 0, hi = 0;
    int has = sl.kind != NV_NONE && c->label[0] && slot_value(sl.kind, sl.id, t, s, sl.kind == NV_PARAM ? (nav.held ? step : -1) : step, &v, &lo, &hi);
    jf("{\"k\":%u,\"id\":%u,\"label\":", (unsigned)sl.kind, (unsigned)sl.id);
    jstr(c->label);
    jc(",\"text\":");
    jstr(c->value);
    jf(",\"used\":%u,\"locked\":%u,\"unit\":%d", c->used, c->locked, (int)c->unit);
    if (has) {
        jf(",\"v\":%d,\"lo\":%d,\"hi\":%d", (int)v, (int)lo, (int)hi);
        {
            int32_t dv;
            if (slot_default(sl.kind, sl.id, t, s, &dv))
                jf(",\"def\":%d", (int)dv);
        }
        if (sl.kind == NV_PARAM) {
            const param_def_t *d = pdef(t, s, sl.id);
            if (d && d->fmt == PF_DEST) {
                uint8_t ids[PID_COUNT];
                uint32_t n = core_dests(&prj, t, s, ids);
                jlist(d, NAV_PICK_DEST, t, s, ids, n);
            } else if (d && d->fmt == PF_ENUM && d->labels) {
                jlist(d, sl.id == PID_INS1 || sl.id == PID_INS2 ? NAV_PICK_FX : sl.id == KP_MODEL ? NAV_PICK_DRUM
                                                                                                    : NAV_PICK_PLAIN, t, s, 0, 0);
            }
            if (d && (d->flags & PF_NOLOCK))
                jc(",\"nolock\":1");
        } else if (sl.kind == NV_FXG) {
            const param_def_t *d = fxg_def(sl.id);
            if (d && d->fmt == PF_ENUM && d->labels)
                jlist(d, (sl.id >> 4) >= FXG_MINS1 && !(sl.id & 15u) ? NAV_PICK_FX : NAV_PICK_PLAIN, t, s, 0, 0);
        } else if (sl.kind == NV_TRACK && sl.id == TV_ENGINE) {
            jlist(nav_def(D_ENGINE), NAV_PICK_ENGINE, t, s, 0, 0);
        } else if (sl.kind == NV_TRACK && sl.id == TV_SPEED) {
            jlist(nav_def(D_SPEED), NAV_PICK_PLAIN, t, s, 0, 0);
        } else if (sl.kind == NV_TRACK && sl.id == TV_SWTYPE) {
            jlist(nav_def(D_TSWTYPE), NAV_PICK_PLAIN, t, s, 0, 0);
        } else if (sl.kind == NV_GLOBAL && sl.id == GV_SWTYPE) {
            jlist(nav_def(D_SWTYPE), NAV_PICK_PLAIN, t, s, 0, 0);
        } else if (sl.kind == NV_GLOBAL && sl.id == GV_CTYPE) {   /* (0.5.5: the chord list) */
            jlist(nav_def(D_CHORD), NAV_PICK_CHORD, t, s, 0, 0);   /* (its OFF: the set holds it to TRIAD) */
        } else if (sl.kind == NV_GLOBAL && sl.id == GV_CROOT) {
            int32_t i;
            jc(",\"list\":[[-1,\"OFF\",\"\"]");
            for (i = 0; i < 12; i++) {
                jf(",[%d,", (int)i);
                jstr(ROOT_NAMES[i]);
                jc(",\"\"]");
            }
            jc("]");
        } else if (sl.kind == NV_LIVE && (sl.id == LV_CHORD || sl.id == LV_MODE || sl.id == LV_RATE)) {
            jlist(nav_def(sl.id == LV_CHORD ? D_CHORD : sl.id == LV_MODE ? D_LMODE : D_LRATE),
                  sl.id == LV_CHORD ? NAV_PICK_CHORD : NAV_PICK_PLAIN, t, s, 0, 0);
        } else if (sl.kind == NV_GLOBAL && sl.id == GV_QUANT) {
            jlist(nav_def(D_QUANT), NAV_PICK_PLAIN, t, s, 0, 0);
        } else if (sl.kind == NV_STEP && sl.id == SV_COND) {
            char b[10];
            int32_t i;
            jc(",\"list\":[");
            for (i = lo; i <= hi; i++) {
                cond_text((uint32_t)i, b);
                jf("%s[%d,", i > lo ? "," : "", (int)i);
                jstr(b);
                jc(",\"\"]");
            }
            jc("]");
        } else if ((sl.kind == NV_GLOBAL && (sl.id == GV_SCALE || sl.id == GV_ROOT || sl.id == GV_CLOCK || sl.id == GV_CLKOUT
                                             || sl.id == GV_COUNTIN || sl.id == GV_CLICK || sl.id == GV_RATE || sl.id == GV_GRIT
                                             || sl.id == GV_MUTETM || sl.id == GV_KEYS || sl.id == GV_SCOPE))
                   || (sl.kind == NV_LIVE && (sl.id == LV_VOICING || sl.id == LV_ARP))) {
            jlist_by_text(sl.kind, sl.id, t, s, lo, hi, slot);
            select_on(t, s, step);
        } else if ((sl.kind == NV_GLOBAL && (sl.id == GV_MUTES || sl.id == GV_UNIT || sl.id == GV_CHAIN || sl.id == GV_CHPAT))
                   || (sl.kind == NV_TRACK && sl.id == TV_ROUTE)
                   || (sl.kind == NV_STEP && (sl.id == SV_ACCENT || sl.id == SV_SLIDE))) {
            /* (verbs' and steps' choices, as nav_cells names them) */
            static const char *const MUTES[2] = {"PROJECT", "PATTERN"}, *const UNIT[3] = {"4", "8", "16"},
                                     *const ONOFF[2] = {"OFF", "ON"}, *const OUT[2] = {"INT", "MIDI"};
            int32_t i;
            jc(",\"list\":[");
            for (i = lo; i <= hi; i++) {
                char b[4];
                project_pattern_name((uint32_t)i, b);
                jf("%s[%d,", i > lo ? "," : "", (int)i);
                jstr(sl.kind == NV_TRACK ? OUT[i & 1] : sl.kind == NV_STEP ? ONOFF[i & 1] : sl.id == GV_MUTES ? MUTES[i & 1]
                     : sl.id == GV_UNIT ? UNIT[i % 3] : sl.id == GV_CHAIN ? ONOFF[i & 1] : b);
                jc(",\"\"]");
            }
            jc("]");
        }
        if (sl.kind == NV_PARAM && step >= 0 && nav.held)
            jf(",\"step\":%d", (int)step);
    } else if (sl.kind == NV_GLOBAL) {
        jc(",\"ro\":1");              /* (the device's own settings: shown, not edited here) */
    }
    jc("}");
}

/* the banks of page p for track t, sound s (step >= 0: the values that step's locks give, EDIT that step's) */
static void jpage(uint32_t p, uint32_t t, uint32_t s, int32_t step)
{
    uint32_t b, nb, sec, kit = project_is_kit(&prj, t), wide, k;
    nav_cell_t c[4];
    select_on(t, s, step);
    nav.page = (uint8_t)p;
    nav.bank[p] = 0;
    nb = nav_banks(&nav);
    wide = kit && p == PAGE_SOUND && nb > NAV_KIT_BANKS;
    sec = nav_page_sections(p, kit ? 1 + (int)wide : 0);
    jf("{\"page\":%u,\"name\":", (unsigned)p);
    jstr(PAGE_NAMES[p]);
    jc(",\"banks\":[");
    for (b = 0; b < nb; b++) {
        char title[24];
        if (p == PAGE_SOUND && kit)
            snprintf(title, sizeof title, "%s", wide && b == 2u ? "DRUM 9-12" : KIT_BANKS[(b - (wide && b > 2u)) % NAV_KIT_BANKS]);
        else if (p == PAGE_SOUND)
            snprintf(title, sizeof title, b < NAV_SND_TUNE ? "%s %u" : "TUNE", ENG[prj.trk[t].engine % ENG_COUNT], (unsigned)b + 1u);
        else                          /* (ENV: the real bank, a MIDI track has two of them: nav.c env_midi) */
            snprintf(title, sizeof title, "%s", BANKS[p][(p == PAGE_ENV ? nav_env_bank(&nav) : b) % NAV_GLO_BANKS]);
        jf("%s{\"bank\":%u,\"title\":", b ? "," : "", (unsigned)b);
        jstr(title);
        jf(",\"section\":%u,\"cells\":[", (unsigned)(sec >> (p == PAGE_ENV ? nav_env_bank(&nav) : b) & 1u));
        nav_cells(&nav, c);
        for (k = 0; k < 4u; k++) {
            nav_slot_t sl = nav_slot(&nav, k);
            uint8_t bk = nav.bank[p];
            if (k)
                jc(",");
            jcell(&c[k], sl, t, s, step, k);
            select_on(t, s, step);    /* (a list's walk moved the copy's panel: back) */
            nav.page = (uint8_t)p;
            nav.bank[p] = bk;
        }
        jc("]}");
        nav_turn(&nav, EN_SELECT, 1);   /* (the next bank as SELECT steps: a KIT's in its order) */
    }
    jc("]}");
}

static void jtracks(void)
{
    uint32_t t, k;
    jc("[");
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const track_t *tr = &prj.trk[t];
        uint32_t lanes = project_lanes(&prj, t), e = tr->engine % ENG_COUNT;
        jf("%s{\"t\":%u,\"engine\":%u,\"name\":", t ? "," : "", (unsigned)t, (unsigned)e);
        jstr(ENG[e]);
        jc(",\"short\":");
        jstr(ENGS[e]);
        jf(",\"kit\":%d,\"lanes\":%u,\"lane0\":%u,\"midi\":%d,\"route\":%u,\"chan\":%u,\"note\":%u,\"ins\":[%d,%d]",
           project_is_kit(&prj, t), (unsigned)lanes, (unsigned)project_lane0(&prj, t),
           tr->engine == ENG_MIDI || tr->route == ROUTE_MIDI, tr->route, tr->chan, tr->note, tr->p[PID_INS1], tr->p[PID_INS2]);
        jc(",\"insNames\":[");
        jstr(FXN[(uint32_t)tr->p[PID_INS1] < FX_INSERT_COUNT ? tr->p[PID_INS1] : 0]);
        jc(",");
        jstr(FXN[(uint32_t)tr->p[PID_INS2] < FX_INSERT_COUNT ? tr->p[PID_INS2] : 0]);
        jc("],\"sounds\":[");
        for (k = 0; project_is_kit(&prj, t) && k < lanes; k++) {
            uint32_t m = (uint32_t)project_base(&prj, t, k, KP_MODEL);
            jf("%s{\"s\":%u,\"lane\":%u,\"model\":%u,\"name\":", k ? "," : "", (unsigned)k,
               (unsigned)project_track_lane(&prj, t, k), (unsigned)m);
            jstr(m < DRUM_COUNT ? DRUM_NAMES[m] : "?");
            jc("}");
        }
        jc("]}");
    }
    jc("]");
}

static void jlane(const pattern_t *p, uint32_t lane, uint32_t t, int32_t s)
{
    uint32_t st, k;
    char trig[GROOVE_MAX_STEPS + 1];
    for (st = 0; st < GROOVE_MAX_STEPS; st++)
        trig[st] = (char)('0' + ((pattern_step_c(p, lane, st)->flags & SF_TRIG) != 0u));
    trig[GROOVE_MAX_STEPS] = 0;
    jf("{\"lane\":%u,\"track\":%u,\"sound\":%d,\"trig\":\"%s\",\"steps\":[", (unsigned)lane, (unsigned)t, (int)s, trig);
    for (st = 0; st < GROOVE_MAX_STEPS; st++) {
        const step_t *x = pattern_step_c(p, lane, st);
        jf("%s[%u,%u,%u,%d,%u,%u,%d,%u,%u", st ? "," : "", x->flags, x->vel, x->len, x->micro, x->prob, x->cond,
           x->ramp, x->arp, (unsigned)pattern_lock_count(p, lane, (int)st));
        if (lane < GROOVE_TRACKS) {
            const uint8_t *n = p->note[lane][st];
            jc(",[");
            int li = pattern_lock_find(p, lane, st, PID_NOTE);   /* (its NOTE lock: the note it plays, -1 none) */
            for (k = 0; k < GROOVE_CHORD && n[k] != GROOVE_NOTE_NONE; k++)
                jf("%s%u", k ? "," : "", n[k]);
            jf("],%d", li >= 0 ? (int)lock_value(p->lock[li]) : -1);
        }
        jc("]");
    }
    jc("]}");
}

static void jgrid(void)
{
    const pattern_t *p = core_pat(&core);
    uint32_t t, k;
    char nm[4];
    project_pattern_name(core.pat_cur, nm);
    jf("{\"pat\":%u,\"name\":\"%s\",\"plen\":%u,\"beats\":%u,\"unit\":%u,\"bar\":%u,\"nlock\":%u,\"locksMax\":%u,\"fits\":%d,\"tracks\":[",
       core.pat_cur, nm, (unsigned)pattern_master_len(p), (unsigned)pattern_beats(p), (unsigned)(16u / pattern_beat(p)),
       (unsigned)pattern_bar(p), p->nlock, (unsigned)GROOVE_LOCKS, ew_fits());
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const ptrack_t *pt = &p->trk[t];
        jf("%s{\"t\":%u,\"len\":%u,\"reset\":%u,\"speed\":", t ? "," : "", (unsigned)t, pt->len, pt->reset);
        jstr(SPD_NAMES[spd_place(pt->speed)]);
        jf(",\"swing\":%u,\"lanes\":[", pt->swing);
        if (project_is_kit(&prj, t))
            for (k = 0; k < project_lanes(&prj, t); k++) {
                if (k)
                    jc(",");
                jlane(p, project_track_lane(&prj, t, k), t, (int32_t)k);
            }
        else
            jlane(p, t, t, -1);
        jc("]}");
    }
    jc("],\"sfx\":[");
    for (k = 0; k < GROOVE_MAX_STEPS; k++)
        jf("%s[%u,%u,%u,%u,%u,%u]", k ? "," : "", p->sfx[k].id, p->sfx[k].len, p->sfx[k].v[0], p->sfx[k].v[1],
           p->sfx[k].v[2], p->sfx[k].v[3]);
    jc("]}");
}

static void jmixer(void)
{
    static const uint8_t ROW[NAV_MIX_ROWS] = {PID_VOL, PID_PAN, PID_SEND_A, PID_SEND_B};
    nav_cell_t c[4];
    uint32_t g, r, k;
    jc("[");
    for (g = 0; g < GROOVE_TRACKS; g += 4u)
        for (k = 0; k < 4u; k++) {
            uint32_t t = g + k;
            jf("%s{\"t\":%u,\"rows\":[", t ? "," : "", (unsigned)t);
            for (r = 0; r < NAV_MIX_ROWS; r++) {
                const param_def_t *d = pdef(t, 0, ROW[r]);
                select_on(g, 0, -1);
                nav.page = PAGE_MIX;
                nav.bank[PAGE_MIX] = (uint8_t)r;
                nav_cells(&nav, c);
                jf("%s{\"pid\":%u,\"label\":", r ? "," : "", ROW[r]);
                jstr(BANKS[PAGE_MIX][r]);
                jc(",\"text\":");
                jstr(c[k].value);
                jf(",\"used\":%u,\"unit\":%d,\"v\":%d,\"lo\":%d,\"hi\":%d,\"def\":%d}", c[k].used, (int)c[k].unit,
                   (int)project_base(&prj, t, 0, ROW[r]), d ? d->min : 0, d ? d->max : 0, d ? d->def : 0);
            }
            jc("],\"label\":");
            jstr(c[k].label);
            jc("}");
        }
    jc("]");
}

static void jpatterns(void)
{
    uint32_t i;
    char nm[4];
    jf("{\"cur\":%u,\"bankUsed\":%u,\"bankMax\":%u,\"list\":[", core.pat_cur, (unsigned)project_bank_used(&prj),
       (unsigned)GROOVE_BANK_BYTES);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        project_pattern_name(i, nm);
        jf("%s{\"i\":%u,\"name\":\"%s\",\"bytes\":%u,\"empty\":%d}", i ? "," : "", (unsigned)i, nm, prj.bank_len[i],
           core_pattern_empty(&core, i));
    }
    jf("],\"chain\":{\"on\":%u,\"n\":%u,\"pats\":[", prj.chain.on, prj.chain.n);
    for (i = 0; i < prj.chain.n && i < PRJ_CHAIN; i++)
        jf("%s%u", i ? "," : "", prj.chain.pat[i]);
    jc("]}}");
}

static void jsong(void)
{
    const pattern_t *p = core_pat(&core);
    jf("{\"bpm\":%u,\"swing\":%u,\"scale\":%u,\"root\":%u,\"beats\":%u,\"unit\":%u,\"mutes\":%u,\"clock\":%u,\"pat\":%u,"
       "\"scaleName\":",
       prj.bpm, prj.swing, prj.scale, prj.root, (unsigned)pattern_beats(p), (unsigned)(16u / pattern_beat(p)), prj.mutes,
       prj.clock, core.pat_cur);
    jstr(SCALE_NAMES[prj.scale < SCALE_COUNT ? prj.scale : 0]);
    jc(",\"rootName\":");
    jstr(ROOT_NAMES[prj.root % 12u]);
    jc("}");
}

static void jlocks(uint32_t t, uint32_t s, uint32_t step)
{
    const pattern_t *p = core_pat(&core);
    uint32_t lane = project_track_lane(&prj, t, s), i = pattern_lock_first(p, lane, step), k = 0;
    jc("[");
    for (; i < p->nlock && LOCK_LANE(p->lock[i]) == lane && LOCK_STEP(p->lock[i]) == step; i++) {
        uint32_t pid = LOCK_PID(p->lock[i]);
        const param_def_t *d = pdef(t, s, pid);
        char b[12] = "";
        if (d)
            params_format(d, lock_value(p->lock[i]), b);
        jf("%s{\"pid\":%u,\"v\":%d,\"name\":", k++ ? "," : "", (unsigned)pid, (int)lock_value(p->lock[i]));
        jstr(d ? d->name : "?");
        jc(",\"text\":");
        jstr(b);
        jc("}");
    }
    jc("]");
}

/* a parameter's value as its knob would show it (the editor's type-in finds the value whose text is nearest what was
 * typed): "" for a kind with no format of its own */
EW_KEEP const char *ew_text(uint32_t k, uint32_t id, uint32_t t, uint32_t s, int32_t v)
{
    static char b[16];
    const param_def_t *d = k == NV_PARAM ? pdef(t % GROOVE_TRACKS, s, id) : k == NV_FXG ? fxg_def(id) : 0;
    b[0] = 0;
    if (d && d->fmt != PF_DEST && !(d->fmt == PF_ENUM && d->labels))
        params_format(d, params_clamp(d, v), b);
    return b;
}

/* the 32 punch-ins (the table: one spelling each, FXP_NAMES; their knobs closed up over an empty slot as nav.c
 * pin_slot does, each with its stored slot, range, default and a list's names) */
static void jpunch(void)
{
    static const char *const PN[FXP_COUNT] = FXP_NAMES;
    uint32_t id, k, n;
    jf("{\"page\":%u,\"list\":[", (unsigned)FXP_PAGE);
    for (id = 0; id < FXP_COUNT; id++) {
        jf("%s{\"id\":%u,\"name\":", id ? "," : "", (unsigned)id);
        jstr(PN[id]);
        jc(",\"k\":[");
        for (k = n = 0; k < FXP_NPAR; k++) {
            const param_def_t *d = &FXP_PARAMS[id][k];
            if (!fxp_has(id, k))
                continue;
            jf("%s{\"slot\":%u,\"label\":", n++ ? "," : "", (unsigned)k);
            jstr(d->name);
            jf(",\"lo\":%d,\"hi\":%d,\"def\":%d", (int)d->min, (int)d->max, (int)d->def);
            if (d->fmt == PF_ENUM && d->labels) {
                int32_t v;
                jc(",\"list\":[");
                for (v = d->min; v <= d->max; v++) {
                    char b[12];
                    params_format(d, v, b);
                    jf("%s[%d,", v > d->min ? "," : "", (int)v);
                    jstr(b);
                    jc(",\"\"]");
                }
                jc("]");
            }
            jc("}");
        }
        jc("]}");
    }
    jc("]}");
}
/* the project's punch-in values (raw) and the target */
static void jpins(void)
{
    uint32_t id, k;
    jf("{\"target\":%u,\"pins\":[", prj.fx.pin_target);
    for (id = 0; id < FXP_COUNT; id++) {
        jc(id ? ",[" : "[");
        for (k = 0; k < FXP_NPAR; k++)
            jf("%s%d", k ? "," : "", (int)FXP_PARAMS[id][k].min + (int)prj.pin[id][k]);
        jc("]");
    }
    jc("]}");
}

enum { J_TRACKS, J_GRID, J_PAGES, J_MIXER, J_PATTERNS, J_SONG, J_LOCKS, J_PAGE, J_PUNCH, J_PINS };
/* a view as JSON (a string in the module's memory, good until the next call) */
EW_KEEP const char *ew_json(uint32_t kind, uint32_t a, uint32_t b, int32_t c)
{
    jbegin();
    switch (kind) {
    case J_TRACKS: jtracks(); break;
    case J_GRID: jgrid(); break;
    case J_PAGES: {                   /* a: track, b: sound, c: step (-1 none) */
        static const uint8_t PAGES[] = {PAGE_SOUND, PAGE_ENV, PAGE_LFO, PAGE_FX, PAGE_ARP, PAGE_EDIT, PAGE_GLO};
        uint32_t i;
        jf("{\"track\":%u,\"sound\":%u,\"step\":%d,\"kit\":%d,\"pages\":[", (unsigned)a, (unsigned)b, (int)c,
           project_is_kit(&prj, a % GROOVE_TRACKS));
        for (i = 0; i < sizeof PAGES; i++) {
            if (i)
                jc(",");
            jpage(PAGES[i], a % GROOVE_TRACKS, b, c);
        }
        jc("]}");
        break;
    }
    case J_PAGE:                      /* (one page: a page | sound << 8, b track, c step) */
        jpage((a & 255u) % PAGE_COUNT, b % GROOVE_TRACKS, a >> 8, c);
        break;
    case J_MIXER: jmixer(); break;
    case J_PATTERNS: jpatterns(); break;
    case J_SONG: jsong(); break;
    case J_LOCKS: jlocks(a % GROOVE_TRACKS, b, (uint32_t)c % GROOVE_MAX_STEPS); break;
    case J_PUNCH: jpunch(); break;
    case J_PINS: jpins(); break;
    default: jc("null"); break;
    }
    return js;
}

/* ------------------------------------------------------------------- the stand-in FM-1 (role 1) --- */
EW_KEEP void ew_dev_demo(void)
{
    core_demo(&core);
    nav_loaded(&nav);
    ed_loaded(&dev_ed);
}
EW_KEEP void ew_dev_load(void)        /* a project loaded on the panel: a new one, empty */
{
    project_defaults(&prj);
    core_reload(&core);
    nav_loaded(&nav);
    ed_loaded(&dev_ed);
}
static uint8_t dev_in[ED_FRAME_MAX + 2u];
EW_KEEP uint8_t *ew_dev_inbuf(void) { return dev_in; }
EW_KEEP void ew_dev_in(uint32_t n)    /* the frame in dev_in, F0 .. F7 */
{
    if (n >= 6u && n <= sizeof dev_in && dev_in[0] == 0xF0u && dev_in[n - 1u] == 0xF7u && dev_in[1] == RG_ID0
        && dev_in[2] == RG_ID1 && dev_in[3] == RG_ID2 && dev_in[4] == RG_EDIT)
        ed_sysex(&dev_ed, dev_in + 1, n - 2u);
}
/* ms of the device: each millisecond the sequencer's frames (no voices), the panel's frame work, the editor's pass,
 * and the computer reading 48 bytes of the ring (a USB-MIDI transfer a 1 ms frame, as the host simulator has it) */
EW_KEEP void ew_dev_run(uint32_t ms)
{
    static seq_ev_t ev[SEQ_QUEUE];
    while (ms--) {
        uint32_t frames;
        dev_frac += 44118u;           /* (GROOVE_SR in frames a second, rounded) */
        frames = dev_frac / 1000u;
        dev_frac %= 1000u;
        if (core.seq.tp.playing || core.seq.tp.req_play)
            while (frames) {
                uint32_t n = frames < GROOVE_BLOCK ? frames : GROOVE_BLOCK;
                (void)seq_block(&core.seq, n, ev, SEQ_QUEUE);
                core_sets_take(&core);
                frames -= n;
            }
        nav_time(&nav, dev_ms);
        nav_frame(&nav);
        ed_loop(&dev_ed);
        dev_room = dev_room + 48u > 384u ? 384u : dev_room + 48u;
        dev_ms++;
    }
}
EW_KEEP void ew_dev_session(uint32_t s) { dev_sess = s; }
EW_KEEP int ew_dev_on(void) { return ed_on(&dev_ed); }
EW_KEEP uint32_t ew_dev_gen(void) { return ed_epoch(&dev_ed); }
EW_KEEP void ew_dev_toggle(uint32_t t, uint32_t step)   /* a hand on the panel: a step of track t */
{
    core_step_toggle(&core, t, project_track_lane(&prj, t, 0), step, 100);
    nav.dirty = 1;
}
EW_KEEP void ew_dev_param(uint32_t t, uint32_t pid, int32_t v)   /* .. a knob of track t */
{
    const param_def_t *d = pdef(t, 0, pid);
    if (d)
        project_set_base(&prj, t, 0, pid, params_clamp(d, v));
}
EW_KEEP int32_t ew_dev_base(uint32_t t, uint32_t s, uint32_t pid) { return project_base(&prj, t, s, pid); }
EW_KEEP int ew_dev_trig(uint32_t t, uint32_t s, uint32_t step)
{
    return (pattern_step_c(core_pat(&core), project_track_lane(&prj, t, s), step)->flags & SF_TRIG) != 0u;
}
EW_KEEP uint32_t ew_dev_nlock(void) { return core_pat(&core)->nlock; }
/* (0.5.5) the conductor: i < 0 its chords; else chord i as root | type << 4 | len << 12 */
EW_KEEP int32_t ew_dev_cnd(int32_t i)
{
    const pcond_t *c = &core_pat(&core)->cnd;
    if (i < 0)
        return c->n;
    return (int32_t)(cnd_root(c, (uint32_t)i % CND_MAX) | cnd_type(c, (uint32_t)i % CND_MAX) << 4
                     | cnd_len(c, (uint32_t)i % CND_MAX) << 12);
}
EW_KEEP int32_t ew_dev_micro(uint32_t t, uint32_t s, uint32_t step)
{
    return pattern_step_c(core_pat(&core), project_track_lane(&prj, t, s), step)->micro;
}
EW_KEEP int32_t ew_dev_len(uint32_t t, uint32_t step) { return pattern_step_c(core_pat(&core), t, step)->len; }
EW_KEEP int32_t ew_dev_note(uint32_t t, uint32_t step, uint32_t k)   /* note k of a melodic step, -1 none */
{
    uint8_t n = pattern_notes(core_pat(&core), t % GROOVE_TRACKS, step % GROOVE_MAX_STEPS)[k % GROOVE_CHORD];
    return n == GROOVE_NOTE_NONE ? -1 : n;
}
/* the locks of track t's sound s (-1 every lane of it) in the playing pattern */
EW_KEEP uint32_t ew_dev_locks(uint32_t t, int32_t s)
{
    uint32_t k, n = 0, lanes = project_is_kit(&prj, t) ? project_lanes(&prj, t) : 1u;
    for (k = 0; k < lanes; k++)
        if (s < 0 || (uint32_t)s == k)
            n += pattern_lock_count(core_pat(&core), project_track_lane(&prj, t, k), -1);
    return n;
}
EW_KEEP uint32_t ew_dev_engine(uint32_t t) { return prj.trk[t % GROOVE_TRACKS].engine; }
EW_KEEP int ew_dev_playing(void) { return core.seq.tp.playing; }
EW_KEEP uint32_t ew_dev_track(void) { return nav.track; }
/* the punch-ins: held as keys (the editor's pads), the pre-roll's wish, REC on the panel, a value, a lane entry */
EW_KEEP uint32_t ew_dev_keyon(void) { return core.mix.key_on; }
EW_KEEP uint32_t ew_dev_arm(void) { return core.mix.pin.arm; }
EW_KEEP void ew_dev_rec(uint32_t on) { nav.rec = (uint8_t)(on != 0); }
EW_KEEP int32_t ew_dev_pin(uint32_t id, uint32_t k) { return FXP_PARAMS[id % FXP_COUNT][k % FXP_NPAR].min + prj.pin[id % FXP_COUNT][k % FXP_NPAR]; }
EW_KEEP uint32_t ew_dev_target(void) { return prj.fx.pin_target; }
EW_KEEP uint32_t ew_dev_sfx(uint32_t step, uint32_t what)   /* step's entry: 0 its id (+1, 0 none), 1 len, 2.. v */
{
    const sfx_t *e = &core_pat(&core)->sfx[step % GROOVE_MAX_STEPS];
    return what == 0u ? e->id : what == 1u ? e->len : e->v[(what - 2u) % FXP_NPAR];
}
static uint8_t telf[RG_TEL_FRAME];
EW_KEEP uint8_t *ew_dev_tel(void)     /* a telemetry frame (version 5) as the FM-1 sends it, its length RG_TEL_FRAME */
{
    rg_tel_t t;
    memset(&t, 0, sizeof t);
    t.cores = 1;
    t.flags = core.seq.tp.playing ? RG_F_PLAYING : 0u;
    {
        uint32_t i;
        for (i = 0; i < GROOVE_TRACKS; i++)
            t.engine[i] = prj.trk[i].engine;
    }
    ed_tel(&dev_ed, t.ed);
    (void)rg_tel_frame(telf, &t);
    return telf;
}
EW_KEEP uint32_t ew_dev_tel_len(void) { return RG_TEL_FRAME; }
