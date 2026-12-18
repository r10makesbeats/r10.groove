/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* r10.groove_render: a project (a .r10g backup: the bytes a save writes, store/projfile.h) rendered on the computer by
 * the firmware's own machine (app/src: the sequencer, the voices, the FX, the mix), into WAV stems and a MIDI file per
 * pattern (docs/FIRST-PLAY.md § Export and backup, docs/DESIGN.md § Export). Host only: built by ./build.sh --host
 * into app/build/host/r10.groove_render; libc and doubles are fine here (never in the firmware).
 *
 *   r10.groove_render PROJECT.r10g OUTDIR [--loops N] [--master on|off] [--rate 44100|48000] [--seed N] [--jobs N]
 *                     [--patterns 1,3] [--premaster] [--source TEXT] [--no-stems]
 *   r10.groove_render --starter FILE          the factory project (the starter beat) as a .r10g
 *
 * For every pattern with a trig, a folder P01 .. P16:
 *   master.wav        the whole mix through the master chain, as the FM-1 plays it (before its MASTER pot)
 *   T1 KIT.wav ...    a stem per track that played: the whole project renders each pass, but only that track reaches
 *                     the output and the send buses (its share of the delay and the reverb is in it; DUCK still keys
 *                     from every track); --master off (default): before the master chain (the stems sum to the mix
 *                     before it, premaster.wav with --premaster); on: each through the master chain on its own
 *   T1 KIT/kick.wav   a kit's sounds each alone the same way (the others' voices play silent)
 *   pattern.mid       SMF type 1: the tempo, a track per track (named), the notes as that render played them
 *                     (swing, micro-timing, ratchets, arps, conditions, probability: the same seed); kit sounds as
 *                     drum notes on channel 10 by model, the melodic tracks on channels 1..8
 * and README.txt at the top (tempo, swing, scale, the tracks, each pattern's length).
 *
 * Length: the longest track x the loops (4), made up to where every track's loop lines up again when that cycle is
 * 16 bars or less. A cycle of pre-roll plays first and the capture starts after it, so the tails of the loop before
 * are in the file and it loops seamlessly. The machine runs at the FM-1's rate (GROOVE_SR, 44,117.6 Hz); the capture
 * is resampled (Kaiser-windowed sinc, 256 taps) to exactly 44,100 or 48,000 Hz, so the files sit on a DAW's tempo
 * grid; 24-bit WAV. Each pass is its own process (fork) from one machine set up once: every pass starts from the same
 * bits (the engines' statics, the dice), so the stems line up with the mix sample for sample. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "groove.h"
#include "core/core.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "store/projfile.h"

/* ------------------------------------------------------------------ the machine (as app.c sets it up) --- */
static project_t prj;
static pattern_t pats[2], scratch;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static core_t core;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u];
static uint32_t piano_mem[GROOVE_PIANO_SLOTS * PIANO_SLOT_BYTES / 4u];
static uint32_t fx_mem[MIX_MEM_BYTES / 4u];
static mix_bufs_t mixbuf;

static const char *const ENG[ENG_COUNT] = ENGINE_NAMES;
/* a kit sound's WAV is named for its model: one name a model, in id order (append with the model: the check below
 * fails the build otherwise; until 0.5.8 the FX family's 46-52 had none, so two FX sounds of a kit both wrote
 * "(null).wav" and the parallel passes decided which one stayed) */
static const char *const DRUM[] = {"kick", "snare", "clap", "closed hat", "open hat", "shaker", "low tom",
                                             "mid tom", "high tom", "conga", "bongo", "cowbell", "clave", "rim",
                                             "tambourine", "timbale", "guiro", "cabasa", "triangle", "woodblock",
                                             "snap", "thump kick", "boom kick", "knock kick", "smack snare",
                                             "hands clap", "tock rim", "thud tom", "clang bell", "clack", "rattle",
                                             "tight hat", "loose hat", "wash cymbal", "zap kick", "bend tom",
                                             "spark snare", "chip hat", "glass hat", "sheen cymbal", "skin kick",
                                             "shell tom", "taut snare", "seeds", "edge rim", "bronze cymbal",
                                             "laser", "siren", "airhorn", "riser", "arcade", "alarm", "impact",
                                             "punch kick", "bite snare", "slap clap", "swoop tom",
                                             "stick rim", "puck kick", "snip snare", "bonk tom", "bloom kick", "shot snare",
                                             "crowd clap", "donk cowbell", "plunk tom", "palm conga",
                                             "snick hat", "fizz hat", "chick hat", "swish hat"};
typedef char render_drum_names[sizeof DRUM / sizeof *DRUM == DRUM_COUNT ? 1 : -1];
/* the export's drum notes (General MIDI percussion): the firmware's MIDI-out table (engines/engine.c DRUM_GM_NOTE)
 * but for the toms, spread over the usual three (41 / 45 / 48) */
static uint32_t drum_note(uint32_t model)
{
    if (model == DRUM_LTOM)
        return 41;
    if (model == DRUM_MTOM)
        return 45;
    if (model == DRUM_HTOM)
        return 48;
    return model < DRUM_COUNT ? DRUM_GM_NOTE[model] : 36u;
}

static void die(const char *a, const char *b)
{
    fprintf(stderr, "r10.groove_render: %s%s\n", a, b ? b : "");
    exit(2);
}

static void machine_init(void)
{
    static const core_hooks_t HK = {0, 0, 0, 0, 0, 0, 0};   /* one core, no MIDI out, no clock */
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    piano_attach(piano_mem, sizeof piano_mem);
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    core_attach(&core, fx_mem, sizeof fx_mem, &mixbuf);
}

/* ------------------------------------------------------------------------------------------ files --- */
static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    long len;
    if (!f)
        die("cannot read ", path);
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc((size_t)len + 1u);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len)
        die("cannot read ", path);
    fclose(f);
    *n = (size_t)len;
    return b;
}

static void mkdirs(const char *path)
{
    char t[4096];
    size_t i;
    snprintf(t, sizeof t, "%s", path);
    for (i = 1; t[i]; i++)
        if (t[i] == '/') {
            t[i] = 0;
            mkdir(t, 0755);
            t[i] = '/';
        }
    if (mkdir(t, 0755) && errno != EEXIST)
        die("cannot make ", path);
}

static void put16(FILE *f, uint32_t v) { fputc((int)(v & 255u), f), fputc((int)(v >> 8 & 255u), f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xFFFFu), put16(f, v >> 16); }

/* 24-bit stereo PCM; the samples past +-1 clipped (counted) */
static long write_wav(const char *path, const float *l, const float *r, size_t n, uint32_t rate)
{
    FILE *f = fopen(path, "wb");
    size_t i;
    long clipped = 0;
    if (!f)
        die("cannot write ", path);
    fwrite("RIFF", 1, 4, f);
    put32(f, (uint32_t)(36u + n * 6u));
    fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16);
    put16(f, 1);
    put16(f, 2);
    put32(f, rate);
    put32(f, rate * 6u);
    put16(f, 6);
    put16(f, 24);
    fwrite("data", 1, 4, f);
    put32(f, (uint32_t)(n * 6u));
    for (i = 0; i < 2u * n; i++) {
        double v = (i & 1u) ? r[i / 2u] : l[i / 2u];
        long q;
        if (v > 1.0 || v < -1.0)
            clipped++;
        v = v > 1.0 ? 1.0 : v < -1.0 ? -1.0 : v;
        q = lrint(v * 8388607.0);
        fputc((int)(q & 255), f), fputc((int)(q >> 8 & 255), f), fputc((int)(q >> 16 & 255), f);
    }
    fclose(f);
    return clipped;
}

/* ------------------------------------------------------------------------------------ resampling --- */
/* a Kaiser-windowed sinc, RS_W input frames each side (256 taps), RS_OS phases a frame (linear between): the
 * passband flat to about 20.9 kHz, everything past the lower Nyquist 100 dB down */
#define RS_W 128
#define RS_OS 512
static double *rs_tab;
static double rs_bessel0(double x)
{
    double s = 1.0, t = 1.0;
    int k;
    for (k = 1; k < 40; k++) {
        t *= (x / (2.0 * k)) * (x / (2.0 * k));
        s += t;
    }
    return s;
}

static void rs_init(double fs_in, double fs_out)
{
    double fc = ((fs_in < fs_out ? fs_in : fs_out) * 0.5 - 600.0) / fs_in;   /* cycles a frame of the input */
    double beta = 10.0, i0b = rs_bessel0(beta);
    size_t i, n = (size_t)(2 * RS_W * RS_OS + 2);
    rs_tab = malloc(n * sizeof *rs_tab);
    for (i = 0; i < n; i++) {
        double u = (double)i / RS_OS - RS_W, w = u / RS_W, s;
        s = u == 0.0 ? 2.0 * fc : sin(2.0 * M_PI * fc * u) / (M_PI * u);
        rs_tab[i] = fabs(w) >= 1.0 ? 0.0 : s * rs_bessel0(beta * sqrt(1.0 - w * w)) / i0b;
    }
}

static double rs_h(double u)          /* the kernel at u frames from the centre */
{
    double p = (u + RS_W) * RS_OS, f;
    size_t i;
    if (p <= 0.0 || p >= 2.0 * RS_W * RS_OS)
        return 0.0;
    i = (size_t)p;
    f = p - (double)i;
    return rs_tab[i] + (rs_tab[i + 1u] - rs_tab[i]) * f;
}

/* out[k] = the input at frame t0 + k * step (x has frames 0..nx-1; outside: silence) */
static void resample(const float *x, size_t nx, double t0, double step, float *out, size_t nout)
{
    size_t k;
    for (k = 0; k < nout; k++) {
        double t = t0 + (double)k * step, acc = 0.0, fr;
        long i0 = (long)floor(t), j;
        fr = t - (double)i0;
        for (j = -RS_W + 1; j <= RS_W; j++) {
            long i = i0 + j;
            if (i >= 0 && (size_t)i < nx)
                acc += x[i] * rs_h((double)j - fr);
        }
        out[k] = (float)acc;
    }
}

/* ---------------------------------------------------------------------------------- the patterns --- */
typedef struct {
    uint32_t idx, active;             /* active: a bit per track with a trig */
    uint32_t loop, cycle, steps, pre; /* steps: the longest active track; cycle: where all line up (0: over 16 bars);
                                       * steps: the capture; pre: the pre-roll */
    uint32_t bar, beats, unit;        /* the pattern's bar in steps and its time signature (unit: 4, 8, 16) */
    uint32_t mute;                    /* the pattern's own track mutes (what its export plays with MUTES PATTERN) */
    uint32_t bpm, swing, scale, root; /* 0.4.0: the pattern's own tempo, swing and key */
} pat_t;

static uint32_t gcd(uint32_t a, uint32_t b)
{
    while (b) {
        uint32_t t = a % b;
        a = b, b = t;
    }
    return a;
}

/* the loop-length rule (docs/DESIGN.md § Export): every active track's length, or its RESET when on (0.3.2: where it
 * repeats), and the step-FX lane's, the pattern's master length, when it has entries. Since 0.3.8 in ticks of 1/24
 * 16th: a track's loop is its length in time (its SPEED: LEN x 24 / speed), the cycle the first point where every
 * loop and the 16th grid line up (the render is whole 16ths), the longest track made up to a whole 16th, and a bar
 * the pattern's own (its time signature). Every track 1x in 4/4: the steps it always gave */
static void pattern_lengths(const pattern_t *p, uint32_t active, uint32_t loops, pat_t *o)
{
    uint32_t t, lcm = PTICKS, lmax = 1, total;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (active >> t & 1u) {
            uint32_t n = p->trk[t].reset ? p->trk[t].reset * PTICKS
                                         : (p->trk[t].len ? p->trk[t].len : 16u) * ptrack_ticks(&p->trk[t]);
            uint32_t st = (n + PTICKS - 1u) / PTICKS;
            lmax = st > lmax ? st : lmax;
            lcm = lcm > 4096u * PTICKS ? lcm : lcm / gcd(lcm, n) * n;
        }
    if (pattern_sfx_count(p)) {
        uint32_t st = pattern_master_len(p), n = st * PTICKS;   /* (the lane goes round with the pattern) */
        lmax = st > lmax ? st : lmax;
        lcm = lcm > 4096u * PTICKS ? lcm : lcm / gcd(lcm, n) * n;
    }
    lcm /= PTICKS;                    /* (whole 16ths: the grid is in the cycle) */
    o->bar = pattern_bar(p);
    o->beats = pattern_beats(p);
    o->unit = 16u / pattern_beat(p);
    o->loop = lmax;
    o->cycle = lcm <= 16u * o->bar ? lcm : 0u;
    total = lmax * loops;
    if (o->cycle)
        total = (total + o->cycle - 1u) / o->cycle * o->cycle;
    o->steps = total;
    o->pre = o->cycle ? o->cycle : lmax;
}

/* 0.4.0: every pattern has its own sounds (engines, kits, tempo: docs/DESIGN.md § The pattern's sounds). Whatever
 * reads the project for a pattern (its lanes, its tempo, its tracks' kinds) picks that pattern first: stopped, the
 * machine has its sounds at once, as the FM-1 does */
/* a track's stem name: its number and its engine in the pattern on show (0.4.0: every pattern has its own sounds,
 * so a track can be a KIT in one pattern and MALLETS in the next) */
static char track_name[GROOVE_TRACKS][32];
static void stem_name(char *out, size_t n, uint32_t t)
{
    uint32_t e = prj.trk[t].engine;
    snprintf(out, n, "T%u %s", t + 1u, e < ENG_COUNT ? ENG[e] : "?");
}

static void on_pattern(uint32_t idx)
{
    uint32_t t;
    if (core_pick_pattern(&core, idx) < 0)
        die("a pattern does not unpack", 0);
    for (t = 0; t < GROOVE_TRACKS; t++)   /* (0.5.8: the stems, kit folders and MIDI tracks take this pattern's
                                           * engines; until then the loaded pattern's named every pattern's) */
        stem_name(track_name[t], sizeof track_name[t], t);
}

static int pattern_scan(uint32_t idx, uint32_t loops, pat_t *o)
{
    uint32_t blen, t, l, s, active = 0;
    const uint8_t *b = sset_bank_pattern(&prj, idx, &blen);   /* (0.4.0: the pattern's bytes; its sounds follow them) */
    if (!b || !blen || pattern_unpack(&scratch, b, blen))
        return 0;
    on_pattern(idx);                  /* (its own kits and tracks: which lanes are whose) */
    for (t = 0; t < GROOVE_TRACKS; t++) {
        uint32_t nl = project_lanes(&prj, t);   /* (a SIZE 22 kit: both sections) */
        uint32_t len = scratch.trk[t].len ? scratch.trk[t].len : 16u;
        for (l = 0; l < nl; l++)
            for (s = 0; s < len; s++)
                if (pattern_step_c(&scratch, project_track_lane(&prj, t, l), s)->flags & SF_TRIG)
                    active |= 1u << t;
    }
    if (!active)
        return 0;
    o->idx = idx;
    o->active = active;
    o->mute = scratch.mute;
    o->bpm = prj.bpm, o->swing = prj.swing, o->scale = prj.scale, o->root = prj.root;
    pattern_lengths(&scratch, active, loops, o);
    return 1;
}

/* ----------------------------------------------------------------------------------- one pass --- */
enum { PASS_MASTER, PASS_PREMASTER, PASS_TRACK, PASS_SOUND };
typedef struct {
    uint32_t kind, track, lane;
    char path[4096];
} pass_t;

typedef struct {
    uint32_t loops, rate, master_on, seed, has_seed, jobs, stems, premaster;
} opts_t;

static uint64_t kit_lanes(uint32_t t)  /* a bit per lane of track t's kit (0: not a kit; 34 lanes: 64 bits) */
{
    uint64_t m = 0;
    uint32_t s;
    if (!project_is_kit(&prj, t))
        return 0;
    for (s = 0; s < project_lanes(&prj, t); s++)
        m |= (uint64_t)1u << project_track_lane(&prj, t, s);
    return m;
}

static void lane_words(uint32_t w[2], uint64_t m) { w[0] = (uint32_t)m, w[1] = (uint32_t)(m >> 32); }

typedef struct { uint32_t frame; seq_ev_t e; } evrec_t;
static evrec_t *evs;
static size_t nevs, cap_evs;

/* the machine from its set-up state (a fresh process): the pattern picked, playing, frames rendered into l, r; the
 * note events kept (with absolute frames) when keep */
static void render_pass(const pass_t *ps, const pat_t *pt, const opts_t *o, float *l, float *r, size_t frames,
                        int keep)
{
    float bl[GROOVE_BLOCK], br[GROOVE_BLOCK];
    size_t at = 0;
    uint32_t t;
    uint64_t all_kits = 0;
    if (core_pick_pattern(&core, pt->idx) < 0)
        die("a pattern does not unpack", 0);
    prj.rec.click_lvl = 0;            /* (no metronome in an export) */
    if (o->has_seed)
        prj.seed = o->seed;
    core.gov.ratio[GOV_C1] = core.gov.ratio[GOV_C2] = core.gov.ratio[GOV_SER] = 0.0f;   /* (no governor: the computer
                                                                                         * has the time; every pass
                                                                                         * alike) */
    for (t = 0; t < GROOVE_TRACKS; t++)
        all_kits |= kit_lanes(t);
    core.mix.no_master = (uint8_t)(ps->kind == PASS_PREMASTER || (ps->kind >= PASS_TRACK && !o->master_on));
    if (ps->kind >= PASS_TRACK) {
        core.mix.quiet = (uint16_t)(~(1u << ps->track) & ((1u << GROOVE_TRACKS) - 1u));
        lane_words(core.vp.nosend, all_kits & ~kit_lanes(ps->track));
        lane_words(core.vp.quiet, ps->kind == PASS_SOUND ? kit_lanes(ps->track) & ~((uint64_t)1u << ps->lane) : 0u);
    }
    core_play(&core);
    while (at < frames) {
        size_t n = frames - at < GROOVE_BLOCK ? frames - at : GROOVE_BLOCK, i;
        core.mix.idle[0] = core.mix.idle[1] = 0;   /* (the send buses never skipped: every pass's returns alike) */
        core_render(&core, bl, br, (uint32_t)n);
        for (i = 0; i < n; i++)
            l[at + i] = bl[i], r[at + i] = br[i];
        if (keep)
            for (i = 0; i < core.blk_ev; i++) {
                const seq_ev_t *e = &core.ev[i];
                if (e->type != EV_NOTE_ON && e->type != EV_NOTE_OFF)
                    continue;
                if (nevs == cap_evs) {
                    cap_evs = cap_evs ? cap_evs * 2u : 4096u;
                    evs = realloc(evs, cap_evs * sizeof *evs);
                }
                evs[nevs].frame = (uint32_t)(at + (size_t)(e->at > 0 ? e->at : 0));
                evs[nevs++].e = *e;
            }
        at += n;
    }
}

/* ----------------------------------------------------------------------------------------- MIDI --- */
typedef struct { uint8_t *b; size_t n, cap; } buf_t;
static void bput(buf_t *b, uint32_t v)
{
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2u : 1024u;
        b->b = realloc(b->b, b->cap);
    }
    b->b[b->n++] = (uint8_t)v;
}
static void bvar(buf_t *b, uint32_t v)   /* a variable-length quantity */
{
    uint8_t t[5];
    int k = 0;
    t[k++] = (uint8_t)(v & 127u);
    while (v >>= 7)
        t[k++] = (uint8_t)(0x80u | (v & 127u));
    while (k)
        bput(b, t[--k]);
}
static void bstr(buf_t *b, uint32_t type, const char *s)
{
    size_t i, n = strlen(s);
    bput(b, 0), bput(b, 0xFF), bput(b, type);
    bvar(b, (uint32_t)n);
    for (i = 0; i < n; i++)
        bput(b, (uint8_t)s[i]);
}

typedef struct { uint32_t tick, on, ch, note, vel; } mev_t;
static int mev_cmp(const void *a, const void *b)
{
    const mev_t *x = a, *y = b;
    if (x->tick != y->tick)
        return x->tick < y->tick ? -1 : 1;
    if (x->on != y->on)
        return x->on ? 1 : -1;        /* (an off before an on at the same tick: a repeated note stays two) */
    if (x->note != y->note)           /* (then a total order, low notes first: qsort is not stable and libcs differ,
                                       * so the browser's renderer writes the same bytes as this one) */
        return x->note < y->note ? -1 : 1;
    if (x->vel != y->vel)
        return x->vel < y->vel ? -1 : 1;
    return 0;
}

/* the notes of the capture (frames cap0 .. cap0 + capn of the pass) into an SMF type 1 */
static void write_midi(const char *path, size_t cap0, size_t capn, uint32_t active)
{
    const double tpf = (double)prj.bpm / 60.0 * 960.0 / (double)GROOVE_SR;   /* ticks a frame */
    const double spp = (double)core.seq.tp.samples_per_step;
    FILE *f = fopen(path, "wb");
    buf_t trk[GROOVE_TRACKS + 1];
    uint32_t t, ntr = 1, usq = (uint32_t)lrint(60000000.0 / prj.bpm);
    size_t i;
    memset(trk, 0, sizeof trk);
    if (!f)
        die("cannot write ", path);
    bstr(&trk[0], 3, "r10.groove");
    bput(&trk[0], 0), bput(&trk[0], 0xFF), bput(&trk[0], 0x51), bput(&trk[0], 3);
    bput(&trk[0], usq >> 16 & 255u), bput(&trk[0], usq >> 8 & 255u), bput(&trk[0], usq & 255u);
    {   /* the pattern's time signature: BEATS, the UNIT as a power of two, MIDI clocks a click (a beat of the
         * UNIT), 8 32nds a quarter. 4/4: 4, 2, 24, 8 */
        const pattern_t *pp = core_pat(&core);
        uint32_t beat = pattern_beat(pp);
        bput(&trk[0], 0), bput(&trk[0], 0xFF), bput(&trk[0], 0x58), bput(&trk[0], 4);
        bput(&trk[0], pattern_beats(pp)), bput(&trk[0], beat == 4u ? 2u : beat == 2u ? 3u : 4u);
        bput(&trk[0], 6u * beat), bput(&trk[0], 8);
    }
    for (t = 0; t < GROOVE_TRACKS; t++) {
        mev_t *m = 0;
        size_t nm = 0, cm = 0, k;
        /* (channel 10 is the drums': tracks 10-12 on 11-13) */
        uint32_t last = 0, ch = project_is_kit(&prj, t) ? 9u : t < 9u ? t : t + 1u;
        if (!(active >> t & 1u))
            continue;
        for (i = 0; i < nevs; i++) {
            const evrec_t *a = &evs[i];
            size_t j, off;
            uint32_t note, vel, ton, toff;
            /* (the capture's edges are whole frames, the loop's are not always: 14 steps at 120 BPM end 0.88 of a
             * frame on, and the note on that step is the frame before the rounded edge. A note a frame before the
             * capture is its first tick's, one on its last frame the next pass's: since 0.3.8, when a bar of 7/8
             * made it common; a loop of whole bars of 4/4 has no note there) */
            if (a->e.type != EV_NOTE_ON || GROOVE_TRK(a->e.track) != t || a->frame + 1u < cap0
                || a->frame + 1u >= cap0 + capn)
                continue;
            off = cap0 + capn;        /* its note-off: the first off of the same lane and note after it */
            for (j = i + 1u; j < nevs; j++)
                if (evs[j].e.type == EV_NOTE_OFF && evs[j].e.lane == a->e.lane && evs[j].e.note == a->e.note
                    && GROOVE_TRK(evs[j].e.track) == t) {
                    off = evs[j].frame;
                    break;
                }
            if (j == nevs && project_is_kit(&prj, t))   /* (a hit with no off: a 16th) */
                off = a->frame + (size_t)spp;
            if (off > cap0 + capn)
                off = cap0 + capn;
            if (project_is_kit(&prj, t)) {
                const ksound_t *ks = project_lane_ks(&prj, a->e.lane);   /* (a SIZE 22 kit's too) */
                note = drum_note(ks_model(ks->p));
            } else {
                note = a->e.note & 127u;
            }
            vel = a->e.pid ? a->e.vel + 20u : a->e.vel;
            vel = vel > 127u ? 127u : vel < 1u ? 1u : vel;
            ton = (uint32_t)lrint((double)(a->frame > cap0 ? a->frame - cap0 : 0u) * tpf);
            toff = (uint32_t)lrint((double)(off > cap0 ? off - cap0 : 0u) * tpf);
            if (toff <= ton)
                toff = ton + 1u;
            if (nm + 2u > cm) {
                cm = cm ? cm * 2u : 256u;
                m = realloc(m, cm * sizeof *m);
            }
            m[nm].tick = ton, m[nm].on = 1, m[nm].ch = ch, m[nm].note = note, m[nm++].vel = vel;
            m[nm].tick = toff, m[nm].on = 0, m[nm].ch = ch, m[nm].note = note, m[nm++].vel = 0;
        }
        if (!nm) {
            free(m);
            continue;
        }
        qsort(m, nm, sizeof *m, mev_cmp);
        bstr(&trk[ntr], 3, track_name[t]);
        for (k = 0; k < nm; k++) {
            bvar(&trk[ntr], m[k].tick - last);
            last = m[k].tick;
            bput(&trk[ntr], (m[k].on ? 0x90u : 0x80u) | m[k].ch);
            bput(&trk[ntr], m[k].note);
            bput(&trk[ntr], m[k].on ? m[k].vel : 64u);
        }
        free(m);
        ntr++;
    }
    {   /* the end of the loop: the conductor track's end at the capture's length (a DAW loops it there) */
        uint32_t end = (uint32_t)lrint((double)capn * tpf);
        bvar(&trk[0], end);
        bput(&trk[0], 0xFF), bput(&trk[0], 0x2F), bput(&trk[0], 0);
    }
    for (t = 1; t < ntr; t++)
        bput(&trk[t], 0), bput(&trk[t], 0xFF), bput(&trk[t], 0x2F), bput(&trk[t], 0);
    fwrite("MThd", 1, 4, f);
    fputc(0, f), fputc(0, f), fputc(0, f), fputc(6, f);
    fputc(0, f), fputc(1, f), fputc((int)(ntr >> 8), f), fputc((int)(ntr & 255u), f), fputc(960 >> 8, f),
        fputc(960 & 255, f);
    for (t = 0; t < ntr; t++) {
        fwrite("MTrk", 1, 4, f);
        fputc((int)(trk[t].n >> 24), f), fputc((int)(trk[t].n >> 16 & 255u), f), fputc((int)(trk[t].n >> 8 & 255u), f),
            fputc((int)(trk[t].n & 255u), f);
        fwrite(trk[t].b, 1, trk[t].n, f);
        free(trk[t].b);
    }
    fclose(f);
}

/* ---------------------------------------------------------------------------------- a pass's job --- */
typedef struct {
    size_t pre, capn, frames, outn;   /* frames: pre-roll + capture + the resampler's margin */
    double step;
} geom_t;

static void geometry(const pat_t *pt, const opts_t *o, geom_t *g)
{
    double spp = (double)core.seq.tp.samples_per_step;
    double secs = (double)pt->steps * 15.0 / (double)prj.bpm;   /* (a 16th is 15 / bpm seconds) */
    g->pre = (size_t)lrint((double)pt->pre * spp);
    g->capn = (size_t)lrint((double)pt->steps * spp);
    g->frames = g->pre + g->capn + 2u * RS_W + GROOVE_BLOCK;
    g->outn = (size_t)lrint(secs * o->rate);
    g->step = (double)GROOVE_SR / (double)o->rate;
}

/* the child's whole job: render, resample the capture, write the WAV (and the master pass's MIDI and its lanes) */
static void run_pass(const pass_t *ps, const pat_t *pt, const opts_t *o, const char *pdir)
{
    geom_t g;
    float *l, *r, *ol, *orr;
    long clip;
    on_pattern(pt->idx);              /* (its tempo, for the lengths) */
    geometry(pt, o, &g);
    l = malloc(g.frames * sizeof *l);
    r = malloc(g.frames * sizeof *r);
    ol = malloc(g.outn * sizeof *ol);
    orr = malloc(g.outn * sizeof *orr);
    render_pass(ps, pt, o, l, r, g.frames, ps->kind == PASS_MASTER);
    rs_init((double)GROOVE_SR, (double)o->rate);
    resample(l, g.frames, (double)g.pre, g.step, ol, g.outn);
    resample(r, g.frames, (double)g.pre, g.step, orr, g.outn);
    clip = write_wav(ps->path, ol, orr, g.outn, o->rate);
    if (clip)
        printf("  %s: %ld samples past full scale (clipped)\n", ps->path, clip);
    if (ps->kind == PASS_MASTER) {    /* the notes: pattern.mid, and which tracks and lanes played (for the stems) */
        char p[4096];
        FILE *f;
        uint64_t lanes = 0;
        uint32_t tracks = 0;
        size_t i;
        for (i = 0; i < nevs; i++)
            if (evs[i].e.type == EV_NOTE_ON && evs[i].frame >= g.pre && evs[i].frame < g.pre + g.capn) {
                lanes |= (uint64_t)1u << (evs[i].e.lane & 63u);
                tracks |= 1u << GROOVE_TRK(evs[i].e.track);
            }
        snprintf(p, sizeof p, "%s/pattern.mid", pdir);
        write_midi(p, g.pre, g.capn, tracks);
        snprintf(p, sizeof p, "%s/.played", pdir);
        f = fopen(p, "w");
        if (f) {
            fprintf(f, "%u %llu\n", tracks, (unsigned long long)lanes);
            fclose(f);
        }
    }
}

#ifndef RENDER_NO_MAIN   /* (tools/render_wasm.c: the browser's renderer, no fork: its own driver over the parts above) */
/* ------------------------------------------------------------------------------------- the jobs --- */
static int running;
static int failed;
static void reap(int block)
{
    int st;
    pid_t p;
    while (running && (p = waitpid(-1, &st, block ? 0 : WNOHANG)) > 0) {
        running--;
        if (!WIFEXITED(st) || WEXITSTATUS(st))
            failed = 1;
        block = 0;
    }
}

static void spawn(const pass_t *ps, const pat_t *pt, const opts_t *o, const char *pdir)
{
    pid_t p;
    while (running >= (int)o->jobs)
        reap(1);
    fflush(stdout);
    p = fork();
    if (p < 0)
        die("fork failed", 0);
    if (!p) {
        run_pass(ps, pt, o, pdir);
        fflush(stdout);
        _exit(0);
    }
    running++;
}
#endif

static void sound_names(uint32_t t, char names[GROOVE_KIT_MAX][40])   /* (every sound of a SIZE 22 kit) */
{
    uint32_t s, k;
    for (s = 0; s < project_lanes(&prj, t); s++) {
        int32_t m = project_base(&prj, t, s, KP_MODEL);
        uint32_t same = 0;
        for (k = 0; k < s; k++)
            same += project_base(&prj, t, k, KP_MODEL) == m;
        if (same)
            snprintf(names[s], 40, "%s %u", m >= 0 && m < DRUM_COUNT ? DRUM[m] : "sound", same + 1u);
        else
            snprintf(names[s], 40, "%s", m >= 0 && m < DRUM_COUNT ? DRUM[m] : "sound");
    }
}

/* the project's bytes into the machine set up by machine_init (0, or projfile_read's error), CHAIN off, the stems'
 * names */
static int project_load(const uint8_t *blob, size_t blen)
{
    uint32_t t;
    int r = projfile_read(&prj, blob, (uint32_t)blen);
    if (r)
        return r;
    /* A damaged silent pattern is easily missed in the export scan. Check every
     * entry before core_reload can repair or discard anything, also for RESTORE. */
    for (t = 0; t < GROOVE_PATTERNS; t++) {
        sentry_t e, target;
        uint32_t len;
        const uint8_t *b = sset_bank_entry(&prj, t, &len, &e);
        if (len != prj.bank_len[t] || e.kind == SSK_BAD || (e.plen && pattern_unpack(&scratch, b, e.plen)))
            return -1;
        if (e.kind == SSK_LIT) {
            static project_t check;
            if (sset_unpack(&check, core.defs, b + e.plen, e.slen, 1))
                return -1;
        } else if (e.kind == SSK_REF) {
            sset_bank_entry(&prj, e.ref, &len, &target);
            if (target.kind != SSK_LIT)
                return -1;
        }
    }
    prj.chain.on = 0;                 /* (0.2.21: the export is a pattern a folder; with CHAIN on, PLAY would start
                                       * every pattern's render at the chain's first entry) */
    core_reload(&core);
    for (t = 0; t < GROOVE_TRACKS; t++)
        stem_name(track_name[t], sizeof track_name[t], t);
    return 0;
}

/* the patterns of want with a trig into pt (their count) */
static uint32_t scan_patterns(uint64_t want, uint32_t loops, pat_t *pt)
{
    uint32_t i, np = 0;
    {
        uint32_t home = prj.pattern;
        for (i = 0; i < GROOVE_PATTERNS; i++)
            if ((want >> i & 1u) && pattern_scan(i, loops, &pt[np]))
                np++;
        on_pattern(home);             /* (the project as it was loaded: the README's tempo and tracks are its) */
    }
    return np;
}

/* README.txt in out */
static void write_readme(const char *out, const opts_t *o, const char *source, const pat_t *pt, uint32_t np)
{
    static const char *const SCALE[SCALE_COUNT] = {"chromatic", "major", "minor", "dorian", "phrygian", "mixolydian",
                                                   "harmonic minor", "minor pentatonic", "major pentatonic", "blues"};
    static const char *const ROOT[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char path[4096];
    FILE *rd;
    uint32_t i, t, own = 0;
    snprintf(path, sizeof path, "%s/README.txt", out);
    rd = fopen(path, "w");
    if (!rd)
        die("cannot write ", path);
    fprintf(rd, "r10.groove export%s%s\n\n", *source ? ": " : "", source);
    /* 0.4.0: the tempo, the swing and the key are each pattern's own. One line when the patterns exported agree (the
     * README as it always was), else each pattern's on its line below */
    for (i = 1; i < np; i++)
        own |= pt[i].bpm != pt[0].bpm || pt[i].swing != pt[0].swing || pt[i].scale != pt[0].scale
               || pt[i].root != pt[0].root;
    if (own || !np)
        fprintf(rd, "Tempo, swing and scale: each pattern's own (below)\n");
    else
        fprintf(rd, "Tempo %u BPM, swing %u %%, scale %s%s%s\n", pt[0].bpm, pt[0].swing,
                pt[0].scale == SCALE_OFF ? "off (chromatic)" : ROOT[pt[0].root % 12u], pt[0].scale == SCALE_OFF ? "" : " ",
                pt[0].scale == SCALE_OFF ? "" : SCALE[pt[0].scale % SCALE_COUNT]);
    fprintf(rd, "Rendered at the FM-1's rate (44,117.6 Hz) and resampled to %u Hz, 24-bit WAV; stems %s the master "
                "chain%s.\n\n", o->rate, o->master_on ? "through" : "before",
            o->master_on ? "" : " (they sum to the mix before it)");
    fprintf(rd, "Tracks:\n");
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const track_t *k = &prj.trk[t];
        fprintf(rd, "  T%u %s%s%s\n", t + 1u, k->engine < ENG_COUNT ? ENG[k->engine] : "?",
                k->route == ROUTE_MIDI || k->engine == ENG_MIDI ? " (MIDI out: notes only, no audio)" : "",
                prj.mutes != MM_PATTERN && (prj.mute >> t & 1u) ? " (muted)" : "");
        if (project_is_kit(&prj, t)) {
            char nm[GROOVE_KIT_MAX][40];
            uint32_t s;
            sound_names(t, nm);
            fprintf(rd, "     sounds:");
            for (s = 0; s < project_lanes(&prj, t); s++)
                fprintf(rd, "%s %s", s ? "," : "", nm[s]);
            fprintf(rd, "\n");
        }
    }
    if (prj.mutes == MM_PATTERN)
        fprintf(rd, "\nMutes: each pattern plays its own (MUTES PATTERN); they are listed with the patterns.\n");
    fprintf(rd, "\nPatterns (each file: the loop played %u times, made up to where every track lines up again; one "
                "loop of pre-roll before it, so the tails are in and it loops seamlessly):\n", o->loops);
    for (i = 0; i < np; i++) {
        double bars = (double)pt[i].steps / (double)pt[i].bar;
        char pn[4];
        project_pattern_name(pt[i].idx, pn);
        fprintf(rd, "  P%02u (%s)  %g bars (%u steps), longest track %u steps", pt[i].idx + 1u, pn, bars, pt[i].steps,
                pt[i].loop);
        if (own)
            fprintf(rd, ", %u BPM, swing %u %%, scale %s%s%s", pt[i].bpm, pt[i].swing,
                    pt[i].scale == SCALE_OFF ? "off (chromatic)" : ROOT[pt[i].root % 12u],
                    pt[i].scale == SCALE_OFF ? "" : " ", pt[i].scale == SCALE_OFF ? "" : SCALE[pt[i].scale % SCALE_COUNT]);
        if (pt[i].bar != 16u || pt[i].unit != 4u)   /* (not 4/4: say so) */
            fprintf(rd, ", %u/%u", pt[i].beats, pt[i].unit);
        if (pt[i].cycle && pt[i].cycle != pt[i].loop)
            fprintf(rd, ", tracks line up every %u steps", pt[i].cycle);
        else if (!pt[i].cycle)
            fprintf(rd, ", tracks line up only after more than 16 bars");
        if (prj.mutes == MM_PATTERN && pt[i].mute) {   /* (MUTES PATTERN, 0.3.9: each pattern plays its own) */
            fprintf(rd, ", muted:");
            for (t = 0; t < GROOVE_TRACKS; t++)
                if (pt[i].mute >> t & 1u)
                    fprintf(rd, " T%u", t + 1u);
        }
        fprintf(rd, "\n");
    }
    fprintf(rd, own ? "\npattern.mid: SMF type 1 at its pattern's tempo%.0u; kit sounds" : "\npattern.mid: SMF type 1 at %u BPM; kit sounds on channel 10 (kick 36, snare 38, clap 39, closed hat "
                "42, open hat 46, toms 41 / 45 / 48), the other tracks on channels 1-9 and 11-13 (track N on channel N, tracks "
                "10-12 one up: channel 10 is the drums').\n",
            own ? 0u : np ? pt[0].bpm : prj.bpm);
    fclose(rd);
}

/* the stems' passes of a pattern whose master pass played tracks and lanes (its .played), in pdir, into ps (their
 * count; the kits' folders made) */
#define STEM_PASSES (GROOVE_TRACKS * (1u + GROOVE_KIT_MAX))
static uint32_t stem_passes(const char *pdir, uint32_t tracks, uint64_t lanes, pass_t *ps)
{
    uint32_t t, n = 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const track_t *k = &prj.trk[t];
        if (!(tracks >> t & 1u) || k->route == ROUTE_MIDI || k->engine == ENG_MIDI)
            continue;     /* (no notes, or no audio: MIDI out) */
        ps[n].kind = PASS_TRACK, ps[n].track = t, ps[n].lane = 0;
        snprintf(ps[n].path, sizeof ps[n].path, "%s/%s.wav", pdir, track_name[t]);
        n++;
        if (project_is_kit(&prj, t)) {
            char nm[GROOVE_KIT_MAX][40], kd[4096];
            uint32_t s;
            sound_names(t, nm);
            snprintf(kd, sizeof kd, "%s/%s", pdir, track_name[t]);
            mkdirs(kd);
            for (s = 0; s < project_lanes(&prj, t); s++) {   /* (each of a SIZE 22 kit's 22: a WAV each) */
                uint32_t l = project_track_lane(&prj, t, s);
                if (!(lanes >> l & 1u))
                    continue;
                ps[n].kind = PASS_SOUND, ps[n].track = t, ps[n].lane = l;
                snprintf(ps[n].path, sizeof ps[n].path, "%s/%s.wav", kd, nm[s]);
                n++;
            }
        }
    }
    return n;
}

#ifndef RENDER_NO_MAIN
static void usage(void)
{
    fputs("usage: r10.groove_render PROJECT.r10g OUTDIR [--loops N] [--master on|off] [--rate 44100|48000]\n"
          "                         [--seed N] [--jobs N] [--patterns 1,3] [--premaster] [--no-stems]\n"
          "                         [--source TEXT]\n"
          "       r10.groove_render --validate PROJECT.r10g\n"
          "       r10.groove_render --starter FILE | --starter-time FILE | --starter-punch FILE | --starter-mutes FILE\n"
          "                         | --starter-kits FILE\n",
          stderr);
    exit(2);
}

int main(int argc, char **argv)
{
    static pass_t stems[STEM_PASSES];
    opts_t o = {4, 44100, 0, 0, 0, 0, 1, 0};
    const char *in = 0, *out = 0, *source = "";
    uint64_t want = ~(uint64_t)0;
    uint32_t i, t, np;
    pat_t pt[GROOVE_PATTERNS];
    uint8_t *blob;
    size_t blen;
    int r, validate = 0;
    char path[4096];
    FILE *rd;
    for (i = 1; i < (uint32_t)argc; i++) {
        const char *a = argv[i], *v = i + 1u < (uint32_t)argc ? argv[i + 1u] : 0;
        if (!strcmp(a, "--rule") && v) {   /* (the tests: --rule LOOPS [sig=B/U] LEN[/RESET][@SPEED]... -> "steps
                                            * pre cycle" of the length rule; SPEED as the knob names it: 2x, 1/2x) */
            pat_t q;
            uint32_t k, active = 0, t = 0, sp;
            pattern_clear(&scratch);
            for (k = i + 2u; k < (uint32_t)argc && t < GROOVE_TRACKS; k++) {
                const char *sl = strchr(argv[k], '/'), *at = strchr(argv[k], '@');
                if (!strncmp(argv[k], "sig=", 4)) {
                    uint32_t u = sl ? (uint32_t)atoi(sl + 1) : 4u;
                    pattern_set_sig(&scratch, (uint32_t)atoi(argv[k] + 4), u == 16u ? SIG_16 : u == 8u ? SIG_8 : SIG_4);
                    continue;
                }
                if (at)
                    for (sp = 0; sp < SPD_COUNT; sp++)
                        if (!strcmp(at + 1, SPD_NAMES[sp]))
                            scratch.trk[t].speed = SPD_ORDER[sp];
                scratch.trk[t].len = (uint8_t)atoi(argv[k]);
                scratch.trk[t].reset = (uint8_t)(sl && (!at || sl < at) ? atoi(sl + 1) : 0);
                active |= 1u << t++;
            }
            pattern_lengths(&scratch, active, (uint32_t)atoi(v), &q);
            printf("%u %u %u\n", q.steps, q.pre, q.cycle);
            return 0;
        } else if ((!strcmp(a, "--starter") || !strcmp(a, "--starter-time") || !strcmp(a, "--starter-punch")
                    || !strcmp(a, "--starter-mutes") || !strcmp(a, "--starter-kits")) && v) {
            FILE *f;
            machine_init();
            core_demo(&core);
            if (a[9] == '-' && a[10] == 't') {   /* (the tests: the starter in 7/8, its bass at 2x) */
                core_set_sig(&core, 7, SIG_8);
                core_set_speed(&core, 1, SPD_2);
            } else if (a[9] == '-' && a[10] == 'm') {   /* (the tests, 0.3.9: MUTES PATTERN. A1: the starter with
                                       * its tracks 4-7 muted, now its own; A2: the same beat, the lead playing, the
                                       * bass and the KIT's snare muted) */
                core_set_mutes(&core, MM_PATTERN);
                if (core_copy_pattern(&core) || core_pick_pattern(&core, 1) || core_paste(&core, 0, 0, 0, 0))
                    die("the starter does not copy", 0);
                core_mute_tap(&core, SM_MUTE, 3, 0);
                core_mute_tap(&core, SM_MUTE, 1, 0);
                core_mute_tap(&core, SM_KMUTE + prj.trk[0].kit % GROOVE_KIT_SLOTS, 1, 0);
                if (core_pick_pattern(&core, 0))
                    die("the starter does not pack", 0);
            } else if (a[9] == '-' && a[10] == 'k') {   /* (the tests, 0.5.8: the stems' names. A1: the starter,
                                       * its kit's first two sounds LASER and SIREN, two FX models (until 0.5.8 both
                                       * wrote "(null).wav"); A2: a copy whose track 11 is a second KIT in A2 alone,
                                       * a hit on its first sound (its stem and folder: T11 KIT, not A1's engine) */
                uint32_t k;
                for (k = 0; k < 2u; k++) {
                    uint32_t flat = project_track_lane(&prj, 0, k) - GROOVE_TRACKS;
                    project_reset_sound(&prj, flat / GROOVE_KIT_SOUNDS, flat % GROOVE_KIT_SOUNDS, DRUM_LASER + k);
                }
                if (core_copy_pattern(&core) || core_pick_pattern(&core, 1) || core_paste(&core, 0, 0, 0, 0))
                    die("the starter does not copy", 0);
                if (core_set_engine(&core, 10, ENG_KIT) || !project_is_kit(&prj, 10))
                    die("the starter takes no second kit", 0);
                prj.trk[10].route = ROUTE_INT;
                core_step_toggle(&core, 10, project_track_lane(&prj, 10, 0), 0, 100);
                if (core_pick_pattern(&core, 0))
                    die("the starter does not pack", 0);
            } else if (a[9]) {        /* (the tests: punch-ins on its step-FX lane that the guard holds down, 0.3.8:
                                       * OCTAVE UP from step 3 and JET from step 11, every value at its top) */
                uint8_t pv[FXP_NPAR];
                uint32_t k, id;
                for (id = FXP_JET; id <= FXP_OCTUP; id += FXP_OCTUP - FXP_JET) {
                    for (k = 0; k < FXP_NPAR; k++)
                        pv[k] = (uint8_t)(FXP_PARAMS[id][k].max - FXP_PARAMS[id][k].min);
                    core_sfx_put(&core, id == FXP_OCTUP ? 2u : 10u, id, 5u * SFX_LEN_UNIT, pv);
                }
            }
            if (core_commit(&core))
                die("the starter does not pack", 0);
            core_store_mutes(&core);
            f = fopen(v, "wb");
            if (!f || fwrite(&prj, 1, projfile_len(&prj), f) != projfile_len(&prj))
                die("cannot write ", v);
            fclose(f);
            return 0;
        } else if (!strcmp(a, "--loops") && v) {
            o.loops = (uint32_t)atoi(v), i++;
        } else if (!strcmp(a, "--master") && v) {
            o.master_on = !strcmp(v, "on"), i++;
        } else if (!strcmp(a, "--rate") && v) {
            o.rate = (uint32_t)atoi(v), i++;
        } else if (!strcmp(a, "--seed") && v) {
            o.seed = (uint32_t)strtoul(v, 0, 0), o.has_seed = 1, i++;
        } else if (!strcmp(a, "--jobs") && v) {
            o.jobs = (uint32_t)atoi(v), i++;
        } else if (!strcmp(a, "--source") && v) {
            source = v, i++;
        } else if (!strcmp(a, "--patterns") && v) {
            const char *p = v;
            want = 0;
            while (*p) {
                long n = strtol(p, (char **)&p, 10);
                if (n >= 1 && n <= (long)GROOVE_PATTERNS)
                    want |= (uint64_t)1u << (n - 1);
                while (*p == ',' || *p == ' ')
                    p++;
                if (*p && (*p < '0' || *p > '9'))
                    usage();
            }
            i++;
        } else if (!strcmp(a, "--validate")) {
            validate = 1;
        } else if (!strcmp(a, "--premaster")) {
            o.premaster = 1;
        } else if (!strcmp(a, "--no-stems")) {
            o.stems = 0;
        } else if (a[0] == '-') {
            usage();
        } else if (!in) {
            in = a;
        } else if (!out) {
            out = a;
        } else {
            usage();
        }
    }
    if (!in || (!validate && !out) || !o.loops || o.loops > 64u || (o.rate != 44100u && o.rate != 48000u))
        usage();
    if (!o.jobs) {
        long n = sysconf(_SC_NPROCESSORS_ONLN);
        o.jobs = n > 0 ? (uint32_t)n : 4u;
    }
    machine_init();
    blob = read_file(in, &blen);
    r = project_load(blob, blen);
    if (r)
        die(r == -2 ? "another firmware version's project (not this build's): " : "not a project: ", in);
    if (validate)
        return 0;
    np = scan_patterns(want, o.loops, pt);
    mkdirs(out);
    write_readme(out, &o, source, pt, np);
    if (!np) {
        printf("no pattern with a trig: nothing to render\n");
        return 0;
    }
    /* each pattern: the master pass (and its notes) first, then the stems of what played */
    for (i = 0; i < np; i++) {
        char pdir[4096];
        pass_t ps;
        uint32_t tracks = 0;
        unsigned long long lanes = 0;
        snprintf(pdir, sizeof pdir, "%s/P%02u", out, pt[i].idx + 1u);
        mkdirs(pdir);
        ps.kind = PASS_MASTER, ps.track = ps.lane = 0;
        snprintf(ps.path, sizeof ps.path, "%s/master.wav", pdir);
        spawn(&ps, &pt[i], &o, pdir);
        if (o.premaster) {
            ps.kind = PASS_PREMASTER;
            snprintf(ps.path, sizeof ps.path, "%s/premaster.wav", pdir);
            spawn(&ps, &pt[i], &o, pdir);
        }
        while (running)
            reap(1);
        if (failed)
            die("a pass failed", 0);
        snprintf(path, sizeof path, "%s/.played", pdir);
        rd = fopen(path, "r");
        if (!rd || fscanf(rd, "%u %llu", &tracks, &lanes) != 2)
            die("the master pass left no notes list: ", path);
        fclose(rd);
        remove(path);
        printf("P%02u: %g bars, tracks", pt[i].idx + 1u, (double)pt[i].steps / (double)pt[i].bar);
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (tracks >> t & 1u)
                printf(" %u", t + 1u);
        printf("\n");
        if (!o.stems)
            continue;
        {
            uint32_t k, ns;
            on_pattern(pt[i].idx);    /* (this pattern's tracks and kits: its stems) */
            ns = stem_passes(pdir, tracks, lanes, stems);
            for (k = 0; k < ns; k++)
                spawn(&stems[k], &pt[i], &o, pdir);
        }
    }
    while (running)
        reap(1);
    if (failed)
        die("a pass failed", 0);
    printf("export: %u pattern%s in %s\n", np, np == 1 ? "" : "s", out);
    return 0;
}
#endif
