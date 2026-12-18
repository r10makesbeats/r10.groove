/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Storage: the journaled slot store on a RAM flash (NOR rules: an erase sets a sector to 0xFF, a write only clears
 * bits), with power cuts at each step of a save; a region's two extents (0.3.5: a project past 28,640 B goes on in
 * its region's tail, around each tail sector's erased bytes), with the power cut at every erase and every page; what
 * 0.3.4 saved, as it saved it; the project format: a busy project round-trips byte for byte and
 * plays back the same; a corrupt, truncated, another version's or out-of-range blob is refused; project_t's layout
 * at PROJECT_VERSION is pinned (a field added without a version bump fails here, or in the build) */
#include <stddef.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/jstore.h"
#include "store/projfile.h"
#include "store/flash_map.h"
#include "store/settings.h"
#include "store/preset.h"
#include "engines/engine.h"
#include "engines/kit.h"
#include "core/xfer.h"
#include "core/remote.h"
#include "voice/chain.h"
#include "v13_region.h"
#include "v17_project.h"
#include "v18_project.h"
#include "seq/live.h"

#define FL_BASE FMAP_PRJ_BASE
#define FL_END FMAP_KIT_END
static uint8_t FL[FL_END - FL_BASE];
static uint32_t fl_erases, fl_writes;
static int fl_fail_at = -1;           /* the write (counting from 0) that fails, as at a power cut; -1 none */
/* the power cut by flash operation (test_tail_cuts): an erase is one, a write one for each 256-byte page it touches
 * (the device programs a page at a time). At operation fl_cut_at the power goes: half of that page reached the
 * flash, or half of that sector was erased (the first or the second half, the rest disturbed), and nothing after it
 * does anything until the "reboot" (fl_power) */
static int fl_cut_at = -1;
static uint32_t fl_ops;
static int fl_dead;

static void fl_power(void) { fl_cut_at = -1, fl_ops = 0, fl_dead = 0; }
static int fl_cut(void)               /* 1: the power goes in this operation */
{
    if (fl_cut_at >= 0 && fl_ops == (uint32_t)fl_cut_at) {
        fl_dead = 1;
        return 1;
    }
    fl_ops++;
    return 0;
}

static const uint8_t *fl_read(uint32_t off) { return off >= FL_BASE && off < FL_END ? &FL[off - FL_BASE] : 0; }
static int fl_erase(uint32_t off)
{
    if ((off & 0xFFFu) || off < FL_BASE || off + 0x1000u > FL_END || fl_dead)
        return -1;
    if (fl_cut()) {
        uint32_t i, h = fl_ops & 1u ? 0x800u : 0u;
        memset(&FL[off - FL_BASE + h], 0xFF, 0x800u);
        for (i = 0; i < 0x800u; i++)
            FL[off - FL_BASE + (h ^ 0x800u) + i] |= 0x5Au;
        return -1;
    }
    memset(&FL[off - FL_BASE], 0xFF, 0x1000u);
    fl_erases++;
    return 0;
}
static int fl_write(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)src;
    uint32_t i;
    if (off < FL_BASE || off + n > FL_END || fl_dead)
        return -1;
    if (fl_fail_at == 0) {             /* the cut: half of it reached the flash */
        for (i = 0; i < n / 2u; i++)
            FL[off - FL_BASE + i] &= p[i];
        fl_fail_at = -1;
        return -1;
    }
    if (fl_fail_at > 0)
        fl_fail_at--;
    while (n) {
        uint32_t m = 256u - (off & 255u);
        int cut = fl_cut();
        if (m > n)
            m = n;
        for (i = 0; i < (cut ? m / 2u : m); i++)
            FL[off - FL_BASE + i] &= p[i];
        if (cut)
            return -1;
        off += m, p += m, n -= m;
    }
    fl_writes++;
    return 0;
}
static const jflash_t FLASH = {fl_read, fl_erase, fl_write};

static jstore_t S;
static project_t P2, B1, B2;
static uint8_t *const blob = (uint8_t *)&B1, *const blob2 = (uint8_t *)&B2;

static void prj_store(void)
{
    jstore_init(&S, &FLASH, FMAP_PRJ_MAGIC, FMAP_PRJ_BASE, FMAP_PRJ_REGION, FMAP_PRJ_REGION - JSTORE_HEAD,
                FMAP_PRJ_REGIONS, FMAP_PRJ_SLOTS);
    jstore_tail(&S, FMAP_TAIL_BASE, FMAP_TAIL_REGION);
    jstore_scan(&S);
}

static void test_jstore(void)
{
    uint8_t a[300], b[5000];
    uint32_t i, k;
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    CHECK(jstore_used(&S) == 0u && jstore_size(&S, 0) < 0 && !jstore_data(&S, 3));
    for (i = 0; i < sizeof a; i++)
        a[i] = (uint8_t)(i * 7u + 1u);
    for (i = 0; i < sizeof b; i++)
        b[i] = (uint8_t)(i * 13u + 5u);
    CHECK(jstore_save(&S, 2, a, sizeof a) == 0);
    CHECK(jstore_size(&S, 2) == (int)sizeof a && !memcmp(jstore_data(&S, 2), a, sizeof a) && jstore_check(&S, 2));
    CHECK(jstore_used(&S) == 1u << 2);
    /* a second save goes to another region: the first copy is untouched until the head of the new one is in */
    CHECK(jstore_save(&S, 2, b, sizeof b) == 0);
    CHECK(jstore_size(&S, 2) == (int)sizeof b && !memcmp(jstore_data(&S, 2), b, sizeof b));
    prj_store();                       /* a reboot: the scan finds the newest */
    CHECK(jstore_size(&S, 2) == (int)sizeof b && !memcmp(jstore_data(&S, 2), b, sizeof b));
    /* a power cut in the data, and one in the head: the previous copy stays current */
    for (k = 0; k < 2u; k++) {
        fl_fail_at = (int)k;
        CHECK(jstore_save(&S, 2, a, sizeof a) == -2);
        prj_store();
        CHECK(jstore_size(&S, 2) == (int)sizeof b && !memcmp(jstore_data(&S, 2), b, sizeof b));
    }
    /* every slot full, then each saved again many times: the spare region always takes it */
    for (k = 0; k < 4u; k++)
        for (i = 0; i < FMAP_PRJ_SLOTS; i++) {
            a[0] = (uint8_t)(i + k * 16u);
            CHECK(jstore_save(&S, i, a, sizeof a) == 0);
        }
    prj_store();
    CHECK(jstore_used(&S) == (1u << FMAP_PRJ_SLOTS) - 1u);
    for (i = 0; i < FMAP_PRJ_SLOTS; i++)
        CHECK(jstore_data(&S, i)[0] == (uint8_t)(i + 48u));
    /* a corrupt byte in a copy's data: the scan drops it (its CRC), the slot is empty */
    {
        int r;
        const uint8_t *d = jstore_data(&S, 3);
        r = (int)(d - FL);
        FL[r + 100] ^= 0x10u;
        CHECK(!jstore_check(&S, 3));
        prj_store();
        CHECK(jstore_size(&S, 3) < 0 || jstore_data(&S, 3)[0] != (uint8_t)(3u + 48u));   /* (empty, or an older copy) */
    }
    /* clear: every copy goes */
    CHECK(jstore_save(&S, 1, b, sizeof b) == 0 && jstore_clear(&S, 1) == 0);
    prj_store();
    CHECK(jstore_size(&S, 1) < 0);
    /* refused: a slot past the count, data past a region */
    CHECK(jstore_save(&S, FMAP_PRJ_SLOTS, a, 4) == -1);
    CHECK(jstore_save(&S, 0, b, FMAP_PRJ_ROOM + 1u) == -1);
    /* the preset store keeps bytes 0xF00.. of its sectors erased (the update loader's record mark) */
    jstore_init(&S, &FLASH, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION, FMAP_PRE_ROOM - JSTORE_HEAD,
                FMAP_PRE_REGIONS, FMAP_PRE_SLOTS);
    jstore_scan(&S);
    CHECK(jstore_save(&S, 1, b, FMAP_PRE_ROOM - JSTORE_HEAD + 1u) == -1);
    for (k = 0; k < 20u; k++)
        CHECK(jstore_save(&S, k % FMAP_PRE_SLOTS, b, FMAP_PRE_ROOM - JSTORE_HEAD) == 0);
    for (k = 0, i = 0; k < FMAP_PRE_REGIONS; k++) {
        uint32_t j;
        for (j = 0xF00u; j < 0x1000u; j++)
            i |= FL[FMAP_PRE_BASE - FL_BASE + k * 0x1000u + j] ^ 0xFFu;
    }
    CHECK(i == 0u);
    /* the preset store grew from slice 6A's 8 regions (7 banks) to 16 (15) in place: what the old one saved is found
     * by the new one (the same base, magic, head), and the map stays where it was pinned */
    CHECK(FMAP_PRE_BASE == 0xE5000u && FMAP_PRE_REGIONS == 16u && FMAP_PRE_SLOTS == 15u && FMAP_PRE_END == 0xF5000u);
    for (k = 0; k < FMAP_PRE_REGIONS * 0x1000u; k++)
        FL[FMAP_PRE_BASE - FL_BASE + k] = 0xFFu;
    jstore_init(&S, &FLASH, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION, FMAP_PRE_ROOM - JSTORE_HEAD, 8u, 7u);
    jstore_scan(&S);
    for (k = 0; k < 7u; k++) {
        a[0] = (uint8_t)(0x40u + k);
        CHECK(jstore_save(&S, k, a, 4) == 0);
    }
    a[0] = 0x55u;
    CHECK(jstore_save(&S, 3, a, 4) == 0);   /* (a newer copy of bank 3, in the old store's spare region) */
    jstore_init(&S, &FLASH, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION, FMAP_PRE_ROOM - JSTORE_HEAD,
                FMAP_PRE_REGIONS, FMAP_PRE_SLOTS);
    jstore_scan(&S);
    CHECK(jstore_used(&S) == 0x7Fu);
    for (k = 0; k < 7u; k++)
        CHECK(jstore_size(&S, k) == 4 && jstore_data(&S, k)[0] == (k == 3u ? 0x55u : 0x40u + k));
    a[0] = 0x66u;
    CHECK(jstore_save(&S, 14, a, 4) == 0 && jstore_data(&S, 14)[0] == 0x66u && jstore_data(&S, 3)[0] == 0x55u);
    CHECK(jstore_crc32(0, (const uint8_t *)"123456789", 9) == 0xCBF43926u);   /* the standard check value */
    /* the 0.1.6 map: 4 project slots in 5 regions of 7 sectors from app_end up to the store objects */
    CHECK(FMAP_PRJ_BASE == 0xB9000u && FMAP_PRJ_REGION == 0x7000u && FMAP_PRJ_REGIONS == 5u && FMAP_PRJ_SLOTS == 4u);
    CHECK(FMAP_PRJ_END == 0xDC000u && FMAP_PRJ_END == FMAP_STORE_LO && FMAP_LAYOUT == 2u);
    CHECK(FMAP_PRJ_MAGIC == 0x34505247u);
}

/* the piecewise save (a restore from the computer): the new copy becomes current only at the commit; a cut anywhere
 * before it (a piece missing, the head never written, a power cut in a piece or in the head) leaves the old one */
static void test_jstore_tx(void)
{
    static uint8_t a[9000], b[9000];
    jstore_tx_t tx;
    uint32_t i, k, crc;
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    for (i = 0; i < sizeof a; i++)
        a[i] = (uint8_t)(i * 7u + 3u), b[i] = (uint8_t)(i * 11u + 9u);
    CHECK(jstore_save(&S, 2, a, sizeof a) == 0);
    crc = jstore_crc32(0, b, sizeof b);
    /* stopped after each of the pieces (and before the commit): a reboot finds the old copy whole */
    for (k = 0; k <= 3u; k++) {
        CHECK(jstore_begin(&S, &tx, 2, sizeof b) == 0);
        for (i = 0; i < k; i++)
            CHECK(jstore_put(&S, &tx, b + i * 3000u, 3000u) == 0);
        prj_store();
        CHECK(jstore_size(&S, 2) == (int)sizeof a && !memcmp(jstore_data(&S, 2), a, sizeof a) && jstore_check(&S, 2));
    }
    /* out of order or past the length: refused; a wrong CRC: no commit */
    CHECK(jstore_begin(&S, &tx, 2, sizeof b) == 0);
    CHECK(jstore_put(&S, &tx, b, sizeof b + 1u) == -1);
    CHECK(jstore_put(&S, &tx, b, sizeof b) == 0 && jstore_commit(&S, &tx, crc ^ 1u) == -1);
    CHECK(jstore_size(&S, 2) == (int)sizeof a && !memcmp(jstore_data(&S, 2), a, sizeof a));
    CHECK(jstore_begin(&S, &tx, 2, sizeof b) == 0 && jstore_put(&S, &tx, b, 100) == 0);
    CHECK(jstore_commit(&S, &tx, crc) == -1);   /* (not all there) */
    /* a power cut in a piece, then one in the head: the old copy */
    for (k = 0; k < 2u; k++) {
        CHECK(jstore_begin(&S, &tx, 2, sizeof b) == 0);
        if (!k)
            fl_fail_at = 0;
        CHECK(jstore_put(&S, &tx, b, sizeof b) == (k ? 0 : -2));
        if (k) {
            fl_fail_at = 0;
            CHECK(jstore_commit(&S, &tx, crc) == -2);
        }
        prj_store();
        CHECK(jstore_size(&S, 2) == (int)sizeof a && !memcmp(jstore_data(&S, 2), a, sizeof a));
    }
    /* whole: the new copy is current, and stays so across a reboot */
    CHECK(jstore_begin(&S, &tx, 2, sizeof b) == 0);
    for (i = 0; i < 3u; i++)
        CHECK(jstore_put(&S, &tx, b + i * 3000u, 3000u) == 0);
    CHECK(!memcmp(jstore_tx_data(&S, &tx), b, sizeof b) && jstore_commit(&S, &tx, crc) == 0);
    CHECK(jstore_size(&S, 2) == (int)sizeof b && !memcmp(jstore_data(&S, 2), b, sizeof b));
    prj_store();
    CHECK(jstore_size(&S, 2) == (int)sizeof b && !memcmp(jstore_data(&S, 2), b, sizeof b));
    CHECK(jstore_begin(&S, &tx, FMAP_PRJ_SLOTS, 4) == -1 && jstore_begin(&S, &tx, 0, FMAP_PRJ_ROOM + 1u) == -1);
}

/* the 0.1.6 layout's first start (store/settings.h settings_layout): 0.1.5's projects left in the new area (heads with
 * the old magic, data across region edges) and junk in its old free sectors are erased once; the settings keep their
 * click level and come back into the 4 slots; the presets (another area) are untouched; a second start does nothing;
 * a settings record lost after a save never costs that save */
static void test_layout(void)
{
    static uint8_t a[5000];
    jstore_t old, pre;
    settings_t st;
    uint32_t i, k, dirty;
    int er;
    memset(FL, 0xFF, sizeof FL);
    for (i = 0; i < sizeof a; i++)
        a[i] = (uint8_t)(i * 5u + 1u);
    /* a blank area (a fresh FM-1, or after the erase): marked in RAM, no write */
    prj_store();
    settings_defaults(&st);
    CHECK(settings_layout(&st, &S, &er) == 0 && er == 0 && st.layout == FMAP_LAYOUT);
    /* 0.1.5: 9 regions from 0x97000 (only its regions 5..8, 0xBA000.., lie in the new area: the rest is code now) */
    jstore_init(&old, &FLASH, 0x4A505247u, 0x97000u + 5u * FMAP_PRJ_REGION, FMAP_PRJ_REGION,
                FMAP_PRJ_REGION - JSTORE_HEAD, 4u, 3u);
    jstore_scan(&old);
    for (k = 0; k < 3u; k++)
        CHECK(jstore_save(&old, k, a, sizeof a) == 0);
    FL[0xD7000u - FL_BASE] = 0x12u;   /* (and something in the old free sectors) */
    jstore_init(&pre, &FLASH, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION, FMAP_PRE_ROOM - JSTORE_HEAD,
                FMAP_PRE_REGIONS, FMAP_PRE_SLOTS);
    jstore_scan(&pre);
    CHECK(jstore_save(&pre, 4, a, 200) == 0);
    prj_store();
    CHECK(jstore_used(&S) == 0u);     /* (the new magic: nothing old reads as a copy) */
    for (i = FMAP_PRJ_BASE, dirty = 0; i < FMAP_PRJ_END; i += 0x1000u)
        dirty += FL[i - FL_BASE + 0x20u] != 0xFFu || FL[i - FL_BASE] != 0xFFu;
    CHECK(dirty > 0u);
    settings_defaults(&st);
    st.slot = 6;                      /* a 0.1.5 record: slot 7 of 8, layout 0 */
    st.level = 33;
    CHECK(settings_valid(&st, (int)sizeof st));
    CHECK(settings_layout(&st, &S, &er) == 1 && er > 0);
    CHECK(st.layout == FMAP_LAYOUT && st.slot == 0 && st.level == 33);
    for (i = FMAP_PRJ_BASE - FL_BASE, dirty = 0; i < FMAP_PRJ_END - FL_BASE; i++)
        dirty |= FL[i] ^ 0xFFu;
    CHECK(dirty == 0u);
    jstore_scan(&pre);
    CHECK(jstore_size(&pre, 4) == 200 && !memcmp(jstore_data(&pre, 4), a, 200));
    /* once: the next start finds the layout set and erases nothing, even with a save there now */
    CHECK(jstore_save(&S, 1, a, sizeof a) == 0);
    CHECK(settings_layout(&st, &S, &er) == 0 && er == 0 && jstore_size(&S, 1) == (int)sizeof a);
    /* the settings lost (defaults, layout 0) with a project saved: marked, nothing erased (and nothing to write) */
    settings_defaults(&st);
    CHECK(settings_layout(&st, &S, &er) == 0 && er == 0 && st.layout == FMAP_LAYOUT);
    CHECK(jstore_size(&S, 1) == (int)sizeof a && !memcmp(jstore_data(&S, 1), a, sizeof a));
}

/* a busy project: the starter beat, edited sounds, mutes, scale, swing, and 6 more patterns with locks */
static void busy_project(void);
static uint32_t rx_frame(uint8_t *f, uint32_t op, const uint8_t *data, uint32_t n, uint32_t a, uint32_t b);

/* ---------------------------------------------------------------- the two extents (0.3.5) --- */
#define FIRST (FMAP_PRJ_REGION - JSTORE_HEAD)   /* a project region's first extent: 28,640 B of data */
static uint8_t TB[FMAP_PRJ_ROOM];

static void fill(uint8_t *b, uint32_t n, uint32_t seed)   /* a record's bytes, told apart by seed */
{
    uint32_t i, x = seed * 2654435761u + 12345u;
    for (i = 0; i < n; i++) {
        x = x * 1664525u + 1013904223u;
        b[i] = (uint8_t)(x >> 24);
    }
}

/* 1: the slot's current copy checks and reads back, through the store, as want's n bytes */
static int slot_is(uint32_t slot, const void *want, uint32_t n)
{
    return jstore_size(&S, slot) == (int)n && jstore_check(&S, slot) && !jstore_copy(&S, slot, 0, TB, n)
        && !memcmp(TB, want, n);
}

static uint32_t reg_of(uint32_t slot) { return (uint32_t)(jstore_data(&S, slot) - FL) / FMAP_PRJ_REGION; }

/* 1: every tail sector's bytes 0xF00..0xF4F are erased, and nothing outside the projects' two areas was written (the
 * store objects and the update's staging between them, the free sector and the kit store above) */
static int map_kept(void)
{
    uint32_t o, i, bad = 0;
    for (o = FMAP_TAIL_BASE; o < FMAP_TAIL_END; o += 0x1000u)
        for (i = JSTORE_HOLE_AT; i < JSTORE_HOLE_AT + JSTORE_HOLE; i++)
            bad |= FL[o - FL_BASE + i] ^ 0xFFu;
    for (o = FMAP_PRJ_END; o < FMAP_TAIL_BASE; o++)
        bad |= FL[o - FL_BASE] ^ 0xFFu;
    for (o = FMAP_TAIL_END; o < FL_END; o++)
        bad |= FL[o - FL_BASE] ^ 0xFFu;
    return !bad;
}

static uint32_t g32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* a project region as firmware 0.3.4 reads it (its jstore.c: one extent, the head's bytes 20..27 never looked at):
 * 1 valid, *len the bytes it takes it for */
static int old034_valid(uint32_t r, uint32_t *len)
{
    const uint8_t *h = &FL[r * FMAP_PRJ_REGION];
    uint32_t n = g32(h + 12);
    if (g32(h) != FMAP_PRJ_MAGIC || jstore_crc32(0, h, 28) != g32(h + 28) || (g32(h + 4) & 0xFFFFu) >= FMAP_PRJ_SLOTS
        || n > FMAP_PRJ_REGION - 32u || jstore_crc32(0, h + 32, n) != g32(h + 16))
        return 0;
    *len = n;
    return 1;
}

/* a record of any length up to the room: saved, found by a reboot's scan, read back whole and in parts; where its
 * bytes lie; only the sectors it needs are erased; a damaged tail drops the copy, a tail's erased bytes are no data */
static void test_tails(void)
{
    static uint8_t a[FMAP_PRJ_ROOM];
    static const uint32_t LEN[] = {FIRST - 1u, FIRST, FIRST + 1u, FIRST + JSTORE_HOLE_AT, FIRST + JSTORE_HOLE_AT + 1u,
                                   FIRST + JSTORE_TAIL_SEC, FIRST + JSTORE_TAIL_SEC + 1u, PROJECT_BYTES, FMAP_PRJ_ROOM};
    uint8_t g[300];
    uint32_t k, i, r, t, e0, n;
    /* the map: 5 tails of 4 sectors below the kit store, 80 bytes a sector kept erased, 708 B more than a project */
    CHECK(FMAP_TAIL_BASE == 0xE5000u && FMAP_TAIL_REGION == 0x4000u && FMAP_TAIL_END == 0xF9000u);
    CHECK(FMAP_TAIL_END <= FMAP_KIT_BASE && FMAP_TAIL_BASE >= 0xE5000u && FMAP_PRJ_END <= 0xDC000u);
    CHECK(JSTORE_HOLE_AT == 0xF00u && JSTORE_HOLE == 80u && JSTORE_TAIL_SEC == 4016u && FIRST == 28640u);
    CHECK(FMAP_PRJ_ROOM == 44704u && PROJFILE_MAX == PROJECT_BYTES && FMAP_PRJ_ROOM - PROJECT_BYTES == 700u);
    CHECK(PROJFILE_V13_BYTES <= FIRST);   /* (whatever 0.3.4 saved lies in the first extent) */
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    CHECK(S.room == FMAP_PRJ_ROOM && S.first == FIRST);
    for (k = 0; k < sizeof LEN / sizeof LEN[0]; k++) {
        uint32_t slot = k % FMAP_PRJ_SLOTS;
        n = LEN[k];
        fill(a, n, k + 1u);
        CHECK(jstore_save(&S, slot, a, n) == 0 && slot_is(slot, a, n));
        prj_store();                  /* a reboot */
        CHECK(slot_is(slot, a, n) && map_kept());
        CHECK(!memcmp(jstore_data(&S, slot), a, n < FIRST ? n : FIRST));   /* in place: the first extent */
        for (i = 0; i < 60u; i++) {   /* any part of it */
            uint32_t off = (i * 7919u + k * 131u) % n, m = (i * 613u) % (uint32_t)sizeof g;
            if (m > n - off)
                m = n - off;
            CHECK(jstore_copy(&S, slot, off, g, m) == 0 && !memcmp(g, a + off, m));
        }
        CHECK(jstore_copy(&S, slot, n, g, 1) == -1 && jstore_copy(&S, slot, n - 1u, g, 2) == -1);
        CHECK(jstore_copy(&S, slot, n, g, 0) == 0 && jstore_copy(&S, (slot + 1u) % FMAP_PRJ_SLOTS, 0, g, 1) != 1);
        r = reg_of(slot);
        t = FMAP_TAIL_BASE - FL_BASE + r * FMAP_TAIL_REGION;   /* its tail: byte FIRST on, around each sector's hole */
        if (n > FIRST)
            CHECK(FL[t] == a[FIRST]);
        if (n > FIRST + JSTORE_HOLE_AT)
            CHECK(FL[t + JSTORE_HOLE_AT - 1u] == a[FIRST + JSTORE_HOLE_AT - 1u]
                  && FL[t + JSTORE_HOLE_AT + JSTORE_HOLE] == a[FIRST + JSTORE_HOLE_AT]);
        if (n > FIRST + JSTORE_TAIL_SEC)
            CHECK(FL[t + 0xFFFu] == a[FIRST + JSTORE_TAIL_SEC - 1u] && FL[t + 0x1000u] == a[FIRST + JSTORE_TAIL_SEC]);
        if (n == FMAP_PRJ_ROOM)
            CHECK(FL[t + FMAP_TAIL_REGION - 1u] == a[n - 1u]);
    }
    CHECK(jstore_save(&S, 0, a, FMAP_PRJ_ROOM + 1u) == -1);
    /* a store without tails takes nothing past its regions, and reads a longer copy as none */
    jstore_init(&S, &FLASH, FMAP_PRJ_MAGIC, FMAP_PRJ_BASE, FMAP_PRJ_REGION, FMAP_PRJ_REGION - JSTORE_HEAD,
                FMAP_PRJ_REGIONS, FMAP_PRJ_SLOTS);
    jstore_scan(&S);
    CHECK(S.room == FIRST && jstore_save(&S, 0, a, FIRST + 1u) == -1);
    /* only what a record needs: every tail full of something old (0.2.2's presets, an earlier save, its erased bytes
     * too); a short save erases no tail sector, one just past the first extent erases one, a full one its four */
    memset(FL, 0xFF, sizeof FL);
    memset(&FL[FMAP_TAIL_BASE - FL_BASE], 0xA5, FMAP_TAIL_END - FMAP_TAIL_BASE);
    prj_store();
    fill(a, FMAP_PRJ_ROOM, 77u);
    e0 = fl_erases;
    CHECK(jstore_save(&S, 0, a, 5000u) == 0 && fl_erases == e0);
    for (i = FMAP_TAIL_BASE - FL_BASE, k = 0; i < FMAP_TAIL_END - FL_BASE; i++)
        k |= FL[i] ^ 0xA5u;
    CHECK(k == 0u && slot_is(0, a, 5000u));
    CHECK(jstore_save(&S, 1, a, FIRST + 100u) == 0 && fl_erases == e0 + 1u && slot_is(1, a, FIRST + 100u));
    r = reg_of(1);
    for (i = 0x1000u, k = 0; i < FMAP_TAIL_REGION; i++)
        k |= FL[FMAP_TAIL_BASE - FL_BASE + r * FMAP_TAIL_REGION + i] ^ 0xA5u;
    CHECK(k == 0u);
    CHECK(jstore_save(&S, 2, a, FMAP_PRJ_ROOM) == 0 && fl_erases == e0 + 5u && slot_is(2, a, FMAP_PRJ_ROOM));
    r = reg_of(2);
    for (k = 0, t = 0; k < 4u; k++)
        for (i = JSTORE_HOLE_AT; i < JSTORE_HOLE_AT + JSTORE_HOLE; i++)
            t |= FL[FMAP_TAIL_BASE - FL_BASE + r * FMAP_TAIL_REGION + k * 0x1000u + i] ^ 0xFFu;
    CHECK(t == 0u);
    /* a full save onto a region and a tail in use before: 7 + 4 erases, the most a save costs */
    CHECK(jstore_save(&S, 3, a, FMAP_PRJ_ROOM) == 0 && jstore_save(&S, 3, a, 400u) == 0);
    CHECK(jstore_save(&S, 2, a, FMAP_PRJ_ROOM) == 0);
    e0 = fl_erases;
    CHECK(jstore_save(&S, 2, a, FMAP_PRJ_ROOM) == 0 && fl_erases == e0 + 11u);
    /* a byte of the tail gone bad: the copy no longer checks, a reboot drops it; a tail's erased bytes are not
     * the record's (the update loader may clear them: flash_map.h) */
    r = reg_of(2);
    t = FMAP_TAIL_BASE - FL_BASE + r * FMAP_TAIL_REGION;
    FL[t + JSTORE_HOLE_AT + 3u] = 0;
    CHECK(jstore_check(&S, 2) && slot_is(2, a, FMAP_PRJ_ROOM));
    FL[t + 0x2000u + 17u] ^= 0x40u;
    CHECK(!jstore_check(&S, 2));
    prj_store();
    /* (an older copy, or none) */
    CHECK(jstore_size(&S, 2) != (int)FMAP_PRJ_ROOM || !jstore_check(&S, 2) || reg_of(2) != r);
    CHECK(slot_is(0, a, 5000u) && slot_is(1, a, FIRST + 100u) && slot_is(3, a, 400u));
    /* clear: a long copy goes like a short one */
    CHECK(jstore_clear(&S, 1) == 0);
    prj_store();
    CHECK(jstore_size(&S, 1) < 0 && slot_is(0, a, 5000u));
}

/* the power cut at every flash operation of a save (each erase, each page, the head), in both extents and between
 * them: after the reboot the slot holds the old copy whole or the new one whole, the other slots are as they were,
 * and the next save works on whatever the cut left. how: 0 one save call (the panel's SAVE), 1 in pieces (a restore) */
static void tail_cuts(uint32_t na, uint32_t nb, int how)
{
    static uint8_t SNAP[sizeof FL], a[FMAP_PRJ_ROOM], b[FMAP_PRJ_ROOM], c[FMAP_PRJ_ROOM], o[3][6000];
    const uint32_t nc = FIRST + 5000u;
    uint32_t k, i, olds = 0, news = 0;
    int r = -2;
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    fill(a, na, 1u), fill(b, nb, 2u), fill(c, nc, 3u);
    for (i = 0; i < 3u; i++)
        fill(o[i], sizeof o[i], 10u + i);
    /* slot 3 saved twice, long: its older copy is still whole in the region (and tail) the next save takes; then the
     * other slots, the first of them long too */
    CHECK(jstore_save(&S, 2, b, FMAP_PRJ_ROOM) == 0);
    CHECK(jstore_save(&S, 0, c, nc) == 0 && jstore_save(&S, 1, o[1], sizeof o[1]) == 0);
    CHECK(jstore_save(&S, 3, o[2], sizeof o[2]) == 0 && jstore_save(&S, 2, a, na) == 0);
    memcpy(SNAP, FL, sizeof FL);
    for (k = 0; r; k++) {
        memcpy(FL, SNAP, sizeof FL);
        fl_power();
        prj_store();
        fl_cut_at = (int)k;
        if (!how) {
            r = jstore_save(&S, 2, b, nb);
        } else {
            jstore_tx_t tx;
            uint32_t off;
            r = jstore_begin(&S, &tx, 2, nb);
            for (off = 0; !r && off < nb; off += XF_RX_MAX)
                r = jstore_put(&S, &tx, b + off, nb - off < XF_RX_MAX ? nb - off : XF_RX_MAX);
            if (!r)
                r = jstore_commit(&S, &tx, jstore_crc32(0, b, nb));
        }
        CHECK(r == 0 || r == -2);
        fl_power();
        prj_store();                  /* the reboot */
        if (slot_is(2, b, nb))
            news++;
        else if (slot_is(2, a, na))
            olds++;
        else
            CHECK(!"a cut left neither the old copy nor the new one");
        CHECK(!r ? slot_is(2, b, nb) : 1);
        CHECK(slot_is(0, c, nc) && slot_is(1, o[1], sizeof o[1]) && slot_is(3, o[2], sizeof o[2]) && map_kept());
        if (r) {                      /* and the next save takes the region the cut left as it is */
            CHECK(jstore_save(&S, 2, c, nc) == 0);
            prj_store();
            CHECK(slot_is(2, c, nc) && slot_is(0, c, nc) && slot_is(1, o[1], sizeof o[1]));
            CHECK(slot_is(3, o[2], sizeof o[2]) && map_kept());
        }
        if (k > 4000u)
            break;
    }
    fl_power();
    /* a cut point for every sector and page: at least the erases a save this long needs and its pages */
    CHECK(k > (JSTORE_HEAD + nb) / 256u && olds + news == k && news >= 1u && olds >= k - 2u);
    printf("  store: %u B over %u B %s: the power cut at each of %u flash operations, old copy %u times, new %u\n", nb,
           na, how ? "in pieces" : "in one save", k - 1u, olds, news);
}

static void test_tail_cuts(void)
{
    tail_cuts(FIRST + 9000u, FMAP_PRJ_ROOM, 0);      /* a full region over a long copy */
    tail_cuts(FMAP_PRJ_ROOM, FIRST + 300u, 0);       /* just past the first extent, over a full one */
    tail_cuts(6000u, PROJECT_BYTES, 1);              /* the biggest project restored in pieces over a short copy */
    tail_cuts(PROJECT_BYTES, 6000u, 0);              /* a short save over the biggest */
}

/* many saves of every length to the four slots, reboots between: each slot always reads back what it was last
 * given, every save goes to the one free region (they all take their turn, each with its own tail) */
static void test_tail_rotate(void)
{
    static uint8_t E[FMAP_PRJ_SLOTS][FMAP_PRJ_ROOM];
    uint32_t EN[FMAP_PRJ_SLOTS] = {0, 0, 0, 0}, turn[FMAP_PRJ_REGIONS] = {0, 0, 0, 0, 0};
    uint32_t k, i, x = 0x2468ACE1u, longs = 0;
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    for (k = 0; k < 200u; k++) {
        uint32_t slot, n, was;
        x = x * 1664525u + 1013904223u;
        slot = k < FMAP_PRJ_SLOTS ? k : (x >> 8) % FMAP_PRJ_SLOTS;
        n = (x >> 12) % 3u == 0u ? 200u + (x >> 16) % 9000u
            : (x >> 12) % 3u == 1u ? FIRST - 40u + (x >> 16) % 80u : FIRST + 1u + (x >> 16) % (FMAP_PRJ_ROOM - FIRST);
        longs += n > FIRST;
        was = EN[slot] ? reg_of(slot) : FMAP_PRJ_REGIONS;
        fill(E[slot], n, 1000u + k);
        EN[slot] = n;
        CHECK(jstore_save(&S, slot, E[slot], n) == 0 && reg_of(slot) != was);
        turn[reg_of(slot)]++;
        if (k % 7u == 3u)
            prj_store();              /* a reboot */
        for (i = 0; i < FMAP_PRJ_SLOTS; i++)
            CHECK(!EN[i] || slot_is(i, E[i], EN[i]));
        for (i = 0; i < FMAP_PRJ_SLOTS; i++)   /* no two slots in one region */
            CHECK(!EN[i] || !EN[(i + 1u) % FMAP_PRJ_SLOTS] || reg_of(i) != reg_of((i + 1u) % FMAP_PRJ_SLOTS));
        CHECK(map_kept());
    }
    for (i = 0; i < FMAP_PRJ_REGIONS; i++)
        CHECK(turn[i] >= 20u);
    CHECK(longs > 50u);
    printf("  store: 200 saves, %u past the first extent: the regions' turns %u %u %u %u %u\n", longs, turn[0], turn[1],
           turn[2], turn[3], turn[4]);
}

/* what 0.3.4 saved (v13_region.h: its own bytes in a region, a version 13 project): found where it is with the tails
 * erased or full of something else, checked, loaded as this version's with nothing but the version and the size
 * moved, and nothing written; the next save writes this version to another region; the same bytes as a backup file
 * restored from the computer load too; in the machine its patterns (version 7's) are packed again, smaller */
static void test_v13(void)
{
    const uint8_t *file = V13_REGION + JSTORE_HEAD;
    const uint32_t n = V13_REGION_BYTES - JSTORE_HEAD, at = 3u * FMAP_PRJ_REGION;
    static pattern_t x;
    static uint8_t in[600];
    char ans[RG_TEXT_MAX + 1u];
    xf_rx_t rx;
    uint32_t pass, i, w0, e0, l, off, k;
    for (pass = 0; pass < 2u; pass++) {
        memset(FL, 0xFF, sizeof FL);
        if (pass)
            memset(&FL[FMAP_TAIL_BASE - FL_BASE], 0xA5, FMAP_TAIL_END - FMAP_TAIL_BASE);
        memcpy(&FL[at], V13_REGION, V13_REGION_BYTES);
        w0 = fl_writes, e0 = fl_erases;
        prj_store();
        CHECK(jstore_used(&S) == 1u << 1 && jstore_size(&S, 1) == (int)n && jstore_check(&S, 1));
        CHECK(jstore_data(&S, 1) == &FL[at + JSTORE_HEAD] && old034_valid(3, &l) && l == n);
        CHECK(file[4] == 13u && !file[5] && (file[6] | (uint32_t)file[7] << 8) == PROJFILE_V13_BYTES);
        CHECK(projfile_check(jstore_data(&S, 1), n) == 0 && projfile_check(jstore_data(&S, 1), n - 1u) == -1);
        memset(&P2, 0x5A, sizeof P2);
        CHECK(projfile_read(&P2, jstore_data(&S, 1), n) == 0 && P2.version == PROJECT_VERSION && P2.size == sizeof P2);
        memcpy(blob, file, offsetof(project_t, name));
        memcpy(B1.bank, file + offsetof(project_t, name), n - offsetof(project_t, name));
        memset(B1.name, 0, PROJECT_NAME);
        B1.version = PROJECT_VERSION, B1.size = (uint16_t)sizeof B1;
        B1.chain.mig = PRJ_MIG_REL | PRJ_MIG_RETIRED;   /* (0.5.0: the note for core_reload, the releases to carry
                                       * over; 0.5.2: the retired engine's tracks) */
        CHECK(!memcmp(&P2, blob, n + PROJECT_NAME) && projfile_len(&P2) == n + PROJECT_NAME && P2.bpm == 140u && P2.scale == SCALE_HARMMINOR);
        for (i = n + PROJECT_NAME; i < sizeof P2; i++)
            if (((const uint8_t *)&P2)[i])
                break;
        CHECK(i == sizeof P2);
        for (i = 0, k = 0; i < GROOVE_PATTERNS; i++) {   /* its patterns as they were: TRAP's two */
            const uint8_t *b = project_bank_get(&P2, i, &l);
            if (l) {
                CHECK(b[2] == 7u && pattern_unpack(&x, b, l) == 0);
                k++;
            }
        }
        CHECK(k == 2u && fl_writes == w0 && fl_erases == e0 && !memcmp(&FL[at], V13_REGION, V13_REGION_BYTES));
        /* the player's next save: this version, in another region; 0.3.4's copy is not touched by it */
        CHECK(jstore_save(&S, 1, &P2, projfile_len(&P2)) == 0);
        prj_store();
        CHECK(jstore_size(&S, 1) == (int)(n + PROJECT_NAME) && reg_of(1) != 3u && jstore_data(&S, 1)[4] == PROJECT_VERSION);
        CHECK(slot_is(1, &P2, n + PROJECT_NAME) && !memcmp(&FL[at], V13_REGION, V13_REGION_BYTES));
    }
    /* 0.3.4's backup file (.r10g: the data alone) restored into a slot: kept as it is, loads as this version's */
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    memset(&rx, 0, sizeof rx);
    l = rx_frame(in, XF_HEAD, 0, n, 0, jstore_crc32(0, file, n));
    CHECK(xf_restore(&rx, &S, in, l, 0, ans) == 0 && rx.on);
    for (off = 0; off < n; off += XF_RX_MAX) {
        l = rx_frame(in, XF_DATA, file + off, n - off < XF_RX_MAX ? n - off : XF_RX_MAX, off, 0);
        CHECK(xf_restore(&rx, &S, in, l, 0, ans) == 0);
    }
    l = rx_frame(in, XF_END, 0, 0, 0, 0);
    CHECK(xf_restore(&rx, &S, in, l, 0, ans) == 1 && !strcmp(ans, "restore: done slot 1"));
    prj_store();
    CHECK(slot_is(0, file, n) && projfile_read(&P2, jstore_data(&S, 0), n) == 0 && P2.version == PROJECT_VERSION);
    /* a version 13 file longer than 13's project, or this version's past its own: not a project */
    memcpy(blob, file, n);
    CHECK(projfile_check(blob, PROJFILE_V13_BYTES + 1u) == -1);
    memcpy(&F_prj, &P2, sizeof P2);   /* .. and it plays */
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
    CHECK(project_valid(&F_prj) && core_pick_pattern(&F_core, 1) == 0 && core_commit(&F_core) == 0);
    CHECK(F_prj.bank[2] == PATTERN_VERSION && !F_core.legacy);   /* (the load packed them again, and gave each its sounds) */
    fx_reset();
}

/* the busy project with its bank filled past a region's first extent: patterns 9 on, eight tracks of trigs and locks
 * each, until a save is `want` bytes or more */
static void big_project(uint32_t want)
{
    pattern_t *pt = &F_pat[1];
    static uint8_t pk[GROOVE_UNDO_BYTES];
    uint32_t i, s, t;
    int n;
    busy_project();
    for (i = 8; i < GROOVE_PATTERNS && projfile_len(&F_prj) < want; i++) {
        pattern_clear(pt);
        for (t = 1; t < 9u; t++) {
            for (s = 0; s < 64u; s++) {
                pattern_step(pt, t, s)->flags |= SF_TRIG;
                if ((s + t + i) % 3u == 0u)
                    pattern_lock_set(pt, t, s, PID_FILTER, (int32_t)((s * 5u + i + t) % 100u));
            }
            pt->trk[t].len = 64;
        }
        n = pattern_pack(pt, pk, sizeof pk - 1u);
        if (n > 0)
            pk[n++] = SSET_T_DEFAULT; /* (0.4.0: a bank entry ends with the pattern's sounds: the default set) */
        if (n <= 0 || project_bank_put(&F_prj, i, pk, (uint32_t)n))
            break;
    }
    pattern_clear(pt);
    CHECK(projfile_len(&F_prj) >= want && project_valid(&F_prj));
}

/* (busy_project) */
/* the bank's bytes that are patterns (0.4.0: without the sounds behind each) */
static uint32_t plain_used(const project_t *p)
{
    uint32_t i, l, n = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        sset_bank_pattern(p, i, &l);
        n += l;
    }
    return n;
}

static void busy_project(void)
{
    pattern_t *pt = &F_pat[1];       /* the spare slot as scratch */
    static uint8_t pk[GROOVE_UNDO_BYTES];
    uint32_t i, s;
    int n;
    fx_reset();
    core_demo(&F_core);
    F_prj.bpm = 93;
    F_prj.swing = 62;
    F_prj.scale = SCALE_DORIAN;
    F_prj.root = 2;
    project_set_base(&F_prj, 1, 0, PID_ENGINE + 3, 77);
    project_set_base(&F_prj, 0, 3, PID_DRUM + 1, 40);
    project_set_base(&F_prj, 2, 0, PID_FILTER, 90);
    F_core.seq.want[SM_MUTE] = 0x22;
    F_core.seq.want[SM_SOLO] = 0x01;
    F_core.seq.want[SM_KMUTE] = 0x405;
    F_core.seq.want[SM_KSOLO] = 0x002;
    F_prj.perf.mute_tm = MT_BAR;
    F_prj.perf.key_vel = KV_FIXED;
    F_prj.perf.key_lvl = 90;
    for (i = 1; i < 7u; i++) {
        pattern_clear(pt);
        for (s = 0; s < 16u; s += i)
            pattern_step(pt, i, s)->flags |= SF_TRIG;
        for (s = 0; s < 8u; s++)
            pattern_lock_set(pt, i, s, PID_FILTER, (int32_t)(s * 10u + i));
        pt->trk[i].len = (uint8_t)(16u + i * 4u);
        n = pattern_pack(pt, pk, sizeof pk - 1u);
        if (n > 0)
            pk[n++] = SSET_T_DEFAULT; /* (0.4.0: a bank entry ends with the pattern's sounds: the default set) */
        CHECK(n > 0 && project_bank_put(&F_prj, i, pk, (uint32_t)n) == 0);
    }
    pattern_clear(pt);
    CHECK(core_commit(&F_core) == 0);
    core_store_mutes(&F_core);
}

/* version 17 (0.3.9 to 0.3.13: v17_project.h, what 0.3.13 itself wrote; pack_v10.c is its packer, frozen for the
 * formats to come). It loads as this version: the same size and the same bytes but the version and the two FX
 * sounds it holds (LASER and the old HORN, never released: their model's twelve parameters at 0.4.0's defaults,
 * their LEVEL, PAN and sends kept); every other sound's sixteen words as saved (MODEL is the low byte of its old
 * word, parameter 9 its high byte: 0), every lock on a kit sound's LEVEL, PAN, sends and DECAY where it was (no id
 * moved), and it plays the events 0.3.13 played. The user kit bank beside it loads as it is too */
static void test_projfile_v17(void)
{
    static project_t Q;
    static pattern_t x;
    static preset_bank_t UB;
    static kit_preset_t k;
    uint32_t i, s, h = 2166136261u, l, kl, diff = 0;
    const uint8_t *b;
    memset(&Q, 0, sizeof Q);
    memcpy(&Q, V17_PROJECT, V17_PROJECT_BYTES);
    memmove(Q.bank, Q.name, V17_PROJECT_BYTES - offsetof(project_t, name));
    memset(Q.name, 0, PROJECT_NAME);
    Q.size = sizeof Q;
    CHECK(V17_PROJECT[4] == 17u && !V17_PROJECT[5] && projfile_check(V17_PROJECT, V17_PROJECT_BYTES) == 0);
    fx_reset();
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, V17_PROJECT, V17_PROJECT_BYTES) == 0 && P2.version == PROJECT_VERSION);
    CHECK(P2.size == sizeof P2 && projfile_len(&P2) == V17_PROJECT_BYTES + PROJECT_NAME && project_valid(&P2));
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
        const int16_t *was = Q.ks[V17_KIT_SLOT][s].p, *now = P2.ks[V17_KIT_SLOT][s].p;
        uint32_t m = (uint32_t)was[8];
        CHECK(ks_model(now) == m && m < DRUM_COUNT);
        for (i = KP_LEVEL; i <= KP_SEND_B; i++)
            CHECK(ks_get(now, i) == was[i - PID_DRUM]);
        if (s == 9u || s == 10u) {    /* LASER, the old HORN (now the AIRHORN): the reworked model's defaults */
            CHECK(m == (s == 9u ? DRUM_LASER : DRUM_HORN) && kit_params(m) > 8u);
            for (i = 0; i < PID_DRUM_N; i++)
                CHECK(ks_get(now, pid_drum(i)) == (i < kit_params(m) ? KIT_TABLES[m][i].def : 0));
        } else {                      /* every other sound: its sixteen words as saved */
            CHECK(m < DRUM_FX0 && !memcmp(was, now, sizeof(ksound_t)) && !ks_get(now, PID_KIT));
        }
    }
    CHECK(ks_get(P2.ks[V17_KIT_SLOT][0].p, KP_LEVEL) == 101 && ks_get(P2.ks[V17_KIT_SLOT][1].p, KP_PAN) == -17);
    CHECK(ks_get(P2.ks[V17_KIT_SLOT][3].p, PID_DRUM + 1) == 40);
    for (i = 0; i < V17_PROJECT_BYTES + PROJECT_NAME; i++)   /* (the version, and the two FX sounds' words) */
        diff += ((const uint8_t *)&P2)[i] != ((const uint8_t *)&Q)[i];
    CHECK(diff >= 1u && diff <= 1u + 2u * (uint32_t)sizeof(ksound_t));
    CHECK(!memcmp(&P2.trk, &Q.trk, sizeof Q.trk) && !memcmp(&P2.fx, &Q.fx, sizeof Q.fx)
          && !memcmp(P2.bank_len, Q.bank_len, sizeof Q.bank_len));
    /* its bank: PATTERN_VERSION 10's bytes, the frozen packer's very bytes for the pattern they unpack to; the locks
     * under the ids they had */
    kl = GROOVE_TRACKS + V17_KIT_SLOT * GROOVE_KIT_SOUNDS;
    for (i = 1; i < 3u; i++) {
        static uint8_t pk[GROOVE_UNDO_BYTES];
        b = project_bank_get(&P2, i, &l);
        CHECK(l > 0u && b[2] == 10u && pattern_unpack(&x, b, l) == 0);
        CHECK(fx_pattern_v10(&x, pk, sizeof pk) == l && !memcmp(pk, b, l));
        CHECK(pattern_lock_find(&x, kl, 0, KP_LEVEL) >= 0 && pattern_lock_find(&x, kl, 4, KP_PAN) >= 0);
        CHECK(pattern_lock_find(&x, kl + 3u, 2, KP_SEND_A) >= 0 && pattern_lock_find(&x, kl + 3u, 6, KP_SEND_B) >= 0);
        CHECK(pattern_lock_find(&x, kl + 3u, 2, PID_DRUM + 1) >= 0 && pattern_lock_find(&x, kl, 0, PID_KIT) < 0);
    }
    /* it plays what 0.3.13 played: pattern 2's events, frame for frame */
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);
    core_pick_pattern(&F_core, 1);
    fx_play();
    for (i = 0; i < 400u; i++) {
        fx_run(256, 256);
        core_poll(&F_core);
    }
    for (i = 0; i < F_nev; i++) {
        const fx_ev_t *e = &F_ev[i];
        uint32_t w[5] = {e->t, e->e.type, e->e.lane, e->e.note, e->e.vel};
        for (s = 0; s < 5u; s++)
            h = (h ^ w[s]) * 16777619u;
    }
    CHECK(F_nev == V17_EVENTS && h == V17_EVHASH);
    fx_play();
    fx_run(512, 256);
    /* a file of this version at 17's number is a 17 (the same layout); the next version: refused */
    Q.version = PROJECT_VERSION + 1u;
    CHECK(projfile_check((const uint8_t *)&Q, V17_PROJECT_BYTES) == -2);
    /* the user kit bank 0.3.13 saved: valid as it is (the same size, the same version), its kit in the list, applied
     * with every ordinary sound's values as saved and the FX sounds' inside their new ranges */
    CHECK(V17_KITBANK_BYTES == sizeof UB && sizeof UB == PBANK_BYTES);
    memcpy(&UB, V17_KITBANK, sizeof UB);
    CHECK(preset_bank_valid(&UB, ENG_KIT) && preset_count(ENG_KIT, &UB) == KIT_FACTORY + 1u);
    CHECK(preset_user_name(&UB, ENG_KIT, 2) && !strncmp(preset_user_name(&UB, ENG_KIT, 2), "OLDKIT", 8));
    CHECK(preset_get_kit(&UB, KIT_FACTORY, &k) == 0);
    fx_reset();
    preset_apply_kit(&F_prj, 0, &k);
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
        const int16_t *was = UB.u.kit[2].p[s], *now = F_prj.ks[0][s].p;
        param_sel_t sel = {0, 0, {0, 0}};
        sel.drum = (uint8_t)ks_model(now);
        CHECK(ks_model(now) == (uint32_t)was[8]);
        if (sel.drum < DRUM_FX0)
            CHECK(!memcmp(was, now, sizeof(ksound_t)));
        for (i = PID_DRUM; i < PID_COUNT; i++) {
            const param_def_t *d = params_def(&sel, i);
            CHECK(d ? ks_get(now, i) >= d->min && ks_get(now, i) <= d->max : !ks_get(now, i));
        }
    }
    CHECK(ks_model(F_prj.ks[0][9].p) == DRUM_LASER && ks_model(F_prj.ks[0][10].p) == DRUM_HORN);
}

/* version 18 (0.4.0, 0.4.1: v18_project.h, what 0.4.1 itself wrote; pack_v11.c is its packer). It loads as this
 * version: the same size and the same bytes but the version and the STRINGS track's five words (its own STRUM and
 * DIR, engine ids 12 and 13, carried to the track's STRUM TIME, MODE and TAPER); the bank byte for byte until the
 * machine takes it, which changes each pattern's version number and nothing else; every step the four notes it
 * had, its fifth and sixth places empty; every stored CHORD the chord it named; and it plays the events 0.4.1
 * played, STRINGS' own now strummed in the events themselves */
static void test_projfile_v18(void)
{
    static project_t Q;
    static pattern_t x, y;
    static uint8_t pk[GROOVE_UNDO_BYTES];
    uint32_t i, s, t, k, h = 2166136261u, n = 0, l, l2, diff = 0, on5 = 0;
    const uint8_t *b, *a;
    const int16_t *sp;
    memset(&Q, 0, sizeof Q);
    memcpy(&Q, V18_PROJECT, V18_PROJECT_BYTES);
    memmove(Q.bank, Q.name, V18_PROJECT_BYTES - offsetof(project_t, name));
    memset(Q.name, 0, PROJECT_NAME);
    Q.size = sizeof Q;
    CHECK(V18_PROJECT[4] == 18u && !V18_PROJECT[5] && projfile_check(V18_PROJECT, V18_PROJECT_BYTES) == 0);
    fx_reset();
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, V18_PROJECT, V18_PROJECT_BYTES) == 0 && P2.version == PROJECT_VERSION);
    CHECK(P2.size == sizeof P2 && projfile_len(&P2) == V18_PROJECT_BYTES + PROJECT_NAME && project_valid(&P2));
    for (i = 0; i < V18_PROJECT_BYTES + PROJECT_NAME; i++)
        diff += ((const uint8_t *)&P2)[i] != ((const uint8_t *)&Q)[i];
    CHECK(diff == 1u + 6u + 1u);      /* (the version; STRUM 60 and DIR 1 to 0, TIME 30, MODE DOWN, TAPER -35's two bytes;
                                       * 0.5.0's note to core_reload, chain.mig) */
    sp = P2.trk[5].p;
    CHECK(Q.trk[5].engine == ENG_STRINGS && Q.trk[5].p[PID_ENGINE + 12] == 60 && Q.trk[5].p[PID_ENGINE + 13] == 1);
    CHECK(!sp[PID_ENGINE + 12] && !sp[PID_ENGINE + 13] && sp[PID_STRUM + ST_TIME] == 30
          && sp[PID_STRUM + ST_MODE] == STM_DOWN && sp[PID_STRUM + ST_TAPER] == -35 && !sp[PID_STRUM + ST_SHAPE]
          && !sp[PID_STRUM + ST_HUMAN]);
    for (t = 0; t < GROOVE_TRACKS; t++)   /* (no other track has a strum; every NOTES is all six) */
        CHECK(t == 5u || (!P2.trk[t].p[PID_STRUM + ST_TIME] && !P2.trk[t].p[PID_STRUM + ST_TAPER]));
    CHECK(!memcmp(P2.live, Q.live, sizeof Q.live) && !memcmp(P2.bank, Q.bank, sizeof Q.bank)
          && !memcmp(P2.bank_len, Q.bank_len, sizeof Q.bank_len) && !memcmp(P2.ks, Q.ks, sizeof Q.ks));
    /* the stored chords: the ids mean what they did (MIN9 is now the full five notes: NOTES 6 plays them all) */
    CHECK(P2.live[2].chord == CHD_MIN9 && live_voicing(&P2.live[2]) == CV_SPREAD && live_notes(&P2.live[2]) == 6u
          && P2.live[2].invert == 1 && P2.live[3].chord == CHD_9TH && P2.live[3].arp == LA_LATCH
          && P2.live[5].chord == CHD_OCT && live_voicing(&P2.live[5]) == CV_DROP);
    /* the machine takes it: each pattern's bytes as they were but for the number, its sounds behind them untouched */
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(!F_core.legacy && fx_bank_old(&F_prj) == 0u);
    for (i = 0; i < 3u; i++) {
        a = project_bank_get(&Q, i, &l);
        b = project_bank_get(&F_prj, i, &l2);
        CHECK(l == l2 && l > 4u && a[2] == 11u && b[2] == PATTERN_VERSION && !memcmp(a, b, 2)
              && !memcmp(a + 3, b + 3, l - 3u));
        b = sset_bank_pattern(&F_prj, i, &l2);
        CHECK(pattern_unpack(&x, b, l2) == 0 && pattern_unpack(&y, a, l2) == 0 && !memcmp(&x, &y, sizeof x));
        CHECK(fx_pattern_v11(&x, pk, sizeof pk) == l2 && !memcmp(pk, a, l2));   /* (0.4.1's packer's very bytes) */
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (s = 0; s < GROOVE_MAX_STEPS; s++)
                CHECK(x.note[t][s][4] == GROOVE_NOTE_NONE && x.note[t][s][5] == GROOVE_NOTE_NONE);
        if (!i) {                     /* (the steps as entered: a four, a gap, a single note) */
            static const uint8_t FOUR[6] = {60, 64, 67, 71, 0xFF, 0xFF}, GAP[6] = {57, 0xFF, 64, 0xFF, 0xFF, 0xFF};
            static const uint8_t ONE[6] = {62, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            CHECK(!memcmp(x.note[2][0], FOUR, 6) && !memcmp(x.note[2][6], GAP, 6) && !memcmp(x.note[2][8], ONE, 6));
            CHECK(step_ratchet(&x.mel[2][10]) == 3u && x.mel[2][12].arp == ARP_MAKE(ARP_UPDOWN, 3));
            CHECK(pattern_lock_find(&x, 3, 8, PID_FILTER) >= 0 && pattern_lock_find(&x, 3, 8, PID_PITCH) >= 0);
        }
    }
    /* it plays what 0.4.1 played: A1's notes on every lane but STRINGS', frame for frame; STRINGS' chords now leave
     * the sequencer strummed, high note first, 60 ms from the first to the fourth */
    fx_play();
    for (i = 0; i < 400u; i++) {
        fx_run(256, 256);
        core_poll(&F_core);
    }
    for (i = 0; i < F_nev; i++) {
        const fx_ev_t *e = &F_ev[i];
        uint32_t w[5] = {e->t, e->e.type, e->e.lane, e->e.note, e->e.vel};
        if (e->e.type != EV_NOTE_ON && e->e.type != EV_NOTE_OFF)
            continue;
        if (e->e.lane == 5u) {
            static const uint8_t HI[4] = {60, 57, 52, 45};
            static const uint8_t VEL[4] = {100, 93, 86, 79};   /* (TAPER -35: 7 % a string, as the engine had it) */
            if (e->e.type == EV_NOTE_ON && on5 < 4u) {
                CHECK(e->e.note == HI[on5] && e->e.vel == VEL[on5]);
                CHECK_NEAR((int32_t)e->t, (int32_t)on5 * 2647 / 3, 2);
                on5++;
            }
            continue;
        }
        for (k = 0; k < 5u; k++)
            h = (h ^ w[k]) * 16777619u;
        n++;
    }
    CHECK(n == V18_EVENTS && h == V18_EVHASH && on5 == 4u);
    fx_play();
    fx_run(512, 256);
    /* A2's own sounds carry their own STRUM when the pattern is taken (30 ms ALT), A3's none (a DIR with no STRUM
     * never sounded); then back on A1, its 60 ms */
    CHECK(core_pick_pattern(&F_core, 1) == 0 && F_prj.bpm == 96u);
    sp = F_prj.trk[5].p;
    CHECK(sp[PID_STRUM + ST_TIME] == 15 && sp[PID_STRUM + ST_MODE] == STM_ALT && sp[PID_STRUM + ST_TAPER] == -35
          && !sp[PID_ENGINE + 12] && !sp[PID_ENGINE + 13]);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && F_prj.bpm == 120u);
    CHECK(!sp[PID_STRUM + ST_TIME] && !sp[PID_STRUM + ST_MODE] && !sp[PID_STRUM + ST_TAPER] && !sp[PID_ENGINE + 12]
          && !sp[PID_ENGINE + 13]);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && sp[PID_STRUM + ST_TIME] == 30 && sp[PID_STRUM + ST_MODE] == STM_DOWN);
    /* saved again it is this version's, which reads back the same; older firmware refuses it, as this one a later */
    CHECK(core_commit(&F_core) == 0);
    l = projfile_len(&F_prj);
    CHECK(((const uint8_t *)&F_prj)[4] == PROJECT_VERSION && projfile_read(&Q, (const uint8_t *)&F_prj, l) == 0);
    CHECK(!memcmp(&Q, &F_prj, l));
    Q.version = PROJECT_VERSION + 1u;
    CHECK(projfile_check((const uint8_t *)&Q, l) == -2);
    fx_reset();
}

/* versions 2 to 9 (8 tracks, 16 patterns): a busy project as version 9's blob (fixture.c fx_project_v9: its patterns
 * in PATTERN_VERSION 4's bytes) and, cut down, as each older version's; each loads as this version's: tracks 1-8 and
 * patterns 1-16 as they were (the kit lanes and a kit lane's lock moved up 4, DUCK's kit SOURCE too), tracks 9-12 new
 * and empty, patterns 17-64 empty, every missing field's defaults */
static void test_projfile_old(uint32_t len10)
{
    static uint8_t b9[sizeof(project_v9_t)], bv[sizeof(project_v9_t)];
    static project_t SRC;
    const project_v9_t *q = (const project_v9_t *)(const void *)b9;
    uint32_t n9, i, t, k, kl;
    pattern_t *pt = &F_pat[1];
    (void)len10;
    busy_project();
    kl = project_lane0(&F_prj, 0) + 3u;  /* (a lock on the hats' lane: lane 11 then, 15 now) */
    CHECK(core_lock_set(&F_core, kl, 2, PID_DRUM + 1, -60) == 0);
    core_set_insert(&F_core, 2, 1, FX_DUCK);
    F_prj.trk[2].p[PID_INS2 + 1 + DUCK_SOURCE] = DUCK_SRC_KIT + 1;   /* K1 S2, the snare */
    CHECK(core_commit(&F_core) == 0);
    core_store_mutes(&F_core);
    SRC = F_prj;
    n9 = fx_project_v9(&SRC, b9);
    CHECK(n9 > offsetof(project_v9_t, bank) && q->bank_len[0] > 0u && q->trk[2].p[PID_INS2 + 1 + DUCK_SOURCE] == 10);
    CHECK(projfile_check(b9, n9) == 0 && projfile_check(b9, n9 - 1u) == -1);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, b9, n9) == 0 && P2.version == PROJECT_VERSION && P2.size == sizeof P2);
    CHECK(!memcmp(P2.trk, SRC.trk, 8u * sizeof(track_t)) && !memcmp(P2.ks, SRC.ks, sizeof P2.ks));
    CHECK(!memcmp(P2.live, SRC.live, 8u * sizeof(project_live_t)) && !memcmp(&P2.perf, &SRC.perf, sizeof P2.perf));
    CHECK(P2.mute == SRC.mute && P2.solo == SRC.solo && P2.seed == SRC.seed && P2.bpm == 93u && P2.mutes == MM_PROJECT && P2.scope == SCOPE_TRACK);
    CHECK(P2.trk[8].engine == ENG_ORGAN && P2.trk[9].engine == ENG_MALLETS && P2.trk[10].engine == ENG_TEXTURE);
    CHECK(P2.trk[11].engine == ENG_MIDI && P2.trk[11].chan == 11u && P2.trk[9].p[PID_VOL] == 62);
    for (t = 8; t < GROOVE_TRACKS; t++)
        CHECK(P2.live[t].chord == CHD_OFF && P2.live[t].arp == LA_OFF && !P2.trk[t].kit22);
    for (i = 16; i < GROOVE_PATTERNS; i++)
        CHECK(P2.bank_len[i] == 0u);
    CHECK(project_valid(&P2) && P2.trk[2].p[PID_INS2 + 1 + DUCK_SOURCE] == DUCK_SRC_KIT + 1);
    for (i = 0; i < 16u; i++) {       /* every pattern as it was (its version 4 bytes unpacked) */
        uint32_t l1, l2, l, st;
        const uint8_t *a = sset_bank_pattern(&SRC, i, &l1), *b = project_bank_get(&P2, i, &l2);
        static pattern_t x, y;
        CHECK(pattern_unpack(&x, a, l1) == 0 && pattern_unpack(&y, b, l2) == 0 && (!l1 || b[2] == 4u));
        CHECK(x.nlock == y.nlock && !memcmp(x.lock, y.lock, sizeof x.lock) && !memcmp(x.trk, y.trk, sizeof x.trk));
        for (l = 0; l < GROOVE_LANES; l++)
            for (st = 0; st < GROOVE_MAX_STEPS; st++)
                if (memcmp(pattern_step_c(&x, l, st), pattern_step_c(&y, l, st), sizeof(step_t)))
                    break;
        CHECK(!memcmp(x.mel, y.mel, sizeof x.mel) && !memcmp(x.kit, y.kit, sizeof x.kit));
        CHECK(!memcmp(x.note, y.note, sizeof x.note) && !memcmp(x.sfx, y.sfx, sizeof x.sfx));
        if (i == 0u) {
            int li = pattern_lock_find(&y, kl, 2, PID_DRUM + 1);
            CHECK(li >= 0 && lock_value(y.lock[li]) == -60 && (pattern_step_c(&y, project_lane0(&P2, 0) + 1u, 4)->flags
                                                                 & SF_TRIG));   /* the starter snare, the lock */
        }
    }
    /* .. and plays: loaded into the machine, the old pattern 4 comes back, a commit packs it as this version's */
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
    CHECK(core_pick_pattern(&F_core, 3) == 0 && fx_pat()->trk[3].len == 28u && pattern_lock_find(fx_pat(), 3, 5,
                                                                                                  PID_FILTER) >= 0);
    CHECK(core_pick_pattern(&F_core, 40) == 0 && core_commit(&F_core) == 0 && F_prj.bank_len[3] > 0u);
    {
        uint32_t l3;
        CHECK(project_bank_get(&F_prj, 3, &l3)[2] == PATTERN_VERSION);
    }
    /* version 8: the same size as 9; the punch-ins whose knobs changed back to their defaults; KEYS PIANO */
    {
        uint8_t dv[FXP_NPAR];
        memcpy(bv, b9, n9);
        ((project_v9_t *)(void *)bv)->version = 8u;
        ((project_v9_t *)(void *)bv)->pin[FXP_SWEEPLP][0] = 3u;
        ((project_v9_t *)(void *)bv)->pin[FXP_ROLL][2] = 7u;
        CHECK(projfile_read(&P2, bv, n9) == 0 && P2.version == PROJECT_VERSION && P2.perf.keys == KK_PIANO);
        fxp_defaults(FXP_SWEEPLP, dv);
        CHECK(P2.pin[FXP_SWEEPLP][0] == dv[0] && P2.pin[FXP_ROLL][2] == 7u);
    }
    {
        /* version 7 and 6: no punch-in values, 128 bytes (6: BEND RANGE's byte spare: 2); 5: no project_live_t
         * either, 192; 4: no project_perf_t either, 204; 3: no project_lofi_t either, 208; 2: no project_rec_t
         * either, 212 (version 9's layout up to the first field a version lacks, the rest that many bytes earlier) */
        static const uint32_t VER[6] = {2u, 3u, 4u, 5u, 6u, 7u}, GAP[6] = {212u, 208u, 204u, 192u, 128u, 128u};
        uint32_t v, qq;
        uint8_t dv[FXP_NPAR];
        for (v = 0; v < 6u; v++)
            for (qq = 0; qq < (VER[v] == 2u ? 2u : 1u); qq++) {
                uint32_t at = (uint32_t)offsetof(project_v9_t, bank_len) - GAP[v], sz = 27492u - GAP[v];
                memcpy(bv, b9, at);
                memcpy(bv + at, b9 + at + GAP[v], n9 - at - GAP[v]);
                bv[offsetof(project_v9_t, version)] = (uint8_t)VER[v], bv[offsetof(project_v9_t, version) + 1u] = 0;
                bv[offsetof(project_v9_t, size)] = (uint8_t)(sz & 255u);
                bv[offsetof(project_v9_t, size) + 1u] = (uint8_t)(sz >> 8);
                if (VER[v] == 2u)
                    bv[offsetof(project_v9_t, quant)] = (uint8_t)qq;
                if (VER[v] == 6u)
                    bv[offsetof(project_v9_t, bend)] = 0u;
                CHECK(projfile_check(bv, n9 - GAP[v]) == 0 && projfile_check(bv, n9) == -1);
                memset(&P2, 0x5A, sizeof P2);
                CHECK(projfile_read(&P2, bv, n9 - GAP[v]) == 0);
                CHECK(P2.version == PROJECT_VERSION && P2.size == sizeof P2);
                if (VER[v] == 2u) {
                    CHECK(P2.quant == (qq ? QG_16 : QG_OFF));
                    CHECK(P2.rec.qstr == 100u && P2.rec.count_in == CI_1BAR && P2.rec.click == CK_REC);
                } else {
                    CHECK(P2.rec.qstr == SRC.rec.qstr && P2.rec.click == SRC.rec.click && P2.quant == SRC.quant);
                }
                if (VER[v] <= 3u)
                    CHECK(P2.lofi.rate == LR_44 && P2.lofi.grit == LG_CLEAN && !P2.lofi.swtype && !P2.lofi.rsv);
                else
                    CHECK(P2.lofi.rate == SRC.lofi.rate && P2.lofi.grit == SRC.lofi.grit);
                CHECK(P2.bend == PROJECT_BEND_DEFAULT);
                for (t = 0; t < FXP_COUNT; t++) {   /* the punch-ins' values: their defaults */
                    fxp_defaults(t, dv);
                    for (k = 0; k < FXP_NPAR; k++)
                        CHECK(P2.pin[t][k] == dv[k]);
                }
                if (VER[v] <= 4u) {
                    CHECK(!P2.perf.kmute[0] && !P2.perf.kmute[1] && !P2.perf.ksolo[0] && !P2.perf.ksolo[1]);
                    CHECK(P2.perf.mute_tm == MT_NOW && P2.perf.key_vel == KV_ON && P2.perf.key_lvl == 127u);
                } else {
                    CHECK(!memcmp(&P2.perf, &SRC.perf, sizeof P2.perf));
                }
                for (t = 0; t < GROOVE_TRACKS && VER[v] <= 5u; t++)
                    CHECK(P2.live[t].chord == CHD_OFF && P2.live[t].arp == LA_OFF && P2.live[t].mode == ARP_UP
                          && P2.live[t].rate == AR_16 && P2.live[t].oct == 1u && P2.live[t].gate == LIVE_GATE_DEFAULT
                          && P2.live[t].voicing == CV_CLOSE && !P2.live[t].invert);
                CHECK(!memcmp(P2.trk, SRC.trk, 8u * sizeof(track_t)) && !memcmp(P2.ks, SRC.ks, sizeof P2.ks));
                CHECK(!memcmp(&P2.fx, &SRC.fx, sizeof P2.fx) && P2.bpm == SRC.bpm && P2.trk[8].engine == ENG_ORGAN);
                CHECK(P2.mute == SRC.mute && P2.solo == SRC.solo && P2.seed == SRC.seed);
                CHECK(!memcmp(P2.bank_len, q->bank_len, sizeof q->bank_len) && !P2.bank_len[16]);
                CHECK(!memcmp(P2.bank, q->bank, n9 - offsetof(project_v9_t, bank)));
                bv[offsetof(project_v9_t, size)]++;   /* that version at another size: refused */
                CHECK(projfile_check(bv, n9 - GAP[v]) == -2);
            }
    }
    /* another version (11, or 1): refused */
    memcpy(bv, b9, n9);
    bv[offsetof(project_v9_t, version)] = 11u;
    CHECK(projfile_check(bv, n9) == -2);
    bv[offsetof(project_v9_t, version)] = 1u;
    CHECK(projfile_check(bv, n9) == -2);
    (void)pt;
    busy_project();
}

/* version 11 (0.2.21 to 0.3.0): this layout, its bank's patterns in PATTERN_VERSION 5's bytes. It loads as it is (the
 * bank as it was), then the machine repacks the bank (core_reload: project_bank_repack): each pattern the same, the
 * bank smaller; a save writes version 12 */
static void test_projfile_v11(void)
{
    static project_t Q, SRC;
    static uint8_t b5[GROOVE_UNDO_BYTES * 2u];
    static pattern_t x, y;
    uint32_t i, n, len, used5, l1, l2;
    SRC = F_prj;
    Q = F_prj;
    for (i = 0; i < GROOVE_PATTERNS; i++)
        Q.bank_len[i] = 0;
    for (i = 0; i < GROOVE_BANK_BYTES; i++)
        Q.bank[i] = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {   /* (every pattern as version 5's bytes) */
        const uint8_t *b = sset_bank_pattern(&SRC, i, &l1);
        if (!l1)
            continue;
        CHECK(pattern_unpack(&x, b, l1) == 0);
        n = fx_pattern_v5(&x, b5, sizeof b5);
        CHECK(n > l1 && project_bank_put(&Q, i, b5, n) == 0);
    }
    Q.version = 11u;
    Q.size = (uint16_t)PROJFILE_V13_BYTES;   /* (sizeof (project_t) then: the 24,576-byte bank) */
    used5 = project_bank_used(&Q);
    len = fx_unnamed(blob, &Q, 11);
    CHECK(projfile_check(blob, len) == 0);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, blob, len) == 0 && P2.version == PROJECT_VERSION);
    CHECK(project_bank_used(&P2) == used5 && P2.bank[2] == 5u);
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
    CHECK(project_bank_used(&F_prj) < used5 && !F_core.legacy);   /* (0.4.0: the project's one set behind them) */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *a = sset_bank_pattern(&SRC, i, &l1), *b = sset_bank_pattern(&F_prj, i, &l2);
        CHECK(l1 == l2 && (!l1 || (b[2] == PATTERN_VERSION && !memcmp(a, b, l1))));
        if (l1) {
            CHECK(pattern_unpack(&x, a, l1) == 0 && pattern_unpack(&y, b5, fx_pattern_v5(&x, b5, sizeof b5)) == 0);
            CHECK(!memcmp(&x, &y, sizeof x));
        }
    }
    CHECK(projfile_len(&F_prj) < len && !memcmp(&F_prj, &SRC, offsetof(project_t, pattern)));
    printf("  store: a version 11 project's bank %u B, repacked %u B\n", used5, project_bank_used(&F_prj));
    memcpy(&F_prj, &SRC, sizeof SRC);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
}

/* version 12 (0.3.1): this layout with SCOPE's byte spare, its bank's patterns in PATTERN_VERSION 6 (7 without the
 * RESET part: pack_v7.c's bytes with the version byte 6). It loads with SCOPE TRACK whatever the spare byte held,
 * every RESET OFF; the bank repacks as this version's, each pattern the same and no bigger */
static void test_projfile_v12(void)
{
    static project_t Q, SRC;
    static pattern_t x, y;
    static uint8_t v6[GROOVE_UNDO_BYTES];
    uint32_t i, len, l1, l2, n = 0;
    SRC = F_prj;
    Q = F_prj;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t l;
        const uint8_t *b = sset_bank_pattern(&SRC, i, &l);
        if (l) {
            CHECK(pattern_unpack(&x, b, l) == 0);
            for (l2 = 0; l2 < GROOVE_TRACKS; l2++)
                CHECK(!x.trk[l2].reset);
            l = fx_pattern_v7(&x, v6, sizeof v6);
            v6[2] = 6u;
            CHECK(l > 0u && project_bank_put(&Q, i, v6, l) == 0);
            n++;
        }
    }
    Q.version = 12u;
    Q.size = (uint16_t)PROJFILE_V13_BYTES;
    Q.scope = 0xA5u;                  /* (spare then: never read) */
    len = fx_unnamed(blob, &Q, 12);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(n > 0u && projfile_read(&P2, blob, len) == 0 && P2.version == PROJECT_VERSION);
    CHECK(P2.scope == SCOPE_TRACK && P2.mutes == MM_PROJECT);
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *a = project_bank_get(&Q, i, &l1), *b = sset_bank_pattern(&F_prj, i, &l2);
        CHECK(l2 <= l1 && (!l1) == (!l2));
        if (l1)
            CHECK(a[2] == 6u && b[2] == PATTERN_VERSION && pattern_unpack(&x, a, l1) == 0
                  && pattern_unpack(&y, b, l2) == 0 && !memcmp(&x, &y, sizeof x));
        a = sset_bank_pattern(&SRC, i, &l1);   /* (.. which is what this version packed in the first place) */
        CHECK(l1 == l2 && !memcmp(a, b, l1));
    }
    Q.version = 13u, Q.scope = SCOPE_COUNT;   /* (13 on: SCOPE is read; out of range: refused) */
    CHECK(projfile_read(&P2, blob, fx_unnamed(blob, &Q, 13)) == -3);
    len = projfile_len(&Q);
    Q.version = PROJECT_VERSION, Q.size = (uint16_t)sizeof Q;
    CHECK(projfile_read(&P2, (const uint8_t *)&Q, len) == -3);
    Q.scope = SCOPE_ALL;
    CHECK(projfile_read(&P2, (const uint8_t *)&Q, len) == 0 && P2.scope == SCOPE_ALL);
    Q.version = 13u;                  /* (a 13 at this version's size, a 14 or this version at 13's: refused) */
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    Q.version = PROJECT_VERSION, Q.size = (uint16_t)PROJFILE_V13_BYTES;
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    Q.version = 14u;
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    memcpy(&F_prj, &SRC, sizeof SRC);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
}

/* version 15 (0.3.6, 0.3.7): this layout, its bank's patterns in PATTERN_VERSION 8 (pack_v8.c: the packer as it
 * was). It loads as it is, every track 1x in 4/4, and the bank repacks as this version's: each pattern the same in
 * the very same bytes but its version byte, so a project never grows by being loaded */
static void test_projfile_v15(void)
{
    static project_t Q, SRC;
    static pattern_t x, y;
    static uint8_t v8[GROOVE_UNDO_BYTES];
    uint32_t i, len, l1, l2, n = 0, t;
    SRC = F_prj;
    Q = F_prj;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t l;
        const uint8_t *b = sset_bank_pattern(&SRC, i, &l);
        if (l) {
            CHECK(pattern_unpack(&x, b, l) == 0);
            l = fx_pattern_v8(&x, v8, sizeof v8);
            CHECK(l > 0u && v8[2] == 8u && project_bank_put(&Q, i, v8, l) == 0);
            n++;
        }
    }
    Q.version = 15u;
    len = fx_unnamed(blob, &Q, 15);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(n > 0u && projfile_check(blob, len) == 0);
    CHECK(projfile_read(&P2, blob, len) == 0 && P2.version == PROJECT_VERSION);
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u && plain_used(&F_prj) == project_bank_used(&Q) && !F_core.legacy);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *a = project_bank_get(&Q, i, &l1), *b = sset_bank_pattern(&F_prj, i, &l2);
        CHECK(l1 == l2);
        if (!l1)
            continue;
        CHECK(a[2] == 8u && b[2] == PATTERN_VERSION && !memcmp(a + 3, b + 3, l1 - 3u));
        CHECK(pattern_unpack(&x, a, l1) == 0 && pattern_unpack(&y, b, l2) == 0 && !memcmp(&x, &y, sizeof x));
        CHECK(pattern_sig_plain(&y));
        for (t = 0; t < GROOVE_TRACKS; t++)
            CHECK(y.trk[t].speed == SPD_1);
    }
    Q.version = 15u, Q.size = (uint16_t)(sizeof Q - 1u);   /* (a 15 of another size: refused) */
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    Q.version = PROJECT_VERSION + 1u, Q.size = (uint16_t)sizeof Q;   /* (a later version: refused, as 0.3.7 refuses
                                                                     * this one) */
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    memcpy(&F_prj, &SRC, sizeof SRC);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);
}

/* version 16 (0.3.8): this layout with the MUTES byte spare, its bank's patterns in PATTERN_VERSION 9 (pack_v9.c: the
 * packer as it was). It loads as it is with MUTES PROJECT whatever the spare byte held, no pattern with mutes of its
 * own, the bank repacked in the very same bytes but each pattern's version byte, and it plays as it did: the saved
 * mutes and solos, the same notes on the same frames as the project it was made from. A save of it differs from
 * 0.3.8's file in the two version numbers only; 0.3.8 refuses that file as this build refuses the next version's */
static void test_projfile_v16(void)
{
    static project_t Q, SRC;
    static pattern_t x, y;
    static uint8_t v9[GROOVE_UNDO_BYTES];
    static fx_ev_t ref[FX_EVS];
    static project_t KEEP;
    uint32_t i, len, l1, l2, n = 0, nref, pass;
    KEEP = F_prj;
    busy_project();
    core_pick_pattern(&F_core, 0);
    core_set_speed(&F_core, 2, SPD_2);            /* (what 0.3.8 added: in version 9's bytes) */
    core_set_sig(&F_core, 7, SIG_8);
    F_core.seq.want[SM_SOLO] = F_core.seq.want[SM_KSOLO] = 0;   /* (more than the one soloed sound to hear) */
    CHECK(core_commit(&F_core) == 0);
    core_store_mutes(&F_core);
    SRC = F_prj;
    Q = F_prj;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t l;
        const uint8_t *b = sset_bank_pattern(&SRC, i, &l);
        if (l) {
            CHECK(pattern_unpack(&x, b, l) == 0 && !x.mute && !x.kmute[0] && !x.kmute[1]);
            l = fx_pattern_v9(&x, v9, sizeof v9);
            CHECK(l > 0u && v9[2] == 9u && project_bank_put(&Q, i, v9, l) == 0);
            n++;
        }
    }
    Q.version = 16u;
    Q.mutes = 1;                                  /* (the spare byte, with something in it) */
    len = fx_unnamed(blob, &Q, 16);
    CHECK(n > 1u && len < projfile_len(&SRC) && SRC.mute == 0x22u && SRC.mutes == MM_PROJECT);   /* (0.4.0: this
                                       * version's has each pattern's sounds behind it) */
    for (pass = 0, nref = 0; pass < 2u; pass++) { /* the project itself, then its version 16 file */
        fx_reset();
        memset(&P2, 0x5A, sizeof P2);
        if (pass)
            CHECK(projfile_check(blob, len) == 0);
        CHECK(projfile_read(&P2, pass ? blob : (const uint8_t *)&SRC, pass ? len : projfile_len(&SRC)) == 0
              && P2.version == PROJECT_VERSION);
        CHECK(P2.mutes == MM_PROJECT);
        memcpy(&F_prj, &P2, sizeof P2);
        core_reload(&F_core);
        CHECK(F_core.seq.want[SM_MUTE] == 0x22u && !F_core.seq.want[SM_SOLO] && F_core.seq.want[SM_KMUTE] == 0x405u);
        fx_play();
        for (i = 0; i < 300u; i++) {
            fx_run(256, 256);
            core_poll(&F_core);
        }
        CHECK(fx_count(EV_NOTE_ON, -1) > 20u && F_nev < FX_EVS && F_core.seq.shown[SM_MUTE] == 0x22u);
        if (!pass) {
            nref = F_nev;
            memcpy(ref, F_ev, nref * sizeof ref[0]);
        } else {
            CHECK(F_nev == nref && !memcmp(ref, F_ev, nref * sizeof ref[0]));
        }
        fx_play();
        fx_run(512, 256);
    }
    CHECK(fx_bank_old(&F_prj) == 0u && plain_used(&F_prj) == project_bank_used(&Q) && !F_core.legacy);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *a = project_bank_get(&Q, i, &l1), *b = sset_bank_pattern(&F_prj, i, &l2);
        CHECK(l1 == l2);
        if (!l1)
            continue;
        CHECK(a[2] == 9u && b[2] == PATTERN_VERSION && !memcmp(a + 3, b + 3, l1 - 3u));
        CHECK(pattern_unpack(&x, a, l1) == 0 && pattern_unpack(&y, b, l2) == 0 && !memcmp(&x, &y, sizeof x));
        CHECK(!y.mute && !y.kmute[0] && !y.kmute[1]);
    }
    /* saved again: 0.3.8's bytes but for the version (the project's, each pattern's) and the spare byte it ignored */
    CHECK(core_commit(&F_core) == 0);
    core_store_mutes(&F_core);
    /* (0.4.0: each pattern's bytes are still those, as checked above; behind them now its sounds) */
    CHECK(plain_used(&F_prj) == project_bank_used(&Q) && F_prj.version == PROJECT_VERSION && F_prj.mutes == MM_PROJECT);
    Q.version = 16u, Q.size = (uint16_t)(sizeof Q - 1u);   /* (a 16 of another size: refused) */
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    Q.version = PROJECT_VERSION + 1u, Q.size = (uint16_t)sizeof Q;   /* (a later version: refused, as 0.3.8 refuses
                                                                     * this one) */
    CHECK(projfile_check((const uint8_t *)&Q, len) == -2);
    memcpy(&F_prj, &KEEP, sizeof KEEP);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);
}

static void test_projfile(void)
{
    uint32_t len, len2, i;
    const pattern_t *p;
    /* the layout of PROJECT_VERSION 17 (14's to 16's; 11's to 13's with a 40,000-byte bank; 13: SCOPE in the spare
     * byte, 17: MUTES in the one after it): bump the version (seq/project.h) when any of these move */
    CHECK(PROJECT_VERSION == 25u && sizeof(project_t) == PROJECT_BYTES && PROJECT_BYTES == 44004u);
    CHECK(GROOVE_BANK_BYTES == 40000u && PROJFILE_V13_BANK == 24576u && PROJFILE_V13_BYTES == 28572u);
    CHECK(PROJECT_BYTES - PROJECT_NAME - GROOVE_BANK_BYTES == PROJFILE_V13_BYTES - PROJFILE_V13_BANK);   /* (the same head) */
    CHECK(offsetof(project_t, scope) == 22u && offsetof(project_t, mutes) == 23u);   /* (13: SCOPE; 17: MUTES) */
    CHECK(offsetof(pattern_t, mute) == 6u && offsetof(pattern_t, kmute) == 8u && offsetof(pattern_t, trk) == 12u);
    CHECK(offsetof(project_t, bend) == 17u && offsetof(project_t, solo) == 20u && offsetof(track_t, kit22) == 5u);
    CHECK(offsetof(project_t, version) == 4u && offsetof(project_t, size) == 6u && offsetof(project_t, bpm) == 8u);
    CHECK(offsetof(project_t, swing) == 10u && offsetof(project_t, pattern) == 16u && offsetof(project_t, mute) == 18u);
    CHECK(offsetof(project_t, seed) == 24u && offsetof(project_t, trk) == 28u && sizeof(track_t) == 232u);
    CHECK(offsetof(project_t, ks) == 2812u && sizeof(ksound_t) == 32u && offsetof(project_t, fx) == 3516u);
    CHECK(sizeof(project_fx_t) == 88u && offsetof(project_t, rec) == 3604u && sizeof(project_rec_t) == 4u);
    CHECK(offsetof(project_t, lofi) == 3608u && sizeof(project_lofi_t) == 4u);
    CHECK(offsetof(project_t, perf) == 3612u && sizeof(project_perf_t) == 12u);
    CHECK(offsetof(project_t, live) == 3624u && sizeof(project_live_t) == 8u);
    CHECK(offsetof(project_t, pin) == 3720u && sizeof F_prj.pin == 128u);
    CHECK(offsetof(project_t, quant) == 15u && offsetof(project_t, bank_len) == 3848u);
    CHECK(offsetof(project_t, chain) == 3976u && sizeof(project_chain_t) == 20u);   /* (11: where 10's bank began) */
    CHECK(offsetof(project_t, name) == 3996u && offsetof(project_t, bank) == 4004u && PROJFILE_HEAD_BYTES == 4004u);
    /* .. and version 9's, frozen (projfile.h project_v9_t: what versions 2 to 9 are read as) */
    CHECK(sizeof(project_v9_t) == 27492u && offsetof(project_v9_t, trk) == 24u && offsetof(project_v9_t, ks) == 1880u);
    CHECK(offsetof(project_v9_t, live) == 2692u && offsetof(project_v9_t, bank_len) == 2884u);
    CHECK(offsetof(project_v9_t, bank) == 2916u && offsetof(project_v9_t, mute) == 17u);

    /* The new type occupies an ordinary persisted slot, including its values in the pattern's sound set. */
    fx_reset();
    CHECK(core_set_insert(&F_core, 0, 1, FX_CODEC) == 0);
    CHECK(core_set_insert(&F_core, GROOVE_TRACKS, 0, FX_CODEC) == 0);
    F_prj.trk[0].p[PID_INS2 + 1 + CX_GLITCH] = 29;
    F_prj.fx.mins[0][1 + CX_MIX] = 54;
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    CHECK(projfile_read(&P2, (const uint8_t *)&F_prj, len) == 0);
    CHECK(P2.trk[0].p[PID_INS2] == FX_CODEC && P2.trk[0].p[PID_INS2 + 1 + CX_GLITCH] == 29);
    CHECK(P2.fx.mins[0][0] == FX_CODEC && P2.fx.mins[0][1 + CX_MIX] == 54);
    CHECK(!memcmp(&P2, &F_prj, len));

    busy_project();
    len = projfile_len(&F_prj);
    CHECK(len == sizeof(project_t) - GROOVE_BANK_BYTES + project_bank_used(&F_prj) && len < PROJFILE_MAX);
    CHECK(projfile_check((const uint8_t *)&F_prj, len) == 0);
    /* through the slot store and back: byte for byte */
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    CHECK(jstore_save(&S, 3, &F_prj, len) == 0);
    prj_store();
    CHECK(jstore_size(&S, 3) == (int)len);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, jstore_data(&S, 3), len) == 0);
    len2 = projfile_len(&P2);
    CHECK(len2 == len && !memcmp(&P2, &F_prj, len));
    for (i = len; i < sizeof P2; i++)     /* the bank's tail is zeroed, not left over */
        if (((uint8_t *)&P2)[i])
            break;
    CHECK(i == sizeof P2);
    /* and it plays back: the copy loaded into the machine has the beat, the locks, the mutes */
    memcpy(blob, &F_prj, len);
    fx_reset();
    CHECK(projfile_read(&F_prj, blob, len) == 0);
    core_reload(&F_core);
    CHECK(fx_bank_old(&F_prj) == 0u);   /* (a load leaves no pattern in an older version) */
    p = fx_pat();
    CHECK(F_prj.bpm == 93 && F_core.seq.want[SM_MUTE] == 0x22 && F_core.seq.want[SM_SOLO] == 0x01);
    CHECK(F_core.seq.want[SM_KMUTE] == 0x405 && F_core.seq.on[SM_KMUTE] == 0x405 && F_core.seq.shown[SM_KSOLO] == 2u);
    CHECK(F_prj.perf.mute_tm == MT_BAR && F_prj.perf.key_vel == KV_FIXED && F_prj.perf.key_lvl == 90u);
    CHECK(pattern_step_c(p, project_lane0(&F_prj, 0) + 1u, 4)->flags & SF_TRIG);   /* the starter snare */
    CHECK(project_base(&F_prj, 1, 0, PID_ENGINE + 3) == 77 && project_base(&F_prj, 0, 3, PID_DRUM + 1) == 40);
    CHECK(core_pick_pattern(&F_core, 3) == 0);
    p = fx_pat();
    CHECK(p->trk[3].len == 28u && (pattern_step_c(p, 3, 3)->flags & SF_TRIG)
          && pattern_lock_find(p, 3, 5, PID_FILTER) >= 0);
    /* (0.4.0: pattern 4 has its own sounds, the defaults; back on the first, the project is the bytes it was) */
    CHECK(F_prj.bpm == GROOVE_BPM_DEFAULT && project_base(&F_prj, 1, 0, PID_ENGINE + 3) != 77);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bpm == 93 && project_base(&F_prj, 1, 0, PID_ENGINE + 3) == 77);
    CHECK(core_commit(&F_core) == 0 && projfile_len(&F_prj) == len);
    memcpy(blob2, &F_prj, len);
    CHECK(!memcmp(blob, blob2, len));

    /* refused: another version, another size, a wrong length, not a project; out of range loads nothing usable */
    memcpy(blob2, blob, len);
    blob2[offsetof(project_t, version)]++;
    CHECK(projfile_check(blob2, len) == -2 && projfile_read(&P2, blob2, len) == -2);
    memcpy(blob2, blob, len);
    blob2[offsetof(project_t, size)]++;
    CHECK(projfile_check(blob2, len) == -2);
    CHECK(projfile_check(blob, len - 1u) == -1 && projfile_check(blob, 3) == -1 && projfile_check(0, len) == -1);
    memcpy(blob2, blob, len);
    blob2[0] ^= 1u;
    CHECK(projfile_check(blob2, len) == -1);
    memcpy(blob2, blob, len);
    blob2[offsetof(project_t, bank_len)] ^= 1u;   /* the bank's lengths no longer add up to the bytes */
    CHECK(projfile_check(blob2, len) == -1);
    memcpy(blob2, blob, len);
    blob2[offsetof(project_t, bpm)] = 0xFF, blob2[offsetof(project_t, bpm) + 1u] = 0x7F;
    CHECK(projfile_read(&P2, blob2, len) == -3);
    memcpy(blob2, blob, len);
    blob2[offsetof(project_t, trk) + offsetof(track_t, engine)] = 99;
    CHECK(projfile_read(&P2, blob2, len) == -3);
    /* this version's own fields round-trip */
    F_prj.live[3].chord = CHD_MIN7, F_prj.live[3].arp = LA_LATCH;
    F_prj.bend = 12u;
    F_prj.pin[FXP_ROLL][2] = 7u, F_prj.pin[FXP_GRAIN][1] = 99u;
    memcpy(blob2, &F_prj, len);
    CHECK(projfile_read(&P2, blob2, len) == 0 && P2.live[3].chord == CHD_MIN7 && P2.live[3].arp == LA_LATCH);
    CHECK(P2.bend == 12u && P2.pin[FXP_ROLL][2] == 7u && P2.pin[FXP_GRAIN][1] == 99u);
    /* a punch-in value past its range: its default */
    F_prj.pin[FXP_STUTTER][0] = 200u;
    memcpy(blob2, &F_prj, len);
    CHECK(projfile_read(&P2, blob2, len) == 0 && P2.pin[FXP_STUTTER][0] == 2u);
    F_prj.pin[FXP_STUTTER][0] = 2u;
    F_prj.perf.keys = KK_SCALE;
    memcpy(blob2, &F_prj, len);
    CHECK(projfile_read(&P2, blob2, len) == 0 && P2.perf.keys == KK_SCALE);
    F_prj.perf.keys = KK_PIANO;
    test_projfile_v11();
    test_projfile_v12();
    test_projfile_v15();
    test_projfile_v16();
    test_projfile_v17();
    test_projfile_v18();
    test_projfile_old(len);
    /* a value past its parameter's range comes back clamped */
    B2 = F_prj;
    len = projfile_len(&B2);
    B2.trk[2].p[PID_FILTER] = 5000;
    CHECK(projfile_read(&P2, blob2, len) == 0 && P2.trk[2].p[PID_FILTER] == 127);
}

/* a RESTORE frame from the computer's side (docs/REMOTE.md § Backup and restore), as app_sysex has it (no F0 / F7) */
static uint32_t rx_frame(uint8_t *f, uint32_t op, const uint8_t *data, uint32_t n, uint32_t a, uint32_t b)
{
    uint32_t k = 5;
    f[0] = RG_ID0, f[1] = RG_ID1, f[2] = RG_ID2, f[3] = RG_RESTORE, f[4] = (uint8_t)op;
    if (op == XF_HEAD) {
        f[k++] = (uint8_t)a;          /* the slot */
        xf_put35(f + k, n);
        xf_put35(f + k + 5u, b);      /* the CRC */
        k += 10u;
    } else if (op == XF_DATA) {
        xf_put35(f + k, a);           /* the offset */
        k += 5u;
        k += xf_pack7(data, n, f + k);
    }
    return k;
}

/* the 7-bit packing, a dump's frames read back whole, and a restore streamed into a slot: refused while playing, out of
 * order, with a wrong CRC or another version's bytes; cut off anywhere before its commit (and across a reboot) the
 * slot's old copy stays current; whole, the new copy loads as the project it was */
static void test_xfer(void)
{
    static uint8_t got[PROJFILE_MAX], fr[XF_FRAME_MAX], in[600], old[3000];
    uint8_t t8[256], u8[256];
    char ans[RG_TEXT_MAX + 1u];
    xf_dump_t d;
    xf_rx_t rx;
    uint32_t len, i, n, k, crc, frames = 0, glen = 0, gcrc = 0, ecrc = 0;
    int m;
    for (i = 0; i < 256u; i++)
        t8[i] = (uint8_t)(255u - i * 3u);
    for (n = 0; n <= 20u; n++) {      /* every group length round trips; the packed bytes are 7-bit */
        k = xf_pack7(t8, n, in);
        CHECK(k == xf_packed_len(n));
        for (i = 0; i < k; i++)
            CHECK(in[i] < 0x80u);
        m = xf_unpack7(in, k, u8, sizeof u8);
        CHECK(m == (int)n && !memcmp(u8, t8, n));
    }
    CHECK(xf_unpack7(in, 1, u8, sizeof u8) == -1);   /* (a lone top-bits byte) */
    xf_put35(in, 0xDEADBEEFu);
    CHECK(xf_get35(in) == 0xDEADBEEFu && in[4] < 0x80u);
    /* a dump of a busy project: every frame 7-bit and within XF_FRAME_MAX, the bytes and the CRC back as they were */
    busy_project();
    len = projfile_len(&F_prj);
    xf_dump_start(&d, (const uint8_t *)&F_prj, len, XF_CURRENT);
    while ((n = xf_dump_next(&d, fr)) != 0) {
        CHECK(n <= XF_FRAME_MAX && fr[0] == 0xF0u && fr[n - 1u] == 0xF7u && fr[4] == RG_DUMP);
        for (i = 1; i + 1u < n; i++)
            CHECK(fr[i] < 0x80u);
        if (fr[5] == XF_HEAD) {
            CHECK(fr[6] == XF_CURRENT && n == 18u);
            glen = xf_get35(fr + 7);
            gcrc = xf_get35(fr + 12);
        } else if (fr[5] == XF_DATA) {
            uint32_t off = xf_get35(fr + 6);
            m = xf_unpack7(fr + 11, n - 12u, got + off, sizeof got - off);
            CHECK(m > 0 && m <= (int)XF_CHUNK);
        } else {
            ecrc = xf_get35(fr + 6);
        }
        frames++;
    }
    CHECK(glen == len && gcrc == ecrc && gcrc == jstore_crc32(0, (const uint8_t *)&F_prj, len));
    CHECK(!memcmp(got, &F_prj, len) && frames == 2u + (len + XF_CHUNK - 1u) / XF_CHUNK && !xf_dump_busy(&d));
    /* the slot's old copy: the starter project */
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    for (i = 0; i < sizeof old; i++)
        old[i] = (uint8_t)(i * 3u);
    CHECK(jstore_save(&S, 2, old, sizeof old) == 0);
    crc = jstore_crc32(0, (const uint8_t *)&F_prj, len);
    memset(&rx, 0, sizeof rx);
    n = rx_frame(in, XF_HEAD, 0, len, 2, crc);
    CHECK(xf_restore(&rx, &S, in, n, 1, ans) == 0 && !strcmp(ans, "restore: stop first") && !rx.on);
    n = rx_frame(in, XF_HEAD, 0, len, FMAP_PRJ_SLOTS, crc);
    CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strcmp(ans, "restore: no slot 5"));
    n = rx_frame(in, XF_DATA, (const uint8_t *)&F_prj, 100, 0, 0);
    CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strcmp(ans, "restore: not begun"));
    /* cut off after each third of the pieces: a reboot (the scan) finds the old copy */
    for (k = 0; k < 3u; k++) {
        uint32_t off = 0, stop = len * k / 3u;
        memset(&rx, 0, sizeof rx);
        n = rx_frame(in, XF_HEAD, 0, len, 2, crc);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strncmp(ans, "restore: ready", 14) && rx.on);
        while (off < stop) {
            uint32_t c = len - off < XF_RX_MAX ? len - off : XF_RX_MAX;
            n = rx_frame(in, XF_DATA, (const uint8_t *)&F_prj + off, c, off, 0);
            CHECK(n <= 638u && xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strncmp(ans, "restore: got", 12));
            off += c;
        }
        if (k == 2u) {                /* (and the commit too early: refused) */
            n = rx_frame(in, XF_END, 0, 0, 0, 0);
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strcmp(ans, "restore: short"));
        }
        prj_store();
        CHECK(jstore_size(&S, 2) == (int)sizeof old && !memcmp(jstore_data(&S, 2), old, sizeof old));
    }
    /* a piece out of order: dropped; a wrong CRC, unknown version or invalid pattern index with a valid CRC */
    for (k = 0; k < 4u; k++) {
        uint32_t off = 0;
        uint8_t *b = (uint8_t *)&B2;
        memcpy(b, &F_prj, len);
        if (k == 2u)
            b[offsetof(project_t, version)] = 99u;
        if (k == 3u)
            b[offsetof(project_t, pattern)] = GROOVE_PATTERNS;
        memset(&rx, 0, sizeof rx);
        n = rx_frame(in, XF_HEAD, 0, len, 2, k == 1u ? crc ^ 4u : jstore_crc32(0, b, len));
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && rx.on);
        if (!k) {
            n = rx_frame(in, XF_DATA, b + 10, 50, 10, 0);
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strcmp(ans, "restore: out of order") && !rx.on);
            continue;
        }
        while (off < len) {
            uint32_t c = len - off < XF_RX_MAX ? len - off : XF_RX_MAX;
            n = rx_frame(in, XF_DATA, b + off, c, off, 0);
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
            off += c;
        }
        n = rx_frame(in, XF_END, 0, 0, 0, 0);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
        CHECK(!strcmp(ans, k == 1u ? "restore: bad crc" : k == 2u ? "restore: other version" : "restore: not a project"));
        CHECK(jstore_size(&S, 2) == (int)sizeof old && !memcmp(jstore_data(&S, 2), old, sizeof old));
    }
    /* whole: committed, current across a reboot, and it loads as the project it was */
    {
        uint32_t off = 0;
        memset(&rx, 0, sizeof rx);
        n = rx_frame(in, XF_HEAD, 0, len, 2, crc);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
        while (off < len) {
            uint32_t c = len - off < XF_RX_MAX ? len - off : XF_RX_MAX;
            n = rx_frame(in, XF_DATA, (const uint8_t *)&F_prj + off, c, off, 0);
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
            off += c;
        }
        n = rx_frame(in, XF_END, 0, 0, 0, 0);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 1 && !strcmp(ans, "restore: done slot 3"));
        prj_store();
        CHECK(jstore_size(&S, 2) == (int)len && !memcmp(jstore_data(&S, 2), &F_prj, len));
        memset(&P2, 0x5A, sizeof P2);
        CHECK(projfile_read(&P2, jstore_data(&S, 2), len) == 0 && !memcmp(&P2, &F_prj, len));
    }
    /* an older firmware's backup (a 0.2.x .r10g: version 9, 8 tracks): taken as it is, migrated as it loads */
    {
        static uint8_t b9[sizeof(project_v9_t)];
        uint32_t off = 0, n9 = fx_project_v9(&F_prj, b9), c9 = jstore_crc32(0, b9, n9);
        memset(&rx, 0, sizeof rx);
        n = rx_frame(in, XF_HEAD, 0, n9, 1, c9);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
        while (off < n9) {
            uint32_t c = n9 - off < XF_RX_MAX ? n9 - off : XF_RX_MAX;
            n = rx_frame(in, XF_DATA, b9 + off, c, off, 0);
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
            off += c;
        }
        n = rx_frame(in, XF_END, 0, 0, 0, 0);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 1 && !strcmp(ans, "restore: done slot 2"));
        prj_store();
        memset(&P2, 0x5A, sizeof P2);
        CHECK(jstore_size(&S, 1) == (int)n9 && projfile_read(&P2, jstore_data(&S, 1), n9) == 0);
        CHECK(P2.version == PROJECT_VERSION && !memcmp(P2.trk, F_prj.trk, 8u * sizeof(track_t)));
        CHECK(P2.trk[8].engine == ENG_ORGAN && P2.trk[11].engine == ENG_MIDI && !P2.bank_len[20]);
    }
    /* Regression for both sides of the v24/v25 boundary, with every byte of the bank in use.
     * Simulate the app's copy from two extents directly into the eventual project. */
    {
        uint32_t i;
        project_defaults(&B2);
        B2.pin[0][1] = 42;
        project_clamp(&B2);
        B2.bank_len[0] = GROOVE_BANK_BYTES;
        for (i = 0; i < GROOVE_BANK_BYTES; i++)
            B2.bank[i] = (uint8_t)(i * 37u + 1u);
        len = fx_unnamed(blob, &B2, 24);
        CHECK(len == PROJECT_BYTES - PROJECT_NAME && !projfile_validate(blob, len, 0));
        CHECK(!projfile_read(&B1, blob, len) && !memcmp(&B1, &B2, sizeof B2));
        memcpy(B1.name, "SIDE-A 1", PROJECT_NAME);
        CHECK(!projfile_validate(blob, sizeof B1, 0) && !projfile_read(&B1, blob, sizeof B1));
        CHECK(!memcmp(B1.name, "SIDE-A 1", PROJECT_NAME) && !memcmp(B1.bank, B2.bank, GROOVE_BANK_BYTES));
    }
    /* a project past a region's first extent (0.3.5: the 40,000-byte bank), near the biggest there is: restored in
     * pieces across both extents; what 0.3.4 makes of that region (a valid record of the first extent's bytes, of a
     * project version it refuses: it leaves it alone); loaded as the app does (checked in place, copied from both
     * extents into the project, read where it is); dumped from the slot piece by piece; a wrong byte: not committed */
    for (k = 0; k < 2u; k++) {
        uint32_t off = 0, l34 = 0;
        uint8_t *b = (uint8_t *)&B2;
        big_project(PROJFILE_MAX - 3000u);
        memcpy(F_prj.name, "NIGHT 01", PROJECT_NAME);
        len = projfile_len(&F_prj);
        CHECK(len > FIRST + 2u * JSTORE_TAIL_SEC && len <= PROJFILE_MAX);
        CHECK(project_bank_used(&F_prj) > PROJFILE_V13_BANK);
        memcpy(b, &F_prj, len);
        if (k)
            b[len - 700u] ^= 1u;      /* (in the tail) */
        crc = jstore_crc32(0, (const uint8_t *)&F_prj, len);
        memset(&rx, 0, sizeof rx);
        n = rx_frame(in, XF_HEAD, 0, len, 0, crc);
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strncmp(ans, "restore: ready", 14));
        while (off < len) {
            uint32_t c = len - off < XF_RX_MAX ? len - off : XF_RX_MAX;
            n = rx_frame(in, XF_DATA, b + off, c, off, 0);
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0);
            off += c;
        }
        n = rx_frame(in, XF_END, 0, 0, 0, 0);
        if (k) {
            CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 0 && !strcmp(ans, "restore: bad crc"));
            prj_store();
            CHECK(slot_is(0, &F_prj, len));   /* (the copy the first pass left) */
            break;
        }
        CHECK(xf_restore(&rx, &S, in, n, 0, ans) == 1 && !strcmp(ans, "restore: done slot 1"));
        prj_store();
        CHECK(slot_is(0, &F_prj, len) && map_kept());
        CHECK(old034_valid(reg_of(0), &l34) && l34 == FIRST && jstore_data(&S, 0)[4] == PROJECT_VERSION);
        CHECK(projfile_check(jstore_data(&S, 0), len) == 0);
        memset(&P2, 0x5A, sizeof P2);
        CHECK(jstore_copy(&S, 0, 0, &P2, len) == 0 && projfile_read(&P2, (const uint8_t *)&P2, len) == 0);
        CHECK(!memcmp(&P2, &F_prj, len) && projfile_len(&P2) == len);
        for (i = len; i < sizeof P2; i++)
            if (((const uint8_t *)&P2)[i])
                break;
        CHECK(i == sizeof P2);
        CHECK(xf_dump_slot(&d, &S, 3) == -1 && !xf_dump_busy(&d) && xf_dump_slot(&d, &S, 0) == 0 && xf_dump_busy(&d));
        memset(got, 0, sizeof got);
        frames = 0, glen = 0, gcrc = 1, ecrc = 2;
        while ((n = xf_dump_next(&d, fr)) != 0) {
            CHECK(n <= XF_FRAME_MAX && fr[0] == 0xF0u && fr[n - 1u] == 0xF7u);
            if (fr[5] == XF_HEAD) {
                CHECK(fr[6] == 0u);
                glen = xf_get35(fr + 7), gcrc = xf_get35(fr + 12);
            } else if (fr[5] == XF_DATA) {
                off = xf_get35(fr + 6);
                CHECK(xf_unpack7(fr + 11, n - 12u, got + off, sizeof got - off) > 0);
            } else {
                ecrc = xf_get35(fr + 6);
            }
            frames++;
        }
        CHECK(glen == len && gcrc == ecrc && gcrc == crc && !memcmp(got, &F_prj, len));
        CHECK(frames == 2u + (len + XF_CHUNK - 1u) / XF_CHUNK && !xf_dump_busy(&d));
        /* a short save of this version: to 0.3.4 a record as any other, of a version it refuses */
        CHECK(jstore_save(&S, 3, &F_prj, PROJFILE_HEAD_BYTES + 100u) == 0);
        CHECK(old034_valid(reg_of(3), &l34) && l34 == PROJFILE_HEAD_BYTES + 100u);
        CHECK(jstore_data(&S, 3)[4] == PROJECT_VERSION);
    }
    busy_project();
}

/* 2026-12-01: the sound presets went; the KIT's user bank moves from 0.2.2's preset store (its slot 0, in any of the
 * 16 regions) into the kit store at the top of XDATA1, once, its newest copy: a power cut on the way leaves it to move
 * at the next start, the old area is never written, a kit store that has its copy is never overwritten from it */
static void test_kit_migrate(void)
{
    static preset_bank_t bank, tmp;
    static uint8_t snap[FMAP_PRE_END - FMAP_PRE_BASE];
    const preset_bank_t *got;
    jstore_t old, kit;
    uint8_t a[4] = {1, 2, 3, 4};
    uint32_t k, i;
    CHECK(FMAP_KIT_BASE == 0xFA000u && FMAP_KIT_END == 0xFC000u && FMAP_KIT_BASE >= FMAP_PRE_END);
    CHECK(FMAP_KIT_SLOTS == 1u && FMAP_FREE_LO == 0xF9000u && FMAP_FREE_HI - FMAP_FREE_LO == 0x1000u);
    memset(&FL[FMAP_PRE_BASE - FL_BASE], 0xFF, FMAP_KIT_END - FMAP_PRE_BASE);
    /* 0.2.2: the kit bank (region 0), sound banks (1..4), the kit bank again, newer (region 5) */
    jstore_init(&old, &FLASH, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION, FMAP_PRE_ROOM - JSTORE_HEAD,
                FMAP_PRE_REGIONS, FMAP_PRE_SLOTS);
    jstore_scan(&old);
    preset_bank_init(&bank, ENG_KIT);
    memcpy(bank.u.kit[2].name, "OLD KIT", 7);
    bank.u.kit[2].p[0][1] = 77;
    CHECK(jstore_save(&old, 0, &bank, sizeof bank) == 0);
    for (k = 1; k < 5u; k++)
        CHECK(jstore_save(&old, k, a, sizeof a) == 0);
    bank.u.kit[2].name[0] = 'N';
    CHECK(jstore_save(&old, 0, &bank, sizeof bank) == 0);
    memcpy(snap, &FL[FMAP_PRE_BASE - FL_BASE], sizeof snap);
    /* this firmware's first start: a cut in the move's first write, then the move */
    jstore_init(&kit, &FLASH, FMAP_KIT_MAGIC, FMAP_KIT_BASE, FMAP_KIT_REGION, FMAP_PRE_ROOM - JSTORE_HEAD,
                FMAP_KIT_REGIONS, FMAP_KIT_SLOTS);
    jstore_scan(&kit);
    jstore_scan(&old);
    fl_fail_at = 0;
    CHECK(preset_migrate(&kit, &old, &tmp) == -2);
    fl_fail_at = -1;
    jstore_scan(&kit);
    CHECK(jstore_size(&kit, 0) < 0 && !memcmp(snap, &FL[FMAP_PRE_BASE - FL_BASE], sizeof snap));
    CHECK(preset_migrate(&kit, &old, &tmp) == 1);
    jstore_scan(&kit);
    got = (const preset_bank_t *)(const void *)jstore_data(&kit, 0);
    CHECK(got && jstore_size(&kit, 0) == (int)sizeof bank && preset_bank_valid(got, ENG_KIT));
    CHECK(got && !memcmp(got, &bank, sizeof bank) && !strcmp(preset_user_name(got, ENG_KIT, 2), "NLD KIT"));
    CHECK(!memcmp(snap, &FL[FMAP_PRE_BASE - FL_BASE], sizeof snap));   /* (the old area untouched) */
    /* once: the next start finds its copy; a kit saved since stays */
    bank.u.kit[2].p[0][1] = 12;
    CHECK(jstore_save(&kit, 0, &bank, sizeof bank) == 0);
    CHECK(preset_migrate(&kit, &old, &tmp) == 0);
    got = (const preset_bank_t *)(const void *)jstore_data(&kit, 0);
    CHECK(got && got->u.kit[2].p[0][1] == 12);
    /* the kit sectors keep bytes 0xF00.. erased (the update loader's record mark) */
    for (k = 0, i = 0; k < FMAP_KIT_REGIONS; k++) {
        uint32_t j;
        for (j = 0xF00u; j < 0x1000u; j++)
            i |= FL[FMAP_KIT_BASE - FL_BASE + k * 0x1000u + j] ^ 0xFFu;
    }
    CHECK(i == 0u);
    /* nothing to move: no 0.2.2 kit bank (a unit that never saved one), or a bank that does not check */
    memset(&FL[FMAP_PRE_BASE - FL_BASE], 0xFF, FMAP_KIT_END - FMAP_PRE_BASE);
    jstore_scan(&kit);
    jstore_scan(&old);
    CHECK(preset_migrate(&kit, &old, &tmp) == 0 && jstore_size(&kit, 0) < 0);
    bank.engine = ENG_VA;
    CHECK(jstore_save(&old, 0, &bank, sizeof bank) == 0);
    CHECK(preset_migrate(&kit, &old, &tmp) == 0 && jstore_size(&kit, 0) < 0);
}

void test_store(void)
{
    test_kit_migrate();
    test_xfer();
    test_jstore_tx();
    test_layout();
    test_jstore();
    test_tails();
    test_tail_cuts();
    test_tail_rotate();
    test_v13();
    test_projfile();
}
