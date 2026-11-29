/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats
 * Copyright (C) 2026 Charles Vestal (the parts from fm1-base's template, which remain available under MPL-2.0) */
/* r10.groove: the platform glue (started from fm1-base's template, MPL-2.0). Part of the unity build
 * (device/unity.c, host/plat_host.c), after the platform: gfx.c, announce.c and touch.c are in scope.
 *
 * Slice 1: the app boots, draws the CANDY-32 placeholder screen, and PLAY runs the transport with a test click on the
 * 8ths. K1 sets the tempo, K2 the click level, SAVE keeps both (only while stopped).
 *
 * Threads: app_render runs in the audio interrupt and owns the transport and the voices; the main loop (app_frame)
 * owns the UI and the settings and talks to the render only through the transport's request fields and volatile
 * scalars. On one core an interrupt cannot interleave with itself, so a single-writer request is enough; the second
 * core (slice 7) gets one render job per block and its own output buffer (docs/DESIGN.md § Render). */
#include "fastmath.h"
#include "groove.h"
#include "seq/transport.h"
#include "voice/click.h"
#include "store/settings.h"
#include "ui/screen.c"

/* the test pattern: the 8ths, an accent on the bar's first step (bit per step of the 16) */
#define TEST_PATTERN 0x5555u

static settings_t set;
static uint8_t set_dirty;                /* changed since the last save: SAVE is lit */

/* ------------------------------------------------------------------ render --- */
static transport_t tp;
static click_t clk;
static float mixbuf[APP_BLOCK];
static volatile float click_level = 0.8f;     /* set by the main loop */
static volatile uint32_t clicks;              /* triggers since boot (tests) */
static float gain_now;                        /* glides to MASTER: no step at a block's edge */

static void grv_step_fire(uint32_t step)
{
    uint32_t s = step % GROOVE_PAGE_STEPS;
    float lvl = click_level;
    if (!((TEST_PATTERN >> s) & 1u))
        return;
    if (s == 0u)
        click_trigger(&clk, 1320.0f, 0.70f * lvl, 45.0f);
    else if (s % 4u == 0u)
        click_trigger(&clk, 880.0f, 0.50f * lvl, 40.0f);
    else
        click_trigger(&clk, 2640.0f, 0.22f * lvl, 15.0f);
    clicks++;
}

static void grv_render_block(int32_t *lr, uint32_t n, float gain)
{
    uint32_t offs[8], steps[8], got, k, i, pos = 0;
    for (i = 0; i < n; i++)
        mixbuf[i] = 0.0f;
    got = transport_advance(&tp, n, offs, steps, 8u);
    for (k = 0; k < got && k < 8u; k++) {    /* each step's trigger at its own frame */
        click_render(&clk, mixbuf + pos, offs[k] - pos);
        pos = offs[k];
        grv_step_fire(steps[k]);
    }
    click_render(&clk, mixbuf + pos, n - pos);
    for (i = 0; i < n; i++) {
        float s;
        gain_now += (gain - gain_now) * 0.004f;   /* ~5 ms */
        s = fm_clampf(mixbuf[i], -1.0f, 1.0f) * gain_now;
        lr[2 * i] = (int32_t)s;
        lr[2 * i + 1] = (int32_t)s;
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t pkt;
    int port;
    float gain = (float)master_q12 * (8388607.0f / 4096.0f);   /* MASTER (fm1-base's square law), to 24 bits */
    while (plat_midi_in(&pkt, &port))        /* (MIDI in is drained; its use comes with the sequencer) */
        ;
    while (n) {
        uint32_t m = n > APP_BLOCK ? APP_BLOCK : n;
        grv_render_block(lr, m, gain);
        lr += 2u * m;
        n -= m;
    }
}

void app_panic(void)
{
    tp.playing = 0;
    tp.req_play = 0;
    click_init(&clk);
}

/* --------------------------------------------------------------- settings --- */
static void settings_load(void)
{
    int got = plat_store_load(OBJ_SETTINGS, &set, sizeof set);
    if (!settings_valid(&set, got))
        settings_defaults(&set);
}

void app_init(void)
{
    settings_load();
    transport_init(&tp, set.bpm);
    click_init(&clk);
    click_level = (float)set.level / 100.0f;
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t btn;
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

static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void speak(void)                  /* a screen reader that starts listening (or asks) hears the screen */
{
    char t[64], n[12];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". TEMPO ");
        int_text(set.bpm, n);
        text_cat(t, n);
        text_cat(t, tp.playing ? " BPM. PLAYING" : " BPM. STOPPED");
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void grv_save(void)
{
    if (tp.playing) {                    /* a flash erase silences the audio for 8-17 ms: never while playing */
        app_say("STOP FIRST", "TO SAVE");
        return;
    }
    if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
        set_dirty = 0;
        app_say("SAVED", "");
    } else {
        app_say("SAVE", "FAILED");
    }
}

static void input(void)
{
    uint32_t btn = plat_buttons(), k, keys = 0, dim_keys = 0, lit = 0;
    int32_t e;
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    touch_poll();                        /* the keys' presses and velocities (used from slice 2 on) */
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_PLAY)
            transport_req_toggle(&tp);
        else if (k == B_SAVE)
            grv_save();
    }
    ui.btn = btn;
    if ((e = plat_enc(EN_K1)) != 0) {
        set.bpm = (uint16_t)transport_clamp_bpm(set.bpm + e);
        transport_req_bpm(&tp, set.bpm);
        set_dirty = 1;
    }
    if ((e = plat_enc(EN_K2)) != 0) {
        set.level = (uint8_t)clamp(set.level + 2 * e, 0, 100);
        click_level = (float)set.level / 100.0f;
        set_dirty = 1;
    }
    /* the lights: PLAY while playing, SAVE while unsaved; the playhead's white key bright, the steps that sound dim */
    if (tp.playing) {
        lit |= 1u << B_PLAY;
        keys = 1u << WK[tp.step % GROOVE_PAGE_STEPS];
    }
    if (set_dirty)
        lit |= 1u << B_SAVE;
    for (k = 0; k < GROOVE_PAGE_STEPS; k++)
        if ((TEST_PATTERN >> k) & 1u)
            dim_keys |= 1u << WK[k];
    plat_lights(lit, keys, 0, dim_keys & ~keys, 1);
}

void app_input_only(void) { input(); }

void app_ui_init(void)
{
    touch_on(1);
    screen_init();
    ui.redraw_all = 1;
}

void app_frame(void)
{
    screen_view_t v;
    uint32_t now = plat_ms();
    input();
    speak();
    if (now - ui.cpu_at >= 250u) {
        ui.cpu_at = now;
        ui.cpu = (int32_t)plat_cpu_pct();
    }
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    v.bpm = set.bpm;
    v.level = set.level;
    v.cpu = ui.cpu;
    v.playing = tp.playing;
    v.step = tp.playing ? (int32_t)(tp.step % GROOVE_PAGE_STEPS) : -1;
    v.pattern = TEST_PATTERN;
    v.msg[0][0] = v.msg[1][0] = 0;
    if (ui.msg_until) {
        uint32_t i;
        for (i = 0; i < 24u; i++) {
            v.msg[0][i] = ui.msg[0][i];
            v.msg[1][i] = ui.msg[1][i];
        }
    }
    screen_draw(&v, ui.redraw_all);
    ui.redraw_all = 0;
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "playing"))
        *got = tp.playing;
    else if (!strcmp(what, "step"))          /* the sounding step of the page, -1 stopped */
        *got = tp.playing ? (int)(tp.step % GROOVE_PAGE_STEPS) : -1;
    else if (!strcmp(what, "bpm"))
        *got = set.bpm;
    else if (!strcmp(what, "level"))
        *got = set.level;
    else if (!strcmp(what, "clicks"))
        *got = (int)clicks;
    else if (!strcmp(what, "steps_fired"))
        *got = (int)tp.steps_fired;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "cv_cuts"))       /* canvases asked taller than the canvas (gfx.c): must stay 0 */
        *got = (int)cv_cuts;
    else
        return 0;
    return 1;
}
#endif
