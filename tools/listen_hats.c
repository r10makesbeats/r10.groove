/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Listening material for 0.5.9's CIRCUIT hats (SNICK, FIZZ, CHICK, SWISH): each hat at its defaults and at a few
 * DECAY and TONE settings (four hits at 96 BPM: soft, medium, hard, accented), a closed / open pattern on each pair
 * (the closed hat cutting the open one), and an 8-step groove of each pair over its kit's kick and clap or snare
 * (PUNCH and SLAP, BLOOM and SHOT), played four times, all through the whole machine on the host (the unit tests'
 * core: the engine, the chain, the mix, the master) as 16-bit stereo WAVs with the project each clip is (.r10g:
 * restore it with tools/export_project.sh) and an index page. Host only: tools/listen_hats.sh OUTDIR builds and runs
 * it. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "listen_rate.h"
#include "engines/kit.h"
#include "store/projfile.h"

int t_fail, t_checks;                 /* (fixture.c's runner counts) */

#define MAXF (44118u * 12u)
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

/* a sound: its model and up to two knobs set (k < 0: none), raw values */
typedef struct { uint8_t model; int8_t k1; int16_t v1; int8_t k2; int16_t v2; } snd_t;

/* the sounds into sounds 1..n of the kit, the rows' steps written (a step: '.' none, 'A' accented at 127, '1'..'9'
 * velocity 14 a digit, 'x' 100), the track LEN steps played reps times, then a second of tail */
static void render(FILE *html, const char *file, const char *text, const snd_t *snd, uint32_t nsounds,
                   const char *const *rows, uint32_t steps, uint32_t reps, uint32_t bpm)
{
    char path[1024];
    uint32_t s, i, len, from = 0, play;
    double peak;
    FILE *f;
    listen_reset();
    F_prj.clock_out = 0;
    core_set_engine(&F_core, 0, ENG_KIT);
    core_set_bpm(&F_core, (int32_t)bpm);
    for (i = 0; i < nsounds; i++) {
        uint32_t lane = project_track_lane(&F_prj, 0, i);
        project_reset_sound(&F_prj, 0, i, snd[i].model);
        if (snd[i].k1 >= 0)
            ks_set(F_prj.ks[0][i].p, pid_drum((uint32_t)snd[i].k1), snd[i].v1);
        if (snd[i].k2 >= 0)
            ks_set(F_prj.ks[0][i].p, pid_drum((uint32_t)snd[i].k2), snd[i].v2);
        for (s = 0; s < steps && rows[i][s]; s++) {
            char c = rows[i][s];
            if (c == '.')
                continue;
            fx_trig(lane, s, c == 'A' ? 127u : c >= '1' && c <= '9' ? (uint32_t)(c - '0') * 14u : 100u);
            if (c == 'A')
                pattern_step(fx_pat(), lane, s)->flags |= SF_ACCENT;
        }
    }
    fx_pat()->trk[0].len = (uint8_t)steps;   /* (the KIT track's length: its lanes share it) */
    core_commit(&F_core);
    snprintf(path, sizeof path, "%s/%s.r10g", OUT, file);
    f = fopen(path, "wb");
    if (f) {
        fwrite(&F_prj, 1, projfile_len(&F_prj), f);
        fclose(f);
    }
    memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
    play = (uint32_t)(seq_spp(&F_core.seq) * (float)(steps * reps));
    len = play + 44118u;
    len = len / GROOVE_BLOCK * GROOVE_BLOCK;
    fx_play();
    while (from < len && from + GROOVE_BLOCK <= MAXF) {
        if (from >= play && F_core.seq.tp.playing)
            fx_play();                /* (stopped after the steps: the tail rings out) */
        core_render(&F_core, BL + from, BR + from, GROOVE_BLOCK);
        core_poll(&F_core);
        from += GROOVE_BLOCK;
    }
    peak = wav(file, len);
    printf("%-26s peak %6.2f dBFS\n", file, 20.0 * log10(peak + 1e-12));
    fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n",
            file, text);
}

int main(int argc, char **argv)
{
    static const uint8_t HATS[4] = {DRUM_SNICK, DRUM_FIZZ, DRUM_CHICK, DRUM_SWISH};
    static const char *const ABOUT[4] = {
        "SNICK, the first kit's closed hat: its recording played short (DECAY 70 ms).",
        "FIZZ, its open hat: the same recording let ring (DECAY 450 ms).",
        "CHICK, the third kit's closed hat: six square tones through the circuit's filters (DECAY 85 ms).",
        "SWISH, its open hat: the same circuit held, then a straight fade (DECAY 450 ms, HOLD 50 %).",
    };
    /* each hat's variations: (knob, raw, knob, raw, what) */
    static const struct { int8_t k1; int16_t v1; int8_t k2; int16_t v2; const char *tag, *what; } VAR[5] = {
        {-1, 0, -1, 0, "default", "at its defaults"},
        {1, 0, -1, 0, "decay-min", "DECAY at its shortest"},
        {1, 127, -1, 0, "decay-max", "DECAY at its longest"},
        {2, 0, -1, 0, "tone-0", "TONE 0 % (darkest)"},
        {2, 100, -1, 0, "tone-100", "TONE 100 % (brightest / thinnest)"},
    };
    static const char *const DRY[1] = {"4...7...x...A..."};   /* soft 56, 98, 100, accented 127 */
    /* closed / open: the open hat rings, the closed one cuts it */
    static const char *const CHOKE[2] = {"....x.......x.x.", "x.......x.x.....",};
    static const char *const GROOVE[4] = {"x.....x.", "....A...", "x.x.x.x5", "...x...."};   /* kick, clap / snare,
                                                                                         * closed, open */
    char path[1024];
    FILE *html;
    uint32_t h, k;
    OUT = argc > 1 ? argv[1] : ".";
    snprintf(path, sizeof path, "%s/LISTEN.html", OUT);
    html = fopen(path, "w");
    if (!html) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(html, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>r10.groove 0.5.9: CIRCUIT "
                  "hats</title>\n<style>body{font:16px/1.5 system-ui,sans-serif;max-width:900px;margin:2em auto;"
                  "padding:0 1em}h2{margin:1.6em 0 .2em}\np{margin:.2em 0 .6em}.c{display:flex;align-items:center;"
                  "gap:1em;margin:.35em 0}audio{flex:0 0 300px;height:34px}</style></head><body>\n"
                  "<h1>r10.groove 0.5.9: the CIRCUIT family's hats</h1>\n<p>Four hats added to the CIRCUIT family "
                  "(a modified port of two GPL-3.0 drum modules, NOTICE): SNICK and FIZZ play the first kit's hat "
                  "recording, CHICK and SWISH run the third kit's hat circuit. Rendered by the firmware's own code "
                  "on the computer through the whole machine (the sequencer, the KIT engine, the chain, the mix, the "
                  "master, 44.1 kHz). The projects are here too (<code>*.r10g</code>): restore one with "
                  "<code>tools/export_project.sh</code> to hear it on the FM-1 once 0.5.9 is on it.</p>\n");
    for (h = 0; h < 4u; h++) {
        fprintf(html, "<h2>%s</h2>\n<p>%s Four hits at 96 BPM: velocity 56, 98, 100, then 127 accented; no "
                      "sends.</p>\n", DRUM_NAMES[HATS[h]], ABOUT[h]);
        for (k = 0; k < 5u; k++) {
            char file[64], text[160];
            snd_t s = {HATS[h], VAR[k].k1, VAR[k].v1, VAR[k].k2, VAR[k].v2};
            snprintf(file, sizeof file, "%s-%s", DRUM_NAMES[HATS[h]], VAR[k].tag);
            for (char *c = file; *c; c++)
                *c = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
            snprintf(text, sizeof text, "%s %s.", DRUM_NAMES[HATS[h]], VAR[k].what);
            render(html, file, text, &s, 1, DRY, 16, 1, 96);
        }
    }
    fprintf(html, "<h2>The choke</h2>\n<p>The open hat on steps 1, 9 and 11, the closed hat on 5, 13 and 15: each "
                  "closed hit cuts the open hat ringing (one hi-hat), 96 BPM.</p>\n");
    {
        const snd_t a[2] = {{DRUM_SNICK, -1, 0, -1, 0}, {DRUM_FIZZ, -1, 0, -1, 0}};
        const snd_t b[2] = {{DRUM_CHICK, -1, 0, -1, 0}, {DRUM_SWISH, -1, 0, -1, 0}};
        render(html, "choke-snick-fizz", "SNICK cutting FIZZ.", a, 2, CHOKE, 16, 2, 96);
        render(html, "choke-chick-swish", "CHICK cutting SWISH.", b, 2, CHOKE, 16, 2, 96);
    }
    fprintf(html, "<h2>In a groove</h2>\n<p>Eight steps played four times at 92 BPM: the kick, the clap or snare "
                  "accented on the backbeat, closed hats on the eighths (the last softer), an open hat on step 4, "
                  "every sound at its defaults.</p>\n");
    {
        const snd_t a[4] = {{DRUM_PUNCH, -1, 0, -1, 0}, {DRUM_SLAP, -1, 0, -1, 0}, {DRUM_SNICK, -1, 0, -1, 0},
                            {DRUM_FIZZ, -1, 0, -1, 0}};
        const snd_t b[4] = {{DRUM_BLOOM, -1, 0, -1, 0}, {DRUM_SHOT, -1, 0, -1, 0}, {DRUM_CHICK, -1, 0, -1, 0},
                            {DRUM_SWISH, -1, 0, -1, 0}};
        render(html, "groove-punch-slap-snick-fizz", "The first kit: PUNCH, SLAP, SNICK, FIZZ.", a, 4, GROOVE, 8, 4,
               92);
        render(html, "groove-bloom-shot-chick-swish", "The third kit: BLOOM, SHOT, CHICK, SWISH.", b, 4, GROOVE, 8, 4,
               92);
    }
    fprintf(html, "<p>Listen for: SNICK and FIZZ are a recording, crisp and a little papery; CHICK and SWISH are "
                  "the circuit's metal, a ringing chord of squares. Each closed hit cuts the open hat cleanly, "
                  "with no click.</p>\n</body></html>\n");
    fclose(html);
    printf("%s\n", path);
    return 0;
}
