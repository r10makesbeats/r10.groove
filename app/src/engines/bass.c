/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The BASS engine (bass.h). Per sample: a cubic Lagrange read of the line at the loop delay, the loop low-pass, the
 * loop gain, the pluck pulse in (and out again a pluck position earlier), the pickup comb, the tone low-pass, and the
 * fret noise. Per block: the bright attack, the loop filter's phase delay (so the pitch holds while the filter
 * moves) and the loop gain for the decay; the loop filter and the loop gain then ramp to those over the block's
 * samples (a step in either writes a step into the line, which the pickup's velocity term turns into a click). */
#include "bass.h"
#include "dsp_kit.h"
#include "osc.h"

#define BASS_MASK (BASS_LINE_FRAMES - 1u)
#define BASS_MAX_LINES 8u
#define BASS_SILENT 1e-4f
/* 1 / (2 sin(pi 350 Hz / sr)) at each voice rate (engine.h) */
static const float BASS_VNORM[ENGINE_RATES] = {20.07f, 10.04f, 5.02f};

static const char *const STYLES[] = {"FINGER", "PICK", "SLAP"};

const param_def_t BASS_PARAMS[BASS_NPARAMS] = {
    {"STYLE", 0, 2, 0, PF_ENUM, PC_LIN, 0, 0, STYLES, 0.0f, 2.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"DECAY", 0, 127, 85, PF_MS, PC_EXP, 0, 0, 0, 300.0f, 12000.0f},    /* the string's T60 while held */
    {"BRIGHT", 0, 100, 45, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},       /* loop filter: 6..80 harmonics */
    {"PLUCK", 0, 100, 35, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* near the bridge .. mid-string */
    {"PICKUP", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* neck .. bridge */
    {"TONE", 0, 127, 76, PF_HZ, PC_EXP, 71, 0, 0, 60.0f, 32096.0f},    /* the pickup's tone low-pass (2.58 k) */
    {"MUTE", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},           /* palm mute */
    {"NOISE", 0, 100, 20, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* fret and finger noise */
    {"GLIDE", 0, 127, 0, PF_MS, PC_SQR, 5, 0, 0, 0.0f, 250.0f},         /* legato slide time (0: no slide) */
    /* the body (0.5.0, where RELEASE was: its default byte, 60, is 0 % so the stock sound set keeps its bytes,
     * seq/sset.h SSET_BASE): 0 the bare string under its pickup .. a hollow wooden body */
    {"BODY", 60, 127, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"VELO", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},          /* how much a harder hit brightens */
};

/* RELEASE until 0.5.0, the mute at note-off (T60, 71 ms at its default): the amp REL is the release now, the mute
 * this time scaled by it (engine.h engine_rel_q); an old project's value is read through this (core.c) */
const param_def_t BASS_DAMP_OLD = {"RELEASE", 0, 127, 60, PF_MS, PC_EXP, 0, 0, 0, 4.0f, 1750.095f};

/* BODY: the resonance's corner and 1 / Q (a body's low wood mode), how far it is lifted and the string's own sound
 * taken down at 100 %, and the level kept (tools/knob_reach.sh: 6.7 dB at C2, the loudness within 1 dB) */
#define BASS_BODY_HZ 160.0f
#define BASS_BODY_K 0.3f
#define BASS_BODY_LIFT 4.0f
#define BASS_BODY_CUT 0.9f
#define BASS_BODY_TRIM 0.8f

typedef struct {                      /* the voice: a handle on its line */
    uint32_t gen;
    uint8_t line, live, rsv[2];
} bass_voice_t;

typedef char grv_bass_voice_fits[sizeof(bass_voice_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static bass_line_t *grv_bass_line;
static uint32_t grv_bass_n, grv_bass_clock, grv_bass_gen;

void bass_attach(void *mem, uint32_t bytes)
{
    uint32_t i;
    grv_bass_line = (bass_line_t *)mem;
    grv_bass_n = mem ? bytes / BASS_LINE_BYTES : 0u;
    if (grv_bass_n > BASS_MAX_LINES)
        grv_bass_n = BASS_MAX_LINES;
    grv_bass_clock = grv_bass_gen = 0;        /* a fresh machine: the same notes sound the same */
    for (i = 0; i < grv_bass_n; i++) {
        grv_bass_line[i].gen = 0;
        grv_bass_line[i].busy = 0;
        grv_bass_line[i].stamp = 0;
    }
}

uint32_t bass_lines(void) { return grv_bass_n; }

void bass_register(void) { params_register(PG_ENGINE, ENG_BASS, BASS_PARAMS, BASS_NPARAMS); }

static float bp(const engine_note_t *n, uint32_t i)
{
    return params_phys(&BASS_PARAMS[i], n->get(n->ctx, PID_ENGINE + i));
}

static float bpf(const engine_note_t *n, uint32_t i)   /* (unrounded: an LFO's moves between raw steps) */
{
    return n->getf ? params_physf(&BASS_PARAMS[i], n->getf(n->ctx, PID_ENGINE + i)) : bp(n, i);
}

/* the one-pole loop low-pass (s += c (x - s)) at angle w: its phase delay in samples, and its gain */
static float lp_delay(float c, float w)
{
    float a = 1.0f - c;
    return dsp_atanf(a * fm_sinf(w) / (1.0f - a * fm_cosf(w))) / w;
}

static float lp_gain(float c, float w)
{
    float a = 1.0f - c, re = 1.0f - a * fm_cosf(w), im = a * fm_sinf(w);
    return c * fm_rsqrtf(re * re + im * im);
}

/* the gain per period that decays 60 dB in t60 ms at f0 */
static float per_period(float f0, float t60)
{
    return fm_exp2f(-9.965784f * 1000.0f / (f0 * fm_maxf(t60, 1.0f)));   /* 10^(-3 / (f0 t60)) */
}

/* the note's pitch: note + OCT octaves, folded by octaves into 27.5 Hz .. 1.4 kHz (the line's range), then the
 * track's tuning on top (held inside the line: 20 Hz .. 2.8 kHz) */
static float note_hz(const engine_note_t *n)
{
    float hz = 440.0f * fm_exp2f(((float)n->note - 69.0f + 12.0f * bp(n, BASS_OCT)) * (1.0f / 12.0f));
    while (hz < 27.5f)
        hz *= 2.0f;
    while (hz > 1400.0f)
        hz *= 0.5f;
    if (n->pitch != 0.0f)
        hz = fm_clampf(hz * fm_exp2f(n->pitch * (1.0f / 12.0f)), 20.0f, 2800.0f);
    return hz;
}

GRV_INLINE bass_line_t *line_of(const bass_voice_t *v)
{
    if (!v->live || v->line >= grv_bass_n || grv_bass_line[v->line].gen != v->gen)
        return 0;
    return &grv_bass_line[v->line];
}

/* a free line, else the least recently heard */
static uint32_t line_pick(void)
{
    uint32_t i, best = 0;
    for (i = 0; i < grv_bass_n; i++)
        if (!grv_bass_line[i].busy)
            return i;
    for (i = 1; i < grv_bass_n; i++)
        if (grv_bass_line[i].stamp < grv_bass_line[best].stamp)
            best = i;
    return best;
}

/* the pitch-dependent settings: period, pickup point, the loop filter at this pitch */
static void set_pitch(bass_line_t *L, float hz, float bright_h)
{
    float fc = fm_minf(hz * bright_h, 9000.0f);
    L->f0 = hz;
    L->w0 = FM_TWO_PI * hz / L->sr;
    L->nt = L->sr / hz;
    L->c = dsp_lp1(fc, L->sr);
}

static void bass_on(void *vv, const engine_note_t *n)
{
    bass_voice_t *v = (bass_voice_t *)vv;
    bass_line_t *L = line_of(v);
    float hz = note_hz(n), vel = (float)n->vel * (1.0f / 127.0f), velo = bp(n, BASS_VELO), mute = bp(n, BASS_MUTE);
    float glide = bp(n, BASS_GLIDE), bright = bp(n, BASS_BRIGHT), harm, t60, g, pk, hk;
    uint32_t style = (uint32_t)params_clamp(&BASS_PARAMS[BASS_STYLE], n->get(n->ctx, PID_ENGINE + BASS_STYLE)), i;
    vel = fm_clampf(vel, 0.0f, 1.0f);
    g = n->accent ? 1.0f : 0.85f;     /* the chain scales the level by velocity; the accent is the engine's */
    /* harmonics the loop keeps: brighter knob, harder hit (VELO), and a pick or a slap all open it; the palm closes */
    hk = (1.0f + velo * (vel * 1.4f - 0.7f)) * (style == BASS_PICK ? 1.4f : style == BASS_SLAP ? 1.25f : 1.0f);
    harm = fm_maxf(6.0f * fm_powf(13.33f, bright) * hk * (1.0f - 0.6f * mute), 3.0f);

    if (L && L->gate && glide > 0.5f) {   /* legato on a held string: slide there, no new pluck */
        set_pitch(L, hz, harm);
        L->hk = hk;                   /* the new velocity and style also apply to later BRIGHT turns */
        L->kd = -1.0f;                /* recalculate loss per period for the new pitch on this tick */
        L->gk = 1.0f - dsp_tau(glide * 0.33f, L->sr);
        L->fe = fm_maxf(L->fe, L->flev * 0.35f);   /* the finger's squeak along the string */
        L->fk = dsp_tau(glide * 0.5f + 10.0f, L->sr);
        return;
    }
    v->live = 0;
    if (!grv_bass_n)
        return;
    v->line = (uint8_t)(L ? v->line : line_pick());   /* a voice played again re-plucks its own string */
    L = &grv_bass_line[v->line];
    if (++grv_bass_gen == 0)
        grv_bass_gen = 1;
    v->gen = L->gen = grv_bass_gen;
    v->live = 1;
    for (i = 0; i < BASS_LINE_FRAMES; i++)
        L->buf[i] = 0.0f;
    L->stamp = ++grv_bass_clock;
    L->busy = 1;
    L->gate = 1;
    L->style = (uint8_t)style;
    L->rsh = (uint8_t)n->rsh;         /* the voice's rate (a legato slide keeps the string's) */
    L->sr = n->sr;
    L->w = 0;
    L->s = 0.0f;
    L->ts = 0.0f;
    L->op = 0.0f;
    L->fh = L->fl = 0.0f;
    L->rng = 0x2545F491u ^ (grv_bass_gen * 2654435761u);
    L->hk = hk;
    L->kb = bright, L->km = mute, L->kd = bp(n, BASS_DECAY);
    set_pitch(L, hz, harm);
    L->n = L->nt;
    L->gk = 1.0f;
    L->pdt = L->pdc = lp_delay(L->c, L->w0);
    t60 = bp(n, BASS_DECAY) * (1.0f - 0.93f * mute);
    L->gper = per_period(hz, fm_maxf(t60, 120.0f));
    L->gcur = fm_minf(L->gper / lp_gain(L->c, L->w0), 0.99995f);
    L->rel = params_phys(&BASS_DAMP_OLD, BASS_DAMP_OLD.def) * engine_rel_q(n, ENG_BASS);   /* (the note-off's mute) */
    L->bd = L->bdt = bp(n, BASS_BODY);
    L->b1 = L->b2 = 0.0f;
    {   /* the body's resonance: fixed in Hz (a body does not follow the note) */
        float g = fm_tanf(FM_PI * BASS_BODY_HZ / L->sr), a1 = 1.0f / (1.0f + g * (g + BASS_BODY_K));
        L->bk = BASS_BODY_K;
        L->ba1 = a1;
        L->ba2 = g * a1;
        L->ba3 = g * g * a1;
    }
    L->beta = 0.05f + 0.40f * bp(n, BASS_PLUCK);
    pk = bp(n, BASS_PICKUP);
    L->pfrac = 0.25f * fm_powf(0.24f, pk);
    /* the pickup comb's gain at the fundamental is 2 sin(pi p): give most of it back so the bridge isn't faint */
    L->pnorm = fm_powf(2.0f * fm_sin_turns(0.5f * L->pfrac), -0.45f);
    L->tc = L->tct = dsp_lp1(bp(n, BASS_TONE), L->sr);
    /* the pluck: pulse length, levels, and the attack's brightness by style */
    /* the pluck is the string's shape at release, a triangle with its apex at the pluck point, written into the
     * loop over the first period (the line starts empty, so the loop is filled as it plays); a one-pole rounds the
     * corner: a finger is soft, a pick hard, the palm softer still */
    L->n0 = L->nt;
    L->wlen = (uint32_t)L->nt + 64u;  /* the shape, then the low-pass's tail */
    L->ec = dsp_lp1((style == BASS_PICK ? 7000.0f : style == BASS_SLAP ? 5000.0f : 900.0f)
                    * (1.0f + 0.8f * velo * (vel - 0.5f)) * (1.0f - 0.6f * mute), L->sr);
    L->es = 0.0f;
    L->wlen2 = (uint32_t)(0.00030f * L->sr) + 2u;   /* the slap's pop: a 0.3 ms thump of the thumb */
    L->wscr = (uint32_t)(0.0015f * L->sr);         /* the pick's scrape: 1.5 ms */
    L->t = 0;
    L->quiet = 0;
    /* a pluck near the bridge is a steep triangle: its velocity (what the pickup hears) jumps; even it out */
    L->amp = g * L->beta / (L->beta + 0.1f) * 1.53f;
    L->amp2 = style == BASS_SLAP ? g * 0.12f : 0.0f;
    L->scrape = style == BASS_PICK ? g * 0.025f : style == BASS_SLAP ? g * 0.015f : 0.0f;
    L->be = style == BASS_FINGER ? 0.0f : 1.0f;
    L->bboost = style == BASS_SLAP ? 4.0f : 1.5f;
    L->pe = style == BASS_SLAP ? 1.0f : 0.0f;
    L->cr = fm_minf(L->c * (1.0f + L->bboost * L->be), 0.92f);   /* the first block's loop filter: no ramp in */
    L->sharp = 0.0035f;               /* the slap's attack runs about 6 cents sharp and settles in ~25 ms */
    {   /* NOISE widened (osc.h osc_wide): x5 at 100 %, and a longer scrape (12 ms .. 92 ms) */
        float nz = bp(n, BASS_NOISE), nw = osc_wide(&BASS_PARAMS[BASS_NOISE],
                                                    (float)n->get(n->ctx, PID_ENGINE + BASS_NOISE), 0.0f, 5.0f);
        L->flev = nw * g * 0.06f;
        L->fe = L->flev;
        L->fk = dsp_tau(12.0f + 20.0f * (nw - nz), L->sr);
    }
    /* level: the pickup's velocity shelf lifts a high note's fundamental too (|1 + j f0 / 350 Hz|): take it back */
    L->out = 0.40f * (1.0f + 0.25f * mute) * (style == BASS_PICK ? 0.8f : style == BASS_SLAP ? 0.65f : 1.0f)
             * fm_rsqrtf(1.0f + hz * hz * (1.0f / (350.0f * 350.0f)));
}

/* the control hook (engine.h): TONE follows the knob, locks and LFOs under a held note, ramped in render */
void bass_control(void *vv, const engine_note_t *n)
{
    bass_line_t *L = line_of((const bass_voice_t *)vv);
    float hz;
    if (!L)
        return;
    hz = note_hz(n);                  /* the track's tuning moved: the string's period eases there (about 1 ms) */
    if (fm_fabsf(hz - L->f0) > 1e-4f * L->f0) {
        if (fm_fabsf(L->n - L->nt) < 0.01f * L->nt)   /* (a slide under way keeps its own pace) */
            L->gk = 1.0f - dsp_tau(1.0f, L->sr);
        L->f0 = hz;
        L->w0 = FM_TWO_PI * hz / L->sr;
        L->nt = L->sr / hz;
        L->kd = -1.0f;                /* (the loop's corner and gain follow the pitch: below) */
    }
    hz = n->getf ? params_physf(&BASS_PARAMS[BASS_TONE], n->getf(n->ctx, PID_ENGINE + BASS_TONE))
                 : bp(n, BASS_TONE);
    L->tct = dsp_lp1(hz, L->sr);
    if (L->gate) {                    /* BRIGHT, MUTE, DECAY and RELEASE follow a held string too (the render ramps
                                       * the loop filter and eases the loop gain: no click); a moved one costs a pow,
                                       * a low-pass and an exp */
        float br = bpf(n, BASS_BRIGHT), mu = bpf(n, BASS_MUTE), dk = bpf(n, BASS_DECAY);
        L->bdt = bpf(n, BASS_BODY);
        if (br != L->kb || mu != L->km || dk != L->kd) {
            float harm = fm_maxf(6.0f * fm_powf(13.33f, br) * L->hk * (1.0f - 0.6f * mu), 3.0f);
            L->kb = br, L->km = mu, L->kd = dk;
            L->c = dsp_lp1(fm_minf(L->f0 * harm, 9000.0f), L->sr);
            L->gper = per_period(L->f0, fm_maxf(dk * (1.0f - 0.93f * mu), 120.0f));
        }
    }
}

static void bass_off(void *vv)
{
    bass_line_t *L = line_of((const bass_voice_t *)vv);
    if (!L || !L->gate)
        return;
    L->gate = 0;
    L->gper = fm_minf(L->gper, per_period(L->f0, L->rel));   /* (the mute never rings longer than the string did) */
    L->c *= 0.5f;                     /* the fingers on the string take the top off first */
}

static int bass_render(void *vv, float *out, uint32_t n)
{
    bass_voice_t *v = (bass_voice_t *)vv;
    bass_line_t *L = line_of(v);
    float *buf, c, c1, dc, gl, g1, dg, pdt, nn, pdc, s, ts, peak = 0.0f, fe, fh, fl;
    float nt, gk, beta, P, pf, pnorm, tc, og, fk, op, dtc, inv = n ? 1.0f / (float)n : 0.0f;
    float kpd, kfh, kfl, vnorm;       /* per-sample constants at the voice's rate */
    float pfrac, dp = -1.0f, k0 = 0.0f, k1 = 0.0f, k2 = 0.0f, k3 = 0.0f;   /* (locals: the line's stores could alias) */
    float bd, dbd, tr, dtr, b1, b2, ba1, ba2, ba3, bl;   /* BODY: its amount and level ramps, the resonance */
    uint32_t i, w, t, Pi, sh, di = 0, wlen, bon;
    if (!L) {
        v->live = 0;
        return 0;
    }
    L->stamp = ++grv_bass_clock;
    buf = L->buf;
    sh = L->rsh < ENGINE_RATES ? L->rsh : 0u;
    kpd = dsp_c1(0.002f, sh);
    kfh = dsp_c1(0.157f, sh);
    kfl = dsp_c1(0.51f, sh);
    vnorm = BASS_VNORM[sh];
    /* per block: the bright attack decays (pick 60 ms, slap 45 ms), the slap's sharpness too. c1 is where the loop
     * filter is at the block's end: it ramps there from where the last block left it (note-off halves L->c, a
     * legato slide moves it) */
    c1 = fm_minf(L->c * (1.0f + L->bboost * L->be), 0.92f);
    c = L->cr;
    dc = (c1 - c) * inv;
    L->be *= fm_expf(-(float)n / ((L->style == BASS_SLAP ? 0.045f : 0.060f) * L->sr));
    L->pe *= fm_expf(-(float)n / (0.025f * L->sr));
    L->be = fm_flush(L->be);
    L->pe = fm_flush(L->pe);
    pdt = lp_delay(c1, L->w0) + L->sharp * L->pe * L->nt * -1.0f;   /* sharp: a shorter loop */
    /* the loop gain: halfway to a new decay every 64 frames (about 10 ms to settle, the same at any block size),
     * ramped a sample at a time: note-off mutes without a click */
    g1 = fm_minf(L->gper / lp_gain(c1, L->w0), 0.99995f);
    gl = L->gcur;
    g1 = gl + (g1 - gl) * (1.0f - fm_exp2f(-(float)(n << sh) * (1.0f / 64.0f)));   /* (64 full-rate frames) */
    dg = (g1 - gl) * inv;
    nn = L->n;
    nt = L->nt;
    gk = L->gk;
    pdc = L->pdc;
    s = L->s;
    ts = L->ts;
    fe = L->fe;
    fh = L->fh;
    fl = L->fl;
    fk = L->fk;
    w = L->w;
    t = L->t;
    beta = L->beta;
    pnorm = L->pnorm;
    tc = L->tc;
    og = L->out;
    op = L->op;
    dtc = (L->tct - tc) / (float)n;   /* TONE's ramp over the block */
    pfrac = L->pfrac;
    wlen = L->wlen;
    bd = L->bd;                       /* BODY: the amount ramps over the block; the level kept by 1 / (1 + trim x it) */
    dbd = (L->bdt - bd) * inv;
    tr = 1.0f / (1.0f + BASS_BODY_TRIM * bd);
    dtr = (1.0f / (1.0f + BASS_BODY_TRIM * L->bdt) - tr) * inv;
    bon = bd > 0.0f || L->bdt > 0.0f;
    b1 = L->b1, b2 = L->b2, ba1 = L->ba1, ba2 = L->ba2, ba3 = L->ba3, bl = BASS_BODY_LIFT * L->bk;
    for (i = 0; i < n; i++) {
        float d, x0, x1, x2, x3, x, y, e = 0.0f, o;
        uint32_t ip;
        nn += (nt - nn) * gk;
        pdc += (pdt - pdc) * kpd;
        d = fm_clampf(nn - pdc, 3.5f, (float)(BASS_LINE_FRAMES - 8u));
        if (d != dp) {                /* (0.4.4) the read's weights again only when the delay moved (a held note's
                                       * settles): the same products as before */
            float f, fm1, fm2, fp1;
            dp = d;
            di = (uint32_t)d;
            f = 1.0f - (d - (float)di);   /* the read sits between ip and ip + 1 (ip = w - di - 1) */
            fm1 = f - 1.0f;
            fm2 = f - 2.0f;
            fp1 = f + 1.0f;
            k0 = -f * fm1 * fm2 * (1.0f / 6.0f);
            k1 = fp1 * fm1 * fm2 * 0.5f;
            k2 = fp1 * f * fm2 * 0.5f;
            k3 = fp1 * f * fm1 * (1.0f / 6.0f);
        }
        ip = w - di - 1u;
        x0 = buf[(ip - 1u) & BASS_MASK];
        x1 = buf[ip & BASS_MASK];
        x2 = buf[(ip + 1u) & BASS_MASK];
        x3 = buf[(ip + 2u) & BASS_MASK];
        x = k0 * x0 + k1 * x1 - k2 * x2 + k3 * x3;
        c += dc;
        gl += dg;
        s += c * (x - s) + 1e-18f;    /* keeps the loop out of denormals between passes (the pickup comb drops DC) */
        y = gl * s;
        if (t < wlen) {               /* the pluck: the shape, the pop, the scrape */
            float u = (float)t / L->n0, sh = 0.0f;
            if (u < 1.0f) {           /* one period: the right-going half, then the inverted left-going half */
                float xx = u < 0.5f ? 2.0f * u : 2.0f - 2.0f * u;
                sh = xx < beta ? xx / beta : (1.0f - xx) / (1.0f - beta);
                sh = u < 0.5f ? sh : -sh;
            }
            L->es += L->ec * (sh * L->amp - L->es);
            e = L->es;
            if (t < L->wlen2)
                e += L->amp2 * fm_sin_turns(0.5f * (float)t / (float)L->wlen2);
            if (t < L->wscr)
                e += L->scrape * dsp_noise(&L->rng) * (1.0f - (float)t / (float)L->wscr);
            t++;
        }
        buf[w & BASS_MASK] = y + e;
        P = pfrac * nn;               /* the pickup comb */
        Pi = (uint32_t)P;
        pf = P - (float)Pi;
        o = buf[w & BASS_MASK] - (buf[(w - Pi) & BASS_MASK] * (1.0f - pf) + buf[(w - Pi - 1u) & BASS_MASK] * pf);
        /* a magnetic pickup hears the string's velocity as well as its place: the difference rises 6 dB an octave
         * and crosses the displacement at 350 Hz, so the low end stays round and the top gets its presence */
        {
            float vlc = (o - op) * vnorm;
            op = o;
            o += vlc;
        }
        tc += dtc;
        ts += tc * (o * pnorm - ts) + 1e-18f;
        o = ts * og;
        if (bon) {                    /* the body: the pickup's sound with the resonance lifted and the rest taken
                                       * down (a trapezoidal SVF's band, peak 1 / k) */
            float v3 = o - b2, v1 = ba1 * b1 + ba2 * v3, v2 = b2 + ba2 * b1 + ba3 * v3;
            b1 = 2.0f * v1 - b1;
            b2 = 2.0f * v2 - b2;
            bd += dbd;
            tr += dtr;
            o = (o + bd * (bl * v1 - BASS_BODY_CUT * o)) * tr;
        }
        if (fe > 1e-6f) {             /* fret noise: a band of noise, about 1.2..5 kHz */
            float z = dsp_noise(&L->rng) * fe;
            fh += kfh * (z - fh);
            fl += kfl * ((z - fh) - fl);
            o += fl;
            fe *= fk;
        }
        out[i] += o;
        peak = fm_maxf(peak, fm_fabsf(o));
        w++;
    }
    L->n = nn;
    L->pdc = pdc;
    L->cr = c1;                       /* (the ramps' ends exactly: no drift from the sums) */
    L->gcur = g1;
    L->s = fm_flush(s);
    L->ts = fm_flush(ts);
    L->op = op;
    L->tc = L->tct;
    L->bd = L->bdt;
    L->b1 = fm_flush(b1);
    L->b2 = fm_flush(b2);
    L->fe = fm_flush(fe);
    L->fh = fm_flush(fh);
    L->fl = fm_flush(fl);
    L->w = w & BASS_MASK;
    L->t = t;
    /* silent for more than a period (the pulse may be between the pickup's two taps for most of one) */
    L->quiet = peak < BASS_SILENT && t >= L->wlen && fe < 1e-5f ? L->quiet + n : 0u;
    if ((float)L->quiet > nn + 512.0f) {
        L->busy = 0;
        v->live = 0;
        return 0;
    }
    return 1;
}

float bass_ring(const int16_t *p)
{
    float d = params_phys(&BASS_PARAMS[BASS_DECAY], params_clamp(&BASS_PARAMS[BASS_DECAY], p[PID_ENGINE + BASS_DECAY]));
    float m = params_phys(&BASS_PARAMS[BASS_MUTE], params_clamp(&BASS_PARAMS[BASS_MUTE], p[PID_ENGINE + BASS_MUTE]));
    return fm_maxf(d * (1.0f - 0.93f * m), 120.0f);   /* (bass_on's held T60) */
}

const engine_ops_t BASS_OPS = {"BASS", bass_on, bass_off, bass_render};
