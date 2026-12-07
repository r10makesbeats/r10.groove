/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* r10.groove's own SysEx (docs/REMOTE.md § The app's frames): F0 7D 52 47 ("RG") cmd ... F7, every byte 7-bit, in
 * and out over USB beside fm1-base's own frames. The platform hands the app each frame no reader of its own took
 * (app_sysex, the main loop); app.c answers through plat_sysex_send, checking plat_sysex_room first so a periodic
 * frame never waits. Pure C: the frames' bytes, the telemetry lease, and the small text formatter the bench's rows
 * and the telemetry need (no libc string calls in firmware paths).
 *
 *   in   01 hz        telemetry at hz frames a second (1..30), 00 off: a lease, off RG_LEASE_MS after the last
 *        03 [f [m0 m1 m2 [pat]]]  the bench (dev/bench.h; a dev build's only, 0.4.3): only while stopped, else
 *                     the one line "bench: stop first" ("bench: not in this build" in a release); f bit 0: the engines timed on the second core too (opt-in); m (0.2.9): the kinds to
 *                     run, 7 bits a byte, lowest first (bench.h BENCH_ONLY_*; absent or 0: all); pat (0.2.10): the
 *                     pattern to pick first, 1..64 (A1 .. D16), as the panel picks one while stopped (0, absent: as
 *                     it is)
 *        04 src, 05 ..  DUMP and RESTORE of a project (core/xfer.h, 0.1.6)
 *        07 ..        DEFAULTS (0.4.1): the player's defaults written, read and cleared (core/xfer.h)
 *        08 ..        the editor (0.5.0): a browser's copy of the machine kept and its edits made (core/edit.h)
 *        06 slot      LOAD (0.2.9): the saved slot (0..3) into the machine, as the panel's LOAD does; only while
 *                     stopped; answered with one line ("load: done slot N", "load: stop first", ..)
 *   out  01 body      a telemetry frame (RG_TEL_BYTES, below)
 *        04 ..        a dump's head, pieces and end (core/xfer.h)
 *        07 01 ..     the defaults in use (core/xfer.h)
 *        10 ascii     a text line (the bench's rows, its refusals, the dump's and restore's answers)
 *        11 n         the end of an answer: n lines were sent (7 bits) */
#pragma once
#include <stdint.h>

#define RG_ID0 0x7Du                  /* (non-commercial) */
#define RG_ID1 0x52u                  /* "R" */
#define RG_ID2 0x47u                  /* "G" */
enum { RG_TELEMETRY = 0x01, RG_BENCH = 0x03, RG_LOAD = 0x06, RG_TEXT = 0x10, RG_END = 0x11 };
#define RG_LEASE_MS 5000u             /* telemetry stops this long after the last request (a page that went away) */
#define RG_HZ_MAX 30u
#define RG_TEXT_MAX 60u               /* a text line's characters at most */
#define RG_FRAME_MAX (6u + RG_TEXT_MAX + 1u)

/* the telemetry body, version 5 (0.5.0: version 4's, then the editor's block below), version 4 (0.2.7, docs/REMOTE.md § Telemetry): version 2's 55 bytes (12 tracks; version 1 had
 * 8: 43), then the stage profile of the last quarter-second window (core/core.h CP_*): its number, blocks, underruns,
 * the stage count, each stage's average and worst block in per mille of a block (14 bits each) (version 3 ends here);
 * then the track count and each track's voices: their average and worst block (per mille, 14 bits each), the voices
 * sounding on average x 10 (14 bits) and at most (7 bits) */
#define RG_TEL_VERSION 5u
#define RG_TEL_TRACKS 12u             /* (GROOVE_TRACKS: app.c checks) */
#define RG_TEL_STAGES 19u             /* (CP_N: app.c checks) */
#define RG_TEL_V2_BYTES (8u + 3u * RG_TEL_TRACKS + 11u)
#define RG_TEL_V3_BYTES (RG_TEL_V2_BYTES + 6u + 4u * RG_TEL_STAGES)
#define RG_TEL_V4_BYTES (RG_TEL_V3_BYTES + 1u + 7u * RG_TEL_TRACKS)
/* version 5 (0.5.0): the editor's block (core/edit.h ed_tel): its length, then what the FM-1 shows and plays (the
 * track and sound on show, the page and bank, the pattern playing, queued and picked, the editor's generation, flags,
 * the step page, the chain's place, the pattern's 16th, each track's step sounding, the mutes and solos as they play
 * and those waiting): a browser follows the device by it */
#define RG_TEL_ED_BYTES 50u
#define RG_TEL_BYTES (RG_TEL_V4_BYTES + RG_TEL_ED_BYTES)
#define RG_TEL_FRAME (5u + RG_TEL_BYTES + 1u)   /* F0 7D 52 47 01 body F7 */
/* the flags byte (LOWLAT: CPU MODE LOW LAT, clear: POWER; DEV, 0.4.3: the bench is built in, a dev build: a release
 * answers 03 with "bench: not in this build") */
enum { RG_F_PLAYING = 1u, RG_F_BENCH = 2u, RG_F_MIRROR = 4u, RG_F_LOWLAT = 8u, RG_F_DEV = 16u };
typedef struct {
    uint32_t cpu[2];                  /* measured %: core 1 (plat_cpu_pct), core 2's job of a block */
    uint32_t est[2];                  /* the estimate per core, % (raw: before the correction) */
    uint32_t xruns, sheds;
    uint32_t cores;                   /* 1 or 2 */
    uint8_t voices[RG_TEL_TRACKS], engine[RG_TEL_TRACKS];   /* per track: voices sounding, engine id */
    float peak[RG_TEL_TRACKS];        /* each track's peak since the last frame (linear, 1 full scale) */
    float out, send[2];               /* the master's after the limiter, the send buses' inputs */
    float ratio[2];                   /* the governor's correction per core (core/govern.h) */
    uint32_t flags;                   /* RG_F_* */
    uint32_t bench_done, bench_total; /* the bench's items (0 / 0: none) */
    uint32_t pwin, pblocks, pxruns;   /* the profile's window: its number, blocks, underruns in it */
    uint16_t pavg[RG_TEL_STAGES], pmax[RG_TEL_STAGES];   /* per stage, per mille of a block: average, worst block */
    uint16_t tavg[RG_TEL_TRACKS], tmax[RG_TEL_TRACKS];   /* per track, its voices: the same */
    uint16_t tv10[RG_TEL_TRACKS];     /* .. its voices sounding on average, x 10 */
    uint8_t tvmax[RG_TEL_TRACKS];     /* .. and at most */
    uint8_t ed[RG_TEL_ED_BYTES];      /* version 5: the editor's block, 7-bit bytes as they go */
} rg_tel_t;

/* the telemetry lease (main loop) */
typedef struct {
    uint32_t hz, until, next;         /* the rate (0 off), when the lease ends, the next frame's time (ms) */
    uint32_t session;                 /* plat_usb_session at the request: a new connection drops it */
    uint32_t sent;                    /* frames sent (the app counts them: tests) */
} rg_lease_t;

/* a frame's bytes between F0 and F7: the command (RG_*) or -1 (not ours, or too short); *arg its first byte (0) */
int rg_parse(const uint8_t *p, uint32_t n, uint32_t *arg);
/* a bench request's mask of kinds (its bytes after the flags: 7 bits each, lowest first, three at most); 0: none sent */
uint32_t rg_bench_only(const uint8_t *p, uint32_t n);
uint32_t rg_bench_pattern(const uint8_t *p, uint32_t n);   /* .. its pattern byte, 1..64 (0: none sent) */
void rg_lease(rg_lease_t *l, uint32_t hz, uint32_t now, uint32_t session);
int rg_due(rg_lease_t *l, uint32_t now, uint32_t session);   /* 1: send a frame now (the next one scheduled) */

uint32_t rg_tel_frame(uint8_t out[RG_TEL_FRAME], const rg_tel_t *t);   /* the whole F0 .. F7 frame: its length */
uint32_t rg_text_frame(uint8_t out[RG_FRAME_MAX], const char *text);   /* F0 7D 52 47 10 text F7 */
uint32_t rg_end_frame(uint8_t out[8], uint32_t lines);                  /* F0 7D 52 47 11 n F7 */
uint32_t rg_db(float peak);           /* dB below full scale, 0..126; 127 silent (under -126 dB) */
uint32_t rg_u7(uint32_t v);           /* v held to 0..127 */

/* text: appends at t[*k] (kept below max - 1, 0-terminated) */
void rg_cat(char *t, uint32_t *k, uint32_t max, const char *s);
void rg_cat_int(char *t, uint32_t *k, uint32_t max, int32_t v);
void rg_cat_dec1(char *t, uint32_t *k, uint32_t max, float v);   /* one decimal, rounded: "33.1", "-0.4", "0.0" */
