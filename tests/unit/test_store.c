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
#include "store/settings.h"
#include "store/preset.h"
#include "engines/engine.h"
#include "core/xfer.h"
#include "core/remote.h"
#include "voice/chain.h"

#define FL_BASE FMAP_PRJ_BASE
#define FL_END FMAP_KIT_END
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
    CHECK(jstore_begin(&S, &tx, FMAP_PRJ_SLOTS, 4) == -1 && jstore_begin(&S, &tx, 0, FMAP_PRJ_REGION) == -1);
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
    CHECK(P2.mute == SRC.mute && P2.solo == SRC.solo && P2.seed == SRC.seed && P2.bpm == 93u && !P2.rsv && P2.scope == SCOPE_TRACK);
    CHECK(P2.trk[8].engine == ENG_ORGAN && P2.trk[9].engine == ENG_MALLETS && P2.trk[10].engine == ENG_TEXTURE);
    CHECK(P2.trk[11].engine == ENG_MIDI && P2.trk[11].chan == 11u && P2.trk[9].p[PID_VOL] == 62);
    for (t = 8; t < GROOVE_TRACKS; t++)
        CHECK(P2.live[t].chord == CHD_OFF && P2.live[t].arp == LA_OFF && !P2.trk[t].kit22);
    for (i = 16; i < GROOVE_PATTERNS; i++)
        CHECK(P2.bank_len[i] == 0u);
    CHECK(project_valid(&P2) && P2.trk[2].p[PID_INS2 + 1 + DUCK_SOURCE] == DUCK_SRC_KIT + 1);
    for (i = 0; i < 16u; i++) {       /* every pattern as it was (its version 4 bytes unpacked) */
        uint32_t l1, l2, l, st;
        const uint8_t *a = project_bank_get(&SRC, i, &l1), *b = project_bank_get(&P2, i, &l2);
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
                    CHECK(P2.lofi.rate == LR_44 && P2.lofi.grit == LG_CLEAN && !P2.lofi.rsv[0] && !P2.lofi.rsv[1]);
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
        const uint8_t *b = project_bank_get(&SRC, i, &l1);
        if (!l1)
            continue;
        CHECK(pattern_unpack(&x, b, l1) == 0);
        n = fx_pattern_v5(&x, b5, sizeof b5);
        CHECK(n > l1 && project_bank_put(&Q, i, b5, n) == 0);
    }
    Q.version = 11u;
    used5 = project_bank_used(&Q);
    len = projfile_len(&Q);
    CHECK(projfile_check((const uint8_t *)&Q, len) == 0);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(projfile_read(&P2, (const uint8_t *)&Q, len) == 0 && P2.version == PROJECT_VERSION);
    CHECK(project_bank_used(&P2) == used5 && P2.bank[2] == 5u);
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    CHECK(project_bank_used(&F_prj) == project_bank_used(&SRC) && project_bank_used(&F_prj) < used5);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *a = project_bank_get(&SRC, i, &l1), *b = project_bank_get(&F_prj, i, &l2);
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
}

/* version 12 (0.3.1): this layout with SCOPE's byte spare, its bank's patterns in PATTERN_VERSION 6 (7 without the
 * RESET part). It loads with SCOPE TRACK whatever the spare byte held, every RESET OFF; the bank repacks as 7, the
 * same bytes but the version's */
static void test_projfile_v12(void)
{
    static project_t Q, SRC;
    static pattern_t x;
    uint32_t i, len, l1, l2, n = 0;
    SRC = F_prj;
    Q = F_prj;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t l;
        const uint8_t *b = project_bank_get(&Q, i, &l);
        if (l) {
            CHECK(pattern_unpack(&x, b, l) == 0);
            for (l2 = 0; l2 < GROOVE_TRACKS; l2++)
                CHECK(!x.trk[l2].reset);
            Q.bank[b - Q.bank + 2] = 6u, n++;
        }
    }
    Q.version = 12u;
    Q.scope = 0xA5u;                  /* (spare then: never read) */
    len = projfile_len(&Q);
    memset(&P2, 0x5A, sizeof P2);
    CHECK(n > 0u && projfile_read(&P2, (const uint8_t *)&Q, len) == 0 && P2.version == PROJECT_VERSION);
    CHECK(P2.scope == SCOPE_TRACK && !P2.rsv);
    memcpy(&F_prj, &P2, sizeof P2);
    core_reload(&F_core);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *a = project_bank_get(&SRC, i, &l1), *b = project_bank_get(&F_prj, i, &l2);
        CHECK(l1 == l2 && (!l1 || (b[2] == PATTERN_VERSION && !memcmp(a, b, l1))));
    }
    Q.version = PROJECT_VERSION, Q.scope = SCOPE_COUNT;   /* (13: SCOPE is read; out of range: refused) */
    CHECK(projfile_read(&P2, (const uint8_t *)&Q, len) == -3);
    memcpy(&F_prj, &SRC, sizeof SRC);
    core_reload(&F_core);
}

static void test_projfile(void)
{
    uint32_t len, len2, i;
    const pattern_t *p;
    /* the layout of PROJECT_VERSION 13 (11's and 12's: SCOPE in the spare byte, the bank's pattern format): bump the version
     * (seq/project.h) when any of these move */
    CHECK(PROJECT_VERSION == 13u && sizeof(project_t) == PROJECT_BYTES && PROJECT_BYTES == 28572u);
    CHECK(offsetof(project_t, scope) == 22u && offsetof(project_t, rsv) == 23u);   /* (13: SCOPE, the spare byte) */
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
    CHECK(offsetof(project_t, bank) == 3996u && PROJFILE_HEAD_BYTES == 3996u);
    /* .. and version 9's, frozen (projfile.h project_v9_t: what versions 2 to 9 are read as) */
    CHECK(sizeof(project_v9_t) == 27492u && offsetof(project_v9_t, trk) == 24u && offsetof(project_v9_t, ks) == 1880u);
    CHECK(offsetof(project_v9_t, live) == 2692u && offsetof(project_v9_t, bank_len) == 2884u);
    CHECK(offsetof(project_v9_t, bank) == 2916u && offsetof(project_v9_t, mute) == 17u);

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
    test_projfile_old(len);
    /* a value past its parameter's range comes back clamped */
    memcpy(blob2, blob, len);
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
    /* a piece out of order: dropped; a wrong CRC, another version's bytes: whole, but not committed */
    for (k = 0; k < 3u; k++) {
        uint32_t off = 0;
        uint8_t *b = (uint8_t *)&B2;
        memcpy(b, &F_prj, len);
        if (k == 2u)
            b[offsetof(project_t, version)] = 99u;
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
        CHECK(!strcmp(ans, k == 1u ? "restore: bad crc" : "restore: other version"));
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
    CHECK(FMAP_KIT_SLOTS == 1u && FMAP_FREE_LO == 0xE5000u && FMAP_FREE_HI - FMAP_FREE_LO == 21u * 0x1000u);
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
    test_projfile();
}
