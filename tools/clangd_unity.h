/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* For the editor only (clangd: .clangd adds it to app/app.c and the files in app/src/ui, never to a build): what
 * fm1-base's host unity build (host/plat_host.c) has in scope before it includes app.c, so the IDE resolves the
 * canvas, the fonts and the screen reader. Needs one ./build.sh --host first (app/build/gen: the fonts). */
#pragma once
#pragma clang diagnostic ignored "-Wundefined-internal"   /* (declared here, defined in the unity build) */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "plat.h"
#include "app.h"
#define __attribute__(x)              /* (as plat_host.c: the device's sections mean nothing on the host) */
static void lcd_sync(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c);
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px);
#include "gfx.c"
#include "touch.h"
#include "groove.h"
#define ANN_NOW 1u
static int ann_on(void);
static void ann_say(const char *a, const char *b, uint32_t flags);
static int ann_where(void);
static void ann_tick(uint32_t now);
