/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern: plain POD, no pointers, so it copies by assignment and packs to bytes (pattern_pack: the bank, undo,
 * the clipboard, slice 6's storage).
 *
 * A pattern holds GROOVE_LANES lanes of 64 steps: lane t (0..11) is track t's melodic row, with up to 4 chord notes a
 * step; lanes 12.. are the kit slots' sounds (12 + slot * 11 + sound), without notes (a kit sound's note is its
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

#define PATTERN_VERSION 8u            /* 8 (0.3.6): the bytes of a pattern played by hand or doubled (pattern.c: a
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

/* conditions (step_t.cond): one byte, A:B pairs enumerated after the named ones */
enum { COND_NONE, COND_FILL, COND_NFILL, COND_FIRST, COND_NFIRST, COND_PRE, COND_NPRE, COND_AB };
#define COND_AB_MAX 8u                /* A:B with B 2..8 */
#define COND_COUNT (COND_AB + 35u)    /* 2 + 3 + ... + 8 pairs */
uint32_t cond_ab(uint32_t a, uint32_t b);   /* the cond value of A:B (1 <= a <= b, 2 <= b <= 8) */
int cond_ab_parts(uint32_t cond, uint32_t *a, uint32_t *b);   /* 1: it is an A:B */
void cond_text(uint32_t cond, char *out);

/* arp (step_t.arp): mode in bits 0..2, rate index in bits 3..5 */
enum { ARP_OFF, ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_RANDOM, ARP_ORDER, ARP_MODES };
#define ARP_RATES 7u                  /* notes per step: 1 2 3 4 6 8, then 1.5 (3 in 2 steps: a live 1/16T recorded) */
#define ARP_RATE_X1_5 6u
#define ARP_MODE(a) ((a) & 7u)
#define ARP_RATE(a) (((a) >> 3) & 7u)
#define ARP_MAKE(m, r) ((uint8_t)(((m) & 7u) | ((r) & 7u) << 3))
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

typedef struct {
    uint8_t len;                      /* 1..64 */
    uint8_t swing;                    /* 0: the project's, else 50..75 % */
    uint8_t reset;                    /* RESET (0.3.2): 0 OFF (free polymeter), else 1..64: the track starts over at
                                       * its step 1 every this many pattern steps, counted from the pattern's start */
    uint8_t rsv;
} ptrack_t;

/* where a track is on pattern step ps (counted from the pattern's start: seq.c's pnext): its step, and in *loop
 * (NULL: not wanted) its pass, the count the A:B and FIRST conditions read. Free (RESET OFF): step ps % len, pass
 * ps / len. With RESET r: the same inside each r-step window (ps % r), and every start at step 1, whether the
 * length or the reset brought it there, is a new pass: a window holds ceil(r / len) of them, its last cut short
 * when r is not a multiple of len (LEN 3, RESET 16: 1 2 3 1 2 3 1 2 3 1 2 3 1 2 3 1, six passes a window) */
static inline uint32_t ptrack_step(const ptrack_t *t, uint32_t ps, uint32_t *loop)
{
    uint32_t len = t->len ? t->len : 16u, r = t->reset, w;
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
/* the steps a track's playing position runs over before it repeats: RESET r below its length plays only r of
 * them (live record quantises on that loop) */
static inline uint32_t ptrack_span(const ptrack_t *t)
{
    uint32_t len = t->len ? t->len : 16u;
    return t->reset && t->reset < len ? t->reset : len;
}

/* the step-FX lane (docs/DESIGN.md § Punch-in and step FX): one punch-in a step at most, on the pattern's master
 * length (the longest track); playback engages it on the step's grid time and releases it len quarter steps later */
#define SFX_LEN_UNIT 4u               /* sfx_t.len counts 1/4 steps: 1..255 (up to 63.75 steps) */
typedef struct {
    uint8_t id;                       /* the punch-in (fx/fx.h fxp_id_t) + 1; 0: none */
    uint8_t len;                      /* how long it stays engaged, 1/4 steps (1..255) */
    uint8_t v[4];                     /* its values as recorded (fx/fx.h FXP_PARAMS: raw - min) */
} sfx_t;

typedef struct {
    uint16_t version;
    uint16_t nlock;                   /* entries of lock in use */
    ptrack_t trk[GROOVE_TRACKS];
    step_t mel[GROOVE_TRACKS][GROOVE_MAX_STEPS];
    uint8_t note[GROOVE_TRACKS][GROOVE_MAX_STEPS][GROOVE_CHORD];   /* GROOVE_NOTE_NONE: unused */
    step_t kit[GROOVE_KIT_SLOTS][GROOVE_KIT_SOUNDS][GROOVE_MAX_STEPS];
    sfx_t sfx[GROOVE_MAX_STEPS];      /* the step-FX lane */
    uint32_t lock[GROOVE_LOCKS];      /* sorted by LOCK_KEY */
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

void step_default(step_t *s);
void pattern_clear(pattern_t *p);
step_t *pattern_step(pattern_t *p, uint32_t lane, uint32_t step);
const step_t *pattern_step_c(const pattern_t *p, uint32_t lane, uint32_t step);
uint8_t *pattern_notes(pattern_t *p, uint32_t lane, uint32_t step);   /* NULL: a kit lane */
uint32_t pattern_master_len(const pattern_t *p);   /* the longest track: where a queued pattern takes over */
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

uint32_t pattern_sfx_count(const pattern_t *p);   /* the step-FX lane's entries */
void pattern_sfx_clear(pattern_t *p);

/* packing (version 8, pattern.c): only what differs from an empty pattern, each step only its fields that differ
 * from the pattern's commonest (or one byte when a step before it has the same), the locks a byte or two each, the
 * step-FX entries; never more bytes than version 7's or 5's. Bytes written, -1 when over max (out NULL: -1) */
int pattern_pack(const pattern_t *p, uint8_t *out, uint32_t max);
int pattern_packed_size(const pattern_t *p);
/* 0 ok, -1 refused (p left cleared); len 0: an empty pattern (a bank entry never written: 0 bytes, ok). Reads every
 * version from 2 (an older one's bytes stay as they are until packed again: project_bank_repack) */
int pattern_unpack(pattern_t *p, const uint8_t *in, uint32_t len);
#define PATTERN_PACK_EMPTY 4u         /* the packed size of an empty pattern (42 at version 5, 44 before); the bank
                                       * keeps 0 bytes for one (core.c commit_from, project_bank_repack) */
uint32_t pattern_pack_empty(uint8_t *out);   /* an empty pattern's bytes (PATTERN_PACK_EMPTY), no pattern needed */
