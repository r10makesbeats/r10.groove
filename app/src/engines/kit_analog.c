/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's ANALOG family (kit.h, engine.h DRUM_THUMP .. DRUM_WASH): circuit-style drums, written in our own float
 * code from the plain-word fit notes an MIT-licensed open-source project published for its own drum voices (NOTICE:
 * what each control does, measured: "one sine, a thump falling about 150 Hz over 15-20 ms, a ramp falling at its
 * rate, a fixed click ..."). Sound-alike, not ported: no code, table or sample of theirs is here.
 *
 * Eight loops: KICK (THUMP, BOOM, KNOCK, THUD), SNARE (SMACK), CLAP (HANDS), RIM (TOCK), BELL (CLANG), CLAVE (CLACK),
 * SHAKE (RATTLE) and METAL (TIGHT, LOOSE, WASH: six squares over noise). Each model's note-on maps its 8 knobs into its
 * loop's state; a loop reads only that state (no table in the render). Saturation (CLIP, DRIVE, DIRT) is always a
 * mix-in that is clean at 0. Levels: each note-on divides its parts' worst-case peaks into about 0.9, so every knob
 * combination stays under full scale (tests/unit/test_kit_families.c sweeps them). Flash code: see kit.c. */
#include "kit_voice.h"
#include "osc.h"

#define AN(m) ((m) - DRUM_ANALOG0)
#define S_ KIT_SILENT

static float wrap1(float ph) { return ph >= 1.0f ? ph - 1.0f : ph; }

const param_def_t KAN_TABLES[DRUM_FM0 - DRUM_ANALOG0][KIT_PARAMS] = {
    /* THUMP: TUNE the body, DECAY its T60, RAMP a sweep from above (up to +730 Hz), RTIME its fall, CLICK the beater,
     * NOISE a burst, HARM a second harmonic, CLIP a hard clip mixed in */
    {
        HZ("TUNE", 43, 30.0f, 120.0f), MS("DECAY", 61, 40.0f, 6000.0f), PCT("RAMP", 35),
        MS("RTIME", 50, 4.0f, 1400.0f), PCT("CLICK", 50), PCT("NOISE", 10), PCT("HARM", 10), PCT("CLIP", 0),
    },
    /* BOOM: a long-tail kick: TUNE, DECAY after HOLD (it swells in first), RAMP from above (up to +457 Hz), TICK a
     * spike, NOISE a burst above 1 kHz, DIRT coarser steps, DRIVE a hard clip mixed in */
    {
        HZ("TUNE", 60, 20.0f, 110.0f), MS("DECAY", 87, 55.0f, 7000.0f), PCT("RAMP", 35),
        MS("HOLD", 68, 1.0f, 2000.0f), PCT("TICK", 30), PCT("NOISE", 10), PCT("DIRT", 0), PCT("DRIVE", 0),
    },
    /* KNOCK: a second kick: a downward click, then one sine with a linear-sounding sweep; DAMP trades body for click,
     * DRIVE a clip mixed in, HPF a high-pass after it */
    {
        HZ("TUNE", 46, 35.0f, 140.0f), MS("DECAY", 62, 75.0f, 3000.0f), PCT("RAMP", 40),
        MS("RTIME", 37, 23.0f, 600.0f), PCT("DAMP", 20), PCT("CLICK", 45), PCT("DRIVE", 0),
        HZ("HPF", 17, 20.0f, 400.0f),
    },
    /* SMACK: TUNE the body sine, DECAY the wires, BDECAY the body, BUMP its strike bend, SNAP a held 2-7 kHz burst,
     * WIRES the ring-modulated noise, RING its carrier, CLIP */
    {
        HZW("TUNE", 83, 150.0f, 500.0f), MS("DECAY", 56, 40.0f, 1500.0f), MS("BDECAY", 59, 20.0f, 800.0f),
        STW("BUMP", 0, 24, 5), PCT("SNAP", 40), PCT("WIRES", 60), HZW("RING", 89, 3000.0f, 10000.0f), PCT("CLIP", 0),
    },
    /* HANDS: TUNE the room band, DECAY its tail, COUNT the hands, RATE their spacing, HARD the hands brightness, RICH
     * a hand's length, ROOM its level, RES its narrowness */
    {
        HZ("TUNE", 52, 550.0f, 3000.0f), MS("DECAY", 67, 40.0f, 2500.0f), INT("COUNT", 1, 8, 4),
        MS("RATE", 64, 3.0f, 40.0f), PCT("HARD", 50), MS("RICH", 59, 1.0f, 20.0f), PCT("ROOM", 55),
        QX("RES", 72, 2.0f, 14.0f),
    },
    /* TOCK: TUNE the tone (its level follows it), DECAY, RIM a held saw burst, RTUNE its pitch, RLEN its hold, TONE
     * its low-pass, BODY the tone, DRIVE odd harmonics mixed in */
    {
        HZ("TUNE", 45, 150.0f, 1500.0f), MS("DECAY", 35, 40.0f, 3800.0f), PCT("RIM", 60),
        HZ("RTUNE", 48, 200.0f, 2000.0f), MS("RLEN", 67, 1.0f, 30.0f), PCT("TONE", 50), PCT("BODY", 60),
        PCT("DRIVE", 0),
    },
    /* THUD: a tom: KNOCK's model tuned up */
    {
        HZ("TUNE", 41, 60.0f, 400.0f), MS("DECAY", 63, 75.0f, 5000.0f), PCT("RAMP", 40),
        MS("RTIME", 49, 23.0f, 600.0f), PCT("DAMP", 20), PCT("CLICK", 35), PCT("DRIVE", 0),
        HZ("HPF", 17, 20.0f, 400.0f),
    },
    /* CLANG: a pulse beating against a sine and a line: TUNE, DECAY, TONE the pulse's brightness, BODY the second
     * voice, DAMP how much sooner it and the line die, BUMP a strike bend, BEAT the second voice's detune, LINE its
     * level */
    {
        ST("TUNE", -12, 12, 0), MS("DECAY", 80, 9.0f, 3100.0f), PCT("TONE", 40), PCT("BODY", 60), PCT("DAMP", 30),
        PCT("BUMP", 20), PCT("BEAT", 50), PCT("LINE", 40),
    },
    /* CLACK: TUNE the sine, DECAY, DUAL a quieter first strike up to 15 ms earlier, HARD a harder strike, SECOND a
     * tone in opposite phase, RATIO its interval, CLICK a ms of noise, BEND a drop */
    {
        HZ("TUNE", 72, 800.0f, 4000.0f), MS("DECAY", 32, 30.0f, 2300.0f), PCT("DUAL", 0), PCT("HARD", 50),
        PCT("SECOND", 30), PCT("RATIO", 40), PCT("CLICK", 30), ST("BEND", 0, 12, 1),
    },
    /* RATTLE: TUNE the band, DECAY the shake's hold, ATTACK its rise, RETURN a second shake, GRAIN the grains, GLEN
     * their length, DAMP a low-pass, RES the band's Q */
    {
        HZ("TUNE", 77, 3000.0f, 15000.0f), MS("DECAY", 67, 10.0f, 400.0f), MS("ATTACK", 37, 0.5f, 220.0f),
        PCT("RETURN", 30), PCT("GRAIN", 60), MSW("GLEN", 60, 0.2f, 6.0f), PCT("DAMP", 20), QX("RES", 48, 0.5f, 5.0f),
    },
    /* TIGHT: six squares over noise: TUNE, DECAY a hold, GAP the fall after it, HPF and LPF, METAL squares against
     * noise, TICK the stick, RING a band at the top */
    {
        STW("TUNE", -12, 12, 0), MS("DECAY", 67, 1.0f, 300.0f), MS("GAP", 56, 10.0f, 800.0f),
        HZ("HPF", 98, 1500.0f, 9000.0f), HZW("LPF", 104, 3000.0f, 18000.0f), PCT("METAL", 60), PCT("TICK", 35),
        PCT("RING", 20),
    },
    /* LOOSE: the same, held about three times as long */
    {
        STW("TUNE", -12, 12, 0), MS("DECAY", 69, 10.0f, 2000.0f), MS("GAP", 78, 30.0f, 3000.0f),
        HZ("HPF", 85, 1500.0f, 9000.0f), HZW("LPF", 104, 3000.0f, 18000.0f), PCT("METAL", 60), PCT("TICK", 20),
        PCT("RING", 20),
    },
    /* WASH: a cymbal: TUNE the squares, DECAY, TOP the band above 5 kHz, TTUNE its centre, SIZE the body's high-pass,
     * RICH the lower squares, PEAK the band's Q, TDEC how much sooner the top dies */
    {
        ST("TUNE", -12, 12, 0), MS("DECAY", 72, 600.0f, 8000.0f), PCT("TOP", 55), HZW("TTUNE", 58, 5000.0f, 14000.0f),
        HZW("SIZE", 59, 380.0f, 1400.0f), PCT("RICH", 50), QX("PEAK", 45, 0.7f, 6.0f), PCT("TDEC", 45),
    },
};

/* ---------------------------------------------------------------- KICK --- */
typedef struct {
    float ph, inc, th, thd, rp, rk;   /* body phase and increment; the thump (an extra increment falling linearly by thd a
                                       * sample); the ramp (extra increment) and its decay */
    float c1, c2, ck1, ck2, clv;      /* the click: two exponentials whose difference is a pulse; their decays; level */
    float nb, nbk, nlp, nlc, nlv;     /* the noise burst: envelope, decay, its high-pass state and coefficient, level */
    float hp, hpc;                    /* a one-pole high-pass on the body (HPF; 0: none) */
    float drv, harm, q, te, sw, swk;  /* the clip's mix, the second harmonic, DIRT's step (0: none), the quiet tail
                                       * under DECAY, the swell (BOOM) and its rate */
    uint32_t hold;
} ak_t;
typedef char grv_ak_fits[sizeof(ak_t) <= KIT_U_BYTES ? 1 : -1];

static void ak_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    ak_t *s = (ak_t *)v->u.f;
    const float sr = v->sr;
    float hz = kit_kp(n, m, 0), sc, body = 1.0f, ck = 0.0f, nz = 0.0f;
    s->ph = 0.0f;
    s->inc = hz / sr;
    s->sw = 1.0f;
    v->k = kit_t60(kit_kp(n, m, 1), sr);
    if (m == DRUM_THUMP) {            /* a fixed thump of about 35 Hz gone in ~18 ms; RAMP up to +730 Hz (its cube) */
        float r = kit_kp(n, m, 2), cl = kit_kw(n, m, 4, 0.0f, 2.0f), h = kit_kp(n, m, 6);
        nz = kit_kp(n, m, 5);
        nz = 0.5f * (nz + nz * nz);
        s->th = 35.0f / sr;
        s->thd = s->th / (0.018f * sr);
        s->rp = 730.0f * r * r * r / sr;
        s->rk = kit_t60(kit_kp(n, m, 3), sr);
        s->ck1 = kit_tau(1.6f, sr), s->ck2 = kit_tau(0.35f, sr);
        ck = cl * 1.3f * hv;
        s->nbk = kit_t60(5.0f + 115.0f * kit_kp(n, m, 5), sr);
        s->harm = 0.5f * h * h;
        s->drv = kit_kp(n, m, 7);
        body = 1.0f + s->harm;
        s->te = 0.1f;                 /* (scaled below) */
    } else if (m == DRUM_BOOM) {      /* RAMP up to +457 Hz with a 38 ms constant; a 4 dB swell over ~20 ms; HOLD */
        float r = kit_kp(n, m, 2), d = kit_kp(n, m, 6);
        s->rp = 457.0f * r * r / sr;
        s->rk = kit_tau(38.0f, sr);
        s->ck1 = kit_tau(0.5f, sr), s->ck2 = kit_tau(0.1f, sr);
        ck = kit_kw(n, m, 4, 0.0f, 2.0f) * 1.7f * hv;
        nz = kit_kw(n, m, 5, 0.0f, 2.0f);
        s->nbk = kit_t60(70.0f, sr);
        s->q = d > 0.005f ? 0.004f * kit_pow(125.0f, d) : 0.0f;   /* three levels a side at the top */
        s->drv = kit_kp(n, m, 7);
        s->hold = (uint32_t)(kit_kp(n, m, 3) * 0.001f * sr);
        s->sw = 0.63f;
        s->swk = 1.0f - kit_tau(7.0f, sr);
    } else {                          /* KNOCK, THUD: a short downward click, one sine; DAMP: the body to half, the
                                       * click doubled */
        float r = kit_kp(n, m, 2), dm = kit_kp(n, m, 4), fc = kit_kp(n, m, 7);
        s->rp = 360.0f * r / sr;
        s->rk = kit_t60(kit_kp(n, m, 3), sr);
        s->ck1 = kit_tau(0.6f, sr), s->ck2 = kit_tau(0.12f, sr);
        ck = kit_kw(n, m, 5, 0.0f, 2.0f) * 1.4f * hv * (1.0f + dm);
        s->drv = kit_kp(n, m, 6);
        s->hpc = fc > 21.0f ? kit_lp1(fc, sr) : 0.0f;
    }
    s->c1 = s->c2 = 1.0f;
    s->nb = nz > 0.0f ? 1.0f : 0.0f;
    s->nlc = kit_lp1(1000.0f, sr);   /* the burst above 1 kHz */
    /* the worst-case peaks summed into 0.92: the body (x its harmonic), the click (its pulse peaks near 0.55 of
     * its level; a high-passed clipped body can overshoot, hence the drive's share), the burst (high-passed noise) */
    sc = 0.85f * g / (body * (1.0f + 0.35f * s->drv + (s->hpc > 0.0f ? 0.3f : 0.0f)) + 0.55f * ck + 0.6f * nz);
    v->env = sc * (m == DRUM_KNOCK || m == DRUM_THUD ? 1.0f - 0.5f * kit_kp(n, m, 4) : 1.0f);
    s->clv = -ck * sc;
    s->nlv = 0.4f * nz * sc;
    s->te *= sc;
}

static int ak_run(kit_voice_t *v, float *out, uint32_t n)
{
    ak_t *s = (ak_t *)v->u.f;
    float ph = s->ph, th = s->th, rp = s->rp, c1 = s->c1, c2 = s->c2, nb = s->nb, nlp = s->nlp, hp = s->hp;
    float te = s->te, sw = s->sw, env = v->env;
    const float inc = s->inc, thd = s->thd, rk = s->rk, ck1 = s->ck1, ck2 = s->ck2, clv = s->clv, nbk = s->nbk;
    const float nlc = s->nlc, nlv = s->nlv, hpc = s->hpc, drv = s->drv, harm = s->harm, q = s->q, swk = s->swk;
    const float k = v->k, tk = dsp_kpow(0.99935f, v->rsh), dg = 1.0f + 7.0f * drv, iq = q > 0.0f ? 1.0f / q : 0.0f;
    uint32_t hold = s->hold, r = v->rng, i;
    for (i = 0; i < n; i++) {
        float b;
        ph = wrap1(ph + inc + th + rp);
        th = th > thd ? th - thd : 0.0f;
        rp *= rk;
        b = dsp_sin01(ph);
        if (harm > 0.0f)
            b += harm * dsp_sin01(wrap1(ph + ph));
        if (drv > 0.0f)               /* CLIP / DRIVE before the envelope, as the circuit: a mix-in */
            b += drv * (fm_clampf(b * dg, -1.0f, 1.0f) - b);
        if (q > 0.0f)                 /* DIRT: coarser steps, before the envelope too */
            b = fm_floorf(b * iq + 0.5f) * q;
        if (hpc > 0.0f) {
            hp += hpc * (b - hp);
            b -= hp;
        }
        b *= env * sw + te;
        if (nb > 1e-5f) {
            float x = dsp_noise(&r);
            nlp += nlc * (x - nlp);
            b += (x - nlp) * nb * nlv;
            nb *= nbk;
        }
        out[i] += b + clv * (c1 - c2);
        c1 *= ck1;
        c2 *= ck2;
        sw += swk * (1.0f - sw);
        te *= tk;
        if (hold)
            hold--;
        else
            env *= k;
    }
    s->ph = ph, s->th = th, s->rp = fm_flush(rp), s->c1 = fm_flush(c1), s->c2 = fm_flush(c2);
    s->nb = fm_flush(nb), s->nlp = fm_flush(nlp), s->hp = fm_flush(hp), s->te = fm_flush(te), s->sw = sw;
    s->hold = hold;
    v->env = fm_flush(env);
    v->rng = r;
    return hold > 0 || env > S_ || te > S_ || nb * nlv > S_ || c1 * fm_fabsf(clv) > S_;
}

/* --------------------------------------------------------------- SNARE --- */
typedef struct {
    float ph, inc, be, bk, pe, pamt;  /* the body sine, its envelope and decay; BUMP's bend envelope and depth */
    float rph, rinc, hs, hc, wl;      /* the wires: the ring sine, the noise's high-pass state and coefficient, level */
    float se, sk, sl, drv;            /* SNAP: envelope, decay after its 15 ms hold, level; CLIP's mix */
    uint32_t scnt;
    dsp_bp_t bp;                      /* SNAP's 2-7 kHz band */
} as_t;
typedef char grv_as_fits[sizeof(as_t) <= KIT_U_BYTES ? 1 : -1];

static void as_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    as_t *s = (as_t *)v->u.f;
    const float sr = v->sr;
    float wires = kit_kp(n, m, 5), snap = kit_kw(n, m, 4, 0.0f, 2.0f) * hv, sc;
    s->inc = fm_minf(kit_kw(n, m, 0, 0.6f, 0.4f), 0.45f * sr) / sr;
    s->bk = kit_t60(kit_kp(n, m, 2), sr);
    s->pe = 1.0f;
    s->pamt = fm_minf(kit_exp2(kit_kw(n, m, 3, 0.5f, 1.0f) * (1.0f / 12.0f)) - 1.0f, 0.45f / s->inc - 1.0f);
    /* the wires' ring: past the old bottom it falls to ~40 Hz, where it flutters the noise rather than shifting it */
    s->rinc = fm_minf(kit_kw(n, m, 6, 3.5f, 0.3f), 0.45f * sr) / sr;
    s->hc = kit_lp1(800.0f, sr);
    s->scnt = (uint32_t)(0.015f * sr);
    s->sk = kit_t60(40.0f, sr);
    s->se = 1.0f;
    kit_bp_set(&s->bp, 4000.0f, 0.8f, sr);
    s->drv = kit_kp(n, m, 7);
    sc = 0.72f * g / (0.5f + 0.8f * wires + 0.9f * snap);
    s->be = 0.5f * sc;
    s->wl = 0.6f * wires;
    s->sl = 1.1f * snap * sc;
    v->env = sc;
    v->k = kit_t60(kit_kp(n, m, 1), sr);
}

static int as_run(kit_voice_t *v, float *out, uint32_t n)
{
    as_t *s = (as_t *)v->u.f;
    float ph = s->ph, be = s->be, pe = s->pe, rph = s->rph, hs = s->hs, se = s->se, env = v->env;
    const float inc = s->inc, bk = s->bk, pamt = s->pamt, rinc = s->rinc, hc = s->hc, wl = s->wl, sk = s->sk;
    const float sl = s->sl, drv = s->drv, dg = 1.0f + 6.0f * drv, k = v->k, pk = dsp_kpow(0.99717f, v->rsh);
    uint32_t r = v->rng, scnt = s->scnt, i;
    for (i = 0; i < n; i++) {
        float x = dsp_noise(&r), h, y;
        ph = wrap1(ph + inc * (1.0f + pamt * pe));
        rph = wrap1(rph + rinc);
        hs += hc * (x - hs);
        h = x - hs;
        y = dsp_sin01(ph) * be + h * dsp_sin01(rph) * wl * env + dsp_bp(&s->bp, x) * se * sl;
        if (drv > 0.0f)
            y += drv * (fm_clampf(y * dg, -0.9f, 0.9f) - y);
        out[i] += y;
        be *= bk;
        pe *= pk;
        env *= k;
        if (scnt)
            scnt--;
        else
            se *= sk;
    }
    dsp_bp_flush(&s->bp);
    s->ph = ph, s->be = fm_flush(be), s->pe = fm_flush(pe), s->rph = rph, s->hs = fm_flush(hs), s->se = fm_flush(se);
    s->scnt = scnt;
    v->env = fm_flush(env);
    v->rng = r;
    return env * wl > S_ || be > S_ || se * sl > S_ || scnt > 0;
}

/* ---------------------------------------------------------------- CLAP --- */
typedef struct {
    dsp_bp_t hb, rb;                  /* the hands' band (0.9-4 kHz by HARD), the room's narrow band */
    float be, bk, gh, gr, spc;        /* a hand's envelope and decay, the hands' and the room's gains, spacing */
    uint32_t cnt;                     /* samples to the next hand (aux: hands left) */
} ac_t;
typedef char grv_ac_fits[sizeof(ac_t) <= KIT_U_BYTES ? 1 : -1];

static void ac_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    ac_t *s = (ac_t *)v->u.f;
    const float sr = v->sr;
    float hz = kit_kp(n, m, 0), q = kit_kp(n, m, 7), hard = kit_kw(n, m, 4, 0.8f, 0.8f), room = kit_kp(n, m, 6);
    float hh = 900.0f * kit_pow(4.4f, hard), hq = 0.5f + 1.5f * hard;   /* (275 Hz thuds .. 12 kHz hiss) */
    int32_t cnt = kit_raw(n, 2);
    kit_bp_set(&s->hb, hh, hq, sr);
    kit_bp_set(&s->rb, hz, q, sr);
    s->gh = g * 0.34f * (0.75f + 0.25f * hv) * kit_bp_gain(hh, hq, sr) / (1.0f + 0.5f * room);
    s->gr = g * 0.22f * room * kit_bp_gain(hz, q, sr) * 0.7f / (1.0f + 0.5f * room);
    s->bk = kit_tau(kit_kp(n, m, 5), sr);
    s->spc = kit_kp(n, m, 3) * 0.001f * sr;
    s->cnt = 0;
    s->be = 0.0f;
    v->aux = (uint8_t)(cnt < 1 ? 1 : cnt > 8 ? 8 : cnt);
    v->env = 0.0f;                    /* the room's tail starts at the last hand */
    v->k = kit_t60(kit_kp(n, m, 1), sr);
}

static int ac_run(kit_voice_t *v, float *out, uint32_t n)
{
    ac_t *s = (ac_t *)v->u.f;
    float be = s->be, env = v->env;
    const float bk = s->bk, gh = s->gh, gr = s->gr, k = v->k;
    uint32_t cnt = s->cnt, r = v->rng, i;
    for (i = 0; i < n; i++) {
        float x;
        if (v->aux && cnt == 0) {     /* a hand: each a little different, a little early or late */
            v->aux--;
            be = 0.75f + 0.25f * dsp_rand01(&r);
            cnt = (uint32_t)(s->spc * (0.8f + 0.4f * dsp_rand01(&r))) + 1u;
            if (!v->aux)
                env = 1.0f;
        }
        if (cnt)
            cnt--;
        x = dsp_noise(&r);
        out[i] += dsp_bp(&s->hb, x) * be * gh + dsp_bp(&s->rb, x * (0.6f * be + env)) * gr;
        be *= bk;
        env *= k;
    }
    dsp_bp_flush(&s->hb);
    dsp_bp_flush(&s->rb);
    s->be = fm_flush(be);
    s->cnt = cnt;
    v->env = fm_flush(env);
    v->rng = r;
    return v->aux || env > S_ || be > S_;
}

/* ----------------------------------------------------------------- RIM --- */
typedef struct {
    float ph, inc;                    /* the tone */
    float sp, si, sinv;               /* the rim: a saw (polyBLEP), its increment and 1 / increment */
    float lp, lc, re, rk, rl, drv;    /* TONE's low-pass on it; its envelope, decay after RLEN, level; DRIVE */
    uint32_t cnt;
} ar_t;
typedef char grv_ar_fits[sizeof(ar_t) <= KIT_U_BYTES ? 1 : -1];

static void ar_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    ar_t *s = (ar_t *)v->u.f;
    const float sr = v->sr;
    float hz = kit_kp(n, m, 0), rim = kit_kp(n, m, 2) * hv, body = kit_kp(n, m, 6), sc, rhz;
    body *= 0.5f + 0.5f * fm_minf(hz * (1.0f / 700.0f), 1.0f);   /* the tone's level follows its pitch */
    s->inc = hz / sr;
    rhz = fm_minf(kit_kp(n, m, 3), 0.4f * sr);
    s->si = rhz / sr;
    s->sinv = 1.0f / s->si;
    s->sp = 0.37f;                    /* (a free-running saw caught mid-cycle) */
    s->lc = kit_lp1(1000.0f * kit_pow(14.0f, kit_kw(n, m, 5, 1.0f, 0.0f)), sr);
    s->cnt = (uint32_t)(kit_kp(n, m, 4) * 0.001f * sr);
    s->rk = kit_tau(4.0f, sr);
    s->re = 1.0f;
    s->drv = kit_kp(n, m, 7);
    sc = 0.85f * g / (0.05f + body + 0.9f * rim);
    s->rl = 0.9f * rim * sc;
    v->env = (0.05f + body) * sc;
    v->k = kit_t60(kit_kp(n, m, 1), sr);
}

static int ar_run(kit_voice_t *v, float *out, uint32_t n)
{
    ar_t *s = (ar_t *)v->u.f;
    float ph = s->ph, sp = s->sp, lp = s->lp, re = s->re, env = v->env;
    const float inc = s->inc, si = s->si, sinv = s->sinv, lc = s->lc, rk = s->rk, rl = s->rl, k = v->k;
    const float kd = 8.0f * s->drv, drv = s->drv;
    uint32_t cnt = s->cnt, i;
    for (i = 0; i < n; i++) {
        float y = dsp_sin01(ph) * env;
        ph = wrap1(ph + inc);
        if (re > 1e-5f) {
            float saw = 2.0f * sp - 1.0f - osc_blep(sp, si, sinv);
            sp = osc_wrap(sp + si);
            lp += lc * (saw - lp);
            y += lp * re * rl;
            if (cnt)
                cnt--;
            else
                re *= rk;
        }
        if (drv > 0.0f)               /* odd harmonics: a symmetric shaper (its peak held under 0.86), mixed in */
            y += drv * (0.86f * (1.0f + kd) * y / (1.0f + kd * fm_fabsf(y)) - y);
        out[i] += y;
        env *= k;
    }
    s->ph = ph, s->sp = sp, s->lp = fm_flush(lp), s->re = fm_flush(re);
    s->cnt = cnt;
    v->env = fm_flush(env);
    return env > S_ || re * rl > S_;
}

/* ---------------------------------------------------------------- BELL --- */
typedef struct {
    float p1, i1, dt1;                /* the pulse: phase, increment, 1 / increment (polyBLEP) */
    float p2, i2, p3, i3;             /* the second voice and the line (sines) */
    float lp, lc;                     /* TONE: the pulse's low-pass */
    float e2, k2, e3, k3, pe, pamt;   /* the second voice's and the line's envelopes and decays; BUMP's bend */
} ab_t;
typedef char grv_ab_fits[sizeof(ab_t) <= KIT_U_BYTES ? 1 : -1];

static void ab_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    ab_t *s = (ab_t *)v->u.f;
    const float sr = v->sr;
    float f = 1117.0f * kit_exp2(kit_kp(n, m, 0) * (1.0f / 12.0f)), dec = kit_kp(n, m, 1);
    float body = kit_kw(n, m, 3, 0.0f, 2.0f), damp = kit_kw(n, m, 4, 2.0f, 0.12f), line = kit_kw(n, m, 7, 0.0f, 2.0f), sc;
    s->i1 = fm_minf(f, 0.45f * sr) / sr;
    s->dt1 = 1.0f / s->i1;
    /* BEAT past its old ends: the second voice leaves the unison for a fifth under to a fourth over (a clang) */
    s->i2 = fm_minf(s->i1 * (0.88f + 0.115f * kit_kw(n, m, 6, 3.0f, 3.0f)), 0.45f);
    s->i3 = fm_minf(s->i1 * 1.568f, 0.45f);
    s->p1 = 0.0f;
    s->lc = kit_lp1(1500.0f * kit_pow(9.33f, kit_kp(n, m, 2)), sr);
    s->pe = 1.0f;
    s->pamt = 0.5f * kit_kw(n, m, 5, 1.0f, 2.0f) * hv;   /* a fifth (x1.5) at the old top, under 0 a rise */
    s->pamt = fm_clampf(s->pamt, -0.9f, 0.45f / fm_maxf(s->i1, fm_maxf(s->i2, s->i3)) - 1.0f);   /* (under 0.45) */
    sc = 0.9f * g / (1.0f + body + 0.6f * line);
    v->env = sc;
    s->e2 = body * sc;
    s->e3 = 0.6f * line * sc;
    v->k = kit_t60(dec, sr);
    s->k2 = kit_t60(dec * (1.0f - 0.85f * damp), sr);
    s->k3 = kit_t60(dec * (1.0f - 0.85f * damp) * 0.7f, sr);
}

static int ab_run(kit_voice_t *v, float *out, uint32_t n)
{
    ab_t *s = (ab_t *)v->u.f;
    float p1 = s->p1, p2 = s->p2, p3 = s->p3, lp = s->lp, e2 = s->e2, e3 = s->e3, pe = s->pe, env = v->env;
    const float i1 = s->i1, i2 = s->i2, i3 = s->i3, dt1 = s->dt1, lc = s->lc, k2 = s->k2, k3 = s->k3, pamt = s->pamt;
    const float k = v->k, pk = dsp_kpow(0.99774f, v->rsh);   /* BUMP: a 10 ms bend */
    uint32_t i;
    for (i = 0; i < n; i++) {
        float mlt = 1.0f + pamt * pe, inc = i1 * mlt, inv = pe > 1e-3f ? dt1 / mlt : dt1, sq;
        sq = (p1 < 0.5f ? 1.0f : -1.0f) + osc_blep(p1, inc, inv) - osc_blep(osc_wrap(p1 + 0.5f), inc, inv);
        p1 = osc_wrap(p1 + inc);
        p2 = wrap1(p2 + i2 * mlt);
        p3 = wrap1(p3 + i3 * mlt);
        lp += lc * (sq - lp);
        out[i] += lp * env + dsp_sin01(p2) * e2 + dsp_sin01(p3) * e3;
        env *= k;
        e2 *= k2;
        e3 *= k3;
        pe *= pk;
    }
    s->p1 = p1, s->p2 = p2, s->p3 = p3, s->lp = fm_flush(lp), s->e2 = fm_flush(e2), s->e3 = fm_flush(e3);
    s->pe = fm_flush(pe);
    v->env = fm_flush(env);
    return env > S_ || e2 > S_ || e3 > S_;
}

/* --------------------------------------------------------------- CLAVE --- */
typedef struct {
    float ph, inc, ph2, inc2, e2, k2; /* the tone, the second tone (opposite phase), its envelope and decay */
    float pe, pamt;                   /* BEND: the strike's drop */
    float ce, cl, hs;                 /* CLICK: about 1 ms of noise above 3 kHz */
    float full, sec;                  /* the main strike's level, and the second tone's, added once DUAL's wait ends */
    uint32_t cnt;
} al_t;
typedef char grv_al_fits[sizeof(al_t) <= KIT_U_BYTES ? 1 : -1];

static void al_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    al_t *s = (al_t *)v->u.f;
    const float sr = v->sr;
    float hz = kit_kp(n, m, 0), dec = kit_kp(n, m, 1), dual = kit_kp(n, m, 2), hard = kit_kw(n, m, 3, 0.0f, 2.0f) * hv;
    float sec = kit_kp(n, m, 4), ratio = 1.25f + 2.25f * kit_kw(n, m, 5, 0.4f, 1.0f), full, x;
    s->inc = fm_minf(hz, 0.4f * sr) / sr;
    s->inc2 = fm_minf(hz * ratio, 0.45f * sr) / sr;
    s->pamt = kit_exp2(kit_kp(n, m, 7) * (1.0f / 12.0f)) - 1.0f;
    s->pe = 1.0f;
    s->ce = 1.0f;
    s->cl = (0.3f * kit_kw(n, m, 6, 0.0f, 3.0f) + 0.25f * hard) * g;
    full = g * 0.45f * (1.0f + 0.3f * hard) / ((dual > 0.005f ? 1.4f : 1.0f) * (1.0f + 0.7f * sec) + 0.6f * s->cl);
    x = full * (1.0f + 0.7f * sec) * 1.3f + 1.2f * s->cl;   /* the worst case (HARD and CLICK past their old tops) */
    if (x > 0.95f * g) {              /* (only those: no registered setting gets here) */
        full *= 0.95f * g / x;
        s->cl *= 0.95f * g / x;
    }
    s->sec = -0.7f * sec * full;
    v->k = kit_t60(dec, sr);
    s->k2 = kit_t60(dec * 0.7f, sr);
    if (dual > 0.005f) {              /* a first strike 8 dB under the main one, up to 15 ms before it */
        s->cnt = (uint32_t)(dual * 0.015f * sr) + 1u;
        s->full = full;
        v->env = 0.4f * full;
        s->e2 = 0.4f * s->sec;
    } else {
        v->env = full;
        s->e2 = s->sec;
    }
}

static int al_run(kit_voice_t *v, float *out, uint32_t n)
{
    al_t *s = (al_t *)v->u.f;
    float ph = s->ph, ph2 = s->ph2, e2 = s->e2, pe = s->pe, ce = s->ce, hs = s->hs, env = v->env;
    const float inc = s->inc, inc2 = s->inc2, k2 = s->k2, pamt = s->pamt, cl = s->cl, k = v->k;
    const float pk = dsp_kpow(0.99434f, v->rsh), ck = dsp_kpow(0.9775f, v->rsh), hc = dsp_c1(0.35f, v->rsh);
    uint32_t cnt = s->cnt, r = v->rng, i;
    for (i = 0; i < n; i++) {
        float mlt = 1.0f + pamt * pe, y;
        if (cnt && --cnt == 0) {      /* the main strike */
            env += s->full;
            e2 += s->sec;
            ce = 1.0f;
        }
        ph = wrap1(ph + inc * mlt);
        ph2 = wrap1(ph2 + inc2 * mlt);
        y = dsp_sin01(ph) * env + dsp_sin01(ph2) * e2;
        if (ce > 1e-4f) {
            float x = dsp_noise(&r);
            hs += hc * (x - hs);
            y += (x - hs) * ce * cl;
            ce *= ck;
        }
        out[i] += y;
        env *= k;
        e2 *= k2;
        pe *= pk;
    }
    s->ph = ph, s->ph2 = ph2, s->e2 = fm_flush(e2), s->pe = fm_flush(pe), s->ce = fm_flush(ce), s->hs = fm_flush(hs);
    s->cnt = cnt;
    v->env = fm_flush(env);
    v->rng = r;
    return cnt > 0 || env > S_ || fm_fabsf(e2) > S_;
}

/* --------------------------------------------------------------- SHAKE --- */
typedef struct {
    dsp_bp_t bp;                      /* the band */
    float ae, ak;                     /* ATTACK: the amplitude is (1 - ae) */
    float bead, bk, gp, gr;           /* a grain: its envelope and decay; the chance a sample starts one; GRAIN's mix */
    float lp, lc, re, rk, rl;         /* DAMP's low-pass; RETURN: the second shake's envelope, decay, level */
    uint32_t cnt, cnt2;               /* the shake's hold (DECAY), samples to the return */
} ash_t;
typedef char grv_ash_fits[sizeof(ash_t) <= KIT_U_BYTES ? 1 : -1];

static void ash_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    ash_t *s = (ash_t *)v->u.f;
    const float sr = v->sr;
    float hz = kit_kp(n, m, 0), sus = kit_kp(n, m, 1), q = kit_kp(n, m, 7), ret = kit_kp(n, m, 3);
    kit_bp_set(&s->bp, hz, q, sr);
    s->ae = 1.0f;
    s->ak = kit_tau(kit_kp(n, m, 2) * 0.3f, sr);
    float gw = kit_kw(n, m, 4, 0.0f, 1.5f), gl = kit_kw(n, m, 5, 0.5f, 0.6f), sparse = fm_maxf(gw - 1.0f, 0.0f);
    s->gr = gw > 1.0f ? 0.97f : gw;   /* (sparse grains over a trace of the noise: never quite silent) */
    /* about two grains a grain's length: a flicker (GRAIN past full: fewer, a crackle, at least 30 a second) */
    s->gp = 2.0f / (gl * 0.001f * sr);
    if (sparse > 0.0f)
        s->gp = fm_maxf(s->gp / (1.0f + 40.0f * sparse), 30.0f / sr);
    s->bk = kit_tau(gl, sr);
    s->lc = kit_lp1(18000.0f * kit_pow(0.11f, kit_kp(n, m, 6)), sr);
    s->cnt = (uint32_t)(sus * 0.001f * sr);
    s->cnt2 = ret > 0.005f ? (uint32_t)((50.0f + 120.0f * ret) * 0.001f * sr) : 0u;
    s->rk = kit_t60(0.7f * sus + 30.0f, sr);
    v->env = g * 0.30f * (0.7f + 0.3f * hv) * kit_bp_gain(hz, q, sr) / (1.0f + 0.4f * s->gr) * (1.0f + 1.5f * sparse);
    s->rl = 0.6f * ret * v->env;
    v->k = kit_t60(20.0f + 0.5f * sus, sr);
}

static int ash_run(kit_voice_t *v, float *out, uint32_t n)
{
    ash_t *s = (ash_t *)v->u.f;
    float ae = s->ae, bead = s->bead, lp = s->lp, re = s->re, env = v->env;
    const float ak = s->ak, bk = s->bk, gp = s->gp, gr = s->gr, lc = s->lc, rk = s->rk, k = v->k;
    uint32_t cnt = s->cnt, cnt2 = s->cnt2, r = v->rng, i;
    for (i = 0; i < n; i++) {
        float x;
        if (dsp_rand01(&r) < gp)
            bead = 0.4f + 0.6f * dsp_rand01(&r);
        if (cnt2 && --cnt2 == 0)
            re = s->rl;
        x = dsp_noise(&r) * ((1.0f - gr) + gr * bead * 1.6f);
        lp += lc * (dsp_bp(&s->bp, x) - lp);
        out[i] += lp * (env * (1.0f - ae) + re);
        bead *= bk;
        ae *= ak;
        re *= rk;
        if (cnt)
            cnt--;
        else
            env *= k;
    }
    dsp_bp_flush(&s->bp);
    s->ae = fm_flush(ae), s->bead = fm_flush(bead), s->lp = fm_flush(lp), s->re = fm_flush(re);
    s->cnt = cnt, s->cnt2 = cnt2;
    v->env = fm_flush(env);
    v->rng = r;
    return cnt > 0 || cnt2 > 0 || env > S_ || re > S_;
}

/* --------------------------------------------------------------- METAL --- */
typedef struct {
    uint16_t ph[6], inc[6];           /* six squares (16-bit phases) */
    float wa, wb, ng;                 /* the lower three's and the upper three's weights, the noise's */
    float h1, h2, hc, l, lc;          /* a two-pole high-pass (two one-poles), a one-pole low-pass */
    dsp_bp_t bp;                      /* the band on top (hats: RING at the low-pass; the cymbal: TOP) */
    float te, tk, tl, tick;           /* its envelope, decay and level; the stick (an envelope x its level) */
    uint32_t hold;                    /* the hats' DECAY */
} am_t;
typedef char grv_am_fits[sizeof(am_t) <= KIT_U_BYTES ? 1 : -1];

static const float AM_HZ[6] = {432.0f, 513.0f, 551.0f, 760.0f, 774.0f, 848.0f};   /* the squares, the fit's lines */

static void am_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    am_t *s = (am_t *)v->u.f;
    const float sr = v->sr;
    float tune = kit_exp2(kit_kw(n, m, 0, m == DRUM_WASH ? 0.0f : 0.5f, m == DRUM_WASH ? 0.0f : 0.5f) * (1.0f / 12.0f)), sc;
    tune = fm_minf(tune, 0.45f * sr / AM_HZ[5]);   /* (the top square under 0.45 of the rate: 16-bit increments) */
    uint32_t j;
    for (j = 0; j < 6u; j++) {
        s->inc[j] = (uint16_t)(AM_HZ[j] * tune * 65536.0f / sr + 0.5f);
        s->ph[j] = (uint16_t)(j * 9973u);   /* (free-running: not in phase at the hit) */
    }
    if (m == DRUM_WASH) {
        float top = kit_kw(n, m, 2, 0.0f, 3.0f), dec = kit_kp(n, m, 1), size = kit_kw(n, m, 4, 1.0f, 0.5f);
        s->hc = kit_lp1(size, sr);
        s->lc = kit_lp1(16000.0f, sr);
        s->wa = 0.15f + 0.45f * kit_kw(n, m, 5, 0.0f, 2.0f);
        s->wb = 0.3f;
        s->ng = 0.12f;
        kit_bp_set(&s->bp, kit_kw(n, m, 3, 1.5f, 0.0f), kit_kw(n, m, 6, 0.5f, 0.7f), sr);
        /* the squares' worst sum, less what SIZE's high-pass takes; a higher TUNE passes more of them */
        sc = g * 0.8f / ((3.0f * (s->wa + s->wb) + s->ng) * (1.0f + 0.4f * top + 0.6f * fm_maxf(top - 1.0f, 0.0f))) * kit_sqrt(size / 700.0f)
             / kit_pow(tune, 0.35f);
        s->tl = 1.6f * top * sc;
        s->te = 1.0f;
        s->tk = kit_t60(dec * (0.15f + 0.85f * kit_kw(n, m, 7, 0.12f, 2.0f)), sr);   /* (over 1: the top outlasts) */
        s->hold = 0;
        s->tick = 0.0f;
        v->env = sc;
        v->k = kit_t60(dec, sr);
    } else {                          /* TIGHT, LOOSE: METAL trades the squares against the noise */
        float metal = kit_kp(n, m, 5), lpf = kit_kw(n, m, 4, 1.0f, 0.0f), ring = kit_kw(n, m, 7, 0.0f, 2.0f);
        float gap = kit_kp(n, m, 2);
        float hpf = fm_minf(kit_kp(n, m, 3), 0.2f * sr), r;   /* (a lowered rate keeps a band under its Nyquist) */
        s->hc = kit_lp1(hpf, sr);
        s->lc = kit_lp1(lpf, sr);
        s->wa = s->wb = 0.5f * metal;
        s->ng = 0.9f * (1.0f - metal) + 0.05f;
        kit_bp_set(&s->bp, fm_minf(lpf, 0.4f * sr) * 0.7f, 3.0f, sr);
        s->tick = kit_kw(n, m, 6, 0.0f, 2.0f) * 2.0f * hv;
        /* the two-pole high-pass takes more the higher it sits (of the squares more than of the noise), the low-pass
         * the lower: give it back */
        r = fm_maxf(hpf * (1.0f / 1500.0f), 1.0f);
        sc = g * 0.68f * ((1.0f - metal) * kit_pow(r, 0.6f) * kit_pow(18000.0f / fm_minf(lpf, 0.45f * sr), 0.35f)
                          + metal * 0.55f * kit_pow(r, 0.7f) / kit_pow(tune, 0.3f))
             / ((1.0f + 0.6f * s->tick) * (1.0f + 1.2f * ring))
             * (v->rsh ? (v->rsh == 1u ? 1.41f : 2.0f) : 1.0f);   /* (a lowered rate: less of the band is left) */
        s->tl = 1.8f * ring * sc;
        s->te = 1.0f;
        s->hold = (uint32_t)(kit_kp(n, m, 1) * 0.001f * sr);
        s->tk = kit_t60(kit_kp(n, m, 1) + gap, sr);
        v->env = sc;
        v->k = kit_t60(gap, sr);
    }
}

static int am_run(kit_voice_t *v, float *out, uint32_t n)
{
    am_t *s = (am_t *)v->u.f;
    uint16_t ph[6];
    uint32_t inc[6], j, i, r = v->rng, hold = s->hold;
    float h1 = s->h1, h2 = s->h2, l = s->l, te = s->te, tick = s->tick, env = v->env;
    const float wa = s->wa, wb = s->wb, ng = s->ng, hc = s->hc, lc = s->lc, tk = s->tk, tl = s->tl, k = v->k;
    const float ttk = dsp_kpow(0.99250f, v->rsh);   /* the stick: 3 ms */
    for (j = 0; j < 6u; j++)
        ph[j] = s->ph[j], inc[j] = s->inc[j];
    for (i = 0; i < n; i++) {
        int32_t sa = 0, sb = 0;
        float x, y;
        for (j = 0; j < 3u; j++) {
            ph[j] = (uint16_t)(ph[j] + inc[j]);
            sa += (ph[j] & 0x8000u) ? 1 : -1;
        }
        for (; j < 6u; j++) {
            ph[j] = (uint16_t)(ph[j] + inc[j]);
            sb += (ph[j] & 0x8000u) ? 1 : -1;
        }
        x = (float)sa * wa + (float)sb * wb + dsp_noise(&r) * ng;
        h1 += hc * (x - h1);
        y = x - h1;
        h2 += hc * (y - h2);
        y -= h2;
        l += lc * (y - l);
        out[i] += (l * env + dsp_bp(&s->bp, y) * te * tl) * (1.0f + tick);
        tick *= ttk;
        te *= tk;
        if (hold)
            hold--;
        else
            env *= k;
    }
    for (j = 0; j < 6u; j++)
        s->ph[j] = ph[j];
    dsp_bp_flush(&s->bp);
    s->h1 = fm_flush(h1), s->h2 = fm_flush(h2), s->l = fm_flush(l), s->te = fm_flush(te), s->tick = fm_flush(tick);
    s->hold = hold;
    v->env = fm_flush(env);
    v->rng = r;
    return hold > 0 || env > S_ || te * tl > S_;
}

/* ------------------------------------------------------------ dispatch --- */
void kan_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    switch (m) {
    case DRUM_THUMP: case DRUM_BOOM: case DRUM_KNOCK: case DRUM_THUD: ak_on(v, n, m, g, hv); break;
    case DRUM_SMACK: as_on(v, n, m, g, hv); break;
    case DRUM_HANDS: ac_on(v, n, m, g, hv); break;
    case DRUM_TOCK: ar_on(v, n, m, g, hv); break;
    case DRUM_CLANG: ab_on(v, n, m, g, hv); break;
    case DRUM_CLACK: al_on(v, n, m, g, hv); break;
    case DRUM_RATTLE: ash_on(v, n, m, g, hv); break;
    default: am_on(v, n, m, g, hv); break;
    }
}

int kan_run(kit_voice_t *v, float *out, uint32_t n)
{
    switch (v->model) {
    case DRUM_THUMP: case DRUM_BOOM: case DRUM_KNOCK: case DRUM_THUD: return ak_run(v, out, n);
    case DRUM_SMACK: return as_run(v, out, n);
    case DRUM_HANDS: return ac_run(v, out, n);
    case DRUM_TOCK: return ar_run(v, out, n);
    case DRUM_CLANG: return ab_run(v, out, n);
    case DRUM_CLACK: return al_run(v, out, n);
    case DRUM_RATTLE: return ash_run(v, out, n);
    default: return am_run(v, out, n);
    }
}
