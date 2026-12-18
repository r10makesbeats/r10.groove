/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Listening material for 0.5.6's ACID engine and a step's ACCENT and SLIDE: one 16-step line on track 4 at 124 BPM,
 * played by the sequencer through the whole machine on the host (the unit tests' core: the engine, the chain, the
 * mix, the master), two bars, as 16-bit stereo WAVs with the project each clip is (.r10g: restore it with
 * tools/export_project.sh) and an index page. The clips: three RES settings with and without the line's accents and
 * slides, SAW against SQR, DRIVE, accents in a row, and the slide on two other engines. Host only:
 * tools/listen_acid.sh OUTDIR builds and runs it. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "listen_rate.h"
#include "engines/acid.h"
#include "engines/va.h"
#include "store/projfile.h"

int t_fail, t_checks;                 /* (fixture.c's runner counts) */

#define T 3u                          /* track 4 */
#define BPM 124u

/* the line: a note a 16th, A an accent, S a slide into the next */
static const struct { uint8_t note; uint8_t a, s; } LINE[16] = {
    {36, 1, 0}, {36, 0, 0}, {48, 0, 1}, {46, 0, 0}, {36, 0, 0}, {39, 1, 0}, {36, 0, 1}, {43, 0, 0},
    {36, 1, 0}, {34, 0, 1}, {36, 0, 0}, {48, 1, 0}, {36, 1, 0}, {51, 0, 1}, {48, 0, 0}, {43, 0, 1}};

enum { L_PLAIN, L_FULL, L_ACC4 };     /* no accents or slides; the line's; four accents in a row then plain */

typedef struct {
    const char *file, *text;
    uint8_t engine, line, wave, res, drive, cutoff, envmod;
} clip_t;

static const clip_t CLIPS[] = {
    {"res20-plain", "RES 20 %, no accents, no slides.", ENG_ACID, L_PLAIN, ACID_SAW, 20, 0, 64, 50},
    {"res20-accents-slides", "RES 20 %, the line's accents and slides.", ENG_ACID, L_FULL, ACID_SAW, 20, 0, 64, 50},
    {"res60-plain", "RES 60 %, no accents, no slides.", ENG_ACID, L_PLAIN, ACID_SAW, 60, 0, 64, 50},
    {"res60-accents-slides", "RES 60 %, the line's accents and slides.", ENG_ACID, L_FULL, ACID_SAW, 60, 0, 64, 50},
    {"res92-plain", "RES 92 %, no accents, no slides.", ENG_ACID, L_PLAIN, ACID_SAW, 92, 0, 64, 50},
    {"res92-accents-slides", "RES 92 %, the line's accents and slides.", ENG_ACID, L_FULL, ACID_SAW, 92, 0, 64, 50},
    {"sqr-res60-plain", "SQR, RES 60 %, no accents, no slides (against res60-plain).", ENG_ACID, L_PLAIN, ACID_SQR, 60,
     0, 64, 50},
    {"sqr-res60-accents-slides", "SQR, RES 60 %, the line's accents and slides (against res60-accents-slides).",
     ENG_ACID, L_FULL, ACID_SQR, 60, 0, 64, 50},
    {"res98-selfosc", "RES 98 %: the ladder sings on its own on the sweeps (held under the ceiling).", ENG_ACID, L_FULL,
     ACID_SAW, 98, 0, 64, 50},
    {"drive60", "RES 60 %, the line's accents and slides, DRIVE 60 % (no louder than clean).", ENG_ACID, L_FULL,
     ACID_SAW, 60, 60, 64, 50},
    {"accents-in-a-row", "Four accents in a row on one note, then plain: each sweep a little higher (the stack), then "
     "back.", ENG_ACID, L_ACC4, ACID_SAW, 70, 0, 50, 60},
    {"va-glide-slides", "VA with GLIDE 60 ms: the line's slides glide there too (no new attack).", ENG_VA, L_FULL, 0, 0,
     0, 0, 0},
    {"keys-slides", "KEYS (no glide): the slides are legato (held into the next note), accents louder.", ENG_KEYS,
     L_FULL, 0, 0, 0, 0, 0},
};
#define NCLIPS (sizeof CLIPS / sizeof CLIPS[0])

#define MAXF (44118u * 5u)
static float BL[MAXF], BR[MAXF];
static const char *OUT;

static void put16(FILE *f, uint32_t v) { fputc((int)(v & 255u), f), fputc((int)(v >> 8 & 255u), f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xFFFFu), put16(f, v >> 16); }

static double wav(const char *name, uint32_t n)
{
    char path[1024];
    FILE *f;
    uint32_t i;
    double peak = 0.0;
    snprintf(path, sizeof path, "%s/%s.wav", OUT, name);
    f = fopen(path, "wb");
    if (!f) {
        printf("cannot write %s\n", path);
        return 0.0;
    }
    fwrite("RIFF", 1, 4, f), put32(f, 36u + n * 4u), fwrite("WAVEfmt ", 1, 8, f), put32(f, 16), put16(f, 1), put16(f, 2);
    put32(f, 44118u), put32(f, 44118u * 4u), put16(f, 4), put16(f, 16), fwrite("data", 1, 4, f), put32(f, n * 4u);
    for (i = 0; i < n; i++) {
        double l = fmax(-1.0, fmin(1.0, (double)BL[i])), r = fmax(-1.0, fmin(1.0, (double)BR[i]));
        peak = fmax(peak, fmax(fabs(l), fabs(r)));
        put16(f, (uint32_t)(int32_t)lrint(l * 32767.0) & 0xFFFFu);
        put16(f, (uint32_t)(int32_t)lrint(r * 32767.0) & 0xFFFFu);
    }
    fclose(f);
    return peak;
}

static void put(uint32_t step, uint32_t note, uint32_t flags)
{
    uint8_t *nt = pattern_notes(fx_pat(), T, step);
    fx_trig(T, step, 100);
    nt[0] = (uint8_t)note;
    pattern_step(fx_pat(), T, step)->flags |= (uint8_t)flags;
}

static void clip(FILE *html, const clip_t *c)
{
    char path[1024];
    uint32_t s, len, from = 0;
    double peak;
    FILE *f;
    listen_reset();
    F_prj.bpm = BPM;
    F_prj.clock_out = 0;
    core_set_engine(&F_core, T, c->engine);
    if (c->engine == ENG_ACID) {
        project_set_base(&F_prj, T, 0, PID_ENGINE + ACID_WAVE, c->wave);
        project_set_base(&F_prj, T, 0, PID_ENGINE + ACID_RES, c->res);
        project_set_base(&F_prj, T, 0, PID_ENGINE + ACID_DRIVE, c->drive);
        project_set_base(&F_prj, T, 0, PID_ENGINE + ACID_CUTOFF, c->cutoff);
        project_set_base(&F_prj, T, 0, PID_ENGINE + ACID_ENVMOD, c->envmod);
    } else if (c->engine == ENG_VA) {
        project_set_base(&F_prj, T, 0, PID_ENGINE + VA_GLIDE, 44);
    }
    for (s = 0; s < 16u; s++) {
        uint32_t fl = 0, note = LINE[s].note;
        if (c->line == L_FULL)
            fl = (LINE[s].a ? SF_ACCENT : 0u) | (LINE[s].s ? SF_SLIDE : 0u);
        else if (c->line == L_ACC4) {
            note = s < 8u ? 36u : LINE[s].note;
            fl = s < 4u ? SF_ACCENT : 0u;
        }
        put(s, note + (c->engine == ENG_ACID ? 0u : 12u), fl);
    }
    core_commit(&F_core);
    snprintf(path, sizeof path, "%s/%s.r10g", OUT, c->file);
    f = fopen(path, "wb");
    if (f) {
        fwrite(&F_prj, 1, projfile_len(&F_prj), f);
        fclose(f);
    }
    memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
    len = (uint32_t)(seq_spp(&F_core.seq) * 32.0f) + 44118u / 2u;   /* two bars and half a second of tail */
    len = len / GROOVE_BLOCK * GROOVE_BLOCK;
    fx_play();
    while (from < len && from + GROOVE_BLOCK <= MAXF) {
        if (from >= (uint32_t)(seq_spp(&F_core.seq) * 32.0f) && F_core.seq.tp.playing)
            fx_play();                /* (stopped after two bars: the tail rings out) */
        core_render(&F_core, BL + from, BR + from, GROOVE_BLOCK);
        core_poll(&F_core);
        from += GROOVE_BLOCK;
    }
    peak = wav(c->file, len);
    printf("%-28s peak %6.2f dBFS\n", c->file, 20.0 * log10(peak + 1e-12));
    fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n",
            c->file, c->text);
}

int main(int argc, char **argv)
{
    char path[1024];
    FILE *html;
    uint32_t i;
    OUT = argc > 1 ? argv[1] : ".";
    snprintf(path, sizeof path, "%s/LISTEN.html", OUT);
    html = fopen(path, "w");
    if (!html) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(html, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>r10.groove 0.5.6: ACID, "
                  "ACCENT and SLIDE</title>\n<style>body{font:16px/1.5 system-ui,sans-serif;max-width:900px;"
                  "margin:2em auto;padding:0 1em}h2{margin:1.6em 0 .2em}\np{margin:.2em 0 .6em}.c{display:flex;"
                  "align-items:center;gap:1em;margin:.35em 0}audio{flex:0 0 300px;height:34px}</style></head><body>\n"
                  "<h1>r10.groove 0.5.6: the ACID engine, ACCENT and SLIDE</h1>\n<p>One 16-step line in C minor on "
                  "track 4 at 124 BPM, two bars, rendered by the firmware's own code on the computer through the whole "
                  "machine (the sequencer, the engine, the chain, the mix, the master, 44.1 kHz). ACID at its start "
                  "values but where named (CUTOFF 612 Hz, ENVMOD 50 %%, DECAY 304 ms, ACCENT 60 %%, GLIDE 60 ms, the "
                  "amp REL 10 ms). The line's accents sit on steps 1, 6, 9, 12 and 13, its slides on steps 3, 7, 10, 14 "
                  "and 16. The projects are here too (<code>*.r10g</code>): restore one with "
                  "<code>tools/export_project.sh</code> to hear it on the FM-1 once 0.5.6 is on it.</p>\n"
                  "<h2>Three RES settings, plain and with accents and slides</h2>\n");
    for (i = 0; i < NCLIPS; i++) {
        if (i == 6u)
            fprintf(html, "<h2>SAW against SQR</h2>\n");
        if (i == 8u)
            fprintf(html, "<h2>The top of RES, DRIVE, accents in a row</h2>\n");
        if (i == 11u)
            fprintf(html, "<h2>SLIDE and ACCENT on other engines</h2>\n");
        clip(html, &CLIPS[i]);
    }
    fprintf(html, "<p>Listen for: a slide glides into its note with no new pluck of the filter; an accent is louder "
                  "with a sharper squelch, and accents one after another climb; RES at 98 %% sings on the sweeps; DRIVE "
                  "adds grit at no more level.</p>\n</body></html>\n");
    fclose(html);
    printf("%s\n", path);
    return 0;
}
