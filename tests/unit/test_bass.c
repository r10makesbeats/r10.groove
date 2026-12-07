/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The BASS engine: it sounds in every style; every knob at both ends stays finite, denormal-free, audible and under
 * full scale, and the note ends after note-off; the pitch is within 5 cents from E1 to G3 in every style (and at the
 * knobs' extremes); DECAY lengthens the note and RELEASE the mute; note-off mutes without a click at any block size;
 * a legato note slides to its pitch. */
#include "t.h"
#include "voice/chain.h"
#include "engines/bass.h"
#include "groove.h"
#include "fastmath.h"

void test_bass(void);

typedef struct { int32_t p[128]; } bctx_t;

static int32_t bget(const void *c, uint32_t id) { return ((const bctx_t *)c)->p[id & 127u]; }

static void bdefaults(bctx_t *c)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < BASS_NPARAMS; i++)
        c->p[PID_ENGINE + i] = BASS_PARAMS[i].def;
}

static bass_line_t grv_tb_lines[4];
#define BCAP 88236u                   /* two seconds captured */
static float grv_tb_cap[BCAP];

typedef struct {
    float peak;
    uint32_t frames, t40;             /* until the voice ended; the first block 40 dB under the peak */
    int bad, ended;
} bstat_t;

static engine_note_t bnote(const bctx_t *c, uint8_t note, uint8_t vel)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 1, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = bget;
    n.getf = 0;
    n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = c->p[PID_AENV + CH_REL] ? params_phys(&CH_AENV[CH_REL], c->p[PID_AENV + CH_REL]) : 0.0f;   /* (a test's REL: raw, 0 none) */
    return n;
}

/* play a note, hold it for hold frames, release, and run until the voice ends (or max frames) */
static bstat_t brun(uint32_t *st, const bctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max)
{
    uint32_t f = 0, i, peak_at = 0;
    float b[GROOVE_CTL];
    engine_note_t n = bnote(c, note, vel);
    bstat_t s = {0.0f, 0, 0, 0, 0};
    BASS_OPS.note_on(st, &n);
    while (f < max) {
        int alive;
        float bp = 0.0f;
        if (f >= hold && f < hold + GROOVE_CTL)
            BASS_OPS.note_off(st);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        alive = BASS_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float x = b[i], a = fm_fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (f + i < BCAP)
                grv_tb_cap[f + i] = x;
            bp = fm_maxf(bp, a);
        }
        if (bp > s.peak) {
            s.peak = bp;
            peak_at = f;
            s.t40 = 0;
        } else if (!s.t40 && bp < s.peak * 0.01f && f > peak_at) {
            s.t40 = f;
        }
        f += GROOVE_CTL;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    for (i = f; i < BCAP; i++)
        grv_tb_cap[i] = 0.0f;
    if (!s.t40)
        s.t40 = f;
    s.frames = f;
    return s;
}

/* the period in the capture between a and a + len, by normalised autocorrelation near the expected lag, refined by
 * a parabola through the best lag and its neighbours */
static float bperiod(uint32_t a, uint32_t len, float expect)
{
    uint32_t lo = (uint32_t)(expect * 0.94f), hi = (uint32_t)(expect * 1.06f) + 1u, L, best = lo, i;
    float r[3], bv = -2.0f, ym, y0, yp, den;
    for (L = lo; L <= hi; L++) {
        float num = 0.0f, e0 = 0.0f, e1 = 0.0f, v;
        for (i = a; i < a + len; i++) {
            num += grv_tb_cap[i] * grv_tb_cap[i + L];
            e0 += grv_tb_cap[i] * grv_tb_cap[i];
            e1 += grv_tb_cap[i + L] * grv_tb_cap[i + L];
        }
        v = num * fm_rsqrtf(e0 * e1 + 1e-30f);
        if (v > bv) {
            bv = v;
            best = L;
        }
    }
    for (L = 0; L < 3u; L++) {
        float num = 0.0f, e0 = 0.0f, e1 = 0.0f;
        uint32_t lag = best - 1u + L;
        for (i = a; i < a + len; i++) {
            num += grv_tb_cap[i] * grv_tb_cap[i + lag];
            e0 += grv_tb_cap[i] * grv_tb_cap[i];
            e1 += grv_tb_cap[i + lag] * grv_tb_cap[i + lag];
        }
        r[L] = num * fm_rsqrtf(e0 * e1 + 1e-30f);
    }
    ym = r[0], y0 = r[1], yp = r[2];
    den = ym - 2.0f * y0 + yp;
    return (float)best + (den < 0.0f ? 0.5f * (ym - yp) / den : 0.0f);
}

/* note-off at frame hold (or never: hold past the end), rendered in chunks of blk frames, into cap */
#define BREL 24000u
static float grv_tb_rel[2][BREL];

static void brel(const bctx_t *c, uint8_t note, uint32_t hold, uint32_t blk, float *cap)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u], f = 0, i;
    float b[GROOVE_CTL * 4u];
    engine_note_t n = bnote(c, note, 127);
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
    BASS_OPS.note_on(st, &n);
    while (f < BREL) {
        uint32_t m = blk;
        if (f < hold && f + m > hold)
            m = hold - f;             /* (the pool splits a block at an event the same way) */
        if (f + m > BREL)
            m = BREL - f;
        if (f == hold)
            BASS_OPS.note_off(st);
        for (i = 0; i < m; i++)
            b[i] = 0.0f;
        BASS_OPS.render(st, b, m);
        for (i = 0; i < m; i++)
            cap[f + i] = b[i];
        f += m;
    }
}

static float cents(float ratio) { return 1200.0f * fm_log2f(ratio); }

static int bsane(const bstat_t *s) { return !s->bad && s->ended && s->peak > 0.005f && s->peak < 1.0f; }

void test_bass(void)
{
    bctx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u], style, note, i, k, fails = 0;
    float worst = 0.0f;

    /* silent without its memory, then four strings */
    bass_attach(0, 0);
    bdefaults(&c);
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
    {
        engine_note_t n = bnote(&c, 40, 100);
        float b[64] = {0};
        BASS_OPS.note_on(st, &n);
        CHECK(BASS_OPS.render(st, b, 64) == 0 && b[10] == 0.0f);
    }
    bass_attach(grv_tb_lines, sizeof grv_tb_lines);
    CHECK(bass_lines() == 4u);

    /* each style at its defaults: a real level, under full scale, it ends after note-off */
    for (style = 0; style < 3u; style++) {
        bstat_t s;
        bdefaults(&c);
        c.p[BASS_STYLE] = (int32_t)style;
        for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
            st[i] = 0;
        s = brun(st, &c, 33, 127, 22050, 44118u * 6u);
        CHECK(bsane(&s));
        CHECK(s.peak > 0.2f);
        if (!bsane(&s) || s.peak <= 0.2f)
            printf("  bass: style %u peak %g bad %d ended %d\n", (unsigned)style, (double)s.peak, s.bad, s.ended);
        s = brun(st, &c, 33, 20, 22050, 44118u * 6u);   /* soft: a rounder pluck (the chain sets the level) */
        CHECK(bsane(&s));
    }

    /* in tune: E1 (28) .. G3 (55), every style, within 5 cents (0.3..0.7 s in, past the attack) */
    for (style = 0; style < 3u; style++)
        for (note = 28; note <= 55; note++) {
            float want = 440.0f * fm_exp2f(((float)note - 69.0f) / 12.0f), per, err;
            bdefaults(&c);
            c.p[BASS_STYLE] = (int32_t)style;
            for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
                st[i] = 0;
            brun(st, &c, (uint8_t)note, 110, 88200u, 44118u);
            per = bperiod(13235u, 8000u, 44117.647f / want);
            err = cents(44117.647f / per / want);
            worst = fm_maxf(worst, fm_fabsf(err));
            if (fm_fabsf(err) > 5.0f) {
                fails++;
                printf("  bass: style %u note %u is %.2f cents out\n", (unsigned)style, (unsigned)note, (double)err);
            }
        }
    CHECK(fails == 0);
    /* and at the tone knobs' ends (the loop filter's phase delay moves most there) */
    fails = 0;
    for (k = 0; k < 4u; k++)
        for (note = 28; note <= 55; note += 9u) {
            float want = 440.0f * fm_exp2f(((float)note - 69.0f) / 12.0f), err;
            bdefaults(&c);
            c.p[BASS_BRIGHT] = k & 1u ? 100 : 0;
            c.p[BASS_MUTE] = k & 2u ? 100 : 0;
            for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
                st[i] = 0;
            brun(st, &c, (uint8_t)note, 127, 88200u, 44118u);
            err = cents(44117.647f / bperiod(k & 2u ? 4410u : 13235u, 6000u, 44117.647f / want) / want);
            worst = fm_maxf(worst, fm_fabsf(err));
            if (fm_fabsf(err) > 5.0f) {
                fails++;
                printf("  bass: BRIGHT/MUTE %u note %u is %.2f cents out\n", (unsigned)k, (unsigned)note,
                       (double)err);
            }
        }
    CHECK(fails == 0);
    printf("  bass: worst tuning error %.2f cents\n", (double)worst);

    /* every knob at both ends, low and high notes, every style: stable, audible, bounded, it ends */
    fails = 0;
    for (style = 0; style < 3u; style++)
        for (i = 1; i < BASS_NPARAMS; i++)
            for (k = 0; k < 4u; k++) {
                bstat_t s;
                bdefaults(&c);
                c.p[BASS_STYLE] = (int32_t)style;
                c.p[PID_ENGINE + i] = k & 1u ? BASS_PARAMS[i].max : BASS_PARAMS[i].min;
                for (note = 0; note < ENGINE_VOICE_BYTES / 4u; note++)
                    st[note] = 0;
                s = brun(st, &c, k & 2u ? 67 : 28, 127, 22050, 44118u * 16u);
                if (!bsane(&s)) {
                    fails++;
                    printf("  bass: style %u %s=%d note %d peak %g bad %d ended %d\n", (unsigned)style,
                           BASS_PARAMS[i].name, (int)c.p[PID_ENGINE + i], k & 2u ? 67 : 28, (double)s.peak, s.bad,
                           s.ended);
                }
            }
    CHECK(fails == 0);

    /* DECAY lengthens a held note; RELEASE lengthens the mute after note-off */
    {
        bstat_t a, b;
        bdefaults(&c);
        c.p[BASS_DECAY] = 0;
        for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
            st[i] = 0;
        a = brun(st, &c, 33, 127, 44118u * 20u, 44118u * 20u);
        c.p[BASS_DECAY] = 80;
        b = brun(st, &c, 33, 127, 44118u * 20u, 44118u * 20u);
        CHECK(b.t40 > a.t40 * 3u);
        if (b.t40 <= a.t40 * 3u)
            printf("  bass: DECAY 0 -> %u frames to -40 dB, 80 -> %u\n", (unsigned)a.t40, (unsigned)b.t40);
        c.p[BASS_DECAY] = BASS_PARAMS[BASS_DECAY].def;
        c.p[PID_AENV + CH_REL] = 1;   /* (0.5.0: the amp REL sets the mute: 1 ms, 20 s) */
        a = brun(st, &c, 33, 127, 11025, 44118u * 20u);
        c.p[PID_AENV + CH_REL] = 127;
        b = brun(st, &c, 33, 127, 11025, 44118u * 20u);
        CHECK(a.ended && b.ended && b.frames > a.frames + 4410u);
        if (!(a.ended && b.ended && b.frames > a.frames + 4410u))
            printf("  bass: REL 1 ms ends at %u, 20 s at %u\n", (unsigned)a.frames, (unsigned)b.frames);
        CHECK(a.frames < 11025u + 8820u); /* a short release mutes within 200 ms */
    }

    /* note-off mutes without a click: the release's difference from the same note held on moves smoothly (a step in
     * the loop gain or the loop filter at note-off writes a step into the line, and the pickup's velocity term makes
     * it a click: 0.14..0.48 a sample before the ramps), at note-off anywhere in the period, at the device's tick and
     * at a bigger and a ragged block */
    {
        static const uint32_t BLK[3] = {GROOVE_CTL, GROOVE_CTL * 4u, 23u};
        float worst = 0.0f;
        for (style = 0; style < 3u; style++)
            for (note = 28; note <= 40; note += 12u)
                for (k = 0; k < 3u; k++) {
                    uint32_t ph, j;
                    bdefaults(&c);
                    c.p[BASS_STYLE] = (int32_t)style;
                    brel(&c, (uint8_t)note, BREL, BLK[k], grv_tb_rel[1]);
                    for (ph = 0; ph < 8u; ph++) {
                        uint32_t hold = 17640u + ph * 131u;   /* 0.4 s in, across a period of E1 */
                        brel(&c, (uint8_t)note, hold, BLK[k], grv_tb_rel[0]);
                        for (j = hold - 1u; j < hold + 512u; j++) {
                            float d = (grv_tb_rel[0][j + 1u] - grv_tb_rel[1][j + 1u])
                                      - (grv_tb_rel[0][j] - grv_tb_rel[1][j]);
                            worst = fm_maxf(worst, fm_fabsf(d));
                        }
                    }
                }
        CHECK(worst < 0.03f);
        printf("  bass: note-off's worst step %.4f (a click above 0.03)\n", (double)worst);
    }

    /* legato with GLIDE: a second note on the held voice slides there without a new pluck */
    {
        engine_note_t n1, n2;
        float b[GROOVE_CTL], per;
        uint32_t f;
        bdefaults(&c);
        c.p[BASS_GLIDE] = 60;
        for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
            st[i] = 0;
        n1 = bnote(&c, 33, 110);
        n2 = bnote(&c, 40, 110);
        BASS_OPS.note_on(st, &n1);
        for (f = 0; f < 11025u; f += GROOVE_CTL) {
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            BASS_OPS.render(st, b, GROOVE_CTL);
        }
        BASS_OPS.note_on(st, &n2);    /* the same voice, still held: a slide */
        for (f = 0; f < BCAP; f += GROOVE_CTL) {
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            BASS_OPS.render(st, b, GROOVE_CTL);
            for (i = 0; i < GROOVE_CTL && f + i < BCAP; i++)
                grv_tb_cap[f + i] = b[i];
        }
        per = bperiod(22050u, 6000u, 44117.647f / 82.40689f);
        CHECK(fm_fabsf(cents(44117.647f / per / 82.40689f)) < 5.0f);
    }

    /* the control hook moves TONE under a held note: darker, smoothly, no step */
    {
        engine_note_t n1;
        float b[GROOVE_CTL], e_open = 0.0f, e_dark = 0.0f, jump = 0.0f, last = 0.0f;
        uint32_t f;
        bdefaults(&c);
        c.p[BASS_TONE] = 127;
        for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
            st[i] = 0;
        n1 = bnote(&c, 40, 110);
        BASS_OPS.note_on(st, &n1);
        for (f = 0; f < 44118u; f += GROOVE_CTL) {
            if (f == 22016u)
                c.p[BASS_TONE] = 0;   /* the knob turns: the hook reads it on the next tick */
            bass_control(st, &n1);
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            BASS_OPS.render(st, b, GROOVE_CTL);
            for (i = 1; i < GROOVE_CTL; i++) {
                float hp = b[i] - b[i - 1u];
                if (f >= 11025u && f < 22016u)
                    e_open += hp * hp;
                if (f >= 33075u)
                    e_dark += hp * hp;
            }
            jump = fm_maxf(jump, fm_fabsf(b[0] - last));
            last = b[GROOVE_CTL - 1u];
        }
        CHECK(e_dark < e_open * 0.5f);   /* the top went */
        CHECK(jump < 0.1f);               /* and nothing stepped */
    }

    /* the registry */
    bass_register();
    {
        param_sel_t sel = {ENG_BASS, 0, {0, 0}};
        CHECK(params_def(&sel, PID_ENGINE + BASS_STYLE) == &BASS_PARAMS[BASS_STYLE]);
    }
    bass_attach(0, 0);
}
