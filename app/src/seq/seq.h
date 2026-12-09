/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The playback engine: it turns the playing pattern into note, lock and clock events at exact frames inside each
 * render block. Owned by the render (seq_block); the main loop only posts requests (seq_req_*, seq_live) and reads
 * the published fields.
 *
 * How it keeps time: every grid step (a 16th) is processed half a step before its grid time (the lookahead), since
 * micro-timing can pull a trig up to half a step early. Processing a step evaluates every track's trig on it (mutes,
 * conditions, probability), and queues its events with absolute frame times: the swing and micro-timing offset, the
 * ratchet hits or arp notes, each note's note-off at its length, and the step's p-locks just before its notes. Each
 * block then hands out the queued events that fall inside it, in time order, with their frame offsets.
 *
 * Polymeter: each track plays step (pattern step % its length) and counts its loops (pattern step / its length): the
 * A:B and FIRST conditions read that count. A track's SPEED (0.3.8) makes its step 24 / speed ticks of 1/24 16th:
 * its place is ptrack_at's on the pattern's tick, a faster track's steps queued inside the 16th, a slower one's
 * as early as their micro-timing may need (seq.c speed_fire). A track's RESET (0.3.2, pattern.h ptrack_step) starts it over at its step
 * 1 every RESET pattern steps from the pattern's start, whatever its length; each start is a new loop. The pattern
 * step counts from the pattern's start (PLAY, a queued pattern taking over), so a RESET counts from there. The
 * pattern ends every pattern_master_len steps (the longest track): a
 * queued pattern takes over there. Probability uses a xorshift generator seeded from the project at every start, so
 * a run is repeatable. MIDI clock: with the project's clock on EXT, steps advance on the clock in (24 ppqn: 6 a
 * step), the tempo measured from it; on INT the seq sends clock out (EV_CLOCK, 6 a step) when the project says so.
 * P-locks: a trig's locks apply from its time until the lane's next trig (seq_value gives the live value).
 * Count-in (INT clock): a start with tp.req_pre steps puts step 0 that far ahead, the count-in's clicks queued on its
 * beats; counting is published until step 0 sounds. The click: EV_CLICK on every beat of the pattern's time
 * signature from the pattern's start (pid 1 on a bar's first beat), while the project's CLICK says so (CK_ALWAYS, or CK_REC with rec set); never a note.
 * Mutes and solos (docs/DESIGN.md § Mutes): six words (SM_*), the tracks' mutes and solos (12 bits) and each kit
 * slot's sounds' (11 bits; a SIZE 22 kit's section B is the other slot's word, its solos both words together).
 * The main loop writes what it wants (want) and, per bit, whether that bit's change waits for the next bar (at_bar:
 * pattern step % the pattern's bar == 0) or the pattern's start (at_pat: pattern step % the master length == 0, where a queued
 * pattern takes over); the render lands a change (on, what process_step judges with) on that step, before its trigs
 * are judged, so it is heard from the boundary's frame. A bit in neither waits for nothing; while stopped every
 * change lands at once. shown is what plays, published as each step sounds (its EV_STEP). A muted or un-soloed lane
 * fires nothing (its ringing notes ring out); live notes (the keys, MIDI in) still play it.
 * MUTES PATTERN (0.3.9, project_t.mutes): the tracks' mutes and the kit slots' sounds' mutes (SM_PAT: not the solos)
 * are the playing pattern's own (pattern_t.mute / kmute). The main loop keeps want and the pattern's words alike; when
 * another pattern takes over, the render loads on from that pattern on its first step, before its trigs are judged
 * (a change still waiting: on top, with the value it asked for), keeps what the pattern left ended with (mleft) and
 * counts mtake. want is the main loop's alone, so until it has answered (mseen == mtake: core.c mutes_sync, which
 * makes want and the new pattern's words what plays) the render judges those words by on and lands nothing on them. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "transport.h"
#include "pattern.h"
#include "project.h"

#define SEQ_OFF_SLIDE 1u              /* (0.5.6) a note-off's pid: a SLIDE step's, held until the lane's next trig */
#define SEQ_QUEUE 320u                /* events waiting (a step's ratchets, arps, note-offs, locks, clocks) */
#define SEQ_ACT 16u                   /* locks live at once per lane */
#define SEQ_ACT_VMIN (-256)           /* a live lock keeps 9 bits of value (seq_t.act; a pattern's lock 13): every
                                       * registered range is inside (unit suite params), a value beyond saturates */
#define SEQ_ACT_VMAX 255
#define SEQ_LIVE 32u                  /* live notes from the main loop, per block at most */
#define SEQ_LIVE_ARP 0x80u            /* a live entry for the track's arp (a key held / let go), not a note. An
                                       * entry: bit 31 on, 28..30 the note's place in its chord (0.4.2: low to
                                       * high; a single note's 1: a played key's, which STRUM's join gathers,
                                       * seq.c strum_join), 22..27 the lane, 15..21 the note, 8..14 the velocity,
                                       * 4..6 the chord's notes - 1, 0..3 the track */
#define SEQ_LIVE_HELD 0x4C56          /* a queued note-on's value: a live chord's note waiting its place in a strum
                                       * (its key's note-off lands after it: seq.c live_off_at) */
#define SEQ_STRUM_HOLD 1323.0f        /* frames (30 ms) a strummed note sounds at least, when its step's length or
                                       * its key's release would end it sooner (a shorter step: that length) */
#define SEQ_STRUM_JOIN 1323u          /* frames (30 ms): single notes (keys, MIDI in) that arrive this close to the
                                       * last one on a track with STRUM TIME are strummed as one chord (seq.c
                                       * strum_join; until 0.4.1 STRINGS' own) */
#define SEQ_ARP_NOTES 8u              /* notes a live arp holds (keys, or their chords) */
#define SEQ_AREC 16u                  /* arp notes played while recording, waiting for the main loop */
enum { ARF_START = 1, ARF_CHG = 2 };  /* an arp note: the first of a run; the held notes changed before it */

enum { SM_MUTE, SM_SOLO, SM_KMUTE, SM_KSOLO = SM_KMUTE + GROOVE_KIT_SLOTS, SM_N = SM_KSOLO + GROOVE_KIT_SLOTS };
/* the words a pattern has of its own (MUTES PATTERN): the tracks' mutes, each kit slot's sounds' mutes. SM_PAT_N of
 * them; k's SM_* word, a pattern's word k */
#define SM_PAT_N (1u + GROOVE_KIT_SLOTS)
#define SM_PAT(w) ((w) == SM_MUTE || ((w) >= SM_KMUTE && (w) < SM_KSOLO))
#define SM_PAT_W(k) ((k) ? SM_KMUTE + (k) - 1u : (uint32_t)SM_MUTE)
static inline uint16_t pattern_mutes(const pattern_t *p, uint32_t k) { return k ? p->kmute[(k - 1u) % GROOVE_KIT_SLOTS] : p->mute; }

enum { EV_NOTE_ON, EV_NOTE_OFF, EV_LOCK, EV_LOCK_CLEAR, EV_STEP, EV_CLOCK, EV_START, EV_STOP, EV_CONTINUE, EV_CLICK };

typedef struct {
    int32_t at;                       /* frames from the block start (the out list: 0..n-1) */
    uint8_t type, track, lane, note;  /* note: a melodic note, or the sound (0..21: its place in the KIT) on a kit lane */
    uint8_t vel, pid;                 /* note on: pid = 1 accented; note off: SEQ_OFF_SLIDE a SLIDE step's (its next
                                       * trig takes it over: seq.c slide_into), else 0; lock: the param id */
    int16_t value;                    /* lock: the value; step: its ring slot */
} seq_ev_t;

/* a track's live arp (docs/DESIGN.md § Live chords and arp): the notes held, as played (ref 0: kept by LATCH after
 * their keys went), and its clock: on the global step grid while playing, its own frames at the tempo while stopped */
typedef struct {
    uint8_t note[SEQ_ARP_NOTES], ref[SEQ_ARP_NOTES], vel[SEQ_ARP_NOTES];
    uint8_t n, held;                  /* notes in the list; keys holding them (the refs' sum) */
    uint8_t cyc, last;                /* the next note's place in the order's cycle; the list place last played */
    uint8_t go, grid;                 /* a first note now; the last block ran on the grid (playing) */
    uint8_t chg, rsv;                 /* the notes changed since the last one played */
    float pos;                        /* on the grid: the next note's place (global steps, before the swing) */
    float fr;                         /* frames from the block's start to the next note */
} seq_arp_t;

typedef struct {                      /* an arp note heard while recording: the main loop writes it into the steps */
    int32_t tick;                     /* where in the pattern (1/24 steps from its step 0; negative: a count-in) */
    uint8_t track, note, vel, flags;  /* ARF_* */
} seq_arec_t;

typedef struct {
    transport_t tp;                   /* the tempo and play / stop requests; tp.step: the global step sounding */
    const project_t *prj;
    const pattern_t *slot[2];
    /* render-owned */
    uint8_t cur;                      /* the slot playing */
    uint8_t ext_run;                  /* EXT clock: started by the clock in */
    uint8_t queue_done;
    uint8_t edge;                     /* a slower track's steps past the coming end of the pattern: 1 out already
                                       * (no pattern takes over at that end), 2 held back for a queued pattern */
    float next;                       /* frames from the block start to the next grid step to process */
    float ext_spp;                    /* EXT: frames a step, from the clock in */
    uint32_t gnext, pnext;            /* the next step to process: global index, pattern step */
    uint32_t done[GROOVE_TRACKS];     /* each track's steps are processed up to this pattern tick (a SPEED's look-
                                       * ahead: seq.c speed_fire) */
    uint32_t ext_limit;               /* EXT: steps below this may be processed */
    uint32_t ext_k;                   /* EXT: the last step boundary the clock gave */
    float ext_bfr;                    /* EXT: frames from the block start to it (<= 0 once past) */
    int32_t ext_ofs;                  /* EXT: CLK OFS (0.2.14, core.h), frames: every step that far after (+) or
                                       * before (-) where the clock in puts it; the core sets it a block (INT: 0) */
    uint32_t rng;
    uint32_t frames;                  /* frames since the start of time (block starts) */
    uint32_t clk_count, clk_last;
    float clk_iv;                     /* frames between clocks in, smoothed */
    uint32_t step_frame;              /* when the step sounding began (frames) */
    uint8_t pre[GROOVE_LANES];        /* PRE: the last judged condition's result, per lane */
    uint8_t had_locks[GROOVE_LANES];
    uint16_t slide_on;                /* (0.5.6) the melodic lanes with a SLIDE step's note-off queued (slide_into) */
    uint8_t nact[GROOVE_LANES];
    uint16_t act[GROOVE_LANES][SEQ_ACT];   /* the live locks: param id << 9 | value (9 bits, signed) */
    seq_ev_t q[SEQ_QUEUE];
    uint16_t nq;
    uint16_t nout;                    /* the events at q's head the last block handed out in place (seq_block_view):
                                       * dropped before the queue is next used */
    uint8_t live_r, sring_w;
    struct { uint32_t pstep, gstep; uint8_t slot, rsv; uint16_t m[SM_N]; } sring[8];
    uint16_t on[SM_N];                /* the mutes and solos the steps are judged with */
    uint16_t mleft[SM_PAT_N];         /* MUTES PATTERN: the mutes the pattern left ended with (set with mtake) */
    volatile uint8_t mtake;           /* .. patterns that took over with their own mutes (wraps): the main loop's
                                       * want is the pattern before's until mseen says it has followed */
    uint8_t lst_down;                 /* STRUM, the live chord being drained: its way, and its dice */
    uint16_t salt;                    /* STRUM ALT: a bit a track, the next chord's way (1: high note first) */
    uint32_t lst_seed;
    struct {                          /* STRUM's join (0.4.3, seq.c strum_join): the single notes gathered as one
                                       * chord, as they arrived. n 0: none */
        uint32_t at;                  /* the first one's frame (seq_t.frames) */
        uint32_t seed;                /* the chord's dice (RANDOM, HUMAN) */
        uint16_t arr[GROOVE_CHORD];   /* each one's arrival, frames after the first */
        uint8_t note[GROOVE_CHORD], vel[GROOVE_CHORD];
        uint8_t n, lane, down, rsv;
    } sj;
    seq_arp_t arp[GROOVE_TRACKS];     /* the live arps (render-owned; the screen and live record read them) */
    uint32_t arng;                    /* the live arps' RANDOM (not the dice: a run still repeats) */
    /* LOCK (0.5.3, docs/DESIGN.md § Sequencer): per track, its copy of the dice (restarted from its seed at each of
     * its loop starts, stepped with every draw: lk_on), the loop it is in (lk_loop, ~0 none yet: a new one is a loop
     * start), the
     * live arp's locked dice; lk_cap (published): the dice's state at the start of the loop playing, what LOCK
     * turned on keeps (core_set_lock) */
    uint32_t lk_rng[GROOVE_TRACKS], lk_loop[GROOVE_TRACKS], lk_arp[GROOVE_TRACKS];
    volatile uint32_t lk_cap[GROOVE_TRACKS];
    uint16_t lk_on;                   /* the tracks whose copy runs (locked at their loop's start) */
    uint16_t lk_arst;                 /* the tracks whose live arp's locked dice restart at its next note */
    uint8_t last_pass;                /* LAST (0.5.3): this pass ends in another pattern (latched at its start) */
    volatile uint8_t last_arm;        /* (the main loop writes) the pass that starts next ends in another pattern:
                                       * the chain's next entry after the one armed is another pattern (core_poll) */
    /* FOLLOW (0.5.5, docs/DESIGN.md § Chord follow and the conductor; seq/follow.h): each track's chord as it led
     * last (the notes of the last step it played, after its own follow; pc 0: none since PLAY), the 16th being
     * judged's pattern step (the conductor's place), the tracks in a loop of follows, whether any track follows */
    uint16_t lead_pc[GROOVE_TRACKS];
    uint8_t lead_root[GROOVE_TRACKS];
    uint16_t fol_cyc;
    uint8_t fol_on, rsv_f;
    uint32_t fol_ps;
    uint8_t tearly;                   /* SWING TYPE: the trig being fired may be early (an offset under 0): fire
                                       * keeps it at tmin or later (half its step before its grid time) */
    float tmin;
    seq_arec_t arec[SEQ_AREC];
    volatile uint8_t arec_w;          /* render writes */
    uint8_t arec_r;                   /* the main loop reads */
    /* published (render writes, the main loop reads) */
    volatile uint32_t now_pstep;      /* the pattern step sounding */
    volatile uint32_t now_frames;     /* frames since it began */
    volatile uint8_t now_slot;
    volatile uint8_t ends;            /* times the pattern playing reached its end (0.2.21: the chain counts a
                                       * pattern that follows itself by it; wraps) */
    volatile uint32_t drops;          /* events refused for a full queue (should stay 0) */
    volatile uint32_t notes_on;       /* note-ons handed out (tests) */
    volatile float ext_bpm;           /* EXT: the tempo of the clock in, 0 not known */
    volatile uint8_t counting;        /* a count-in runs: step 0 sounds at frame cnt_at */
    volatile uint32_t cnt_at;
    volatile uint16_t shown[SM_N];    /* the mutes and solos sounding */
    /* requests (the main loop writes, single writer each) */
    volatile uint8_t queue_gen, queue_on;   /* queue_on and a new gen: the other slot takes over at the end */
    volatile uint8_t fill;                  /* the fill condition */
    volatile uint16_t want[SM_N];           /* the mutes and solos: a bit per track, per kit slot's sound */
    volatile uint16_t at_bar[SM_N], at_pat[SM_N];   /* a bit's change waits for the next bar, the pattern's start */
    volatile uint8_t mseen;                 /* MUTES PATTERN: the mtake want has followed */
    volatile uint8_t rec;                   /* REC is armed (CK_REC's click) */
    volatile uint8_t live_w;
    volatile uint32_t live[SEQ_LIVE];
} seq_t;

void seq_init(seq_t *s, const project_t *prj, const pattern_t *a, const pattern_t *b);
/* render: one block of n frames: its events, sorted, left in place at the queue's head (no second list: 3.8 KB).
 * *out points at them: read only, and only until the next seq_block_view, seq_block, seq_note_now or seq_midi_rt
 * call (each drops them first) */
uint32_t seq_block_view(seq_t *s, uint32_t n, const seq_ev_t **out);
/* .. the same block, its events copied into out (at most max; SEQ_QUEUE is always enough): the tests' and tools' */
uint32_t seq_block(seq_t *s, uint32_t n, seq_ev_t *out, uint32_t max);
/* render: a MIDI real-time byte (F8 FA FB FC) in, frame: where in the coming block (0 if not known) */
void seq_midi_rt(seq_t *s, uint32_t byte, uint32_t frame);
/* render: a note now (MIDI in), on the coming block's first frame; vel 0 = note off. With the track's STRUM TIME
 * notes within 30 ms of each other are strummed as one chord (strum_join): the first at once */
void seq_note_now(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel);
/* a parameter's live value: the lane's active lock, else the base */
int32_t seq_value(const seq_t *s, uint32_t track, uint32_t lane, uint32_t pid);
float seq_spp(const seq_t *s);        /* frames a step now */

/* main loop */
void seq_live(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel);   /* vel 0: off */
/* .. note k (0: the lowest) of a live chord of n notes, its entries sent in a row from k = 0: the track's STRUM gives
 * each its start and level (docs/DESIGN.md § Strum). A note-off needs no place: seq_live. n 1: a played key's single
 * note, which the track's STRUM joins with others within 30 ms (seq_live's, an audition's, never) */
void seq_live_chord(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel, uint32_t k, uint32_t n);
void seq_live_arp(seq_t *s, uint32_t track, uint32_t note, uint32_t vel);   /* a note into the arp; vel 0: let go */
int seq_take_arec(seq_t *s, seq_arec_t *e);   /* an arp note heard while recording: 1 */
void seq_req_queue(seq_t *s);         /* the spare slot takes over at the end of the pattern */
void seq_req_unqueue(seq_t *s);
int seq_queued(const seq_t *s);       /* a takeover is pending */
uint32_t seq_track_step(const seq_t *s, uint32_t track);   /* the track's step sounding (its LEN, RESET, SPEED) */
uint32_t seq_now_tick(const seq_t *s);   /* the pattern tick sounding (1/24 of a 16th: now_pstep and the frames in) */
uint32_t seq_bar(const seq_t *s);     /* render: the playing pattern's bar, in 16ths (pattern_bar) */
