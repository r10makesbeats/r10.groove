/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "fixture.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"

project_t F_prj;
pattern_t F_pat[2];
core_t F_core;
uint32_t F_midi[1024], F_nmidi;
fx_ev_t F_ev[FX_EVS];
uint32_t F_nev;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static uint32_t now;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u];
static seq_ev_t blk_ev[SEQ_QUEUE];
static uint32_t fx_mem[MIX_MEM_BYTES / 4u];   /* the FX lines (the pool on the device) */
static mix_bufs_t fx_bufs;

static void midi(uint32_t pkt)
{
    if (F_nmidi < 1024u)
        F_midi[F_nmidi++] = pkt;
}

void fx_reset(void)
{
    static const core_hooks_t HK = {0, 0, midi, 0, 0, 0, 0};
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    project_defaults(&F_prj);
    core_init(&F_core, &F_prj, &F_pat[0], &F_pat[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    core_attach(&F_core, fx_mem, sizeof fx_mem, &fx_bufs);
    F_nmidi = F_nev = now = 0;
}

pattern_t *fx_pat(void) { return core_pat(&F_core); }
void fx_play(void) { transport_req_toggle(&F_core.seq.tp); }
uint32_t fx_now(void) { return now; }
float fx_spp(void) { return seq_spp(&F_core.seq); }

void fx_run(uint32_t frames, uint32_t blk)
{
    while (frames) {
        uint32_t n = frames < blk ? frames : blk, got, i;
        got = seq_block(&F_core.seq, n, blk_ev, SEQ_QUEUE);
        for (i = 0; i < got && F_nev < FX_EVS; i++) {
            F_ev[F_nev].t = now + (uint32_t)blk_ev[i].at;
            F_ev[F_nev++].e = blk_ev[i];
        }
        now += n;
        frames -= n;
    }
}

uint32_t fx_count(uint32_t type, int lane)
{
    uint32_t i, c = 0;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == type && (lane < 0 || F_ev[i].e.lane == (uint32_t)lane))
            c++;
    return c;
}

const fx_ev_t *fx_nth(uint32_t type, int lane, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == type && (lane < 0 || F_ev[i].e.lane == (uint32_t)lane) && !n--)
            return &F_ev[i];
    return 0;
}

void fx_trig(uint32_t lane, uint32_t step, uint32_t vel)
{
    step_t *s = pattern_step(fx_pat(), lane, step);
    s->flags |= SF_TRIG;
    s->vel = (uint8_t)vel;
}
