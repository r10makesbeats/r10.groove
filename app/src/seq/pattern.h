/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern: plain POD, no pointers, so it copies by assignment and packs to bytes (pattern_pack: the bank, undo,
 * the clipboard, slice 6's storage).
 *
 * A pattern holds GROOVE_LANES lanes of 64 steps: lane t (0..11) is track t's melodic row, with up to 6 chord notes a
 * step (4 until 0.4.2); lanes 12.. are the kit slots' sounds (12 + slot * 11 + sound), without notes (a kit sound's note is its
 * model). A track's lanes share its length (ptrack_t.len, 1..64) and swing. P-locks live in one sparse pool per
 * pattern: packed 32-bit entries (lane, step, param id, value) kept sorted, so a step's locks sit together and a
 * lookup is a binary search; a step with any lock has SF_LOCKS set, so the render only searches those.
 *
 * Threads: the render only reads a pattern. The main loop writes it: a single byte or an aligned word at a time is
 * safe as is; anything that moves several fields (the lock pool, paste, unpack) runs with the render locked out
 * (core.h's lock hook). Pure: no platform calls. */
#pragma once
#include <stdint.h>
#include "../groove.h"

#define PATTERN_VERSION 13u           /* 13 (0.5.5): the conductor (pattern_t.cnd, docs/DESIGN.md § Chord follow
                                       * and the conductor; packed only when it has a chord, behind XT_CND in the
                                       * time part: every other pattern is a 12's bytes but for its number, which
                                       * project_bank_repack moves; older firmware refuses a 13);
                                       * 12 (0.4.2): a step holds 6 notes (GROOVE_CHORD; 4 before): a list runs to 6
                                       * and the raw form has a second shape for a fifth or sixth note (pattern.c
                                       * PN_MASK). Every byte of an 11 means what it did, so an 11 is a 12 but for
                                       * its number (project_bank_repack writes it), and its steps' places 5 and 6
                                       * are empty; older firmware refuses a 12;
                                       * 11 (0.4.0): the pattern's bytes as 10's; in the bank its sounds follow them
                                       * (seq/sset.h: every pattern has its own sound set). A 10 in the bank is a
                                       * pattern from before, with no sounds of its own;
                                       * 10 (0.3.9): the pattern's own mutes (pattern_t.mute / kmute, MUTES
                                       * PATTERN: docs/DESIGN.md § Mutes; packed only when one is set, under a bit
                                       * of the time part 9 refused. A 9 is a 10 without them);
                                       * 9 (0.3.8): the tracks' SPEEDs and the time signature (ptrack_t.speed,
                                       * pattern_t.beats / unit; packed only when not 1x / 4/4, behind the marker 8
                                       * kept free: a zero track word. An 8 is a 9 without them);
                                       * 8 (0.3.6): the bytes of a pattern played by hand or doubled (pattern.c: a
                                       * base velocity, a base length, fields every step carries, the tracks' base
                                       * length, a step as "the fields of the k-th before it"; each only where it
                                       * is smaller, so never more bytes than 7's; a 6 or a 7 is an 8 without them);
                                       * 7 (0.3.2): a track's RESET (ptrack_t.reset; PH_RST, packed only when on: a
                                       * version 6 pattern is a 7 without it, every RESET OFF);
                                       * 6 (0.3.1): field-sparse steps, maps to the lane's length, a compact header
                                       * and compact locks (pattern.c: a quarter to a half of 5's bytes; never more);
                                       * 5: 12 tracks (lanes 0..11 melodic, 12..33 the kit slots'), the lock's
                                       * 6-bit lane, a 42-byte header (4 and older unpack: their lanes 8.. move up 4);
                                       * 4: LP / HP FILTER, HALF TIME, VOWEL, DOUBLE TIME's new knobs (3 migrates:
                                       * fx/fx.h fxp_from_v3); 3: a step-FX entry's 4 values; 2: the step-FX lane */

/* step flags */
#define SF_TRIG 0x01u
#define SF_ACCENT 0x02u
#define SF_LOCKS 0x04u                /* it has p-locks in the pool (kept by the lock calls) */
#define SF_RAT_SH 3u                  /* ratchet count - 1 (0..7: x1..x8) */
#define SF_RAT (7u << SF_RAT_SH)
#define SF_SLIDE 0x40u                /* (0.5.6, appended) SLIDE: a melodic step's note holds into the lane's next trig,
                                       * which slides on a gliding engine and is a tie elsewhere (seq.c slide_into) */

/* conditions (step_t.cond): one byte, A:B pairs enumerated after the named ones */
enum { COND_NONE, COND_FILL, COND_NFILL, COND_FIRST, COND_NFIRST, COND_PRE, COND_NPRE, COND_AB };
#define COND_AB_MAX 8u                /* A:B with B 2..8 */
#define COND_LAST (COND_AB + 35u)     /* (0.5.3, appended after 8:8) LAST: the pattern's final pass before it changes */
#define COND_NLAST (COND_AB + 36u)    /* .. NOT LAST */
#define COND_COUNT (COND_AB + 37u)    /* the named, 2 + 3 + ... + 8 pairs, LAST, NOT LAST */
uint32_t cond_ab(uint32_t a, uint32_t b);   /* the cond value of A:B (1 <= a <= b, 2 <= b <= 8) */
int cond_ab_parts(uint32_t cond, uint32_t *a, uint32_t *b);   /* 1: it is an A:B */
void cond_text(uint32_t cond, char *out);

/* arp (step_t.arp): mode in bits 0..2 and 6 (0.5.3: its fourth bit, never set before), rate index in bits 3..5. The
 * modes are stored (the step arp's and project_live_t.mode): append only. 0.5.3 (shared spec § 1): CONVERGE the
 * outside notes inward, DIVERGE the middle outward, PINKY the top note between every other, THUMB the bottom note
 * between every other, WALK a random walk of one place (the dice: LOCK freezes it) */
enum { ARP_OFF, ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_RANDOM, ARP_ORDER, ARP_CONVERGE, ARP_DIVERGE, ARP_PINKY, ARP_THUMB,
       ARP_WALK, ARP_MODES };
#define ARP_RATES 7u                  /* notes per step: 1 2 3 4 6 8, then 1.5 (3 in 2 steps: a live 1/16T recorded) */
#define ARP_RATE_X1_5 6u
#define ARP_MODE(a) (((a) & 7u) | ((a) >> 3 & 8u))
#define ARP_RATE(a) (((a) >> 3) & 7u)
static inline uint8_t arp_make(uint32_t m, uint32_t r) { return (uint8_t)((m & 7u) | (r & 7u) << 3 | (m & 8u) << 3); }
#define ARP_MAKE(m, r) arp_make((uint32_t)(m), (uint32_t)(r))   /* (a function: m is read once) */
float arp_rate_iv(uint32_t rate_index);   /* steps between the arp's notes: 1, 1/2 .. 1/8, 2/3 */

#define STEP_LEN_UNIT 8u              /* step_t.len counts 1/8 steps: 1..STEP_LEN_MAX */
#define STEP_LEN_MAX 128u             /* 16 steps */
#define STEP_LEN_DEFAULT 6u
#define STEP_VEL_DEFAULT 100u
#define STEP_MICRO_MAX 12             /* micro-timing: +-12/24 of a step (half a step either way) */

typedef struct {
    uint8_t flags;                    /* SF_* */
    uint8_t vel;                      /* 1..127 */
    uint8_t len;                      /* note length, 1/8 steps */
    int8_t micro;                     /* -12..12, 1/24 step */
    uint8_t prob;                     /* 0..100 % */
    uint8_t cond;                     /* COND_* */
    int8_t ramp;                      /* ratchet velocity ramp, -100..100 % from the first hit to the last */
    uint8_t arp;                      /* ARP_MAKE(mode, rate): plays the chord's notes in turn over the length */
} step_t;

/* SPEED (0.3.8, docs/DESIGN.md § Sequencer): a track's steps against the pattern's 16ths. The ids are stored
 * (ptrack_t.speed; 0 is 1x, so every older pattern is 1x): append only. The knob's order is SPD_ORDER's */
enum { SPD_1, SPD_1_8, SPD_1_4, SPD_1_2, SPD_3_4, SPD_3_2, SPD_2, SPD_COUNT };
#define PTICKS 24u                    /* pattern time: ticks a 16th (QUANT_TICKS: a track's ticks a step of its own) */
extern const uint8_t SPD_TICKS[SPD_COUNT];    /* a step's ticks: 24 / speed (24 192 96 48 32 16 12) */
extern const uint8_t SPD_ORDER[SPD_COUNT];    /* the knob's order, slow to fast: 1/8x 1/4x 1/2x 3/4x 1x 3/2x 2x */
extern const char *const SPD_NAMES[SPD_COUNT];   /* in the knob's order */
extern const float SPD_MULT[SPD_COUNT];       /* a step's length in 16ths (1x: exactly 1) */
uint32_t spd_place(uint32_t speed);           /* an id's place in the knob's order */

/* SWING TYPE (0.5.3, docs/DESIGN.md § Sequencer): the swing's shape, a table of tick offsets a 16th at full amount
 * (swing 75 %), scaled by the swing amount. The ids are stored (project_lofi_t.swtype; track_t.swtype is 1 + one, 0
 * GLB): append only. STRAIGHT is the swing as it always was: seq.c plays it with its own expression */
enum { SWT_STRAIGHT, SWT_16, SWT_8, SWT_TRIPLET, SWT_LAZY, SWT_DRUNK, SWT_COUNT };
extern const char *const SWT_NAMES[SWT_COUNT];
/* the offset of the k-th 16th (from the pattern's start; a track's own k-th step at another SPEED) in 1/24 16th at
 * full amount */
int32_t swt_ticks(uint32_t type, uint32_t k);
/* .. scaled by the swing amount sw (50..75 %), in 16ths (a track's steps at another SPEED: x its step's length) */
float swt_steps(uint32_t type, uint32_t k, uint32_t sw);

#define PTRACK_RESET_MAX 128u         /* a RESET's longest window in 16ths (a LEN stays GROOVE_MAX_STEPS): past LEN x
                                       * its step's length it only means more whole passes before the restart */
typedef struct {
    uint8_t len;                      /* 1..64 */
    uint8_t swing;                    /* 0: the project's, else 50..75 % */
    uint8_t reset;                    /* RESET (0.3.2): 0 OFF (free polymeter), else 1..PTRACK_RESET_MAX (128 since
                                       * 0.3.13, 64 before: the byte and its pack as they were): the track starts over
                                       * at its step 1 every this many pattern steps, counted from the pattern's start */
    uint8_t speed;                    /* SPEED (0.3.8): SPD_* (0: 1x; the spare byte before) */
} ptrack_t;

static inline uint32_t ptrack_ticks(const ptrack_t *t) { return SPD_TICKS[t->speed < SPD_COUNT ? t->speed : 0u]; }
/* the ticks a track's step must be processed before its own 16th's look-ahead (half a 16th): micro-timing pulls a
 * trig half of the track's step early, which is more than that on a track slower than 1x (seq.c process_step) */
static inline uint32_t ptrack_early(const ptrack_t *t)
{
    uint32_t d = ptrack_ticks(t);
    return d > PTICKS ? d / 2u - PTICKS / 2u : 0u;
}

/* where a track is at pattern tick pt (1/24 of a 16th, counted from the pattern's start: seq.c's pnext x 24): its
 * step, in *loop (NULL: not wanted) its pass, the count the A:B and FIRST conditions read, and in *in (NULL: not
 * wanted) the ticks into that step (of ptrack_ticks). A step lasts d = 24 / speed ticks. Free (RESET OFF): the k-th
 * step since the start (k = pt / d) is step k % len of pass k / len. With RESET r: the same inside each window of
 * r 16ths (r x 24 ticks), and every start at step 1, whether the length or the reset brought it there, is a new
 * pass: a window holds ceil(r x 24 / (len x d)) of them, its last cut short (LEN 3, RESET 16 at 1x: 1 2 3 1 2 3 1 2
 * 3 1 2 3 1 2 3 1, six passes a window) */
static inline uint32_t ptrack_at(const ptrack_t *t, uint32_t pt, uint32_t *loop, uint32_t *in)
{
    uint32_t len = t->len ? t->len : 16u, d = ptrack_ticks(t), r = t->reset * PTICKS, k, w, span;
    if (!r) {
        k = pt / d;
        if (in)
            *in = pt - k * d;
        if (loop)
            *loop = k / len;
        return k % len;
    }
    w = pt % r;
    k = w / d;
    if (in)
        *in = w - k * d;
    span = len * d;
    if (loop)
        *loop = pt / r * ((r + span - 1u) / span) + k / len;
    return k % len;
}
/* .. on pattern step ps (a 16th's first tick): the ONE placement for a caller on the 16th grid. At 1x the two
 * divides it always was (the render's common case); another speed goes through ptrack_at */
static inline uint32_t ptrack_step(const ptrack_t *t, uint32_t ps, uint32_t *loop)
{
    uint32_t len = t->len ? t->len : 16u, r = t->reset, w;
    if (t->speed)
        return ptrack_at(t, ps * PTICKS, loop, 0);
    if (!r) {
        if (loop)
            *loop = ps / len;
        return ps % len;
    }
    w = ps % r;
    if (loop)
        *loop = ps / r * ((r + len - 1u) / len) + w / len;
    return w % len;
}
/* the first tick at or after pt on which one of the track's steps starts (its speed grid from the pattern's start,
 * or from the RESET window's) */
static inline uint32_t ptrack_next(const ptrack_t *t, uint32_t pt)
{
    uint32_t d = ptrack_ticks(t), r = t->reset * PTICKS, w, m;
    if (!r) {
        m = pt % d;
        return m ? pt + d - m : pt;
    }
    w = pt % r;
    m = w % d;
    if (!m)
        return pt;
    return w + d - m >= r ? pt + r - w : pt + d - m;   /* (the window ends first: its start is a step's) */
}
/* the steps a track's playing position runs over before it repeats: a RESET that ends before its length does plays
 * only the steps that start inside the window (live record quantises on that loop) */
static inline uint32_t ptrack_span(const ptrack_t *t)
{
    uint32_t len = t->len ? t->len : 16u, d = ptrack_ticks(t), n;
    if (!t->reset)
        return len;
    n = (t->reset * PTICKS + d - 1u) / d;
    return n < len ? n : len;
}
/* a track's loop in ticks: its length in time, or its RESET's window */
static inline uint32_t ptrack_loop_ticks(const ptrack_t *t)
{
    uint32_t n = (t->len ? t->len : 16u) * ptrack_ticks(t);
    return t->reset && t->reset * PTICKS < n ? t->reset * PTICKS : n;
}

/* the step-FX lane (docs/DESIGN.md § Punch-in and step FX): one punch-in a step at most, on the pattern's master
 * length (the longest track); playback engages it on the step's grid time and releases it len quarter steps later */
#define SFX_LEN_UNIT 4u               /* sfx_t.len counts 1/4 steps: 1..255 (up to 63.75 steps) */
typedef struct {
    uint8_t id;                       /* the punch-in (fx/fx.h fxp_id_t) + 1; 0: none */
    uint8_t len;                      /* how long it stays engaged, 1/4 steps (1..255) */
    uint8_t v[4];                     /* its values as recorded (fx/fx.h FXP_PARAMS: raw - min) */
} sfx_t;

/* COND, the conductor (0.5.5, docs/DESIGN.md § Chord follow and the conductor): the pattern's progression, up to
 * CND_MAX chords in order, looping on its own length from the pattern's start; n 0: off. A chord is two bytes: its
 * root (0..11) and its length in fours of steps less one (bits 4..7: 4..64 steps), then its type (seq/project.h
 * CHD_*, never CHD_OFF). Written by the main loop under the lock hook (core_cnd_*), read by the render (seq.c) */
#define CND_MAX 16u
#define CND_LEN_DEFAULT 16u           /* a new chord's length in steps */
#define CND_LEN_MAX 64u
#define CND_TYPES 27u                 /* the chord types a chord may have: 1..CND_TYPES - 1 (seq/project.h CHD_COUNT:
                                       * project.h checks they agree) */
typedef struct {
    uint8_t n, rsv;
    uint8_t c[CND_MAX][2];
    uint8_t rsv2[2];                  /* (36 B: pattern_t keeps no padding of its own, the editor hashes every byte) */
} pcond_t;
static inline uint32_t cnd_root(const pcond_t *c, uint32_t i) { return c->c[i][0] & 15u; }
static inline uint32_t cnd_len(const pcond_t *c, uint32_t i) { return ((uint32_t)(c->c[i][0] >> 4) + 1u) * 4u; }
static inline uint32_t cnd_type(const pcond_t *c, uint32_t i) { return c->c[i][1]; }
static inline void cnd_put(pcond_t *c, uint32_t i, uint32_t root, uint32_t type, uint32_t len)
{
    len = len < 4u ? 4u : len > CND_LEN_MAX ? CND_LEN_MAX : len;
    c->c[i][0] = (uint8_t)((root % 12u) | ((len / 4u - 1u) << 4));
    c->c[i][1] = (uint8_t)(type && type < CND_TYPES ? type : 1u);
}
/* the progression's length in steps (0: off), and the chord sounding on pattern step ps (-1: none) */
uint32_t cnd_total(const pcond_t *c);
int32_t cnd_at(const pcond_t *c, uint32_t ps);

typedef struct {
    uint16_t version;
    uint16_t nlock;                   /* entries of lock in use */
    uint8_t beats;                    /* the time signature (0.3.8): BEATS 1..16 (0 reads as 4) */
    uint8_t unit;                     /* .. over UNIT: SIG_4, SIG_8, SIG_16 (a beat of 4, 2, 1 steps) */
    /* the pattern's own mutes (0.3.9, docs/DESIGN.md § Mutes): a bit per track, and per sound of each kit slot.
     * What plays while the project's MUTES is PATTERN; kept, ignored, while it is PROJECT. The main loop's (a word
     * at a time); the render reads them when the pattern takes over */
    uint16_t mute;
    uint16_t kmute[GROOVE_KIT_SLOTS];
    ptrack_t trk[GROOVE_TRACKS];
    step_t mel[GROOVE_TRACKS][GROOVE_MAX_STEPS];
    uint8_t note[GROOVE_TRACKS][GROOVE_MAX_STEPS][GROOVE_CHORD];   /* GROOVE_NOTE_NONE: unused */
    step_t kit[GROOVE_KIT_SLOTS][GROOVE_KIT_SOUNDS][GROOVE_MAX_STEPS];
    sfx_t sfx[GROOVE_MAX_STEPS];      /* the step-FX lane */
    uint32_t lock[GROOVE_LOCKS];      /* sorted by LOCK_KEY */
    pcond_t cnd;                      /* (13) COND, the conductor: after the lock pool, so every field before it keeps
                                       * its place (the editor's PAT region) */
} pattern_t;

/* a lock entry: lane 6 bits, step 6, param id 7, value 13 (signed; PARAM_VMIN..PARAM_VMAX). PATTERN_VERSION 4 and
 * older had lane 5, value 14 (LOCK4_*: pattern_unpack moves them) */
#define LOCK_MAKE(lane, step, pid, v)                                                                              \
    ((uint32_t)(lane) << 26 | (uint32_t)(step) << 20 | (uint32_t)(pid) << 13 | ((uint32_t)(v) & 0x1FFFu))
#define LOCK_LANE(e) ((e) >> 26)
#define LOCK_STEP(e) (((e) >> 20) & 63u)
#define LOCK_PID(e) (((e) >> 13) & 127u)
#define LOCK_KEY(e) ((e) >> 13)
static inline int32_t lock_value(uint32_t e) { return (int32_t)(e << 19) >> 19; }

/* a copied run of steps (one step, or a page of a track's lanes), with its locks, lane / step relative */
#define CLIP_LOCKS 160u
typedef struct {
    uint8_t nlanes, nsteps, has_notes, rsv;
    uint16_t nlock, rsv2;
    step_t st[GROOVE_KIT_SOUNDS][GROOVE_PAGE_STEPS];
    uint8_t note[GROOVE_PAGE_STEPS][GROOVE_CHORD];
    uint32_t lock[CLIP_LOCKS];
} pclip_t;

/* the time signature (docs/DESIGN.md § Sequencer): a step stays a 16th; a beat is 16 / UNIT steps, a bar BEATS of
 * them (64 steps at most: 16/4) */
enum { SIG_4, SIG_8, SIG_16, SIG_UNITS };
#define SIG_BEATS_MAX 16u
static inline uint32_t pattern_beat(const pattern_t *p) { return 4u >> (p->unit < SIG_UNITS ? p->unit : 0u); }
static inline uint32_t pattern_beats(const pattern_t *p) { return p->beats && p->beats <= SIG_BEATS_MAX ? p->beats : 4u; }
static inline uint32_t pattern_bar(const pattern_t *p) { return pattern_beats(p) * pattern_beat(p); }
static inline int pattern_sig_plain(const pattern_t *p) { return pattern_beats(p) == 4u && pattern_beat(p) == 4u; }
/* a length (a LEN, a RESET) of whole bars of `was` steps as that many bars of `bar` steps (past max, 64 for a LEN
 * and PTRACK_RESET_MAX for a RESET: the most whole bars that fit, one at least when a bar fits); any other length
 * as it is */
uint32_t sig_convert_max(uint32_t len, uint32_t was, uint32_t bar, uint32_t max);
uint32_t sig_convert(uint32_t len, uint32_t was, uint32_t bar);   /* (a LEN's: max 64) */
/* a new signature: every track's LEN and RESET that were whole bars keep their bar count (sig_convert); the steps
 * past a new length keep their data. Several bytes move: under the lock hook */
void pattern_set_sig(pattern_t *p, uint32_t beats, uint32_t unit);

void step_default(step_t *s);
void pattern_clear(pattern_t *p);
step_t *pattern_step(pattern_t *p, uint32_t lane, uint32_t step);
const step_t *pattern_step_c(const pattern_t *p, uint32_t lane, uint32_t step);
uint8_t *pattern_notes(pattern_t *p, uint32_t lane, uint32_t step);   /* NULL: a kit lane */
/* the pattern's end, in 16ths: the longest track in time (LEN x 24 / speed ticks), made up to a whole 16th: where a
 * queued pattern takes over. 1..512 (LEN 64 at 1/8x) */
uint32_t pattern_master_len(const pattern_t *p);
/* the step-FX lane's step on pattern step ps: the lane is 64 steps and runs with the pattern (it wraps inside a
 * pattern longer than that), and its length (the master length, 64 at most) */
static inline uint32_t pattern_sfx_len(uint32_t ml) { return ml > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : ml ? ml : 16u; }
static inline uint32_t pattern_sfx_step(uint32_t ml, uint32_t ps)
{
    return ps % (ml ? ml : 16u) % GROOVE_MAX_STEPS;
}
/* NOTE locks (seq/params.h PID_NOTE, 0.2.22): a melodic step's lowest note (-1: a kit lane, a step with no trig or
 * no note), and a chord of n notes moved so its lowest is low, the others keeping their intervals (each clamped into
 * 0..127) */
int32_t pattern_low_note(const pattern_t *p, uint32_t lane, uint32_t step);
void notes_move(uint8_t *notes, uint32_t n, int32_t low);
static inline uint32_t step_ratchet(const step_t *s) { return ((s->flags & SF_RAT) >> SF_RAT_SH) + 1u; }
static inline void step_set_ratchet(step_t *s, uint32_t n)
{
    n = n < 1u ? 1u : n > 8u ? 8u : n;
    s->flags = (uint8_t)((s->flags & ~SF_RAT) | (n - 1u) << SF_RAT_SH);
}

/* locks (main loop; under the lock hook) */
int pattern_lock_find(const pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid);   /* index, -1 */
uint32_t pattern_lock_first(const pattern_t *p, uint32_t lane, uint32_t step);   /* first index at or past it */
int pattern_lock_set(pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid, int32_t v);   /* 0, -1 full */
int pattern_lock_clear(pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid);   /* 1 one went */
uint32_t pattern_lock_clear_range(pattern_t *p, uint32_t lane, uint32_t step0, uint32_t nsteps, int pid);
uint32_t pattern_lock_count(const pattern_t *p, uint32_t lane, int step);   /* step -1: the whole lane */
/* every lock of a lane through fn (an engine or insert type changed: core.c remaps the ids): fn returns the id the
 * lock moves to (-1: dropped) and may change *v; two on one step after it: the first stays. The locks it changed */
uint32_t pattern_lock_map(pattern_t *p, uint32_t lane, int32_t (*fn)(void *ctx, uint32_t pid, int32_t *v), void *ctx);

/* edits */
void pattern_clear_lane(pattern_t *p, uint32_t lane);
void pattern_copy_steps(const pattern_t *p, pclip_t *c, uint32_t lane0, uint32_t nlanes, uint32_t step0,
                        uint32_t nsteps);
uint32_t pattern_paste_steps(pattern_t *p, const pclip_t *c, uint32_t lane0, uint32_t step0);   /* locks dropped */
/* double a track: its lanes' steps 0..len-1 again at len..2len-1 (locks too), len x 2 (its RESET as it was). 0:
 * already over 32 */
int pattern_double_track(pattern_t *p, uint32_t track, const uint8_t *lanes, uint32_t nlanes);

/* quantise (docs/DESIGN.md § Live record). Times are 1/24-step ticks in a track's loop of len steps (step * 24 +
 * micro; negative: before step 0, a count-in's last half step). quant_tick moves a tick strength % (0..100) of the
 * way to the nearest grid point, grid steps apart (0: none, the tick as it is); the loop's end (the next step 0) is a
 * grid point too, so odd lengths snap to their downbeat; a tie goes to the earlier point. quant_split makes a tick a
 * step (wrapped into 0..len-1) and its micro (-11..+12, the way live record splits it) */
#define QUANT_TICKS 24
int32_t quant_tick(int32_t tick, uint32_t len, uint32_t grid, uint32_t strength);
uint32_t quant_split(int32_t tick, uint32_t len, int32_t *micro);
/* quantise a lane's trigs (steps 0..len-1; sel: a flag per step to move, NULL all of them): each moves with its
 * notes, step data and p-locks. Two on one step: the louder stays (a tie: the one already there), the other goes
 * with its locks. The lock pool moves: under the lock hook. Returns the trigs that moved */
uint32_t pattern_quantize(pattern_t *p, uint32_t lane, uint32_t len, const uint8_t *sel, uint32_t grid,
                          uint32_t strength);
/* every lock of a lane onto step map[s] (s 0..63; -1: dropped), the pool sorted again and the lane's SF_LOCKS as the
 * locks now are (quantise, seq/gen.c's moves). Under the lock hook */
void pattern_lock_move(pattern_t *p, uint32_t lane, const int8_t *map);

uint32_t pattern_sfx_count(const pattern_t *p);   /* the step-FX lane's entries */
void pattern_sfx_clear(pattern_t *p);

/* packing (version 12, pattern.c): only what differs from an empty pattern, each step only its fields that differ
 * from the pattern's commonest (or one byte when a step before it has the same), the locks a byte or two each, the
 * step-FX entries, the speeds and the signature only when not 1x / 4/4, the mutes only when one is set; never more
 * bytes than version 8's, 7's or 5's for what those could hold. Bytes written, -1 when over max (out NULL: -1) */
int pattern_pack(const pattern_t *p, uint8_t *out, uint32_t max);
int pattern_packed_size(const pattern_t *p);
/* 1: the pattern holds nothing but, perhaps, a time signature or mutes (which alone do not make a pattern written:
 * the bank keeps no bytes for it, core.c commit_from) */
int pattern_blank(const pattern_t *p);
/* .. the same of a pattern whose tracks are all len long, len not 16 (a pattern never used under a player's default
 * LEN, seq/udefs.h): 1 when it holds nothing else */
int pattern_blank_len(const pattern_t *p, uint32_t len);
/* 0 ok, -1 refused (p left cleared); len 0: an empty pattern (a bank entry never written: 0 bytes, ok). Reads every
 * version from 2 (an older one's bytes stay as they are until packed again: project_bank_repack) */
int pattern_unpack(pattern_t *p, const uint8_t *in, uint32_t len);
#define PATTERN_PACK_EMPTY 4u         /* the packed size of an empty pattern (42 at version 5, 44 before); the bank
                                       * keeps 0 bytes for one (core.c commit_from, project_bank_repack) */
uint32_t pattern_pack_empty(uint8_t *out);   /* an empty pattern's bytes (PATTERN_PACK_EMPTY), no pattern needed */
