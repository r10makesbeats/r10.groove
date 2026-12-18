/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The on-device bench (bench.h), a dev tool (0.4.3, docs/REMOTE.md § The bench): built in by a dev build only
 * (./build.sh --dev: tools/gen_dev.py's grv_dev.h says GROOVE_DEV 1), the host's builds (PLAT_HOST: the simulator's
 * scenarios) and the unit tests (-DGROOVE_DEV=1). A release build's is the stub at the end: about 30 KB of flash
 * and 2 KB of RAM back. This is the last unit the build links (app/fm1.toml o2), and nothing outside it differs
 * between the two builds, so every other function sits at the same address in both: a single engine's bench row
 * moves by ~14 % with the code's place alone, and the dev build must time the layout that ships */
#include <stddef.h>
#include "bench.h"
#include "../core/remote.h"
#ifdef __has_include
#if __has_include("grv_dev.h")
#include "grv_dev.h"
#endif
#endif

bench_io_t bench_io;

/* what only the bench calls in the other units, kept in a release too: the linker drops a function nothing calls, and
 * these sit among the code, so leaving them out would move all that comes after them (the same addresses: above).
 * Read through volatile so that the compiler cannot drop the table (328 B of code with core.c voice_event) */
static void (*const volatile KEEP[])(void) = {(void (*)(void))fxi_set, (void (*)(void))core_block_events,
                                              (void (*)(void))rg_cat_dec1};



#if defined(PLAT_HOST) || (defined(GROOVE_DEV) && GROOVE_DEV)
#include "../voice/chain.h"
#include "../engines/va.h"
#include "../engines/fm2.h"
#include "../engines/bass.h"
#include "../engines/strings.h"
#include "../engines/brass.h"
#include "../engines/kit_hat_smp.h"   /* (MI_FL: the CIRCUIT hats' recording, read as words) */
#include "../engines/keys.h"
#include "../engines/sub.h"
#include "../engines/organ.h"
#include "../engines/mallets.h"
#include "../engines/ensemble.h"
#include "../engines/flute.h"
#include "../engines/choir.h"
#include "../engines/texture.h"
#include "../engines/osc.h"
#include "../engines/acid.h"

/* One set per firmware image. Host and unit builds exercise the union.
 * Cache needs some engine and insert rows as prerequisites (want below).
 * The noteon mask also requests span and stays in the calibration build. */
#if defined(PLAT_HOST) || (!defined(DEV_CAL) && !defined(DEV_LIVE) && !defined(DEV_LAB))
#define DEV_CAL 1
#define DEV_LIVE 1
#define DEV_LAB 1
#endif
#ifndef DEV_CAL
#define DEV_CAL 0
#endif
#ifndef DEV_LIVE
#define DEV_LIVE 0
#endif
#ifndef DEV_LAB
#define DEV_LAB 0
#endif
#define LIVE_MASK ((1u << BK_SONG) | (1u << BK_LIVE) | BENCH_ONLY_LIVEX)
#define LAB_MASK ((1u << BK_CONT) | (1u << BK_CACHE) | (1u << BK_MICRO))
#define ALL_MASK ((1u << BENCH_ONLY_BITS) - 1u)
#define CAL_MASK (ALL_MASK & ~(LIVE_MASK | LAB_MASK))
#define BUILT_MASK ((DEV_CAL ? CAL_MASK : 0u) | (DEV_LIVE ? LIVE_MASK : 0u) | (DEV_LAB ? LAB_MASK : 0u))

typedef char grv_bench_snap[BENCH_SNAP_BYTES == offsetof(project_t, bank_len) ? 1 : -1];

/* ---------------------------------------------------------------- the items --- */
/* each engine's variants whose cost differs (bench.h), by engine id; MIDI has no voice */
static const uint8_t NVAR[ENG_COUNT] = {DRUM_COUNT, 3, 3, 2, 2, BR_NINSTR, KEYS_MODELS, 0, 2, 2, MAL_MODELS, 1,
                                        1, 2, 0, TX_MODELS, 1, 1, 1};   /* (id 14 retired, 0.5.2: none) */
static const char *const ENG_NAME[ENG_COUNT] = ENGINE_NAMES;
static const char *const INS_NAME[FX_INSERT_COUNT] = {"NONE",   "SAT",    "CLIP",  "COMP",    "CHORUS",
                                                     "EQ3",    "DJFILT", "CRUSH", "TAPE",    "VINYL",
                                                     "DUCK",   "PHASER", "GATE",  "FUZZ",    "SAMPLER",
                                                     "TRANSIENT", "RING", "CODEC"};
static const char *const PIN_NAME[FXP_COUNT] = {
    "STUTTER", "TAPESTOP", "SWEEPLP", "SWEEPHP", "CRUSH", "BRAKE",  "CHOP",  "PITCHDROP", "FREEZE", "REVERSE", "RADIO",
    "PUMP",    "OCTDOWN",  "WOBBLE",  "HALFTIME", "ROLL", "SCRATCH", "BACKSPIN", "SPINUP", "THROW", "WASH",
    "ECHOOUT", "RISER",    "KILLLO",  "KILLMID", "KILLHI", "JET",   "VOWEL", "RING",      "GRAIN",  "OCTUP",  "DOUBLE"};

static const char *const MI_NAME[MI_COUNT] = {"LOOP", "FADD", "FMUL", "FMAC", "FDIV", "F2I", "I2F", "LD16",
                                             "ST16", "STLD", "POOL", "BSS", "FLASH16", "DENORM", "BRANCH", "CALL",
                                             "EXP2", "SINT", "OSCSIN", "CONV24", "TICK"};
/* the engines whose voice the stage items split (engine, variant): the dear ones and a cheap one (the floor) */
static const uint8_t STAGE_ITEMS[][2] = {{ENG_VA, 0},     {ENG_VA, 1},      {ENG_FM2, 1},     {ENG_STRINGS, 0},
                                         {ENG_BRASS, 0},  {ENG_CHOIR, 1},   {ENG_ORGAN, 1},
                                         {ENG_KIT, 0},    {ENG_KIT, 6},     {ENG_BASS, 0},    {ENG_KEYS, 1},
                                         {ENG_MALLETS, 0}, {ENG_ENSEMBLE, 0}};
#define STAGE_N (sizeof STAGE_ITEMS / sizeof STAGE_ITEMS[0])
#define ST_N 9u
static const char *const ST_ENG[ST_N] = {"zero", "eng", "svf", "add", "ctl", "tick", "set", "loadd", "up"};
/* (0.4.4) the stage items' rate (it->rate's bits 4-5; the stage in bits 0-3) and its profile stage */
#define ST_RSH(r) ((uint32_t)(r) >> 4)
#define ST_K(r) ((uint32_t)(r) & 15u)
static const uint8_t ST_PF[ST_N] = {PF_ZERO, PF_ENG, PF_SVF, PF_ADD, PF_CTL, PF_TICK, PF_SET, PF_LOADD, PF_UP};
static const char *const BW_NAME[BW_COUNT] = {"4va", "master SAMPLER", "REVERB"};
static const char *const BC_NAME[BC_COUNT] = {"VA8 m1", "KEYS8", "mixed8", "mixed8 fx", "sends", "master SAMPLER"};
static const char *const CP_NAME[CP_CORE1] = {"begin", "seq", "split", "disp", "voices", "tracks", "wait", "faders",
                                              "sends", "pins", "master", "click", "tail1", "total"};
static const char *const CJ_NAME[CP_N - CP_CORE1] = {"hand", "voices", "tracks", "tail", "total"};   /* (the job's) */
/* a live item's worst block and late means: the stages a row (bench.h BENCH_LIVE_GROUPS; 0xFF: none), the job's as
 * one word each (c2voices) so a row reads "key value key value" */
static const uint8_t LIVE_GROUP[BENCH_LIVE_GROUPS][4] = {{CP_BEGIN, CP_SEQ, CP_SPLIT, CP_DISPATCH},
                                                         {CP_VOICES, CP_TRACKS, CP_WAIT, 0xFF},
                                                         {CP_FADERS, CP_SENDS, CP_PINS, 0xFF},
                                                         {CP_MASTER, CP_CLICK, CP_TAIL1, 0xFF},
                                                         {CP_TOTAL, CP_J_HAND, CP_J_TAIL, 0xFF},
                                                         {CP_J_VOICES, CP_J_TRACKS, CP_J_TOTAL, 0xFF}};
static const char *const CJ_WORD[CP_N - CP_CORE1] = {"c2hand", "c2voices", "c2tracks", "c2tail", "c2total"};
/* the noteon rows' engines (bench.h BK_NOTEON): what LOFI plays, and the heavy ones */
static const uint8_t NO_ENG[] = {ENG_KIT,    ENG_BASS,  ENG_KEYS,    ENG_SUB,     ENG_FM2,   ENG_STRINGS,
                                 ENG_FLUTE,  ENG_CHOIR, ENG_MALLETS, ENG_TEXTURE, ENG_VA,    ENG_PIANO,
                                 ENG_HORN,   ENG_BRASS, ENG_ORGAN,   ENG_ENSEMBLE, ENG_ACID};   /* (0.4.4: the
                                                                           * last three, every engine timed) */
#define NO_N (sizeof NO_ENG / sizeof NO_ENG[0])
static const char *const NP_NAME[NP_N] = {"scan", "zero", "cost", "lfo", "eng", "lane", "ctl"};
/* the cache rows' 8 engines (each its variant 0) and inserts (bench.h BK_CACHE) */
static const uint8_t BC_ENG[8] = {ENG_KEYS, ENG_STRINGS, ENG_CHOIR, ENG_TEXTURE, ENG_FLUTE, ENG_BASS, ENG_SUB,
                                  ENG_MALLETS};
static const uint8_t BC_INS[8] = {FX_TAPE, FX_SAT, FX_COMP, FX_CHORUS, FX_EQ3, FX_DJFILTER, FX_CRUSH, FX_PHASER};
static const char *const ST_MIX[BENCH_STAGES] = {"clear", "begin", "seq", "voices", "tracks", "sends", "master",
                                                "tail"};

static uint32_t vmax(uint32_t e, uint32_t var)
{
    uint32_t cap = e == ENG_KIT ? 4u : e == ENG_SUB ? (var ? 1u : 4u) : VPOOL_CAP[e];
    return cap < 4u ? cap : 4u;
}

/* an item runs when its kind is asked for (bench.h: only; 0 all), or a kind that is stands on it: the empty pool
 * (the eng and cache rows take it off), the job's hand-over (the eng rows' c2 figures), the cache rows' own
 * single-voice eng rows and typ mono fx rows */
static int want(uint32_t only, uint32_t kind, uint32_t id, uint32_t var, uint32_t rate, uint32_t n)
{
    uint32_t t;
    if (!only || (only & (kind == BK_LIVE && id ? BENCH_ONLY_LIVEX : kind == BK_SPAN ? 1u << BK_NOTEON : 1u << kind)))
        return 1;
    if (kind == BK_POOL)
        return (only & (1u << BK_ENG | 1u << BK_CACHE)) != 0u;
    if (kind == BK_C2JOB)
        return (only & (1u << BK_ENG)) != 0u;
    if (!(only & (1u << BK_CACHE)))
        return 0;
    if (kind == BK_ENG && !rate && n == 1u) {
        if (id == ENG_VA && var == 1u)
            return 1;
        for (t = 0; t < 8u && !var; t++)
            if (BC_ENG[t] == id)
                return 1;
    }
    for (t = 0; t < 8u && kind == BK_INS && !var && !n; t++)
        if (BC_INS[t] == id)
            return 1;
    return 0;
}

/* the idx-th item, in the order they run; the count when idx is past the end (it then returns 0) */
static uint32_t walk(uint32_t only, uint32_t idx, bench_item_t *it, int *found)
{
    uint32_t k = 0, e, v, r, s;
#define EMIT(K, I, V, R, N)                                                                                    \
    do {                                                                                                       \
        if (want(only, (K), (I), (V), (R), (N)) && k++ == idx) {                                               \
            it->kind = (uint8_t)(K), it->id = (uint8_t)(I), it->var = (uint8_t)(V), it->rate = (uint8_t)(R); \
            it->voices = (uint8_t)(N);                                                                         \
            *found = 1;                                                                                        \
            return k;                                                                                          \
        }                                                                                                      \
    } while (0)
    *found = 0;
    only = only ? only & BUILT_MASK : BUILT_MASK;
    if (!only)
        return 0;
    EMIT(BK_POOL, 0, 0, 0, 0);
    EMIT(BK_C2JOB, 0, 0, 0, 0);
    EMIT(BK_SONG, 0, 0, 0, 0);        /* (first: the project as it was; its 13 rows, one item) */
    EMIT(BK_LIVE, 0, 0, 0, 0);        /* (0.2.9: the same project through the real path, governed; then as written) */
    EMIT(BK_LIVE, 1, 0, 0, 0);
    for (e = 0; e < ENG_COUNT; e++)
        for (v = 0; v < NVAR[e]; v++)
            for (r = 0; r < ENGINE_RATES; r++) {
                EMIT(BK_ENG, e, v, r, 1);
                if (vmax(e, v) > 1u)
                    EMIT(BK_ENG, e, v, r, vmax(e, v));
            }
    for (v = 0; v < 2u; v++) {
        EMIT(BK_POST, ENG_ORGAN, v, 0, 0);
        EMIT(BK_POST, ENG_ENSEMBLE, v, 0, 0);
    }
    for (e = 1; e < FX_INSERT_COUNT; e++)
        for (v = 0; v < 2u; v++)
            for (s = 0; s < 2u; s++)
                EMIT(BK_INS, e, v, 0, s);
    for (e = 0; e < 2u; e++)
        for (v = 0; v < 2u; v++)
            EMIT(BK_SEND, e, v, 0, 0);
    EMIT(BK_MASTER, 0, 0, 0, 0);
    EMIT(BK_MASTER, 0, 1, 0, 0);
    for (e = 0; e < FXP_COUNT; e++)       /* each punch-in at its defaults, then at its knobs' dearest ends */
        for (v = 0; v < 2u; v++)
            EMIT(BK_PIN, e, v, 0, 0);
    EMIT(BK_MIX, 0, 0, 0, 0);
    EMIT(BK_MIX, 1, 0, 0, BENCH_MIX_VOICES);
    EMIT(BK_MIXQ, 1, 0, 0, BENCH_MIX_VOICES);   /* (0.2.7: "mix 8va" against its stages) */
    EMIT(BK_MIXP, 1, 0, 0, BENCH_MIX_VOICES);
    EMIT(BK_MIXP, 1, 1, 0, BENCH_MIX_VOICES);   /* (var 1: the render's own stage profile off: no clock reads) */
    for (s = 0; s < CP_CORE1; s++)
        EMIT(BK_MIXCP, 1, 0, s, BENCH_MIX_VOICES);
    for (e = 0; e < MI_COUNT; e++)
        EMIT(BK_MICRO, e, 0, 0, 0);
    for (e = 0; e < STAGE_N; e++)
        for (s = 0; s < 6u; s++)
            EMIT(BK_STAGE, STAGE_ITEMS[e][0], STAGE_ITEMS[e][1], s, vmax(STAGE_ITEMS[e][0], STAGE_ITEMS[e][1]));
    for (v = 0; v < ENGINE_RATES; v++)   /* (0.4.4) one VA voice at each rate, the lowered set's stages too: what a
                                          * 22 / 11 kHz track costs over a 44 kHz one ("stage VA m0 v1 r22 set") */
        for (s = 0; s < ST_N; s++)
            if (v || s < 6u)
                EMIT(BK_STAGE, ENG_VA, 0, s | v << 4, 1);
    for (e = 0; e < 2u; e++)
        for (s = 0; s < BENCH_STAGES; s++)
            EMIT(BK_MIXST, e, 0, s, e ? BENCH_MIX_VOICES : 0u);
    for (e = 0; e < BW_COUNT; e++)    /* the contention: each work on the first core, then on the second */
        for (v = 0; v < 2u; v++)
            EMIT(BK_CONT, e, v, 0, e == BW_VOICES ? 4u : 0u);
    for (e = 0; e < BC_COUNT; e++)    /* the code cache (after the eng and fx rows it sums) */
        EMIT(BK_CACHE, e, 0, 0, 8);
    for (e = 0; e < NO_N; e++) {      /* (0.2.10) a note-on: cold and warm, a chord, each part */
        EMIT(BK_NOTEON, NO_ENG[e], 0, 0, 1);
        EMIT(BK_NOTEON, NO_ENG[e], 1, 0, vmax(NO_ENG[e], 0));
        for (s = 0; s < NP_N; s++)
            EMIT(BK_NOTEON, NO_ENG[e], 2, s, 1);
    }
    EMIT(BK_SPAN, BC_MIXED8, 0, 0, 8);
#undef EMIT
    return k;
}

int bench_item(uint32_t only, uint32_t idx, bench_item_t *it)
{
    int found;
    (void)walk(only, idx, it, &found);
    return found;
}

uint32_t bench_items(uint32_t only)
{
    bench_item_t it;
    int found;
    return walk(only, 0xFFFFFFFFu, &it, &found);
}

/* --------------------------------------------------------------- main loop --- */
int bench_start(bench_t *b, core_t *c, void *snap, uint32_t snap_bytes, uint32_t flags, uint32_t only)
{
    const uint8_t *p = (const uint8_t *)c->prj;
    uint8_t *q = (uint8_t *)snap, *z = (uint8_t *)b;
    uint32_t i;
    if (!bench_dev_supports(only))
        return BENCH_ABSENT;
    if (c->seq.tp.playing || c->seq.tp.req_play)
        return BENCH_PLAYING;
    if (bench_io.active || bench_io.done)
        return BENCH_BUSY;
    if (!snap || snap_bytes < BENCH_SNAP_BYTES || !c->bufs)
        return BENCH_NOROOM;
    for (i = 0; i < BENCH_SNAP_BYTES; i++)
        q[i] = p[i];
    for (i = 0; i < (uint32_t)sizeof *b; i++)
        z[i] = 0;
    bench_io.live = 0;                /* (the app's io as a fresh bench's: plat, the app's hooks, kept) */
    bench_io.item = 0;
    bench_io.rw = bench_io.rr = 0;
    b->snap = snap;
    b->hk = c->hk;
    b->vlv = c->vlv.on;               /* (the debt valve: off but in the live items, bench.h) */
    c->vlv.on = 0;
    bench_io.only = only & ((1u << BENCH_ONLY_BITS) - 1u);
    bench_io.total = (uint16_t)bench_items(bench_io.only);
    b->fresh = 1;
    b->c2on = (uint8_t)(c->hk.cpu2_on && c->hk.cpu2_run && c->hk.cpu2_wait && c->hk.ticks && c->hk.cpu2_on());
    bench_io.c2ok = (uint8_t)((flags & BENCH_CORE2) && b->c2on);
    b->seed = 0x1234567u;
    b->sheds = c->vp.sheds;
    b->steals = c->vp.steals;
    bench_io.active = 1;              /* (last: the render takes it over from its next block) */
    return BENCH_OK;
}

int bench_pop(bench_t *b, bench_res_t *r)
{
    if (bench_io.rr == bench_io.rw)
        return 0;
    *r = b->res[bench_io.rr % BENCH_RING];
    bench_io.rr++;
    return 1;
}

static void cat_rate(char *t, uint32_t *k, uint32_t max, uint32_t rsh)
{
    rg_cat(t, k, max, rsh == 2u ? " r11" : rsh == 1u ? " r22" : " r44");
}

/* Shared by the row formats to keep the dev image in the same slot as the release. */
static __attribute__((noinline)) void cat_pm(char *t, uint32_t *k, uint32_t max, float pm)
{
    rg_cat(t, k, max, " pm ");
    rg_cat_dec1(t, k, max, pm);
}

static __attribute__((noinline)) void cat_ratio(char *t, uint32_t *k, uint32_t max, float a, float b)
{
    int32_t f = b > 0.0f ? (int32_t)(a / b * 100.0f + 0.5f) : 0;
    rg_cat(t, k, max, " x");
    rg_cat_int(t, k, max, f / 100);
    rg_cat(t, k, max, ".");
    rg_cat_int(t, k, max, f % 100 / 10);
    rg_cat_int(t, k, max, f % 10);
}

uint32_t bench_row(const bench_res_t *r, char *t, uint32_t max)
{
    uint32_t k = 0;
    t[0] = 0;
    switch (r->kind) {
    case BK_POOL:
        if (!(DEV_LAB || DEV_CAL))
            return 0;
        rg_cat(t, &k, max, "pool");
        cat_rate(t, &k, max, 0);
        break;
    case BK_C2JOB:
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, "c2 job");
        break;
    case BK_ENG:
        if (!(DEV_LAB || DEV_CAL))
            return 0;
        rg_cat(t, &k, max, "eng ");
        rg_cat(t, &k, max, r->id < ENG_COUNT ? ENG_NAME[r->id] : "?");
        rg_cat(t, &k, max, " m");
        rg_cat_int(t, &k, max, r->var);
        cat_rate(t, &k, max, r->rate);
        rg_cat(t, &k, max, " v");
        rg_cat_int(t, &k, max, r->voices);
        break;
    case BK_POST:
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, "post ");
        rg_cat(t, &k, max, r->id < ENG_COUNT ? ENG_NAME[r->id] : "?");
        rg_cat(t, &k, max, r->flags & BR_MAX ? " max" : " typ");
        break;
    case BK_INS:
        if (!(DEV_LAB || DEV_CAL))
            return 0;
        rg_cat(t, &k, max, "fx ");
        rg_cat(t, &k, max, r->id < FX_INSERT_COUNT ? INS_NAME[r->id] : "?");
        rg_cat(t, &k, max, r->flags & BR_MAX ? " max" : " typ");
        rg_cat(t, &k, max, r->flags & BR_STEREO ? " st" : " mono");
        break;
    case BK_SEND:
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, r->id ? "send REVERB" : "send DELAY");
        rg_cat(t, &k, max, r->flags & BR_MAX ? " max" : " typ");
        break;
    case BK_MASTER:
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, r->flags & BR_MAX ? "master max" : "master typ");
        break;
    case BK_PIN:
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, "pin ");
        rg_cat(t, &k, max, r->id < FXP_COUNT ? PIN_NAME[r->id] : "?");
        if (r->flags & BR_MAX)
            rg_cat(t, &k, max, " max");
        break;
    case BK_MICRO:
        if (!DEV_LAB)
            return 0;
        rg_cat(t, &k, max, "micro ");
        rg_cat(t, &k, max, r->id < MI_COUNT ? MI_NAME[r->id] : "?");
        break;
    case BK_STAGE:                    /* "stage VA m0 v4 eng pm 25.1": a voice's share */
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, "stage ");
        rg_cat(t, &k, max, r->id < ENG_COUNT ? ENG_NAME[r->id] : "?");
        rg_cat(t, &k, max, " m");
        rg_cat_int(t, &k, max, r->var);
        rg_cat(t, &k, max, " v");
        rg_cat_int(t, &k, max, r->voices);
        if (ST_RSH(r->rate) || r->voices == 1u)   /* (0.4.4's rate rows: r44 named too) */
            cat_rate(t, &k, max, ST_RSH(r->rate));
        rg_cat(t, &k, max, " ");
        rg_cat(t, &k, max, ST_ENG[ST_K(r->rate) < ST_N ? ST_K(r->rate) : 0u]);
        break;
    case BK_MIXST:                    /* "mixst empty master pm 30.2": a block's */
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, r->id ? "mixst 8va " : "mixst empty ");
        rg_cat(t, &k, max, ST_MIX[r->rate < BENCH_STAGES ? r->rate : 0u]);
        break;
    case BK_SONG:                     /* "song pm 812.0 max 990.1"; "song T3 KEYS pm 120.4 max 180.2 v2.0" */
        if (!DEV_LIVE)
            return 0;
        rg_cat(t, &k, max, "song");
        if (r->id) {
            rg_cat(t, &k, max, " T");
            rg_cat_int(t, &k, max, r->id);
            rg_cat(t, &k, max, " ");
            rg_cat(t, &k, max, r->var < ENG_COUNT ? ENG_NAME[r->var] : "?");
        }
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        cat_pm(t, &k, max, r->pm);
        rg_cat(t, &k, max, " max ");
        rg_cat_dec1(t, &k, max, r->pm3);
        if (r->id) {
            rg_cat(t, &k, max, " v");
            rg_cat_dec1(t, &k, max, r->pm4);
        }
        return k;
    case BK_LIVE: {                   /* "live LOWLAT pm 1050.3 p50 1010 p90 1300 p99 1580 max 1620" (bench.h) */
        if (!DEV_LIVE)
            return 0;
        uint32_t st = r->rate >= BENCH_LIVE_HEAD ? r->rate - BENCH_LIVE_HEAD : 0u;
        rg_cat(t, &k, max, r->id ? "livex" : "live");
        rg_cat(t, &k, max, r->var == CORE_CPU_POWER ? " POWER" : " LOWLAT");
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        if (r->rate >= BENCH_LIVE_WORST) {   /* (0.2.10) the worst block, the late blocks' means */
            uint32_t mean = r->rate >= BENCH_LIVE_MEAN, w = r->rate - (mean ? BENCH_LIVE_MEAN : BENCH_LIVE_WORST), i;
            const float v[4] = {r->pm, r->pm2, r->pm3, r->pm4};
            rg_cat(t, &k, max, mean ? " lmean" : " worst");
            if (w == 0u && !mean) {   /* "live LOWLAT worst blk 812 pm 1362 on 5/3 off 2/1" */
                rg_cat(t, &k, max, " blk ");
                rg_cat_int(t, &k, max, r->n);
                rg_cat(t, &k, max, " pm ");
                rg_cat_int(t, &k, max, (int32_t)(r->pm + 0.5f));
                rg_cat(t, &k, max, " on ");
                rg_cat_int(t, &k, max, r->b[0]);
                rg_cat(t, &k, max, "/");
                rg_cat_int(t, &k, max, r->b[1]);
                rg_cat(t, &k, max, " off ");
                rg_cat_int(t, &k, max, r->b[2]);
                rg_cat(t, &k, max, "/");
                rg_cat_int(t, &k, max, r->b[3]);
            } else if (w == 1u && !mean) {   /* "live LOWLAT worst spans 3/2 voices 14>19 steal 1 shed 0" */
                rg_cat(t, &k, max, " spans ");
                rg_cat_int(t, &k, max, r->b[0]);
                rg_cat(t, &k, max, "/");
                rg_cat_int(t, &k, max, r->b[1]);
                rg_cat(t, &k, max, " voices ");
                rg_cat_int(t, &k, max, r->b[2]);
                rg_cat(t, &k, max, ">");
                rg_cat_int(t, &k, max, r->b[3]);
                rg_cat(t, &k, max, " steal ");
                rg_cat_int(t, &k, max, (int32_t)r->pm);
                rg_cat(t, &k, max, " shed ");
                rg_cat_int(t, &k, max, (int32_t)r->pm2);
            } else if (w == 0u) {     /* "live LOWLAT lmean n 15 on 2.1/1.4 off 1.0/0.5" */
                rg_cat(t, &k, max, " n ");
                rg_cat_int(t, &k, max, r->n);
                rg_cat(t, &k, max, " on ");
                rg_cat_dec1(t, &k, max, r->pm);
                rg_cat(t, &k, max, "/");
                rg_cat_dec1(t, &k, max, r->pm2);
                rg_cat(t, &k, max, " off ");
                rg_cat_dec1(t, &k, max, r->pm3);
                rg_cat(t, &k, max, "/");
                rg_cat_dec1(t, &k, max, r->pm4);
            } else if (w == 1u) {     /* "live LOWLAT lmean spans 2.3/2.1 noteon 14 none 1" */
                rg_cat(t, &k, max, " spans ");
                rg_cat_dec1(t, &k, max, r->pm);
                rg_cat(t, &k, max, "/");
                rg_cat_dec1(t, &k, max, r->pm2);
                rg_cat(t, &k, max, " noteon ");
                rg_cat_int(t, &k, max, r->n);
                rg_cat(t, &k, max, " none ");
                rg_cat_int(t, &k, max, (int32_t)r->pm3);
            } else {                  /* "live LOWLAT worst begin 12 seq 9 split 14 disp 359": the block's stages */
                const uint8_t *g = LIVE_GROUP[w - 2u < BENCH_LIVE_GROUPS ? w - 2u : 0u];
                for (i = 0; i < 4u && g[i] != 0xFFu; i++) {
                    rg_cat(t, &k, max, " ");
                    rg_cat(t, &k, max, g[i] < CP_CORE1 ? CP_NAME[g[i]] : CJ_WORD[g[i] - CP_CORE1]);
                    rg_cat(t, &k, max, " ");
                    rg_cat_int(t, &k, max, (int32_t)(v[i] + 0.5f));
                }
            }
        } else if (r->rate == 0u) {
            cat_pm(t, &k, max, r->pm);
            rg_cat(t, &k, max, " p50 ");
            rg_cat_int(t, &k, max, (int32_t)(r->pm2 + 0.5f));
            rg_cat(t, &k, max, " p90 ");
            rg_cat_int(t, &k, max, (int32_t)(r->pm3 + 0.5f));
            rg_cat(t, &k, max, " p99 ");
            rg_cat_int(t, &k, max, (int32_t)(r->pm4 + 0.5f));
            rg_cat(t, &k, max, " max ");
            rg_cat_int(t, &k, max, r->n);
        } else if (r->rate == 1u) {   /* "live LOWLAT late 850 of 1723 xr 800" */
            rg_cat(t, &k, max, " late ");
            rg_cat_int(t, &k, max, r->n);
            rg_cat(t, &k, max, " of ");
            rg_cat_int(t, &k, max, (int32_t)r->pm);
            if (r->pm2 >= 0.0f) {
                rg_cat(t, &k, max, " xr ");
                rg_cat_int(t, &k, max, (int32_t)r->pm2);
            }
        } else if (r->rate == 3u && (r->flags & BR_ABORT)) {   /* "livex LOWLAT abort blk 37 debt 2000" */
            rg_cat(t, &k, max, " abort blk ");
            rg_cat_int(t, &k, max, r->n);
            rg_cat(t, &k, max, " debt ");
            rg_cat_int(t, &k, max, (int32_t)r->pm);
        } else if (r->rate == 3u) {   /* "live LOWLAT valve debt 540 admit 12 fast 3 deep 0 mute 0" */
            rg_cat(t, &k, max, " valve debt ");
            rg_cat_int(t, &k, max, (int32_t)r->pm);
            rg_cat(t, &k, max, " admit ");
            rg_cat_int(t, &k, max, r->n);
            rg_cat(t, &k, max, " fast ");
            rg_cat_int(t, &k, max, (int32_t)r->pm2);
            rg_cat(t, &k, max, " deep ");
            rg_cat_int(t, &k, max, (int32_t)r->pm3);
            rg_cat(t, &k, max, " mute ");
            rg_cat_int(t, &k, max, (int32_t)r->pm4);
        } else if (r->rate == 2u) {   /* "live LOWLAT gov 126 105 197 shed 12 steal 3" */
            rg_cat(t, &k, max, " gov ");
            rg_cat_int(t, &k, max, (int32_t)r->pm);
            rg_cat(t, &k, max, " ");
            rg_cat_int(t, &k, max, (int32_t)r->pm2);
            rg_cat(t, &k, max, " ");
            rg_cat_int(t, &k, max, (int32_t)r->pm3);
            rg_cat(t, &k, max, " shed ");
            rg_cat_int(t, &k, max, (int32_t)r->pm4);
            rg_cat(t, &k, max, " steal ");
            rg_cat_int(t, &k, max, r->n);
        } else {                      /* "live LOWLAT c2 voices pm 570.2 max 1100.3" */
            rg_cat(t, &k, max, st < CP_CORE1 ? " " : " c2 ");
            rg_cat(t, &k, max, st < CP_CORE1 ? CP_NAME[st] : CJ_NAME[st < CP_N ? st - CP_CORE1 : 0u]);
            cat_pm(t, &k, max, r->pm);
            rg_cat(t, &k, max, " max ");
            rg_cat_dec1(t, &k, max, r->pm2);
        }
        return k;
    }
    case BK_NOTEON:                   /* "noteon KEYS pm 31.2 warm 12.1 cyc 65180"; "noteon KEYS x4 pm 60.3 cyc .."; */
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, "noteon ");    /* "noteon KEYS part scan pm 1.2 cyc 2507" */
        rg_cat(t, &k, max, r->id < ENG_COUNT ? ENG_NAME[r->id] : "?");
        if (r->var == 1u) {
            rg_cat(t, &k, max, " x");
            rg_cat_int(t, &k, max, r->voices);
        } else if (r->var == 2u) {
            rg_cat(t, &k, max, " part ");
            rg_cat(t, &k, max, NP_NAME[r->rate < NP_N ? r->rate : 0u]);
        }
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        cat_pm(t, &k, max, r->pm);
        if (r->var == 0u) {
            rg_cat(t, &k, max, " warm ");
            rg_cat_dec1(t, &k, max, r->pm2);
        }
        rg_cat(t, &k, max, " cyc ");  /* (the first figure in CPU cycles: 1 per mille = 2,089) */
        rg_cat_int(t, &k, max, (int32_t)(r->pm * (360.0f * 5803.6f / 1000.0f) + 0.5f));
        return k;
    case BK_SPAN:                     /* "span mixed8 pm 467.0 s2 520.1 s4 640.2": one span, two, four */
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, "span mixed8");
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        cat_pm(t, &k, max, r->pm);
        rg_cat(t, &k, max, " s2 ");
        rg_cat_dec1(t, &k, max, r->pm2);
        rg_cat(t, &k, max, " s4 ");
        rg_cat_dec1(t, &k, max, r->pm3);
        return k;
    case BK_MIXQ:                     /* "mixq 8va pm 350.1 p90 380.2 max 512.0": the blocks' spread */
    case BK_MIXP:                     /* "mixp 8va pm 352.0": its total with the bench's profile on */
    case BK_MIXCP:                    /* "mixcp 8va voices pm 250.3": one of the render's own stages */
        if (!DEV_CAL)
            return 0;
        rg_cat(t, &k, max, r->kind == BK_MIXQ ? "mixq 8va" : r->kind == BK_MIXP ? (r->var ? "mixn 8va" : "mixp 8va")
                                                                                  : "mixcp 8va ");
        if (r->kind == BK_MIXCP)
            rg_cat(t, &k, max, CP_NAME[r->rate < CP_CORE1 ? r->rate : 0u]);
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        cat_pm(t, &k, max, r->pm);
        if (r->kind == BK_MIXQ) {
            rg_cat(t, &k, max, " p90 ");
            rg_cat_dec1(t, &k, max, r->pm2);
            rg_cat(t, &k, max, " max ");
            rg_cat_dec1(t, &k, max, r->pm3);
        }
        return k;
    case BK_CACHE:                    /* "cache mixed8 pm 300.1 sum 220.0 x1.36": the block against its rows' sum */
        if (!DEV_LAB)
            return 0;
        rg_cat(t, &k, max, "cache ");
        rg_cat(t, &k, max, BC_NAME[r->id < BC_COUNT ? r->id : 0u]);
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        cat_pm(t, &k, max, r->pm);
        rg_cat(t, &k, max, " sum ");
        rg_cat_dec1(t, &k, max, r->pm4);
        cat_ratio(t, &k, max, r->pm, r->pm4);
        return k;
    case BK_CONT:                     /* "cont 4va c1 pm 120.3 busy 168.2 x1.40": alone, beside the other core's hog */
        if (!DEV_LAB)
            return 0;
        rg_cat(t, &k, max, "cont ");
        rg_cat(t, &k, max, BW_NAME[r->id < BW_COUNT ? r->id : 0u]);
        rg_cat(t, &k, max, r->var ? " c2" : " c1");
        if (r->flags & BR_NONE) {
            rg_cat(t, &k, max, " none");
            return k;
        }
        cat_pm(t, &k, max, r->pm);
        rg_cat(t, &k, max, " busy ");
        rg_cat_dec1(t, &k, max, r->pm2);
        cat_ratio(t, &k, max, r->pm2, r->pm);
        return k;
    default:
        rg_cat(t, &k, max, r->id ? "mix 8va" : "mix empty");
        break;
    }
    if (r->flags & BR_NONE) {
        rg_cat(t, &k, max, r->kind == BK_C2JOB ? " off" : " none");
        return k;
    }
    cat_pm(t, &k, max, r->pm);
    if (r->flags & BR_C2) {
        rg_cat(t, &k, max, " c2 ");
        rg_cat_dec1(t, &k, max, r->pm2);
    }
    if (r->kind == BK_MICRO) {        /* (a loop pass in CPU cycles: 1 per mille = 2,089 cycles, over 256) */
        rg_cat(t, &k, max, " cyc ");
        rg_cat_dec1(t, &k, max, r->pm * (360.0f * 5803.6f / 1000.0f / 256.0f));
    }
    return k;
}

/* ------------------------------------------------------------------ render --- */
static bench_t *grv_bj;               /* the job's bench and machine (one at a time) */
static core_t *grv_bjc;
static void bench_job(uint32_t arg)   /* the second core: the bench's voices, a block */
{
    (void)arg;
    vpool_render(&grv_bjc->vp, &grv_bj->bus, 0, grv_bj->bus.n);
}
static void bench_nop(uint32_t arg) { (void)arg; }

static uint32_t tk(const bench_t *b) { return b->hk.ticks ? b->hk.ticks() : 0u; }

static void noise(bench_t *b, float *x, uint32_t n)
{
    uint32_t i, s = b->seed;
    for (i = 0; i < n; i++) {
        s = s * 1664525u + 1013904223u;
        x[i] = (float)(int32_t)s * (0.3f / 2147483648.0f);
    }
    b->seed = s;
}

static float median(float *v, uint32_t n)
{
    uint32_t i, k;
    if (!n)
        return 0.0f;
    for (i = 1; i < n; i++)           /* (64 at most: insertion sort) */
        for (k = i; k > 0 && v[k] < v[k - 1u]; k--) {
            float t = v[k];
            v[k] = v[k - 1u];
            v[k - 1u] = t;
        }
    return n & 1u ? v[n / 2u] : 0.5f * (v[n / 2u - 1u] + v[n / 2u]);
}

static void fresh_pool(bench_t *b, core_t *c)   /* every voice gone, the pool from scratch (its counters kept) */
{
    vpool_init(&c->vp, &c->seq);
    c->vp.sheds = b->sheds;
    c->vp.steals = b->steals;
}

/* track t at engine e, every parameter at its default, its rate rsh CLEAN, no inserts; a KIT takes kit slot 0 */
static void bench_track(core_t *c, uint32_t t, uint32_t e, uint32_t rsh)
{
    project_t *P = c->prj;
    track_t *T = &P->trk[t];
    param_sel_t sel;
    uint32_t id, u;
    for (u = 0; u < GROOVE_TRACKS; u++)
        if (u != t && P->trk[u].kit == 0u && e == ENG_KIT)
            P->trk[u].kit = KIT_NONE;
    T->engine = (uint8_t)e;
    T->route = ROUTE_INT;
    T->kit = e == ENG_KIT ? 0u : KIT_NONE;
    T->p[PID_INS1] = T->p[PID_INS2] = FX_NONE;
    sel = project_sel(P, t, 0);
    for (id = 0; id < PID_TRACK_COUNT; id++) {
        const param_def_t *d = params_def(&sel, id);
        project_set_base(P, t, 0, id, d ? d->def : 0);
    }
    project_set_base(P, t, 0, PID_RATE, (int32_t)(TRATE_44 + rsh));
    project_set_base(P, t, 0, PID_GRIT, TGRIT_CLEAN);
}

static uint32_t grv_vt;               /* the track variant() sets (0; the cache rows each of theirs) */
static void set0(core_t *c, uint32_t pid, int32_t v) { project_set_base(c->prj, grv_vt, 0, pid, v); }

static void filter_on(core_t *c)
{
    set0(c, PID_FILTER + CH_CUTOFF, 80);
    set0(c, PID_FILTER + CH_RESO, 50);
    set0(c, PID_FILTER + CH_ENVAMT, 40);
    set0(c, PID_LFO1 + CH_DEPTH, 20);
}

/* an engine's variant (bench.h); 1: its notes are one-shots (struck again every BENCH_RESTRIKE blocks) */
static int variant(core_t *c, uint32_t e, uint32_t v)
{
    uint32_t i;
    switch (e) {
    case ENG_KIT:
        for (i = 0; i < 4u; i++)
            project_reset_sound(c->prj, 0, i, v);
        return 1;
    case ENG_BASS:
        set0(c, PID_ENGINE + BASS_STYLE, (int32_t)v);
        return 1;
    case ENG_VA:
        if (v == 1u) {                /* the worst: pulse + sync + sub + noise, the filter */
            set0(c, PID_ENGINE + VA_WAVE1, VA_PULSE);
            set0(c, PID_ENGINE + VA_WAVE2, VA_SAW);
            set0(c, PID_ENGINE + VA_SHAPE, 20);
            set0(c, PID_ENGINE + VA_SYNC, 1);
            set0(c, PID_ENGINE + VA_SEMI2, 7);
            set0(c, PID_ENGINE + VA_SUB, 60);
            set0(c, PID_ENGINE + VA_NOISE, 30);
        }
        if (v)
            filter_on(c);             /* (2: the default with the filter, its envelope and an LFO) */
        return 0;
    case ENG_FM2:
        if (v) {
            set0(c, PID_ENGINE + FM2_FEEDBK, 60);
            set0(c, PID_ENGINE + FM2_MWAVE, FM2_HALF);
            filter_on(c);
        }
        return 0;
    case ENG_STRINGS:
        set0(c, PID_ENGINE + STR_MODE, v ? STR_PLUCKED : STR_BOWED);
        return v != 0u;
    case ENG_BRASS:
        set0(c, PID_ENGINE + BR_INSTR, (int32_t)v);
        return 0;
    case ENG_KEYS:
        set0(c, PID_ENGINE + KEYS_MODEL, (int32_t)v);
        return 1;
    case ENG_SUB:
        if (!v) {
            set0(c, PID_ENGINE + SUB_MODE, SUB_POLY);
            return 0;
        }
        set0(c, PID_ENGINE + SUB_MODE, SUB_RETRIG);
        set0(c, PID_ENGINE + SUB_WAVE, 100);
        set0(c, PID_ENGINE + SUB_HARM, 60);
        set0(c, PID_ENGINE + SUB_DRIVE, 60);
        set0(c, PID_ENGINE + SUB_CLICK, 100);
        set0(c, PID_ENGINE + SUB_GLIDE, 40);
        return 1;
    case ENG_ORGAN:
        if (v) {
            for (i = 0; i < ORGAN_DRAWBARS; i++)
                set0(c, PID_ENGINE + ORGAN_DB16 + i, 8);
            set0(c, PID_ENGINE + ORGAN_LEAK, 100);
            set0(c, PID_ENGINE + ORGAN_PERC, ORGAN_PERC_3RD);
            set0(c, PID_ENGINE + ORGAN_CLICK, 100);
            set0(c, PID_ENGINE + ORGAN_VIB, ORGAN_VIB_C3);
        }
        return 0;
    case ENG_MALLETS:
        set0(c, PID_ENGINE + MAL_MODEL, (int32_t)v);
        set0(c, PID_ENGINE + MAL_TREM, 40);
        return 1;
    case ENG_ENSEMBLE:
        set0(c, PID_ENGINE + ENS_DEPTH, 100);
        return 0;
    case ENG_FLUTE:                   /* (POLY: the chord's four voices) */
        set0(c, PID_ENGINE + FL_MODE, FL_POLY);
        set0(c, PID_ENGINE + FL_VIB, 60);
        return 0;
    case ENG_CHOIR:                   /* one singer, a full section of four */
        set0(c, PID_ENGINE + CHR_SIZE, v ? 4 : 1);
        return 0;
    case ENG_ACID:                    /* (0.5.6) POLY: four voices; the drive in, the resonance high */
        set0(c, PID_ENGINE + ACID_MODE, ACID_POLY);
        set0(c, PID_ENGINE + ACID_DRIVE, 60);
        set0(c, PID_ENGINE + ACID_RES, 90);
        return 0;
    case ENG_TEXTURE:                 /* each bed, its events at full density */
        set0(c, PID_ENGINE + TX_MODEL, (int32_t)v);
        set0(c, PID_ENGINE + TX_DENSITY, 100);
        return 0;
    default:
        return 0;
    }
}

static uint32_t note_of(const bench_t *b, uint32_t i) { return b->it.id == ENG_KIT ? i : 48u + 5u * i; }
static uint32_t lane_of(const bench_t *b, const core_t *c, uint32_t i)
{
    return b->it.id == ENG_KIT ? project_lane0(c->prj, 0) + i : 0u;
}

static void strike(bench_t *b, core_t *c, int again)
{
    uint32_t i;
    for (i = 0; i < b->it.voices; i++) {
        if (again)
            vpool_note_off(&c->vp, 0, lane_of(b, c, i), note_of(b, i));
        vpool_note_on(&c->vp, 0, lane_of(b, c, i), note_of(b, i), 100, 0);
    }
}

static void bus_ready(bench_t *b, core_t *c, uint32_t n)
{
    const project_t *P = c->prj;
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        b->bus.x[t] = c->bufs->trk[t];
        b->bus.y[t] = P->trk[t].kit < GROOVE_KIT_SLOTS ? c->bufs->rt[t] : 0;
    }
    b->bus.sa[0] = c->bufs->sa[0], b->bus.sa[1] = c->bufs->sa[1];
    b->bus.sb[0] = c->bufs->sb[0], b->bus.sb[1] = c->bufs->sb[1];
    b->bus.n = n;
    b->bus.used = b->bus.stereo = b->bus.sends = 0;
}

static float bget(const void *ctx, uint32_t pid) { return (float)project_base((const project_t *)ctx, 0, 0, pid); }

/* the inserts' settings (bench.h): typical where the default is free, and the dearest; raw values, the FX's own
 * indices (fx/fx.h), -1 ends */
typedef struct { int8_t i, v; } fxset_t;
static const fxset_t INS_MAX[FX_INSERT_COUNT][7] = {
    {{-1, 0}},
    {{SAT_MODE, SAT_TUBE}, {SAT_DRIVE, 100}, {SAT_TONE, 60}, {SAT_BIAS, 80}, {-1, 0}},
    {{CLIP_DRIVE, 36}, {CLIP_KNEE, 100}, {-1, 0}},
    {{COMP_THRESH, -48}, {COMP_RATIO, 20}, {COMP_ATTACK, 0}, {COMP_MIX, 60}, {-1, 0}},
    {{CHO_DEPTH, 100}, {CHO_RATE, 100}, {CHO_FDBK, 100}, {CHO_VOICES, 2}, {-1, 0}},
    {{EQ_LOW, 9}, {EQ_MID, -9}, {EQ_HIGH, 9}, {EQ_MQ, 100}, {-1, 0}},
    {{DJ_FILTER, 80}, {DJ_RESO, 100}, {-1, 0}},
    {{CR_BITS, 3}, {CR_RATE, 100}, {CR_MIX, 60}, {-1, 0}},
    {{TAPE_WOW, 100}, {TAPE_FLUTTER, 100}, {TAPE_SAT, 100}, {TAPE_HISS, 100}, {TAPE_AGE, 100}, {-1, 0}},
    {{VIN_CRACKLE, 100}, {VIN_POPS, 100}, {VIN_WEAR, 100}, {VIN_RUMBLE, 100}, {VIN_HISS, 100}, {-1, 0}},
    {{DUCK_MODE, DUCK_FOLLOW}, {DUCK_DEPTH, 100}, {-1, 0}},
    {{PH_STAGES, PH_12}, {PH_FDBK, 100}, {PH_STEREO, 100}, {PH_RATE, 100}, {-1, 0}},
    {{GT_MODE, GT_PAN}, {GT_RATE, GT_RATES - 1}, {GT_SWING, 75}, {GT_SHAPE, 100}, {-1, 0}},
    {{FZ_MODE, FZ_FOLD}, {FZ_DRIVE, 100}, {FZ_GATE, 60}, {FZ_TONE, 80}, {FZ_MIX, 70}, {-1, 0}},
    {{VS_DRIVE, 100}, {VS_NOISE, 100}, {VS_MIX, 70}, {-1, 0}},
    {{TR_SUSTAIN, 100}, {TR_CLIP, 100}, {TR_MIX, 70}, {-1, 0}},
    {{RM_SHAPE, RM_TRI}, {RM_SWEEP, 100}, {RM_KEY, 2}, {RM_MIX, 70}, {-1, 0}},
    {{CX_AMOUNT, 100}, {CX_GLITCH, 100}, {CX_MIX, 70}, {-1, 0}}};

static void ins_setup(fxi_t *f, uint32_t type, uint32_t max)
{
    uint32_t i;
    fxi_type(f, type);
    if (max) {
        const fxset_t *s = INS_MAX[type];
        for (i = 0; i < 7u && s[i].i >= 0; i++)
            fxi_set(f, (uint32_t)s[i].i, (float)s[i].v);
    } else if (type == FX_EQ3)
        fxi_set(f, EQ_LOW, 6.0f);
    else if (type == FX_DJFILTER)
        fxi_set(f, DJ_FILTER, -50.0f);
}

/* ------------------------------------------------------------ the chip's primitives --- */
/* BK_MICRO: MI_N passes of one operation (bench.h MI_*), in flash code as most of the render is. x, y: the mix's
 * block buffers (.bss), h one as 16-bit words, fl a table in the flash (read through its cache: MI_FL; the dev
 * build's own 18.9 KB from 0.5.2, when the wavetables went, to 0.5.8; since 0.5.9 the CIRCUIT hats' recording, read
 * as 16-bit words MI_FL_STEP apart (68 B, 74 before: each read still a new cache line), so the dev build fits the app
 * slot), pool a part of the FX lines (the pool) */
#define MI_N 256u
#define MI_FL ((const int16_t *)(const void *)KCI_HH)
#define MI_FL_STEP 34u
typedef char grv_mi_fl[KCI_HH_LEN >= 2u * (MI_N - 1u) * MI_FL_STEP + 2u ? 1 : -1];
static volatile float grv_mi_sink;    /* (the result kept: the loop is not optimised away) */
static __attribute__((noinline)) float mi_call1(float x) { return x * 1.0001f; }
static __attribute__((noinline)) void micro(uint32_t id, float *x, float *y, int16_t *h, const int16_t *fl, float *pool,
                                            uint32_t (*tf)(void))
{
    uint32_t i;
    float s = 0.0f, k = 0.999f, g = 0.5f;
    int32_t *iy = (int32_t *)(void *)y, *o24 = (int32_t *)(void *)(pool + MI_N);
    volatile float *acc = &y[0];
    switch (id) {
    case MI_LOOP:                     /* an int load, add, store: the loop's own cost */
        for (i = 0; i < MI_N; i++)
            iy[i] += 1;
        break;
    case MI_FADD:                     /* a float add a pass, each waiting on the last (its latency) */
        for (i = 0; i < MI_N; i++)
            s = s + k;
        break;
    case MI_FMUL:                     /* independent multiplies, a load and a store each */
        for (i = 0; i < MI_N; i++)
            y[i] = x[i] * k;
        break;
    case MI_FMAC:                     /* a multiply-add chain (a one-pole's) */
        for (i = 0; i < MI_N; i++)
            s = s * k + x[i];
        break;
    case MI_FDIV:
        for (i = 0; i < MI_N; i++)
            y[i] = k / x[i];
        break;
    case MI_F2I:
        for (i = 0; i < MI_N; i++)
            iy[i] = (int32_t)(x[i] * 1000.0f);
        break;
    case MI_I2F:
        for (i = 0; i < MI_N; i++)
            y[i] = (float)iy[i];
        break;
    case MI_LD16:                     /* a 16-bit line's read */
        for (i = 0; i < MI_N; i++)
            y[i] = (float)h[i] * k;
        break;
    case MI_ST16:                     /* .. and its write */
        for (i = 0; i < MI_N; i++)
            h[i] = (int16_t)(int32_t)(x[i] * 1000.0f);
        break;
    case MI_STLD:                     /* a load right after a store to the same word (a state kept in memory) */
        for (i = 0; i < MI_N; i++)
            *acc = *acc + x[i];
        break;
    case MI_POOL:                     /* a load and an add chain: from the pool .. */
        for (i = 0; i < MI_N; i++)
            s += pool[i];
        break;
    case MI_BSS:                      /* .. from .bss */
        for (i = 0; i < MI_N; i++)
            s += x[i];
        break;
    case MI_FLASH16:                  /* .. 16-bit words from the flash (MI_FL) */
        for (i = 0; i < MI_N; i++)
            s += (float)fl[i * MI_FL_STEP];
        break;
    case MI_DENORM:                   /* FMUL on denormal inputs (x filled with 1e-40) */
        for (i = 0; i < MI_N; i++)
            y[i] = x[i] * k;
        break;
    case MI_BRANCH:                   /* a choice a pass on the sign of noise */
        for (i = 0; i < MI_N; i++)
            y[i] = x[i] > 0.0f ? x[i] * k : x[i] + g;
        break;
    case MI_CALL:                     /* a call a pass (a helper the compiler kept out of line) */
        for (i = 0; i < MI_N; i++)
            s += mi_call1(x[i]);
        break;
    case MI_EXP2:
        for (i = 0; i < MI_N; i++)
            y[i] = fm_exp2f(x[i]);
        break;
    case MI_SINT:
        for (i = 0; i < MI_N; i++)
            y[i] = fm_sin_turns(x[i]);
        break;
    case MI_OSCSIN:                   /* the engines' sine table */
        for (i = 0; i < MI_N; i++)
            y[i] = osc_sin(x[i]);
        break;
    case MI_TICK: {                   /* the clock through the hook (the stage profile's reads) */
        uint32_t a = 0;
        for (i = 0; i < MI_N && tf; i++)
            a += tf();
        s = (float)(a & 1023u);
        break;
    }
    default: {                        /* MI_CONV24: app.c's 24-bit output, a frame a pass (both channels) */
        float gn = 8388607.0f * 0.7f, gg = gn * 0.9f;
        for (i = 0; i < MI_N; i++) {
            float a = x[i] < -1.0f ? -1.0f : x[i] > 1.0f ? 1.0f : x[i];
            float bb = pool[i] < -1.0f ? -1.0f : pool[i] > 1.0f ? 1.0f : pool[i];
            gg += (gn - gg) * 0.004f;
            o24[2u * i] = (int32_t)(a * gg);
            o24[2u * i + 1u] = (int32_t)(bb * gg);
        }
        s = gg;
        break;
    }
    }
    grv_mi_sink = s;
}

static void micro_ready(bench_t *b, core_t *c)
{
    float *x = c->bufs->trk[0], *pool = (float *)c->fxmem;
    int16_t *h = (int16_t *)(void *)c->bufs->trk[2];
    int32_t *iy = (int32_t *)(void *)c->bufs->trk[1];
    uint32_t i;
    noise(b, x, MI_N);
    noise(b, pool, MI_N);
    for (i = 0; i < MI_N; i++) {
        if (b->it.id == MI_DENORM)
            x[i] = 1e-40f;
        h[i] = (int16_t)(i * 97u);
        iy[i] = (int32_t)(i * 12345u);
    }
}

/* one profiled interval's own ticks: two readings back to back (taken off each stage's intervals) */
static float prof_ovh(bench_t *b)
{
    float v[9];
    uint32_t i;
    for (i = 0; i < 9u; i++) {
        uint32_t t0 = tk(b), t1 = tk(b);
        v[i] = (float)(t1 - t0);
    }
    return median(v, 9u);
}

/* ------------------------------------------------------------ the cores' contention --- */
/* the hog (bench.h BK_CONT): a TAPE insert at its dearest on track 12's buffers (its own slot: no state the work
 * touches) and a stream over 8 KB of the punch-in capture's memory (idle in the bench), pass after pass until us
 * microseconds pass on the clock, and never more than hog_cap passes (the second core's job stays bounded even if
 * its clock read went wrong) */
#define HOG_SLOT (GROOVE_TRACKS - 1u)
#define HOG_FLOATS 2048u
static float *hog_mem(core_t *c)
{
    return (float *)(void *)((uint8_t *)c->fxmem + MIX_INS_SLOTS * FXI_MEM_BYTES + FXD_MEM_BYTES + FXR_MEM_BYTES);
}
static void hog_pass(core_t *c)
{
    float *p = hog_mem(c);
    uint32_t i;
    fxi_process(&c->mix.ins[HOG_SLOT][1], c->bufs->trk[HOG_SLOT], c->bufs->rt[HOG_SLOT], GROOVE_BLOCK);
    for (i = 0; i < HOG_FLOATS; i++)
        p[i] = p[i] * 0.999f + 1e-3f;
}
static void hog_run(bench_t *b, core_t *c, uint32_t us, uint32_t cap)
{
    uint32_t t0 = tk(b), k;
    for (k = 0; k < cap; k++) {
        hog_pass(c);
        if (tk(b) - t0 >= us * 24u)  /* (plat_ticks24: 24 a microsecond) */
            break;
    }
}
/* the work (bench.h BW_*), on the bench's buffers: 4 VA voices into tracks 1-4, the master chain on the bus A pair,
 * the REVERB on the bus B pair (their inputs refreshed before each timing) */
static void cont_work(bench_t *b, core_t *c)
{
    switch (b->it.id) {
    case BW_VOICES:
        vpool_render(&c->vp, &b->bus, 0, GROOVE_BLOCK);
        break;
    case BW_MASTER:
        fxm_process(&c->mix.mst, c->bufs->sa[0], c->bufs->sa[1], GROOVE_BLOCK);
        break;
    default:
        fxr_process(&c->mix.rev, c->bufs->sb[0], c->bufs->sb[1], GROOVE_BLOCK, GROOVE_BLOCK);
        break;
    }
}
static volatile uint32_t grv_cont_dt; /* the second core's timing of the work (its job writes, the wait hands over) */
static void cont_hog_job(uint32_t arg) { hog_run(grv_bj, grv_bjc, arg, grv_bj->hog_cap); }
static void cont_work_job(uint32_t arg)
{
    uint32_t t0 = tk(grv_bj);
    (void)arg;
    cont_work(grv_bj, grv_bjc);
    grv_cont_dt = tk(grv_bj) - t0;
}

static void cont_setup(bench_t *b, core_t *c)
{
    mix_t *m = &c->mix;
    uint32_t i, t, t0, t1;
    for (t = 0; t < GROOVE_TRACKS; t++)
        bench_track(c, t, ENG_VA, 0);
    if (b->it.id == BW_VOICES)
        for (t = 0; t < 4u; t++)
            vpool_note_on(&c->vp, t, t, 60, 100, 0);
    if (b->it.id == BW_MASTER) {
        fxm_reset(&m->mst);
        for (i = 0; i < MST_N; i++)
            fxm_set(&m->mst, i, (float)FXM_PARAMS[i].def);
        fxi_type(&m->mst.ins[0], FX_SAMPLER);
        fxi_type(&m->mst.ins[1], FX_NONE);
    }
    if (b->it.id == BW_REVERB) {
        fxr_reset(&m->rev);
        for (i = 0; i < REV_N; i++)
            fxr_set(&m->rev, i, (float)FXR_PARAMS[i].def);
    }
    ins_setup(&m->ins[HOG_SLOT][1], FX_TAPE, 1);
    noise(b, c->bufs->trk[HOG_SLOT], GROOVE_BLOCK);
    noise(b, c->bufs->rt[HOG_SLOT], GROOVE_BLOCK);
    noise(b, hog_mem(c), HOG_FLOATS);
    hog_pass(c);                      /* (warm) */
    t0 = tk(b);
    hog_pass(c);
    hog_pass(c);
    t1 = tk(b);
    b->hog_it = (t1 - t0) / 2u + 1u;
    b->hog_cap = BENCH_HOG_US2 * 24u * 5u / 4u / b->hog_it + 1u;   /* (the second core's time at the first's pace,
                                                                     * +25 %: bounded if its clock read failed) */
}

/* a contention block: even blocks the work alone, odd ones beside the other core's hog; 1 when it has its samples */
static int cont_step(bench_t *b, core_t *c, uint32_t n)
{
    int busy = b->blk & 1u, ok = 1;
    uint32_t dt = 0, t0;
    if (!b->c2on)
        return 1;
    noise(b, c->bufs->sa[0], n), noise(b, c->bufs->sa[1], n);
    noise(b, c->bufs->sb[0], n), noise(b, c->bufs->sb[1], n);
    noise(b, c->bufs->trk[HOG_SLOT], n);
    bus_ready(b, c, n);
    grv_bj = b, grv_bjc = c;
    if (!b->it.var) {                 /* the work here, the hog (when busy) the job */
        if (busy && !b->hk.cpu2_run(cont_hog_job, BENCH_HOG_US2))
            ok = 0;
        t0 = tk(b);
        cont_work(b, c);
        dt = tk(b) - t0;
        if (busy && ok && b->hk.cpu2_wait() != 0)
            ok = 0;
    } else {                          /* the work the job, the hog (when busy) here */
        grv_cont_dt = 0;
        if (!b->hk.cpu2_run(cont_work_job, 0))
            ok = 0;
        else {
            if (busy)
                hog_run(b, c, BENCH_HOG_US1, BENCH_HOG_US1 * 48u / b->hog_it + 1u);
            ok = b->hk.cpu2_wait() == 0;
            dt = grv_cont_dt;
        }
    }
    if (!ok) {                        /* refused or dropped: no more of these */
        b->c2on = 0;
        b->k1 = b->k2 = 0;
        return 1;
    }
    b->blk++;
    if (b->blk > BENCH_WARM) {
        if (busy && b->k2 < BENCH_CONT_SAMPLES)
            b->s2[b->k2++] = (float)dt;
        else if (!busy && b->k1 < BENCH_CONT_SAMPLES)
            b->s1[b->k1++] = (float)dt;
    }
    return b->k1 >= BENCH_CONT_SAMPLES && b->k2 >= BENCH_CONT_SAMPLES;
}

/* ------------------------------------------------------------ the song and the code cache --- */
/* the song (bench.h BK_SONG): the project as it is, playing from its pattern's start, one core, no MIDI out, nothing
 * shed; stopped again (one more block) when it ends */
static void song_setup(bench_t *b, core_t *c)
{
    uint32_t t;
    fresh_pool(b, c);
    c->hk.cpu2_on = 0;
    core_midi_flush(c);               /* (as the live rows: what MIDI out still held leaves first) */
    c->hk.midi = 0;
    c->mix.noshed = 1;
    c->seq.tp.req_play = 1;
    b->acc.song.sum = b->acc.song.max = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        b->acc.song.tsum[t] = b->acc.song.tmax[t] = b->acc.song.vsum[t] = 0;
}

static int song_step(bench_t *b, core_t *c, float *l, float *r, uint32_t n)
{
    uint32_t t0, dt, t;
    if (b->blk++ & 1u)                /* (every other audio block: an over-full song keeps the main loop alive) */
        return 0;
    t0 = tk(b);
    core_render(c, l, r, n);
    dt = tk(b) - t0;
    if (b->blk <= 2u * BENCH_WARM)
        return 0;
    if (!c->seq.tp.playing) {         /* (nothing to play: an empty project, or a clock it waits for) */
        b->k1 = 0;
        return 1;
    }
    b->acc.song.sum += dt;
    b->acc.song.max = dt > b->acc.song.max ? dt : b->acc.song.max;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        uint32_t v = c->vp.trk_tk[t], i, nv = 0;
        b->acc.song.tsum[t] += v;
        b->acc.song.tmax[t] = v > b->acc.song.tmax[t] ? v : b->acc.song.tmax[t];
        for (i = 0; i < GROOVE_VOICES; i++)
            nv += c->vp.v[i].on && GROOVE_TRK(c->vp.v[i].track) == t;
        b->acc.song.vsum[t] += nv;
    }
    b->k1++;
    return b->k1 >= BENCH_SONG_BLOCKS && BENCH_RING - (bench_io.rw - bench_io.rr) >= 1u + GROOVE_TRACKS;
}

static void song_finish(bench_t *b, core_t *c)   /* the song's rows: the whole, then each track; then stopped */
{
    uint32_t t, k = b->k1 ? b->k1 : 1u;
    float *x = c->bufs->sa[0], *y = c->bufs->sa[1];
    for (t = 0; t <= GROOVE_TRACKS; t++) {
        bench_res_t *o = &b->res[bench_io.rw % BENCH_RING];
        o->kind = BK_SONG, o->id = (uint8_t)t, o->var = t ? c->prj->trk[t - 1u].engine : 0u, o->rate = 0;
        o->voices = 0, o->flags = b->k1 ? 0u : BR_NONE, o->n = (uint16_t)b->k1;
        o->pm = (float)(t ? b->acc.song.tsum[t - 1u] : b->acc.song.sum) / (float)k * (1.0f / BENCH_TICKS_PM);
        o->pm3 = (float)(t ? b->acc.song.tmax[t - 1u] : b->acc.song.max) * (1.0f / BENCH_TICKS_PM);
        o->pm4 = t ? (float)b->acc.song.vsum[t - 1u] / (float)k : 0.0f;
        o->pm2 = 0.0f;
        bench_io.rw++;
    }
    c->seq.tp.req_play = 2;           /* stopped again (its block untimed, silent) */
    core_render(c, x, y, GROOVE_BLOCK);
    c->mix.noshed = 0;
    c->hk = b->hk;
    fresh_pool(b, c);
    bench_io.item++;
    b->fresh = 1;
}

/* ------------------------------------------------------------ the live rows --- */
/* a live item (bench.h BK_LIVE): the project as it is through the render's real path, every audio block, the second
 * core and the governor as in play (id 1, livex: nothing shed), no MIDI out */
#define LIVE_BIN_TICKS ((uint32_t)((float)BENCH_LIVE_BIN_PM * BENCH_TICKS_PM))
#define LIVE_LATE_TICKS ((uint32_t)(1000.0f * BENCH_TICKS_PM))
static void live_setup(bench_t *b, core_t *c)
{
    uint32_t k;
    fresh_pool(b, c);
    core_midi_flush(c);               /* (what MIDI out still held leaves before the bench takes it away) */
    c->hk.midi = 0;
    c->mix.noshed = b->it.id != 0u;
    c->seq.tp.req_play = 1;
    for (k = 0; k < CP_N; k++)
        b->acc.live.sum[k] = b->acc.live.max[k] = 0;
    for (k = 0; k < BENCH_LIVE_BINS; k++)
        b->hist[k] = 0;
    b->lsum = b->lmax = b->llate = b->lrow = 0;
    b->lend = 0;
    {
        uint8_t *z = (uint8_t *)&b->an;
        for (k = 0; k < (uint32_t)sizeof b->an; k++)
            z[k] = 0;
    }
    {   /* the debt valve from rest, armed as the machine has it; the admission's count and average from here */
        uint8_t *z = (uint8_t *)&c->vlv;
        for (k = 0; k < (uint32_t)sizeof c->vlv; k++)
            z[k] = 0;
        c->vlv.on = b->vlv;
        c->non_avg = 0;
        b->ladm = c->admits;
        b->labort = 0;
    }
    b->lmode = c->cpu_mode;
    b->lxr = bench_io.plat.xruns ? bench_io.plat.xruns() : 0u;
    b->lshed = c->vp.sheds;
    b->lsteal = c->vp.steals;
    bench_io.live = 1;                /* (the main loop feeds the governor's correction from here on, as in play) */
}

/* the block time under which a share q of the timed blocks fall, from the histogram (within a bin: a straight line;
 * the last bin has no top: the worst block), ticks */
static float live_pct(const bench_t *b, float q)
{
    float need = q * (float)b->k1, cum = 0.0f;
    uint32_t k;
    for (k = 0; k < BENCH_LIVE_BINS; k++) {
        float h = (float)b->hist[k];
        if (h > 0.0f && cum + h >= need) {
            float top = k + 1u < BENCH_LIVE_BINS ? (float)((k + 1u) * LIVE_BIN_TICKS) : (float)b->lmax;
            float lo = (float)(k * LIVE_BIN_TICKS);
            top = top > (float)b->lmax ? (float)b->lmax : top;
            return top > lo ? lo + (top - lo) * (need - cum) / h : lo;
        }
        cum += h;
    }
    return (float)b->lmax;
}

static void live_row(bench_t *b, const core_t *c, uint32_t row)   /* one of the item's rows into the ring */
{
    bench_res_t *o = &b->res[bench_io.rw % BENCH_RING];
    float k = b->k1 ? 1.0f / (float)b->k1 : 0.0f, pm = 1.0f / BENCH_TICKS_PM;
    o->kind = BK_LIVE, o->id = b->it.id, o->var = b->lmode, o->rate = (uint8_t)row, o->voices = 0;
    o->flags = b->k1 || (row == 3u && b->labort) ? 0u : BR_NONE;
    o->n = 0;
    o->pm = o->pm2 = o->pm3 = o->pm4 = 0.0f;
    o->b[0] = o->b[1] = o->b[2] = o->b[3] = 0;
    if (row == 0u) {
        float mx = (float)b->lmax * pm;
        o->pm = (float)b->lsum * k * pm;
        o->pm2 = live_pct(b, 0.5f) * pm;
        o->pm3 = live_pct(b, 0.9f) * pm;
        o->pm4 = live_pct(b, 0.99f) * pm;
        o->n = (uint16_t)(mx > 65535.0f ? 65535u : (uint32_t)(mx + 0.5f));
    } else if (row == 1u) {
        o->n = (uint16_t)(b->llate > 65535u ? 65535u : b->llate);
        o->pm = (float)b->k1;
        o->pm2 = bench_io.plat.xruns ? (float)b->lxr : -1.0f;
    } else if (row == 3u) {           /* the debt valve */
        o->pm = (float)b->ldebt;
        o->pm2 = (float)b->lfast;
        o->pm3 = (float)b->ldeep;
        o->pm4 = (float)b->lmute;
        o->n = (uint16_t)(b->labort ? b->lablk : b->ladm > 65535u ? 65535u : b->ladm);
        if (b->labort)
            o->flags |= BR_ABORT;
    } else if (row == 2u) {
        o->pm = c->gov.ratio[GOV_C1] * 100.0f + 0.5f;
        o->pm2 = c->gov.ratio[GOV_C2] * 100.0f + 0.5f;
        o->pm3 = c->gov.ratio[GOV_SER] * 100.0f + 0.5f;
        o->pm4 = (float)b->lshed;
        o->n = (uint16_t)(b->lsteal > 65535u ? 65535u : b->lsteal);
    } else if (row - BENCH_LIVE_HEAD < CP_N) {
        o->pm = (float)b->acc.live.sum[row - BENCH_LIVE_HEAD] * k * pm;
        o->pm2 = (float)b->acc.live.max[row - BENCH_LIVE_HEAD] * pm;
    } else {                          /* the worst block, then the late blocks' means (bench.h) */
        uint32_t mean = row >= BENCH_LIVE_MEAN, w = row - (mean ? BENCH_LIVE_MEAN : BENCH_LIVE_WORST), i;
        float *v[4], q = b->llate ? 1.0f / (float)b->llate : 0.0f;
        v[0] = &o->pm, v[1] = &o->pm2, v[2] = &o->pm3, v[3] = &o->pm4;
        if (w == 0u && !mean) {
            o->n = (uint16_t)b->an.wblk;
            o->pm = (float)b->lmax * pm;
            for (i = 0; i < 4u; i++)
                o->b[i] = b->an.wev[i];
        } else if (w == 1u && !mean) {
            o->b[0] = b->an.wsp[0], o->b[1] = b->an.wsp[1], o->b[2] = b->an.wv[0], o->b[3] = b->an.wv[1];
            o->pm = (float)b->an.wsteal;
            o->pm2 = (float)b->an.wshed;
        } else if (w == 0u) {
            o->n = (uint16_t)(b->llate > 65535u ? 65535u : b->llate);
            for (i = 0; i < 4u; i++)
                *v[i] = (float)b->an.lev[i] * q;
        } else if (w == 1u) {
            o->pm = (float)b->an.lsp[0] * q;
            o->pm2 = (float)b->an.lsp[1] * q;
            o->n = (uint16_t)(b->an.lon > 65535u ? 65535u : b->an.lon);
            o->pm3 = (float)(b->llate - b->an.lon);
        } else {
            const uint8_t *g = LIVE_GROUP[w - 2u < BENCH_LIVE_GROUPS ? w - 2u : 0u];
            for (i = 0; i < 4u && g[i] != 0xFFu; i++)
                *v[i] = (float)(mean ? b->an.lst[g[i]] : b->an.wst[g[i]]) * (mean ? q : 1.0f) * pm;
        }
    }
    bench_io.rw++;
}

/* a live block: the render and the platform's output stage on the clock, as the audio callback has them; its stages
 * from the render's own profile. Played out: stopped (a block untimed, silent), then its rows as the ring has room;
 * 1 when the last is in */
static uint32_t sounding(const core_t *c);
static int live_step(bench_t *b, core_t *c, float *l, float *r, uint32_t n)
{
    uint32_t t0, dt, k, v0, st0, sh0;
    if (b->lend) {
        /* (nothing played: one row says so; no block late: the means' first row says so) */
        uint32_t rows = !b->k1 ? 1u : b->llate ? BENCH_LIVE_ROWS : BENCH_LIVE_MEAN + 1u;
        while (b->lrow < rows && bench_io.rw - bench_io.rr < BENCH_RING) {
            live_row(b, c, !b->k1 && b->labort ? 3u : b->lrow);   /* (muted before a block was timed: that row) */
            b->lrow++;
        }
        return b->lrow >= rows;
    }
    v0 = sounding(c);                 /* (the block's anatomy: before it, untimed) */
    st0 = c->vp.steals;
    sh0 = c->vp.sheds;
    t0 = tk(b);
    core_render(c, l, r, n);
    if (bench_io.plat.out)
        bench_io.plat.out(l, r, n);
    dt = tk(b) - t0;
    if (b->blk++ >= BENCH_WARM && c->seq.tp.playing) {
        uint8_t ev[4];
        core_block_events(c, ev);
        if (dt > b->lmax) {           /* the worst block so far: all of it kept */
            for (k = 0; k < CP_N; k++)
                b->an.wst[k] = k < CP_CORE1 ? c->prof.blk[k] : c->prof.job[k - CP_CORE1];
            for (k = 0; k < 4u; k++)
                b->an.wev[k] = ev[k];
            b->an.wblk = b->k1;
            b->an.wsp[0] = (uint8_t)(c->vp.g[0].spans > 255u ? 255u : c->vp.g[0].spans);
            b->an.wsp[1] = (uint8_t)(c->vp.g[1].spans > 255u ? 255u : c->vp.g[1].spans);
            b->an.wv[0] = (uint8_t)v0;
            b->an.wv[1] = (uint8_t)sounding(c);
            b->an.wsteal = c->vp.steals - st0;
            b->an.wshed = c->vp.sheds - sh0;
        }
        if (dt > LIVE_LATE_TICKS) {   /* a late block: into the late blocks' sums */
            for (k = 0; k < CP_N; k++)
                b->an.lst[k] += k < CP_CORE1 ? c->prof.blk[k] : c->prof.job[k - CP_CORE1];
            for (k = 0; k < 4u; k++)
                b->an.lev[k] += ev[k];
            b->an.lsp[0] += c->vp.g[0].spans;
            b->an.lsp[1] += c->vp.g[1].spans;
            b->an.lon += ev[0] || ev[1];
        }
        k = dt / LIVE_BIN_TICKS;
        b->hist[k < BENCH_LIVE_BINS ? k : BENCH_LIVE_BINS - 1u]++;
        b->lsum += dt;
        b->lmax = dt > b->lmax ? dt : b->lmax;
        b->llate += dt > LIVE_LATE_TICKS;
        for (k = 0; k < CP_N; k++) {
            uint32_t v = k < CP_CORE1 ? c->prof.blk[k] : c->prof.job[k - CP_CORE1];
            b->acc.live.sum[k] += v;
            b->acc.live.max[k] = v > b->acc.live.max[k] ? v : b->acc.live.max[k];
        }
        b->k1++;
    }
    if (c->mix.noshed && c->vlv.mutes) {   /* livex: the project as written is over the machine and the valve
                                            * muted it: the item ends here, its rows say so (bench.h) */
        b->labort = 1;
        b->lablk = b->k1;
    }
    if (!b->labort && b->k1 < BENCH_LIVE_BLOCKS && (c->seq.tp.playing || b->blk <= BENCH_WARM))
        return 0;
    /* played out (or nothing to play: an empty project, a clock it waits for): what the platform and the pool
     * counted over it, then stopped again and the machine's hooks back */
    bench_io.live = 0;
    b->lxr = bench_io.plat.xruns ? bench_io.plat.xruns() - b->lxr : 0u;
    b->lshed = c->vp.sheds - b->lshed;
    b->lsteal = c->vp.steals - b->lsteal;
    b->ladm = c->admits - b->ladm;
    b->ldebt = c->vlv.debt_max;
    b->lfast = c->vlv.fast;
    b->ldeep = c->vlv.deep;
    b->lmute = c->vlv.mutes;
    {   /* the valve off and at rest for what follows (a mute it began ends here) */
        uint8_t *z = (uint8_t *)&c->vlv;
        for (k = 0; k < (uint32_t)sizeof c->vlv; k++)
            z[k] = 0;
    }
    c->seq.tp.req_play = 2;
    core_render(c, c->bufs->sa[0], c->bufs->sa[1], GROOVE_BLOCK);
    c->mix.noshed = 0;
    c->hk = b->hk;
    b->lend = 1;
    return 0;
}

/* the code cache (bench.h BK_CACHE): 8 tracks, a voice each */
static void cache_setup(bench_t *b, core_t *c)
{
    uint32_t t;
    fresh_pool(b, c);
    b->oneshot8 = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        bench_track(c, t, ENG_VA, 0);
    for (t = 0; t < 8u; t++) {
        uint32_t e = b->it.id == BC_VA8 ? (uint32_t)ENG_VA : b->it.id == BC_KEYS8 ? (uint32_t)ENG_KEYS : BC_ENG[t];
        bench_track(c, t, e, 0);
        grv_vt = t;
        if (variant(c, e, b->it.id == BC_VA8 ? 1u : 0u))
            b->oneshot8 = (uint8_t)(b->oneshot8 | 1u << t);
        grv_vt = 0;
        if (b->it.id == BC_MIXED8FX)
            ins_setup(&c->mix.ins[t][0], BC_INS[t], 0);
        vpool_note_on(&c->vp, t, t, 48u + 5u * t, 100, 0);
    }
    if (b->it.id == BC_SENDS) {       /* the send FX from rest, at the project's defaults (their runner reads it) */
        project_fx_defaults(c->prj);
        fxd_reset(&c->mix.dly);
        fxr_reset(&c->mix.rev);
        mix_sends_rest(&c->mix);
    }
    if (b->it.id == BC_MASTER) {      /* the master as the contention rows have it: defaults, a SAMPLER slot */
        uint32_t i;
        fxm_reset(&c->mix.mst);
        for (i = 0; i < MST_N; i++)
            fxm_set(&c->mix.mst, i, (float)FXM_PARAMS[i].def);
        fxi_type(&c->mix.mst.ins[0], FX_SAMPLER);
        fxi_type(&c->mix.mst.ins[1], FX_NONE);
    }
}

/* the serial mix after the voices (bench.h BC_SENDS, BC_MASTER): odd blocks the 8 engines' voices first (untimed),
 * even ones none, then the work on noise, on the clock */
static int cache_serial(bench_t *b, core_t *c, uint32_t n)
{
    mix_t *m = &c->mix;
    int cold = b->blk & 1u;
    uint32_t t0, dt, i;
    bus_ready(b, c, n);
    if (cold)
        vpool_render(&c->vp, &b->bus, 0, n);
    if (b->it.id == BC_SENDS) {       /* a stashed block of noise, as LOW LAT's legs leave one (mix.h mix_snd_t) */
        mix_snd_t *q = &m->snd;
        for (i = 0; i < 4u; i++)
            noise(b, q->set[q->is][i], n);
        q->pend = q->sends = 1;
        q->ran = q->wet = 0;
        q->n = (uint16_t)n;
        q->spp = seq_spp(&c->seq);
        q->bar = (uint8_t)seq_bar(&c->seq);
        c->blk_n = n;
        t0 = tk(b);
        mix_sends_job(c, 0);
        dt = tk(b) - t0;
        q->pend = 0;
    } else {
        noise(b, c->bufs->sa[0], n);
        noise(b, c->bufs->sa[1], n);
        t0 = tk(b);
        fxm_process(&m->mst, c->bufs->sa[0], c->bufs->sa[1], n);
        dt = tk(b) - t0;
    }
    if (b->blk++ >= BENCH_WARM) {
        if (cold && b->k1 < BENCH_NO_SAMPLES)
            b->s1[b->k1++] = (float)dt;
        else if (!cold && b->k2 < BENCH_NO_SAMPLES)
            b->s2[b->k2++] = (float)dt;
    }
    return b->k1 >= BENCH_NO_SAMPLES && b->k2 >= BENCH_NO_SAMPLES;
}

static int cache_step(bench_t *b, core_t *c, uint32_t n)
{
    uint32_t t0, dt, t;
    if (b->blk && b->blk % BENCH_RESTRIKE == 0u)
        for (t = 0; t < 8u; t++)
            if (b->oneshot8 >> t & 1u) {
                vpool_note_off(&c->vp, t, t, 48u + 5u * t);
                vpool_note_on(&c->vp, t, t, 48u + 5u * t, 100, 0);
            }
    if (b->it.id == BC_SENDS || b->it.id == BC_MASTER)
        return cache_serial(b, c, n);
    bus_ready(b, c, n);
    t0 = tk(b);
    vpool_render(&c->vp, &b->bus, 0, n);
    if (b->it.id == BC_MIXED8FX)
        for (t = 0; t < 8u; t++)
            fxi_process_mono(&c->mix.ins[t][0], c->bufs->trk[t], n);
    dt = tk(b) - t0;
    if (b->blk++ >= BENCH_WARM && b->k1 < BENCH_SAMPLES)
        b->s1[b->k1++] = fm_maxf(0.0f, (float)dt - b->base);
    return b->k1 >= BENCH_SAMPLES;
}

static float cache_sum(const bench_t *b)   /* the same run's single-voice rows the cache row is against */
{
    float s = 0.0f;
    uint32_t t;
    for (t = 0; t < 8u; t++) {
        if (b->it.id == BC_VA8)
            s += b->eng1[ENG_VA][1];
        else if (b->it.id == BC_KEYS8)
            s += b->eng1[ENG_KEYS][0];
        else
            s += b->eng1[BC_ENG[t]][0] + (b->it.id == BC_MIXED8FX ? b->ins1[BC_INS[t]] : 0.0f);
    }
    return s;
}

/* ------------------------------------------------------------ a note-on, a span --- */
static void prof_on(bench_t *b);
/* the noteon items (bench.h BK_NOTEON): the engine on track 1 at its defaults, the cache rows' eight engines on
 * tracks 2-9 holding a voice each (the one under test's place: VA), every other track VA and silent */
static void noteon_setup(bench_t *b, core_t *c)
{
    uint32_t t, e = b->it.id;
    fresh_pool(b, c);
    b->oneshot8 = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        bench_track(c, t, ENG_VA, 0);
    for (t = 1; t <= 8u; t++) {
        uint32_t o = BC_ENG[t - 1u] == e ? (uint32_t)ENG_VA : BC_ENG[t - 1u];
        bench_track(c, t, o, 0);
        grv_vt = t;
        if (variant(c, o, 0))
            b->oneshot8 = (uint8_t)(b->oneshot8 | 1u << (t - 1u));
        vpool_note_on(&c->vp, t, t, 48u + 5u * t, 100, 0);
    }
    grv_vt = 0;
    bench_track(c, 0, e, 0);
    (void)variant(c, e, 0);
}

/* a noteon block: most of a block of the others' voices first (the caches as a song leaves them; it stops mid-tick:
 * a note on a tick's first frame would tick the whole group inside the timing), then the note-on on the clock (var
 * 1: the chord's notes, one after another at this frame; var 2: under the profile, its part kept), let go at once
 * (untimed); var 0: then another note right away, warm. The notes move a block (a note struck again while it rings
 * takes its own voice over: another path); once the track's cap is reached each takes the oldest released voice, as
 * a chord change in a song does */
static int noteon_step(bench_t *b, core_t *c, uint32_t n)
{
    static const uint8_t CH[5] = {0, 4, 7, 11, 2};
    const bench_item_t *it = &b->it;
    uint32_t kit = it->id == ENG_KIT, lane0 = kit ? project_lane0(c->prj, 0) : 0u, base = 48u + b->blk * 5u % 12u;
    uint32_t nv = it->var == 1u ? it->voices : 1u, cut = n > 32u ? n - 32u : n, i, t, t0, t1, t2 = 0, t3 = 0;
    if (b->blk && b->blk % BENCH_RESTRIKE == 0u)
        for (t = 1; t <= 8u; t++)
            if (b->oneshot8 >> (t - 1u) & 1u) {
                vpool_note_off(&c->vp, t, t, 48u + 5u * t);
                vpool_note_on(&c->vp, t, t, 48u + 5u * t, 100, 0);
            }
    bus_ready(b, c, n);
    vpool_render(&c->vp, &b->bus, 0, cut);
    if (it->var == 2u)
        prof_on(b);
    t0 = tk(b);
    for (i = 0; i < nv; i++)
        vpool_note_on(&c->vp, 0, kit ? lane0 + i : 0u, kit ? i : base + CH[i], 100, 0);
    t1 = tk(b);
    vpool_prof = 0;
    for (i = 0; i < nv; i++)
        vpool_note_off(&c->vp, 0, kit ? lane0 + i : 0u, kit ? i : base + CH[i]);
    if (it->var == 0u) {
        t2 = tk(b);
        vpool_note_on(&c->vp, 0, kit ? lane0 + 1u : 0u, kit ? 1u : base + CH[4], 100, 0);
        t3 = tk(b);
        vpool_note_off(&c->vp, 0, kit ? lane0 + 1u : 0u, kit ? 1u : base + CH[4]);
    }
    if (n > cut)
        vpool_render(&c->vp, &b->bus, cut, n - cut);
    if (b->blk++ >= BENCH_WARM && b->k1 < BENCH_NO_SAMPLES) {
        uint32_t k = PF_NO_SCAN + (it->rate < NP_N ? it->rate : 0u);
        b->s1[b->k1++] = it->var == 2u ? fm_maxf(0.0f, (float)b->prof.t[k] - (float)b->prof.n[k] * b->povh)
                                       : (float)(t1 - t0);
        if (it->var == 0u)
            b->s2[b->k2++] = (float)(t3 - t2);
    }
    return b->k1 >= BENCH_NO_SAMPLES;
}

/* a span block (bench.h BK_SPAN; the cache rows' mixed8 set-up): the block rendered whole, cut once and cut three
 * times, in turn */
static int span_step(bench_t *b, core_t *c, uint32_t n)
{
    static const uint16_t CUT[3][4] = {{0, 0, 0, 0}, {100, 0, 0, 0}, {40, 100, 190, 0}};
    uint32_t mode = b->blk % 3u, t0, dt, t, i, pos = 0;
    if (b->blk && b->blk % BENCH_RESTRIKE == 0u)
        for (t = 0; t < 8u; t++)
            if (b->oneshot8 >> t & 1u) {
                vpool_note_off(&c->vp, t, t, 48u + 5u * t);
                vpool_note_on(&c->vp, t, t, 48u + 5u * t, 100, 0);
            }
    bus_ready(b, c, n);
    t0 = tk(b);
    for (i = 0; i < 4u && CUT[mode][i] && CUT[mode][i] < n; i++) {
        vpool_render(&c->vp, &b->bus, pos, CUT[mode][i] - pos);
        pos = CUT[mode][i];
    }
    vpool_render(&c->vp, &b->bus, pos, n - pos);
    dt = tk(b) - t0;
    if (b->blk++ >= BENCH_WARM + 2u) {
        if (mode == 0u && b->k1 < BENCH_NO_SAMPLES)
            b->s1[b->k1++] = (float)dt;
        else if (mode == 1u && b->k3 < BENCH_NO_SAMPLES)
            b->s1[BENCH_NO_SAMPLES + b->k3++] = (float)dt;
        else if (mode == 2u && b->k2 < BENCH_NO_SAMPLES)
            b->s2[b->k2++] = (float)dt;
    }
    return b->k1 >= BENCH_NO_SAMPLES && b->k2 >= BENCH_NO_SAMPLES && b->k3 >= BENCH_NO_SAMPLES;
}

static void setup(bench_t *b, core_t *c)
{
    project_t *P = c->prj;
    mix_t *m = &c->mix;
    const bench_item_t *it = &b->it;
    uint32_t i, t;
    b->blk = b->k1 = b->k2 = b->k3 = 0;
    b->max1 = 0;
    fresh_pool(b, c);
    b->povh = DEV_CAL && (it->kind == BK_STAGE || it->kind == BK_MIXST || it->kind == BK_NOTEON) ? prof_ovh(b) : 0.0f;
    if (DEV_CAL && it->kind == BK_NOTEON) {
        noteon_setup(b, c);
        return;
    }
    if (DEV_CAL && it->kind == BK_SPAN) {        /* (its id: the cache rows' mixed8) */
        cache_setup(b, c);
        return;
    }
    if (DEV_LAB && it->kind == BK_CONT) {
        cont_setup(b, c);
        return;
    }
    if (DEV_LIVE && it->kind == BK_SONG) {
        song_setup(b, c);
        return;
    }
    if (DEV_LIVE && it->kind == BK_LIVE) {
        live_setup(b, c);
        return;
    }
    if (DEV_LAB && it->kind == BK_CACHE) {
        cache_setup(b, c);
        return;
    }
    if (!DEV_CAL && !DEV_LAB)
        return;
    switch (it->kind == BK_STAGE ? (uint32_t)BK_ENG
            : it->kind == BK_MIXST || it->kind == BK_MIXQ || it->kind == BK_MIXP || it->kind == BK_MIXCP
                ? (uint32_t)BK_MIX
                : it->kind) {
    case BK_MICRO:
        if (!DEV_LAB)
            break;
        micro_ready(b, c);
        break;
    case BK_ENG:
        bench_track(c, 0, it->id, it->kind == BK_STAGE ? ST_RSH(it->rate) : it->rate);
        b->oneshot = (uint8_t)variant(c, it->id, it->var);
        strike(b, c, 0);
        break;
    case BK_POST:
        if (!DEV_CAL)
            break;
        bench_track(c, 0, it->id, 0);
        if (it->var)
            set0(c, it->id == ENG_ORGAN ? PID_ENGINE + ORGAN_VIB : PID_ENGINE + ENS_DEPTH,
                 it->id == ENG_ORGAN ? ORGAN_VIB_C3 : 100);
        if (m->post_mem[0] && engine_post(it->id))
            engine_post(it->id)->reset(m->post_mem[0]);
        m->post_eng[0] = 0xFFu;       /* (the mix resets it again after the bench) */
        break;
    case BK_INS:
        ins_setup(&m->ins[0][0], it->id, it->var);
        break;
    case BK_SEND:
        if (!DEV_CAL)
            break;
        if (it->id) {
            fxr_reset(&m->rev);
            for (i = 0; i < REV_N; i++)
                fxr_set(&m->rev, i, (float)FXR_PARAMS[i].def);
            if (it->var) {
                fxr_set(&m->rev, REV_TYPE, REV_HALL);
                fxr_set(&m->rev, REV_SIZE, 100.0f);
                fxr_set(&m->rev, REV_DECAY, 100.0f);
            }
        } else {
            fxd_reset(&m->dly);
            for (i = 0; i < DLY_N; i++)
                fxd_set(&m->dly, i, (float)FXD_PARAMS[i].def);
            if (it->var) {
                fxd_set(&m->dly, DLY_MOD, 100.0f);
                fxd_set(&m->dly, DLY_LOFI, 100.0f);
                fxd_set(&m->dly, DLY_FDBK, 100.0f);
                fxd_set(&m->dly, DLY_MODE, DLY_PING);
            }
        }
        break;
    case BK_MASTER:
        fxi_type(&m->mst.ins[0], FX_NONE);
        fxi_type(&m->mst.ins[1], FX_NONE);
        fxm_reset(&m->mst);
        for (i = 0; i < MST_N; i++)
            fxm_set(&m->mst, i, (float)FXM_PARAMS[i].def);
        if (it->var) {
            fxm_set(&m->mst, MST_LOW, 6.0f);
            fxm_set(&m->mst, MST_MID, 6.0f);
            fxm_set(&m->mst, MST_HIGH, 6.0f);
            fxm_set(&m->mst, MST_THRESH, -36.0f);
        }
        break;
    case BK_PIN: {                    /* var 1: every value at its top (the choices too: the shortest, the most) */
        if (!DEV_CAL)
            break;
        uint8_t v[FXP_NPAR];
        fxp_reset(&m->pin);
        fxp_defaults(it->id, v);
        for (i = 0; it->var && i < FXP_NPAR; i++)
            v[i] = (uint8_t)(FXP_PARAMS[it->id][i].max - FXP_PARAMS[it->id][i].min);
        if (m->buf && (it->id == FXP_SCRATCH || it->id == FXP_BACKSPIN)) {   /* a pre-roll to read back */
            m->pin.arm_lane = 4096u;
            for (i = 0; i < 12u; i++) {
                noise(b, m->buf->sb[0], GROOVE_BLOCK);
                noise(b, m->buf->sb[1], GROOVE_BLOCK);
                fxp_process(&m->pin, m->buf->sb[0], m->buf->sb[1], GROOVE_BLOCK, 5500.0f);
            }
            m->pin.arm_lane = 0u;
        }
        fxp_engage(&m->pin, it->id, v);
        break;
    }
    case BK_MIX:                      /* every track VA, no inserts or sends, the FX at their defaults; one core */
        if (!DEV_CAL)
            break;
        for (t = 0; t < GROOVE_TRACKS; t++)
            bench_track(c, t, ENG_VA, 0);
        project_fx_defaults(P);
        project_set_insert(P, GROOVE_TRACKS, 0, FX_NONE);
        project_set_insert(P, GROOVE_TRACKS, 1, FX_NONE);
        P->fx.pin_target = PRJ_PIN_MASTER;
        fxp_reset(&m->pin);
        fxm_reset(&m->mst);           /* (from scratch: not still releasing the master items' noise, 1-2 s) */
        fxd_reset(&m->dly);           /* the send buses at rest too: the send and punch-in items fed their lines */
        fxr_reset(&m->rev);           /* noise straight, with no mix to count their idle blocks */
        mix_sends_rest(m);            /* (0.2.12: and no block of a song's sends left stashed for the FX) */
        /* the faders from rest too (0.2.8): a silent track's fader is skipped (mix_sum), so its gains stay where the
         * last music left them. A song's send levels there ramped to 0 over the first voiced block of "mix 8va", which
         * woke the DELAY and REVERB for the whole item (0.2.5-0.2.7: about 500 against its own blocks' 366 in mixq,
         * which came after with the faders already at 0) */
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (i = 0; i < 4u; i++)
                m->g[t][i] = 0.0f;
        c->hk.cpu2_on = 0;
        if (it->id)                   /* "8va": a voice on each of the first 8 tracks (the row's meaning since 0.1.4;
                                       * a voice a track over 12 tracks read 1.5 x in 0.2.3), the other 4 empty */
            for (t = 0; t < BENCH_MIX_VOICES; t++)
                vpool_note_on(&c->vp, t, t, 60, 100, 0);
        break;
    default:
        break;
    }
}

static uint32_t sounding(const core_t *c)
{
    uint32_t i, n = 0;
    for (i = 0; i < GROOVE_VOICES; i++)
        n += c->vp.v[i].on;
    return n;
}

static int c2_eligible(const bench_t *b)
{
    return bench_io.c2ok && b->it.kind == BK_ENG && b->it.rate == 0u && b->max1 < BENCH_C2_LIMIT;
}

static void prof_on(bench_t *b)      /* the stage profile for this block (voice/pool.h vpool_prof) */
{
    uint32_t i;
    for (i = 0; i < PF_N; i++)
        b->prof.t[i] = b->prof.n[i] = 0u;
    b->prof.ticks = b->hk.ticks;
    if (b->prof.ticks)
        vpool_prof = &b->prof;
}

/* one block of the item: 1 when it has its samples */
static int step(bench_t *b, core_t *c, float *l, float *r, uint32_t n)
{
    const bench_item_t *it = &b->it;
    mix_t *m = &c->mix;
    mix_bufs_t *B = c->bufs;
    uint32_t t0 = 0, t1 = 0, nv = 0;
    int timed = b->blk >= BENCH_WARM, on2 = 0;
    float spp = seq_spp(&c->seq);
    if (DEV_LAB && it->kind == BK_CONT)
        return cont_step(b, c, n);
    if (DEV_LIVE && it->kind == BK_SONG)
        return song_step(b, c, l, r, n);
    if (DEV_LIVE && it->kind == BK_LIVE)
        return live_step(b, c, l, r, n);
    if (DEV_CAL && it->kind == BK_NOTEON)
        return noteon_step(b, c, n);
    if (DEV_CAL && it->kind == BK_SPAN)
        return span_step(b, c, n);
    if (DEV_LAB && it->kind == BK_CACHE)
        return cache_step(b, c, n);
    if (!DEV_CAL && !DEV_LAB)
        return 1;
    switch (it->kind) {
    case BK_POOL:
    case BK_ENG:
    case BK_STAGE:
        if (it->kind != BK_POOL && b->oneshot && b->blk && b->blk % BENCH_RESTRIKE == 0u)
            strike(b, c, 1);
        nv = sounding(c);
        bus_ready(b, c, n);
        if (timed && c2_eligible(b) && b->k1 >= 4u && b->k2 < BENCH_C2_SAMPLES && b->blk % 3u == 2u) {
            grv_bj = b, grv_bjc = c;
            t0 = tk(b);
            if (b->hk.cpu2_run(bench_job, 0)) {
                on2 = b->hk.cpu2_wait() == 0 ? 1 : -1;
                t1 = tk(b);
            }
            if (on2 != 1) {           /* not taken, or dropped: here, and no more jobs */
                bench_io.c2ok = 0;
                on2 = 0;
                bus_ready(b, c, n);
                t0 = tk(b);
                vpool_render(&c->vp, &b->bus, 0, n);
                t1 = tk(b);
            }
        } else {
            if (it->kind == BK_STAGE)
                prof_on(b);
            t0 = tk(b);
            vpool_render(&c->vp, &b->bus, 0, n);
            t1 = tk(b);
            vpool_prof = 0;
        }
        break;
    case BK_MICRO:
        if (!DEV_LAB)
            break;
        t0 = tk(b);
        micro(it->id, B->trk[0], B->trk[1], (int16_t *)(void *)B->trk[2], MI_FL, (float *)c->fxmem, b->hk.ticks);
        t1 = tk(b);
        break;
    case BK_C2JOB:
        if (!DEV_CAL)
            break;
        if (!bench_io.c2ok)
            return 1;
        t0 = tk(b);
        if (!b->hk.cpu2_run(bench_nop, 0) || b->hk.cpu2_wait() != 0) {
            bench_io.c2ok = 0;
            return 1;
        }
        t1 = tk(b);
        break;
    case BK_POST: {
        if (!DEV_CAL)
            break;
        const engine_post_t *pe = engine_post(it->id);
        if (!pe || !m->post_mem[0])
            return 1;
        noise(b, B->trk[0], n);
        t0 = tk(b);
        (void)pe->run(m->post_mem[0], B->trk[0], B->rt[0], n, bget, c->prj);
        t1 = tk(b);
        break;
    }
    case BK_INS: {
        fxi_t *f = &m->ins[0][0];
        noise(b, B->trk[0], n);
        if (it->voices)
            noise(b, B->rt[0], n);
        if (it->id == FX_DUCK) {
            if (it->var) {
                noise(b, B->trk[1], n);
                fxi_duck_key(f, B->trk[1]);
            } else if (b->blk % BENCH_RESTRIKE == 0u) {
                fxi_duck_hit(f, 0);
            }
        }
        t0 = tk(b);
        if (it->voices)
            fxi_process(f, B->trk[0], B->rt[0], n);
        else
            fxi_process_mono(f, B->trk[0], n);
        t1 = tk(b);
        break;
    }
    case BK_SEND:
        if (!DEV_CAL)
            break;
        noise(b, B->sa[0], n);
        noise(b, B->sa[1], n);
        t0 = tk(b);
        if (it->id)
            fxr_process(&m->rev, B->sa[0], B->sa[1], n, GROOVE_BLOCK);
        else
            fxd_process(&m->dly, B->sa[0], B->sa[1], n, spp, GROOVE_BLOCK);
        t1 = tk(b);
        break;
    case BK_MASTER:
    case BK_PIN:
        if (!DEV_CAL)
            break;
        noise(b, l, n);
        noise(b, r, n);
        t0 = tk(b);
        if (it->kind == BK_MASTER) {
            fxm_process(&m->mst, l, r, n);
        } else {
            fxp_process(&m->pin, l, r, n, spp);
            if (it->id >= FXP_THROW && it->id <= FXP_ECHOOUT) {   /* the send punch-ins: the buses they wake */
                uint32_t j;
                fxp_sends(&m->pin, n, spp, &m->ps);
                for (j = 0; j < n; j++)
                    B->sa[0][j] = l[j] * m->ps.thr[0], B->sa[1][j] = r[j] * m->ps.thr[0];
                if (it->id != FXP_WASH)
                    fxd_process(&m->dly, B->sa[0], B->sa[1], n, spp, GROOVE_BLOCK);
                for (j = 0; j < n; j++)
                    B->sb[0][j] = l[j] * m->ps.thr[1], B->sb[1][j] = r[j] * m->ps.thr[1];
                if (it->id != FXP_THROW)
                    fxr_process(&m->rev, B->sb[0], B->sb[1], n, GROOVE_BLOCK);
            }
        }
        t1 = tk(b);
        break;
    default:                          /* BK_MIX, BK_MIXST, BK_MIXQ, BK_MIXP, BK_MIXCP */
        if (!DEV_CAL)
            return 1;
        if (it->kind == BK_MIXST || (it->kind == BK_MIXP && !it->var))
            prof_on(b);
        if (it->kind == BK_MIXP && it->var)
            c->hk.ticks = 0;          /* (mixn: the render reads no clock; the bench's own b->hk times it) */
        t0 = tk(b);
        core_render(c, l, r, n);
        t1 = tk(b);
        vpool_prof = 0;
        c->hk.ticks = b->hk.ticks;
        break;
    }
    b->blk++;
    if (timed) {
        uint32_t dt = t1 - t0;
        float v = (float)dt;
        if (it->kind == BK_ENG) {
            if (nv) {
                v = (v - b->base - (on2 ? b->base2 : 0.0f)) / (float)nv;
                if (on2)              /* (a job is handed over only while s2 has room: above) */
                    b->s2[b->k2++] = v;
                else if (b->k1 < BENCH_SAMPLES)   /* (full while the second core's set fills: no more taken) */
                    b->s1[b->k1++] = v;
            }
            if (!on2 && dt > b->max1)
                b->max1 = dt;
        } else if (it->kind == BK_STAGE) {   /* the stage's ticks, a voice's share */
            uint32_t k = ST_PF[ST_K(it->rate) < ST_N ? ST_K(it->rate) : 0u];
            if (nv && b->k1 < BENCH_SAMPLES)
                b->s1[b->k1++] = fm_maxf(0.0f, (float)b->prof.t[k] - (float)b->prof.n[k] * b->povh) / (float)nv;
        } else if (it->kind == BK_MIXST) {
            uint32_t k = PF_CLEAR + (it->rate < BENCH_STAGES ? it->rate : 0u);
            if (b->k1 < BENCH_SAMPLES)
                b->s1[b->k1++] = fm_maxf(0.0f, (float)b->prof.t[k] - (float)b->prof.n[k] * b->povh);
        } else if (it->kind == BK_MIXCP) {   /* (the render's own stage, core.h CP_*: its clock, no bench profile) */
            if (b->k1 < BENCH_SAMPLES)
                b->s1[b->k1++] = (float)c->prof.blk[it->rate < CP_CORE1 ? it->rate : 0u];
        } else if (b->k1 < BENCH_SAMPLES) {
            b->s1[b->k1++] = v;
        }
    }
    if (b->blk >= BENCH_WARM + 3u * (BENCH_SAMPLES + BENCH_C2_SAMPLES))
        return 1;                     /* (one-shots that rarely sounded: what there is) */
    return b->k1 >= BENCH_SAMPLES && (b->k2 >= BENCH_C2_SAMPLES || !c2_eligible(b));
}

static void finish_item(bench_t *b, core_t *c)
{
    bench_res_t *o = &b->res[bench_io.rw % BENCH_RING];
    const bench_item_t *it = &b->it;
    if (DEV_LIVE && it->kind == BK_SONG) {
        song_finish(b, c);
        return;
    }
    if (DEV_LIVE && it->kind == BK_LIVE) {        /* (its rows are in: live_step) */
        fresh_pool(b, c);
        bench_io.item++;
        b->fresh = 1;
        return;
    }
    if (!DEV_CAL && !DEV_LAB)
        return;
    o->pm3 = o->pm4 = 0.0f;
    o->b[0] = o->b[1] = o->b[2] = o->b[3] = 0;
    o->kind = it->kind, o->id = it->id, o->var = it->var, o->rate = it->rate, o->voices = it->voices;
    if (it->kind == BK_NOTEON || it->kind == BK_SPAN) {   /* (0.2.10: medians of their own sets of samples) */
        o->flags = b->k1 ? 0u : BR_NONE;
        o->n = b->k1;
        o->pm = median(b->s1, b->k1) * (1.0f / BENCH_TICKS_PM);
        o->pm2 = median(b->s2, b->k2) * (1.0f / BENCH_TICKS_PM);
        if (DEV_CAL && it->kind == BK_SPAN) {
            o->pm3 = o->pm2;
            o->pm2 = median(b->s1 + BENCH_NO_SAMPLES, b->k3) * (1.0f / BENCH_TICKS_PM);
        }
        fresh_pool(b, c);
        bench_io.rw++;
        bench_io.item++;
        b->fresh = 1;
        return;
    }
    o->flags = (uint8_t)((it->kind == BK_INS && it->voices ? BR_STEREO : 0u) | (it->var ? BR_MAX : 0u));
    if (it->kind == BK_ENG || it->kind == BK_CONT || it->kind == BK_CACHE || it->kind == BK_MIXP)
        o->flags &= (uint8_t)~BR_MAX;
    o->n = b->k1;
    o->pm = median(b->s1, b->k1) * (1.0f / BENCH_TICKS_PM);
    o->pm2 = 0.0f;
    if (b->k2) {
        o->pm2 = median(b->s2, b->k2) * (1.0f / BENCH_TICKS_PM);
        o->flags |= BR_C2;
    }
    if (!b->k1)
        o->flags |= BR_NONE;
    if (it->kind == BK_MIXQ && b->k1) {   /* (median sorted s1: the spread) */
        o->pm2 = b->s1[b->k1 * 9u / 10u] * (1.0f / BENCH_TICKS_PM);
        o->pm3 = b->s1[b->k1 - 1u] * (1.0f / BENCH_TICKS_PM);
    }
    if (DEV_LAB && it->kind == BK_CACHE)         /* (the serial rows: the same work with no voices before it, their second set) */
        o->pm4 = it->id == BC_SENDS || it->id == BC_MASTER ? o->pm2 : cache_sum(b);
    if (it->kind == BK_ENG && it->rate == 0u && it->voices == 1u && it->var < 2u && it->id < ENG_COUNT)
        b->eng1[it->id][it->var] = o->pm;
    if (it->kind == BK_INS && !it->var && !it->voices && it->id < FX_INSERT_COUNT)
        b->ins1[it->id] = o->pm;
    if (it->kind == BK_POOL)
        b->base = o->pm * BENCH_TICKS_PM;
    if (it->kind == BK_C2JOB)
        b->base2 = o->pm * BENCH_TICKS_PM;
    if (it->kind == BK_PIN)
        fxp_reset(&c->mix.pin);
    bench_io.rw++;
    bench_io.item++;
    b->fresh = 1;
}

static void finish(bench_t *b, core_t *c)   /* everything back as it was (stopped: only tails are lost) */
{
    const uint8_t *q = (const uint8_t *)b->snap;
    uint8_t *p = (uint8_t *)c->prj;
    uint32_t i;
    for (i = 0; i < BENCH_SNAP_BYTES; i++)
        p[i] = q[i];
    fresh_pool(b, c);
    c->hk = b->hk;
    c->mix.noshed = 0;
    {   /* the debt valve back as the machine had it, from rest */
        uint8_t *z = (uint8_t *)&c->vlv;
        for (i = 0; i < (uint32_t)sizeof c->vlv; i++)
            z[i] = 0;
        c->vlv.on = b->vlv;
    }
    mix_init(c);
    bench_io.live = 0;
    bench_io.active = 0;
    bench_io.done = 1;
}

void bench_render(bench_t *b, core_t *c, float *l, float *r, uint32_t n)
{
    uint32_t i;
    if (n > GROOVE_BLOCK)
        n = GROOVE_BLOCK;
    if (b->rest) {                    /* the bench's own breather (bench.h BENCH_RUN): nothing this block */
        b->rest--;
    } else if (bench_io.active && c->bufs && bench_io.rw - bench_io.rr < BENCH_RING) {
        uint32_t t0 = tk(b);
        if (b->fresh) {               /* a block of its own for the set-up (untimed) */
            if (!bench_item(bench_io.only, bench_io.item, &b->it))
                finish(b, c);
            else {
                setup(b, c);
                b->fresh = 0;
            }
        } else if (step(b, c, l, r, n)) {
            finish_item(b, c);
        }
        if (tk(b) - t0 <= LIVE_LATE_TICKS) {
            b->lrun = 0;
        } else if (++b->lrun >= BENCH_RUN) {
            b->lrun = 0;
            b->rest = BENCH_REST;
        }
    }
    for (i = 0; i < n; i++)
        l[i] = r[i] = 0.0f;
}

/* ------------------------------------------------------------ the device's --- */
static bench_t dev_bench;             /* (2 KB of .bss: a dev build's only) */

int bench_dev_supports(uint32_t only)
{
    return !(only & ALL_MASK & ~BUILT_MASK);
}

int bench_dev_built(void)
{
    return KEEP[0] != 0;
}

int bench_dev_start(core_t *c, void *snap, uint32_t snap_bytes, uint32_t flags, uint32_t only)
{
    return bench_start(&dev_bench, c, snap, snap_bytes, flags, only);
}

void bench_dev_render(core_t *c, float *l, float *r, uint32_t n)
{
    bench_render(&dev_bench, c, l, r, n);
}

int bench_dev_pop(bench_res_t *r)
{
    return bench_pop(&dev_bench, r);
}

#else /* a release build: no bench (app.c answers "bench: not in this build") */

int bench_dev_supports(uint32_t only)
{
    (void)only;
    return 0;
}

int bench_dev_built(void)
{
    return KEEP[0] == 0;              /* (never: 0) */
}

int bench_dev_start(core_t *c, void *snap, uint32_t snap_bytes, uint32_t flags, uint32_t only)
{
    (void)c;
    (void)snap;
    (void)snap_bytes;
    (void)flags;
    (void)only;
    return BENCH_ABSENT;
}

void bench_dev_render(core_t *c, float *l, float *r, uint32_t n)
{
    (void)c;
    (void)l;
    (void)r;
    (void)n;
}

int bench_dev_pop(bench_res_t *r)
{
    (void)r;
    return 0;
}

uint32_t bench_row(const bench_res_t *r, char *t, uint32_t max)
{
    (void)r;
    if (max)
        t[0] = 0;
    return 0;
}

#endif
