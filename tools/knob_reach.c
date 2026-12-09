/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The knob-reach meter (tools/knob_reach.sh): how much each knob changes the sound, as one number a knob, so the
 * subtle ones can be found and widened. A ranking tool, not a psychoacoustic model. Host only.
 *
 * What it plays. Every engine but KIT and MIDI: one note (a mid note for the instrument: ENOTE below, or --note)
 * through the engine's ops and control hook alone, as the pool calls them (the hook once a GROOVE_CTL tick), under
 * the chain's amp envelope at the registry's defaults (ATK 0, DEC, SUS 100 %, REL 64: about 150 ms, or the engine's
 * own start: PIANO's 517 ms; the note's rel says so too), velocity 100, at the full rate; held HOLD_S, then
 * released, 1.5 s in all. ORGAN's and ENSEMBLE's
 * post hook runs on the voice (its two sides averaged). Each drum model: one hit (KIT's voice, lane 0, velocity 100)
 * until it ends, capped at 2 s. No filter, no inserts, no mix: the engine's own sound. Every render is a fresh
 * machine (the registry, the attached slots, the kit's hit seed, the keys' and mallets' tremolo phase all reset), so
 * two renders differ only by the knob.
 *
 * Which values. Every registered parameter of the engine's table (ids 0..15) or the model's (ids 112..119): every
 * other parameter at its registered default (--set ID=VAL changes a base value, e.g. another MODE), this one at its
 * min, 25 %, 75 % and max (raw values, rounded). PF_ENUM parameters (MODEL / MODE / WAVE pickers) are not measured:
 * they are listed with the flag ENUM. A knob measured at the defaults only: one that only works with another knob
 * set (an amount whose source is off) reads ZERO, look at it with --set.
 *
 * The distance between two renders (dB). Each is cut into Hann frames of 2048 (hop 512, 11.6 ms) and each frame's
 * power summed into 28 third-octave bands (31.5 Hz .. 16 kHz; a band narrower than a bin takes its nearest bin), in
 * dB. Cells under the louder render's loudest cell - 60 dB are floored there. The distance is the mean |dB
 * difference| over every frame and band, each cell weighted by how far the louder of the two is above that floor
 * (0..1 over the 60 dB): what is loud counts, the floor's noise does not. A level change of x dB everywhere reads x;
 * a pitch, colour, attack or length change reads as the cells it moves. Then per knob:
 *   reach = the largest of d(min, def), d(max, def), d(min, max)
 * and, so a knob that only shapes the attack (a click, a strike) is not read as dead, the same distance over the first
 * 58 ms alone (attack_db) counts half: reach = max(reach, attack_db / 2).
 * Also d(25 %, def) and d(75 %, def) (where along the range the change happens), the loudness change (the loudest
 * 46 ms RMS, dB) and the length change (the end: the last 11.6 ms block within 60 dB of the render's loudest block,
 * ms) of min and max against the default.
 * The drum models' noise floor (column noise): the default against itself with the next hit seed (the noise and
 * VARY's draw differ): a reach near it is a seed's difference, not the knob's (flag NOISY under 2 x).
 *
 * The context probe (column needs): a knob under 1.5 dB is measured again (its min against its max) with each other
 * knob of its table at its min and max (a picker: each choice); the strongest context is written NAME=VALUE:dB
 * when it at least doubles the reach and passes 1 dB (e.g. a vibrato's rate wakes with its depth up).
 * Flags: ENUM (a picker, not measured), PLAY (a knob a held note at velocity 100 cannot show: GLIDE, SLUR, STRUM,
 * VEL, KEYTRK, VARY ...: its number says little), ZERO (reach under 0.05 dB: no effect at the defaults), NOISY, NAN (a
 * non-finite or denormal sample at some point), CLIP (a peak over 1.0 full scale, with the point), SILENT (a point's
 * peak under -80 dBFS), LONG (still sounding above -60 dB of its peak at the capture's end: a drum over 2 s, a
 * note that does not end 0.5 s after its release).
 *
 * Output: OUT/knob_reach.tsv (or knob_reach_FILTER.tsv with a filter), weakest first, ENUM rows last. A ranking:
 * by ear (2026-12-02) a knob under about 6 dB reads as subtle (SKIN's HAMMER 1.9, MODE2 4.8, STRIKE 5.5), under
 * 2 dB as all but dead; a TUNE or DECAY reads 30-40. A full run takes about 10 s. Options:
 *   --out DIR             where the TSV and WAVs go (default build/knob_reach)
 *   --engine A[,B..]      only these engines (ENGINE_NAMES: VA, FM2, ...; KIT: every drum model)
 *   --model A[,B..]       only these drum models (DRUM_NAMES, spaces optional: CHAT, LOTOM, SKIN, ...)
 *   --set ID=VAL          a base value for every render of the selection (repeatable)
 *   --note N              the melodic note (MIDI number) instead of the engine's own
 *   --wav NAME PARAM      also write NAME_PARAM_{min,25,def,75,max}.wav (repeatable; selects that engine / model)
 *   --tsv FILE            the TSV's path instead
 *   --hit FILE            no measuring: write the one selected drum model's hit (its defaults and the --set values)
 *                         as a 32-bit float WAV (a factory kit's sound before and after a change; build this tool
 *                         against an older tree's sources for the "before")
 *   --cmp A.wav B.wav     no measuring: two hits' distance (dB, as above) and their largest sample difference (dBFS;
 *                         under -90 is a match), from the float or 16-bit WAVs this tool writes */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "groove.h"
#include "core/core.h"
#include "voice/chain.h"
#include "voice/env.h"
#include "seq/params.h"
#include "engines/engine.h"
#include "engines/kit.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "engines/horn.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---- the machine: fresh before every render ---- */
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u];
static uint32_t piano_mem[GROOVE_PIANO_SLOTS * PIANO_SLOT_BYTES / 4u];
static uint32_t post_mem[ENGINE_POST_BYTES / 4u];

static void fresh(void)
{
    core_register_params();          /* (also the kit's seed, the keys' and mallets' tremolo phase) */
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    piano_attach(piano_mem, sizeof piano_mem);
}

typedef struct { int32_t p[PID_COUNT]; } ctx_t;
static int32_t cget(const void *c, uint32_t id) { return ((const ctx_t *)c)->p[id & 127u]; }
static float cgetf(const void *c, uint32_t id) { return (float)((const ctx_t *)c)->p[id & 127u]; }

/* ---- rendering ---- */
#define SR 44117.647
#define HOLD_S 1.0
#define NOTE_S 1.5
#define DRUM_S 2.0
#define MAXF 88320u                   /* 2 s, whole blocks */
static uint32_t note_len, hold_len, drum_len;

typedef struct { float peak; int bad, sounding; } rstat_t;

/* each engine's note: a mid note where the instrument lives */
static const uint8_t ENOTE[ENG_COUNT] = {[ENG_BASS] = 36, [ENG_VA] = 48, [ENG_FM2] = 48, [ENG_STRINGS] = 60,
                                         [ENG_BRASS] = 60, [ENG_KEYS] = 60, [ENG_SUB] = 36, [ENG_ORGAN] = 60,
                                         [ENG_MALLETS] = 72, [ENG_ENSEMBLE] = 60, [ENG_FLUTE] = 72,
                                         [ENG_CHOIR] = 60, [ENG_TEXTURE] = 60,
                                         [ENG_PIANO] = 60, [ENG_HORN] = 60, [ENG_ACID] = 36};
static int note_override = -1;

static void scan(const float *x, uint32_t n, rstat_t *s)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        float a = fabsf(x[i]);
        if (x[i] != x[i] || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
            s->bad = 1;
        s->peak = a > s->peak ? a : s->peak;
    }
}

static rstat_t render_engine(uint32_t eng, const ctx_t *c, float *out)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f, t, i;
    const engine_ops_t *ops = engine_ops(eng);
    engine_control_fn ctl = engine_control(eng);
    const engine_post_t *post = engine_post(eng);
    engine_note_t n;
    env_par_t par;
    env_t env = {0.0f, 0.0f, 0.0f, ENV_IDLE, {0, 0, 0}};
    rstat_t s = {0.0f, 0, 0};
    float a0 = 0.0f;
    int32_t rel;
    int alive = 1, palive = post != 0;
    fresh();
    n.note = (uint8_t)(note_override >= 0 ? note_override : ENOTE[eng]);
    n.vel = 100, n.accent = 0, n.kit = 0, n.lane = 0, n.legato = ENGINE_LEGATO_NONE;
    n.rsv[0] = 1, n.rsv[1] = 0;      /* track 0 (+ 1) */
    n.get = cget, n.getf = cgetf, n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    {   /* the REL a track of the engine starts with (engine_start: PIANO's 517 ms; else the registry's) */
        uint32_t k, ns;
        const engine_start_t *es = engine_start(eng, &ns);
        rel = CH_AENV[CH_REL].def;
        for (k = 0; k < ns; k++)
            if (es[k].pid == PID_AENV + CH_REL)
                rel = es[k].raw;
    }
    n.rel = params_phys(&CH_AENV[CH_REL], rel);
    env_set(&par, params_phys(&CH_AENV[CH_ATK], CH_AENV[CH_ATK].def), params_phys(&CH_AENV[CH_DEC], CH_AENV[CH_DEC].def),
            params_phys(&CH_AENV[CH_SUS], CH_AENV[CH_SUS].def), params_phys(&CH_AENV[CH_REL], rel),
            (float)CH_AENV[CH_ACRV].def, (float)CH_AENV[CH_DCRV].def);
    if (post)
        post->reset(post_mem);
    ops->note_on(st, &n);
    env_start(&env);
    for (f = 0; f < note_len; f += GROOVE_BLOCK) {
        float *x = out + f, y[GROOVE_BLOCK];
        for (i = 0; i < GROOVE_BLOCK; i++)
            x[i] = 0.0f;
        for (t = 0; t < GROOVE_BLOCK && alive; t += GROOVE_CTL) {
            float b[GROOVE_CTL] = {0.0f}, a1;
            if (f + t == hold_len) {
                ops->note_off(st);
                env_release(&env);
            }
            if (ctl)
                ctl(st, &n);
            a1 = env_run(&env, &par, (float)GROOVE_CTL);
            alive = ops->render(st, b, GROOVE_CTL);
            for (i = 0; i < GROOVE_CTL; i++)
                x[t + i] = b[i] * (a0 + (a1 - a0) * (float)(i + 1u) / (float)GROOVE_CTL);
            a0 = a1;
            if (env.stage == ENV_IDLE && a1 < 1e-6f)
                alive = 0;
        }
        if (post && palive) {
            palive = post->run(post_mem, x, y, GROOVE_BLOCK, cgetf, c);
            for (i = 0; i < GROOVE_BLOCK; i++)
                x[i] = 0.5f * (x[i] + y[i]);
            palive = palive || alive;
        }
    }
    s.sounding = alive || palive;
    scan(out, note_len, &s);
    return s;
}

/* seed: hits struck before this one (0: a fresh machine's first; 1: the next seed, for the noise floor) */
static rstat_t render_drum(uint32_t model, const ctx_t *c, float *out, uint32_t seed)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f, i;
    engine_note_t n;
    rstat_t s = {0.0f, 0, 0};
    int alive = 1;
    fresh();
    n.note = 60, n.vel = 100, n.accent = 0, n.kit = 1, n.lane = 0, n.legato = ENGINE_LEGATO_NONE;
    n.rsv[0] = 1, n.rsv[1] = 0;
    n.get = cget, n.getf = cgetf, n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f, n.rel = 0.0f;
    for (i = 0; i < seed; i++)
        KIT_OPS.note_on(st, &n);
    KIT_OPS.note_on(st, &n);
    for (f = 0; f < drum_len; f += GROOVE_CTL) {
        for (i = 0; i < GROOVE_CTL; i++)
            out[f + i] = 0.0f;
        if (f == drum_len / 3u / GROOVE_CTL * GROOVE_CTL && kit_held(model))
            KIT_OPS.note_off(st);     /* (a model the note holds: let go a third of the way in) */
        if (alive)
            alive = KIT_OPS.render(st, out + f, GROOVE_CTL);
    }
    s.sounding = alive;
    scan(out, drum_len, &s);
    return s;
}

/* ---- analysis ---- */
#define NFFT 2048u
#define HOP 512u
#define NB 28u
#define MAXFR (MAXF / HOP + 2u)
#define FLOOR_DB 60.0

typedef struct {
    float cell[MAXFR][NB];            /* band levels, dB */
    float blk[MAXFR];                 /* each hop's RMS, dB */
    uint32_t nfr;
    double loud, len_ms, peak_db;
    float peak;
    int bad, sounding, tail;          /* tail: the last block within 60 dB of the loudest */
} spec_t;

static double win[NFFT], twr[NFFT / 2u], twi[NFFT / 2u];
static int band_lo[NB], band_hi[NB];  /* bins [lo, hi) */

static void analysis_init(void)
{
    uint32_t i, k;
    for (i = 0; i < NFFT; i++)
        win[i] = 0.5 - 0.5 * cos(2.0 * M_PI * (i + 0.5) / NFFT);
    for (i = 0; i < NFFT / 2u; i++) {
        twr[i] = cos(-2.0 * M_PI * i / NFFT);
        twi[i] = sin(-2.0 * M_PI * i / NFFT);
    }
    for (k = 0; k < NB; k++) {
        double fc = 1000.0 * pow(2.0, ((double)k - 15.0) / 3.0), bin = SR / NFFT;
        int lo = (int)ceil(fc * pow(2.0, -1.0 / 6.0) / bin), hi = (int)ceil(fc * pow(2.0, 1.0 / 6.0) / bin);
        if (hi <= lo) {               /* narrower than a bin: the nearest */
            lo = (int)floor(fc / bin + 0.5);
            hi = lo + 1;
        }
        band_lo[k] = lo, band_hi[k] = hi > (int)(NFFT / 2u) ? (int)(NFFT / 2u) : hi;
    }
}

static void fft(double *re, double *im)
{
    uint32_t i, j, k, len;
    for (i = 1, j = 0; i < NFFT; i++) {
        uint32_t b = NFFT >> 1;
        for (; j & b; b >>= 1)
            j ^= b;
        j |= b;
        if (i < j) {
            double t = re[i];
            re[i] = re[j], re[j] = t;
            t = im[i], im[i] = im[j], im[j] = t;
        }
    }
    for (len = 2; len <= NFFT; len <<= 1) {
        uint32_t step = NFFT / len;
        for (i = 0; i < NFFT; i += len)
            for (k = 0; k < len / 2u; k++) {
                double wr = twr[k * step], wi = twi[k * step];
                uint32_t a = i + k, b = i + k + len / 2u;
                double xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr, im[b] = im[a] - xi;
                re[a] += xr, im[a] += xi;
            }
    }
}

static void analyse(const float *x, uint32_t n, const rstat_t *r, spec_t *s)
{
    static double re[NFFT], im[NFFT];
    uint32_t fr, i, k, last = 0, best = 0;
    double pk = -400.0, e4 = -400.0;
    s->nfr = n / HOP;
    for (fr = 0; fr < s->nfr; fr++) {
        int64_t c = (int64_t)fr * HOP + HOP / 2 - NFFT / 2;   /* a frame centred on its hop */
        double e = 0.0;
        for (i = 0; i < NFFT; i++) {
            int64_t at = c + (int64_t)i;
            double v = at >= 0 && at < (int64_t)n ? x[at] : 0.0;
            re[i] = v * win[i], im[i] = 0.0;
        }
        fft(re, im);
        for (k = 0; k < NB; k++) {
            double p = 0.0;
            int b;
            for (b = band_lo[k]; b < band_hi[k]; b++)
                p += re[b] * re[b] + im[b] * im[b];
            s->cell[fr][k] = (float)(10.0 * log10(p + 1e-30));
        }
        for (i = 0; i < HOP; i++)
            e += (double)x[fr * HOP + i] * x[fr * HOP + i];
        s->blk[fr] = (float)(10.0 * log10(e / HOP + 1e-30));
    }
    for (fr = 0; fr < s->nfr; fr++)
        if (s->blk[fr] > pk)
            pk = s->blk[fr], best = fr;
    for (fr = 0; fr < s->nfr; fr++)
        if (s->blk[fr] > pk - FLOOR_DB)
            last = fr;
    for (fr = 0; fr + 4u <= s->nfr; fr++) {   /* the loudest 4 hops (46 ms) */
        double e = 0.0;
        for (i = 0; i < 4u; i++)
            e += pow(10.0, s->blk[fr + i] / 10.0);
        e = 10.0 * log10(e / 4.0 + 1e-30);
        e4 = e > e4 ? e : e4;
    }
    (void)best;
    s->loud = e4;
    s->len_ms = (double)(last + 1u) * HOP * 1000.0 / SR;
    s->peak_db = pk;
    s->peak = r->peak;
    s->bad = r->bad;
    s->sounding = r->sounding;
    s->tail = pk > -300.0 && last + 1u >= s->nfr;
}

/* over frames [0, nf) (0: all) */
static double dist_n(const spec_t *a, const spec_t *b, uint32_t nf)
{
    uint32_t fr, k, n = a->nfr < b->nfr ? a->nfr : b->nfr;
    if (nf && nf < n)
        n = nf;
    double mx = -400.0, fl, num = 0.0, den = 0.0;
    for (fr = 0; fr < n; fr++)
        for (k = 0; k < NB; k++) {
            mx = a->cell[fr][k] > mx ? a->cell[fr][k] : mx;
            mx = b->cell[fr][k] > mx ? b->cell[fr][k] : mx;
        }
    fl = mx - FLOOR_DB;
    for (fr = 0; fr < n; fr++)
        for (k = 0; k < NB; k++) {
            double x = a->cell[fr][k] > fl ? a->cell[fr][k] : fl, y = b->cell[fr][k] > fl ? b->cell[fr][k] : fl;
            double w = ((x > y ? x : y) - fl) / FLOOR_DB;
            num += w * fabs(x - y);
            den += w;
        }
    return den > 0.0 ? num / den : 0.0;
}
#define ATK_FR 5u                     /* the attack: the first 5 hops (58 ms) */
static double dist(const spec_t *a, const spec_t *b) { return dist_n(a, b, 0); }
static double dist_atk(const spec_t *a, const spec_t *b) { return dist_n(a, b, ATK_FR); }

/* ---- selection ---- */
static const char *const ENAMES[ENG_COUNT] = ENGINE_NAMES;

static void norm(const char *in, char *out, uint32_t cap)
{
    uint32_t o = 0;
    for (; *in && o + 1u < cap; in++)
        if (*in != ' ' && *in != '_')
            out[o++] = (char)(*in >= 'a' && *in <= 'z' ? *in - 32 : *in);
    out[o] = 0;
}
static int same(const char *a, const char *b)
{
    char x[32], y[32];
    norm(a, x, sizeof x), norm(b, y, sizeof y);
    return !strcmp(x, y);
}
/* a comma list contains name */
static int in_list(const char *list, const char *name)
{
    char buf[512], *tok;
    if (!list)
        return 0;
    snprintf(buf, sizeof buf, "%s", list);
    for (tok = strtok(buf, ","); tok; tok = strtok(0, ","))
        if (same(tok, name))
            return 1;
    return 0;
}

#define MAXSET 32u
static uint32_t nset, set_id[MAXSET];
static int32_t set_val[MAXSET];
#define MAXWAV 32u
static uint32_t nwav;
static const char *wav_name[MAXWAV], *wav_par[MAXWAV];
static const char *out_dir = "build/knob_reach";

static int wav_wanted(const char *name, const char *par)
{
    uint32_t i;
    for (i = 0; i < nwav; i++)
        if (same(wav_name[i], name) && (!par || same(wav_par[i], par)))
            return 1;
    return 0;
}

static void put16(FILE *f, uint32_t v) { fputc((int)(v & 255u), f), fputc((int)(v >> 8 & 255u), f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xFFFFu), put16(f, v >> 16); }
static void write_wav(const char *name, const char *par, const char *pt, const float *x, uint32_t n)
{
    char a[32], b[32], path[1024];
    uint32_t i;
    FILE *f;
    norm(name, a, sizeof a), norm(par, b, sizeof b);
    for (i = 0; b[i]; i++)
        if (b[i] == '/' || b[i] == '.')
            b[i] = '-';
    snprintf(path, sizeof path, "%s/%s_%s_%s.wav", out_dir, a, b, pt);
    f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "knob_reach: cannot write %s\n", path);
        return;
    }
    fwrite("RIFF", 1, 4, f), put32(f, 36u + 2u * n), fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16u), put16(f, 1u), put16(f, 1u), put32(f, 44118u), put32(f, 88236u), put16(f, 2u), put16(f, 16u);
    fwrite("data", 1, 4, f), put32(f, 2u * n);
    for (i = 0; i < n; i++) {
        float v = x[i] != x[i] ? 0.0f : x[i] > 1.0f ? 1.0f : x[i] < -1.0f ? -1.0f : x[i];
        int32_t s = (int32_t)lrintf(v * 32767.0f);
        put16(f, (uint32_t)(uint16_t)(int16_t)s);
    }
    fclose(f);
    printf("  wrote %s\n", path);
}

/* ---- the measurement ---- */
typedef struct {
    const char *kind, *name, *par;
    uint32_t id;
    int32_t v[5];                     /* min, 25 %, def, 75 %, max */
    double d[4], dmm, atk, reach, dl[2], dt[2], noise;
    char flags[96], needs[48];
} row_t;

#define MAXROWS 1024u
static row_t rows[MAXROWS];
static uint32_t nrows;
static float buf[5][MAXF];
static spec_t sp[5], spn;

static void addflag(row_t *r, const char *f)
{
    size_t l = strlen(r->flags);
    snprintf(r->flags + l, sizeof r->flags - l, "%s%s", l ? "," : "", f);
}

static const char *const PT[5] = {"min", "25", "def", "75", "max"};

/* knobs that need a playing context one held note at velocity 100 does not give (a second note, a chord, another
 * velocity, another key, a second hit: VARY's per-hit humanise): flagged PLAY, their reach here says little */
static int is_play(const char *n)
{
    static const char *const P[] = {"GLIDE", "SLUR", "STRUM", "VEL", "VELO", "KEYTRK", "LEGATO", "PORTA", "VARY"};
    uint32_t i;
    for (i = 0; i < sizeof P / sizeof P[0]; i++)
        if (same(n, P[i]))
            return 1;
    return 0;
}
#define NEEDS_BELOW 1.5               /* knobs this weak get the context probe */

/* one table: kit (a drum model) or an engine; base: the context at the defaults */
static void measure(int kit, uint32_t key, const char *name, const ctx_t *base, uint32_t first, uint32_t nids)
{
    param_sel_t sel = {0, 0, {0, 0}};
    uint32_t id, p, len = kit ? drum_len : note_len;
    rstat_t r;
    double noise = -1.0;
    int defbad;
    uint32_t r0 = nrows;
    sel.engine = (uint8_t)(kit ? ENG_KIT : key), sel.drum = (uint8_t)(kit ? key : 0u);
    r = kit ? render_drum(key, base, buf[2], 0) : render_engine(key, base, buf[2]);
    analyse(buf[2], len, &r, &sp[2]);
    defbad = r.bad;
    if (kit) {
        rstat_t rn = render_drum(key, base, buf[0], 1);
        analyse(buf[0], len, &rn, &spn);
        noise = dist(&sp[2], &spn);
    }
    for (id = first; id < first + nids; id++) {
        const param_def_t *d = params_def(&sel, id);
        row_t *w;
        int wav;
        if (!d || nrows >= MAXROWS || (kit && pid_drum_k(id) < 0))
            continue;
        w = &rows[nrows++];
        memset(w, 0, sizeof *w);
        w->kind = kit ? "drum" : "engine", w->name = name, w->par = d->name, w->id = id, w->noise = noise;
        w->v[0] = d->min, w->v[4] = d->max, w->v[2] = base->p[id];
        w->v[1] = d->min + (int32_t)lrint((d->max - d->min) * 0.25);
        w->v[3] = d->min + (int32_t)lrint((d->max - d->min) * 0.75);
        if (d->fmt == PF_ENUM) {
            w->reach = -1.0;
            addflag(w, "ENUM");
            continue;
        }
        wav = wav_wanted(name, d->name);
        for (p = 0; p < 5u; p++) {
            ctx_t c = *base;
            if (p == 2u)
                continue;
            c.p[id] = w->v[p];
            if (w->v[p] == w->v[2] && !wav) {
                sp[p] = sp[2];
                continue;
            }
            r = kit ? render_drum(key, &c, buf[p], 0) : render_engine(key, &c, buf[p]);
            analyse(buf[p], len, &r, &sp[p]);
        }
        w->d[0] = dist(&sp[0], &sp[2]), w->d[1] = dist(&sp[1], &sp[2]);
        w->d[2] = dist(&sp[3], &sp[2]), w->d[3] = dist(&sp[4], &sp[2]);
        w->dmm = dist(&sp[0], &sp[4]);
        w->reach = w->d[0] > w->d[3] ? w->d[0] : w->d[3];
        w->reach = w->dmm > w->reach ? w->dmm : w->reach;
        w->atk = dist_atk(&sp[0], &sp[2]);
        w->atk = dist_atk(&sp[4], &sp[2]) > w->atk ? dist_atk(&sp[4], &sp[2]) : w->atk;
        w->atk = dist_atk(&sp[0], &sp[4]) > w->atk ? dist_atk(&sp[0], &sp[4]) : w->atk;
        if (0.5 * w->atk > w->reach)  /* a change in the attack alone counts half */
            w->reach = 0.5 * w->atk;
        if (is_play(d->name))
            addflag(w, "PLAY");
        w->dl[0] = sp[0].loud - sp[2].loud, w->dl[1] = sp[4].loud - sp[2].loud;
        w->dt[0] = sp[0].len_ms - sp[2].len_ms, w->dt[1] = sp[4].len_ms - sp[2].len_ms;
        if (w->reach < 0.05)
            addflag(w, "ZERO");
        if (kit && w->reach < 2.0 * noise && w->reach >= 0.05)
            addflag(w, "NOISY");
        for (p = 0; p < 5u; p++) {
            char f[24];
            if (sp[p].bad || (p == 2u && defbad)) {
                snprintf(f, sizeof f, "NAN@%s", PT[p]);
                addflag(w, f);
            }
            if (sp[p].peak > 1.0f) {
                snprintf(f, sizeof f, "CLIP@%s:%.2f", PT[p], sp[p].peak);
                addflag(w, f);
            }
            if (sp[p].peak < 1e-4f) {
                snprintf(f, sizeof f, "SILENT@%s", PT[p]);
                addflag(w, f);
            }
            if (sp[p].sounding && sp[p].tail) {
                snprintf(f, sizeof f, "LONG@%s", PT[p]);
                addflag(w, f);
            }
        }
        if (wav)
            for (p = 0; p < 5u; p++)
                write_wav(name, d->name, PT[p], buf[p], len);
    }
    /* the weak ones: does another knob, at its min or max, wake them? (d(min, max) of the weak knob, with the
     * other one moved; the strongest such context is noted when it at least doubles the reach and passes 1 dB) */
    for (; r0 < nrows; r0++) {
        row_t *w = &rows[r0];
        double best = 0.0;
        uint32_t j, e;
        if (w->reach < 0.0 || w->reach >= NEEDS_BELOW)
            continue;
        for (j = first; j < first + nids; j++) {
            const param_def_t *dj = params_def(&sel, j);
            uint32_t ne;
            if (!dj || j == w->id)
                continue;
            ne = dj->fmt == PF_ENUM ? (uint32_t)(dj->max - dj->min + 1) : 2u;   /* a picker: every choice */
            for (e = 0; e < ne && e < 16u; e++) {
                ctx_t c = *base;
                rstat_t ra, rb;
                double dd, da;
                c.p[j] = dj->fmt == PF_ENUM ? dj->min + (int32_t)e : e ? dj->max : dj->min;
                if (c.p[j] == base->p[j])
                    continue;
                c.p[w->id] = w->v[0];
                ra = kit ? render_drum(key, &c, buf[0], 0) : render_engine(key, &c, buf[0]);
                analyse(buf[0], len, &ra, &sp[0]);
                c.p[w->id] = w->v[4];
                rb = kit ? render_drum(key, &c, buf[4], 0) : render_engine(key, &c, buf[4]);
                analyse(buf[4], len, &rb, &sp[4]);
                dd = dist(&sp[0], &sp[4]);
                da = 0.5 * dist_atk(&sp[0], &sp[4]);
                dd = da > dd ? da : dd;
                if (dd > best) {
                    best = dd;
                    snprintf(w->needs, sizeof w->needs, "%s=%d:%.1f", dj->name, c.p[j], dd);
                }
            }
        }
        if (!(best > 1.0 && best > 2.0 * w->reach))
            w->needs[0] = 0;
    }
}

static void base_ctx(int kit, uint32_t key, ctx_t *c)
{
    param_sel_t sel = {0, 0, {0, 0}};
    uint32_t id, i;
    sel.engine = (uint8_t)(kit ? ENG_KIT : key), sel.drum = (uint8_t)(kit ? key : 0u);
    for (id = 0; id < PID_COUNT; id++) {
        const param_def_t *d = params_def(&sel, id);
        c->p[id] = d ? d->def : 0;
    }
    if (kit)
        c->p[KP_MODEL & 127u] = (int32_t)key;
    for (i = 0; i < nset; i++)
        c->p[set_id[i] & 127u] = set_val[i];
}

static int cmp(const void *a, const void *b)
{
    const row_t *x = (const row_t *)a, *y = (const row_t *)b;
    int ex = x->reach < 0.0, ey = y->reach < 0.0;
    if (ex != ey)
        return ex - ey;
    return x->reach < y->reach ? -1 : x->reach > y->reach ? 1 : 0;
}

static void write_f32(const char *path, const float *x, uint32_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "knob_reach: cannot write %s\n", path);
        exit(1);
    }
    fwrite("RIFF", 1, 4, f), put32(f, 36u + 4u * n), fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16u), put16(f, 3u), put16(f, 1u), put32(f, 44118u), put32(f, 176472u), put16(f, 4u), put16(f, 32u);
    fwrite("data", 1, 4, f), put32(f, 4u * n);
    fwrite(x, 4, n, f);
    fclose(f);
}

/* this tool's WAVs only (a 44-byte header, mono, float or 16-bit) */
static uint32_t read_wav(const char *path, float *x, uint32_t cap)
{
    unsigned char h[44];
    uint32_t n = 0;
    FILE *f = fopen(path, "rb");
    if (!f || fread(h, 1, 44, f) != 44) {
        fprintf(stderr, "knob_reach: cannot read %s\n", path);
        exit(1);
    }
    if (h[20] == 3) {
        n = (uint32_t)fread(x, 4, cap, f);
    } else {
        int16_t v;
        while (n < cap && fread(&v, 2, 1, f) == 1)
            x[n++] = (float)v / 32767.0f;
    }
    fclose(f);
    return n;
}

static int compare(const char *a, const char *b)
{
    uint32_t na = read_wav(a, buf[0], MAXF), nb = read_wav(b, buf[1], MAXF), n, i;
    rstat_t ra = {0.0f, 0, 0}, rb = {0.0f, 0, 0};
    double md = 0.0;
    for (i = 0; i < MAXF; i++) {
        if (i >= na)
            buf[0][i] = 0.0f;
        if (i >= nb)
            buf[1][i] = 0.0f;
    }
    n = (na > nb ? na : nb) / HOP * HOP;
    for (i = 0; i < n; i++)
        md = fabs((double)buf[0][i] - buf[1][i]) > md ? fabs((double)buf[0][i] - buf[1][i]) : md;
    scan(buf[0], n, &ra), scan(buf[1], n, &rb);
    analyse(buf[0], n, &ra, &sp[0]);
    analyse(buf[1], n, &rb, &sp[1]);
    printf("%.2f\t%.1f\t%.3f\t%.3f\n", dist(&sp[0], &sp[1]), md > 0.0 ? 20.0 * log10(md) : -999.0, ra.peak, rb.peak);
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: knob_reach [--out DIR] [--engine A,B] [--model A,B] [--set ID=VAL] [--note N]\n"
                    "                  [--wav NAME PARAM] [--tsv FILE]   (see the header of tools/knob_reach.c)\n");
    exit(2);
}

int main(int argc, char **argv)
{
    const char *eng_f = 0, *mod_f = 0, *tsv = 0, *hit = 0, *cmp_a = 0, *cmp_b = 0;
    char path[1024], filt[256] = "";
    uint32_t e, m, i, nmeas = 0;
    int a;
    FILE *f;
    struct timespec t0, t1;
    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--out") && a + 1 < argc)
            out_dir = argv[++a];
        else if (!strcmp(argv[a], "--engine") && a + 1 < argc)
            eng_f = argv[++a];
        else if (!strcmp(argv[a], "--model") && a + 1 < argc)
            mod_f = argv[++a];
        else if (!strcmp(argv[a], "--tsv") && a + 1 < argc)
            tsv = argv[++a];
        else if (!strcmp(argv[a], "--note") && a + 1 < argc)
            note_override = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--set") && a + 1 < argc && nset < MAXSET) {
            const char *s = argv[++a], *q = strchr(s, '=');
            if (!q)
                usage();
            set_id[nset] = (uint32_t)atoi(s), set_val[nset++] = atoi(q + 1);
        } else if (!strcmp(argv[a], "--hit") && a + 1 < argc) {
            hit = argv[++a];
        } else if (!strcmp(argv[a], "--cmp") && a + 2 < argc) {
            cmp_a = argv[++a], cmp_b = argv[++a];
        } else if (!strcmp(argv[a], "--wav") && a + 2 < argc && nwav < MAXWAV) {
            wav_name[nwav] = argv[++a], wav_par[nwav++] = argv[++a];
        } else
            usage();
    }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    note_len = (uint32_t)(NOTE_S * SR) / GROOVE_BLOCK * GROOVE_BLOCK;
    hold_len = (uint32_t)(HOLD_S * SR) / GROOVE_BLOCK * GROOVE_BLOCK;
    drum_len = (uint32_t)(DRUM_S * SR) / GROOVE_BLOCK * GROOVE_BLOCK;
    analysis_init();
    if (cmp_a)
        return compare(cmp_a, cmp_b);
    fresh();
    if (hit) {                        /* the one model --model names, at its defaults and the --set values */
        for (m = 0; m < DRUM_COUNT; m++)
            if (in_list(mod_f, DRUM_NAMES[m])) {
                ctx_t c;
                rstat_t r;
                base_ctx(1, m, &c);
                r = render_drum(m, &c, buf[2], 0);
                write_f32(hit, buf[2], drum_len);
                printf("%s\t%.3f%s\n", DRUM_NAMES[m], r.peak, r.bad ? "\tNAN" : "");
                return 0;
            }
        fprintf(stderr, "knob_reach: --hit needs --model\n");
        return 1;
    }
    for (e = 0; e < ENG_COUNT; e++) {
        ctx_t c;
        int pick = eng_f || mod_f || nwav ? in_list(eng_f, ENAMES[e]) || wav_wanted(ENAMES[e], 0) : 1;
        if (e == ENG_KIT || e == ENG_MIDI || !ENG_TAKES(e) || !pick)
            continue;
        fresh();
        base_ctx(0, e, &c);
        measure(0, e, ENAMES[e], &c, PID_ENGINE, 16u);
        nmeas++;
        printf("  %s\n", ENAMES[e]);
        fflush(stdout);
    }
    for (m = 0; m < DRUM_COUNT; m++) {
        ctx_t c;
        int pick = eng_f || mod_f || nwav ? in_list(eng_f, "KIT") || in_list(mod_f, DRUM_NAMES[m])
                                                || wav_wanted(DRUM_NAMES[m], 0)
                                          : 1;
        if (!pick)
            continue;
        fresh();
        base_ctx(1, m, &c);
        measure(1, m, DRUM_NAMES[m], &c, PID_DRUM, PID_KIT_N);   /* (its model's: measure skips the mix's ids) */
        nmeas++;
    }
    if (!nmeas) {
        fprintf(stderr, "knob_reach: nothing matched the filter\n");
        return 1;
    }
    qsort(rows, nrows, sizeof rows[0], cmp);
    if (eng_f || mod_f || nwav) {
        char x[128];
        snprintf(filt, sizeof filt, "_%s%s%s", eng_f ? eng_f : "", eng_f && mod_f ? "_" : "", mod_f ? mod_f : "");
        if (!eng_f && !mod_f) {
            norm(wav_name[0], x, sizeof x);
            snprintf(filt, sizeof filt, "_wav_%s", x);
        }
        for (i = 0; filt[i]; i++)
            if (filt[i] == ',' || filt[i] == ' ' || filt[i] == '/')
                filt[i] = '-';
    }
    if (tsv)
        snprintf(path, sizeof path, "%s", tsv);
    else
        snprintf(path, sizeof path, "%s/knob_reach%s.tsv", out_dir, filt);
    f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "knob_reach: cannot write %s\n", path);
        return 1;
    }
    fprintf(f, "kind\tname\tparam\tid\tmin\tdef\tmax\treach_db\td_min\td_25\td_75\td_max\td_minmax\tloud_min_db"
               "\tloud_max_db\tlen_min_ms\tlen_max_ms\tnoise_db\tattack_db\tneeds\tflags\n");
    for (i = 0; i < nrows; i++) {
        const row_t *w = &rows[i];
        if (w->reach < 0.0) {
            fprintf(f, "%s\t%s\t%s\t%u\t%d\t%d\t%d\t\t\t\t\t\t\t\t\t\t\t\t\t\t%s\n", w->kind, w->name, w->par, w->id,
                    w->v[0], w->v[2], w->v[4], w->flags);
            continue;
        }
        fprintf(f, "%s\t%s\t%s\t%u\t%d\t%d\t%d\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%+.1f\t%+.1f\t%+.0f\t%+.0f\t", w->kind,
                w->name, w->par, w->id, w->v[0], w->v[2], w->v[4], w->reach, w->d[0], w->d[1], w->d[2], w->d[3],
                w->dmm, w->dl[0], w->dl[1], w->dt[0], w->dt[1]);
        if (w->noise >= 0.0)
            fprintf(f, "%.2f", w->noise);
        fprintf(f, "\t%.2f\t%s\t%s\n", w->atk, w->needs, w->flags);
    }
    fclose(f);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("knob_reach: %u knobs in %.1f s -> %s\n", nrows,
           (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9, path);
    return 0;
}
