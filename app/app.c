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
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "ctl/nav.h"
#include "store/settings.h"
#include "store/flash_map.h"
#include "store/jstore.h"
#include "store/projfile.h"
#include "store/preset.h"
#include "ui/screen.c"

/* the flash layout against the platform's windows (store/flash_map.h) */
typedef char grv_prj_in_data[FMAP_PRJ_BASE >= PLAT_DATA_LO && FMAP_PRJ_END <= FMAP_STORE_LO ? 1 : -1];
typedef char grv_pre_in_xdata1[FMAP_PRE_BASE >= PLAT_XDATA1_LO && FMAP_PRE_END <= PLAT_XDATA1_HI ? 1 : -1];
typedef char grv_store_above[FMAP_STORE_LO == 0xDC000u ? 1 : -1];   /* (app.h APP_STORE_MAP's lowest object) */
typedef char grv_nav_slots[NAV_PRJ_SLOTS == FMAP_PRJ_SLOTS ? 1 : -1];

static settings_t set;
static uint8_t grv_set_saved;                /* the settings record in the flash matches set */
static const jflash_t grv_flash = {plat_data, plat_data_erase, plat_data_write};
static jstore_t grv_prj_js, grv_pre_js;      /* the project slots, the preset banks */
static preset_bank_t grv_pbank;              /* a preset save's copy of its bank (3.6 KB) */
static volatile uint8_t grv_hold;            /* the render outputs silence: the main loop is swapping the project */

/* the big buffers live in the pool (docs/DESIGN.md § RAM and flash) */
static project_t prj PLAT_POOL;
static pattern_t pats[2] PLAT_POOL;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u] PLAT_POOL, clip_buf[GROOVE_UNDO_BYTES / 4u] PLAT_POOL;
static core_t core PLAT_POOL;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u] PLAT_POOL;   /* the BASS strings */
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u] PLAT_POOL;   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u] PLAT_POOL;
static uint32_t fx_mem[MIX_MEM_BYTES / 4u] PLAT_POOL;   /* the FX lines: delay, reverb, punch-in capture, inserts */
static mix_bufs_t grv_mixbuf;                 /* the mix's block buffers (15 KB): .bss, beside the render's own */
static nav_t nav;

/* ------------------------------------------------------------------ render --- */
static float bufl[APP_BLOCK], bufr[APP_BLOCK];
static float gain_now;                        /* glides to MASTER: no step at a block's edge */

/* MASTER is the volume after the limiter (core/mix.h): the limiter always sees the same mix, and the output never
 * passes its ceiling (MASTER at most unity) */
#ifdef PLAT_HOST
static uint32_t grv_bad;                      /* (host) blocks with a sample not finite or past 4x full scale */
#endif

static void grv_render_block(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i;
    core_render(&core, bufl, bufr, n);
#ifdef PLAT_HOST
    for (i = 0; i < n; i++)
        if (!(bufl[i] == bufl[i]) || !(bufr[i] == bufr[i]) || fm_fabsf(bufl[i]) > 4.0f || fm_fabsf(bufr[i]) > 4.0f) {
            grv_bad++;
            break;
        }
#endif
    for (i = 0; i < n; i++) {
        gain_now += (gain - gain_now) * 0.004f;   /* ~5 ms */
        lr[2 * i] = (int32_t)(fm_clampf(bufl[i], -1.0f, 1.0f) * gain_now);
        lr[2 * i + 1] = (int32_t)(fm_clampf(bufr[i], -1.0f, 1.0f) * gain_now);
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t pkt;
    int port;
    float gain = (float)master_q12 * (8388607.0f / 4096.0f);   /* MASTER (fm1-base's square law), to 24 bits */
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

/* the factory project: every default, the starter beat */
static void grv_factory(void)
{
    project_defaults(&prj);
    core_reload(&core);
    core_demo(&core);
}

/* a slot's project into the machine (stopped): 0 loaded; -1 empty slot; -2 another firmware version's (nothing
 * changed); -3 corrupt or out of range (the factory project instead) */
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
    if (!r)
        r = projfile_read(&prj, b, (uint32_t)len);
    if (r) {
        grv_factory();
        r = -3;
    } else {
        core_reload(&core);
    }
    grv_hold = 0;
    return r;
}

static const preset_bank_t *grv_bank(uint32_t engine)   /* a user preset bank, in place in the flash */
{
    const preset_bank_t *b = (const preset_bank_t *)(const void *)jstore_data(&grv_pre_js, engine);
    return jstore_size(&grv_pre_js, engine) == (int)sizeof *b && preset_bank_valid(b, engine) ? b : 0;
}

static void grv_store_refresh(void)
{
    nav.prj_cur = set.slot;
    nav.prj_used = jstore_used(&grv_prj_js);
}

/* the last start failed (a crash or a hang in its first 30 s: fm1-base's boot guard, the one before safe mode): this
 * start leaves the saved project alone (the factory one plays), so a project that crashes the FM-1 cannot keep it
 * from starting; HOME + SAVE still loads or clears it */
#ifdef PLAT_HOST
#define GRV_START_FAILED 0
#else
#define GRV_START_FAILED (bootguard.failed != 0u)
#endif

static uint8_t grv_cores = 1;               /* the cores the render runs on (1: the second off, barred or given up) */

static uint32_t grv_ticks(void) { return plat_ticks24(); }

void app_init(void)
{
    static const core_hooks_t HK = {plat_lock,        plat_unlock,   midi_out, plat_cpu2_on,
                                    plat_cpu2_run,    plat_cpu2_wait, grv_ticks};
    int got = plat_store_load(OBJ_SETTINGS, &set, sizeof set), r;
    grv_set_saved = (uint8_t)settings_valid(&set, got);
    if (!grv_set_saved)
        settings_defaults(&set);
    grv_hold = 0;
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    jstore_init(&grv_prj_js, &grv_flash, FMAP_PRJ_MAGIC, FMAP_PRJ_BASE, FMAP_PRJ_REGION,
                FMAP_PRJ_REGION - JSTORE_HEAD, FMAP_PRJ_REGIONS, FMAP_PRJ_SLOTS);
    jstore_init(&grv_pre_js, &grv_flash, FMAP_PRE_MAGIC, FMAP_PRE_BASE, FMAP_PRE_REGION,
                FMAP_PRE_ROOM - JSTORE_HEAD, FMAP_PRE_REGIONS, FMAP_PRE_SLOTS);
    jstore_scan(&grv_prj_js);
    jstore_scan(&grv_pre_js);
    /* the second core (docs/DESIGN.md § Render): now or never (before the audio). fm1.toml cpu2_fallback: a unit
     * that misreads on it, faults or runs late goes on with one core (the render does everything there, the
     * governor on one core's budget); barred after such a failure until power-off: one core from the start */
    grv_cores = plat_cpu2_set(1) == 0 ? 2u : 1u;
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    core_attach(&core, fx_mem, sizeof fx_mem, &grv_mixbuf);
    r = GRV_START_FAILED ? -4 : grv_load(set.slot);
    if (r == -1 || r == -2 || r == -4)       /* nothing saved there (or another version's): the starter project */
        grv_factory();
    nav_init(&nav, &core);
    nav.user = grv_bank;
    grv_store_refresh();
    if (r == -2 || r == -3)
        app_say(r == -2 ? "OLD PROJECT" : "BAD PROJECT", "FACTORY LOADED");
    else if (r == -4)
        app_say("SAFE START", "SAVED NOT LOADED");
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
    line(t);
    k = 0;
    log_put(t, &k, "groove sheds ", (int32_t)(core.vp.sheds & 0x7FFFFFFFu));
    line(t);
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys;
    uint32_t cpu_at;                     /* the CPU readout's last update (4 a second) */
    int32_t cpu, cpu2, xruns, est, hot;  /* measured % (each core), underruns, the estimate (per mille), flashing */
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
    char t[112], n[12];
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

static int grv_stopped(const char *what)   /* a flash erase silences the audio for 8-17 ms: never while playing */
{
    if (!core.seq.tp.playing)
        return 1;
    app_say("STOP FIRST", what);
    return 0;
}

static void grv_save(uint32_t slot)
{
    char t[16];
    if (!grv_stopped("TO SAVE"))
        return;
    if (core_commit(&core)) {                /* the playing pattern back into the bank first */
        app_say("MEMORY FULL", "NOT SAVED");
        return;
    }
    core_store_mutes(&core);
    if (jstore_save(&grv_prj_js, slot, &prj, projfile_len(&prj))) {
        app_say("SAVE", "FAILED");
        return;
    }
    grv_settings_slot(slot);
    nav.dirty = 0;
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
        grv_save(slot);
        return;
    }
    if (!grv_stopped(want == NW_PRJ_LOAD ? "TO LOAD" : want == NW_PRJ_NEW ? "FOR NEW" : "TO CLEAR"))
        return;
    if (want == NW_PRJ_CLEAR) {
        if (jstore_clear(&grv_prj_js, slot))
            app_say("CLEAR", "FAILED");
        else
            app_say("CLEARED", t);
        if (slot == set.slot)
            nav.dirty = 1;                   /* what plays is no longer saved anywhere */
    } else if (want == NW_PRJ_NEW) {         /* the starter project, to be saved in that slot */
        grv_hold = 1;
        grv_factory();
        grv_hold = 0;
        nav_loaded(&nav);
        grv_settings_slot(slot);
        nav.dirty = 1;
        app_say("NEW", t);
    } else {
        r = grv_load(slot);
        if (r == -1)
            app_say("EMPTY", t);
        else if (r == -2)
            app_say("OLD PROJECT", "NOT LOADED");
        else {
            nav_loaded(&nav);
            grv_settings_slot(slot);
            app_say(r ? "BAD PROJECT" : "LOADED", r ? "FACTORY LOADED" : t);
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
    if (slot >= preset_user_slots(eng))
        return;
    if (cur)
        grv_pbank = *cur;
    else
        preset_bank_init(&grv_pbank, eng);
    if (eng == ENG_KIT)
        preset_capture_kit(&prj, prj.trk[nav.track].kit, nav.name, &grv_pbank.u.kit[slot]);
    else
        preset_capture_sound(&prj, nav.track, nav.name, &grv_pbank.u.snd[slot]);
    if (jstore_save(&grv_pre_js, eng, &grv_pbank, sizeof grv_pbank)) {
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
    nav_buttons(&nav, plat_buttons());   /* buttons first: HOME and SAVE change what keys and knobs do */
    touch_poll();                        /* the keys' presses and velocities */
    keys = touch_keys();
    ch = keys ^ ui.keys;
    for (k = 0; k < NKEYS; k++)
        if (ch >> k & 1u)
            nav_key(&nav, k, (int)(keys >> k & 1u), touch_vel(k), plat_ms());
    ui.keys = keys;
    for (k = 0; k < NE; k++)
        if ((e = plat_enc((int)k)) != 0)
            nav_turn(&nav, k, e);
    nav_frame(&nav);
    if (nav.want_save) {
        nav.want_save = 0;
        grv_save(set.slot);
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
    if (nav.dirty || nav.mode)           /* SAVE lit: the project has changes to save (or a mode waits for it) */
        l.btn |= 1u << B_SAVE;
    plat_lights(l.btn, l.keys, l.dim_btn & ~l.btn, l.dim_keys & ~l.keys, 1);
}

void app_input_only(void) { input(); }

void app_ui_init(void)
{
    touch_on(1);
    screen_init();
    ui.redraw_all = 1;
}

static void copy8(char *d, const char *s)
{
    uint32_t i;
    for (i = 0; i < 7u && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void view(screen_view_t *v)
{
    static const char *const ENG[ENG_COUNT] = ENGINE_NAMES;
    const pattern_t *p = core_pat(&core);
    uint32_t lane = nav_lane(&nav), i, ph;
    nav_cell_t cells[4];
    v->cpu = ui.cpu;
    v->cpu2 = ui.cpu2;
    v->xruns = ui.xruns;
    v->est = ui.est;
    v->hot = ui.hot;
    v->msg[0][0] = v->msg[1][0] = 0;
    if (ui.msg_until)
        for (i = 0; i < 24u; i++) {
            v->msg[0][i] = ui.msg[0][i];
            v->msg[1][i] = ui.msg[1][i];
        }
    else if (nav.fx_held) {                 /* the punch-in layer: where the punch-ins play */
        copy8(v->msg[0], "PUNCH");
        nav_target_text(&nav, v->msg[1]);
    } else
        nav_mode_text(&nav, v->msg[0], v->msg[1]);   /* the picker / the naming: what SAVE will do */
    nav_pick(&nav, &v->pick);
    v->bpm = prj.clock == CLOCK_EXT && core.seq.ext_bpm > 0.0f ? (int32_t)(core.seq.ext_bpm + 0.5f) : prj.bpm;
    v->playing = core.seq.tp.playing;
    v->rec = nav.rec;
    v->track = nav.track;
    v->pattern = core.pat_cur;
    v->queued = core.pat_queued != CORE_NONE ? core.pat_queued : -1;
    v->bank = nav.bank[nav.page];
    v->nbanks = (int32_t)nav_banks(&nav);
    v->mute = core.seq.mute;
    v->solo = core.seq.solo;
    v->stepmode = nav.stepmode;
    copy8(v->engine, ENG[prj.trk[nav.track].engine % ENG_COUNT]);
    v->sound[0] = 0;
    if (project_is_kit(&prj, nav.track)) {
        int32_t m = prj.ks[prj.trk[nav.track].kit][nav.sound[nav.track]].p[KP_MODEL - PID_DRUM];
        copy8(v->sound, DRUM_NAMES[m >= 0 && m < DRUM_COUNT ? m : 0]);
    }
    for (i = 0; i < PRESET_NAME && nav.preset_name[nav.track][i]; i++)   /* the preset the track last loaded */
        v->preset[i] = nav.preset_name[nav.track][i];
    v->preset[i] = 0;
    copy8(v->page, nav_page_name(&nav));
    v->page0 = nav.steppage * (int32_t)GROOVE_PAGE_STEPS;
    v->len = p->trk[nav.track].len;
    ph = core.seq.tp.playing ? seq_track_step(&core.seq, nav.track) : 0xFFFFu;
    v->step = ph / GROOVE_PAGE_STEPS == nav.steppage ? (int32_t)(ph % GROOVE_PAGE_STEPS) : -1;
    v->sel = nav.sel_step / GROOVE_PAGE_STEPS == nav.steppage ? (int32_t)(nav.sel_step % GROOVE_PAGE_STEPS) : -1;
    v->trigs = v->locks = 0;
    for (i = 0; i < GROOVE_PAGE_STEPS; i++) {
        const step_t *st = pattern_step_c(p, lane, (uint32_t)v->page0 + i);
        if (st->flags & SF_TRIG)
            v->trigs |= 1u << i;
        if (st->flags & SF_LOCKS)
            v->locks |= 1u << i;
    }
    v->held = nav.held;
    nav_cells(&nav, cells);
    for (i = 0; i < 4u; i++) {
        copy8(v->klabel[i], cells[i].label);
        copy8(v->kvalue[i], cells[i].value);
        v->kused[i] = cells[i].used;
        v->klocked[i] = cells[i].locked;
    }
}

void app_frame(void)
{
    static screen_view_t v;
    uint32_t now = plat_ms();
    input();
    speak();
    if (now - ui.cpu_at >= 250u) {
        ui.cpu_at = now;
        ui.cpu = (int32_t)plat_cpu_pct();
        ui.cpu2 = core.mix.cores == 2u ? (int32_t)(core.job_ticks / (PLAT_TICKS_PER_US * 58u)) : -1;
        ui.xruns = (int32_t)plat_xruns();
        ui.est = core.mix.core_pm[0] > core.mix.core_pm[1] ? core.mix.core_pm[0] : core.mix.core_pm[1];
        ui.hot = core.mix.over ? !ui.hot : 0;   /* over a core with nothing left to shed: it flashes */
    }
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    view(&v);
    screen_draw(&v, ui.redraw_all);
    ui.redraw_all = 0;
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
                                                  {FX_EQ3, FX_COMP},    {FX_DUCK, FX_SAT}};
    uint32_t t, k, st, f;
    (void)b, (void)c, (void)d;
    if (!strcmp(cmd, "cores")) {
        plat_cpu2_set(atoi(a) > 1);
        return 1;
    }
    if (strcmp(cmd, "stress"))
        return 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        if (core.seq.mute >> t & 1u)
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
            for (t = 3; t < 7u; t++) {   /* the lead, bells, pad and stabs: 4-note chords on every step */
                step_t *m = pattern_step(p, t, st);
                uint8_t *nt = pattern_notes(p, t, st);
                m->flags |= SF_TRIG;
                m->vel = 100;
                m->len = STEP_LEN_UNIT;
                for (k = 0; k < GROOVE_CHORD; k++)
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
    else if (!strcmp(what, "prj_slot"))        /* the project slot in use (0-based) */
        *got = set.slot;
    else if (!strcmp(what, "prj_used"))        /* a bit per project slot that holds a save */
        *got = (int)jstore_used(&grv_prj_js);
    else if (!strcmp(what, "pre_used"))        /* a bit per engine with a user preset bank */
        *got = (int)jstore_used(&grv_pre_js);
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
    else if (!strcmp(what, "mute"))
        *got = core.seq.mute;
    else if (!strcmp(what, "solo"))
        *got = core.seq.solo;
    else if (!strcmp(what, "len"))
        *got = p->trk[nav.track].len;
    else if (!strcmp(what, "nlock"))
        *got = p->nlock;
    else if (!strcmp(what, "drops"))
        *got = (int)core.seq.drops;
    else if (!strncmp(what, "trig", 4) && what[4])
        *got = (pattern_step_c(p, lane, (uint32_t)atoi(what + 4) - 1u)->flags & SF_TRIG) != 0u;
    else if (!strncmp(what, "locks", 5) && what[5])
        *got = (int)pattern_lock_count(p, lane, atoi(what + 5) - 1);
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
    else if (!strcmp(what, "lane_hits"))     /* punch-ins the step-FX lane played */
        *got = (int)core.mix.lane_hits;
    else if (!strcmp(what, "meterreset")) {  /* (always 0) the mix's meters start over */
        mix_meter_reset(&core.mix);
        *got = 0;
    } else if (!strncmp(what, "insgain", 7) && what[7])   /* insgainN: track N's lowest insert gain since, % */
        *got = (int)(core.mix.ins_gmin[(atoi(what + 7) - 1) & 7] * 100.0f + 0.5f);
    else if (!strncmp(what, "trkpeak", 7) && what[7])     /* trkpeakN: track N's peak out since, % of full scale */
        *got = (int)(core.mix.trk_peak[(atoi(what + 7) - 1) & 7] * 100.0f + 0.5f);
    else if (!strncmp(what, "sendin", 6) && what[6])      /* sendinA / sendinB: the bus's input peak since, % */
        *got = (int)(core.mix.send_in[what[6] == 'B'] * 100.0f + 0.5f);
    else if (!strcmp(what, "outpeak"))       /* the master's peak after the limiter since, % */
        *got = (int)(core.mix.out_peak * 100.0f + 0.5f);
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
    else
        return 0;
    return 1;
}
#endif
