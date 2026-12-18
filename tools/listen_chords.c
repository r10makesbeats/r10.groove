/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Listening material for 0.4.2's six-note chords, NOTES and STRUM: a 13th chord on KEYS (track 3) and on VA (track
 * 4), played as a key's live chord through the whole machine on the host (the unit tests' core: the engine, the
 * mix, the master), as 16-bit stereo WAVs with an index page. Each clip plays the chord twice, 1.3 s apart (ALT's
 * and RANDOM's second chord differs from the first), and prints the frames at which the sequencer started each
 * note of the first. Host only: tools/listen_chords.sh OUTDIR builds and runs it. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "listen_rate.h"
#include "seq/live.h"

int t_fail, t_checks;                 /* (fixture.c's runner counts) */

typedef struct {
    const char *file, *text;
    uint8_t chord, notes;
    int16_t st[ST_N];                 /* TIME (2 ms a step) MODE SHAPE HUMAN TAPER */
} clip_t;

static const clip_t CLIPS[] = {
    {"together", "Before: the six notes together (STRUM TIME 0: what every older project plays).", CHD_DOM13, 6,
     {0, 0, 0, 0, 0}},
    {"up-60ms", "TIME 60 ms, MODE UP: low note first.", CHD_DOM13, 6, {30, STM_UP, 0, 0, 0}},
    {"down-60ms", "TIME 60 ms, MODE DOWN: high note first.", CHD_DOM13, 6, {30, STM_DOWN, 0, 0, 0}},
    {"alt-60ms", "TIME 60 ms, MODE ALT: the first chord up, the second down.", CHD_DOM13, 6, {30, STM_ALT, 0, 0, 0}},
    {"random-120ms", "TIME 120 ms, MODE RANDOM: a new order each chord.", CHD_DOM13, 6, {60, STM_RANDOM, 0, 0, 0}},
    {"shape-plus-250ms", "TIME 250 ms, SHAPE +100: the gaps close up toward the end.", CHD_DOM13, 6,
     {125, STM_UP, 100, 0, 0}},
    {"shape-even-250ms", "TIME 250 ms, SHAPE 0: even, to hold the two beside it against.", CHD_DOM13, 6,
     {125, STM_UP, 0, 0, 0}},
    {"shape-minus-250ms", "TIME 250 ms, SHAPE -100: the gaps open out.", CHD_DOM13, 6, {125, STM_UP, -100, 0, 0}},
    {"human-100", "TIME 0, HUMAN 100 %: a block chord loosened (up to 10 ms and a quarter of the level a note).",
     CHD_DOM13, 6, {0, STM_UP, 0, 100, 0}},
    {"human-100-up-60ms", "TIME 60 ms UP with HUMAN 100 %.", CHD_DOM13, 6, {30, STM_UP, 0, 100, 0}},
    {"taper-minus-100", "TIME 60 ms UP, TAPER -100: each later note softer (the last at 40 %).", CHD_DOM13, 6,
     {30, STM_UP, 0, 0, -100}},
    {"taper-plus-100", "TIME 60 ms UP, TAPER +100: the first notes soft, the last at full level.", CHD_DOM13, 6,
     {30, STM_UP, 0, 0, 100}},
    {"notes-1", "NOTES 1: the root alone (no strum on one note).", CHD_DOM13, 1, {30, STM_UP, 0, 0, 0}},
    {"notes-3", "NOTES 3: root, 3rd, 5th; TIME 60 ms UP.", CHD_DOM13, 3, {30, STM_UP, 0, 0, 0}},
    {"notes-6", "NOTES 6: all of it (root, 3rd, 5th, 7th, 9th, 13th); TIME 60 ms UP.", CHD_DOM13, 6,
     {30, STM_UP, 0, 0, 0}},
    {"min11-up-90ms", "MIN11 (all six: root, b3, 5, b7, 9, 11), TIME 90 ms UP, TAPER -40.", CHD_MIN11, 6,
     {45, STM_UP, 0, 0, -40}},
    {"maj13-down-90ms", "MAJ13, TIME 90 ms DOWN, SHAPE +50, HUMAN 30.", CHD_MAJ13, 6, {45, STM_DOWN, 50, 30, 0}},
};
#define NCLIPS (sizeof CLIPS / sizeof CLIPS[0])

#define MAXF (44118u * 4u)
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

/* render to frame `to`, noting each note-on the sequencer hands the pool on the track (its frame and velocity) */
static uint32_t ON_AT[16], ON_NOTE[16], ON_VEL[16], NON;
static void run(uint32_t from, uint32_t to, uint32_t track)
{
    while (from < to && from + GROOVE_BLOCK <= MAXF) {
        uint32_t i;
        core_render(&F_core, BL + from, BR + from, GROOVE_BLOCK);
        for (i = 0; i < F_core.blk_ev; i++) {
            const seq_ev_t *e = &F_core.ev[i];
            if (e->type == EV_NOTE_ON && e->track == track && NON < 16u) {
                ON_AT[NON] = from + (uint32_t)e->at, ON_NOTE[NON] = e->note, ON_VEL[NON++] = e->vel;
            }
        }
        from += GROOVE_BLOCK;
    }
}

static uint32_t frames(float s) { return (uint32_t)(s * 44117.647f) / GROOVE_BLOCK * GROOVE_BLOCK; }

static void key(uint32_t track, const uint8_t *ch, uint32_t n, uint32_t vel)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        if (vel)
            core_live_chord(&F_core, track, ch[i], vel, i, n);
        else
            core_live(&F_core, track, 0, ch[i], 0);
    }
}

static void clip(FILE *html, uint32_t track, const char *eng, const clip_t *c)
{
    char name[96];
    uint8_t ch[LIVE_CHORD_MAX];
    uint32_t n, i, len = frames(3.4f);
    double peak;
    listen_reset();
    F_core.sel_track = (uint8_t)track;
    F_prj.live[track].chord = c->chord;
    live_set_notes(&F_prj.live[track], c->notes);
    for (i = 0; i < ST_N; i++)
        project_set_base(&F_prj, track, 0, PID_STRUM + i, c->st[i]);
    n = live_chord(&F_prj, track, 48, ch);    /* C3 */
    memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
    NON = 0;
    key(track, ch, n, 100);
    run(0, frames(0.9f), track);
    key(track, ch, n, 0);
    run(frames(0.9f), frames(1.3f), track);
    key(track, ch, n, 100);
    run(frames(1.3f), frames(2.2f), track);
    key(track, ch, n, 0);
    run(frames(2.2f), len, track);
    snprintf(name, sizeof name, "%s-%s", eng, c->file);
    peak = wav(name, len);
    printf("%-26s peak %6.2f dBFS  first chord:", name, 20.0 * log10(peak + 1e-12));
    for (i = 0; i < n && i < NON; i++)
        printf(" %u@%.0fms/v%u", ON_NOTE[i], (double)ON_AT[i] * 1000.0 / 44117.647, ON_VEL[i]);
    printf("\n");
    fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n", name,
            c->text);
}

int main(int argc, char **argv)
{
    static const struct { uint8_t track; const char *file, *name; } ENG[2] = {{2, "keys", "KEYS (track 3)"},
                                                                             {3, "va", "VA (track 4)"}};
    char path[1024];
    FILE *html;
    uint32_t e, i;
    OUT = argc > 1 ? argv[1] : ".";
    snprintf(path, sizeof path, "%s/LISTEN.html", OUT);
    html = fopen(path, "w");
    if (!html) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(html, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>r10.groove 0.4.2: six-note "
                  "chords, NOTES and STRUM</title>\n<style>body{font:16px/1.5 system-ui,sans-serif;max-width:860px;"
                  "margin:2em auto;padding:0 1em}h2{margin:1.6em 0 .2em}\np{margin:.2em 0 .6em}.c{display:flex;"
                  "align-items:center;gap:1em;margin:.35em 0}audio{flex:0 0 300px;height:34px}</style></head><body>\n"
                  "<h1>r10.groove 0.4.2: six-note chords, NOTES and STRUM</h1>\n<p>One key (C3) with CHORD DOM13: C E G "
                  "Bb D A, six notes. Each clip plays the chord twice, rendered by the firmware's own code on the "
                  "computer through the whole machine (the engine at its defaults, the mix, the master chain, 44.1 "
                  "kHz, velocity 100). The first clip of each engine is the chord with no strum, as before 0.4.2; the "
                  "others set the track's STRUM knobs named (ARP page, second bank; TAPER on the fourth).</p>\n");
    for (e = 0; e < 2u; e++) {
        fprintf(html, "<h2>%s</h2>\n", ENG[e].name);
        for (i = 0; i < NCLIPS; i++)
            clip(html, ENG[e].track, ENG[e].file, &CLIPS[i]);
    }
    fprintf(html, "</body></html>\n");
    fclose(html);
    printf("%s\n", path);
    return 0;
}
