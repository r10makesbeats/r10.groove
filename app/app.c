/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats
 * Copyright (C) 2026 Charles Vestal (the parts from fm1-base's template, which remain available under MPL-2.0) */
/* r10.groove: the platform glue (started from fm1-base's template, MPL-2.0). Part of the unity build
 * (device/unity.c, host/plat_host.c), after the platform: gfx.c, announce.c and touch.c are in scope.
 *
 * Slice 2: the whole sequencer (core/core.h) playing test voices, driven by the control map (ctl/nav.h). This file
 * only joins them to the platform: the panel into nav, the render into core, MIDI in and out, the lights, the screen,
 * and the storage (slice 6: projects and presets in the flash's slot stores, store/flash_map.h; only while stopped).
 *
 * Threads: app_render runs in the audio interrupt and owns the sequencer and the voices; the main loop (app_frame)
 * owns the UI and the settings and talks to the render only through single-writer request fields, volatile scalars
 * and, for multi-field edits of the playing pattern, plat_lock (core_hooks_t). On one core an interrupt cannot interleave with itself, so a single-writer request is enough; the second
 * core (slice 7) gets one render job per block and its own output buffer (docs/DESIGN.md § Render). */
#include "fastmath.h"
#include "groove.h"
#include "core/core.h"
#include "voice/chain.h"
#include "engines/bass.h"
#include "engines/kit.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "ctl/nav.h"
#include "seq/follow.h"
#include "store/settings.h"
#include "store/flash_map.h"
#include "store/jstore.h"
#include "store/projfile.h"
#include "store/preset.h"
#include "core/remote.h"
#include "core/xfer.h"
#include "core/edit.h"
#include "seq/udefs.h"
#include "dev/bench.h"
#include "core/batt.h"
#include "ui/screen.c"

/* the flash layout against the platform's windows (store/flash_map.h) */
typedef char grv_prj_in_data[FMAP_PRJ_BASE >= PLAT_DATA_LO && FMAP_PRJ_END <= FMAP_STORE_LO ? 1 : -1];
typedef char grv_pre_in_xdata1[FMAP_PRE_BASE >= PLAT_XDATA1_LO && FMAP_PRE_END <= PLAT_XDATA1_HI ? 1 : -1];
typedef char grv_store_above[FMAP_STORE_LO == 0xDC000u ? 1 : -1];   /* (app.h APP_STORE_MAP's lowest object) */
typedef char grv_nav_slots[NAV_PRJ_SLOTS == FMAP_PRJ_SLOTS ? 1 : -1];
typedef char grv_kit_in_xdata1[FMAP_KIT_BASE >= FMAP_PRE_END && FMAP_KIT_END <= PLAT_XDATA1_HI ? 1 : -1];
typedef char grv_kit_bank[FMAP_KIT_SLOTS == 1u ? 1 : -1];   /* the KIT's user bank (store/preset.h preset_bank_of) */
/* the project regions' tails: in XDATA1 below the kit store, whole sectors, their erased bytes the store's */
typedef char grv_tail_in_xdata1[FMAP_TAIL_BASE >= PLAT_XDATA1_LO && FMAP_TAIL_END <= FMAP_KIT_BASE
                                && !(FMAP_TAIL_REGION & (FMAP_SECTOR - 1u)) ? 1 : -1];
typedef char grv_tail_room[FMAP_PRJ_ROOM == FMAP_PRJ_REGION - JSTORE_HEAD
                                            + FMAP_TAIL_REGION / FMAP_SECTOR * JSTORE_TAIL_SEC ? 1 : -1];
/* (projfile_check reads a saved project's bytes before the bank in place: the first extent holds them) */
typedef char grv_head_fits[PROJFILE_HEAD_BYTES <= FMAP_PRJ_REGION - JSTORE_HEAD ? 1 : -1];
typedef char grv_ud_fits[SETTINGS_UD == UDEFS_BYTES && UDEFS_BYTES <= XD_REC_MAX ? 1 : -1];   /* (the player's defaults' record) */

static settings_t set;
static uint8_t grv_set_saved;                /* the settings record in the flash matches set */
static const jflash_t grv_flash = {plat_data, plat_data_erase, plat_data_write};
static jstore_t grv_prj_js, grv_kit_js;      /* the project slots, the kit bank (store/flash_map.h) */
/* a kit preset save's copy of its bank (3.6 KB), and the bench's copy of the project's head (3.8 KB with 12 tracks:
 * never both at once, a bench runs stopped and nothing saves meanwhile): PLAT_SPARE, NOINIT's room past the reset-kept
 * records, outside the SRAM budget (zeroed at boot as .bss; docs/DESIGN.md § RAM and flash) */
static union {
    preset_bank_t bank;
    uint8_t snap[BENCH_SNAP_BYTES];
} grv_spare PLAT_SPARE;
#define grv_pbank (grv_spare.bank)
static xf_dump_t grv_dump;                   /* a project going out to the computer (core/xfer.h) */
static xf_rx_t grv_rx;                       /* .. or coming in from it, into a slot */
static int grv_wiped;                        /* (tests) the sectors the layout's first start erased */
static ed_t grv_ed PLAT_POOL;                /* the editor's link (core/edit.h, 0.5.0: a browser's copy of the machine;
                                              * main loop only; in the pool, out of the unity's ordinary statics) */
static void grv_answer_later(const char *t);  /* (the remote's: below) */
static volatile uint8_t grv_hold;            /* the render outputs silence: the main loop is swapping the project */

/* the big buffers live in the pool (docs/DESIGN.md § RAM and flash) */
static project_t prj PLAT_POOL;
static pattern_t pats[2] PLAT_POOL;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u] PLAT_POOL;
static uint32_t clip_buf[GROOVE_UNDO_BYTES / 4u] PLAT_SPARE;   /* the clipboard (main loop only): NOINIT's spare room */
static core_t core PLAT_POOL;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u] PLAT_POOL;   /* the BASS strings */
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u] PLAT_POOL;   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u] PLAT_POOL;
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u] PLAT_POOL;
static uint32_t piano_mem[GROOVE_PIANO_SLOTS * PIANO_SLOT_BYTES / 4u] PLAT_POOL;   /* the PIANO voices' modes */
static uint32_t fx_mem[MIX_MEM_BYTES / 4u] PLAT_POOL;   /* the FX lines: delay, reverb, punch-in capture, inserts */
static mix_bufs_t grv_mixbuf;                 /* the mix's block buffers (15 KB): .bss, beside the render's own */
static nav_t nav PLAT_SPARE;                  /* (main loop only, like the clipboard: NOINIT's spare room, zeroed at
                                               * boot as .bss; the linker refuses what does not fit) */
/* the on-device bench (dev/bench.h): runs in the render, stopped; a dev build's only (0.4.3: its state is
 * dev/bench.c's, what the app reads of it bench_io) */
static batt_t grv_batt_st PLAT_SPARE;         /* the battery's % (core/batt.h): main loop only (NOINIT's spare room,
                                               * like nav; set by batt_init at every start) */

/* ------------------------------------------------------------------ render --- */
static float bufl[APP_BLOCK], bufr[APP_BLOCK];
static float gain_now;                        /* glides to MASTER: no step at a block's edge */

/* MASTER is the volume after the limiter (core/mix.h): the limiter always sees the same mix, and the output never
 * passes its ceiling (MASTER at most unity) */
#ifdef PLAT_HOST
static uint32_t grv_bad;                      /* (host) blocks with a sample not finite or past 4x full scale */
#endif

/* the output's 24-bit words under MASTER (its gain eased over ~5 ms): RAM code, every frame through it (docs/DESIGN.md
 * § CPU budget, "RAM code"); returns the gain reached */
PLAT_RAM_CODE static float grv_to24(int32_t *lr, const float *l, const float *r, uint32_t n, float gain, float g)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        float a = l[i] < -1.0f ? -1.0f : l[i] > 1.0f ? 1.0f : l[i];
        float b = r[i] < -1.0f ? -1.0f : r[i] > 1.0f ? 1.0f : r[i];
        g += (gain - g) * 0.004f;     /* ~5 ms */
        lr[2 * i] = (int32_t)(a * g);
        lr[2 * i + 1] = (int32_t)(b * g);
    }
    return g;
}

static void grv_render_block(int32_t *lr, uint32_t n, float gain)
{
    core_render(&core, bufl, bufr, n);
#ifdef PLAT_HOST
    for (uint32_t i = 0; i < n; i++)
        if (!(bufl[i] == bufl[i]) || !(bufr[i] == bufr[i]) || fm_fabsf(bufl[i]) > 4.0f || fm_fabsf(bufr[i]) > 4.0f) {
            grv_bad++;
            break;
        }
#endif
    gain_now = PLAT_FAR(grv_to24)(lr, bufl, bufr, n, gain, gain_now);
}

/* the bench's live rows (core/bench.h bench_plat_t): the output stage on the block it rendered, inside its timed
 * span as grv_render_block has it; MASTER at 0, so the words are silence */
static int32_t *grv_bench_lr;                 /* where the bench's block goes (NULL: written) */
static void grv_bench_out(const float *l, const float *r, uint32_t n)
{
    if (grv_bench_lr)
        (void)PLAT_FAR(grv_to24)(grv_bench_lr, l, r, n, 0.0f, 0.0f);
    grv_bench_lr = 0;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t pkt;
    int port;
    float gain = (float)master_q12 * (8388607.0f / 4096.0f);   /* MASTER (fm1-base's square law), to 24 bits */
    if (bench_io.active) {                   /* the bench owns the machine: it times one block a block, silent */
        uint32_t i;
        while (plat_midi_in(&pkt, &port))    /* (MIDI in dropped: no note, clock or start meanwhile) */
            ;
        while (n) {
            uint32_t m = n > APP_BLOCK ? APP_BLOCK : n;
            grv_bench_lr = lr;
            bench_dev_render(&core, bufl, bufr, m);
            for (i = 0; grv_bench_lr && i < 2u * m; i++)   /* (a live row's block: already silence, above) */
                lr[i] = 0;
            lr += 2u * m;
            n -= m;
        }
        return;
    }
    if (grv_hold) {                          /* a load swaps the model under the render: silence meanwhile */
        uint32_t i;
        for (i = 0; i < 2u * n; i++)
            lr[i] = 0;
        return;
    }
    while (plat_midi_in(&pkt, &port))        /* clock and notes in, from USB, BLE and the TRS jack */
        core_midi_in(&core, pkt);
    while (n) {
        uint32_t m = n > APP_BLOCK ? APP_BLOCK : n;
        grv_render_block(lr, m, gain);
        lr += 2u * m;
        n -= m;
    }
}

void app_overload(void) { core_overload(&core); }   /* (APP_OVERLOAD: the render took over 90 % of its time) */

void app_panic(void)
{
    core.seq.tp.playing = 0;
    core.seq.tp.req_play = 0;
}

/* --------------------------------------------------------------- settings --- */
static void midi_out(uint32_t pkt) { plat_midi_send(pkt, TO_USB | TO_BLE); }

/* an empty project: every registered default, every pattern empty. What a first start, NEW, CLEAR on the slot in
 * use and the fallback from a bad slot give (0.2.14, r10: "no starter content, projects should be empty"; until
 * then the starter beat, core_demo, which is now the tests' and tools' only: the unit fixtures, the host
 * scenarios' "demo" command below, tools/render.c --starter). The factory KITS are presets, not content: they stay */
static void grv_empty(void)
{
    project_defaults(&prj);
    core_reload(&core);
    core_udefs_new(&core);            /* (0.4.1: the player's own defaults over them, when the device holds any) */
}

/* a slot's project into the machine (stopped): 0 loaded; -1 empty slot; -2 another firmware version's (nothing
 * changed); -3 corrupt or out of range (an empty project instead) */
static int grv_load(uint32_t slot)
{
    const uint8_t *b = jstore_data(&grv_prj_js, slot);
    int len = jstore_size(&grv_prj_js, slot), r;
    if (!b || len < 0)
        return -1;
    if (!jstore_check(&grv_prj_js, slot))
        r = -1;                              /* (the CRC no longer holds since the scan) */
    else if ((r = projfile_check(b, (uint32_t)len)) == -2)
        return -2;
    grv_hold = 1;
    if (!r && (uint32_t)len > grv_prj_js.first) {
        /* past the region's first extent (0.3.5: only this version's projects are that long): its bytes copied
         * into the project from both extents, then read where they are */
        b = (const uint8_t *)&prj;
        r = jstore_copy(&grv_prj_js, slot, 0, &prj, (uint32_t)len) ? -1 : 0;
    }
    if (!r)
        r = projfile_read(&prj, b, (uint32_t)len);
    if (r) {
        grv_empty();
        r = -3;
    } else {
        core_reload(&core);
    }
    grv_hold = 0;
    return r;
}

static const preset_bank_t *grv_bank(uint32_t engine)   /* a user preset bank, in place in the flash */
{
    int k = preset_bank_of(engine);
    const preset_bank_t *b = k >= 0 ? (const preset_bank_t *)(const void *)jstore_data(&grv_kit_js, (uint32_t)k) : 0;
    return b && jstore_size(&grv_kit_js, (uint32_t)k) == (int)sizeof *b && preset_bank_valid(b, engine) ? b : 0;
}

/* A picker reads one saved header per selection. Invalidate even when RESTORE changes the same slot. */
static uint8_t grv_info_slot;
static projfile_info_t grv_info;
static void grv_store_refresh(void)
{
    grv_info_slot = NAV_PRJ_SLOTS;
    nav.prj_cur = set.slot;
    nav.prj_used = jstore_used(&grv_prj_js);
}

/* the last start failed (a crash or a hang in its first 30 s: fm1-base's boot guard, the one before safe mode): this
 * start leaves the saved project alone (an empty one plays), so a project that crashes the FM-1 cannot keep it
 * from starting; HOME + SAVE still loads or clears it */
#ifdef PLAT_HOST
#define GRV_START_FAILED 0
#else
#define GRV_START_FAILED (bootguard.failed != 0u)
#endif

static uint8_t grv_cores = 1;
/* the render's stage profile (core.h core_prof_t): the last window taken (a quarter second), the underruns in it */
static struct { core_prof_win_t w; uint32_t xr0, xr, win; uint8_t seq; } grv_prof;
static void grv_prof_take(void)       /* main loop, each quarter second: the window the render handed over, the next asked */
{
    if (core.prof.take)
        return;                       /* (the render has not run a block since the last ask: a hold, a load) */
    if (core.prof.seq != grv_prof.seq) {
        uint32_t x = plat_xruns();
        grv_prof.w = core.prof.out;
        grv_prof.seq = core.prof.seq;
        grv_prof.xr = x - grv_prof.xr0;
        grv_prof.xr0 = x;
        grv_prof.win++;
    }
    core.prof.take = 1;
}
static uint32_t grv_prof_pm(uint32_t k, int worst)   /* a stage of the last window, per mille of a block */
{
    const core_prof_win_t *w = &grv_prof.w;
    float v = worst ? (float)w->max[k] : w->n ? (float)w->sum[k] / (float)w->n : 0.0f;
    return (uint32_t)(v * (1.0f / BENCH_TICKS_PM) + 0.5f);
}
static uint32_t grv_prof_trk(uint32_t t, int worst)   /* a track's voices in the last window, per mille of a block */
{
    const core_prof_win_t *w = &grv_prof.w;
    float v = worst ? (float)w->trk_max[t] : w->n ? (float)w->trk_sum[t] / (float)w->n : 0.0f;
    return (uint32_t)(v * (1.0f / BENCH_TICKS_PM) + 0.5f);
}
typedef char grv_tel_stages[RG_TEL_STAGES == CP_N ? 1 : -1];
/* CPU MODE as the settings hold it (store/settings.h: only a deliberate POWER, 2, is POWER; 0.2.6 defaults LOW LAT) */
static uint8_t grv_cpu_mode(void) { return set.cpu == SETTINGS_CPU_POWER ? CORE_CPU_POWER : CORE_CPU_LOWLAT; }               /* the cores the render runs on (1: the second off, barred or given up) */

static uint32_t grv_ticks(void) { return plat_ticks24(); }

/* the editor's link (core/edit.h): the ring's room and the send are the remote's (below) */
static int grv_room(uint32_t n);
static int grv_ed_room(uint32_t n) { return plat_usb_session() && grv_room(n); }
static void grv_ed_send(const uint8_t *f, uint32_t n) { (void)plat_sysex_send(f, n); }
static uint32_t grv_ed_ms(void) { return plat_ms(); }
static uint32_t grv_ed_sess(void) { return plat_usb_session(); }
static int grv_ed_busy(void) { return bench_io.active; }
static void grv_ed_init(void)
{
    static const ed_io_t IO = {grv_ed_room, grv_ed_send, grv_ed_ms, grv_ed_sess, grv_ed_busy};
#ifdef APP_VERSION
    ed_init(&grv_ed, &core, &nav, &IO, APP_VERSION);
#else
    ed_init(&grv_ed, &core, &nav, &IO, "DEV");
#endif
}

void app_init(void)
{
    static const core_hooks_t HK = {plat_lock,        plat_unlock,   midi_out, plat_cpu2_on,
                                    plat_cpu2_run,    plat_cpu2_wait, grv_ticks};
    int got = plat_store_load(OBJ_SETTINGS, &set, sizeof set), r;
    grv_set_saved = (uint8_t)settings_take(&set, got);   /* (a record from before 0.2.14: CLK OFS 0) */
    if (!grv_set_saved)
        settings_defaults(&set);
    grv_hold = 0;
    batt_init(&grv_batt_st);         /* (not read yet: the header's cell is hollow until the first readings) */
    xf_restore_cancel(&grv_rx);      /* (nothing under way at a start: the host's reboot keeps the statics) */
    grv_dump.src = 0;
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    piano_attach(piano_mem, sizeof piano_mem);
    jstore_init(&grv_prj_js, &grv_flash, FMAP_PRJ_MAGIC, FMAP_PRJ_BASE, FMAP_PRJ_REGION,
                FMAP_PRJ_REGION - JSTORE_HEAD, FMAP_PRJ_REGIONS, FMAP_PRJ_SLOTS);
    jstore_tail(&grv_prj_js, FMAP_TAIL_BASE, FMAP_TAIL_REGION);
    jstore_init(&grv_kit_js, &grv_flash, FMAP_KIT_MAGIC, FMAP_KIT_BASE, FMAP_KIT_REGION,
                FMAP_PRE_ROOM - JSTORE_HEAD, FMAP_KIT_REGIONS, FMAP_KIT_SLOTS);
    jstore_scan(&grv_prj_js);
    jstore_scan(&grv_kit_js);
    if (jstore_size(&grv_kit_js, 0u) < 0) {   /* no kit bank here yet: 0.2.2's (its preset store's KIT bank), once */
        jstore_t old;
        jstore_init(&old, &grv_flash, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION, FMAP_PRE_ROOM - JSTORE_HEAD,
                    FMAP_PRE_REGIONS, FMAP_PRE_SLOTS);
        jstore_scan(&old);
        preset_migrate(&grv_kit_js, &old, &grv_pbank);
    }
    /* the first start of this flash layout (0.1.6 moved the projects: docs/DESIGN.md § Storage): the project area
     * erased once, before the audio, when it holds nothing of this layout; the settings keep their place (the
     * presets too: they did not move), the slot taken into the 4 */
    if (settings_layout(&set, &grv_prj_js, &grv_wiped))
        grv_set_saved = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0;
    /* the second core (docs/DESIGN.md § Render): now or never (before the audio). fm1.toml cpu2_fallback: a unit
     * that misreads on it, faults or runs late goes on with one core (the render does everything there, the
     * governor on one core's budget); barred after such a failure until power-off: one core from the start */
    grv_cores = plat_cpu2_set(1) == 0 ? 2u : 1u;
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    /* the player's defaults (0.4.1, seq/udefs.h), before the project loads or starts empty: the settings' record
     * (none, or a version this firmware does not know: the stock defaults, the record left as it is) */
    (void)core_udefs_put(&core, set.ud[0] ? set.ud : 0);
    core.cpu_mode = grv_cpu_mode();   /* (the device's) */
    core.clk_ofs = set.clk_ofs;       /* (the device's: CLK OFS, ms) */
    core.prg = set.prg;               /* (the device's: PRG CHG) */
    core.mq.hold = GROOVE_AHEAD ? GROOVE_BLOCK : 0u;   /* MIDI out waits the block render-ahead adds to the sound
                                                        * (core/core.h core_mq_t): against the sound as before it */
#if !defined(PLAT_HOST) && !defined(__EMSCRIPTEN__)
    core.vlv.on = 1;                  /* the debt valve (core/core.h): on the FM-1's clock only (the computer's is
                                       * not the render's time: a stall of the process would read as a late block) */
#endif
    core_attach(&core, fx_mem, sizeof fx_mem, &grv_mixbuf);
    bench_io.plat.out = grv_bench_out;    /* (the bench's live rows: the output stage and the underruns, as in play) */
    bench_io.plat.xruns = plat_xruns;
    r = GRV_START_FAILED ? -4 : grv_load(set.slot);
    if (r == -1 || r == -2 || r == -4)       /* nothing saved there (or another version's): an empty project */
        grv_empty();
    nav_init(&nav, &core);
    nav.prj_guard = r != 0;
    nav.user = grv_bank;
    grv_store_refresh();
    grv_ed_init();
    if (r == -2 || r == -3)
        app_say(r == -2 ? "OLD PROJECT" : "BAD PROJECT", "STARTED EMPTY");
    else if (r == -4)
        app_say("SAFE START", "SAVED NOT LOADED");
}

/* The battery (core/batt.h; docs/DESIGN.md § UI, The battery): the reading and the supply, taken in the main loop
 * four times a second (app_frame), never in the render (grv_batt_st: above, with the app's other state). */
#ifdef PLAT_HOST
static int32_t grv_batt_host = -1;    /* (host) the script's cell, mV ("battery MV"; 0 not read; -1: the simulator's) */
static uint8_t grv_usb_host;          /* (host) the script's USB power ("supply 1") */
static int32_t grv_cpu_host = -1;     /* (host) the CPU figure the header shows ("headcpu N"; -1: the measured one) */
#else
/* The device's reading is the key scan's own (felucca-bsp fm1_input.h: fm1_an.batt, a conversion about every 0.2 s
 * while the keys' readings own the converter), not plat_battery_raw: that one is fm1-base's average of it, whole
 * counts moved by a sixteenth of the difference, which stops within 15 counts (0.1 V, 10 to 20 points of %) of the
 * truth. fm1_an is the bsp's, in scope because app.c is compiled inside fm1-base's unity build after it: a bump
 * that renames or retypes it must stop the build here, not show a wrong number */
#ifndef FM1_BATT_EVERY
#error "felucca-bsp's key scan no longer reads the battery (fm1_input.h FM1_BATT_EVERY, fm1_an.batt): see grv_batt_read"
#endif
typedef char grv_batt_scan_is_u16[sizeof fm1_an.batt == 2u ? 1 : -1];
#endif
static int32_t grv_batt_read(int *usb)   /* the converter's counts (0: not read yet); *usb: USB power is in */
{
    /* USB power: a USB host has configured the port. That is the one sign an FM-1 gives. plat_battery_charging (the
     * chip's "5 V on the supply pin", the chip maker's kit's registers) reads 0 on an FM-1 with the cable in and the
     * port configured (measured 2026-12-03: the log's "usb 1 supply 0"): kept in the OR, where it is 0 and changes
     * nothing, for a board on which it answers. So a wall charger or a power bank is not seen: no mark, a number
     * that is not the charge while it charges (docs/DESIGN.md § UI, The battery) */
    *usb = plat_battery() == 4 || plat_battery_charging() > 0;
#ifdef PLAT_HOST
    *usb |= grv_usb_host;
    if (grv_batt_host >= 0)
        return (int32_t)(((uint32_t)grv_batt_host * BATT_RAW_FULL + BATT_FULL_MV / 2u) / BATT_FULL_MV);
    /* the simulator's battery is "full" (a constant over fm1-base's third bar), the browser's none (0): a full cell
     * by this scale, whatever BATT_RAW_FULL becomes (the goldens' header then shows 100, its widest) */
    return plat_battery_raw() > 0 ? (int32_t)BATT_RAW_FULL : 0;
#else
    return fm1_an.batt ? (int32_t)fm1_an.batt : plat_battery_raw();   /* (the keys' readings off: fm1-base's own) */
#endif
}

/* the development readout (tools/fm1_remote.py log): the cores and the render's load */
static void log_put(char *t, uint32_t *k, const char *w, int32_t v)
{
    char n[12];
    uint32_t i;
    for (i = 0; w[i]; i++)
        t[(*k)++] = w[i];
    params_int_text(v, n);
    for (i = 0; n[i]; i++)
        t[(*k)++] = n[i];
    t[*k] = 0;
}

void app_log(void (*line)(const char *t))
{
    char t[48];
    uint32_t k = 0;
    log_put(t, &k, "groove cores ", plat_cpu2_on() ? 2 : 1);
    log_put(t, &k, " at start ", grv_cores);
    log_put(t, &k, " gave_up ", plat_cpu2_gave_up());
    log_put(t, &k, " bad ", (int32_t)plat_cpu2_bad());
    line(t);
    k = 0;
    log_put(t, &k, "groove cpu ", (int32_t)plat_cpu_pct());
    log_put(t, &k, " xruns ", (int32_t)plat_xruns());
    log_put(t, &k, " est ", core.mix.core_pm[0] / 10);
    log_put(t, &k, "/", core.mix.core_pm[1] / 10);
    line(t);
    k = 0;
    log_put(t, &k, "groove jobs ", (int32_t)(core.jobs2 & 0x7FFFFFFFu));
    log_put(t, &k, " redo ", (int32_t)(core.redo2 & 0x7FFFFFFFu));
    line(t);
    k = 0;
    log_put(t, &k, "groove c2 ", (int32_t)(core.job_ticks / (PLAT_TICKS_PER_US * 58u)));   /* % of a 5.8 ms block */
    log_put(t, &k, " stk ", (int32_t)plat_cpu2_stack());
    log_put(t, &k, " voices ", (int32_t)vpool_voices(&core.vp));
    /* the main loop's stack: the bytes of it never touched since this start (fm1.toml main_stack = 8192 stands on
     * this staying in the thousands; -1 not measured). plat_stack_left, which crash_history builds: the least-ever
     * figure across restarts (plat_stack_least_ever) is -1 without debug_stats */
    log_put(t, &k, " main ", plat_stack_left(PLAT_STK_MAIN));
    line(t);
    k = 0;
    log_put(t, &k, "groove sheds ", (int32_t)(core.vp.sheds & 0x7FFFFFFFu));
    line(t);
    k = 0;                                   /* the last load's release carry-over (0.5.0, core.c rel_migrate) */
    log_put(t, &k, "groove rel moved ", core.rel_moved);
    log_put(t, &k, " dropped ", core.rel_dropped);
    line(t);
    k = 0;                                   /* the governor's three ratios x 100 and the split's trim (0.2.9) */
    log_put(t, &k, "groove gov ", (int32_t)(core.gov.ratio[GOV_C1] * 100.0f + 0.5f));
    log_put(t, &k, " ", (int32_t)(core.gov.ratio[GOV_C2] * 100.0f + 0.5f));
    log_put(t, &k, " ", (int32_t)(core.gov.ratio[GOV_SER] * 100.0f + 0.5f));
    log_put(t, &k, " trim ", core.bias);
    line(t);
    k = 0;                                   /* the debt valve and the admission since boot (0.2.13, core/core.h):
                                              * the highest debt and the mutes; the voices each step stole (to
                                              * 99999: the line's 48 bytes) */
    log_put(t, &k, "groove valve debt ", core.vlv.debt_max);
    log_put(t, &k, " mute ", (int32_t)(core.vlv.mutes > 99999u ? 99999u : core.vlv.mutes));
    line(t);
    k = 0;
    log_put(t, &k, "groove steal admit ", (int32_t)(core.admits > 99999u ? 99999u : core.admits));
    log_put(t, &k, " fast ", (int32_t)(core.vlv.fast > 99999u ? 99999u : core.vlv.fast));
    log_put(t, &k, " deep ", (int32_t)(core.vlv.deep > 99999u ? 99999u : core.vlv.deep));
    line(t);
    {   /* the battery (0.3.8, core/batt.h): the converter's counts now, the average x 10 (BATT_RAW_FULL is this,
         * / 10, on a full FM-1 with its cable in: docs/REMOTE.md § The battery's reading) and the mV it makes; then
         * the % before the 5s and the latch, the number the header shows (-1: none), the port's state and the
         * supply's (plat_battery_charging: 0 on an FM-1 even with the cable in, grv_batt_read) */
        int usb, raw = grv_batt_read(&usb);
        k = 0;
        log_put(t, &k, "groove batt raw ", raw);
        log_put(t, &k, " avg10 ", (int32_t)((grv_batt_st.acc * 10u + 128u) / 256u));
        log_put(t, &k, " mv ", (int32_t)batt_mv(&grv_batt_st));
        line(t);
        k = 0;
        log_put(t, &k, "groove batt pct ", (int32_t)(batt_pct10(batt_mv(&grv_batt_st)) / 10u));
        log_put(t, &k, " shown ", grv_batt_st.shown == BATT_NONE ? -1 : grv_batt_st.shown);
        log_put(t, &k, " usb ", plat_battery() == 4);
        log_put(t, &k, " supply ", plat_battery_charging());
        line(t);
    }
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys;
    uint32_t cpu_at;                     /* the CPU readout's last update (4 a second) */
    int32_t cpu, cpu2, xruns, est, hot;  /* measured % (each core), underruns, the estimate (per mille), flashing */
    uint8_t reason;                   /* DEVICE: last overload, fixed FX budget or underrun */
    int32_t fixed_hot;                /* the project's fixed FX over CORE_FIXED_HIGH_PM on a core: the readout warns */
    uint8_t redraw_all;
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    if (ann_on()) {                      /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void speak(void)                  /* a screen reader that starts listening (or asks) hears the screen */
{
    char t[128], n[12];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". TRACK ");
        params_int_text(nav.track + 1, n);
        text_cat(t, n);
        text_cat(t, ". PATTERN ");
        params_int_text(core.pat_cur + 1, n);
        text_cat(t, n);
        text_cat(t, ". TEMPO ");
        params_int_text(prj.bpm, n);
        text_cat(t, n);
        text_cat(t, core.seq.tp.playing ? " BPM. PLAYING" : " BPM. STOPPED");
        text_cat(t, ". CPU ");
        params_int_text(ui.cpu, n);
        text_cat(t, n);
        text_cat(t, plat_cpu2_on() ? " 2 CORES" : " 1 CORE");
        if (grv_batt_st.shown != BATT_NONE) {   /* the battery's number, and whether it is the cell on its charger */
            text_cat(t, ". BATTERY ");
            params_int_text(grv_batt_st.shown, n);
            text_cat(t, n);
            if (grv_batt_st.usb)
                text_cat(t, " USB POWER");
        } else if (grv_batt_st.usb) {
            text_cat(t, ". USB POWER");
        }
        if (ui.xruns > 0) {
            text_cat(t, ". XRUNS ");
            params_int_text(ui.xruns, n);
            text_cat(t, n);
        }
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void slot_word(char *t, const char *w, uint32_t slot)   /* "PROJECT 03" */
{
    uint32_t i = 0;
    while (*w)
        t[i++] = *w++;
    t[i++] = ' ', t[i++] = (char)('0' + (slot + 1u) / 10u), t[i++] = (char)('0' + (slot + 1u) % 10u), t[i] = 0;
}

static void grv_settings_slot(uint32_t slot)   /* the slot that loads at boot (a write only when it changes) */
{
    if (slot == set.slot && grv_set_saved)
        return;
    set.slot = (uint8_t)slot;
    grv_set_saved = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0;
}

/* Read the request first. The render may apply a pending PLAY between these two reads. */
static int grv_transport_busy(void) { return core.seq.tp.req_play || core.seq.tp.playing; }

static int grv_stopped(const char *what)   /* a flash erase silences the audio for 8-17 ms: never while playing */
{
    if (!grv_transport_busy())
        return 1;
    app_say("STOP FIRST", what);
    return 0;
}

static void grv_xfer_cancel(void)    /* a save, load or clear from the panel: a transfer under way is dropped */
{
    if (grv_rx.on)
        grv_answer_later("restore: abandoned");
    xf_restore_cancel(&grv_rx);
    if (xf_dump_busy(&grv_dump) && grv_dump.from != XF_CURRENT)
        grv_dump.stage = 3;           /* (a slot's copy may move under it: the computer sees no end and retries) */
}

static void grv_save(uint32_t slot, const char *name)
{
    char old[PROJECT_NAME];
    uint32_t i, end = PROJECT_NAME;
    char t[16];
    if (!grv_stopped("TO SAVE"))
        return;
    grv_xfer_cancel();
    if (core_commit(&core)) {                /* the playing pattern back into the bank first */
        app_say("MEMORY FULL", "NOT SAVED");
        return;
    }
    core_store_mutes(&core);
    if (name) {
        while (end && name[end - 1u] == ' ')
            end--;
        for (i = 0; i < PROJECT_NAME; i++) {
            old[i] = prj.name[i];
            prj.name[i] = i < end ? name[i] : 0;
        }
    }
    if (jstore_save(&grv_prj_js, slot, &prj, projfile_len(&prj))) {
        if (name)
            for (i = 0; i < PROJECT_NAME; i++)
                prj.name[i] = old[i];
        app_say("SAVE", "FAILED");
        return;
    }
    grv_settings_slot(slot);
    nav.prj_guard = nav.dirty = 0;
    grv_store_refresh();
    slot_word(t, "PROJECT", slot);
    app_say("SAVED", t);
}

static void grv_project(uint32_t want, uint32_t slot)
{
    char t[16];
    int r;
    slot_word(t, "PROJECT", slot);
    if (want == NW_PRJ_SAVE) {
        grv_save(slot, nav.name);
        return;
    }
    if (!grv_stopped(want == NW_PRJ_LOAD ? "TO LOAD" : want == NW_PRJ_NEW ? "FOR NEW" : "TO CLEAR"))
        return;
    grv_xfer_cancel();
    if (want == NW_PRJ_CLEAR) {
        /* 0.2.14 (r10: "when I clear a project I am envisioning it clears all the pattern"): CLEAR on the slot in
         * use empties the saved slot and what plays: every default, every pattern empty, no starter beat (that is
         * NEW's), the old project's undo and clipboard gone with the core (core_reload). The slot stays the one in
         * use and reads empty until a SAVE. On another slot: its saved copy only, and the message says so */
        if (jstore_clear(&grv_prj_js, slot)) {
            app_say("CLEAR", "FAILED");
        } else if (slot == set.slot) {
            char w[24];
            grv_hold = 1;
            grv_empty();
            grv_hold = 0;
            nav_loaded(&nav);                /* (nothing to save: an empty project over an empty slot) */
            ed_loaded(&grv_ed);
            slot_word(w, "CLEARED", slot);   /* "CLEARED 01" / "SLOT AND PROJECT EMPTY" */
            app_say(w, "SLOT AND PROJECT EMPTY");
        } else {
            slot_word(t, "SLOT", slot);
            text_cat(t, " EMPTY");
            app_say(t, "PLAYING IS KEPT");
        }
    } else if (want == NW_PRJ_NEW) {         /* an empty project in that slot; the slot's saved copy stays until a
                                              * SAVE (CLEAR is the one that empties the saved slot, at once) */
        char w[24];
        grv_hold = 1;
        grv_empty();
        grv_hold = 0;
        nav_loaded(&nav);
        ed_loaded(&grv_ed);
        grv_settings_slot(slot);
        nav.prj_guard = nav.dirty = 1;
        slot_word(w, "NEW PROJECT", slot);   /* "NEW PROJECT 03" / "NOT SAVED YET" */
        app_say(w, "NOT SAVED YET");
    } else {
        r = grv_load(slot);
        if (r == -1)
            app_say("EMPTY", t);
        else if (r == -2)
            app_say("OLD PROJECT", "NOT LOADED");
        else {
            nav_loaded(&nav);
            nav.prj_guard = r != 0;
            ed_loaded(&grv_ed);
            grv_settings_slot(slot);
            app_say(r ? "BAD PROJECT" : "LOADED", r ? "STARTED EMPTY" : t);
        }
    }
    grv_store_refresh();
}

static void grv_preset_save(uint32_t slot)
{
    uint32_t eng = prj.trk[nav.track].engine;
    const preset_bank_t *cur = grv_bank(eng);
    if (!grv_stopped("TO SAVE"))
        return;
    if (slot >= preset_user_slots(eng) || preset_bank_of(eng) < 0)
        return;
    if (cur)
        grv_pbank = *cur;
    else
        preset_bank_init(&grv_pbank, eng);
    preset_capture_kit(&prj, nav_kit_slot(&nav), nav.name, &grv_pbank.u.kit[slot]);   /* (a SIZE 22 kit: the section's) */
    if (jstore_save(&grv_kit_js, (uint32_t)preset_bank_of(eng), &grv_pbank, sizeof grv_pbank)) {
        app_say("SAVE", "FAILED");
        return;
    }
    nav.preset_idx[nav.track] = (uint8_t)preset_index_of_user(eng, grv_bank(eng), slot);
    {
        uint32_t i;
        for (i = 0; i < PRESET_NAME && nav.name[i]; i++)
            nav.preset_name[nav.track][i] = nav.name[i];
        nav.preset_name[nav.track][i] = 0;
    }
    app_say("SAVED", nav.name);
}

static void input(void)
{
    uint32_t keys, k, ch;
    int32_t e;
    nav_leds_t l;
    if (bench_io.active) {               /* the bench owns the machine: the panel is read and let go */
        (void)plat_buttons();
        touch_poll();
        ui.keys = touch_keys();
        for (k = 0; k < NE; k++)
            (void)plat_enc((int)k);
        return;
    }
    nav_time(&nav, plat_ms());
    nav_buttons(&nav, plat_buttons());   /* buttons first: HOME and SAVE change what keys and knobs do */
    touch_poll();                        /* the keys' presses and velocities */
    keys = touch_keys();
    ch = keys ^ ui.keys;
    for (k = 0; k < NKEYS; k++)
        if (ch >> k & 1u)
            nav_key(&nav, k, (int)(keys >> k & 1u), touch_vel(k), plat_ms());
    ui.keys = keys;
    for (k = 0; k < NE; k++)
        if ((e = plat_enc((int)k)) != 0) {
                core.set_hold = 1;    /* (core.h: the sounds' hand-over waits out a knob's read and write) */
                nav_turn(&nav, k, e);
                core.set_hold = 0;
            }
    nav_frame(&nav);
    if (nav.want_save) {
        nav.want_save = 0;
        grv_save(set.slot, 0);
    }
    if (nav.want) {
        uint32_t w = nav.want;
        nav.want = NW_NONE;
        if (w == NW_PRESET_SAVE)
            grv_preset_save(nav.want_slot);
        else
            grv_project(w, nav.want_slot);
    }
    if (nav.msg_new) {
        nav.msg_new = 0;
        app_say(nav.msg[0], nav.msg[1]);
    }
    nav_leds(&nav, &l);
    if (nav.dirty || nav.mode || nav.save_wait || (core.gen_pend && core.undo_len))           /* SAVE lit: the project has changes to save (or a mode waits for it) */
        l.btn |= 1u << B_SAVE;
    if (core.gen_pend && core.undo_len ? nav.tick / (NAV_BLINK_FRAMES / 2u) & 1u
                                        : nav.save_wait && (nav.tick / NAV_BLINK_FRAMES & 1u))
        /* SAVES AT STOP: it blinks until the stop; a GEN preview: until SAVE commits it or it goes back */
        l.btn &= ~(1u << B_SAVE);
    plat_lights(l.btn, l.keys, l.dim_btn & ~l.btn, l.dim_keys & ~l.keys, 1);
    plat_lights_mid(l.mid_btn & ~l.btn, l.mid_keys & ~l.keys);   /* (the trigs' level) */
}

void app_input_only(void) { input(); }

void app_ui_init(void)
{
    touch_on(1);
    /* the dim layer's pulse set here (today's glow 1 width, 1,600 ns at the 10 kHz scan), so plat_lights leaves the
     * middle level at its 1 frame in 8: glow 1's own 1 in 12 is a multiple of the probe's 3-frame cycle and on about
     * one boot in 3 locked onto the probe frame, which blanks the top row (keys 34..40: their trigs never showed the
     * middle level). docs/DESIGN.md § Upstream notes */
    plat_dim_ns(1600u);
    screen_init();
    ui.redraw_all = 1;
}

static void copy_n(char *d, const char *s, uint32_t max)   /* up to max - 1 characters, 0-terminated */
{
    uint32_t i;
    for (i = 0; i + 1u < max && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void copy8(char *d, const char *s)
{
    uint32_t i;
    for (i = 0; i < 7u && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void copy10(char *d, const char *s)   /* (an engine's full name: ENSEMBLE is 8) */
{
    uint32_t i;
    for (i = 0; i < 9u && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* the value the knob strip shows for a parameter: the first held step's lock, else the base */
static int32_t grv_pval(uint32_t id)
{
    uint32_t i;
    for (i = 0; i < GROOVE_PAGE_STEPS; i++)
        if (nav.held >> i & 1u) {
            const pattern_t *p = core_pat(&core);
            int li = pattern_lock_find(p, nav_lane(&nav), nav.steppage * GROOVE_PAGE_STEPS + i, id);
            if (li >= 0)
                return lock_value(p->lock[li]);
            break;
        }
    return project_base(&prj, nav.track, nav.sound[nav.track], id);
}

static uint32_t grv_fx_at;                      /* when FX went down (0: up) */
/* what the page on the screen remembers from frame to frame (one page at a time: they share the bytes) */
static union {
    int8_t scope[54];                 /* LFO: a random shape's last output per 4 px */
    struct {                          /* SOUND, KIT: the picture's (grv_view_pic) */
        uint32_t stamp;               /* the newest voice seen (its age stamp) .. */
        uint16_t at, bow;             /* .. when (ms, 16 bits); the bow's place along itself, 0..65535 (KIT: the
                                       * hit's own DECAY, ms, as it was when the hit began: a locked step's) */
        uint8_t alt, up, hand, peak;  /* turned over a note; the bow's direction; the note whose level rose last;
                                       * the selected kit sound's peak since its hit (lv's units) */
        uint8_t lv[GROOVE_VOICES];    /* each voice's level now: 0 off, 1..255 over 64 dB, up at once, down 60 dB a
                                       * second (the voice's last sample out, read a frame: its envelope) */
    } pic;
} grv_page;
static uint16_t grv_page_of = 0xFFFF; /* whose they are: track * 4 + LFO; 0x8000 | track << 8 | lane + 1: a picture's */

/* the voices the screen follows: the track's notes sounding, its kit sounds sounding (sec: the section's 11, a SIZE
 * 22 kit's B from 1), the newest voice */
static const vc_voice_t *grv_voices(uint32_t t, uint32_t sec, uint32_t notes[4], uint16_t *hits)
{
    const vc_voice_t *best = 0;
    uint32_t i, l0 = project_track_lane(&prj, t, sec * GROOVE_KIT_SOUNDS);
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *vc = &core.vp.v[i];
        if (!vc->on || vc->track != t)
            continue;
        if (notes)
            notes[vc->note >> 5 & 3u] |= 1u << (vc->note & 31u);
        if (hits && vc->lane >= l0 && vc->lane < l0 + GROOVE_KIT_SOUNDS && !vc->choke)
            *hits |= (uint16_t)(1u << (vc->lane - l0));
        if (!best || vc->age > best->age)
            best = vc;
    }
    return best;
}

/* The screen's motion (0.2.16; docs/DESIGN.md § UI). Its level: 0 all of it, 1 at half its paces, 2 none (the
 * playhead moves by steps, the meters 7 a second, a page change is one push), by what the first core's audio leaves
 * the main loop (cpu: its measured share, %) and by how late the frames come (lag: ms between two, smoothed; 16 with
 * time to spare). What a level skips is dropped, never queued. */
static struct {
    uint32_t at;                      /* the last frame (ms) */
    uint8_t lag, lvl, acc;            /* acc: ms not yet counted into the peak ticks' 7 ms steps */
    uint8_t cpu;                      /* (host: the load a scenario pretends, "motion N"; the device measures) */
    uint8_t pkq[GROOVE_TRACKS];       /* the mixer's meters: each track's peak tick, quarter px (0..176) .. */
    uint8_t hold[GROOVE_TRACKS];      /* .. and how long it still holds (7 ms steps) before it falls */
} grv_anim;

static uint32_t grv_motion(uint32_t cpu, uint32_t lag)
{
    return cpu >= 92u || lag >= 48u ? 2u : cpu >= 80u || lag >= 24u ? 1u : 0u;
}

/* the MIXER's meters: the render's level of each track (mix_t.trk_lvl: up at once, down 20 dB a second) on -48 .. 0
 * dB over 44 px, and a peak tick of the screen's own that holds 0.6 s, then falls about twice as fast. dt: ms since
 * the last frame */
static void grv_view_met(screen_view_t *v, uint32_t dt)
{
    const scr_main_t *m = &v->main;
    uint32_t i, ticks;
    if (m->kind != GRV_MK_MIX) {      /* not on the screen: the ticks start over */
        for (i = 0; i < GROOVE_TRACKS; i++)
            grv_anim.pkq[i] = grv_anim.hold[i] = 0;
        return;
    }
    grv_anim.acc = (uint8_t)(grv_anim.acc + (dt > 100u ? 100u : dt));
    ticks = grv_anim.acc / 7u;
    grv_anim.acc = (uint8_t)(grv_anim.acc % 7u);
    for (i = 0; i < GROOVE_TRACKS; i++) {
        float lv = core.mix.trk_lvl[i];
        int32_t q = lv > 0.003f ? 176 + (int32_t)(22.08f * grv_log2f(lv)) : 0, pk = grv_anim.pkq[i];
        q = q < 0 ? 0 : q > 176 ? 176 : q;
        if (q >= pk) {
            pk = q;
            grv_anim.hold[i] = 86;
        } else if (grv_anim.hold[i] > ticks) {
            grv_anim.hold[i] = (uint8_t)(grv_anim.hold[i] - ticks);
        } else {
            grv_anim.hold[i] = 0;
            pk = pk - (int32_t)ticks > q ? pk - (int32_t)ticks : q;
        }
        grv_anim.pkq[i] = (uint8_t)pk;
        if (!(m->u.mix.midi >> i & 1u)) {
            v->met.bar[i] = (uint8_t)((q + 4) >> 3);
            v->met.pk[i] = (uint8_t)(((pk + 4) >> 3) | (pk > 170 ? 128 : 0));   /* (hot above -1.5 dB) */
        }
    }
}

static void grv_page_own(uint32_t who)   /* the page's memory: cleared when another page takes it */
{
    uint32_t i;
    if (grv_page_of == who)
        return;
    for (i = 0; i < sizeof grv_page; i++)
        ((uint8_t *)&grv_page)[i] = 0;
    grv_page_of = (uint16_t)who;
    grv_page.pic.bow = 19660;         /* (a picture's bow starts 0.3 along) */
}

/* What a SOUND page's picture moves with (ui/pics.c scr_pic_t), from the render's voices of track t (lane >= 0: a
 * kit's selected sound only). A voice's level is read off its own output: the last sample it put out (vc_voice_t.ol,
 * orr: the render's, read as they are), held up at once and let fall 60 dB a second, so a few frames' samples give
 * its envelope whatever the engine's own decay does. dt: ms since the last frame; dec: a kit sound's DECAY as the
 * render has it now (ms; a lock in)
 * A kit sound's hit has two dots on its picture's curves (ui/pics.c pic_kit_dot): the pitch's at the hit's age, the
 * level's at the place where the drawn curve has the level the hit has now. An FX model says its level itself
 * (kit_fall: its envelope, so a held one rests at the top until it is let go and then goes down its RELEASE, one
 * with a length in beats rests there for the length, an IMPACT through its SWELL and its PUNCH); a drum's is what
 * its own DECAY makes of its age, so a locked step's hit is where the track's curve has its level (the level heard,
 * on the line, as the envelopes' dots), a longer one slower along it, a shorter one faster */
#define PIC_REF 2.0f                  /* full level: a voice peaking at 0.25 of full scale (2^-2) or more */
static void grv_view_pic(screen_view_t *v, uint32_t t, int32_t lane, uint32_t dt, uint32_t dec)
{
    scr_pic_t *pc = &v->live.u.pic;
    uint32_t i, k, last = 0xFFFFFFFFu, eng = prj.trk[t].engine, now = plat_ms(), first = 0;
    int32_t fall = (int32_t)(dt > 200u ? 200u : dt) / 4;
    grv_page_own(0x8000u | t << 8 | (uint32_t)(lane + 1));
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *vc = &core.vp.v[i];
        int32_t was = grv_page.pic.lv[i], u = 0;
        if (vc->on && vc->track == t && !vc->choke && (lane < 0 || (int32_t)vc->lane == lane)) {
            float x = fm_maxf(fm_fabsf(vc->ol), fm_fabsf(vc->orr));
            u = x > 1e-5f ? 255 + (int32_t)(24.08f * (grv_log2f(x) + PIC_REF)) : 1;
            u = u > 255 ? 255 : u < 1 ? 1 : u;
            if (u > was + 12)         /* its level rose 3 dB in a frame: a string just plucked (the hand goes there) */
                grv_page.pic.hand = vc->note;
            if (u < was - fall)
                u = was - fall;
        }
        grv_page.pic.lv[i] = (uint8_t)u;
    }
    for (k = 0; k < PIC_VOICES; k++) {  /* the newest six, newest first */
        uint32_t best = GROOVE_VOICES;
        int32_t q;
        for (i = 0; i < GROOVE_VOICES; i++)
            if (grv_page.pic.lv[i] && core.vp.v[i].age < last && (best == GROOVE_VOICES
                                                                  || core.vp.v[i].age > core.vp.v[best].age))
                best = i;
        if (best == GROOVE_VOICES)
            break;
        last = core.vp.v[best].age;
        q = ((int32_t)grv_page.pic.lv[best] - 111) / 9;
        pc->note[k] = core.vp.v[best].note;
        pc->lvl[k] = (uint8_t)((q < 0 ? 0 : q > 15 ? 15 : q) | (core.vp.v[best].gate ? PIC_HELD : 0u));
        if (!k) {
            if (last != grv_page.pic.stamp) {   /* a new note: fingers take turns, the bow turns, a hit's clock starts */
                grv_page.pic.stamp = last;
                grv_page.pic.at = (uint16_t)now;
                grv_page.pic.alt ^= 1u;
                grv_page.pic.up ^= 1u;
                grv_page.pic.peak = 0;
                if (lane >= 0)
                    grv_page.pic.bow = (uint16_t)dec;
            }
            first = best;
            if (grv_page.pic.lv[best] > grv_page.pic.peak)
                grv_page.pic.peak = grv_page.pic.lv[best];
            if (lane >= 0) {          /* a drum: its level against this hit's own peak (2.4 dB a step) */
                q = 15 - ((int32_t)grv_page.pic.peak - (int32_t)grv_page.pic.lv[best]) / 10;
                pc->lvl[0] = (uint8_t)(q < 0 ? 0 : q);
            }
        }
    }
    pc->n = (uint8_t)k;
    pc->alt = grv_page.pic.alt;
    k = (uint16_t)(now - grv_page.pic.at);
    pc->hit = pc->n && k < 100u;
    if (lane >= 0) {                  /* the hit's places on the curves' axis (ms; pics.c pic_kit_dot's 12 bits) */
        uint32_t at = PIC_KIT_NONE;
        if (pc->n) {
            float lv = kit_fall(core.vp.v[first].st), d = (float)v->main.u.kit.dec;
            float ms = lv < 0.0f ? (float)k * d / (float)(grv_page.pic.bow ? grv_page.pic.bow : 1u)
                     : lv > 1e-6f ? grv_log2f(lv) * d * (-1.0f / 9.966f) : 4000.0f;
            at = ms < 4000.0f ? (uint32_t)ms : PIC_KIT_NONE;
        } else {
            k = PIC_KIT_NONE;
        }
        k = k > PIC_KIT_NONE ? PIC_KIT_NONE : k;
        pc->x = (uint8_t)at;
        pc->y = (uint8_t)(at >> 8 | k << 4);
        pc->rsv = (uint8_t)(k >> 4);
    } else if (eng == ENG_STRINGS) {
        if (pc->n && (pc->lvl[0] & PIC_HELD)) {  /* the bow travels while the newest note is held, faster the louder */
            int32_t b = (int32_t)grv_page.pic.bow + (grv_page.pic.up ? 1 : -1) * (int32_t)((pc->lvl[0] & 15u) * dt * 2u);
            if (b > 55705 || b < 9830)
                grv_page.pic.up ^= 1u;
            grv_page.pic.bow = (uint16_t)(b > 55705 ? 55705 : b < 9830 ? 9830 : b);
        }
        pc->x = (uint8_t)(grv_page.pic.bow >> 11 << 3);
        pc->y = grv_page.pic.hand;
    } else if (eng == ENG_PIANO) {    /* the keyboard's window (its first white key + 1; 0: none yet): after the
                                       * keys held, two keys a frame at most (the bow's bytes: no bow here) */
        if (grv_page.pic.bow > 255u)
            grv_page.pic.bow = 0;
        grv_page.pic.bow = (uint16_t)(pic_piano_win(&v->main, pc, (int32_t)grv_page.pic.bow - 1) + 1);
        pc->x = (uint8_t)(grv_page.pic.bow - 1u);
    }
}

static uint8_t grv_q8(float x) { return (uint8_t)(x <= 0.0f ? 0 : x >= 1.0f ? 255 : (int32_t)(x * 255.0f)); }

static void grv_view_project(scr_main_t *m)
{
    uint32_t i, slot = nav.prj_slot;
    m->kind = GRV_MK_PROJECT;
    m->u.prj.slot = nav.prj_slot, m->u.prj.action = nav.prj_action, m->u.prj.cur = nav.prj_cur;
    m->u.prj.ask = nav.prj_ask;
    m->u.prj.used = nav.prj_used;
    m->u.prj.pos = nav.name_pos;
    for (i = 0; i < PROJECT_NAME; i++)
        m->u.prj.draft[i] = nav.name[i];
    if (slot != grv_info_slot) {
        const uint8_t *b = jstore_data(&grv_prj_js, slot);
        int len = jstore_size(&grv_prj_js, slot);
        grv_info_slot = (uint8_t)slot;
        if (!b || len < 0 || projfile_validate(b, (uint32_t)len, &grv_info))
            grv_info.bpm = 0;
    }
    m->u.prj.saved = grv_info;
}

static void grv_view_parts(scr_main_t *m, uint32_t track, uint32_t lane)
{
    uint8_t to[GP_COUNT];
    uint32_t part, s, start = nav.steppage * GROOVE_PAGE_STEPS;
    m->u.edit.selected = (uint8_t)core_gen_parts(&core, track, lane, to);
    m->u.edit.glen = (uint8_t)grv_min(grv_max((int32_t)m->u.edit.glen - (int32_t)start, 0), GROOVE_PAGE_STEPS);
    for (part = 0; part < GP_COUNT; part++) {
        if (to[part] >= GROOVE_LANES)
            continue;
        m->u.edit.parts |= (uint8_t)(1u << part);
        for (s = 0; s < m->u.edit.glen; s++)
            if (pattern_step_c(core_pat(&core), to[part], start + s)->flags & SF_TRIG)
                m->u.edit.row[part] |= (uint16_t)(1u << s);
    }
}

static void grv_view_main(screen_view_t *v, uint32_t dt)
{
    static const uint8_t KIND[PAGE_COUNT] = {GRV_MK_SOUND, GRV_MK_ENV, GRV_MK_LFO, GRV_MK_FX, GRV_MK_GLO, GRV_MK_EDIT,
                                             GRV_MK_ARP, GRV_MK_MIX};
    static const char *const ENG[ENG_COUNT] = ENGINE_NAMES;
    scr_main_t *m = &v->main;
    scr_live_t *l = &v->live;
    uint32_t t = nav.track, i, k;
    int kit = project_is_kit(&prj, t);
    const vc_voice_t *vn;
    m->page = nav.page;
    m->bank = (uint8_t)(nav.page == PAGE_ENV ? nav_env_bank(&nav) : nav.page == PAGE_EDIT ? nav.bank[PAGE_EDIT] : nav_bank(&nav));   /* (ENV: the real bank, a MIDI
                                                                                       * track's two among them) */
    m->nbanks = (uint8_t)nav_banks(&nav);
    nav_pick(&nav, &m->u.pick);
    if (m->u.pick.n) {
        m->kind = GRV_MK_PICK;
        return;
    }
    {   /* (the union: zeroed again, the pick only filled it to look) */
        uint8_t *z = (uint8_t *)&m->u;
        for (i = 0; i < sizeof m->u; i++)
            z[i] = 0;
    }
    if (nav.mode == NM_PROJECT) {
        grv_view_project(m);
        return;
    }
    if (nav.mode == NM_NAME) {
        uint32_t eng = prj.trk[t].engine;
        const preset_bank_t *ub = grv_bank(eng);
        m->kind = GRV_MK_NAME;
        for (i = 0; i < PRESET_NAME && nav.name[i]; i++)
            m->u.name.name[i] = nav.name[i];
        m->u.name.pos = nav.name_pos, m->u.name.slot = nav.name_slot;
        m->u.name.nslots = (uint8_t)preset_user_slots(eng);
        for (i = 0; i < m->u.name.nslots && i < 32u; i++)
            if (preset_user_name(ub, eng, i))
                m->u.name.used |= 1u << i;
        return;
    }
    vn = grv_voices(t, nav_section(&nav), l->notes, &l->hits);
    if (core_count_beat(&core)) {     /* the count-in over the page (the keys still play, the knobs still turn) */
        m->kind = GRV_MK_COUNT;
        uint32_t bar;
        m->u.count.left = (uint8_t)core_count_beat(&core);
        m->u.count.beats = (uint8_t)core_count_beats(&core, &bar);   /* (the pattern's signature: its beats a bar) */
        m->u.count.bar = (uint8_t)bar;
        return;
    }
    if (!nav.fx_held)
        grv_fx_at = 0;
    else if (!grv_fx_at)
        grv_fx_at = plat_ms() | 1u;
    /* the punch-in layer: latched, or once FX is used or held a moment (a tap of FX is the FX page: no flash of the
     * overlay) */
    if (nav.fx_latched || (nav.fx_held && (nav.fx_used || plat_ms() - grv_fx_at >= 200u))) {
        uint32_t pg = nav.pin_page ? FXP_PAGE : 0u;
        m->kind = GRV_MK_PUNCH;
        nav_target_text(&nav, m->u.punch.target);
        m->u.punch.rec = nav.rec;
        m->u.punch.writing = nav.rec && core.seq.tp.playing;
        m->u.punch.page = nav.pin_page;
        m->u.punch.latched = nav.fx_latched;
        m->u.punch.sel = nav.pin_sel >= pg && nav.pin_sel < pg + FXP_PAGE ? (uint8_t)(nav.pin_sel - pg) : 0xFFu;
        m->u.punch.cur = nav.pin_sel;
        m->u.punch.edit = nav.sfx_edit;
        if (nav.sfx_edit) {           /* the lane editor: the page's steps of the lane */
            uint32_t ml = nav_sfx_len(&nav), s0 = nav.sfx_page * GROOVE_PAGE_STEPS;
            core_sfx_cover(&core, nav.pin_sel, s0, &m->u.punch.mine, &m->u.punch.other);
            m->u.punch.held = nav.sfx_held;
            m->u.punch.s0 = (uint8_t)s0;
            m->u.punch.len = (uint8_t)ml;
            uint32_t at = pattern_sfx_step(pattern_master_len(core_pat(&core)), core.seq.now_pstep);
            m->u.punch.ph = (int8_t)(core.seq.tp.playing && at >= s0 && at < s0 + 16u ? (int32_t)(at - s0) : -1);
        }
        l->hits = (uint16_t)((fxp_sounding(&core.mix.pin) | core.mix.key_on) >> pg);
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        return;
    }
    if (nav_home_shown(&nav)) {       /* the tracks sounding */
        l->hits = 0;
        for (i = 0; i < GROOVE_VOICES; i++)
            if (core.vp.v[i].on && core.vp.v[i].track < GROOVE_TRACKS)
                l->hits |= (uint16_t)(1u << core.vp.v[i].track);
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
    }
    if (nav_home_shown(&nav) && nav.home_page == NH_SOUNDS) {   /* a kit's sounds: mutes, solos, the ones sounding */
        int kt = nav_sounds_track(&nav);
        m->kind = GRV_MK_SOUNDS;
        m->u.sounds.tm = prj.perf.mute_tm;
        m->u.sounds.pat = (uint8_t)(prj.mutes == MM_PATTERN ? core.pat_cur + 1u : 0u);
        m->u.sounds.latched = nav.home_latched & 1u;
        l->hits = 0;
        if (kt < 0) {
            m->u.sounds.track = 0xFF;
            return;
        }
        m->u.sounds.track = (uint8_t)kt;
        {   /* the section shown (a SIZE 22 kit: A or B): its 11 sounds, its slot's words */
            uint32_t big = project_lanes(&prj, (uint32_t)kt) > GROOVE_KIT_SOUNDS, sec = big ? nav.home_sec : 0u;
            uint32_t l0 = project_track_lane(&prj, (uint32_t)kt, sec * GROOVE_KIT_SOUNDS);
            k = (l0 - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS;
            m->u.sounds.sec = (uint8_t)(big ? 'A' + sec : 0u);
            for (i = 0; i < GROOVE_KIT_SOUNDS; i++) {
                int32_t md = (int32_t)ks_model(project_lane_ks(&prj, l0 + i)->p);
                copy8(m->u.sounds.names[i], DRUM_NAMES[md >= 0 && md < DRUM_COUNT ? md : 0]);
            }
            m->u.sounds.xsolo = (uint8_t)(big && core_mute_view(&core, SM_KSOLO + (k ^ 1u)) != 0u);
            m->u.sounds.mute = (uint16_t)core_mute_view(&core, SM_KMUTE + k);
            m->u.sounds.solo = (uint16_t)core_mute_view(&core, SM_KSOLO + k);
            m->u.sounds.wmute = (uint16_t)core_mute_waiting(&core, SM_KMUTE + k);
            m->u.sounds.wsolo = (uint16_t)core_mute_waiting(&core, SM_KSOLO + k);
            grv_voices((uint32_t)kt, sec, 0, &l->hits);
        }
        return;
    }
    if ((m->u.hint.which = (uint8_t)nav_hint(&nav, m->u.hint.ids)) != 0u) {   /* SEL or SAVE held: its hints */
        m->kind = GRV_MK_HINT;
        l->hits = 0;
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        return;
    }
    m->u.hint.which = 0;
    if (nav_home_shown(&nav)) {       /* (HOME used or held a moment: a tap of it, the MIXER, never flashes this) */
        m->kind = GRV_MK_HOME;
        m->u.home.mute = (uint16_t)core_mute_view(&core, SM_MUTE);
        m->u.home.solo = (uint16_t)core_mute_view(&core, SM_SOLO);
        m->u.home.fill = core.seq.fill;
        m->u.home.solo_page = (uint8_t)(nav.home_page == NH_SOLO);
        m->u.home.wmute = (uint16_t)core_mute_waiting(&core, SM_MUTE);
        m->u.home.wsolo = (uint16_t)core_mute_waiting(&core, SM_SOLO);
        m->u.home.tm = prj.perf.mute_tm;
        m->u.home.pat = (uint8_t)(prj.mutes == MM_PATTERN ? core.pat_cur + 1u : 0u);
        m->u.home.bank = (uint8_t)(core_picked(&core) / 16u);
        m->u.home.ask = nav.reset_ask;
        m->u.home.latched = nav.home_latched & 1u;
        m->u.home.rsv = 0;
        return;
    }
    m->kind = KIND[m->page];
    switch (m->page) {
    case PAGE_SOUND:
        if (kit) {
            const pattern_t *p = core_pat(&core);
            uint32_t sec = nav_section(&nav), l0 = project_track_lane(&prj, t, sec * GROOVE_KIT_SOUNDS);
            param_sel_t ksel = project_sel(&prj, t, nav.sound[t]);
            uint32_t sl = l0 + nav.sound[t] % GROOVE_KIT_SOUNDS;
            int32_t md = (int32_t)ks_model(project_lane_ks(&prj, sl)->p), pt = 0, hz = 0;
            m->kind = GRV_MK_KIT;
            m->u.kit.sel = (uint8_t)(nav.sound[t] % GROOVE_KIT_SOUNDS);
            m->u.kit.sec = (uint8_t)(project_lanes(&prj, t) > GROOVE_KIT_SOUNDS ? 'A' + sec : 0u);
            copy8(m->u.kit.name, DRUM_NAMES[md >= 0 && md < DRUM_COUNT ? md : 0]);
            m->u.kit.kind = PIC_DRUM[md >= 0 && md < DRUM_COUNT ? md : 0];   /* (its instrument: ui/pics.c) */
            for (i = 0; i < GROOVE_KIT_SOUNDS; i++)   /* (the section's: a section's lanes are in a row) */
                for (k = 0; k < GROOVE_PAGE_STEPS; k++)
                    if (pattern_step_c(p, l0 + i, nav.steppage * GROOVE_PAGE_STEPS + k)->flags & SF_TRIG) {
                        m->u.kit.trigs |= (uint16_t)(1u << i);
                        break;
                    }
            m->u.kit.tune = 128;
            k = 0;                      /* (the DECAY sounding: with the lock of the step that plays, grv_view_pic) */
            for (i = 0; i < PID_DRUM_N; i++) {   /* the picture's curves: what the model's knobs of these names say */
                const param_def_t *d = params_def(&ksel, pid_drum(i));
                int32_t val = d ? grv_pval(pid_drum(i)) : 0;
                if (!d)
                    continue;
                if (grv_same(d->name, "TUNE")) {
                    m->u.kit.tune = grv_q8(params_unit(d, val));
                    hz = d->fmt == PF_HZ ? (int32_t)params_phys(d, val) : 0;
                } else if (grv_same(d->name, "DECAY") || grv_same(d->name, "RELEASE")) {
                    /* (a length in beats, the FX family's RISER and ALARM: its time at the tempo, engines/kit.h; a
                     * model the note holds has no DECAY: the curve is its RELEASE, the fall once it is let go) */
                    m->u.kit.dec = (uint16_t)fm_minf(d->fmt == PF_ENUM
                                                         ? (float)kit_len_steps(val, seq_bar(&core.seq)) * seq_spp(&core.seq)
                                                               * (1000.0f / GROOVE_SR)
                                                         : d->fmt == PF_PCT ? kit_decay_ms((uint32_t)md, params_phys(d, val))
                                                         : params_phys(d, val), 60000.0f);
                    if (d->fmt == PF_PCT)   /* (a DECAY that is not a time: CIRCUIT's third kit, engines/kit.h) */
                        k = (uint32_t)kit_decay_ms((uint32_t)md, params_physf(d, vpool_value(&core.vp, t, sl, pid_drum(i))));
                    else if (d->fmt != PF_ENUM)
                        k = (uint32_t)fm_minf(params_physf(d, vpool_value(&core.vp, t, sl, pid_drum(i))), 60000.0f);
                } else if (grv_same(d->name, "PITCH") && d->fmt == PF_ST) {
                    m->u.kit.pst = (int8_t)val;
                } else if (grv_same(d->name, "PTIME")) {
                    pt = (int32_t)params_phys(d, val);
                }
            }
            if (pt > 0 && hz > 0)       /* (a sweep: a pitch in Hz that a PTIME brings PITCH down to) */
                m->u.kit.pt = (uint16_t)pt, m->u.kit.hz = (uint16_t)hz;
            else
                m->u.kit.pst = 0;
            for (i = 0; i < 4u; i++)
                l->notes[i] = 0;
            grv_view_pic(v, t, (int32_t)sl, dt, k);
        } else {
            param_sel_t sel = project_sel(&prj, t, 0);
            copy10(m->u.snd.eng, ENG[prj.trk[t].engine % ENG_COUNT]);
            for (i = 0; i < PRESET_NAME && nav.preset_name[t][i]; i++)
                m->u.snd.preset[i] = nav.preset_name[t][i];
            m->u.snd.engine = prj.trk[t].engine;
            if (grv_pic(m)) {           /* its picture: the 16 values, the voices (no keyboard: no notes) */
                for (i = 0; i < 16u; i++)
                    m->u.snd.x.p[i] = (int16_t)(params_def(&sel, PID_ENGINE + i) ? grv_pval(PID_ENGINE + i) : 0);
                for (i = 0; i < 4u; i++)
                    l->notes[i] = 0;
                l->hits = 0;
                grv_view_pic(v, t, -1, dt, 0);
                break;
            }
            for (i = 0; i < 16u; i++) {
                const param_def_t *d = params_def(&sel, PID_ENGINE + i);
                if (d)
                    copy8(m->u.snd.x.names[i >> 2][i & 3u], d->name);
            }
            copy8(m->u.snd.x.names[NAV_SND_TUNE][0], CH_TRACK[CH_PITCH].name);   /* TUNE: every engine's */
            copy8(m->u.snd.x.names[NAV_SND_TUNE][1], CH_TRACK[CH_FINE].name);
            m->u.snd.lo = prj.trk[t].engine == ENG_BASS ? 24 : 48;
            l->hits = 0;
        }
        break;
    case PAGE_ENV: {
        param_sel_t sel = project_sel(&prj, t, nav.sound[t]);
        const param_def_t *fd = params_def(&sel, PID_FILTER + CH_CUTOFF);
        m->u.env.fc = (int16_t)(fd ? params_phys(fd, grv_pval(PID_FILTER + CH_CUTOFF)) : 18000.0f);
        m->u.env.reso = (int16_t)grv_pval(PID_FILTER + CH_RESO);
        m->u.env.type = (int16_t)grv_pval(PID_FILTER + CH_TYPE);
        m->u.env.envamt = (int16_t)grv_pval(PID_FILTER + CH_ENVAMT);
        for (i = 0; i < 6u; i++) {
            m->u.env.fe[i] = (int16_t)grv_pval(PID_FENV + i);
            m->u.env.ae[i] = (int16_t)grv_pval(PID_AENV + i);
        }
        for (i = 0; i < 4u; i++)      /* (PITCH ENV: AMOUNT ATTACK DECAY CURVE, raw) */
            m->u.env.pe[i] = (int16_t)grv_pval(PID_PENV + i);
        l->hits = 0;
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        if (m->bank >= NAV_ENV_PITCH) {   /* PITCH ENV: the newest voice's place in it (0..255 over attack + decay) */
            if (vn && vn->pe_amt != 0.0f)
                l->stage[0] = 1, l->t[0] = grv_q8(vn->pe_x * 0.5f);
        } else if (m->bank >= 2u && vn) {
            l->stage[0] = vn->fenv.stage, l->t[0] = grv_q8(vn->fenv.t), l->lvl[0] = grv_q8(vn->fenv.from);
            l->stage[1] = vn->aenv.stage, l->t[1] = grv_q8(vn->aenv.t), l->lvl[1] = grv_q8(vn->aenv.from);
        }
        break;
    }
    case PAGE_LFO: {
        uint32_t n = (m->bank >> 1) % VPOOL_LFOS, b = PID_LFO1 + n * 8u;
        const lfo_t *lf = &core.vp.lfo[t][n];
        int32_t dest = grv_pval(b + CH_DEST);
        param_sel_t sel = project_sel(&prj, t, nav.sound[t]);
        const param_def_t *dd = core_dest_ok(&prj, t, nav.sound[t], dest) ? params_def(&sel, (uint32_t)dest) : 0;
        m->u.lfo.idx = (uint8_t)n;
        m->u.lfo.shape = (uint8_t)grv_pval(b + CH_SHAPE);
        m->u.lfo.random = m->u.lfo.shape == LFO_SH || m->u.lfo.shape == LFO_SMOOTH;
        m->u.lfo.depth = (int16_t)grv_pval(b + CH_DEPTH);
        m->u.lfo.phase = (int16_t)grv_pval(b + CH_PHASE);
        copy10(m->u.lfo.dest, dd ? dd->name : "-- OFF");
        l->hits = 0;
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        l->ph = grv_q8(lf->ph);
        l->out = (int8_t)(fm_clampf(lf->out, -1.0f, 1.0f) * 127.0f);
        if (m->u.lfo.random) {                  /* the real output, bucket by bucket over the cycle */
            grv_page_own(t * 4u + n);
            grv_page.scope[l->ph * 54u / 256u] = l->out;
            for (i = 0; i < 54u; i++)
                l->u.scope[i] = grv_page.scope[i];
        }
        break;
    }
    case PAGE_FX: {
        float sps = (float)GROOVE_SR * 60.0f / ((float)(prj.bpm > 0 ? prj.bpm : 120) * 4.0f);
        m->u.fx.ins[0] = (int16_t)grv_pval(PID_INS1), m->u.fx.ins[1] = (int16_t)grv_pval(PID_INS2);
        m->u.fx.snd[0] = (int16_t)grv_pval(PID_SEND_A), m->u.fx.snd[1] = (int16_t)grv_pval(PID_SEND_B);
        m->u.fx.tap8 = (int16_t)(fxd_time(&core.mix.dly, sps) / sps * 8.0f + 0.5f);
        m->u.fx.fdbk = prj.fx.dly[DLY_FDBK], m->u.fx.dmode = prj.fx.dly[DLY_MODE];
        m->u.fx.rdecay = prj.fx.rev[REV_DECAY], m->u.fx.rpre = prj.fx.rev[REV_PRE], m->u.fx.rsize = prj.fx.rev[REV_SIZE];
        l->hits = 0;
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        break;
    }
    case PAGE_GLO: {                  /* (every bank's values: the picture drawn is the bank's, screen.c) */
        const pattern_t *gp = core_pat(&core);
        m->u.glo.sel = (uint8_t)t, m->u.glo.scope = prj.scope;
        for (i = 0; i < GROOVE_TRACKS; i++) {   /* (LO-FI: the rate and GRIT a note of each track takes now) */
            uint32_t g, r = vpool_rate(&core.seq, i, i, &g);
            int midi = nav_track_midi(&nav, i);
            m->u.glo.eng[i] = prj.trk[i].engine;
            m->u.glo.len[i] = gp->trk[i].len;
            m->u.glo.rst[i] = gp->trk[i].reset;
            m->u.glo.spd[i] = (uint8_t)spd_place(gp->trk[i].speed);
            m->u.glo.chan[i] = prj.trk[i].chan;
            m->u.glo.rate[i] = (uint8_t)(midi ? 0xFFu : r);
            m->u.glo.midi = (uint16_t)(m->u.glo.midi | (midi ? 1u << i : 0u));
            m->u.glo.grit = (uint16_t)(m->u.glo.grit | (!midi && g ? 1u << i : 0u));
        }
        m->u.glo.bend = prj.bend;
        m->u.glo.cpu = (uint8_t)(core.cpu_mode == CORE_CPU_LOWLAT);
        if (m->bank == NAV_GLO_DEVICE) {
            m->u.glo.xruns = (uint16_t)(ui.xruns > 9999 ? 9999 : ui.xruns);
            m->u.glo.steals = (uint16_t)(core.vp.steals > 9999u ? 9999u : core.vp.steals);
            m->u.glo.cores = (uint8_t)core.mix.cores;
            m->u.glo.reason = ui.reason;
        }
        m->u.glo.bpm = (int16_t)prj.bpm;
        m->u.glo.click = prj.rec.click, m->u.glo.clvl = prj.rec.click_lvl, m->u.glo.cin = prj.rec.count_in;
        m->u.glo.swing = prj.swing, m->u.glo.tswing = gp->trk[t].swing;
        m->u.glo.swt = prj.lofi.swtype, m->u.glo.tswt = prj.trk[t].swtype;
        for (i = 0; i < GROOVE_TRACKS; i++)
            m->u.glo.locks = (uint16_t)(m->u.glo.locks | (prj.trk[i].lock ? 1u << i : 0u));
        m->u.glo.quant = prj.quant, m->u.glo.qstr = prj.rec.qstr;
        for (i = 0; i < 12u; i++)
            if (prj.scale == SCALE_OFF || scale_snap(prj.scale, prj.root, (int32_t)(60u + i)) == (int32_t)(60u + i))
                m->u.glo.scale |= (uint16_t)(1u << i);
        m->u.glo.root = (uint8_t)(prj.root % 12u);
        m->u.glo.beats = (uint8_t)pattern_beats(gp);
        m->u.glo.unit = (uint8_t)(16u / pattern_beat(gp));
        m->u.glo.barsteps = (uint8_t)pattern_bar(gp);
        m->u.glo.mtm = prj.perf.mute_tm, m->u.glo.mmode = (uint8_t)(prj.mutes == MM_PATTERN);
        m->u.glo.kvel = prj.perf.key_vel, m->u.glo.klvl = prj.perf.key_lvl, m->u.glo.keys = prj.perf.keys;
        m->u.glo.clock = (uint8_t)(prj.clock == CLOCK_EXT), m->u.glo.clkout = prj.clock_out;
        m->u.glo.prg = core.prg, m->u.glo.clkofs = core.clk_ofs;
        m->u.glo.mins[0] = prj.fx.mins[0][0], m->u.glo.mins[1] = prj.fx.mins[1][0];
        m->u.glo.eq[0] = prj.fx.mst[MST_LOW], m->u.glo.eq[1] = prj.fx.mst[MST_MID];
        m->u.glo.eq[2] = prj.fx.mst[MST_HIGH];
        m->u.glo.eq[3] = (int16_t)params_phys(&FXM_PARAMS[MST_MFREQ], prj.fx.mst[MST_MFREQ]);
        m->u.glo.thresh = prj.fx.mst[MST_THRESH], m->u.glo.ratio = prj.fx.mst[MST_RATIO];
        m->u.glo.ceil = prj.fx.mst[MST_CEIL];
        m->u.glo.ch_n = prj.chain.n, m->u.glo.ch_on = prj.chain.on;
        m->u.glo.ch_pos = core.chain_pos, m->u.glo.ch_cur = (uint8_t)nav_chain_cur(&nav);
        m->u.glo.ch_add = (uint8_t)core_picked(&core);
        for (i = 0; i < PRJ_CHAIN; i++)
            m->u.glo.ch_pat[i] = prj.chain.pat[i];
        {                             /* COND (0.5.5): the chords, CHORD's, the one sounding (the render's step) */
            int32_t at = core.seq.tp.playing && gp == core.slot[core.seq.now_slot & 1u]
                             ? cnd_at(&gp->cnd, core.seq.now_pstep) : -1;
            m->u.glo.cn = gp->cnd.n, m->u.glo.ccur = (uint8_t)nav_cnd_cur(&nav);
            m->u.glo.cpos = (uint8_t)(at < 0 ? 0xFF : at);
            for (i = 0; i < CND_MAX; i++)
                m->u.glo.cc[i][0] = gp->cnd.c[i][0], m->u.glo.cc[i][1] = gp->cnd.c[i][1];
        }
        l->hits = 0;
        break;
    }
    case PAGE_MIX: {                  /* the MIXER: the row's value of every track (the selected track's: a held
                                       * step's lock, as its knob shows it), their pans, mutes and solos */
        static const uint8_t ROW[NAV_MIX_ROWS] = {PID_VOL, PID_VOL, PID_SEND_A, PID_SEND_B};   /* (PAN: the level) */
        uint32_t id = ROW[m->bank % NAV_MIX_ROWS];
        m->u.mix.row = (uint8_t)(m->bank % NAV_MIX_ROWS), m->u.mix.sel = (uint8_t)t;
        m->u.mix.mute = core.seq.shown[SM_MUTE], m->u.mix.solo = core.seq.shown[SM_SOLO];
        for (i = 0; i < GROOVE_TRACKS; i++) {
            param_sel_t s0 = project_sel(&prj, i, 0);
            const param_def_t *pd = params_def(&s0, PID_PAN);
            int32_t pan = i == t ? grv_pval(PID_PAN) : project_base(&prj, i, 0, PID_PAN);
            m->u.mix.val[i] = (uint8_t)(i == t ? grv_pval(id) : project_base(&prj, i, 0, id));
            m->u.mix.pan[i] = grv_q8(pd ? params_unit(pd, pan) : 0.5f);
            if (nav_track_midi(&nav, i))
                m->u.mix.midi |= (uint16_t)(1u << i);
        }
        l->hits = 0;
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        break;
    }
    case PAGE_EDIT: {
        uint32_t lane = nav_lane(&nav);
        const step_t *st = pattern_step_c(core_pat(&core), lane, nav.sel_step);
        m->u.edit.step = nav.sel_step;
        m->u.edit.trig = (st->flags & SF_TRIG) != 0u, m->u.edit.accent = (st->flags & SF_ACCENT) != 0u;
        m->u.edit.slide = (uint8_t)(!kit && (st->flags & SF_SLIDE) != 0u);
        m->u.edit.ratch = (uint8_t)step_ratchet(st), m->u.edit.prob = st->prob, m->u.edit.cond = st->cond;
        m->u.edit.vel = st->vel, m->u.edit.len = st->len, m->u.edit.micro = st->micro, m->u.edit.ramp = st->ramp;
        m->u.edit.note = 0xFF;
        if (nav.bank[PAGE_EDIT] >= NAV_EDIT_GEN) {   /* GEN: the lane's trigs and accents over its LEN */
            m->u.edit.glen = core_pat(&core)->trk[t].len;
            m->u.edit.hats = (uint8_t)(kit && nav.bank[PAGE_EDIT] == NAV_EDIT_GEN3);
            m->u.edit.pend = (uint8_t)(core.gen_pend && core.undo_len);
            if (nav_gen_multi(&nav)) {
                grv_view_parts(m, t, lane);
                break;
            }
            for (i = 0; i < m->u.edit.glen; i++) {
                const step_t *g = pattern_step_c(core_pat(&core), lane, i);
                if (m->u.edit.hats && (g->flags & SF_TRIG))
                    m->u.edit.gvel[i] = g->vel;
                m->u.edit.gt[i >> 5] |= (uint32_t)(g->flags & SF_TRIG) << (i & 31u);
                m->u.edit.ga[i >> 5] |= (uint32_t)((g->flags & SF_TRIG) && (g->flags & SF_ACCENT)) << (i & 31u);
            }
        }
        if (!kit) {                   /* its note: the NOTE lock's, else its lowest as entered */
            int li = pattern_lock_find(core_pat(&core), lane, nav.sel_step, PID_NOTE);
            int32_t low = li >= 0 ? lock_value(core_pat(&core)->lock[li])
                                  : pattern_low_note(core_pat(&core), lane, nav.sel_step);
            m->u.edit.note = (uint8_t)(low >= 0 ? low : 0xFF);
        }
        l->hits = 0;
        for (i = 0; i < 4u; i++)
            l->notes[i] = 0;
        break;
    }
    default: {                                  /* ARP */
        m->u.arp.kit = (uint8_t)kit;
        m->u.arp.lo = prj.trk[t].engine == ENG_BASS ? 24 : 48;
        m->u.arp.bank = (uint8_t)m->bank;
        if (!kit) {                             /* (0.5.5) FOLLOW: whom, how, the leader's chord now */
            const pattern_t *gp = core_pat(&core);
            fol_chord_t L = {0, 0, 0};
            int32_t ld = fol_leader(&prj, t);
            m->u.arp.fol = (uint8_t)prj.trk[t].p[PID_FOLLOW], m->u.arp.fit = (uint8_t)prj.trk[t].p[PID_FIT];
            if (m->u.arp.fol == FOL_COND)
                fol_cond(&prj, gp, core.seq.tp.playing ? core.seq.now_pstep : 0u, &L);
            else if (ld >= 0 && core.seq.lead_pc[ld])   /* (the render's: read as it is) */
                L.pc = core.seq.lead_pc[ld], L.root = core.seq.lead_root[ld];
            else if (ld >= 0)
                fol_last(gp, (uint32_t)ld, gp->trk[ld].len, &L);
            m->u.arp.lpc = L.pc, m->u.arp.lroot = L.root;
        }
        if (!kit) {                             /* the track's live chord and arp, as they play */
            const project_live_t *L = &prj.live[t];
            const seq_arp_t *a = &core.seq.arp[t];
            uint32_t n = a->n < SEQ_ARP_NOTES ? a->n : SEQ_ARP_NOTES, j;
            m->u.arp.larp = L->arp, m->u.arp.lmode = L->mode, m->u.arp.loct = L->oct, m->u.arp.lgate = L->gate;
            for (i = 0; i < n; i++)            /* (the render's: read as it is, a frame's glitch at most) */
                l->anote[i] = a->note[i];
            if (L->mode != ARP_ORDER)          /* by pitch, as it plays them */
                for (i = 1; i < n; i++)
                    for (j = i; j > 0 && l->anote[j - 1u] > l->anote[j]; j--) {
                        uint8_t x = l->anote[j];
                        l->anote[j] = l->anote[j - 1u], l->anote[j - 1u] = x;
                    }
            l->an = (uint8_t)(L->arp ? n : 0u);
            if (l->an) {
                uint32_t cyc = live_arp_cycle(L->mode, n * (L->oct ? L->oct : 1u));
                l->acur = (uint8_t)((a->cyc + cyc - 1u) % cyc);   /* (cyc: the next one's place) */
                l->alast = a->last;
                l->alatch = (uint8_t)(L->arp == LA_LATCH && !a->held);
            }
            for (i = 0; i < GROOVE_CHORD; i++)
                l->chord[i] = nav.live_chord[i];
        }
        l->hits = 0;
        break;
    }
    }
}

/* the step strip's marks: of its 16 steps (the track's own, `ticks` of 1/24 16th each), those a beat starts on and
 * those a bar starts on (beat, bar: in ticks; docs/DESIGN.md § UI) */
static void grv_marks(scr_steps_t *st, uint32_t beat, uint32_t bar, uint32_t ticks)
{
    uint32_t i, at = (uint32_t)st->page0 * ticks;
    st->beat = st->bar = 0;
    for (i = 0; i < GROOVE_PAGE_STEPS; i++, at += ticks) {
        if (at % beat == 0u)
            st->beat |= (uint16_t)(1u << i);
        if (at % bar == 0u)
            st->bar |= (uint16_t)(1u << i);
    }
}

static void view(screen_view_t *v, uint32_t dt)
{
    static const char *const ENG[ENG_COUNT] = ENGINE_NAMES;
    const pattern_t *p = core_pat(&core);
    uint32_t lane = nav_lane(&nav), i, ph, len, ps;
    nav_cell_t cells[4];
    {   /* zeroed whole, so unused bytes compare equal frame to frame */
        uint8_t *z = (uint8_t *)v;
        for (i = 0; i < sizeof *v; i++)
            z[i] = 0;
    }
    /* head */
    v->head.track = (int16_t)nav.track;
    {   /* the head's room: 7 characters (a longer name, ENSEMBLE, by its short one) */
        const char *e = ENG[prj.trk[nav.track].engine % ENG_COUNT];
        uint32_t len = 0;
        while (e[len])
            len++;
        copy8(v->head.engine, len > 7u ? GRV_ENG3[prj.trk[nav.track].engine % ENG_COUNT] : e);
        v->head.eng = (uint8_t)(prj.trk[nav.track].engine % ENG_COUNT);   /* (the screen's, when the room is short) */
    }
    if (prj.trk[nav.track].engine != ENG_MIDI && prj.trk[nav.track].route != ROUTE_MIDI) {
        uint32_t r = vpool_rate(&core.seq, nav.track, nav.track, 0);   /* lowered: a tag, the engine's short name */
        if (r) {
            v->head.lofi = (uint8_t)r;
            copy8(v->head.engine, GRV_ENG3[prj.trk[nav.track].engine % ENG_COUNT]);
        }
    }
    for (i = 0; i < PRESET_NAME && nav.preset_name[nav.track][i]; i++)
        v->head.preset[i] = nav.preset_name[nav.track][i];
    v->head.pattern = (int16_t)core.pat_cur;
    v->head.queued = (int16_t)(core.pat_queued != CORE_NONE ? core.pat_queued : -1);
    v->head.bpm = (int16_t)(prj.clock == CLOCK_EXT && core.seq.ext_bpm > 0.0f ? (int32_t)(core.seq.ext_bpm + 0.5f)
                                                                              : prj.bpm);
    v->head.playing = core.seq.tp.playing;
    v->head.rec = nav.rec;
    v->head.cpu = (int16_t)(ui.cpu2 > ui.cpu ? ui.cpu2 : ui.cpu);
    v->head.warn = (uint8_t)(ui.hot || ui.xruns > 0 || ui.fixed_hot);
    v->head.batt = batt_view(&grv_batt_st);
    /* the message of the moment */
    if (ui.msg_until) {
        for (i = 0; i < 24u; i++) {
            v->toast.msg[0][i] = ui.msg[0][i];
            v->toast.msg[1][i] = ui.msg[1][i];
        }
        v->toast.warn = (uint8_t)grv_warning(ui.msg[0], ui.msg[1]);
    }
    grv_view_main(v, dt);
    v->head.pc = v->knobs.pc = grv_pc(&v->main);
    grv_view_met(v, dt);
    /* steps */
    ps = core.seq.now_pstep;           /* the step sounding */
    len = p->trk[nav.track].len;
    v->steps.page0 = (int16_t)(nav.steppage * GROOVE_PAGE_STEPS);
    v->steps.len = (int16_t)len;
    v->steps.page = nav.steppage;
    v->steps.npages = (int16_t)((len + GROOVE_PAGE_STEPS - 1u) / GROOVE_PAGE_STEPS);
    ph = core.seq.tp.playing ? seq_track_step(&core.seq, nav.track) : 0xFFFFu;   /* (its LEN, RESET and SPEED: a
                                                                                   * faster track's moves inside a 16th) */
    grv_marks(&v->steps, pattern_beat(p) * PTICKS, pattern_bar(p) * PTICKS, ptrack_ticks(&p->trk[nav.track]));
    v->steps.step = (int16_t)(ph / GROOVE_PAGE_STEPS == nav.steppage ? (int32_t)(ph % GROOVE_PAGE_STEPS) : -1);
    v->steps.sel = (int16_t)(nav.sel_step / GROOVE_PAGE_STEPS == nav.steppage ? (int32_t)(nav.sel_step % GROOVE_PAGE_STEPS)
                                                                              : -1);
    for (i = 0; i < GROOVE_PAGE_STEPS; i++) {
        const step_t *st = pattern_step_c(p, lane, (uint32_t)v->steps.page0 + i);
        if (st->flags & SF_TRIG)
            v->steps.trigs |= (uint16_t)(1u << i);
        if (st->flags & SF_LOCKS)
            v->steps.locks |= (uint16_t)(1u << i);
        if (st->flags & SF_ACCENT)
            v->steps.accent |= (uint16_t)(1u << i);
        if (st->prob < 100u || st->cond != COND_NONE)
            v->steps.maybe |= (uint16_t)(1u << i);
        v->steps.ratch[i] = (uint8_t)(step_ratchet(st) | ((st->vel * 14u + 127u) / 254u) << 4);   /* (its height) */
    }
    v->steps.held = nav.held;
    if (nav.sfx_edit && nav_pin_layer(&nav)) {   /* the lane editor: the step grid is the step-FX lane's */
        static const char *const PN[FXP_COUNT] = FXP_NAMES;
        uint32_t ml = nav_sfx_len(&nav), s0 = nav.sfx_page * GROOVE_PAGE_STEPS;
        uint16_t mine, other;
        core_sfx_cover(&core, nav.pin_sel, s0, &mine, &other);
        v->steps.page0 = (int16_t)s0;
        v->steps.len = (int16_t)ml;
        v->steps.page = nav.sfx_page;
        v->steps.npages = (int16_t)((ml + GROOVE_PAGE_STEPS - 1u) / GROOVE_PAGE_STEPS);
        ph = core.seq.tp.playing ? pattern_sfx_step(pattern_master_len(p), ps) : 0xFFFFu;
        v->steps.step = (int16_t)(ph >= s0 && ph < s0 + 16u ? (int32_t)(ph - s0) : -1);
        grv_marks(&v->steps, pattern_beat(p) * PTICKS, pattern_bar(p) * PTICKS, PTICKS);   /* (the lane: 16ths) */
        v->steps.sel = -1;
        v->steps.trigs = (uint16_t)(mine | other);
        v->steps.maybe = other;       /* (another punch-in: checkered) */
        v->steps.locks = v->steps.accent = 0;
        for (i = 0; i < GROOVE_PAGE_STEPS; i++)
            v->steps.ratch[i] = 1u | 6u << 4;   /* (a punch-in's step: one height) */
        v->steps.held = nav.sfx_held;
        copy8(v->steps.lane, PN[nav.pin_sel % FXP_COUNT]);
    } else if (project_is_kit(&prj, nav.track)) {
        int32_t m = (int32_t)ks_model(project_lane_ks(&prj, lane)->p);
        copy8(v->steps.lane, DRUM_NAMES[m >= 0 && m < DRUM_COUNT ? m : 0]);
        if (project_lanes(&prj, nav.track) > GROOVE_KIT_SOUNDS)
            v->steps.sec = (uint8_t)('A' + nav_section(&nav));
    }
    /* knobs */
    nav_cells(&nav, cells);
    for (i = 0; i < 4u; i++) {
        copy_n(v->knobs.label[i], cells[i].label, sizeof v->knobs.label[i]);
        copy_n(v->knobs.value[i], cells[i].value, sizeof v->knobs.value[i]);
        v->knobs.used[i] = cells[i].used;
        v->knobs.locked[i] = cells[i].locked;
        v->knobs.unit[i] = cells[i].unit;
    }
}

/* the view of now, and what changed of it on the screen (settle: nothing waits for its pace) */
static void grv_draw(uint32_t now, uint32_t dt, int settle)
{
    static screen_view_t v;
    view(&v, dt);
    grv_scr.lvl = grv_anim.lvl;
    grv_scr.settle = (uint8_t)settle;
    screen_draw(&v, ui.redraw_all, now);
    grv_scr.settle = 0;
    ui.redraw_all = 0;
}

void app_frame(void)
{
    uint32_t now = plat_ms(), dt = now - grv_anim.at;
    grv_anim.at = now;
    if (dt < 250u && grv_scr.pushed < 1024u)   /* how late this frame is (not one late by the last one's own push) */
        grv_anim.lag = (uint8_t)((int32_t)grv_anim.lag + ((int32_t)dt - (int32_t)grv_anim.lag) / 4);
#ifndef PLAT_HOST
    grv_anim.cpu = (uint8_t)(ui.cpu > 255 ? 255 : ui.cpu < 0 ? 0 : ui.cpu);
#endif
    grv_anim.lvl = (uint8_t)grv_motion(grv_anim.cpu, grv_anim.lag);
    input();
    speak();
    if (now - ui.cpu_at >= 250u) {
        /* the governor's correction (core/govern.h): the measured load against the estimate, while playing */
        core_govern(&core, plat_cpu_pct(), (float)(now - ui.cpu_at) * 0.001f,   /* (a bench's live rows play as
                                                                                 * the machine does: fed too) */
                    core.seq.tp.playing && (!bench_io.active || bench_io.live) && ui.cpu_at);
        ui.cpu_at = now;
        ui.cpu = (int32_t)plat_cpu_pct();
#ifdef PLAT_HOST
        if (grv_cpu_host >= 0)        /* (a shot of the header at its fullest: the computer's own load is 0) */
            ui.cpu = grv_cpu_host;
#endif
        ui.cpu2 = core.mix.cores == 2u ? (int32_t)(core.job_ticks / (PLAT_TICKS_PER_US * 58u)) : -1;
        int32_t xruns = (int32_t)plat_xruns();
        /* Keep the half-second overload indication independent of the shorter
         * shed response and the quarter-second steal / mute warning. */
        int hot = core.mix.over || core.mix.over_hold || core.mix.warn;
        ui.fixed_hot = core_cpu_high(&core, CORE_NONE, 0, 0);
        if (xruns > ui.xruns)
            ui.reason = 3;
        else if (ui.fixed_hot)
            ui.reason = 2;
        else if (hot)
            ui.reason = 1;
        ui.xruns = xruns;
        ui.est = core.mix.core_pm[0] > core.mix.core_pm[1] ? core.mix.core_pm[0] : core.mix.core_pm[1];
        ui.hot = hot ? !ui.hot : 0;
        grv_prof_take();
        {   /* the battery, on the same quarter second (core/batt.h BATT_STEP_MS): a message, not a stop */
            int usb, raw = grv_batt_read(&usb);
            if (batt_sample(&grv_batt_st, raw, usb)) {
                char n[12];
                params_int_text(grv_batt_st.shown, n);
                text_cat(n, "%");
                app_say("LOW BATTERY", n);
            }
        }
    }
    if (core.cpu_mode != grv_cpu_mode() && !grv_transport_busy() && !bench_io.active) {   /* CPU MODE turned (GLO
                                                                                            * DEVICE K1): saved once
                                                                                            * stopped */
        set.cpu = core.cpu_mode == CORE_CPU_POWER ? SETTINGS_CPU_POWER : SETTINGS_CPU_LOWLAT;
        grv_set_saved = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0;
    }
    if (core.clk_ofs != set.clk_ofs && !grv_transport_busy() && !bench_io.active) {   /* CLK OFS turned (GLO MIDI
                                                                                        * K3): saved once stopped */
        set.clk_ofs = core.clk_ofs;
        grv_set_saved = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0;
    }
    if (core.prg != set.prg && !grv_transport_busy() && !bench_io.active) {   /* PRG CHG (GLO MIDI K4): likewise */
        set.prg = core.prg;
        grv_set_saved = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0;
    }
    if (bench_io.active) {               /* the bench's progress, on the screen while it runs */
        uint32_t k = 0;
        ui.msg[0][0] = 0;
        rg_cat(ui.msg[0], &k, sizeof ui.msg[0], "BENCH (SILENT)");
        k = 0;
        ui.msg[1][0] = 0;
        rg_cat_int(ui.msg[1], &k, sizeof ui.msg[1], bench_io.item);
        rg_cat(ui.msg[1], &k, sizeof ui.msg[1], " / ");
        rg_cat_int(ui.msg[1], &k, sizeof ui.msg[1], bench_io.total);
        ui.msg_until = now + 1300u;
    }
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    grv_draw(now, dt < 250u ? dt : 0u, 0);
}

void app_redraw(void) { ui.redraw_all = 1; }   /* (APP_REDRAW: the screen mirror lost a part) */

/* ------------------------------------------------------------- the remote --- */
/* r10.groove's own SysEx (core/remote.h, docs/REMOTE.md): telemetry on a lease, the bench's rows, one-off answers.
 * Everything goes out from app_loop and only into the room the SysEx ring has now (plat_sysex_room): nothing here
 * waits for the computer; a telemetry frame with no room is skipped, rows wait for room (the bench waits for them) */
#define GRV_OUTQ 4u
static rg_lease_t grv_tel;
static char grv_outq[GRV_OUTQ][RG_TEXT_MAX + 1u];
static uint8_t grv_out_r, grv_out_w, grv_end_due;   /* end_due: an end frame follows the queue (an answer done) */
static uint32_t grv_lines;            /* the lines of the answer under way (its end frame's count) */

static int grv_room(uint32_t n)        /* a frame of n bytes goes into the ring without a wait (3 a USB-MIDI packet) */
{
    return plat_sysex_room() >= (n + 2u) / 3u * 3u;
}

static void grv_out(const char *t)
{
    uint32_t k = 0;
    if ((uint8_t)(grv_out_w - grv_out_r) >= GRV_OUTQ)
        return;
    grv_outq[grv_out_w % GRV_OUTQ][0] = 0;
    rg_cat(grv_outq[grv_out_w % GRV_OUTQ], &k, RG_TEXT_MAX + 1u, t);
    grv_out_w++;
}

static void grv_answer(const char *t)  /* a one-line answer, then its end */
{
    grv_lines = 0;
    grv_out(t);
    grv_end_due = 1;
}

static void grv_answer_later(const char *t) { grv_answer(t); }

/* DUMP (core/xfer.h): the project in RAM as a save would write it (no flash: also while playing), or a slot's saved
 * copy read from the flash a piece at a time (it may lie in two extents) */
static void grv_dump_start(uint32_t src)
{
    char t[RG_TEXT_MAX + 1u];
    uint32_t k = 0;
    if (bench_io.active || xf_dump_busy(&grv_dump) || grv_rx.on || (src == XF_CURRENT
        && ((core.gen_pend && core.undo_len) || nav.br == NB_MODEL))) {
        grv_answer("dump: busy");
        return;
    }
    if (src == XF_CURRENT) {
        if (core_commit(&core)) {     /* the playing pattern back into the bank first, as a save does */
            grv_answer("dump: memory full");
            return;
        }
        core_store_mutes(&core);
        xf_dump_start(&grv_dump, (const uint8_t *)&prj, projfile_len(&prj), XF_CURRENT);
        return;
    }
    t[0] = 0;
    if (src >= FMAP_PRJ_SLOTS)
        rg_cat(t, &k, sizeof t, "dump: no slot ");
    else if (jstore_size(&grv_prj_js, src) < 0)
        rg_cat(t, &k, sizeof t, "dump: empty slot ");
    else if (!jstore_check(&grv_prj_js, src) || xf_dump_slot(&grv_dump, &grv_prj_js, src))
        rg_cat(t, &k, sizeof t, "dump: unreadable slot ");
    else
        return;
    rg_cat_int(t, &k, sizeof t, (int32_t)src + 1);
    grv_answer(t);
}

/* A vanished client cannot send ABORT. Release the unfinished transaction so the next
 * DUMP can read the old slot. Each piece gets three times the clients' longest reply timeout. */
static uint32_t grv_rx_session, grv_rx_at;
static void grv_rx_expire(uint32_t sess)
{
    if (grv_rx.on && (sess != grv_rx_session || plat_ms() - grv_rx_at >= 30000u))
        xf_restore_cancel(&grv_rx);
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    uint32_t arg, k = 0;
    int cmd = rg_parse(p, n, &arg), r;
    char t[RG_TEXT_MAX + 1u];
    if (cmd < 0)
        return 0;
    uint32_t sess = plat_usb_session();
    grv_rx_expire(sess);              /* a new connection can send before the next app_loop */
    if (cmd == RG_TELEMETRY) {
        rg_lease(&grv_tel, arg, plat_ms(), sess);
    } else if (cmd == RG_EDIT) {      /* the editor (0.5.0, core/edit.h): its answers go out from app_loop */
        ed_sysex(&grv_ed, p, n);
    } else if (cmd == RG_DUMP) {
        grv_dump_start(arg);
    } else if (cmd == RG_RESTORE) {
        if (bench_io.active || xf_dump_busy(&grv_dump)) {
            xf_restore_cancel(&grv_rx);
            grv_answer("restore: busy");
        } else {
            uint32_t slot = grv_rx.tx.slot;
            int done = xf_restore(&grv_rx, &grv_prj_js, p, n, grv_transport_busy(), t);
            grv_rx_session = sess;
            grv_rx_at = plat_ms();
            grv_answer(t);
            if (done) {               /* the slot's new copy is current: the picker shows it; LOAD plays it */
                char w[16];
                nav.prj_ask = 0;
                if (slot == set.slot)
                    nav.prj_guard = nav.dirty = 1;    /* (what plays is not what that slot holds now) */
                grv_store_refresh();
                slot_word(w, "PROJECT", slot);
                app_say("RESTORED", w);
            }
        }
    } else if (cmd == RG_DEFAULTS) {  /* the player's defaults (0.4.1, seq/udefs.h; docs/REMOTE.md § Defaults) */
        uint8_t rec[UDEFS_BYTES];
        t[0] = 0;
        if (arg == XD_READ) {         /* what a new project starts from now: theirs, else the stock ones */
            uint8_t f[XD_FRAME_MAX];
            const uint8_t *u = core_udefs();
            if (!u)
                udefs_stock(rec);
            r = (int)xf_defs_frame(f, u != 0, u ? u : rec, UDEFS_BYTES);
            if (grv_room((uint32_t)r))
                (void)plat_sysex_send(f, (uint32_t)r);
            else
                grv_answer("defaults: busy");
            return 1;
        }
        if (arg != XD_WRITE && arg != XD_CLEAR) {
            rg_cat(t, &k, sizeof t, "defaults: bad frame");
        } else if (grv_transport_busy()) {   /* (the settings' flash write) */
            rg_cat(t, &k, sizeof t, "defaults: stop first");
        } else if (bench_io.active || xf_dump_busy(&grv_dump) || grv_rx.on) {
            rg_cat(t, &k, sizeof t, "defaults: busy");
        } else if (arg == XD_WRITE && (r = xf_defs_take(p, n, rec, UDEFS_BYTES)) != 0) {
            rg_cat(t, &k, sizeof t, r == -2 ? "defaults: bad crc" : "defaults: bad frame");
        } else if (arg == XD_WRITE && (r = udefs_fix(rec)) < 0) {
            rg_cat(t, &k, sizeof t, "defaults: unknown version ");
            rg_cat_int(t, &k, sizeof t, rec[UD_VER]);
        } else if (core_udefs_put(&core, arg == XD_WRITE ? rec : 0)) {
            rg_cat(t, &k, sizeof t, "defaults: busy");
        } else {
            uint32_t i;
            for (i = 0; i < UDEFS_BYTES; i++)
                set.ud[i] = arg == XD_WRITE ? rec[i] : 0u;
            grv_set_saved = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0;
            if (!grv_set_saved) {
                rg_cat(t, &k, sizeof t, "defaults: flash failed");
            } else if (arg == XD_CLEAR) {
                rg_cat(t, &k, sizeof t, "defaults: cleared");
            } else {
                rg_cat(t, &k, sizeof t, "defaults: saved");
                if (r) {              /* (fields out of range were held to their ends) */
                    rg_cat(t, &k, sizeof t, " clamped ");
                    rg_cat_int(t, &k, sizeof t, r);
                }
            }
            app_say("DEFAULTS", arg == XD_CLEAR ? "FACTORY" : "SAVED");
        }
        grv_answer(t);
    } else if (cmd == RG_LOAD) {      /* a saved slot into the machine (0.2.9: the bench's --load), as the panel's
                                       * LOAD: stopped only, the slot becomes the one SAVE writes and boot loads */
        t[0] = 0;
        if (grv_transport_busy()) {
            rg_cat(t, &k, sizeof t, "load: stop first");
        } else if (bench_io.active || xf_dump_busy(&grv_dump) || grv_rx.on) {
            rg_cat(t, &k, sizeof t, "load: busy");
        } else if (arg >= FMAP_PRJ_SLOTS) {
            rg_cat(t, &k, sizeof t, "load: no slot ");
            rg_cat_int(t, &k, sizeof t, (int32_t)arg + 1);
        } else if ((r = grv_load(arg)) == -1 || r == -2) {
            rg_cat(t, &k, sizeof t, r == -1 ? "load: empty slot " : "load: other version in slot ");
            rg_cat_int(t, &k, sizeof t, (int32_t)arg + 1);
        } else {
            char w[16];
            nav_loaded(&nav);
            nav.prj_guard = r != 0;
            ed_loaded(&grv_ed);
            grv_settings_slot(arg);
            slot_word(w, "PROJECT", arg);
            app_say(r ? "BAD PROJECT" : "LOADED", r ? "STARTED EMPTY" : w);
            rg_cat(t, &k, sizeof t, r ? "load: bad project in slot " : "load: done slot ");
            rg_cat_int(t, &k, sizeof t, (int32_t)arg + 1);
            grv_store_refresh();
        }
        grv_answer(t);
    } else if (cmd == RG_BENCH) {
        /* (the project's head into the preset save's copy: idle). arg bit 0: the second core too (opt-in); then the
         * kinds to run (0.2.9: rg_bench_only; none: all) */
        uint32_t pat = rg_bench_pattern(p, n);
        r = bench_dev_supports(rg_bench_only(p, n)) ? BENCH_OK : BENCH_ABSENT;   /* (0.4.3: a release build has none, and touches nothing) */
        if (r == BENCH_OK && pat && pat <= GROOVE_PATTERNS && pat - 1u != core.pat_cur && !bench_io.active && !bench_io.done) {
            /* (0.2.10) the pattern its song and live rows play: picked first, as the panel's pick while stopped
             * (the one playing packed back into the bank; it stays picked after the bench) */
            if (grv_transport_busy())
                r = BENCH_PLAYING;
            else if (core_pick_pattern(&core, pat - 1u) < 0)
                r = BENCH_NOROOM;
        }
        if (r == BENCH_OK)
            r = bench_dev_start(&core, grv_spare.snap, sizeof grv_spare, arg & BENCH_CORE2, rg_bench_only(p, n));
        if (r == BENCH_ABSENT) {
            grv_answer(bench_dev_built() ? "bench: not in this build (choose --dev, --dev-live or --dev-lab)"
                                         : "bench: not in this build (a release build)");
        } else if (r == BENCH_PLAYING) {
            grv_answer("bench: stop first");
        } else if (r == BENCH_BUSY) {
            grv_answer("bench: busy");
        } else if (r != BENCH_OK) {
            grv_answer("bench: no room");
        } else {
            t[0] = 0;
            rg_cat(t, &k, sizeof t, "bench start items ");
            rg_cat_int(t, &k, sizeof t, bench_io.total);
            rg_cat(t, &k, sizeof t, " blocks ");
            rg_cat_int(t, &k, sizeof t, BENCH_SAMPLES);
            rg_cat(t, &k, sizeof t, bench_io.c2ok ? " c2 on" : " c2 off");
#ifdef APP_VERSION
            rg_cat(t, &k, sizeof t, " fw " APP_VERSION);
#endif
            if (bench_io.only)        /* (a part of the bench: the computer knows its mask was read) */
                rg_cat(t, &k, sizeof t, " only");
            if (pat) {                /* (.. and its pattern) */
                rg_cat(t, &k, sizeof t, " pat ");
                rg_cat_int(t, &k, sizeof t, (int32_t)core.pat_cur + 1);
            }
            grv_lines = 0;
            grv_out(t);
            app_say("BENCH (SILENT)", "STARTED");
        }
    }
    return 1;                         /* (ours, known or not) */
}

typedef char grv_tel_tracks[RG_TEL_TRACKS == GROOVE_TRACKS ? 1 : -1];   /* (one byte a track in the telemetry) */

static void grv_tel_send(uint32_t sess)
{
    uint8_t f[RG_TEL_FRAME];
    rg_tel_t t;
    uint32_t i, n;
    t.cpu[0] = plat_cpu_pct();
    t.cpu[1] = core.mix.cores == 2u ? core.job_ticks / (PLAT_TICKS_PER_US * 58u) : 0u;
    t.est[0] = core.mix.core_pm[0] / 10u;
    t.est[1] = core.mix.core_pm[1] / 10u;
    t.xruns = plat_xruns();
    t.sheds = core.vp.sheds;
    t.cores = plat_cpu2_on() ? 2u : 1u;
    for (i = 0; i < GROOVE_TRACKS; i++) {
        t.voices[i] = 0;
        t.engine[i] = prj.trk[i].engine;
        t.peak[i] = core.mix.trk_peak[i];
    }
    for (i = 0; i < GROOVE_VOICES; i++)
        if (core.vp.v[i].on && core.vp.v[i].track < GROOVE_TRACKS)
            t.voices[core.vp.v[i].track]++;
    t.out = core.mix.out_peak;
    t.send[0] = core.mix.send_in[0];
    t.send[1] = core.mix.send_in[1];
    mix_meter_reset(&core.mix);       /* (the peaks since the last frame; nothing else reads them on the device) */
    t.ratio[0] = core.gov.ratio[0];
    t.ratio[1] = core.gov.ratio[1];
    t.flags = (core.seq.tp.playing ? RG_F_PLAYING : 0u) | (bench_io.active ? RG_F_BENCH : 0u)
              | (core.cpu_mode == CORE_CPU_LOWLAT ? RG_F_LOWLAT : 0u) | (bench_dev_built() ? RG_F_DEV : 0u);
#if FM1B_MIRROR
    t.flags |= RG_F_MIRROR;
#endif
    t.pwin = grv_prof.win;
    t.pblocks = grv_prof.w.n;
    t.pxruns = grv_prof.xr;
    for (i = 0; i < RG_TEL_STAGES; i++) {
        t.pavg[i] = (uint16_t)grv_prof_pm(i, 0);
        t.pmax[i] = (uint16_t)grv_prof_pm(i, 1);
    }
    for (i = 0; i < RG_TEL_TRACKS; i++) {
        t.tavg[i] = (uint16_t)grv_prof_trk(i, 0);
        t.tmax[i] = (uint16_t)grv_prof_trk(i, 1);
        t.tv10[i] = (uint16_t)(grv_prof.w.n ? (grv_prof.w.vsum[i] * 10u + grv_prof.w.n / 2u) / grv_prof.w.n : 0u);
        t.tvmax[i] = grv_prof.w.vmax[i];
    }
    t.bench_done = bench_io.active ? bench_io.item : 0u;
    t.bench_total = bench_io.active ? bench_io.total : 0u;
    ed_tel(&grv_ed, t.ed);            /* (version 5: what the FM-1 shows and plays, for an editor to follow) */
    n = rg_tel_frame(f, &t);
    if (sess && plat_sysex_send(f, n) == 0)
        grv_tel.sent++;
}

void app_loop(void)
{
    uint32_t sess = plat_usb_session(), k, n;
    uint8_t f[RG_FRAME_MAX];
    grv_rx_expire(sess);
    while (grv_out_r != grv_out_w) {  /* the one-off lines first (an answer's head) */
        n = rg_text_frame(f, grv_outq[grv_out_r % GRV_OUTQ]);
        if (sess && !grv_room(n))
            break;
        if (sess)
            (void)plat_sysex_send(f, n);
        grv_out_r++;
        grv_lines++;
    }
    if (grv_out_r == grv_out_w && (bench_io.active || bench_io.done)) {   /* the bench's rows, as room allows */
        bench_res_t r;
        char t[RG_TEXT_MAX + 1u];
        for (k = 0; k < 4u; k++) {
            if (sess && !grv_room(RG_FRAME_MAX))
                break;
            if (!bench_dev_pop(&r))
                break;
            bench_row(&r, t, sizeof t);
            n = rg_text_frame(f, t);
            if (sess)
                (void)plat_sysex_send(f, n);
            grv_lines++;
        }
        if (bench_io.done && bench_io.rr == bench_io.rw) {
            bench_io.done = 0;
            grv_out("bench done");
            grv_end_due = 1;
            app_say("BENCH DONE", "");
        }
    }
    if (grv_out_r == grv_out_w && xf_dump_busy(&grv_dump)) {   /* a dump's frames, as room allows */
        uint8_t d[XF_FRAME_MAX];
        if (!sess)
            grv_dump.stage = 3;       /* (nobody to send it to) */
        for (k = 0; k < 4u && sess && grv_room(XF_FRAME_MAX); k++) {
            n = xf_dump_next(&grv_dump, d);
            if (!n)
                break;
            (void)plat_sysex_send(d, n);
        }
    }
    if (grv_end_due && grv_out_r == grv_out_w) {
        n = rg_end_frame(f, grv_lines);
        if (!sess || grv_room(n)) {
            if (sess)
                (void)plat_sysex_send(f, n);
            grv_end_due = 0;
        }
    }
    if (rg_due(&grv_tel, plat_ms(), sess) && grv_room(RG_TEL_FRAME))
        grv_tel_send(sess);          /* (no room now: this one skipped, the next on time) */
    if (grv_out_r == grv_out_w && !grv_end_due)
        ed_loop(&grv_ed);            /* the editor's answers and the changes it has not seen, in the room left */
}

#ifdef PLAT_HOST
#include <stdlib.h>
/* the app's script commands (tests/host): "stress" makes the starter as busy as it gets (every track playing, chords
 * on the synths, ratchets on the kit, every insert slot and the master's filled, both sends from every track);
 * "cores N" runs on N cores from here on (1: as after the second core is given up) */
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
    static const uint8_t INS[GROOVE_TRACKS][2] = {{FX_COMP, FX_CRUSH},  {FX_SAT, FX_EQ3},     {FX_CHORUS, FX_TAPE},
                                                  {FX_TAPE, FX_DJFILTER}, {FX_VINYL, FX_CLIP}, {FX_DJFILTER, FX_CHORUS},
                                                  {FX_EQ3, FX_COMP},    {FX_DUCK, FX_SAT},   {FX_PHASER, FX_COMP},
                                                  {FX_CHORUS, FX_EQ3},  {FX_TAPE, FX_SAT},   {FX_DUCK, FX_CLIP}};
    uint32_t t, k, st, f;
    (void)b, (void)c, (void)d;
    if (!strcmp(cmd, "cores")) {
        plat_cpu2_set(atoi(a) > 1);
        return 1;
    }
    if (!strcmp(cmd, "shot")) {       /* a shot is of a settled screen: a page change's strips all there, what moves
                                       * drawn where it is now (then the host saves it: not handled here) */
        grv_draw(plat_ms(), 0, 1);
        return 0;
    }
    if (!strcmp(cmd, "redraw")) {     /* the next draw pushes every region whole (as APP_REDRAW): a shot before it
                                       * and one after must be the same picture, or a partial push missed pixels
                                       * (tests/host/ui_motion.txt's pairs, tools/golden.py) */
        ui.redraw_all = 1;
        return 1;
    }
    if (!strcmp(cmd, "motion")) {     /* motion N: the first core's audio load the screen's motion sees, % (the host's
                                       * own is nothing: 0, all the motion) */
        grv_anim.cpu = (uint8_t)atoi(a);
        return 1;
    }
    if (!strcmp(cmd, "battery")) {    /* battery MV: the cell as the converter reads it from here on, in mV (0: not
                                       * read; in volts, so a scenario holds when BATT_RAW_FULL is measured) */
        grv_batt_host = atoi(a);
        return 1;
    }
    if (!strcmp(cmd, "headcpu")) {    /* headcpu N: the header's CPU figure reads N % from here on (-1: measured) */
        grv_cpu_host = atoi(a);
        return 1;
    }
    if (!strcmp(cmd, "supply")) {     /* supply 1 / supply 0: USB power in, out (the platform's "usb" is the cable's data) */
        grv_usb_host = (uint8_t)(atoi(a) != 0);
        return 1;
    }
    if (!strcmp(cmd, "demo")) {       /* the starter beat (core_demo) as the working project: what every start gave
                                       * until 0.2.14 (projects start empty now); a scenario's own content */
        grv_hold = 1;
        project_defaults(&prj);
        core_reload(&core);
        core_demo(&core);
        grv_hold = 0;
        nav_loaded(&nav);
        ed_loaded(&grv_ed);
        return 1;
    }
    if (strcmp(cmd, "stress"))
        return 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        if (core.seq.want[SM_MUTE] >> t & 1u)
            core_toggle_mute(&core, t);
        for (k = 0; k < 2u; k++)
            core_set_insert(&core, t, k, INS[t][k]);
        project_set_base(&prj, t, 0, PID_SEND_A, 50);
        project_set_base(&prj, t, 0, PID_SEND_B, 60);
    }
    core_set_insert(&core, GROOVE_TRACKS, 0, FX_SAT);
    core_set_insert(&core, GROOVE_TRACKS, 1, FX_TAPE);
    f = core_lock(&core);
    {
        pattern_t *p = core_pat(&core);
        uint32_t hat = project_lane0(&prj, 0) + 3u;
        for (st = 0; st < 16u; st++) {
            step_t *h = pattern_step(p, hat, st);   /* closed hats on every step, ratchets x4 on the odd ones */
            h->flags = (uint8_t)(SF_TRIG | ((st & 1u) ? 3u << SF_RAT_SH : 0u));
            h->vel = 90;
            for (t = 3; t < GROOVE_TRACKS; t++) {   /* the synths, pad, stabs and tracks 9-12: 4-note chords on every
                                                     * step (the MIDI tracks' go out as MIDI) */
                if (t == 7u)
                    continue;
                step_t *m = pattern_step(p, t, st);
                uint8_t *nt = pattern_notes(p, t, st);
                m->flags |= SF_TRIG;
                m->vel = 100;
                m->len = STEP_LEN_UNIT;
                for (k = 0; k < 4u; k++)   /* (four of a step's six places: the load this scenario always was) */
                    nt[k] = (uint8_t)(55u + 3u * st % 12u + 4u * k);
            }
        }
    }
    core_unlock(&core, f);
    return 1;
}

/* "expect" keys (tools/test.sh scenarios). N: a step of the lane on the keys, 1-based */
int app_expect(const char *what, int *got)
{
    const pattern_t *p = core_pat(&core);
    uint32_t lane = nav_lane(&nav);
    if (!strcmp(what, "playing"))
        *got = core.seq.tp.playing;
    else if (!strcmp(what, "step"))          /* the selected track's sounding step, -1 stopped */
        *got = core.seq.tp.playing ? (int)seq_track_step(&core.seq, nav.track) : -1;
    else if (!strcmp(what, "bpm"))
        *got = prj.bpm;
    else if (!strcmp(what, "clicks") || !strcmp(what, "int_notes"))   /* notes the test voices played */
        *got = (int)core.int_notes;
    else if (!strcmp(what, "lfoon"))          /* the selected track's LFOs moving a destination now: a bit each */
        *got = (int)(core.vp.mod[nav.track][0].on | core.vp.mod[nav.track][1].on << 1 | core.vp.mod[nav.track][2].on << 2);
    else if (!strcmp(what, "midi_bends"))     /* pitch bends a MIDI track sent (its PITCH / FINE / LFO) */
        *got = (int)core.midi_bends;
    else if (!strcmp(what, "voices"))         /* voices sounding (voice/pool.h) */
        *got = (int)vpool_voices(&core.vp);
    else if (!strcmp(what, "cpu_est"))        /* the voices' estimated load, per mille of one core */
        *got = (int)vpool_cpu_pm(&core.vp);
    else if (!strcmp(what, "steals"))
        *got = (int)core.vp.steals;
    else if (!strcmp(what, "midi_notes"))
        *got = (int)core.midi_notes;
    else if (!strcmp(what, "midi_ccs"))
        *got = (int)core.midi_ccs;
    else if (!strcmp(what, "steps_fired"))
        *got = (int)core.seq.tp.steps_fired;
    else if (!strcmp(what, "dirty"))           /* the project has unsaved changes */
        *got = nav.dirty;
    else if (!strncmp(what, "name", 4) && what[4] >= '1' && what[4] <= '8')
        *got = prj.name[what[4] - '1'];
    else if (!strcmp(what, "heard"))
        *got = core.mix.ins[nav.track][0].type;
    else if (!strcmp(what, "masterheard"))
        *got = core.mix.mst.ins[0].type;
    else if (!strcmp(what, "guard"))
        *got = nav.prj_guard;
    else if (!strcmp(what, "replace"))
        *got = nav.prj_ask && nav.prj_action == PA_SAVE;
    else if (!strcmp(what, "prj_slot"))        /* the project slot in use (0-based) */
        *got = set.slot;
    else if (!strcmp(what, "prj_used"))        /* a bit per project slot that holds a save */
        *got = (int)jstore_used(&grv_prj_js);
    else if (!strcmp(what, "bank"))            /* the bank's used bytes (the playing pattern as last committed) */
        *got = (int)project_bank_used(&prj);
    else if (!strcmp(what, "pre_used"))        /* 1: the kit store holds a user kit bank */
        *got = (int)jstore_used(&grv_kit_js);
    else if (!strcmp(what, "count"))           /* a count-in's beats left (0: none) */
        *got = (int32_t)core_count_beat(&core);
    else if (!strcmp(what, "clickhits"))       /* metronome clicks begun since boot */
        *got = (int32_t)core.mix.click.hits;
    else if (!strcmp(what, "mode"))            /* nav's NM_* */
        *got = nav.mode;
    else if (!strcmp(what, "preset"))          /* the track's place in its preset list, -1 none */
        *got = nav.preset_idx[nav.track] == 0xFF ? -1 : nav.preset_idx[nav.track];
    else if (!strncmp(what, "base", 4) && what[4])   /* baseN: parameter id N's base value (track, sound) */
        *got = project_base(&prj, nav.track, nav.sound[nav.track], (uint32_t)atoi(what + 4));
    else if (!strcmp(what, "track"))
        *got = nav.track;
    else if (!strcmp(what, "sound"))
        *got = nav.sound[nav.track];
    else if (!strcmp(what, "pattern"))
        *got = core.pat_cur;
    else if (!strcmp(what, "queued"))
        *got = core.pat_queued == CORE_NONE ? -1 : core.pat_queued;
    else if (!strcmp(what, "page"))
        *got = nav.page;
    else if (!strcmp(what, "steppage"))
        *got = nav.steppage;
    else if (!strcmp(what, "stepmode"))
        *got = nav.stepmode;
    else if (!strcmp(what, "rec"))
        *got = nav.rec;
    else if (!strcmp(what, "mute"))  /* the mutes and solos sounding (a waiting change: not yet) */
        *got = core.seq.shown[SM_MUTE];
    else if (!strcmp(what, "solo"))
        *got = core.seq.shown[SM_SOLO];
    else if (!strcmp(what, "kmute") || !strcmp(what, "ksolo")) {   /* the SOUNDS page's kit's (-1: no kit) */
        int kt = nav_sounds_track(&nav);
        uint32_t w = kt < 0 ? 0u : (project_track_lane(&prj, (uint32_t)kt, nav.home_sec * GROOVE_KIT_SOUNDS)
                                    - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS;   /* (the section's slot) */
        *got = kt < 0 ? -1 : core.seq.shown[(what[1] == 'm' ? SM_KMUTE : SM_KSOLO) + w];
    } else if (!strcmp(what, "mwait")) {   /* the mutes and solos waiting for their boundary (all six words) */
        uint32_t w, nw = 0;
        for (w = 0; w < SM_N; w++)
            nw += core_mute_waiting(&core, w) ? 1u : 0u;
        *got = (int32_t)nw;
    } else if (!strcmp(what, "mutes"))        /* MUTES: 0 PROJECT, 1 PATTERN */
        *got = prj.mutes;
    else if (!strcmp(what, "pmute"))           /* the playing pattern's own track mutes, as stored with it */
        *got = p->mute;
    else if (!strcmp(what, "pkmute")) {        /* .. and its own mutes of the SOUNDS page's kit's sounds (-1: no kit) */
        int kt = nav_sounds_track(&nav);
        *got = kt < 0 ? -1 : p->kmute[((project_track_lane(&prj, (uint32_t)kt, nav.home_sec * GROOVE_KIT_SOUNDS)
                                        - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS) % GROOVE_KIT_SLOTS];
    } else if (!strcmp(what, "homepage"))
        *got = nav.home_page;
    else if (!strcmp(what, "len"))
        *got = p->trk[nav.track].len;
    else if (!strncmp(what, "len", 3) && what[3] >= '1' && what[3] <= '9')   /* lenN: track N's LEN */
        *got = p->trk[GROOVE_TRK((uint32_t)atoi(what + 3) - 1u)].len;
    else if (!strncmp(what, "rst", 3) && what[3] >= '1' && what[3] <= '9')   /* rstN: track N's RESET (0 OFF) */
        *got = p->trk[GROOVE_TRK((uint32_t)atoi(what + 3) - 1u)].reset;
    else if (!strncmp(what, "tstep", 5) && what[5])   /* tstepN: track N's step sounding (LEN, RESET), -1 stopped */
        *got = core.seq.tp.playing ? (int)seq_track_step(&core.seq, (uint32_t)atoi(what + 5) - 1u) : -1;
    else if (!strcmp(what, "scope"))           /* GLO's SCOPE: 0 TRACK, 1 ALL */
        *got = prj.scope;
    else if (!strncmp(what, "spd", 3) && what[3] >= '1' && what[3] <= '9')   /* spdN: track N's SPEED in eighths of
                                                * 1x (1/8x 1, 1/4x 2, 1/2x 4, 3/4x 6, 1x 8, 3/2x 12, 2x 16) */
        *got = (int)(192u / ptrack_ticks(&p->trk[GROOVE_TRK((uint32_t)atoi(what + 3) - 1u)]));
    else if (!strcmp(what, "beats"))           /* the pattern's time signature: BEATS; unit: 4, 8, 16; bar: its
                                                * steps; plen: the pattern's end, in 16ths (the longest track in time) */
        *got = (int)pattern_beats(p);
    else if (!strcmp(what, "unit"))
        *got = (int)(16u / pattern_beat(p));
    else if (!strcmp(what, "bar"))
        *got = (int)pattern_bar(p);
    else if (!strcmp(what, "plen"))
        *got = (int)pattern_master_len(p);
    else if (!strcmp(what, "edon"))            /* the editor's lease holds (core/edit.h) */
        *got = ed_on(&grv_ed);
    else if (!strcmp(what, "edgen"))           /* .. its generation */
        *got = (int)ed_epoch(&grv_ed);
    else if (!strcmp(what, "edforce")) {       /* .. chunks still to send whatever their hash (a pull's) */
        uint32_t i;
        *got = 0;
        for (i = 0; i < ED_NCHUNK; i++)
            *got += (int)(grv_ed.force[i >> 5] >> (i & 31u) & 1u);
    } else if (!strcmp(what, "pstep"))           /* the pattern's 16th sounding (from its start), -1 stopped */
        *got = core.seq.tp.playing ? (int)core.seq.now_pstep : -1;
    else if (!strcmp(what, "nlock"))
        *got = p->nlock;
    else if (!strcmp(what, "drops"))
        *got = (int)core.seq.drops;
    else if (!strncmp(what, "trig", 4) && what[4])
        *got = (pattern_step_c(p, lane, (uint32_t)atoi(what + 4) - 1u)->flags & SF_TRIG) != 0u;
    else if (!strncmp(what, "locks", 5) && what[5])
        *got = (int)pattern_lock_count(p, lane, atoi(what + 5) - 1);
    else if (!strncmp(what, "nlk", 3) && what[3]) {   /* nlkN: step N's NOTE lock on the lane (-1: none) */
        int li = pattern_lock_find(p, lane, (uint32_t)atoi(what + 3) - 1u, PID_NOTE);
        *got = li < 0 ? -1 : lock_value(p->lock[li]);
    }
    else if (!strncmp(what, "notes", 5) && what[5]) {   /* notesN: step N's chord notes on the lane */
        const uint8_t *nt = pattern_notes((pattern_t *)p, lane, (uint32_t)atoi(what + 5) - 1u);
        uint32_t k, c = 0;
        for (k = 0; nt && k < GROOVE_CHORD; k++)
            c += nt[k] <= 127u;
        *got = (int)c;
    } else if (!strncmp(what, "sarp", 4) && what[4])   /* sarpN: step N's arp (mode | rate << 3), 0 none */
        *got = pattern_step_c(p, lane, (uint32_t)atoi(what + 4) - 1u)->arp;
    else if (!strcmp(what, "arpn"))          /* the selected track's live arp: the notes it holds */
        *got = core.seq.arp[nav.track & 7u].n;
    else if (!strncmp(what, "vel", 3) && what[3])
        *got = pattern_step_c(p, lane, (uint32_t)atoi(what + 3) - 1u)->vel;
    else if (!strcmp(what, "fx_pm"))         /* the FX's estimated load, per mille of one core */
        *got = (int)core.mix.fx_pm;
    else if (!strcmp(what, "cpu_total"))     /* the whole render's estimate (voices + FX + the machine) */
        *got = (int)core.mix.total_pm;
    else if (!strcmp(what, "pin"))           /* a bit per punch-in sounding */
        *got = (int)fxp_sounding(&core.mix.pin);
    else if (!strcmp(what, "target"))        /* the punch-ins' target: 0 the master, 1..8 a track */
        *got = prj.fx.pin_target;
    else if (!strcmp(what, "sfx"))           /* step-FX entries in the playing pattern */
        *got = (int)pattern_sfx_count(p);
    else if (!strcmp(what, "latched"))       /* the punch-in layer is latched open */
        *got = nav.fx_latched;
    else if (!strcmp(what, "udefs"))         /* the player's defaults are in use (0.4.1); udefs_saved: as the
                                              * settings hold them */
        *got = core_udefs() != 0;
    else if (!strcmp(what, "udefs_saved"))
        *got = grv_set_saved && set.ud[0] != 0u;
    else if (!strcmp(what, "homelatched"))   /* HOME's layer is latched open (0.4.1) */
        *got = nav.home_latched & 1u;
    else if (!strcmp(what, "pinpage"))       /* the punch-ins' page on the white keys (0, 1) */
        *got = nav.pin_page;
    else if (!strncmp(what, "pinval", 6) && what[6] >= '1' && what[6] <= '4')   /* pinvalN: value N (K1-K4) of the
                                              * punch-in the knobs edit, as the project holds it (raw - min) */
        *got = prj.pin[nav.pin_sel < FXP_COUNT ? nav.pin_sel : 0u][what[6] - '1'];
    else if (!strcmp(what, "pinsel"))        /* the punch-in the knobs edit */
        *got = nav.pin_sel;
    else if (!strcmp(what, "sfxedit"))       /* the step-FX lane editor is open (FX layer + SEQ) */
        *got = nav.sfx_edit;
    else if (!strncmp(what, "sfxlen", 6) && what[6])   /* step N's step-FX entry: its length, quarter steps */
        *got = p->sfx[((uint32_t)atoi(what + 6) - 1u) & 63u].len;
    else if (!strncmp(what, "sfxk1", 5) && what[5])   /* .. its first value (K1), as stored (raw - min) */
        *got = p->sfx[((uint32_t)atoi(what + 5) - 1u) & 63u].v[0];
    else if (!strcmp(what, "keys"))          /* KEYS: 0 PIANO, 1 SCALE (GLO PERFORM K4) */
        *got = prj.perf.keys;
    else if (!strcmp(what, "keyvel"))        /* KEY VEL: 0 PLAYED, else every key at this velocity (GLO PERFORM K3) */
        *got = prj.perf.key_vel == KV_FIXED ? prj.perf.key_lvl : 0;
    else if (!strcmp(what, "glo"))           /* GLO's bank (nav.h NAV_GLO_*) */
        *got = nav.bank[PAGE_GLO];
    else if (!strcmp(what, "follow"))        /* (0.5.5) the track's FOLLOW: 0 OFF, 1..12 a track, 13 COND */
        *got = prj.trk[nav.track].p[PID_FOLLOW];
    else if (!strcmp(what, "fit"))           /* .. its FIT: 0 ROOT, 1 TONES */
        *got = prj.trk[nav.track].p[PID_FIT];
    else if (!strcmp(what, "cndn"))          /* the pattern's conductor: its chords */
        *got = p->cnd.n;
    else if (!strcmp(what, "cndcur"))        /* .. the COND bank's CHORD (0-based; the count: the free place) */
        *got = (int32_t)nav_cnd_cur(&nav);
    else if (!strncmp(what, "cndroot", 7) && what[7])   /* chord N's root (0..11), type (CHD_*), length (steps) */
        *got = (int32_t)cnd_root(&p->cnd, ((uint32_t)atoi(what + 7) - 1u) % CND_MAX);
    else if (!strncmp(what, "cndtype", 7) && what[7])
        *got = (int32_t)cnd_type(&p->cnd, ((uint32_t)atoi(what + 7) - 1u) % CND_MAX);
    else if (!strncmp(what, "cndlen", 6) && what[6])
        *got = (int32_t)cnd_len(&p->cnd, ((uint32_t)atoi(what + 6) - 1u) % CND_MAX);
    else if (!strncmp(what, "leadroot", 8) && what[8])   /* track N's chord as it leads (the render's): its root,
                                                         * -1 none yet */
        *got = core.seq.lead_pc[((uint32_t)atoi(what + 8) - 1u) % GROOVE_TRACKS]
                   ? core.seq.lead_root[((uint32_t)atoi(what + 8) - 1u) % GROOVE_TRACKS] : -1;
    else if (!strcmp(what, "savewait"))      /* SAVES AT STOP: a save waits for the stop */
        *got = nav.save_wait;
    else if (!strcmp(what, "resetask"))      /* RESET ALL? asked (HOME + black 11 once) */
        *got = nav.reset_ask;
    else if (!strcmp(what, "kitedit"))       /* SEL + PRESETS stands on the list's EDITED entry */
        *got = nav.kit_edit;
    else if (!strcmp(what, "oct"))           /* the play keys' octave, -3 .. +3 */
        *got = nav.oct;
    else if (!strcmp(what, "pagebank"))      /* the bank of the page on show */
        *got = (int32_t)nav_bank(&nav);
    else if (!strcmp(what, "banks"))         /* .. and how many banks the page has for the track on show */
        *got = (int)nav_banks(&nav);
    else if (!strcmp(what, "ltrigs")) {      /* the trigs on the lane on the keys, steps 1 .. its track's LEN */
        uint32_t s, k = 0;
        for (s = 0; s < p->trk[nav.track].len; s++)
            k += pattern_step_c(p, lane, s)->flags & SF_TRIG;
        *got = (int)k;
    } else if (!strncmp(what, "klive", 5) && what[5] >= '1' && what[5] <= '4') {   /* kliveN: knob N's cell is live
                                              * (0: dimmed, it turns nothing) */
        nav_cell_t cl[4];
        nav_cells(&nav, cl);
        *got = cl[what[5] - '1'].used;
    }
    else if (!strcmp(what, "lnote"))         /* the note the last melodic key played (its live chord's lowest) */
        *got = nav.live_chord[0] == GROOVE_NOTE_NONE ? -1 : nav.live_chord[0];
    else if (!strncmp(what, "note", 4) && what[4] >= '0' && what[4] <= '9') {   /* noteN: step N's first note */
        const uint8_t *nt = pattern_notes((pattern_t *)p, lane, (uint32_t)atoi(what + 4) - 1u);
        *got = nt ? nt[0] : -1;
    }
    else if (!strncmp(what, "sfxid", 5) && what[5])   /* step N's step-FX entry: its punch-in + 1 (0 none) */
        *got = p->sfx[((uint32_t)atoi(what + 5) - 1u) & 63u].id;
    else if (!strncmp(what, "sfxk2", 5) && what[5])   /* .. its second value (K2), as stored (raw - min) */
        *got = p->sfx[((uint32_t)atoi(what + 5) - 1u) & 63u].v[1];
    else if (!strcmp(what, "lane_hits"))     /* punch-ins the step-FX lane played */
        *got = (int)core.mix.lane_hits;
    else if (!strcmp(what, "meterreset")) {  /* (always 0) the mix's meters start over */
        mix_meter_reset(&core.mix);
        *got = 0;
    } else if (!strncmp(what, "insgain", 7) && what[7])   /* insgainN: track N's lowest insert gain since, % */
        *got = (int)(core.mix.ins_gmin[GROOVE_TRK(atoi(what + 7) - 1)] * 100.0f + 0.5f);
    else if (!strncmp(what, "trkpeak", 7) && what[7])     /* trkpeakN: track N's peak out since, % of full scale */
        *got = (int)(core.mix.trk_peak[GROOVE_TRK(atoi(what + 7) - 1)] * 100.0f + 0.5f);
    else if (!strncmp(what, "sendin", 6) && what[6])      /* sendinA / sendinB: the bus's input peak since, % */
        *got = (int)(core.mix.send_in[what[6] == 'B'] * 100.0f + 0.5f);
    else if (!strcmp(what, "outpeak"))       /* the master's peak after the limiter since, % */
        *got = (int)(core.mix.out_peak * 100.0f + 0.5f);
    else if (!strcmp(what, "browse"))        /* a browse-then-confirm list open: nav's NB_* (1 ENGINE, 2 TYPE, 3 a
                                              * kit sound's MODEL) */
        *got = nav.br;
    else if (!strcmp(what, "out"))           /* the selected track's OUT: 0 INT, 1 MIDI */
        *got = prj.trk[nav.track].route;
    else if (!strcmp(what, "brhot"))         /* the browse's choice under the cursor is CPU HIGH */
        *got = nav.br_hot;
    else if (!strcmp(what, "cpuhigh"))       /* the project's fixed FX over CORE_FIXED_HIGH_PM on a core (the header) */
        *got = core_cpu_high(&core, CORE_NONE, 0, 0);
    else if (!strcmp(what, "engine"))        /* the selected track's engine id */
        *got = prj.trk[nav.track].engine;
    else if (!strcmp(what, "pick")) {        /* rows of the picklist on screen (0: none) */
        nav_pick_t pk;
        nav_pick(&nav, &pk);
        *got = pk.n;
    }
    else if (!strcmp(what, "sheds"))         /* voices the governor faded out */
        *got = (int)core.vp.sheds;
    else if (!strcmp(what, "bad_blocks"))    /* blocks with a sample not finite or far past full scale */
        *got = (int)grv_bad;
    else if (!strcmp(what, "cores"))         /* the cores the last block ran on */
        *got = core.mix.cores;
    else if (!strcmp(what, "jobs2"))         /* blocks the second core rendered a part of */
        *got = (int)core.jobs2;
    else if (!strcmp(what, "redo2"))         /* .. refused or dropped: the first core did it */
        *got = (int)core.redo2;
    else if (!strcmp(what, "core1_pm") || !strcmp(what, "core2_pm"))   /* each core's share of the estimate */
        *got = core.mix.core_pm[what[4] == '2'];
    else if (!strcmp(what, "cv_cuts"))       /* canvases asked taller than the canvas (gfx.c): must stay 0 */
        *got = (int)cv_cuts;
#ifdef PLAT_HOST
    else if (!strncmp(what, "envdot", 6))    /* an envelope's live dot against its curve (screen.c grv_envdot_check) */
        *got = grv_envdot_check(what[6] - '0');
    else if (!strncmp(what, "envok", 5) || !strcmp(what, "envseen")) {
        /* envokK: 1 unless a dot is off its line (none: 1 too), for a pattern playing; envseen: the dots those
         * checks saw, 10 at most (so "expect envseen 10" is ten or more) */
        static int seen;
        int r = what[3] == 'o' ? grv_envdot_check(what[5] - '0') : -1;
        seen += r >= 0 && seen < 10;
        *got = what[3] == 'o' ? r <= 1 : seen;
    }
    else if (!strcmp(what, "pxreset")) {     /* (always 0) the screen's pushed-pixel counts start over */
        uint32_t i;
        for (i = 0; i < GRV_PX_N; i++)
            grv_px[i] = 0;
        *got = 0;
    } else if (!strncmp(what, "px_", 3)) {   /* pixels pushed since, by kind: px_head, px_main (the box, its strips,
                                              * the toast), px_live, px_met (meters), px_steps (the strip whole),
                                              * px_cell (the playhead's two steps), px_knobs, px_all */
        static const char *const K[GRV_PX_N] = {"head", "main", "live", "met", "steps", "cell", "knobs"};
        uint32_t i;
        *got = 0;
        for (i = 0; i < GRV_PX_N; i++)
            if (!strcmp(what + 3, K[i]) || !strcmp(what + 3, "all"))
                *got += (int)grv_px[i];
    }
#endif
    else if (!strcmp(what, "picn"))          /* a SOUND page's picture (ui/pics.c): the voices it shows .. */
        *got = grv_scr.shown.live.u.pic.n;
    else if (!strcmp(what, "piclvl"))        /* .. the newest one's level, 0..15 (a drum's: against its hit's peak) .. */
        *got = grv_scr.shown.live.u.pic.lvl[0] & 15;
    else if (!strcmp(what, "picnote"))       /* .. and its note */
        *got = grv_scr.shown.live.u.pic.note[0];
    else if (!strcmp(what, "picx"))          /* .. the picture's own byte (the bow's place, POS, a kit's dot's) */
        *got = grv_scr.shown.live.u.pic.x;
    else if (!strcmp(what, "picat"))         /* .. a KIT's hit: its level dot's place on the time axis, ms (4095: none) */
        *got = grv_scr.shown.live.u.pic.x | (grv_scr.shown.live.u.pic.y & 15) << 8;
    else if (!strcmp(what, "picraw")) {      /* .. the loudest voice's level as read (1..255, 4 a dB) */
        uint32_t i;
        *got = 0;
        for (i = 0; i < GROOVE_VOICES; i++)
            *got = *got > grv_page.pic.lv[i] ? *got : grv_page.pic.lv[i];
    }
    else if (!strcmp(what, "motion"))        /* the motion's level now (0 all, 1 half its paces, 2 none) */
        *got = grv_anim.lvl;
    else if (!strcmp(what, "wipe"))          /* a page change's strips still to come (0: the box is whole) */
        *got = grv_scr.wipe ? 3 - grv_scr.wipe : 0;
    else if (!strncmp(what, "meter", 5) && what[5] >= '1' && what[5] <= '9')   /* meterN: the MIXER's track N: its
                                              * meter's bar, px */
        *got = grv_scr.shown.met.bar[((uint32_t)atoi(what + 5) - 1u) % GROOVE_TRACKS] * 2;
    else if (!strcmp(what, "mixrow"))        /* the MIXER's row (nav.h NAV_MIX_*: 0 LEVEL 1 PAN 2 DLY SEND 3 REV SEND) */
        *got = nav.bank[PAGE_MIX];
    else if (!strcmp(what, "tel_sent"))      /* the remote (core/remote.h): telemetry frames sent */
        *got = (int)grv_tel.sent;
    else if (!strcmp(what, "tel_hz"))        /* .. its lease's rate now (0: off) */
        *got = (int)grv_tel.hz;
    else if (!strcmp(what, "bench_active"))  /* the bench (dev/bench.h) runs; its items done */
        *got = bench_io.active;
    else if (!strcmp(what, "bench_item"))
        *got = bench_io.item;
    else if (!strcmp(what, "dumping"))       /* a project dump under way (core/xfer.h) */
        *got = xf_dump_busy(&grv_dump);
    else if (!strcmp(what, "restoring"))     /* a restore begun and not yet committed */
        *got = grv_rx.on;
    else if (!strcmp(what, "prof_n"))        /* the stage profile's last window (core.h CP_*): its blocks .. */
        *got = (int)grv_prof.w.n;
    else if (!strcmp(what, "prof_total"))    /* .. the first core's whole block, per mille, average .. */
        *got = (int)grv_prof_pm(CP_TOTAL, 0);
    else if (!strcmp(what, "prof_job"))      /* .. the second core's job, worst block */
        *got = (int)grv_prof_pm(CP_J_TOTAL, 1);
    else if (!strncmp(what, "prof_trk", 8))  /* .. track N's voices (1-12), average per mille x 10 */
        *got = (int)(grv_prof.w.n ? (uint32_t)((float)grv_prof.w.trk_sum[(atoi(what + 8) + 11) % 12]
                                                  / (float)grv_prof.w.n * (10.0f / BENCH_TICKS_PM)) : 0u);
    else if (!strncmp(what, "prof_v", 6))    /* .. its voices sounding, average x 10 */
        *got = (int)(grv_prof.w.n ? grv_prof.w.vsum[(atoi(what + 6) + 11) % 12] * 10u / grv_prof.w.n : 0u);
    else if (!strcmp(what, "clkofs"))        /* CLK OFS, ms (the render's) and the settings' saved one */
        *got = core.clk_ofs;
    else if (!strcmp(what, "clkofs_saved"))
        *got = set.clk_ofs;
    else if (!strcmp(what, "prg"))           /* PRG CHG (0 OFF 1 IN 2 OUT 3 BOTH): the render's, the settings' */
        *got = core.prg;
    else if (!strcmp(what, "prg_saved"))
        *got = set.prg;
    else if (!strcmp(what, "chain"))         /* the chain: on, its length, the entry playing (-1: not followed, -2:
                                              * paused), entry N's pattern */
        *got = prj.chain.on;
    else if (!strcmp(what, "chain_n"))
        *got = prj.chain.n;
    else if (!strcmp(what, "chain_pos"))
        *got = core.chain_pos == CORE_NONE ? -1 : core.chain_pos == CORE_CHAIN_PAUSED ? -2 : (int)core.chain_pos;
    else if (!strncmp(what, "chain_at", 8))
        *got = prj.chain.pat[(uint32_t)atoi(what + 8) % PRJ_CHAIN];
    else if (!strcmp(what, "midi_hold"))     /* MIDI out's hold, frames (render-ahead: a block), and what waits in it */
        *got = (int)core.mq.hold;
    else if (!strcmp(what, "midi_held"))
        *got = (int)(uint16_t)(core.mq.w - core.mq.r);
    else if (!strcmp(what, "cpumode"))       /* CPU MODE (core.h CORE_CPU_*: 0 POWER, 1 LOW LAT), the render's */
        *got = core.cpu_mode;
    else if (!strcmp(what, "cpusaved"))      /* .. as the settings hold it (saved once stopped) */
        *got = (int)grv_cpu_mode();
    else if (!strcmp(what, "layout"))        /* the settings' flash layout (store/flash_map.h FMAP_LAYOUT) */
        *got = set.layout;
    else if (!strcmp(what, "wiped"))         /* the sectors this start's layout check erased */
        *got = grv_wiped;
    else if (!strcmp(what, "gov1") || !strcmp(what, "gov2") || !strcmp(what, "gov3"))   /* the governor's
                                                                                         * correction, x 100: the
                                                                                         * first core's leg, the
                                                                                         * job, the serial part */
        *got = (int)(core.gov.ratio[what[3] - '1'] * 100.0f + 0.5f);
    else if (!strcmp(what, "bench_live"))    /* a bench's live rows play (the governor is fed) */
        *got = bench_io.live;
    else if (!strcmp(what, "path_pm"))       /* the last block's path at the governor's ratios, per mille */
        *got = core.mix.path_pm;
    else if (!strcmp(what, "admits"))        /* voices the governor's admission stole (0.2.13) */
        *got = (int)core.admits;
    else if (!strcmp(what, "valve"))         /* the debt valve: armed 1, + 2 x its mutes (0 on the host: off) */
        *got = (int)(core.vlv.on + 2u * core.vlv.mutes);
    else if (!strcmp(what, "batt"))          /* the battery's number as the header shows it: 0 .. 100 %, -1 none (the
                                              * cell alone: not read yet) */
        *got = (grv_scr.shown.head.batt & 0x7Fu) == BATT_NONE ? -1 : (int)(grv_scr.shown.head.batt & 0x7Fu);
    else if (!strcmp(what, "batt_usb"))      /* .. its plug mark: USB power is in */
        *got = (grv_scr.shown.head.batt & BATT_PLUG) != 0;
    else if (!strcmp(what, "batt_mv"))       /* .. its average as the cell's mV (0: none yet) */
        *got = (int)batt_mv(&grv_batt_st);
    else if (!strcmp(what, "batt_low"))      /* .. LOW BATTERY said since the start or the last USB power */
        *got = grv_batt_st.said;
    else
        return 0;
    return 1;
}
#endif
