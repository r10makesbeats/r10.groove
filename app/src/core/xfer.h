/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Backup and restore of a project over r10.groove's SysEx (docs/REMOTE.md § Backup and restore; the frames' id and
 * text answers are core/remote.h's). A project travels as the bytes a save writes (store/projfile.h: project_t up to
 * the bank's used bytes), 7-bit packed: each group of up to 7 bytes goes as a byte of their top bits (bit i: byte i's)
 * and the 7 bytes' low 7 bits. Numbers (offsets, lengths, CRC-32s) go as 5 bytes of 7 bits, lowest first.
 *
 *   in   04 src                  DUMP: src 0..3 a saved slot (read from the flash a piece at a time), 7F the
 *                                project as it is in RAM (the playing pattern packed back first, as a save does; no flash access: also
 *                                while playing)
 *        05 00 slot len5 crc5    RESTORE begin: stopped only; a free region of the slot store taken and erased
 *        05 01 off5 packed       .. the next piece (off: the bytes before it; at most XF_RX_MAX a frame), written
 *                                straight into that region
 *        05 02                   .. commit: the region read back against crc, checked as a project of this firmware,
 *                                and only then its head written: until then the slot's old copy stays current (a
 *                                restore cut off anywhere leaves it as it was)
 *        05 03                   .. abandon (nothing to undo)
 *        07 00 packed            DEFAULTS write (0.4.1): the player's defaults (seq/udefs.h: its record of
 *                                UDEFS_BYTES, then the record's CRC-32, 4 bytes low first; 7-bit packed like a
 *                                piece). Stopped only (the settings' flash write). Answered with a line
 *        07 01                   DEFAULTS read: answered with the frame below
 *        07 02                   DEFAULTS clear: the stock defaults again (stopped only). Answered with a line
 *   out  04 00 src len5 crc5     a dump's head
 *        04 01 off5 packed       a piece (XF_CHUNK bytes at most)
 *        04 02 crc5              its end
 *        07 01 on packed         the defaults in use, as a write sends them (the record, its CRC-32); on 1: the
 *                                player's own are stored, 0: none are, and the record is the stock defaults
 *        10 text, 11 n           every refusal and every restore step's answer: "dump: ...", "restore: ..."
 *
 * Pure C (the slot store comes in as a jstore_t, the platform's flash behind it): the unit tests run a whole restore
 * on a RAM flash, with cuts. Main loop only. */
#pragma once
#include <stdint.h>
#include "../store/jstore.h"

enum { RG_DUMP = 0x04, RG_RESTORE = 0x05, RG_DEFAULTS = 0x07 };
enum { XD_WRITE = 0, XD_READ = 1, XD_CLEAR = 2 };   /* the second byte of 07 */
#define XD_REC_MAX 60u                /* a defaults record's bytes at most (this firmware's: seq/udefs.h UDEFS_BYTES) */
#define XD_FRAME_MAX (5u + 2u + (XD_REC_MAX + 4u + 6u) / 7u * 8u + 1u)
enum { XF_HEAD = 0, XF_DATA = 1, XF_END = 2, XF_ABORT = 3 };   /* the second byte of 04 out / 05 in */
#define XF_CURRENT 0x7Fu              /* DUMP's src: the project in RAM */
#define XF_CHUNK 196u                 /* a dump piece's bytes: 28 groups, 224 packed, a 236-byte frame (79 packets) */
#define XF_RX_MAX 448u                /* a restore piece's bytes at most: 512 packed, a 523-byte frame (< 640) */
#define XF_FRAME_MAX (5u + 1u + 5u + (XF_CHUNK + 6u) / 7u * 8u + 1u)   /* a dump frame, F0 .. F7 */

uint32_t xf_packed_len(uint32_t n);   /* the packed bytes of n */
uint32_t xf_pack7(const uint8_t *in, uint32_t n, uint8_t *out);   /* the bytes written */
/* the unpacked bytes (at most max), -1 when the packing does not hold (a lone top-bits byte, past max) */
int xf_unpack7(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t max);
void xf_put35(uint8_t *o, uint32_t v);
uint32_t xf_get35(const uint8_t *p);

/* the DEFAULTS read's answer, F0 .. F7: rec[0..n) and its CRC-32 packed behind 07 01 on. Its length */
uint32_t xf_defs_frame(uint8_t *out, int on, const uint8_t *rec, uint32_t n);
/* a DEFAULTS write (p: the bytes between F0 and F7, n of them): its record into rec. 0; -1 not a frame of n_rec
 * bytes and a CRC (short, long, the packing does not hold); -2 the CRC does not match */
int xf_defs_take(const uint8_t *p, uint32_t n, uint8_t *rec, uint32_t n_rec);

/* a dump under way: its frames in turn (head, pieces, end) as the SysEx ring has room */
typedef struct {
    const uint8_t *src;               /* the bytes in RAM, or the first of a slot's in the flash (never 0 while busy) */
    const jstore_t *js;               /* a slot's copy: its pieces read through the store (it may lie in two extents) */
    uint32_t len, off, crc;
    uint8_t from, stage;              /* stage: 0 the head next, 1 pieces, 2 the end, 3 done */
} xf_dump_t;
void xf_dump_start(xf_dump_t *d, const uint8_t *src, uint32_t len, uint32_t from);   /* (the CRC taken now) */
/* a saved slot's current copy (the caller checked it: jstore_check). 0 started, -1 nothing there */
int xf_dump_slot(xf_dump_t *d, const jstore_t *js, uint32_t slot);
int xf_dump_busy(const xf_dump_t *d);
uint32_t xf_dump_next(xf_dump_t *d, uint8_t out[XF_FRAME_MAX]);   /* the next frame's bytes, 0: done */

/* a restore under way (the slot store's piecewise save) */
typedef struct {
    jstore_tx_t tx;
    uint32_t crc;
    uint8_t on;
} xf_rx_t;
/* one RESTORE frame (p: the bytes between F0 and F7, as app_sysex has them); playing: the transport runs (refused,
 * and a restore under way abandoned). The answer's text into ans (RG_TEXT_MAX + 1). 1: committed (the slot's new
 * copy is current), 0: otherwise */
int xf_restore(xf_rx_t *r, jstore_t *js, const uint8_t *p, uint32_t n, int playing, char *ans);
void xf_restore_cancel(xf_rx_t *r);   /* (a save, a clear, a load from the panel: the restore is dropped) */
