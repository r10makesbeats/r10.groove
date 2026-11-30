/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The journaled slot store: N slots kept in N + 1 (or more) flash regions of whole 4 KiB sectors, so a save always
 * goes to a free region and never overwrites the copy it replaces. A region holds a 32-byte head (magic, slot,
 * sequence number, length, the data's CRC-32, the head's own CRC-32) and the data after it. A save erases only the
 * sectors its data needs (skipping erased ones), writes the data, reads it back and checks its CRC, and writes the
 * head last: a power cut at any point leaves the slot's previous copy current. A slot's current copy is its valid
 * region (magic, both CRCs) with the highest sequence number; every other region is free.
 *
 * Projects (store/projfile.h) and preset banks (store/preset.h) both live in one (store/flash_map.h). Pure C: the
 * flash comes in through jflash_t (plat_data, plat_data_erase, plat_data_write on the device and in the host
 * simulator; a RAM fake in the unit tests). Main loop only, and only while stopped: an erase silences the audio for
 * 8-17 ms. */
#pragma once
#include <stdint.h>

#define JSTORE_HEAD 32u
#define JSTORE_MAXREG 16u
#define JSTORE_NONE 0xFFu

typedef struct {
    const uint8_t *(*read)(uint32_t off);                       /* read in place; 0 outside the windows */
    int (*erase)(uint32_t off);                                 /* the 4 KiB sector at off; 0 done */
    int (*write)(uint32_t off, const void *src, uint32_t n);    /* program (bits 1 -> 0); 0 done */
} jflash_t;

typedef struct {
    const jflash_t *fl;
    uint32_t magic, base, region, room;   /* room: the most data a region takes (after the head) */
    uint8_t nreg, nslot, next;            /* next: where the next save starts looking (wear spreads round) */
    uint8_t slot[JSTORE_MAXREG];          /* each region's slot, JSTORE_NONE: free / not valid */
    uint32_t seq[JSTORE_MAXREG];
    uint32_t len[JSTORE_MAXREG];
    uint32_t top;                         /* the highest sequence number seen */
    uint32_t saves;                       /* (tests: the saves that reached the flash) */
} jstore_t;

/* room: the bytes of data a region takes at most (region - JSTORE_HEAD, or less: the preset sectors stop at 0xF00) */
void jstore_init(jstore_t *s, const jflash_t *fl, uint32_t magic, uint32_t base, uint32_t region, uint32_t room,
                 uint32_t nreg, uint32_t nslot);
void jstore_scan(jstore_t *s);        /* read every region's head and check both CRCs */
int jstore_size(const jstore_t *s, uint32_t slot);             /* the current copy's bytes, -1 none */
const uint8_t *jstore_data(const jstore_t *s, uint32_t slot);  /* the current copy in place, 0 none */
int jstore_check(const jstore_t *s, uint32_t slot);           /* 1: the current copy's CRC still holds */
/* 0 saved; -1 refused (no such slot, too big); -2 the flash failed (the previous copy stays current) */
int jstore_save(jstore_t *s, uint32_t slot, const void *src, uint32_t len);
int jstore_clear(jstore_t *s, uint32_t slot);   /* every copy of the slot erased (oldest first): 0, -2 flash */
/* a save in pieces (a restore streamed from the computer, docs/REMOTE.md § Backup and restore): begin takes a free
 * region for len bytes and erases what it needs, put writes the next piece (in order), commit reads the data back
 * against crc and writes the head last. Until the commit the slot's previous copy stays current: a restore cut off
 * anywhere (or abandoned: nothing to undo) leaves it as it was. begin: 0, -1 refused (slot, too big, no region), -2
 * flash; put: 0, -1 out of order or past len, -2 flash; commit: 0, -1 not all there or the CRC does not hold (nothing
 * committed), -2 flash */
typedef struct {
    uint32_t slot, len, got, reg;     /* (reg: the region taken) */
    uint8_t on;
} jstore_tx_t;
int jstore_begin(jstore_t *s, jstore_tx_t *tx, uint32_t slot, uint32_t len);
int jstore_put(jstore_t *s, jstore_tx_t *tx, const void *src, uint32_t n);
int jstore_commit(jstore_t *s, jstore_tx_t *tx, uint32_t crc);
const uint8_t *jstore_tx_data(const jstore_t *s, const jstore_tx_t *tx);   /* the bytes written so far, in place */
/* every sector of the store's regions that is not erased, erased (a new flash layout's first start: store/settings.h
 * settings_layout); the store holds nothing after it (scan it again). The sectors erased, -1 an erase failed */
int jstore_wipe(jstore_t *s);
uint32_t jstore_used(const jstore_t *s);         /* a bit per slot that has a copy */
uint32_t jstore_crc32(uint32_t crc, const uint8_t *p, uint32_t n);   /* the usual CRC-32 (start at 0) */
