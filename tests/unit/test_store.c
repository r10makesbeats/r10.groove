/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Storage: the journaled slot store on a RAM flash (NOR rules: an erase sets a sector to 0xFF, a write only clears
 * bits), with power cuts at each step of a save; the project format: a busy project round-trips byte for byte and
 * plays back the same; a corrupt, truncated, another version's or out-of-range blob is refused; project_t's layout
 * at PROJECT_VERSION is pinned (a field added without a version bump fails here, or in the build) */
#include <stddef.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/jstore.h"
#include "store/projfile.h"
#include "store/flash_map.h"

#define FL_BASE FMAP_PRJ_BASE
#define FL_END FMAP_PRE_END
static uint8_t FL[FL_END - FL_BASE];
static uint32_t fl_erases, fl_writes;
static int fl_fail_at = -1;           /* the write (counting from 0) that fails, as at a power cut; -1 none */

static const uint8_t *fl_read(uint32_t off) { return off >= FL_BASE && off < FL_END ? &FL[off - FL_BASE] : 0; }
static int fl_erase(uint32_t off)
{
    if ((off & 0xFFFu) || off < FL_BASE || off + 0x1000u > FL_END)
        return -1;
    memset(&FL[off - FL_BASE], 0xFF, 0x1000u);
    fl_erases++;
    return 0;
}
static int fl_write(uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    if (off < FL_BASE || off + n > FL_END)
        return -1;
    if (fl_fail_at == 0) {             /* the cut: half of it reached the flash */
        for (i = 0; i < n / 2u; i++)
            FL[off - FL_BASE + i] &= ((const uint8_t *)src)[i];
        fl_fail_at = -1;
        return -1;
    }
    if (fl_fail_at > 0)
        fl_fail_at--;
    for (i = 0; i < n; i++)
        FL[off - FL_BASE + i] &= ((const uint8_t *)src)[i];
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
        const uint8_t *d = jstore_data(&S, 5);
        r = (int)(d - FL);
        FL[r + 100] ^= 0x10u;
        CHECK(!jstore_check(&S, 5));
        prj_store();
        CHECK(!(jstore_used(&S) >> 5 & 1u) && jstore_size(&S, 5) < 0);
    }
    /* clear: every copy goes */
    CHECK(jstore_save(&S, 6, b, sizeof b) == 0 && jstore_clear(&S, 6) == 0);
    prj_store();
    CHECK(jstore_size(&S, 6) < 0);
    /* refused: a slot past the count, data past a region */
    CHECK(jstore_save(&S, FMAP_PRJ_SLOTS, a, 4) == -1);
    CHECK(jstore_save(&S, 0, b, FMAP_PRJ_REGION) == -1);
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
}

/* a busy project: the starter beat, edited sounds, mutes, scale, swing, and 6 more patterns with locks */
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
        n = pattern_pack(pt, pk, sizeof pk);
        CHECK(n > 0 && project_bank_put(&F_prj, i, pk, (uint32_t)n) == 0);
    }
    pattern_clear(pt);
    CHECK(core_commit(&F_core) == 0);
    core_store_mutes(&F_core);
}

static void test_projfile(void)
{
    uint32_t len, len2, i;
    const pattern_t *p;
    /* the layout of PROJECT_VERSION 6: bump the version (seq/project.h) when any of these move */
    CHECK(PROJECT_VERSION == 6u && sizeof(project_t) == PROJECT_BYTES && PROJECT_BYTES == 27364u);
    CHECK(offsetof(project_t, version) == 4u && offsetof(project_t, size) == 6u && offsetof(project_t, bpm) == 8u);
    CHECK(offsetof(project_t, swing) == 10u && offsetof(project_t, pattern) == 16u && offsetof(project_t, mute) == 17u);
    CHECK(offsetof(project_t, seed) == 20u && offsetof(project_t, trk) == 24u && sizeof(track_t) == 232u);
    CHECK(offsetof(project_t, ks) == 1880u && sizeof(ksound_t) == 32u && offsetof(project_t, fx) == 2584u);
    CHECK(sizeof(project_fx_t) == 88u && offsetof(project_t, rec) == 2672u && sizeof(project_rec_t) == 4u);
    CHECK(offsetof(project_t, lofi) == 2676u && sizeof(project_lofi_t) == 4u);
    CHECK(offsetof(project_t, perf) == 2680u && sizeof(project_perf_t) == 12u);
    CHECK(offsetof(project_t, live) == 2692u && sizeof(project_live_t) == 8u);
    CHECK(offsetof(project_t, quant) == 15u && offsetof(project_t, bank_len) == 2756u);
    CHECK(offsetof(project_t, bank) == 2788u && PROJFILE_HEAD_BYTES == 2788u);

    busy_project();
    len = projfile_len(&F_prj);
    CHECK(len == sizeof(project_t) - GROOVE_BANK_BYTES + project_bank_used(&F_prj) && len < PROJFILE_MAX);
    CHECK(projfile_check((const uint8_t *)&F_prj, len) == 0);
    /* through the slot store and back: byte for byte */
    memset(FL, 0xFF, sizeof FL);
    prj_store();
    CHECK(jstore_save(&S, 4, &F_prj, len) == 0);
    prj_store();
    CHECK(jstore_size(&S, 4) == (int)len);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, jstore_data(&S, 4), len) == 0);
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
    CHECK(core_commit(&F_core) == 0 && projfile_len(&F_prj) == len);
    memcpy(blob2, &F_prj, len);
    blob2[offsetof(project_t, pattern)] = blob[offsetof(project_t, pattern)];   /* (only the pattern playing moved) */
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
    /* the older versions migrate: the same bytes up to the first field a version lacks, the rest that many bytes
     * earlier (version 5: no project_live_t, 64 bytes; 4: no project_perf_t either, 76; 3: no project_lofi_t either,
     * 80; 2: no project_rec_t either, 84). Version 2's quant 1 -> 1/16, 0 -> OFF at 100 %; every missing field its
     * defaults (every track's CHORD OFF and ARP OFF; nothing muted, NOW, KEY VEL ON at 127; 44 kHz CLEAN; live
     * record's) */
    F_prj.live[3].chord = CHD_MIN7, F_prj.live[3].arp = LA_LATCH;   /* (a v6 project's own: they round-trip) */
    memcpy(blob2, &F_prj, len);
    CHECK(projfile_read(&P2, blob2, len) == 0 && P2.live[3].chord == CHD_MIN7 && P2.live[3].arp == LA_LATCH);
    {
        static const uint32_t VER[4] = {2u, 3u, 4u, 5u}, GAP[4] = {84u, 80u, 76u, 64u};
        uint32_t v, q, t;
        for (v = 0; v < 4u; v++)
            for (q = 0; q < (VER[v] == 2u ? 2u : 1u); q++) {
                uint32_t at = (uint32_t)offsetof(project_t, bank_len) - GAP[v], sz = 27364u - GAP[v];
                memcpy(blob2, blob, at);
                memcpy(blob2 + at, blob + at + GAP[v], len - at - GAP[v]);
                blob2[offsetof(project_t, version)] = (uint8_t)VER[v], blob2[offsetof(project_t, version) + 1u] = 0;
                blob2[offsetof(project_t, size)] = (uint8_t)(sz & 255u);
                blob2[offsetof(project_t, size) + 1u] = (uint8_t)(sz >> 8);
                if (VER[v] == 2u)
                    blob2[offsetof(project_t, quant)] = (uint8_t)q;
                CHECK(projfile_check(blob2, len - GAP[v]) == 0 && projfile_check(blob2, len) == -1);
                memset(&P2, 0x5A, sizeof P2);
                CHECK(projfile_read(&P2, blob2, len - GAP[v]) == 0);
                CHECK(P2.version == PROJECT_VERSION && P2.size == sizeof P2);
                if (VER[v] == 2u) {
                    CHECK(P2.quant == (q ? QG_16 : QG_OFF));
                    CHECK(P2.rec.qstr == 100u && P2.rec.count_in == CI_1BAR && P2.rec.click == CK_REC);
                } else {
                    CHECK(P2.rec.qstr == B1.rec.qstr && P2.rec.click == B1.rec.click && P2.quant == B1.quant);
                }
                if (VER[v] <= 3u)
                    CHECK(P2.lofi.rate == LR_44 && P2.lofi.grit == LG_CLEAN && !P2.lofi.rsv[0] && !P2.lofi.rsv[1]);
                else
                    CHECK(P2.lofi.rate == B1.lofi.rate && P2.lofi.grit == B1.lofi.grit);
                if (VER[v] <= 4u) {
                    CHECK(!P2.perf.kmute[0] && !P2.perf.kmute[1] && !P2.perf.ksolo[0] && !P2.perf.ksolo[1]);
                    CHECK(P2.perf.mute_tm == MT_NOW && P2.perf.key_vel == KV_ON && P2.perf.key_lvl == 127u);
                } else {
                    CHECK(!memcmp(&P2.perf, &B1.perf, sizeof P2.perf));
                }
                for (t = 0; t < GROOVE_TRACKS; t++)
                    CHECK(P2.live[t].chord == CHD_OFF && P2.live[t].arp == LA_OFF && P2.live[t].mode == ARP_UP
                          && P2.live[t].rate == AR_16 && P2.live[t].oct == 1u && P2.live[t].gate == LIVE_GATE_DEFAULT
                          && P2.live[t].voicing == CV_CLOSE && !P2.live[t].invert);
                CHECK(!memcmp(&P2.trk, &B1.trk, at - offsetof(project_t, trk)) && P2.bpm == B1.bpm);
                CHECK(P2.mute == B1.mute && P2.solo == B1.solo && P2.seed == B1.seed);
                CHECK(!memcmp(P2.bank_len, B1.bank_len, sizeof P2.bank_len));
                CHECK(!memcmp(P2.bank, B1.bank, project_bank_used(&B1)));
                CHECK(projfile_len(&P2) == len);
                blob2[offsetof(project_t, size)]++;   /* that version at another size: refused */
                CHECK(projfile_check(blob2, len - GAP[v]) == -2);
            }
    }
    /* a value past its parameter's range comes back clamped */
    memcpy(blob2, blob, len);
    B2.trk[2].p[PID_FILTER] = 5000;
    CHECK(projfile_read(&P2, blob2, len) == 0 && P2.trk[2].p[PID_FILTER] == 127);
}

void test_store(void)
{
    test_jstore();
    test_projfile();
}
