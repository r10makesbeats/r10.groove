/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The player's defaults (0.4.1, seq/udefs.h, docs/DESIGN.md § Player defaults): the record's table and clamps, its
 * frames (core/xfer.h), and the layer in the core: a new project, a pattern never used and RESET ALL start from
 * them; the stock default set and the project format are as they were, so a project made under them reads the same
 * with none set. */
#include "t.h"
#include "fixture.h"
#include "seq/udefs.h"
#include "core/xfer.h"
#include "core/remote.h"
#include "store/jstore.h"
#include "engines/engine.h"
#include <string.h>

static project_t keep;                /* a project as saved, and a set to compare */
static project_t headbuf[2];         /* whole projects (gcc's array-bounds refuses head-sized buffers): only their heads (SSET_HEAD) are used */

static void mine(uint8_t *r)          /* a player's record: fixed 127, 22 kHz, 90 BPM, A minor, 32 steps in 3/4 */
{
    udefs_stock(r);
    r[UD_KEYVEL] = KV_FIXED, r[UD_KEYLVL] = 127;
    r[UD_RATE] = LR_22, r[UD_GRIT] = LG_GRIT;
    r[UD_BPM] = 90, r[UD_BPM_HI] = 0;
    r[UD_SWING] = 58, r[UD_SCALE] = SCALE_MINOR, r[UD_ROOT] = 9;
    r[UD_LEN] = 32, r[UD_BEATS] = 3, r[UD_UNIT] = SIG_4;
    r[UD_COUNTIN] = CI_2BARS, r[UD_CLICK] = CK_ALWAYS, r[UD_CLICKLVL] = 40, r[UD_MUTETM] = MT_BAR;
    r[UD_QUANT] = QG_8, r[UD_QSTR] = 70, r[UD_MUTES] = MM_PATTERN, r[UD_KEYS] = KK_SCALE;
    r[UD_ENG + 0] = ENG_BASS, r[UD_ENG + 1] = ENG_KIT, r[UD_ENG + 4] = ENG_KIT, r[UD_ENG + 11] = ENG_PIANO;
}

static void new_project(void)         /* as the app's NEW (grv_empty) */
{
    project_defaults(&F_prj);
    core_reload(&F_core);
    core_udefs_new(&F_core);
}

static int is_mine(const project_t *p)
{
    return p->bpm == 90u && p->swing == 58u && p->scale == SCALE_MINOR && p->root == 9u && p->lofi.rate == LR_22
           && p->lofi.grit == LG_GRIT && p->trk[0].engine == ENG_BASS && p->trk[1].engine == ENG_KIT
           && p->trk[4].engine == ENG_KIT && p->trk[11].engine == ENG_PIANO && p->trk[2].engine == ENG_KEYS
           && p->trk[0].kit == KIT_NONE && p->trk[1].kit < GROOVE_KIT_SLOTS && p->trk[4].kit < GROOVE_KIT_SLOTS
           && p->trk[1].kit != p->trk[4].kit;
}

static int is_stock(const project_t *p) { return sset_equal(p, F_core.defs); }

static void test_record(void)
{
    uint8_t r[UDEFS_BYTES], s[UDEFS_BYTES];
    uint32_t i, t;
    project_t *a = &headbuf[0], *b = &headbuf[1];
    /* the table: every field inside the record, none over another, the stock values the firmware's own */
    {
        uint8_t used[UDEFS_BYTES] = {1};
        for (i = 0; i < UDEFS_NFIELDS; i++) {
            const udefs_field_t *f = &UDEFS_FIELDS[i];
            CHECK(f->off + f->size <= UD_RSV && f->min <= f->def && f->def <= f->max && (f->size == 1u || f->size == 2u));
            for (t = 0; t < f->size; t++)
                CHECK(!used[f->off + t]++);
        }
        for (i = 0; i < UD_RSV; i++)
            CHECK(used[i] == 1u);
    }
    udefs_stock(r);
    CHECK(r[UD_VER] == UDEFS_VERSION && udefs_fix(r) == 0);
    for (t = 0; t < GROOVE_TRACKS; t++)
        CHECK(r[UD_ENG + t] == project_default_engine(t));
    /* the stock record on a new project changes nothing: neither the project's part nor the set's */
    project_defaults(&F_prj);
    memcpy(&keep, &F_prj, sizeof keep);
    udefs_project(r, &F_prj);
    udefs_set(r, &F_prj);
    CHECK(!memcmp(&keep, &F_prj, sizeof keep));
    CHECK(F_prj.perf.key_vel == KV_ON && F_prj.rec.count_in == CI_1BAR && F_prj.rec.click == CK_REC
          && F_prj.rec.click_lvl == 60u && F_prj.rec.qstr == 100u && F_prj.quant == QG_16 && F_prj.mutes == MM_PROJECT);
    pattern_clear(&F_pat[0]);
    udefs_pattern(r, &F_pat[0], 1);
    CHECK(pattern_blank(&F_pat[0]) && F_pat[0].trk[3].len == 16u && F_pat[0].beats == 4u && F_pat[0].unit == SIG_4);
    /* a version this firmware does not know: refused, untouched */
    memcpy(s, r, sizeof s);
    s[UD_VER] = 2;
    CHECK(udefs_fix(s) == -1 && s[UD_BPM] == 120u);
    s[UD_VER] = 0;
    CHECK(udefs_fix(s) == -1);
    /* field by field: out of range to the nearest end, the spare bytes 0, a third KIT the track's stock engine */
    memcpy(s, r, sizeof s);
    s[UD_BPM] = 0xE7, s[UD_BPM_HI] = 0x03;   /* 999 */
    s[UD_SWING] = 20, s[UD_KEYLVL] = 0, s[UD_LEN] = 200, s[UD_BEATS] = 0, s[UD_UNIT] = 7, s[UD_SCALE] = 99;
    s[UD_ENG + 2] = 99, s[UD_RSV] = 5;
    CHECK(udefs_fix(s) == 9);
    CHECK((s[UD_BPM] | s[UD_BPM_HI] << 8) == 300 && s[UD_SWING] == 50u && s[UD_KEYLVL] == 1u && s[UD_LEN] == 64u
          && s[UD_BEATS] == 1u && s[UD_UNIT] == SIG_16 && s[UD_SCALE] == SCALE_COUNT - 1u
          && s[UD_ENG + 2] == ENG_COUNT - 1u && !s[UD_RSV]);
    s[UD_BPM] = 10, s[UD_BPM_HI] = 0;
    CHECK(udefs_fix(s) == 1 && s[UD_BPM] == 30u);
    memcpy(s, r, sizeof s);
    s[UD_ENG + 0] = s[UD_ENG + 3] = s[UD_ENG + 5] = s[UD_ENG + 6] = ENG_KIT;   /* four: the last two go */
    CHECK(udefs_fix(s) == 2 && s[UD_ENG + 0] == ENG_KIT && s[UD_ENG + 3] == ENG_KIT
          && s[UD_ENG + 5] == project_default_engine(5) && s[UD_ENG + 6] == project_default_engine(6));
    memcpy(s, r, sizeof s);
    s[UD_ENG + 0] = ENG_VA, s[UD_ENG + 1] = s[UD_ENG + 2] = s[UD_ENG + 3] = ENG_KIT;
    CHECK(udefs_fix(s) == 1 && s[UD_ENG + 3] == project_default_engine(3));
    /* a record's set on a head: the engines with their own defaults, the kit slots as project_set_engine gives them */
    mine(r);
    CHECK(udefs_fix(r) == 0);
    memset(headbuf, 0, sizeof headbuf);
    project_set_defaults(a);
    project_set_defaults(b);
    udefs_set(r, a);
    CHECK(is_mine(a) && project_set_valid(a) && !sset_equal(a, b));
    project_set_engine(b, 0, ENG_BASS);
    CHECK(!memcmp(a->trk[0].p, b->trk[0].p, sizeof a->trk[0].p));
    fx_reset();
}

static uint32_t write_frame(uint8_t *p, const uint8_t *r, uint32_t n, uint32_t crc)
{
    uint8_t b[XD_REC_MAX + 4u];
    uint32_t k = 0, i;
    memcpy(b, r, n);
    for (i = 0; i < 4u; i++)
        b[n + i] = (uint8_t)(crc >> 8u * i);
    p[k++] = RG_ID0, p[k++] = RG_ID1, p[k++] = RG_ID2, p[k++] = RG_DEFAULTS, p[k++] = XD_WRITE;
    return k + xf_pack7(b, n + 4u, p + k);
}

static void test_frames(void)
{
    uint8_t r[UDEFS_BYTES], g[UDEFS_BYTES], p[XD_FRAME_MAX], f[XD_FRAME_MAX];
    uint32_t n, m, i, arg;
    mine(r);
    r[UD_BPM] = 0x2C, r[UD_BPM_HI] = 1;   /* 300: a byte with its top bit clear and one past 127 both travel */
    r[UD_KEYLVL] = 0xFF;
    n = write_frame(p, r, UDEFS_BYTES, jstore_crc32(0, r, UDEFS_BYTES));
    CHECK(n == 5u + xf_packed_len(UDEFS_BYTES + 4u) && n + 2u <= XD_FRAME_MAX && n + 2u <= 640u);
    for (i = 0; i < n; i++)
        CHECK(p[i] < 0x80u);
    CHECK(rg_parse(p, n, &arg) == RG_DEFAULTS && arg == XD_WRITE);
    memset(g, 0, sizeof g);
    CHECK(xf_defs_take(p, n, g, UDEFS_BYTES) == 0 && !memcmp(g, r, sizeof g));
    /* a wrong CRC, a flipped byte, a short frame, a long one, a record of another length: nothing taken */
    memset(g, 0xEE, sizeof g);
    m = write_frame(f, r, UDEFS_BYTES, jstore_crc32(0, r, UDEFS_BYTES) ^ 1u);
    CHECK(xf_defs_take(f, m, g, UDEFS_BYTES) == -2);
    memcpy(f, p, n);
    f[9] ^= 1u;
    CHECK(xf_defs_take(f, n, g, UDEFS_BYTES) == -2);
    CHECK(xf_defs_take(p, n - 1u, g, UDEFS_BYTES) == -1 && xf_defs_take(p, 5u, g, UDEFS_BYTES) == -1
          && xf_defs_take(p, 4u, g, UDEFS_BYTES) == -1);
    memcpy(f, p, n);
    f[n] = 0;
    CHECK(xf_defs_take(f, n + 1u, g, UDEFS_BYTES) == -1);
    CHECK(xf_defs_take(p, n, g, UDEFS_BYTES - 1u) == -1 && xf_defs_take(p, n, g, XD_REC_MAX + 1u) == -1);
    CHECK(g[0] == 0xEEu && g[UDEFS_BYTES - 1u] == 0xEEu);
    /* the read's answer: F0 7D 52 47 07 01 on, then the same packed bytes a write carries, F7 */
    m = xf_defs_frame(f, 1, r, UDEFS_BYTES);
    CHECK(m == n + 3u && f[0] == 0xF0u && f[4] == RG_DEFAULTS && f[5] == XD_READ && f[6] == 1u && f[m - 1u] == 0xF7u
          && !memcmp(f + 7, p + 5, n - 5u));
    m = xf_defs_frame(f, 0, r, UDEFS_BYTES);
    CHECK(f[6] == 0u);
}

/* a set as the bank holds it for pattern idx: picked, compared, and back */
static void test_layer(void)
{
    uint8_t r[UDEFS_BYTES], w[UDEFS_BYTES];
    pattern_t *p;
    uint32_t t, used0, len0;
    fx_reset();
    CHECK(!core_udefs());
    mine(r);
    /* a version it does not know: none in use; then the record */
    memcpy(w, r, sizeof w);
    w[UD_VER] = 9;
    CHECK(core_udefs_put(&F_core, w) == -2 && !core_udefs());
    CHECK(core_udefs_put(&F_core, r) == 0 && core_udefs() && !memcmp(core_udefs(), r, sizeof r));
    /* nothing moves under a project already there: its sounds, its pattern, its bank */
    CHECK(is_stock(&F_prj) && fx_pat()->trk[0].len == 16u && F_prj.perf.key_vel == KV_ON);
    {   /* the stock default set is as it was (seq/sset.h: the format; its check is test_sset's) */
        project_t *a = &headbuf[0];
        memset(headbuf, 0, sizeof headbuf);
        project_set_defaults(a);
        CHECK(sset_equal(a, F_core.defs));
    }
    /* a new project: theirs. What the project keeps, the first pattern's sounds, its LEN and time signature */
    new_project();
    p = fx_pat();
    CHECK(is_mine(&F_prj) && project_valid(&F_prj));
    CHECK(F_prj.perf.key_vel == KV_FIXED && F_prj.perf.key_lvl == 127u && F_prj.perf.mute_tm == MT_BAR
          && F_prj.perf.keys == KK_SCALE && F_prj.rec.count_in == CI_2BARS && F_prj.rec.click == CK_ALWAYS
          && F_prj.rec.click_lvl == 40u && F_prj.rec.qstr == 70u && F_prj.quant == QG_8 && F_prj.mutes == MM_PATTERN);
    for (t = 0; t < GROOVE_TRACKS; t++)
        CHECK(p->trk[t].len == 32u);
    CHECK(p->beats == 3u && p->unit == SIG_4 && pattern_bar(p) == 12u);
    CHECK(F_core.seq.tp.bpm == 90.0f || F_prj.bpm == 90u);
    CHECK(F_prj.trk[11].route == ROUTE_INT && F_prj.trk[7].route == ROUTE_MIDI);   /* (12: MIDI no more, it sounds) */
    CHECK(core_pattern_empty(&F_core, 0) && core_pattern_empty(&F_core, 5));
    used0 = project_bank_used(&F_prj);
    /* a pattern never used: theirs too (the time signature the one it was picked from, as ever); visited and left,
     * it costs the bank nothing */
    core_set_sig(&F_core, 5, SIG_8);
    CHECK(core_pick_pattern(&F_core, 5) == 0);
    p = fx_pat();
    CHECK(is_mine(&F_prj) && p->trk[0].len == 32u && p->trk[11].len == 32u && p->beats == 5u && p->unit == SIG_8);
    CHECK(core_pattern_empty(&F_core, 5));
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    CHECK(F_prj.bank_len[5] == 0u && F_prj.bank_len[0] == 0u && project_bank_used(&F_prj) == used0);
    CHECK(core_pick_pattern(&F_core, 9) == 0 && core_pick_pattern(&F_core, 0) == 0 && F_prj.bank_len[9] == 0u);
    /* playing: queued, it brings them the same way */
    fx_play();
    fx_run(2000, 256);
    CHECK(core_pick_pattern(&F_core, 6) == 1);
    CHECK(F_core.slot[(F_core.seq.cur ^ 1u) & 1u]->trk[2].len == 32u && is_mine(F_core.stage));
    fx_play();
    fx_run(2000, 256);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bank_len[6] == 0u);
    /* steps and a changed sound in pattern 0, a step alone in pattern 1 (their sounds, written out once and named),
     * the stock sounds by hand in pattern 2 with no steps, and with a step in pattern 3 */
    core_pick_pattern(&F_core, 0);
    core_step_toggle(&F_core, 0, 0, 3, 100);
    F_prj.bpm = 97;
    core_pick_pattern(&F_core, 1);
    core_step_toggle(&F_core, 0, 0, 7, 100);
    core_pick_pattern(&F_core, 2);
    {
        uint32_t f = core_lock(&F_core);
        sset_copy(&F_prj, F_core.defs);
        core_unlock(&F_core, f);
    }
    CHECK(!core_pattern_empty(&F_core, 2));
    core_pick_pattern(&F_core, 3);
    sset_copy(&F_prj, F_core.defs);
    core_step_toggle(&F_core, 1, 1, 0, 100);
    core_pick_pattern(&F_core, 4);    /* (a fifth, with nothing: never used) */
    CHECK(core_commit(&F_core) == 0);
    {
        sentry_t e;
        uint32_t len;
        sset_bank_entry(&F_prj, 0, &len, &e);
        CHECK(e.kind == SSK_LIT && e.plen > PATTERN_PACK_EMPTY);
        sset_bank_entry(&F_prj, 1, &len, &e);
        CHECK(e.kind == SSK_LIT && e.plen > PATTERN_PACK_EMPTY);   /* (97 BPM is pattern 0's alone) */
        sset_bank_entry(&F_prj, 2, &len, &e);
        CHECK(len > 1u && e.kind == SSK_DEFAULT && e.plen == len - 1u);   /* (its LEN 32 is not the stock pattern's) */
        sset_bank_entry(&F_prj, 3, &len, &e);
        CHECK(e.kind == SSK_DEFAULT && e.plen > PATTERN_PACK_EMPTY);
        CHECK(F_prj.bank_len[4] == 0u && F_prj.bank_len[5] == 0u);
    }
    core_pick_pattern(&F_core, 2);
    CHECK(is_stock(&F_prj) && fx_pat()->trk[0].len == 32u);
    core_pick_pattern(&F_core, 3);
    CHECK(is_stock(&F_prj) && (pattern_step(fx_pat(), 1, 0)->flags & SF_TRIG));
    core_pick_pattern(&F_core, 1);
    CHECK(is_mine(&F_prj) && F_prj.bpm == 90u);
    core_pick_pattern(&F_core, 0);
    CHECK(F_prj.bpm == 97u && F_prj.trk[0].engine == ENG_BASS);
    CHECK(core_commit(&F_core) == 0);
    len0 = fx_pat()->trk[0].len;      /* (pattern 0 went to 5/8 above: its lengths with the bar) */
    memcpy(&keep, &F_prj, sizeof keep);
    /* the format untouched: the same bytes on a device with no defaults of its own (cleared) read the same sounds
     * and steps in every pattern that holds any; a pattern never used is the stock one there */
    CHECK(project_valid(&keep) && keep.version == PROJECT_VERSION);
    CHECK(core_udefs_put(&F_core, 0) == 0 && !core_udefs());
    memcpy(&F_prj, &keep, sizeof keep);
    core_reload(&F_core);
    p = fx_pat();
    CHECK(F_prj.bpm == 97u && F_prj.trk[0].engine == ENG_BASS && F_prj.trk[4].engine == ENG_KIT
          && (pattern_step(p, 0, 3)->flags & SF_TRIG) && p->trk[0].len == len0 && p->beats == 5u && p->unit == SIG_8);
    core_pick_pattern(&F_core, 1);
    CHECK(is_mine(&F_prj) && (pattern_step(fx_pat(), 0, 7)->flags & SF_TRIG) && fx_pat()->trk[5].len == 32u);
    core_pick_pattern(&F_core, 2);
    CHECK(is_stock(&F_prj) && fx_pat()->trk[0].len == 32u);
    core_pick_pattern(&F_core, 3);
    CHECK(is_stock(&F_prj) && (pattern_step(fx_pat(), 1, 0)->flags & SF_TRIG));
    core_pick_pattern(&F_core, 5);
    CHECK(is_stock(&F_prj) && fx_pat()->trk[0].len == 16u && F_prj.bpm == 120u);
    core_pick_pattern(&F_core, 0);
    {   /* .. and written back there, the patterns that hold anything are the same bytes */
        uint32_t i, len, len2;
        CHECK(core_commit(&F_core) == 0);
        for (i = 0; i < 4u; i++) {
            const uint8_t *a = project_bank_get(&F_prj, i, &len), *b = project_bank_get(&keep, i, &len2);
            CHECK(len == len2 && !memcmp(a, b, len));
        }
    }
    /* back under the defaults: the same again */
    CHECK(core_udefs_put(&F_core, r) == 0);
    memcpy(&F_prj, &keep, sizeof keep);
    core_reload(&F_core);
    CHECK(F_prj.bpm == 97u && fx_pat()->trk[0].len == len0);
    core_pick_pattern(&F_core, 5);
    CHECK(is_mine(&F_prj) && fx_pat()->trk[0].len == 32u);
    /* RESET ALL: the pattern never used, theirs: engines, tempo, LEN, 3/4 */
    core_pick_pattern(&F_core, 0);
    core_set_engine(&F_core, 0, ENG_ORGAN);
    core_set_sig(&F_core, 7, SIG_8);
    CHECK(core_reset_all(&F_core) == 0);
    p = fx_pat();
    CHECK(is_mine(&F_prj) && p->trk[0].len == 32u && p->beats == 3u && p->unit == SIG_4 && pattern_blank_len(p, 32)
          && core_pattern_empty(&F_core, 0));
    CHECK(core_commit(&F_core) == 0 && F_prj.bank_len[0] == 0u);
    /* a project saved with its pattern never used: loaded under the defaults, their LEN and time again */
    memcpy(&keep, &F_prj, sizeof keep);
    core_reload(&F_core);
    CHECK(is_mine(&F_prj) && fx_pat()->trk[0].len == 32u && fx_pat()->beats == 3u);
    /* a record with LEN 16: a pattern with no steps and the stock sounds keeps one byte (never an entry of none,
     * which would read as theirs) */
    memcpy(w, r, sizeof w);
    w[UD_LEN] = 16;
    CHECK(core_udefs_put(&F_core, w) == 0);
    new_project();
    core_pick_pattern(&F_core, 8);
    sset_copy(&F_prj, F_core.defs);
    core_pick_pattern(&F_core, 0);
    {
        uint32_t len;
        const uint8_t *b = project_bank_get(&F_prj, 8, &len);
        CHECK(len == 1u && b[0] == SSET_T_DEFAULT);
    }
    core_pick_pattern(&F_core, 8);
    CHECK(is_stock(&F_prj) && fx_pat()->trk[0].len == 16u);
    core_pick_pattern(&F_core, 0);
    /* every track another engine than the stock one: the largest set a record makes still fits */
    for (t = 0; t < GROOVE_TRACKS; t++)
        w[UD_ENG + t] = (uint8_t)(t == 3u || t == 5u ? ENG_KIT : project_default_engine(t) == ENG_PIANO ? ENG_HORN : ENG_PIANO);
    CHECK(core_udefs_put(&F_core, w) == 0);
    new_project();
    CHECK(F_prj.trk[3].engine == ENG_KIT && F_prj.trk[0].engine == ENG_PIANO && project_valid(&F_prj));
    /* a full bank: a pattern that must now be written out and has no room is refused whole, as any other */
    CHECK(core_udefs_put(&F_core, r) == 0);
    new_project();
    core_step_toggle(&F_core, 0, 0, 0, 100);
    {
        uint8_t *at;
        uint32_t room;
        CHECK(core_commit(&F_core) == 0);
        room = GROOVE_BANK_BYTES - project_bank_used(&F_prj);
        CHECK(project_bank_resize(&F_prj, 63, room - 2u, &at) == 0);
        memset(at, 0, room - 2u);
        at[0] = 'G', at[1] = 'P', at[2] = (uint8_t)PATTERN_VERSION;
        at[room - 3u] = SSET_T_DEFAULT;
        CHECK(core_pick_pattern(&F_core, 1) == 0);   /* (pattern 0 as it was: no more bytes) */
        core_step_toggle(&F_core, 0, 0, 1, 100);
        F_prj.bpm = 133;              /* (its own sounds: a set to write, and no room) */
        CHECK(core_pick_pattern(&F_core, 0) == -1 && F_core.pat_cur == 1u && F_prj.bpm == 133u);
        CHECK(project_bank_resize(&F_prj, 63, 0, &at) == 0);
        CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bpm == 90u);
    }
    core_udefs_put(&F_core, 0);
    fx_reset();
    CHECK(is_stock(&F_prj) && !core_udefs());
}

/* Both ways across a firmware without the layer (0.4.1 brought it with PROJECT_VERSION 18 and PATTERN_VERSION 11
 * unchanged from 0.4.0; 0.4.2's 19 and 12 are another matter, the six-note steps: an 0.4.0 device no longer reads
 * these files, a device of this version with no defaults set does, the same way). With no defaults set every branch of
 * the layer is 0.4.0's own code path (the entry reader, seq/sset.c sentry_parse, and the pattern reader are not
 * touched), so "read with none set" is how a 0.4.0 device reads the bytes; checked once against 6e865e4's sources
 * built beside these (the same eight lines from both).
 * (a) made by 0.4.1 under defaults: steps with their own sounds, steps with the player's, no steps with the stock
 * sounds at the player's LEN (packed, the stock set's byte), steps with the stock sounds, no steps with the stock
 * sounds at LEN 16 (the 1-byte mark), patterns never used (no bytes), and one never used on show at the save.
 * (b) made with none set (0.4.0's bytes: no bytes for an empty pattern), read under defaults */
static uint32_t set_crc(const project_t *p)
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t o, c = 0;
    for (o = 0; o < SSET_HEAD; o++)
        if (sset_is(o))
            c = jstore_crc32(c, b + o, 1);
    return c;
}

static void test_compat(void)
{
    uint8_t r[UDEFS_BYTES];
    uint32_t t, len, crc0, crc1, stock;
    const uint8_t *b;
    fx_reset();
    stock = set_crc(&F_prj);
    mine(r);
    CHECK(core_udefs_put(&F_core, r) == 0);
    new_project();
    core_step_toggle(&F_core, 0, 0, 3, 100);
    F_prj.bpm = 97;
    crc0 = set_crc(&F_prj);
    core_pick_pattern(&F_core, 1);
    core_step_toggle(&F_core, 0, 0, 7, 100);
    crc1 = set_crc(&F_prj);
    core_pick_pattern(&F_core, 2);
    sset_copy(&F_prj, F_core.defs);
    core_pick_pattern(&F_core, 3);
    sset_copy(&F_prj, F_core.defs);
    core_step_toggle(&F_core, 1, 1, 0, 100);
    core_pick_pattern(&F_core, 4);
    sset_copy(&F_prj, F_core.defs);
    for (t = 0; t < GROOVE_TRACKS; t++)
        core_set_len(&F_core, t, 16);
    core_pick_pattern(&F_core, 7);
    core_pick_pattern(&F_core, 6);
    CHECK(core_commit(&F_core) == 0);
    b = project_bank_get(&F_prj, 4, &len);
    CHECK(len == 1u && b[0] == SSET_T_DEFAULT);                      /* the mark */
    CHECK(F_prj.bank_len[5] == 0u && F_prj.bank_len[6] == 0u && F_prj.bank_len[7] == 0u);
    CHECK(F_prj.version == PROJECT_VERSION && PROJECT_VERSION == 19u && PATTERN_VERSION == 12u);
    {   /* every entry is one the unchanged reader knows: no bytes, the stock set's byte, a name, a set written out */
        sentry_t e;
        for (t = 0; t < GROOVE_PATTERNS; t++) {
            b = sset_bank_entry(&F_prj, t, &len, &e);
            CHECK(e.kind == SSK_DEFAULT || e.kind == SSK_REF || e.kind == SSK_LIT);
            CHECK(!e.plen || (b[0] == 'G' && b[1] == 'P' && b[2] == PATTERN_VERSION && !pattern_unpack(&F_pat[1], b, e.plen)));
        }
    }
    memcpy(&keep, &F_prj, sizeof keep);
    /* (a) read with none set, as 0.4.0 reads it */
    CHECK(core_udefs_put(&F_core, 0) == 0);
    memcpy(&F_prj, &keep, sizeof keep);
    CHECK(project_valid(&F_prj));
    core_reload(&F_core);
    /* the pattern on show, never used: the sounds the file holds for it (the player's), a stock pattern's LEN and time */
    CHECK(F_core.pat_cur == 6u && set_crc(&F_prj) == crc1 && fx_pat()->trk[0].len == 16u && fx_pat()->beats == 4u);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && set_crc(&F_prj) == crc0 && F_prj.bpm == 97u
          && (pattern_step(fx_pat(), 0, 3)->flags & SF_TRIG) && fx_pat()->trk[0].len == 32u && fx_pat()->beats == 3u);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && set_crc(&F_prj) == crc1 && F_prj.bpm == 90u
          && (pattern_step(fx_pat(), 0, 7)->flags & SF_TRIG) && fx_pat()->trk[0].len == 32u);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && set_crc(&F_prj) == stock && fx_pat()->trk[0].len == 32u);
    CHECK(core_pick_pattern(&F_core, 3) == 0 && set_crc(&F_prj) == stock && (pattern_step(fx_pat(), 1, 0)->flags & SF_TRIG));
    /* the mark, and a pattern never used: an empty pattern with the stock defaults (120 BPM, 16 steps, 4/4) */
    CHECK(core_pick_pattern(&F_core, 4) == 0 && set_crc(&F_prj) == stock && F_prj.bpm == 120u
          && fx_pat()->trk[0].len == 16u && pattern_blank(fx_pat()) && core_pattern_empty(&F_core, 4));
    CHECK(core_pick_pattern(&F_core, 5) == 0 && set_crc(&F_prj) == stock && F_prj.bpm == 120u
          && fx_pat()->trk[0].len == 16u && fx_pat()->beats == 4u && core_pattern_empty(&F_core, 5));
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    CHECK(F_prj.bank_len[4] == 0u && F_prj.bank_len[5] == 0u);       /* (saved there: no bytes, as it writes one) */
    /* (b) made with none set: steps in 0 (its own tempo) and 2, the rest never used, pattern 1 on show at the save */
    fx_reset();
    core_step_toggle(&F_core, 0, 0, 5, 100);
    F_prj.bpm = 133;
    crc0 = set_crc(&F_prj);
    core_pick_pattern(&F_core, 2);
    core_step_toggle(&F_core, 1, 1, 9, 100);
    core_pick_pattern(&F_core, 1);
    CHECK(core_commit(&F_core) == 0 && F_prj.bank_len[1] == 0u && F_prj.bank_len[3] == 0u && F_prj.bank_len[0] > 0u);
    memcpy(&keep, &F_prj, sizeof keep);
    CHECK(core_udefs_put(&F_core, r) == 0);
    memcpy(&F_prj, &keep, sizeof keep);
    core_reload(&F_core);
    /* on show: what the file holds for it, untouched (the stock sounds it was saved with, 16 steps) */
    CHECK(F_core.pat_cur == 1u && set_crc(&F_prj) == stock && fx_pat()->trk[0].len == 16u);
    /* the patterns with content: untouched */
    CHECK(core_pick_pattern(&F_core, 0) == 0 && set_crc(&F_prj) == crc0 && F_prj.bpm == 133u
          && (pattern_step(fx_pat(), 0, 5)->flags & SF_TRIG) && fx_pat()->trk[0].len == 16u && fx_pat()->beats == 4u);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && set_crc(&F_prj) == stock && F_prj.bpm == 120u
          && (pattern_step(fx_pat(), 1, 9)->flags & SF_TRIG) && fx_pat()->trk[0].len == 16u);
    /* its empty patterns: the player's defaults */
    CHECK(core_pick_pattern(&F_core, 3) == 0 && is_mine(&F_prj) && fx_pat()->trk[0].len == 32u);
    CHECK(core_pick_pattern(&F_core, 40) == 0 && is_mine(&F_prj) && fx_pat()->trk[11].len == 32u);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bpm == 133u);
    {   /* .. and the patterns with content are still the bytes 0.4.0 wrote */
        uint32_t l2;
        const uint8_t *a = project_bank_get(&F_prj, 0, &len), *k = project_bank_get(&keep, 0, &l2);
        CHECK(len == l2 && !memcmp(a, k, len));
        a = project_bank_get(&F_prj, 2, &len), k = project_bank_get(&keep, 2, &l2);
        CHECK(len == l2 && !memcmp(a, k, len));
    }
    core_udefs_put(&F_core, 0);
    fx_reset();
}

void test_udefs(void)
{
    test_record();
    test_frames();
    test_layer();
    test_compat();
}
