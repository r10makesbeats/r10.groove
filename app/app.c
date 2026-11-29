/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats
 * Copyright (C) 2026 Charles Vestal (the parts from fm1-base's template, which remain available under MPL-2.0) */
/* r10.groove: the platform glue (started from fm1-base's template, MPL-2.0). Part of the unity build
 * (device/unity.c, host/plat_host.c), after the platform: gfx.c, announce.c and touch.c are in scope.
 *
 * Slice 2: the whole sequencer (core/core.h) playing test voices, driven by the control map (ctl/nav.h). This file
 * only joins them to the platform: the panel into nav, the render into core, MIDI in and out, the lights, the screen,
 * and SAVE (the tempo, in the settings record, only while stopped: projects are slice 6's).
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
#include "ui/screen.c"

static settings_t set;

/* the big buffers live in the pool (docs/DESIGN.md § RAM and flash) */
static project_t prj PLAT_POOL;
static pattern_t pats[2] PLAT_POOL;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u] PLAT_POOL, clip_buf[GROOVE_UNDO_BYTES / 4u] PLAT_POOL;
static core_t core PLAT_POOL;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u] PLAT_POOL;   /* the BASS strings */
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u] PLAT_POOL;   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u] PLAT_POOL;
static nav_t nav;

/* ------------------------------------------------------------------ render --- */
static float bufl[APP_BLOCK], bufr[APP_BLOCK];
static float gain_now;                        /* glides to MASTER: no step at a block's edge */

static void grv_render_block(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i;
    core_render(&core, bufl, bufr, n);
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
    while (plat_midi_in(&pkt, &port))        /* clock and notes in, from USB, BLE and the TRS jack */
        core_midi_in(&core, pkt);
    while (n) {
        uint32_t m = n > APP_BLOCK ? APP_BLOCK : n;
        grv_render_block(lr, m, gain);
        lr += 2u * m;
        n -= m;
    }
}

void app_panic(void)
{
    core.seq.tp.playing = 0;
    core.seq.tp.req_play = 0;
}

/* --------------------------------------------------------------- settings --- */
static void midi_out(uint32_t pkt) { plat_midi_send(pkt, TO_USB | TO_BLE); }

void app_init(void)
{
    static const core_hooks_t HK = {plat_lock, plat_unlock, midi_out};
    int got = plat_store_load(OBJ_SETTINGS, &set, sizeof set);
    if (!settings_valid(&set, got))
        settings_defaults(&set);
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    project_defaults(&prj);
    prj.bpm = set.bpm;
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    core_demo(&core);
    nav_init(&nav, &core);
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys;
    uint32_t cpu_at;                     /* the CPU readout's last update (4 a second) */
    int32_t cpu;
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
    char t[64], n[12];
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
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void grv_save(void)
{
    if (core.seq.tp.playing) {           /* a flash erase silences the audio for 8-17 ms: never while playing */
        app_say("STOP FIRST", "TO SAVE");
        return;
    }
    set.bpm = prj.bpm;
    if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0)
        app_say("SAVED", "");
    else
        app_say("SAVE", "FAILED");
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
        grv_save();
    }
    if (nav.msg_new) {
        nav.msg_new = 0;
        app_say(nav.msg[0], nav.msg[1]);
    }
    nav_leds(&nav, &l);
    if (prj.bpm != set.bpm)              /* SAVE lit: the tempo is not saved */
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
    v->msg[0][0] = v->msg[1][0] = 0;
    if (ui.msg_until)
        for (i = 0; i < 24u; i++) {
            v->msg[0][i] = ui.msg[0][i];
            v->msg[1][i] = ui.msg[1][i];
        }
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
    }
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    view(&v);
    screen_draw(&v, ui.redraw_all);
    ui.redraw_all = 0;
}

#ifdef PLAT_HOST
#include <stdlib.h>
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
    else if (!strcmp(what, "dirty"))
        *got = prj.bpm != set.bpm;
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
    else if (!strcmp(what, "cv_cuts"))       /* canvases asked taller than the canvas (gfx.c): must stay 0 */
        *got = (int)cv_cuts;
    else
        return 0;
    return 1;
}
#endif
