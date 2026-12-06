/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Listening material for the KIT's FX family and the HORN engine (0.4.0): each clip one sound through the whole
 * machine on the host (the unit tests' core: the kit sound at LEVEL 100, the mix, the master), as 16-bit stereo WAVs
 * with an index page, and each clip's numbers on the console: its peak, its loudest 100 ms (RMS, dBFS), its mean
 * (DC), against a kick, a snare and a closed hat rendered the same way. Three ROLLs a model (kit_roll, a fixed
 * dice). Host only: tools/listen_fx.sh OUTDIR builds and runs it. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fixture.h"
#include "engines/kit.h"
#include "engines/horn.h"
#include "fx/fx.h"

int t_fail, t_checks;                 /* (fixture.c's runner counts) */

typedef struct { int8_t k; int16_t v; } set_t;
typedef struct {
    const char *file, *text;
    uint8_t model;
    float hold, len;                  /* a held model's key down for hold seconds; the clip's length */
    uint16_t bpm;
    uint8_t roll;                     /* 1..3: that ROLL of the model instead of the values */
    set_t set[8];                     /* its model's parameter k (0..11) at v; k -1 ends */
} clip_t;
#define E_ {-1, 0}

static const clip_t CLIPS[] = {
    {"laser-default", "The default zap.", DRUM_LASER, 0, 1.2f, 120, 0, {E_}},
    {"laser-pew", "A short pew: DECAY 30, DIVE +36, P DEC 35.", DRUM_LASER, 0, 0.8f, 120, 0, {{1, 30}, {2, 36}, {3, 35}, E_}},
    {"laser-rise-4oct", "DIVE -48: it comes up four octaves to TUNE (DECAY 90, P DEC 100).", DRUM_LASER, 0, 2.0f, 120,
     0, {{1, 90}, {2, -48}, {3, 100}, E_}},
    {"laser-attack", "P ATK 90: the pitch goes out to DIVE first, then back (DIVE +24, DECAY 95, P DEC 90).",
     DRUM_LASER, 0, 2.0f, 120, 0, {{1, 95}, {4, 90}, {3, 90}, E_}},
    {"laser-stutter", "REPEAT 55: the dive restarts while the level falls (DECAY 100).", DRUM_LASER, 0, 2.0f, 120, 0,
     {{1, 100}, {8, 55}, {3, 50}, E_}},
    {"laser-width-sweep-crush", "WIDTH 70 with SWEEP +80 and CRUSH 55, FLUTTR 30.", DRUM_LASER, 0, 1.6f, 120, 0,
     {{1, 90}, {6, 70}, {7, 80}, {11, 55}, {9, 30}, E_}},
    {"laser-roll-1", "ROLL 1.", DRUM_LASER, 0, 2.0f, 120, 1, {E_}},
    {"laser-roll-2", "ROLL 2.", DRUM_LASER, 0, 2.0f, 120, 2, {E_}},
    {"laser-roll-3", "ROLL 3.", DRUM_LASER, 0, 2.0f, 120, 3, {E_}},

    {"siren-default", "The default wail (TRI), held 2 s.", DRUM_SIREN, 2.0f, 3.0f, 120, 0, {E_}},
    {"siren-yelp", "SHAPE 2TONE, SKEW 0 (hard steps), RATE fast, held 1.5 s.", DRUM_SIREN, 1.5f, 2.2f, 120, 0,
     {{3, 3}, {4, 0}, {1, 95}, {2, 7}, E_}},
    {"siren-wail-rc", "SHAPE 2TONE, SKEW 100: the pitch charges up and down, never quite arriving.", DRUM_SIREN, 2.5f,
     3.4f, 120, 0, {{3, 3}, {4, 100}, {1, 60}, {2, 24}, E_}},
    {"siren-rate-slide", "The dub siren: SLIDE +70 speeds the rate up while it is held (3 s), DEPTH 24, RISE.",
     DRUM_SIREN, 3.0f, 4.2f, 120, 0, {{3, 0}, {8, 70}, {1, 45}, {2, 24}, {7, 95}, E_}},
    {"siren-slow-down-drift", "SLIDE -60 (it slows) with DRIFT -5 (the pitch sinks), FALL, held 3 s.", DRUM_SIREN, 3.0f,
     4.0f, 120, 0, {{3, 1}, {8, -60}, {9, -5}, {1, 90}, E_}},
    {"siren-random-steps", "SHAPE RANDOM, SKEW 20, WAVE 80, CRUSH 30, NOISE 20.", DRUM_SIREN, 2.0f, 2.8f, 120, 0,
     {{3, 4}, {4, 20}, {5, 80}, {10, 30}, {11, 20}, {1, 95}, E_}},
    {"siren-slow-attack", "A sine (WAVE 0), ATTACK 110, RELEASE 110, DEPTH 36, RATE slow.", DRUM_SIREN, 2.0f, 4.5f, 120,
     0, {{5, 0}, {6, 110}, {7, 110}, {2, 36}, {1, 45}, E_}},
    {"siren-roll-1", "ROLL 1, held 1.5 s.", DRUM_SIREN, 1.5f, 3.0f, 120, 1, {E_}},
    {"siren-roll-2", "ROLL 2, held 1.5 s.", DRUM_SIREN, 1.5f, 3.0f, 120, 2, {E_}},
    {"siren-roll-3", "ROLL 3, held 1.5 s.", DRUM_SIREN, 1.5f, 3.0f, 120, 3, {E_}},

    {"airhorn-default", "The default (UNISON), held 0.7 s.", DRUM_HORN, 0.7f, 1.4f, 120, 0, {E_}},
    {"airhorn-rough", "CHORD ROUGH: two reeds about a semitone apart.", DRUM_HORN, 0.7f, 1.4f, 120, 0, {{1, 1}, E_}},
    {"airhorn-third", "CHORD THIRD, TUNE lower: a truck's two horns.", DRUM_HORN, 1.0f, 1.8f, 120, 0,
     {{1, 2}, {0, 52}, E_}},
    {"airhorn-fifth", "CHORD FIFTH: a pair and a quieter reed a fifth over it.", DRUM_HORN, 0.7f, 1.4f, 120, 0,
     {{1, 3}, E_}},
    {"airhorn-chime", "CHORD CHIME, TUNE lower, DETUNE 60: three horns.", DRUM_HORN, 1.2f, 2.0f, 120, 0,
     {{1, 4}, {0, 45}, {2, 60}, E_}},
    {"airhorn-soft-clean", "BLAT 0, AIR 0, REED 0: the reeds and the bell with no clip.", DRUM_HORN, 0.7f, 1.4f, 120, 0,
     {{3, 0}, {7, 0}, {10, 0}, E_}},
    {"airhorn-blat-droop", "BLAT 100, SCOOP 5, DROOP 9, RELEASE 95, AIR 80, WOBBLE 80.", DRUM_HORN, 0.9f, 2.4f, 120, 0,
     {{3, 100}, {4, 5}, {5, 9}, {8, 95}, {7, 80}, {9, 80}, E_}},
    {"airhorn-roll-1", "ROLL 1, held 0.7 s.", DRUM_HORN, 0.7f, 1.8f, 120, 1, {E_}},
    {"airhorn-roll-2", "ROLL 2, held 0.7 s.", DRUM_HORN, 0.7f, 1.8f, 120, 2, {E_}},
    {"airhorn-roll-3", "ROLL 3, held 0.7 s.", DRUM_HORN, 0.7f, 1.8f, 120, 3, {E_}},

    {"riser-default", "The default: 1 BAR at 90 BPM, the top on the bar.", DRUM_RISER, 0, 3.2f, 90, 0, {E_}},
    {"riser-repeat-8", "REPEAT 8: the sweep in eight restarts, each a step higher.", DRUM_RISER, 0, 3.2f, 90, 0,
     {{8, 8}, {5, 0}, E_}},
    {"riser-tone-repeat-crush", "NOISE 0 (the tone alone), REPEAT 4, CRUSH 45, 2 BAR.", DRUM_RISER, 0, 5.8f, 90, 0,
     {{4, 0}, {8, 4}, {9, 45}, {1, 7}, {5, 0}, E_}},
    {"riser-falling", "RANGE -36: it falls to TUNE instead, TREM 100.", DRUM_RISER, 0, 3.2f, 90, 0, {{2, -36}, {5, 100}, E_}},
    {"riser-roll-1", "ROLL 1.", DRUM_RISER, 0, 6.0f, 90, 1, {E_}},
    {"riser-roll-2", "ROLL 2.", DRUM_RISER, 0, 6.0f, 90, 2, {E_}},
    {"riser-roll-3", "ROLL 3.", DRUM_RISER, 0, 6.0f, 90, 3, {E_}},

    {"arcade-default", "The default: COIN (two notes).", DRUM_ARCADE, 0, 1.0f, 120, 0, {E_}},
    {"arcade-coin-jump", "JUMP +12 after J TIME 60: the coin an octave up, DECAY 80.", DRUM_ARCADE, 0, 1.4f, 120, 0,
     {{8, 12}, {9, 60}, {1, 80}, {3, 50}, E_}},
    {"arcade-power-sweep", "PATTRN POWER, SWEEP -90 (the pulse narrows), DECAY 100.", DRUM_ARCADE, 0, 2.6f, 120, 0,
     {{2, 2}, {10, -90}, {1, 100}, {3, 95}, E_}},
    {"arcade-fall-jump-down", "PATTRN FALL, JUMP -12 after J TIME 80, BLIP 50.", DRUM_ARCADE, 0, 1.6f, 120, 0,
     {{2, 3}, {8, -12}, {9, 80}, {7, 50}, {1, 85}, E_}},
    {"arcade-random-crush", "PATTRN RANDOM, CRUSH 60, VIB 40, DECAY long.", DRUM_ARCADE, 0, 2.6f, 120, 0,
     {{2, 4}, {11, 60}, {6, 40}, {1, 105}, E_}},
    {"arcade-roll-1", "ROLL 1.", DRUM_ARCADE, 0, 2.0f, 120, 1, {E_}},
    {"arcade-roll-2", "ROLL 2.", DRUM_ARCADE, 0, 2.0f, 120, 2, {E_}},
    {"arcade-roll-3", "ROLL 3.", DRUM_ARCADE, 0, 2.0f, 120, 3, {E_}},

    {"alarm-default", "The default: 1/2 at 120 BPM.", DRUM_ALARM, 0, 1.4f, 120, 0, {E_}},
    {"alarm-sine", "WAVE 0: two sine tones.", DRUM_ALARM, 0, 1.4f, 120, 0, {{4, 0}, E_}},
    {"alarm-duty-sweep", "SWEEP +100: the pulse's width moves across each turn, RATE slow, 1 BAR.", DRUM_ALARM, 0, 2.4f,
     120, 0, {{8, 100}, {3, 30}, {1, 6}, {4, 45}, E_}},
    {"alarm-crush-buzz", "CRUSH 55 and BUZZ 60, CHIRP +7.", DRUM_ALARM, 0, 2.4f, 120, 0,
     {{9, 55}, {5, 60}, {7, 7}, {1, 6}, E_}},
    {"alarm-roll-1", "ROLL 1.", DRUM_ALARM, 0, 3.4f, 120, 1, {E_}},
    {"alarm-roll-2", "ROLL 2.", DRUM_ALARM, 0, 3.4f, 120, 2, {E_}},
    {"alarm-roll-3", "ROLL 3.", DRUM_ALARM, 0, 3.4f, 120, 3, {E_}},

    {"impact-default", "The default hit.", DRUM_IMPACT, 0, 2.6f, 120, 0, {E_}},
    {"impact-punch", "PUNCH 100: the hit held at full level before it falls.", DRUM_IMPACT, 0, 2.8f, 120, 0,
     {{8, 100}, E_}},
    {"impact-crush", "CRUSH 60, SLAM 80, DROP 36.", DRUM_IMPACT, 0, 2.6f, 120, 0, {{9, 60}, {5, 80}, {2, 36}, E_}},
    {"impact-swell-rumble", "SWELL 80 before the hit, RUMBLE 90, DECAY long.", DRUM_IMPACT, 0, 5.5f, 120, 0,
     {{7, 80}, {6, 90}, {1, 115}, E_}},
    {"impact-roll-1", "ROLL 1.", DRUM_IMPACT, 0, 4.5f, 120, 1, {E_}},
    {"impact-roll-2", "ROLL 2.", DRUM_IMPACT, 0, 4.5f, 120, 2, {E_}},
    {"impact-roll-3", "ROLL 3.", DRUM_IMPACT, 0, 4.5f, 120, 3, {E_}},
};
#define NCLIPS (sizeof CLIPS / sizeof CLIPS[0])

#define MAXF (44118u * 12u)
static float BL[MAXF], BR[MAXF];
static const char *OUT;
static FILE *html;

typedef struct { double peak, rms, dc; int bad; } num_t;

static num_t numbers(uint32_t n)
{
    num_t r = {0.0, 0.0, 0.0, 0};
    uint32_t i, w = 4412u;
    double acc = 0.0, best = 0.0, sum = 0.0;
    for (i = 0; i < n; i++) {
        double x = (double)BL[i], y = (double)BR[i], m = 0.5 * (x + y);
        if (x != x || y != y || fabs(x) > 1e6 || fabs(y) > 1e6)
            r.bad = 1;
        r.peak = fmax(r.peak, fmax(fabs(x), fabs(y)));
        sum += m;
        acc += 0.5 * (x * x + y * y);
        if (i >= w) {
            double a = (double)BL[i - w], b = (double)BR[i - w];
            acc -= 0.5 * (a * a + b * b);
        }
        if (i + 1u >= w && acc > best)
            best = acc;
    }
    r.rms = sqrt(best / (double)w);
    r.dc = sum / (double)(n ? n : 1u);
    return r;
}

static void put16(FILE *f, uint32_t v) { fputc((int)(v & 255u), f), fputc((int)(v >> 8 & 255u), f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xFFFFu), put16(f, v >> 16); }

static void wav(const char *name, uint32_t n)
{
    char path[1024];
    FILE *f;
    uint32_t i;
    snprintf(path, sizeof path, "%s/%s.wav", OUT, name);
    f = fopen(path, "wb");
    if (!f) {
        printf("cannot write %s\n", path);
        return;
    }
    fwrite("RIFF", 1, 4, f), put32(f, 36u + n * 4u), fwrite("WAVEfmt ", 1, 8, f), put32(f, 16), put16(f, 1), put16(f, 2);
    put32(f, 44118u), put32(f, 44118u * 4u), put16(f, 4), put16(f, 16), fwrite("data", 1, 4, f), put32(f, n * 4u);
    for (i = 0; i < n; i++) {
        double l = fmax(-1.0, fmin(1.0, (double)BL[i])), r = fmax(-1.0, fmin(1.0, (double)BR[i]));
        put16(f, (uint32_t)(int32_t)lrint(l * 32767.0) & 0xFFFFu);
        put16(f, (uint32_t)(int32_t)lrint(r * 32767.0) & 0xFFFFu);
    }
    fclose(f);
}

static void run(uint32_t from, uint32_t to)
{
    while (from < to && from + GROOVE_BLOCK <= MAXF) {
        core_render(&F_core, BL + from, BR + from, GROOVE_BLOCK);
        from += GROOVE_BLOCK;
    }
}

static uint32_t frames(float s) { return (uint32_t)(s * 44117.647f) / GROOVE_BLOCK * GROOVE_BLOCK; }

static void line(const char *name, const char *text, uint32_t n, double ref)
{
    num_t r = numbers(n);
    wav(name, n);
    printf("%-28s peak %6.2f dBFS  loudest 100 ms %6.2f dBFS (%+5.1f dB on the kick)  DC %+.5f%s\n", name,
           20.0 * log10(r.peak + 1e-12), 20.0 * log10(r.rms + 1e-12), ref > 0.0 ? 20.0 * log10(r.rms / ref) : 0.0, r.dc,
           r.bad ? "  NOT FINITE" : "");
    if (html)
        fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n",
                name, text);
}

/* one hit of a kit sound (sound 5 of track 1's kit) */
static uint32_t hit(uint32_t model, const clip_t *c)
{
    uint32_t slot, k, n = frames(c ? c->len : 2.0f), off = c && c->hold > 0.0f ? frames(c->hold) : 0u;
    fx_reset();
    slot = F_prj.trk[0].kit;
    F_prj.bpm = c ? c->bpm : 120;
    core_reload(&F_core);
    project_reset_sound(&F_prj, slot, 4, model);
    if (c && c->roll) {
        uint32_t rng = 4040u + model * 977u, j;
        int16_t v[PID_DRUM_N];
        for (j = 0; j < c->roll; j++)
            k = kit_roll(model, &rng, v);
        printf("    %s roll %u:", DRUM_NAMES[model], c->roll);
        for (j = 0; j < k; j++) {
            project_set_base(&F_prj, 0, 4, pid_drum(j), v[j]);
            printf(" %s %d", KIT_TABLES[model][j].name, v[j]);
        }
        printf("\n");
    }
    for (k = 0; c && k < 8u && c->set[k].k >= 0; k++)
        project_set_base(&F_prj, 0, 4, pid_drum((uint32_t)c->set[k].k), c->set[k].v);
    memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
    core_live(&F_core, 0, 4, 4, 110);
    if (off) {
        run(0, off);
        core_live(&F_core, 0, 4, 4, 0);
        run(off, n);
    } else {
        run(0, n);
        core_live(&F_core, 0, 4, 4, 0);
    }
    return n;
}

int main(int argc, char **argv)
{
    char path[1024];
    uint32_t i, n, last = 0xFFu;
    double kick;
    OUT = argc > 1 ? argv[1] : ".";
    snprintf(path, sizeof path, "%s/LISTEN.html", OUT);
    /* the ordinary drums, the same way: what the FX sounds are held against */
    n = hit(DRUM_KICK, 0);
    kick = numbers(n).rms;
    line("ref-kick", "", n, kick);
    n = hit(DRUM_SNARE, 0);
    line("ref-snare", "", n, kick);
    n = hit(DRUM_CHAT, 0);
    line("ref-closed-hat", "", n, kick);
    n = hit(DRUM_CLAP, 0);
    line("ref-clap", "", n, kick);
    html = fopen(path, "w");
    if (!html) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(html, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>r10.groove 0.4.0: the FX drum "
                  "models and the HORN engine</title>\n<style>body{font:16px/1.5 system-ui,sans-serif;max-width:860px;"
                  "margin:2em auto;padding:0 1em}h2{margin:1.6em 0 .2em}\np{margin:.2em 0 .6em}.c{display:flex;"
                  "align-items:center;gap:1em;margin:.35em 0}audio{flex:0 0 300px;height:34px}</style></head><body>\n"
                  "<h1>r10.groove 0.4.0: the FX drum models and the HORN engine</h1>\n<p>The KIT's seven FX models, "
                  "reworked, each with up to twelve knobs; the AIRHORN and the SIREN are held by the note. Every clip is "
                  "rendered by the firmware's own code on the computer, through the whole machine (the kit sound at LEVEL "
                  "100, velocity 110, the master chain, 44.1 kHz). The first clip of each model is its default; the others "
                  "move the knobs named; the last three are ROLLs (SEL + OCT+). Four reference clips of ordinary drums "
                  "at the same LEVEL are at the end.</p>\n");
    /* the AIRHORN's two short stabs and a long one at 95 BPM, a DLY SEND on it, a kick under it */
    {
        pattern_t *p;
        uint32_t kl, kk, slot;
        fx_reset();
        slot = F_prj.trk[0].kit;
        F_prj.bpm = 95;
        project_reset_sound(&F_prj, slot, 4, DRUM_HORN);
        project_set_base(&F_prj, 0, 4, KP_SEND_A, 70);
        F_prj.fx.dly[DLY_TIME] = DLY_1_8D;
        F_prj.fx.dly[DLY_FDBK] = 45;
        core_reload(&F_core);
        p = fx_pat();
        kl = core_lane(&F_core, 0, 4), kk = core_lane(&F_core, 0, 0);
        fx_trig(kl, 0, 110), fx_trig(kl, 2, 110), fx_trig(kl, 4, 110);
        pattern_step(p, kl, 0)->len = 6, pattern_step(p, kl, 2)->len = 6, pattern_step(p, kl, 4)->len = 44;
        fx_trig(kk, 0, 110), fx_trig(kk, 8, 110), fx_trig(kk, 10, 110);
        memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
        n = frames(5.0f);
        core_play(&F_core);
        run(0, n);
        core_play(&F_core);
        fprintf(html, "<h2>The AIRHORN in a pattern, 95 BPM</h2>\n<p>Two short stabs and a long one on steps 1, 3 and 5: "
                      "the steps' NOTE LEN on EDIT (6, 6 and 44 eighths of a step) is how long each sounds. DLY SEND 70 "
                      "into a dotted-eighth delay, a kick under it; two passes of the bar.</p>\n");
        line("airhorn-triple-95bpm", "Stab, stab, long: the sequencer holds each for its NOTE LEN.", n, kick);
    }
    for (i = 0; i < NCLIPS; i++) {
        const clip_t *c = &CLIPS[i];
        if (c->model != last) {
            static const char *const ABOUT[7] = {
                "A tone whose pitch goes out to DIVE and comes back to TUNE. DECAY is a time.",
                "A tone swept by its own slow wave, held by the note: it sounds while the key is down or for the step's "
                "NOTE LEN, then for its RELEASE.",
                "A hand-held air horn, held by the note: reeds through a bell that clips, breath at the start and the end, "
                "the pitch drooping as it is let go.",
                "Noise and a tone sweeping to TUNE, arriving exactly at the end of DECAY's beats.",
                "A run of pulse notes. DECAY is a time.",
                "Two tones taking turns. DECAY is a length in beats.",
                "A sub and a burst of noise. DECAY is a time."};
            fprintf(html, "<h2>%s</h2>\n<p>%s</p>\n", DRUM_NAMES[c->model], ABOUT[c->model - DRUM_FX0]);
            last = c->model;
        }
        n = hit(c->model, c);
        line(c->file, c->text, n, kick);
    }
    /* the HORN engine: a phrase on track 4, its defaults, then one with BLOOM and DROOP up and a single reed */
    for (i = 0; i < 2u; i++) {
        static const uint8_t NOTES[8] = {57, 60, 64, 67, 65, 64, 60, 57};
        uint32_t at = 0, k, step = frames(0.28f);
        fx_reset();
        core_set_engine(&F_core, 3, ENG_HORN);
        if (i) {
            project_set_base(&F_prj, 3, 0, PID_ENGINE + HORN_VOICES, 1);
            project_set_base(&F_prj, 3, 0, PID_ENGINE + HORN_BLOOM, 85);
            project_set_base(&F_prj, 3, 0, PID_ENGINE + HORN_DROOP, 90);
            project_set_base(&F_prj, 3, 0, PID_ENGINE + HORN_REED, 85);
        }
        memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
        for (k = 0; k < 8u; k++) {
            core_live(&F_core, 3, 0, NOTES[k], 105);
            run(at, at + step - 1024u);
            core_live(&F_core, 3, 0, NOTES[k], 0);
            run(at + step - 1024u, at + step);
            at += step;
        }
        core_live(&F_core, 3, 0, 45, 105), core_live(&F_core, 3, 0, 57, 105), core_live(&F_core, 3, 0, 64, 105);
        run(at, at + frames(1.2f));
        at += frames(1.2f);
        core_live(&F_core, 3, 0, 45, 0), core_live(&F_core, 3, 0, 57, 0), core_live(&F_core, 3, 0, 64, 0);
        run(at, at + frames(0.9f));
        at += frames(0.9f);
        if (!i)
            fprintf(html, "<h2>The HORN engine</h2>\n<p>The old horn sound effect as a melodic engine (id 17): one to three "
                          "reeds through a horn's band, the track's amp envelope and filter. A phrase and a chord.</p>\n");
        line(i ? "horn-engine-one-reed-bloom-droop" : "horn-engine-phrase",
             i ? "VOICES 1, REED 85, BLOOM 85, DROOP 90: each note comes up to its pitch and sags as it is let go."
               : "The defaults: three reeds, SPREAD 57.", at, kick);
    }
    fprintf(html, "<h2>Ordinary drums at the same LEVEL</h2>\n<p>For loudness: a kick, a snare, a closed hat and a clap at "
                  "their defaults.</p>\n");
    {
        static const struct { uint8_t m; const char *f, *t; } R[4] = {{DRUM_KICK, "ref-kick", "KICK."},
            {DRUM_SNARE, "ref-snare", "SNARE."}, {DRUM_CHAT, "ref-closed-hat", "C HAT."}, {DRUM_CLAP, "ref-clap", "CLAP."}};
        for (i = 0; i < 4u; i++)
            fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n",
                    R[i].f, R[i].t);
    }
    fprintf(html, "</body></html>\n");
    fclose(html);
    return 0;
}
