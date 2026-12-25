/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The mix (core/mix.c): an insert changes only its own track; a send reaches the master and dies with a muted
 * track; the limiter's ceiling holds on a loud full mix; DUCK keyed from the kick dips the bass on the kick's hits;
 * the FX state survives a save and a load; the step-FX lane records a punch-in and plays it back; the CPU estimate
 * counts the FX. */
#include <math.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/projfile.h"
#include "engines/kit.h"
#include "voice/chain.h"
#include "fastmath.h"

#define TRK_KIT 0u
#define TRK_BASS 1u
#define TRK_KEYS 2u
#define TRK_VA 3u
#define TRK_FM 4u
static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
static float grv_keep[GROOVE_BLOCK];

static float render(uint32_t frames)  /* the master's peak over the frames */
{
    float pk = 0.0f;
    while (frames) {
        uint32_t n = frames < GROOVE_BLOCK ? frames : GROOVE_BLOCK, i;
        core_render(&F_core, L, R, n);
        for (i = 0; i < n; i++) {
            float a = L[i] < 0.0f ? -L[i] : L[i], b = R[i] < 0.0f ? -R[i] : R[i];
            pk = a > pk ? a : pk;
            pk = b > pk ? b : pk;
        }
        frames -= n;
    }
    return pk;
}

static void setp(uint32_t t, uint32_t pid, int32_t v) { project_set_base(&F_prj, t, 0, pid, v); }
static uint32_t ms(uint32_t m) { return (uint32_t)((float)m * 0.001f * GROOVE_SR); }

/* the same two held notes on VA and FM2; CRUSH on the VA in the second run: the FM2's buffer is the same */
static void t_insert_own_track(void)
{
    uint32_t i, same = 1, moved = 0;
    float va_a[GROOVE_BLOCK];
    for (i = 0; i < 2u; i++) {
        uint32_t k;
        fx_reset();
        if (i) {
            project_set_insert(&F_prj, TRK_VA, 0, FX_CRUSH);
            setp(TRK_VA, PID_INS1 + 1u + CR_BITS, 3);
        }
        core_live(&F_core, TRK_VA, 0, 57, 100);
        core_live(&F_core, TRK_FM, 0, 64, 100);
        render(ms(200));
        for (k = 0; k < GROOVE_BLOCK; k++) {
            if (!i) {
                grv_keep[k] = F_core.bufs->trk[TRK_FM][k];
                va_a[k] = F_core.bufs->trk[TRK_VA][k];
            } else {
                same &= grv_keep[k] == F_core.bufs->trk[TRK_FM][k];
                moved |= va_a[k] != F_core.bufs->trk[TRK_VA][k];
            }
        }
        if (i)
            CHECK(F_core.mix.ins_gmin[TRK_FM] == 1.0f && F_core.mix.fx_pm > fxm_cost_pm(&F_core.mix.mst));
    }
    CHECK(same && moved);
}

/* a reverb send on the keys: the tail outlives the voice; without it the master is silent once the voice ends;
 * muted, the track sends nothing */
static void t_sends(void)
{
    float with, without;
    fx_reset();
    setp(TRK_KEYS, PID_SEND_B, 100);
    core_live(&F_core, TRK_KEYS, 0, 60, 110);
    render(ms(150));
    core_live(&F_core, TRK_KEYS, 0, 60, 0);
    render(ms(900));                  /* the voice has ended (KEYS release) */
    mix_meter_reset(&F_core.mix);
    with = render(ms(100));
    CHECK(vpool_voices(&F_core.vp) == 0u && with > 1e-4f);
    fx_reset();
    core_live(&F_core, TRK_KEYS, 0, 60, 110);
    render(ms(150));
    core_live(&F_core, TRK_KEYS, 0, 60, 0);
    render(ms(900));
    without = render(ms(100));
    CHECK(without < 1e-6f && F_core.mix.send_in[1] == 0.0f);
    /* a delay send on a pattern track: it reaches the bus; muted, nothing does */
    fx_reset();
    setp(TRK_BASS, PID_SEND_A, 120);
    fx_trig(TRK_BASS, 0, 110);
    fx_trig(TRK_BASS, 4, 110);
    fx_play();
    render(ms(600));
    CHECK(F_core.mix.send_in[0] > 1e-3f);
    fx_reset();
    setp(TRK_BASS, PID_SEND_A, 120);
    fx_trig(TRK_BASS, 0, 110);
    fx_trig(TRK_BASS, 4, 110);
    F_core.seq.want[SM_MUTE] = 1u << TRK_BASS;
    fx_play();
    render(ms(600));
    CHECK(F_core.mix.send_in[0] == 0.0f && F_core.mix.trk_peak[TRK_BASS] == 0.0f);
}

/* every track loud, saturated, both sends up: the limiter's ceiling holds (and a lower one too) */
static void t_limiter(void)
{
    uint32_t t, k, pass;
    for (pass = 0; pass < 2u; pass++) {
        float ceil = pass ? 0.5012f : 0.8913f, pk;   /* -6 dB, -1 dB (the default) */
        fx_reset();
        if (pass)
            F_prj.fx.mst[MST_CEIL] = -6;
        for (t = 0; t < 7u; t++) {
            setp(t, PID_VOL, 127);
            setp(t, PID_SEND_A, 127);
            setp(t, PID_SEND_B, 127);
            project_set_insert(&F_prj, t, 0, FX_SAT);
            setp(t, PID_INS1 + 1u + SAT_DRIVE, 100);
            setp(t, PID_INS1 + 1u + SAT_LEVEL, 12);
        }
        F_prj.fx.dly[DLY_FDBK] = 100;
        for (k = 0; k < GROOVE_KIT_SOUNDS; k++)
            fx_trig(project_lane0(&F_prj, TRK_KIT) + k, 0, 127);
        for (t = 1; t < 7u; t++) {
            fx_trig(t, 0, 127);
            fx_trig(t, 8, 127);
        }
        fx_play();
        pk = render(ms(2000));
        CHECK(pk <= ceil + 1e-4f && pk > 0.5f * ceil);
    }
}

/* the export's passes (tools/render.c; core/mix.h quiet, no_master; voice/pool.h quiet, nosend): the starter with
 * the snare sent to the REVERB, the bass to the DELAY, DUCK on the bass keyed from the kick. Each pass from the same
 * start: the full mix before the master chain; each track alone; each kit sound alone. The tracks' stems sum to the
 * mix; the kit's sounds sum to the kit's stem; the snare's stem carries its reverb (without the send it is drier),
 * and the kick's stem has none of it */
#define XS_FRAMES (GROOVE_BLOCK * 400u)
static float xs_out[6][XS_FRAMES];
enum { XS_MIX, XS_KIT, XS_BASS, XS_KICK, XS_SNARE, XS_HATS };

static void xs_pass(uint32_t which, int snare_send, float *out)
{
    uint32_t l0, at = 0, i, kits;
    fx_reset();
    kit_seed_reset();
    core_demo(&F_core);
    F_core.seq.want[SM_MUTE] |= 1u << TRK_KEYS;   /* (KEYS keeps its tremolo's phase in a static: the renderer forks) */
    project_set_base(&F_prj, TRK_KIT, 1, KP_SEND_B, snare_send ? 110 : 0);
    setp(TRK_BASS, PID_SEND_A, 90);
    core_set_insert(&F_core, TRK_BASS, 0, FX_DUCK);
    l0 = project_lane0(&F_prj, TRK_KIT);
    kits = 0x7FFu << l0;
    F_core.mix.no_master = 1;
    if (which != XS_MIX) {
        uint32_t t = which == XS_BASS ? TRK_BASS : TRK_KIT;
        F_core.mix.quiet = (uint16_t)(~(1u << t) & ((1u << GROOVE_TRACKS) - 1u));
        F_core.vp.nosend[0] = t == TRK_KIT ? 0u : kits;   /* (the kit in slot 1: lanes 12..22, the first word) */
        F_core.vp.quiet[0] = which == XS_KICK ? kits & ~(1u << l0) : which == XS_SNARE ? kits & ~(2u << l0)
                             : which == XS_HATS ? kits & (3u << l0) : 0u;   /* (HATS: every sound but the kick, snare) */
    }
    fx_play();
    while (at < XS_FRAMES) {
        F_core.mix.idle[0] = F_core.mix.idle[1] = 0;
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++)
            out[at + i] = L[i] + R[i];
        at += GROOVE_BLOCK;
    }
}

static float xs_diff(const float *a, const float *b, const float *c, const float *ref)   /* max |a + b (+ c) - ref| */
{
    float m = 0.0f;
    uint32_t i;
    for (i = 0; i < XS_FRAMES; i++) {
        float d = a[i] + b[i] + (c ? c[i] : 0.0f) - ref[i];
        d = d < 0.0f ? -d : d;
        m = d > m ? d : m;
    }
    return m;
}

static float xs_rms(const float *a, const float *b)
{
    double e = 0.0;
    uint32_t i;
    for (i = 0; i < XS_FRAMES; i++) {
        float d = a[i] - (b ? b[i] : 0.0f);
        e += (double)d * (double)d;
    }
    return (float)sqrt(e / XS_FRAMES);
}

static void t_export_stems(void)
{
    static float dry[XS_FRAMES], kick_dry[XS_FRAMES];
    uint32_t k;
    float mix_rms, d;
    for (k = 0; k < 6u; k++)
        xs_pass(k, 1, xs_out[k]);
    mix_rms = xs_rms(xs_out[XS_MIX], 0);
    d = xs_diff(xs_out[XS_KIT], xs_out[XS_BASS], 0, xs_out[XS_MIX]);
    printf("  mix: export stems: tracks' sum vs the mix %.2g (mix rms %.3f)", (double)d, (double)mix_rms);
    CHECK(mix_rms > 0.01f && d < 1e-4f);
    d = xs_diff(xs_out[XS_KICK], xs_out[XS_SNARE], xs_out[XS_HATS], xs_out[XS_KIT]);
    printf(", kit sounds' sum vs the kit %.2g", (double)d);
    CHECK(d < 1e-4f);
    xs_pass(XS_SNARE, 0, dry);        /* the snare's reverb is in its stem */
    xs_pass(XS_KICK, 0, kick_dry);
    printf(", snare stem with / without its send %.3f, kick stem %.2g\n", (double)xs_rms(xs_out[XS_SNARE], dry),
           (double)xs_rms(xs_out[XS_KICK], kick_dry));
    CHECK(xs_rms(xs_out[XS_SNARE], dry) > 0.002f && xs_rms(xs_out[XS_KICK], kick_dry) < 1e-6f);
    CHECK(xs_rms(xs_out[XS_BASS], 0) > 0.005f);
}

/* DUCK on a sustained track (the VA), keyed (its default) from kit 1's kick: low just after each kick, back up
 * between them */
static void t_duck(void)
{
    uint32_t b, kick, hit_blocks = 0, low_hits = 0, mid = 0, high_mid = 0;
    float beat;
    fx_reset();
    kick = project_lane0(&F_prj, TRK_KIT);
    project_set_insert(&F_prj, TRK_VA, 0, FX_DUCK);
    CHECK(project_base(&F_prj, TRK_VA, 0, PID_INS1 + 1u + DUCK_SOURCE) == 1 + (int)GROOVE_TRACKS);
    fx_trig(kick, 0, 110);
    fx_trig(kick, 4, 110);
    fx_trig(kick, 8, 110);
    fx_trig(kick, 12, 110);
    core_live(&F_core, TRK_VA, 0, 52, 100);
    fx_play();
    beat = 4.0f * fx_spp();
    for (b = 0; b < 344u; b++) {      /* 2 s: 4 kicks */
        float at = (float)(b * GROOVE_BLOCK), pos = at - (float)(uint32_t)(at / beat) * beat;
        mix_meter_reset(&F_core.mix);
        render(GROOVE_BLOCK);
        if (b < 4u)
            continue;
        if (pos < 520.0f) {                     /* up to 12 ms after a kick */
            hit_blocks++;
            low_hits += F_core.mix.ins_gmin[TRK_VA] < 0.6f;
        } else if (pos > 0.5f * beat && pos < 0.75f * beat) {   /* half way to the next */
            mid++;
            high_mid += F_core.mix.ins_gmin[TRK_VA] > 0.85f;
        }
    }
    CHECK(hit_blocks > 4u && low_hits * 10u >= hit_blocks * 7u && mid > 30u && high_mid * 10u >= mid * 9u);
}

/* the FX state through a save and a load: a project's bytes, read back */
static uint8_t grv_blob[sizeof(project_t)];
static project_t grv_p2;
static void t_save_load(void)
{
    uint32_t len, i;
    pattern_t *p;
    fx_reset();
    project_set_insert(&F_prj, TRK_KIT, 0, FX_CRUSH);
    setp(TRK_KIT, PID_INS1 + 1u + CR_BITS, 5);
    project_set_insert(&F_prj, TRK_KEYS, 1, FX_CHORUS);
    setp(TRK_KEYS, PID_SEND_B, 40);
    setp(TRK_KEYS, PID_PAN, -20);
    F_prj.fx.dly[DLY_TIME] = DLY_1_4;
    F_prj.fx.rev[REV_DECAY] = 77;
    F_prj.fx.mst[MST_CEIL] = -3;
    project_set_insert(&F_prj, GROOVE_TRACKS, 1, FX_TAPE);
    F_prj.fx.mins[1][1 + TAPE_WOW] = 66;
    F_prj.fx.pin_target = 3;
    p = fx_pat();
    p->sfx[5].len = 8, p->sfx[5].v[0] = 2, p->sfx[5].v[1] = 77, p->sfx[5].id = FXP_TAPESTOP + 1u;
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(grv_blob, &F_prj, len);
    memset(&grv_p2, 0x5A, sizeof grv_p2);
    CHECK(projfile_read(&grv_p2, grv_blob, len) == 0);
    CHECK(!memcmp(&grv_p2.fx, &F_prj.fx, sizeof F_prj.fx));
    for (i = 0; i < GROOVE_TRACKS; i++)
        CHECK(!memcmp(grv_p2.trk[i].p, F_prj.trk[i].p, sizeof F_prj.trk[i].p));
    CHECK(grv_p2.trk[TRK_KEYS].p[PID_INS2] == FX_CHORUS && grv_p2.fx.mins[1][0] == FX_TAPE);
    /* the lane, through the bank */
    F_prj = grv_p2;
    core_reload(&F_core);
    p = fx_pat();
    CHECK(p->sfx[5].id == FXP_TAPESTOP + 1u && p->sfx[5].len == 8u && p->sfx[5].v[1] == 77u
          && pattern_sfx_count(p) == 1u);
    CHECK(F_core.bufs != 0 && F_core.mix.buf != 0);   /* (a reload keeps the FX memory) */
}

/* REC on and playing: a punch-in held for 2 steps goes into the lane at its step; the next pass plays it back */
static void t_step_lane(void)
{
    pattern_t *p;
    float spp;
    uint32_t i, seen = 0, gone = 0;
    fx_reset();
    fx_trig(project_lane0(&F_prj, TRK_KIT), 0, 100);
    fx_trig(project_lane0(&F_prj, TRK_KIT) + 1u, 4, 100);
    fx_play();
    spp = fx_spp();
    core_pin_value(&F_core, FXP_STUTTER, 0, 4);   /* the knobs first: 1/16, DECAY 30 */
    core_pin_value(&F_core, FXP_STUTTER, 1, 30);
    render((uint32_t)(4.0f * spp));   /* (step 4 sounding) */
    core_punch(&F_core, FXP_STUTTER, 1, 1);
    render(GROOVE_BLOCK);
    CHECK(fxp_sounding(&F_core.mix.pin) >> FXP_STUTTER & 1u);
    CHECK(fx_pat()->sfx[4].v[0] == 4u && fx_pat()->sfx[4].v[1] == 30u);
    core_pin_value(&F_core, FXP_STUTTER, 2, -3);  /* PITCH turned while held: live, and what the entry ends on */
    CHECK(F_core.mix.pin.v[FXP_STUTTER][2] == -3);
    render((uint32_t)(2.0f * spp) - GROOVE_BLOCK);
    core_punch(&F_core, FXP_STUTTER, 0, 1);
    p = fx_pat();
    CHECK(p->sfx[4].id == FXP_STUTTER + 1u && p->sfx[4].len >= 7u && p->sfx[4].len <= 9u);
    CHECK(p->sfx[4].v[0] == 4u && p->sfx[4].v[1] == 30u && p->sfx[4].v[2] == 9u && p->sfx[4].v[3] == 100u);
    /* the knobs move on: the lane keeps what it recorded (playback engages with the entry's values) */
    core_pin_value(&F_core, FXP_STUTTER, 0, 0);
    core_pin_value(&F_core, FXP_STUTTER, 1, 90);
    core_pin_value(&F_core, FXP_STUTTER, 2, 7);
    render(ms(100));
    CHECK(!(fxp_sounding(&F_core.mix.pin) >> FXP_STUTTER & 1u));
    /* the next pass (24 steps from step 6): engaged on step 4, let go 2 steps later */
    for (i = 0; i < 24u * 8u; i++) {
        uint32_t st;
        render((uint32_t)(spp / 8.0f));
        st = F_core.seq.now_pstep % 16u;
        if (st == 5u && (fxp_sounding(&F_core.mix.pin) >> FXP_STUTTER & 1u)) {
            seen = 1;
            CHECK(F_core.mix.pin.v[FXP_STUTTER][0] == 4 && F_core.mix.pin.v[FXP_STUTTER][1] == 30
                  && F_core.mix.pin.v[FXP_STUTTER][2] == -3);
        }
        if (seen && st == 8u && !(fxp_sounding(&F_core.mix.pin) >> FXP_STUTTER & 1u))
            gone = 1;
    }
    CHECK(seen && gone);
    /* REC off: a punch-in plays but writes nothing; the lane clears */
    core_sfx_clear(&F_core);
    core_punch(&F_core, FXP_CRUSH, 1, 0);
    render(GROOVE_BLOCK);
    core_punch(&F_core, FXP_CRUSH, 0, 0);
    CHECK(pattern_sfx_count(fx_pat()) == 0u);
    /* packing keeps it */
    {
        static uint8_t pk[GROOVE_UNDO_BYTES], pk4[GROOVE_UNDO_BYTES];
        static pattern_t q;
        int n;
        p = fx_pat();
        p->sfx[63].len = 255, p->sfx[63].v[0] = 1, p->sfx[63].v[3] = 2, p->sfx[63].id = FXP_ROLL + 1u;
        n = pattern_pack(p, pk, sizeof pk);
        CHECK(n == pattern_packed_size(p) && pattern_unpack(&q, pk, (uint32_t)n) == 0);
        CHECK(q.sfx[63].id == FXP_ROLL + 1u && q.sfx[63].len == 255u && pattern_sfx_count(&q) == 1u);
        CHECK(q.sfx[63].v[0] == 1u && q.sfx[63].v[1] == 0u && q.sfx[63].v[3] == 2u);
        /* PATTERN_VERSION 2 (5 bytes an entry: step, id, len, two depths) migrates: STUTTER a 0.6 (1/16), b 0.5
         * (DECAY 50), PITCH and MIX at their defaults; a page 2 id there is refused */
        p->sfx[63].id = 0;
        p->sfx[10].len = 6, p->sfx[10].id = FXP_STUTTER + 1u;
        n = (int)fx_pattern_v5(p, pk, sizeof pk);
        CHECK(n > 0);
        n = (int)fx_pattern_v4(pk, (uint32_t)n, pk4);   /* (the old versions' 8-track bytes) */
        CHECK(n > 0);
        memcpy(pk, pk4, (size_t)n);
        pk[2] = 2u;
        pk[n - 7 + 3] = 153u, pk[n - 7 + 4] = 128u;   /* (the entry: its 3 bytes, then a, b) */
        pk[4] = (uint8_t)(n - 2), pk[5] = (uint8_t)((n - 2) >> 8);
        CHECK(pattern_unpack(&q, pk, (uint32_t)n - 2u) == 0);
        CHECK(q.sfx[10].id == FXP_STUTTER + 1u && q.sfx[10].len == 6u && q.sfx[10].v[0] == 4u && q.sfx[10].v[1] == 50u
              && q.sfx[10].v[2] == 12u && q.sfx[10].v[3] == 100u);
        pk[n - 7 + 1] = FXP_SCRATCH + 1u;
        CHECK(pattern_unpack(&q, pk, (uint32_t)n - 2u) == -1);
        /* .. a version 2 sweep: its DEPTH as the HP FILTER's CUTOFF (b 0.5: 1.09 kHz, raw 62), the rest defaults */
        pk[n - 7 + 1] = FXP_SWEEPHP + 1u;
        CHECK(pattern_unpack(&q, pk, (uint32_t)n - 2u) == 0);
        CHECK(q.sfx[10].id == FXP_SWEEPHP + 1u && q.sfx[10].v[0] >= 61u && q.sfx[10].v[0] <= 63u
              && q.sfx[10].v[1] == 20u && q.sfx[10].v[2] == 0u && q.sfx[10].v[3] == 100u);
        p->sfx[10].id = 0;
        /* PATTERN_VERSION 3 (the same 7 bytes): the old sweeps, HALF TIME, DOUBLE TIME and VOWEL migrate (LP: TIME
         * DEPTH 60 RESO 33 MODE -> CUTOFF 332 Hz (raw 27-28) RESO 33 DRIVE 0 MIX 100; HALF TIME: SIZE SPEED TONE MIX
         * -> SPEED TONE MIX; DOUBLE TIME: SIZE TONE MIX -> TONE MIX; VOWEL: its defaults); the rest stay */
        {
            static const uint8_t V3[5][4] = {{2, 60, 33, 1}, {1, 2, 40, 70}, {3, 30, 80, 0}, {2, 10, 90, 50},
                                             {4, 30, 9, 77}};
            static const uint8_t ID[5] = {FXP_SWEEPLP, FXP_HALFTIME, FXP_DOUBLE, FXP_VOWEL, FXP_STUTTER};
            uint8_t dv[FXP_NPAR];
            uint32_t j, k;
            for (j = 0; j < 5u; j++) {
                p->sfx[j * 3u].id = (uint8_t)(ID[j] + 1u), p->sfx[j * 3u].len = (uint8_t)(4u + j);
                for (k = 0; k < 4u; k++)
                    p->sfx[j * 3u].v[k] = V3[j][k];
            }
            n = (int)fx_pattern_v5(p, pk, sizeof pk);   /* (version 5's bytes as they were: values unchecked) */
            CHECK(n > 0 && pk[2] == 5u && PATTERN_VERSION == 13u);
            n = (int)fx_pattern_v4(pk, (uint32_t)n, pk4);
            CHECK(n > 0 && pk4[2] == 4u);
            memcpy(pk, pk4, (size_t)n);
            pk[2] = 3u;
            CHECK(pattern_unpack(&q, pk, (uint32_t)n) == 0);
            CHECK(q.sfx[0].v[0] >= 27u && q.sfx[0].v[0] <= 28u && q.sfx[0].v[1] == 33u && q.sfx[0].v[2] == 0u
                  && q.sfx[0].v[3] == 100u && q.sfx[0].len == 4u);
            CHECK(q.sfx[3].v[0] == 2u && q.sfx[3].v[1] == 40u && q.sfx[3].v[2] == 70u && q.sfx[3].v[3] == 0u);
            CHECK(q.sfx[6].v[0] == 30u && q.sfx[6].v[1] == 80u && q.sfx[6].v[2] == 0u && q.sfx[6].v[3] == 0u);
            fxp_defaults(FXP_VOWEL, dv);
            CHECK(!memcmp(q.sfx[9].v, dv, 4u) && q.sfx[9].id == FXP_VOWEL + 1u);
            CHECK(!memcmp(q.sfx[12].v, V3[4], 4u) && q.sfx[12].len == 8u);
            pk[2] = 4u;                   /* (this version's bytes stay as they are) */
            CHECK(pattern_unpack(&q, pk, (uint32_t)n) == 0 && !memcmp(q.sfx[3].v, V3[1], 3u));
            pattern_sfx_clear(p);
        }
    }
    project_pin_defaults(&F_prj);
}

/* the send punch-ins: DUB THROW sends the master into the DELAY bus (no track sends at all) and its feedback up; after
 * the release its tail rings on; ECHO OUT cuts the dry and the buses' input after its throw */
static void t_sends_pin(void)
{                                     /* (the MASTER the target: the send punch-ins' work is the tail's, mix.tl.ps) */
    uint32_t i;
    float sa;
    fx_reset();
    core_live(&F_core, TRK_KEYS, 0, 60, 110);
    render(ms(200));
    mix_meter_reset(&F_core.mix);
    render(ms(100));
    CHECK(F_core.mix.send_in[0] == 0.0f);
    core_punch(&F_core, FXP_THROW, 1, 0);
    render(ms(300));
    CHECK(F_core.mix.send_in[0] > 0.01f);
    CHECK(F_core.mix.tl.ps.wd > 0.9f && F_core.mix.tl.ps.fdbk == 80.0f);
    core_punch(&F_core, FXP_THROW, 0, 0);
    core_live(&F_core, TRK_KEYS, 0, 60, 0);
    render(ms(400));
    mix_meter_reset(&F_core.mix);
    render(ms(100));
    CHECK(F_core.mix.send_in[0] == 0.0f && F_core.mix.out_peak > 1e-3f);   /* the tail, nothing more going in */
    render(ms(2500));
    CHECK(!(fxp_sounding(&F_core.mix.pin) >> FXP_THROW & 1u) && F_core.mix.tl.ps.wd == 0.0f);
    /* ECHO OUT: the keys sending into the delay; after the throw (1/8) neither dry nor sends go on */
    setp(TRK_KEYS, PID_SEND_A, 100);
    core_live(&F_core, TRK_KEYS, 0, 64, 110);
    render(ms(300));
    core_punch(&F_core, FXP_ECHOOUT, 1, 0);
    render((uint32_t)(3.0f * fx_spp()));
    for (i = 0, sa = 0.0f; i < 20u; i++) {
        render(GROOVE_BLOCK);
        sa = fm_maxf(sa, fm_maxf(F_core.mix.tl.ps.bus, F_core.mix.tl.ps.dry));
    }
    CHECK(sa < 0.01f && F_core.mix.tl.ps.wd > 0.9f);
    core_punch(&F_core, FXP_ECHOOUT, 0, 0);
    render(ms(50));
    CHECK(F_core.mix.tl.ps.dry > 0.99f && F_core.mix.tl.ps.bus > 0.99f);
    core_live(&F_core, TRK_KEYS, 0, 64, 0);
}

/* the punch-ins on a track: the target track's buffer is the one that goes stereo, the master's untouched */
static void t_target(void)
{
    fx_reset();
    F_prj.fx.pin_target = 1u + TRK_KEYS;
    core_live(&F_core, TRK_KEYS, 0, 60, 110);
    render(ms(100));
    core_punch(&F_core, FXP_CHOP, 1, 0);
    render(ms(300));
    CHECK(fxp_sounding(&F_core.mix.pin) >> FXP_CHOP & 1u);
    core_punch(&F_core, FXP_CHOP, 0, 0);
    render(ms(100));
    CHECK(!(fxp_sounding(&F_core.mix.pin) >> FXP_CHOP & 1u));
}

/* the governor: an estimate over a core sheds released voices */
static void t_governor(void)
{
    uint32_t t;
    fx_reset();
    for (t = 0; t < 7u; t++) {
        project_set_insert(&F_prj, t, 0, FX_TAPE);
        project_set_insert(&F_prj, t, 1, FX_CHORUS);
    }
    F_prj.fx.mins[0][0] = FX_TAPE;
    for (t = 0; t < 4u; t++)
        core_live(&F_core, TRK_KEYS, 0, 50u + t, 100);
    render(ms(50));
    for (t = 0; t < 4u; t++)
        core_live(&F_core, TRK_KEYS, 0, 50u + t, 0);
    core_overload(&F_core);           /* the platform says the render ran long */
    render(ms(30));
    CHECK(F_core.vp.sheds > 0u && F_core.mix.total_pm > F_core.mix.fx_pm);
}

/* GATE on the grid in the machine: 4THS at 1/16 (SHAPE 0, SMOOTH 0) on a held VA note while playing: each beat's
 * first 16th is open, the three after it shut, at the seq's steps (the first block's first frame is step 0) */
static void t_gate_machine(void)
{
    uint32_t b, i, s;
    double on = 0.0, off = 0.0;
    float spp;
    fx_reset();
    project_set_insert(&F_prj, TRK_VA, 0, FX_GATE);
    setp(TRK_VA, PID_INS1 + 1u + GT_PATTERN, 3);
    setp(TRK_VA, PID_INS1 + 1u + GT_SHAPE, 0);
    setp(TRK_VA, PID_INS1 + 1u + GT_SMOOTH, 0);
    core_live(&F_core, TRK_VA, 0, 52, 100);
    fx_play();
    spp = fx_spp();
    for (b = 0; b < 300u; b++) {
        render(GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++) {
            float a = (float)(b * GROOVE_BLOCK + i), ph;
            float x = F_core.bufs->trk[TRK_VA][i];
            s = (uint32_t)(a / spp);
            ph = a / spp - (float)s;
            if (s < 4u || ph < 0.2f || ph > 0.8f)
                continue;
            if (s % 4u == 0u)
                on += (double)(x * x);
            else
                off += (double)(x * x) / 3.0;
        }
    }
    CHECK(on > 1.0 && off < on * 1e-3);
    printf("  mix: GATE 4THS on the seq's grid: open steps %.1f dB over the shut ones\n",
           10.0 * log10(on / (off + on * 1e-12)));
}

/* the six on tracks and the master while playing, an LFO on a value of each track's: finite, under the limiter's
 * ceiling, the FX counted */
static void t_new_inserts_playing(void)
{
    uint32_t kick, snare, b, i, bad = 0;
    float pk = 0.0f;
    fx_reset();
    kick = project_lane0(&F_prj, TRK_KIT);
    snare = kick + 1u;
    for (i = 0; i < 16u; i += 4u)
        fx_trig(kick, i, 110), fx_trig(snare, i + 2u, 90);
    project_set_insert(&F_prj, TRK_KIT, 0, FX_TRANSIENT);
    project_set_insert(&F_prj, TRK_KIT, 1, FX_SAMPLER);
    project_set_insert(&F_prj, TRK_VA, 0, FX_PHASER);
    project_set_insert(&F_prj, TRK_VA, 1, FX_GATE);
    project_set_insert(&F_prj, TRK_KEYS, 0, FX_RING);
    project_set_insert(&F_prj, TRK_KEYS, 1, FX_FUZZ);
    project_set_insert(&F_prj, GROOVE_TRACKS, 0, FX_PHASER);
    project_set_insert(&F_prj, GROOVE_TRACKS, 1, FX_FUZZ);
    F_prj.fx.mins[0][1 + PH_STEREO] = 60;
    F_prj.fx.mins[1][1 + FZ_MODE] = FZ_FOLD;
    setp(TRK_VA, PID_INS1 + 1u + PH_STEREO, 70);
    setp(TRK_VA, PID_INS2 + 1u + GT_MODE, GT_PAN);
    setp(TRK_KEYS, PID_INS1 + 1u + RM_KEY, 4);
    setp(TRK_KEYS, PID_INS2 + 1u + FZ_MODE, FZ_RECT);
    setp(TRK_KIT, PID_LFO1 + CH_DEST, PID_INS1 + 1u + TR_ATTACK);
    setp(TRK_KIT, PID_LFO1 + CH_DEPTH, 100);
    setp(TRK_KIT, PID_LFO1 + CH_RATE, 110);
    setp(TRK_VA, PID_LFO1 + CH_DEST, PID_INS1 + 1u + PH_CENTER);
    setp(TRK_VA, PID_LFO1 + CH_DEPTH, 100);
    setp(TRK_VA, PID_LFO2 + CH_DEST, PID_INS2 + 1u + GT_DEPTH);
    setp(TRK_VA, PID_LFO2 + CH_DEPTH, -100);
    setp(TRK_KEYS, PID_LFO1 + CH_DEST, PID_INS1 + 1u + RM_FINE);
    setp(TRK_KEYS, PID_LFO1 + CH_DEPTH, 100);
    setp(TRK_KEYS, PID_LFO2 + CH_DEST, PID_INS2 + 1u + FZ_DRIVE);
    setp(TRK_KEYS, PID_LFO2 + CH_DEPTH, 100);
    setp(TRK_KEYS, PID_LFO2 + CH_RATE, 120);
    core_live(&F_core, TRK_VA, 0, 45, 100);
    core_live(&F_core, TRK_KEYS, 0, 60, 100);
    fx_play();
    for (b = 0; b < 520u; b++) {      /* 3 s */
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++) {
            if (!(L[i] == L[i]) || !(R[i] == R[i]))
                bad++;
            pk = fm_maxf(pk, fm_maxf(fm_fabsf(L[i]), fm_fabsf(R[i])));
        }
    }
    CHECK(bad == 0u && pk > 0.05f && pk <= 1.0f && F_core.mix.fx_pm > 0u && F_core.seq.drops == 0u);
    printf("  mix: the six on 3 tracks and the master, LFOs on their values: peak %.3f, FX %u per mille\n", (double)pk,
           (unsigned)F_core.mix.fx_pm);
}


/* idle inserts in the machine (2026-12-01; 0.2.4's rule): r10's own project (the master's TAPE and CLIP, CLIP on the
 * kit, CLIP and DUCK on the bass keyed by the kit) costs nothing stopped from the load on (every slot starts asleep, the
 * master at rest after its first silent block); a bass note sounds at once and the FX cost comes back; 2 s after it
 * (the master TAPE's hiss faded by 1.5 s, then 0.25 s under -90 dBFS) it is all asleep again */
static void t_idle_inserts(void)
{
    float pk;
    fx_reset();
    F_prj.fx.mins[0][0] = FX_TAPE;
    F_prj.fx.mins[1][0] = FX_CLIP;
    project_set_insert(&F_prj, TRK_KIT, 0, FX_CLIP);
    project_set_insert(&F_prj, TRK_BASS, 0, FX_CLIP);
    project_set_insert(&F_prj, TRK_BASS, 1, FX_DUCK);
    setp(TRK_BASS, PID_INS2 + 1u + DUCK_SOURCE, 1);
    render(ms(30));
    CHECK(F_core.mix.fx_pm == 0u && !F_core.mix.mst.ran && fxi_asleep(&F_core.mix.mst.ins[0])
          && fxi_asleep(&F_core.mix.ins[TRK_BASS][0]) && fxi_asleep(&F_core.mix.ins[TRK_BASS][1]));
    printf("  mix: idle: stopped 30 ms after the load, FX %u per mille, total %u\n", (unsigned)F_core.mix.fx_pm,
           (unsigned)F_core.mix.total_pm);
    core_live(&F_core, TRK_BASS, 0, 40u, 100);
    pk = render(ms(60));
    CHECK(pk > 0.02f && F_core.mix.fx_pm > 0u && !fxi_asleep(&F_core.mix.ins[TRK_BASS][0])
          && !fxi_asleep(&F_core.mix.mst.ins[0]));
    core_live(&F_core, TRK_BASS, 0, 40u, 0);
    render(ms(2500));
    CHECK(F_core.mix.fx_pm == 0u && !F_core.mix.mst.ran && fxi_asleep(&F_core.mix.mst.ins[0])
          && fxi_asleep(&F_core.mix.ins[TRK_BASS][0]) && fxi_asleep(&F_core.mix.ins[TRK_BASS][1]));
    printf("  mix: idle: stopped 2.5 s after a note, FX %u per mille, total %u\n", (unsigned)F_core.mix.fx_pm,
           (unsigned)F_core.mix.total_pm);
}

/* the faders at rest (0.2.9): a track whose gains hold over the block takes the loops with no ramp and no faded
 * copy: the sum is the track times its gains to the bit (what the ramping loops give with a step of 0), the meter
 * its peak, the track's buffer left as its inserts made it; centred and panned mono, a CHORUS's stereo */
static void t_faders_rest(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t k, b, i;
    for (k = 0; k < 3u; k++) {
        const float *x = F_core.bufs->trk[TRK_VA], *y = k == 2u ? F_core.bufs->rt[TRK_VA] : x, *g;
        float pk = 0.0f;
        int same = 1;
        fx_reset();
        F_core.mix.no_master = 1;     /* (l, r: the sum itself) */
        if (k == 1u)
            setp(TRK_VA, PID_PAN, 20);
        if (k == 2u)
            project_set_insert(&F_prj, TRK_VA, 0, FX_CHORUS);
        core_live(&F_core, TRK_VA, 0, 57, 100);
        for (b = 0; b < 20u; b++)     /* (the first block ramps the gains up from rest) */
            core_render(&F_core, l, r, GROOVE_BLOCK);
        mix_meter_reset(&F_core.mix);
        core_render(&F_core, l, r, GROOVE_BLOCK);
        g = F_core.mix.g[TRK_VA];
        for (i = 0; i < GROOVE_BLOCK; i++) {
            same &= l[i] == x[i] * g[0] && r[i] == y[i] * g[1];
            pk = fm_maxf(pk, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
        }
        CHECK(same && pk > 0.01f && F_core.mix.trk_peak[TRK_VA] == pk);
        CHECK((k == 1u) == (g[0] != g[1]));
        /* the meters' level (0.2.16): never under the block's peak, 0 on a track that makes no sound; the note
         * let go, it falls MIX_METER_FALL a block (20 dB a second) to nothing, and rests there */
        CHECK(F_core.mix.trk_lvl[TRK_VA] >= pk && F_core.mix.trk_lvl[TRK_BASS] == 0.0f);
        if (!k) {
            float was;
            core_live(&F_core, TRK_VA, 0, 57, 0);
            for (b = 0; b < 400u; b++)    /* (2.3 s: the release, then the fall) */
                core_render(&F_core, l, r, GROOVE_BLOCK);
            was = F_core.mix.trk_lvl[TRK_VA];
            CHECK(was > 0.0f && was < pk * 0.1f);
            core_render(&F_core, l, r, GROOVE_BLOCK);
            CHECK(F_core.mix.trk_lvl[TRK_VA] <= was * MIX_METER_FALL + 1e-7f && F_core.mix.trk_lvl[TRK_VA] < was);
            for (b = 0; b < 1200u; b++)
                core_render(&F_core, l, r, GROOVE_BLOCK);
            CHECK(F_core.mix.trk_lvl[TRK_VA] == 0.0f);
        }
    }
}

/* a track with no lock and no LFO in play hands its slots their values straight from the project (0.2.9,
 * fxi_values): what the getter gives, for every type */
static float vget(const void *ctx, uint32_t pid) { return (float)((const int16_t *)ctx)[pid]; }
static void t_slot_values(void)
{
    static fxi_t a, b;
    int16_t v[1u + FXI_NPARAMS];
    uint32_t ty, i;
    fxi_init(&a, 0, 0);
    fxi_init(&b, 0, 0);
    for (ty = 0; ty <= FX_INSERT_COUNT; ty++) {   /* (and one past the last: NONE) */
        v[0] = (int16_t)(ty % (FX_INSERT_COUNT + 1u));
        for (i = 0; i < FXI_NPARAMS; i++)
            v[1u + i] = (int16_t)(3 + 7 * (int32_t)i - (int32_t)ty);
        fxi_control(&a, vget, v, 0);
        fxi_values(&b, v);
        CHECK(a.type == b.type && a.dirty == b.dirty && !memcmp(a.p, b.p, sizeof a.p));
    }
}

/* the sends a block behind (0.2.12, LOW LAT; core/mix.h mix_snd_t): what a block's faders send reaches the FX in the
 * next block (their input meter says when), nothing stale is run after a load, the buses fall asleep 0.5 s after
 * their input and return go quiet (their cost gone, the stash left alone) and wake with the next send */
static void t_sends_behind(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, k;
    fx_reset();
    CHECK(!F_core.mix.snd.pend && F_core.mix.idle[0] == MIX_SEND_IDLE && F_core.mix.idle[1] == MIX_SEND_IDLE);
    setp(TRK_VA, PID_SEND_A, 100);
    setp(TRK_VA, PID_SEND_B, 100);
    core_live(&F_core, TRK_VA, 0, 57, 100);
    core_render(&F_core, l, r, GROOVE_BLOCK);   /* the note's first block: sent, not yet run */
    CHECK(F_core.mix.snd.pend && F_core.mix.snd.sends == 1u && !F_core.mix.snd.wet);
    CHECK(F_core.mix.send_in[0] == 0.0f && F_core.mix.send_in[1] == 0.0f && F_core.mix.snd.pm == 0u);
    CHECK(F_core.mix.idle[0] == MIX_SEND_IDLE);
    core_render(&F_core, l, r, GROOVE_BLOCK);   /* the next: the FX had that block */
    CHECK(F_core.mix.send_in[0] > 1e-3f && F_core.mix.send_in[1] > 1e-3f && F_core.mix.idle[0] == 0u
          && F_core.mix.idle[1] == 0u && F_core.mix.snd.pm >= CT_FXD_COST_PM + CT_FXR_COST_PM);
    /* the three sets take turns: this block's is not the one the FX just ran on, nor the second group's */
    CHECK(F_core.mix.snd.is != F_core.mix.snd.iw[0] && F_core.mix.snd.is != F_core.mix.snd.iw[1]
          && F_core.mix.snd.iw[0] != F_core.mix.snd.iw[1]);
    core_live(&F_core, TRK_VA, 0, 57, 0);
    setp(TRK_VA, PID_SEND_A, 0);      /* (the DELAY's repeats aside: the REVERB's tail decides the sleep here) */
    for (b = 0, k = 0; b < 4000u && (F_core.mix.idle[0] < MIX_SEND_IDLE || F_core.mix.idle[1] < MIX_SEND_IDLE); b++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        k += F_core.mix.snd.wet != 0u;
    }
    CHECK(b > MIX_SEND_IDLE && b < 4000u && k > MIX_SEND_IDLE);   /* the tails rang out, then 0.5 s of silence */
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(!F_core.mix.snd.wet && F_core.mix.snd.pm == 0u && F_core.mix.fx_pm < CT_FXD_COST_PM);   /* asleep: free */
    mix_meter_reset(&F_core.mix);
    setp(TRK_VA, PID_SEND_A, 100);
    core_live(&F_core, TRK_VA, 0, 60, 100);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.mix.idle[0] == 0u && F_core.mix.idle[1] == 0u && F_core.mix.snd.wet == 3u
          && F_core.mix.send_in[0] > 1e-3f);                /* awake again, a block after the send */
    fx_reset();                       /* a load: nothing of the old project's is left to run */
    CHECK(!F_core.mix.snd.pend && !F_core.mix.snd.wet);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.mix.send_in[0] == 0.0f && F_core.mix.send_in[1] == 0.0f && F_core.mix.idle[0] == MIX_SEND_IDLE);
}

/* A punch-in never makes the signal louder, through the mix (0.3.8; docs/DESIGN.md § Punch-in and step FX; the
 * guard itself and all 32: unit suite fx). The starter beat with the master chain off (the output is the sum
 * itself), six that add or play recorded sound, each with the values that add the most: on the MASTER and on a
 * track (the bass, the other tracks muted: its sum is the output), from its key and from the step-FX lane, in both
 * CPU MODEs. Against the same render with no punch-in: no 16 frames of the output peak over the dry's highest of
 * the last 75 ms (STUTTER and ECHO FREEZE, which play old sound: since a block before the engage), and the level
 * while it is held is not over the dry's (0.5 dB: fx's tolerance for the average) */
#define GM_N (GROOVE_BLOCK * 300u)    /* 1.74 s */
#define GM_ON 90u                     /* the key: these blocks */
#define GM_OFF 240u
static float gm_d[2][GM_N], gm_o[2][GM_N];
static void gm_render(int power, uint32_t target, int id, const uint8_t *v, int lane, float out[2][GM_N])
{
    uint32_t b, i, t;
    fx_reset();
    core_demo(&F_core);
    /* a track's punch-ins: the sum before the master chain is the output. The MASTER's run with the chain (the
     * export's mask leaves both out), so the chain is made plain: its COMP out of the mix, every fader at a
     * quarter (the sum stays far under the LIMITER's ceiling: the same straight gain for both renders) */
    F_core.mix.no_master = target != 0u;
    if (!target) {
        F_prj.fx.mst[MST_CMIX] = 0;
        for (t = 0; t < GROOVE_TRACKS; t++)
            project_set_base(&F_prj, t, 0, PID_VOL, project_base(&F_prj, t, 0, PID_VOL) / 4);
    }
    F_core.cpu_mode = (uint8_t)(power ? CORE_CPU_POWER : CORE_CPU_LOWLAT);
    F_prj.fx.pin_target = (uint8_t)target;
    for (t = 0; target && t < GROOVE_TRACKS; t++)
        if (t + 1u != target && !(F_core.seq.want[SM_MUTE] >> t & 1u))   /* (the starter mutes four itself) */
            core_toggle_mute(&F_core, t);
    for (i = 0; id >= 0 && i < FXP_NPAR; i++)
        core_pin_value(&F_core, (uint32_t)id, i, FXP_PARAMS[id][i].min + (int32_t)v[i]);
    if (id >= 0 && lane)              /* steps 5 to 12 of the bar (a 16th is 5,515 frames at 120 BPM) */
        core_sfx_put(&F_core, 4, (uint32_t)id, 8u * SFX_LEN_UNIT, v);
    fx_play();
    for (b = 0; b < GM_N / GROOVE_BLOCK; b++) {
        if (id >= 0 && !lane && (b == GM_ON || b == GM_OFF))
            core_punch(&F_core, (uint32_t)id, b == GM_ON, 0);
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++)
            out[0][b * GROOVE_BLOCK + i] = L[i], out[1][b * GROOVE_BLOCK + i] = R[i];
    }
}
static void t_punch_guard_mix(void)
{
    /* OCTAVE UP, JET, ECHO FREEZE: every value at its top (FREEZE's SIZE 1/16); VOWEL: RESO at its top; BITCRUSH:
     * one bit; STUTTER */
    static const uint8_t ID[6] = {FXP_OCTUP, FXP_JET, FXP_FREEZE, FXP_VOWEL, FXP_CRUSH, FXP_STUTTER};
    uint32_t power, tg, k, lane, i, c, bad_n = 0, worked = 0;
    for (power = 0; power < 2u; power++)
        for (tg = 0; tg < 2u; tg++) {
            uint32_t target = tg ? 1u + TRK_BASS : 0u;
            gm_render((int)power, target, -1, 0, 0, gm_d);
            for (k = 0; k < 6u; k++)
                for (lane = 0; lane < 2u; lane++) {
                    uint8_t v[FXP_NPAR];
                    uint32_t on = lane ? 4u * 5514u - GROOVE_BLOCK : GM_ON * GROOVE_BLOCK;
                    uint32_t off = lane ? 12u * 5516u + 2u * GROOVE_BLOCK : GM_OFF * GROOVE_BLOCK;
                    uint32_t hold = ID[k] == FXP_STUTTER || ID[k] == FXP_FREEZE;   /* (they play old sound) */
                    float worst = -200.0f, eo = 0.0f, ed = 0.0f, lvl, diff = 0.0f;
                    fxp_defaults(ID[k], v);
                    for (i = 0; i < FXP_NPAR && k < 3u; i++)
                        v[i] = (uint8_t)(FXP_PARAMS[ID[k]][i].max - FXP_PARAMS[ID[k]][i].min);
                    if (ID[k] == FXP_VOWEL)
                        v[1] = 100u;
                    if (ID[k] == FXP_CRUSH || ID[k] == FXP_FREEZE)
                        v[0] = 0u;    /* (one bit; a 1/16 loop: it comes round while it is held) */
                    gm_render((int)power, target, ID[k], v, (int)lane, gm_o);
                    for (c = on / 16u; c < GM_N / 16u; c++) {
                        float q = 0.0f, rp = 0.0f, d;
                        uint32_t c0 = hold ? on / 16u - 16u : c > 207u ? c - 207u : 0u, j;
                        for (i = c * 16u; i < (c + 1u) * 16u; i++) {
                            q = fm_maxf(q, fm_maxf(fm_fabsf(gm_o[0][i]), fm_fabsf(gm_o[1][i])));
                            diff = fm_maxf(diff, fm_fabsf(gm_o[0][i] - gm_d[0][i]));
                            if (i > on + 4096u && i < off) {
                                eo += gm_o[0][i] * gm_o[0][i] + gm_o[1][i] * gm_o[1][i];
                                ed += gm_d[0][i] * gm_d[0][i] + gm_d[1][i] * gm_d[1][i];
                            }
                        }
                        for (j = c0 * 16u; j < (c + 1u) * 16u; j++)
                            rp = fm_maxf(rp, fm_maxf(fm_fabsf(gm_d[0][j]), fm_fabsf(gm_d[1][j])));
                        d = (q + 1e-9f) / (rp + 1e-9f);
                        worst = fm_maxf(worst, d);
                    }
                    lvl = fm_sqrtf((eo + 1e-12f) / (ed + 1e-12f));
                    worked += diff > 1e-3f;
                    if (worst > 1.0012f || lvl > 1.06f || ed < 1e-4f) {
                        printf("     guard in the mix: punch %u %s %s %s: peak x %.4f, level x %.4f of the dry (%g)\n",
                               (unsigned)ID[k], tg ? "on the bass" : "on the MASTER", lane ? "from the lane" : "from its key",
                               power ? "POWER" : "LOW LAT", (double)worst, (double)lvl, (double)ed);
                        bad_n++;
                    }
                }
        }
    CHECK(bad_n == 0u);
    CHECK(worked == 48u);             /* (every one of them changed the sound: none ran on silence) */
}

/* Measure the complete send + return path. The insert guard alone never sees
 * these returns. Leave the natural tail outside the held-key interval. */
static void t_send_levels(void)
{
    uint32_t id, i, c, power;
    for (power = 0; power < 2; power++) {
        gm_render((int)power, 0, -1, 0, 0, gm_d);
        for (id = FXP_THROW; id <= FXP_WASH; id++) {
            uint8_t v[FXP_NPAR];
            float ed = 0, eo = 0, pd = 0, po = 0, change = 0;
            fxp_defaults(id, v);
            gm_render((int)power, 0, (int)id, v, 0, gm_o);
            for (i = GM_ON * GROOVE_BLOCK + 4096; i < GM_OFF * GROOVE_BLOCK; i++)
                for (c = 0; c < 2; c++) {
                    float x = gm_d[c][i], y = gm_o[c][i];
                    pd = fm_maxf(pd, fm_fabsf(x)), po = fm_maxf(po, fm_fabsf(y));
                    ed += x * x, eo += y * y, change += (x - y) * (x - y);
                }
            printf("  mix: %s %s held RMS %.3f peak %.3f of dry\n", id == FXP_THROW ? "DUB" : "WASH",
                   power ? "POWER" : "LOW LAT", sqrt((double)eo / (double)ed), (double)(po / pd));
            CHECK(change > 0.01f * ed && ed > 0.0f);
            CHECK(eo <= ed && po <= pd);
        }
    }
}

/* A repeated KEYS figure leaves room between hits for a growing send return.
 * Check several seconds, including the release into silence. Zero SEND leaves
 * the notes alone. Use no other sends, so only this gesture feeds the buses. */
static void t_send_sustain(void)
{
    uint32_t power, id, pass, b, i;
    for (power = 0; power < 2u; power++)
        for (id = FXP_THROW; id <= FXP_WASH; id++) {
            double dry = 0;
            for (pass = 0; pass < 4u; pass++) {
                double energy = 0;
                float tail;
                fx_reset();
                F_core.cpu_mode = power ? CORE_CPU_POWER : CORE_CPU_LOWLAT;
                if (pass) {
                    if (pass != 2u)
                        core_pin_value(&F_core, id, 0, pass == 1u ? 0 : 100);
                    core_punch(&F_core, id, 1, 0);
                }
                CHECK(render(ms(80)) < 1e-6f);
                for (b = 0; b < 900u; b++) {
                    if (b % 60u == 0u || b % 60u == 30u)
                        core_live(&F_core, TRK_KEYS, 0, 60, b % 60u ? 0 : 110);
                    core_render(&F_core, L, R, GROOVE_BLOCK);
                    if (b > 120u)
                        for (i = 0; i < GROOVE_BLOCK; i++)
                            energy += (double)(L[i] * L[i] + R[i] * R[i]);
                }
                if (!pass)
                    dry = energy;
                if (pass <= 1u)
                    CHECK(energy == dry && dry > 0);
                else
                    CHECK(energy > 0.1 * dry && energy <= dry);
                if (pass)
                    core_punch(&F_core, id, 0, 0);
                render(ms(500));
                tail = render(ms(300));
                CHECK(pass <= 1u ? tail < 1e-6f : tail > 1e-4f);
                CHECK(F_core.mix.throw_gain == 1.0f && F_core.mix.throw_peak == 0.0f);
                CHECK(F_core.mix.throw_dry == 0.0f && F_core.mix.throw_sum == 0.0f);
                printf("  mix: %u power %u pass %u %.3f tail %.7f\n", id, power, pass, energy/dry, (double)tail);
            }
        }
}

/* THROW and WASH on a track must follow its fader and stay out of other stems.
 * Compare the whole mix with the same 22K KEYS phrase, including the returns. */
static void t_track_throws(void)
{
    uint32_t power, id, pass, b, i;
    for (power = 0; power < 2u; power++)
        for (id = FXP_THROW; id <= FXP_WASH; id++) {
            double dry = 0;
            float peak = 0.0f;
            for (pass = 0; pass < 5u; pass++) {
                double energy = 0;
                float pk = 0.0f;
                fx_reset();
                F_core.cpu_mode = power ? CORE_CPU_POWER : CORE_CPU_LOWLAT;
                F_prj.lofi.rate = 1;
                F_prj.fx.pin_target = TRK_KEYS + 1u;
                F_prj.fx.mst[MST_CMIX] = 0;
                setp(TRK_KEYS, PID_VOL, pass == 3u ? 0 : 25);
                if (pass == 4u) {
                    F_core.mix.quiet = 1u << TRK_KEYS;
                    F_core.mix.no_master = 1;
                }
                render(12u * GROOVE_BLOCK);
                if (pass) {
                    if (pass == 2u)
                        core_pin_value(&F_core, id, 0, 100);
                    core_punch(&F_core, id, 1, 0);
                }
                for (b = 0; b < 600u; b++) {
                    if (b % 30u == 0u)
                        core_live(&F_core, TRK_KEYS, 0, 60, b % 60u ? 0 : 110);
                    core_render(&F_core, L, R, GROOVE_BLOCK);
                    for (i = 0; i < GROOVE_BLOCK; i++) {
                        energy += (double)(L[i] * L[i] + R[i] * R[i]);
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(L[i]), fm_fabsf(R[i])));
                    }
                }
                if (!pass) {
                    dry = energy;
                    peak = pk;
                    CHECK(peak > 0.01f);
                } else if (pass <= 2u) {
                    CHECK(energy > 0.1 * dry && energy <= dry && pk <= peak);
                    core_punch(&F_core, id, 0, 0);
                    render(ms(500));
                    CHECK(render(ms(300)) > 1e-5f);
                } else {
                    CHECK(pk == 0.0f && F_core.mix.send_in[id - FXP_THROW] == 0.0f);
                }
            }
        }
}

void test_mix(void)
{
    t_track_throws();
    t_send_levels();
    t_send_sustain();
    t_punch_guard_mix();
    t_faders_rest();
    t_sends_behind();
    t_slot_values();
    t_idle_inserts();
    t_export_stems();
    t_insert_own_track();
    t_sends();
    t_limiter();
    t_duck();
    t_save_load();
    t_step_lane();
    t_sends_pin();
    t_target();
    t_governor();
    t_gate_machine();
    t_new_inserts_playing();
}
