/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats
 * Copyright (C) 2026 Charles Vestal (the parts from fm1-base's template, which remain available under MPL-2.0) */
/* r10.groove: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). Started from
 * fm1-base's template (MPL-2.0); this file is the app's own. */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "r10.groove"
#define APP_SPLASH_RGB RGB(197, 255, 74)   /* CANDY-32 SMOKE title lime */
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz (src/groove.h GROOVE_BLOCK) */
#define APP_TOUCH                        /* velocity and pressure from the keys (lib/touch.h) */
#define APP_OVERLOAD                     /* app_overload: the render ran over 90 % of its time (the governor) */
#define APP_LOG                          /* app_log: the cores and the load in tools/fm1_remote.py log */
#define APP_SYSEX                        /* app_sysex: r10.groove's own frames F0 7D 52 47 (core/remote.h, docs/REMOTE.md) */
#define APP_LOOP                         /* app_loop: their answers, the telemetry and the bench's rows (main loop) */
#define APP_REDRAW                       /* app_redraw: the screen mirror (fm1.toml mirror) lost a part: draw it all */
#define APP_CANVAS_PX (240u * 120u)     /* the biggest region the UI draws is the main box, 240 x 120 (src/ui/screen.c
                                          * grv_region: head 24, main 120, steps 48, knobs 48 rows); fm1-base's own
                                          * screens draw in strips (gfx.c draw_text_box). 11,520 B less pool than 240 x 144 */
#define MR_SEGW 60u                      /* (0.5.2) the screen mirror skips what the viewer has in 60-pixel segments of a
                                          * row, not 30 (fm1-base device/mirror.c: its row hashes 3,840 B of the pool,
                                          * not 7,680): the same picture, a changed segment sends up to 30 px more */
#define APP_STORE_BOUNCE 1               /* the store keeps one 256-byte page, not a whole payload (3,584 B of .bss
                                          * back): a load checks its payload (12..208 B here) page by page, then reads
                                          * it again into the caller's buffer (fm1-base device/storage.c) */
#define APP_FONT_CACHE 2048u             /* (0.4.3, fm1.toml font_pack) the glyphs drawn lately kept decoded, in 64
                                          * slots (fm1-base device/gfx.c): 2,436 B of .bss. A full redraw then costs
                                          * what it did with the fonts unpacked (host: 93.4 us unpacked, 95.0 packed
                                          * without it, 93.6 with it; 1,024 B gained nothing, 4,096 B nothing more) */
#define APP_FONT_CACHE_BITS 6
#define APP_DIM_LEVELS                   /* plat_dim_ns: the dim layer's pulse set by the app (app_ui_init: the
                                          * middle level then keeps fm1-base's 1 frame in 8; docs/DESIGN.md § Controls) */
#define APP_BATTERY_RAW                  /* plat_battery_raw, plat_battery_charging: the battery's reading and the
                                          * chip's 5 V sign (which says nothing on an FM-1: app.c grv_batt_read), for
                                          * the header's % (core/batt.h). Reads only: fm1-base then reads three of
                                          * the chip's power registers twice a second, and nothing here or there
                                          * writes one */

/* the store: the app's objects, the panel calibration (the platform's) and Bluetooth's address and pairing (own
 * stack), and their flash offsets (never below 0x4000: the boot area) */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

/* the contract: the platform calls these */
void app_init(void);                     /* boot: the engine, then the saved settings (or defaults) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt: n stereo frames, 24-bit */
void app_panic(void);                    /* silence now (before an update rewrites the flash) */
void app_ui_init(void);                  /* the first screen, after the splash */
void app_frame(void);                    /* the UI: input and a redraw, about 60 times a second */
void app_input_only(void);               /* between frames: input only */
void app_say(const char *a, const char *b);   /* a short message on the screen and to a screen reader */
void app_overload(void);                 /* audio interrupt: the last render took over 90 % of its time */
void app_log(void (*line)(const char *t));   /* main loop: the development readout's own lines */
int app_sysex(const uint8_t *p, uint32_t n);   /* main loop: a SysEx frame no platform reader took (1: ours) */
void app_loop(void);                     /* main loop, every pass */
void app_redraw(void);                   /* main loop: the whole screen again at the next frame */

/* the host simulator's checks (host/plat_host.c "expect"): playing, step, bpm, level, clicks, dirty, steps_fired */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_CMD                     /* the host scenarios' own commands: stress, cores N (app.c) */
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d);
