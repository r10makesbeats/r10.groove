/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The editor's protocol (0.5.0, docs/REMOTE.md § The editor): a DAW-style editor in a browser keeps a copy of the
 * machine (the real C model in WebAssembly, tools/edit_wasm.c) and edits the pattern the FM-1 is on. r10.groove's
 * SysEx (core/remote.h) command 08, every byte 7-bit:
 *
 *   in   08 00                       HELLO: answered with the fingerprint (below); begins the editor's lease
 *        08 01                       KEEP: the lease again (every 08 frame renews it; off ED_LEASE_MS after the last,
 *                                    and at a new USB connection)
 *        08 02 r [off3 len3]         PULL region r (ED_R_*) or a range of it: HEAD and PAT are sent again as DATA
 *                                    chunks by the change scan, then SYNC; BANK as DATA pieces, then BANKEND
 *        08 03 seq fl gen pat r off3 packed   POKE: bytes into HEAD or PAT. HEAD: checked as a load checks a
 *                                    project and held into range as it holds one (project_valid, project_clamp); PAT:
 *                                    whole fields, each held into range (ed_unit). A byte this cannot write (a verb's,
 *                                    the machine's) may come along unchanged, never changed
 *        08 04 seq fl gen pat n {lane|clr step pid v14}*n   LOCKS: the pattern's p-locks set or cleared, all or none
 *                                    (the pool kept sorted, its steps' SF_LOCKS kept: pattern_lock_set)
 *        08 05 seq fl gen pat verb args   VERB: the calls an edit must stay (ED_V_*: an engine, an insert type, ...)
 *        08 06                       CHECK: answered with each region's hash
 *   out  08 00 fp                    the fingerprint (ED_FP_CMP bytes compared, then flags and the version text)
 *        08 06 gen pat h5 h5 h5 used3  CHECK's answer (ed_hash of HEAD, PAT, the bank's used bytes)
 *        08 0F seq code gen pat      ACK of a POKE, LOCKS or VERB (ED_A_*); the same seq again: the same ACK, nothing
 *                                    done twice
 *        08 10 gen pat r off3 packed DATA: a chunk of HEAD or PAT (ED_CHUNK bytes) the scan found changed, or a piece
 *                                    of the bank (ED_PIECE)
 *        08 11 gen pat               SYNC: a whole sweep found nothing more to send after a pull or a change
 *        08 12 gen pat used3 h5      BANKEND: a bank stream's end (its hash taken as it ends: a commit meanwhile
 *                                    shows as a mismatch, and the computer asks again)
 *
 * gen is the machine's generation (7 bits): one up whenever the regions change what they mean (another pattern
 * plays or its sounds took over, a project was loaded). An edit carries the gen and pattern it was made against and
 * is refused (ED_A_STALE) when either moved. fl bit 0: the first frame of a gesture (core_undo_mark first).
 *
 * Regions: HEAD project_t's bytes before the bank (the playing pattern's sound set, the tracks, the bank's lengths,
 * the chain), PAT the playing pattern as it is in RAM (pattern_t), BANK the packed patterns. The change scan hashes
 * HEAD and PAT a chunk at a time between audio blocks and sends a chunk whose hash moved since it was last sent: the
 * panel's edits, MIDI's, a recording's, a verb's all reach the computer without a hook in each setter.
 *
 * Pure C (the platform comes in as ed_io_t): the unit tests and the browser's copy (tools/edit_wasm.c) run it. Main
 * loop only. */
#pragma once
#include <stdint.h>
#include "core.h"
#include "../ctl/nav.h"

enum { RG_EDIT = 0x08 };
enum { ED_HELLO, ED_KEEP, ED_PULL, ED_POKE, ED_LOCKS, ED_VERB, ED_CHECK, ED_ACK = 0x0F, ED_DATA = 0x10, ED_SYNC,
       ED_BANKEND };
enum { ED_R_HEAD, ED_R_PAT, ED_R_BANK, ED_R_N };
/* ACK codes */
enum { ED_A_OK, ED_A_CLAMPED,         /* done, a value held into its range (the scan sends what was written) */
       ED_A_STALE,                    /* another pattern or generation than the frame's: nothing done */
       ED_A_BAD,                      /* not a frame of this protocol, or outside the region */
       ED_A_DENIED,                   /* a field the frame may not change (a verb's), or a value no field takes */
       ED_A_LOCKS_FULL, ED_A_MEMORY_FULL, ED_A_KIT_FULL,
       ED_A_BUSY,                     /* a bench, a dump or a restore runs */
       ED_A_NOTHING,                  /* (UNDO) nothing to undo */
       ED_A_UNKNOWN };                /* a verb this firmware does not know */
/* the verbs (args 7-bit bytes) */
enum { ED_V_ENGINE = 1,               /* t e: core_set_engine as the ENGINE list's confirm */
       ED_V_INSERT,                   /* t slot type: an insert's TYPE (t 12: the master's) */
       ED_V_KITSIZE,                  /* t n: a KIT's SIZE 11 / 22 */
       ED_V_MODEL,                    /* t sound model: a kit sound's MODEL (its 8 values the model's, its mix kept) */
       ED_V_ROUTE,                    /* t r: OUT (the notes sounding end first) */
       ED_V_SIG,                      /* beats unit: the time signature (whole bars of LEN and RESET follow it) */
       ED_V_BPM,                      /* lo hi: the tempo (the transport follows) */
       ED_V_MUTE,                     /* word bit: a mute or solo tapped (SM_*; MUTE AT as the panel's) */
       ED_V_MUTES,                    /* mode: MUTES PROJECT / PATTERN */
       ED_V_PICK,                     /* pat: the pattern (queued while playing), as PRESETS */
       ED_V_CHAIN,                    /* on n pat*n: the pattern chain */
       ED_V_UNDO,                     /* UNDO */
       ED_V_PLAY,                     /* 0 stop, 1 play (as it is: nothing) */
       ED_V_SELECT,                   /* t sound: the track (and a KIT's sound) on the FM-1's screen */
       ED_V_PUNCH,                    /* id on: a punch-in engaged (1) / let go (0) as a held key, REC records it; id
                                       * ED_PUNCH_ARM: the editor's punch-in pads on show (the capture's pre-roll) */
       ED_V_COUNT };
#define ED_PUNCH_ARM 127u
#define ED_PROTO 1u
#define ED_FRAME_MAX 640u             /* a frame in, F0 .. F7 (fm1-base's OTA_FRAME_MAX between them) */
#define ED_CHUNK 128u                 /* the change scan's chunk */
#define ED_PIECE 196u                 /* a bank piece (a dump's) */
#define ED_LEASE_MS 5000u
#define ED_SWEEP_MS 20u               /* a sweep of the scan starts this long after the last one did, at most */
#define ED_SCAN_CHUNKS 8u             /* chunks hashed a main-loop pass */
#define ED_LOCKS_MAX 96u              /* LOCKS entries a frame */
#define ED_HEAD_BYTES 3996u           /* PROJFILE_HEAD_BYTES (edit.c checks) */
#define ED_PAT_BYTES 23996u           /* sizeof (pattern_t) (edit.c checks) */
#define ED_NCHUNK ((ED_HEAD_BYTES + ED_CHUNK - 1u) / ED_CHUNK + (ED_PAT_BYTES + ED_CHUNK - 1u) / ED_CHUNK)
#define ED_HEAD_CHUNKS ((ED_HEAD_BYTES + ED_CHUNK - 1u) / ED_CHUNK)
#define ED_OUT_MAX (13u + (ED_PIECE + 6u) / 7u * 8u)   /* the longest frame out (a bank piece), F0 .. F7 */
#define ED_POKE_MAX ((ED_FRAME_MAX - 14u) * 7u / 8u + 7u)   /* a POKE's bytes at most (unpacked) */
/* the fingerprint: proto, PROJECT_VERSION, PATTERN_VERSION, then u35 each: sizeof (project_t), sizeof (pattern_t),
 * the head's bytes, SSET_HEAD, SSET_DEFAULT_CHECK, the parameter registry's hash, the layout's hash (ED_FP_CMP bytes,
 * what must match); then flags (bit 0: a dev build) and the firmware's version text (ED_FP_TEXT at most) */
#define ED_FP_CMP (3u + 7u * 5u)
#define ED_FP_TEXT 16u
#define ED_FP_BYTES (ED_FP_CMP + 1u + ED_FP_TEXT)

/* what the platform lends: the room in the SysEx ring for a frame of n bytes, and the send */
typedef struct {
    int (*room)(uint32_t n);
    void (*send)(const uint8_t *frame, uint32_t n);
    uint32_t (*ms)(void);
    uint32_t (*session)(void);
    int (*busy)(void);                /* a bench, a dump or a restore runs: edits refused (NULL: never) */
} ed_io_t;

typedef struct {
    core_t *c;
    nav_t *n;
    ed_io_t io;
    const char *fw;                   /* the version text (NULL: none) */
    uint32_t until, session;          /* the lease: its end (0: off), the USB connection it is for */
    uint32_t sweep_at;                /* when the scan's sweep began */
    uint16_t hash[ED_NCHUNK];         /* each chunk's hash as last sent */
    uint32_t force[(ED_NCHUNK + 31u) / 32u];   /* chunks to send whatever their hash */
    uint16_t cur;                     /* the scan's next chunk */
    uint8_t gen, sent_any;            /* the generation; a chunk went out since the last SYNC */
    uint8_t sync_due;                 /* a SYNC goes out when a sweep sends nothing */
    uint8_t seen_pat, seen_cur, seen_set, loads;   /* what gen follows (ed_epoch); loads: ed_loaded's count */
    uint8_t seen_loads;
    uint8_t ack_due, ack_seq, ack_code;   /* the ACK waiting for room, and the last one (seq 0x80: none yet) */
    uint8_t hello_due, check_due;
    uint16_t bk_off, bk_end;          /* a bank stream: its next byte, its end (0, 0: none) */
    uint8_t bk_on;
    uint8_t pulled;                   /* the computer pulled HEAD or PAT under this lease: the scan runs */
    uint8_t arm;                      /* ED_V_PUNCH's ED_PUNCH_ARM: the pre-roll is the editor's wish too */
    uint32_t punch;                   /* the punch-ins ED_V_PUNCH holds (a bit each): let go when the lease ends */
} ed_t;

void ed_init(ed_t *e, core_t *c, nav_t *n, const ed_io_t *io, const char *fw);
void ed_loaded(ed_t *e);              /* a project was loaded, begun or cleared (the app's, beside nav_loaded) */
int ed_on(const ed_t *e);             /* the lease holds (an editor is connected) */
/* one frame (p: the bytes between F0 and F7, cmd 08): handled now, its answer queued */
void ed_sysex(ed_t *e, const uint8_t *p, uint32_t n);
/* every main-loop pass: the answers, the bank stream and the change scan, into the room the ring has */
void ed_loop(ed_t *e);
uint32_t ed_epoch(ed_t *e);           /* the generation now (it moves when the regions' meaning did) */
/* the telemetry's editor block (core/remote.h RG_TEL_ED_BYTES, version 5): what the FM-1 shows and plays now */
void ed_tel(ed_t *e, uint8_t *out);

/* shared with the browser's copy */
uint32_t ed_fingerprint(uint8_t out[ED_FP_BYTES], const char *fw, int dev);
uint32_t ed_hash(const uint8_t *p, uint32_t n);   /* (n a multiple of 4, p word aligned) */
uint8_t *ed_region(core_t *c, uint32_t r, uint32_t *len);   /* a region's bytes (BANK: its used bytes) */
/* the field of region r (HEAD, PAT) that byte off is in: its first byte and length (1, 2, 4, 6 or 8); 0: past the
 * region */
uint32_t ed_unit(uint32_t r, uint32_t off, uint32_t *start);
/* a POKE's bytes checked against the machine and written (the render held off for PAT, the sounds' hand-over for
 * HEAD): ED_A_OK, ED_A_CLAMPED, or ED_A_DENIED / ED_A_BAD with nothing written */
uint32_t ed_poke(core_t *c, uint32_t r, uint32_t off, uint8_t *b, uint32_t n);   /* (b held into range in place) */
/* LOCKS entries (5 bytes each, as the frame has them) checked and applied: ED_A_OK, ED_A_CLAMPED, ED_A_LOCKS_FULL,
 * ED_A_DENIED (nothing changed) */
uint32_t ed_locks(core_t *c, const uint8_t *b, uint32_t n);
uint32_t ed_verb(core_t *c, nav_t *nv, const uint8_t *b, uint32_t n);   /* b: verb, args */
int ed_verb_any_gen(uint32_t verb);
/* ED_V_PUNCH on the link: punch-in id engaged (on 1) or let go (0) as a held key (REC on and playing: into the lane),
 * id ED_PUNCH_ARM: the editor's pads on show (the capture's pre-roll). ED_A_OK, ED_A_BAD */
uint32_t ed_punch(ed_t *e, uint32_t id, uint32_t on);   /* a verb that needs no generation check (the transport, a pick, ...) */
/* frames the browser sends (F0 .. F7 into out, its length): the protocol in one place */
uint32_t ed_frame(uint8_t *out, uint32_t sub, const uint8_t *body, uint32_t n);
