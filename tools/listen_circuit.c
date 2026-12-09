/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Listening material for 0.5.7's CIRCUIT drum family: each model dry (four hits on the KIT track at 96 BPM, the
 * third accented, no sends), then one two-bar beat played by CIRCUIT's models and by ANALOG's counterparts over the
 * same closed hat, all through the whole machine on the host (the unit tests' core: the engine, the chain, the mix,
 * the master) as 16-bit stereo WAVs with the project each clip is (.r10g: restore it with tools/export_project.sh)
 * and an index page. Host only: tools/listen_circuit.sh OUTDIR builds and runs it. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fixture.h"
#include "engines/kit.h"
#include "store/projfile.h"

int t_fail, t_checks;                 /* (fixture.c's runner counts) */

#define MAXF (44118u * 9u)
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

/* the beat: a part a row, 32 steps (two bars of 16ths): x a hit, A an accented hit */
enum { P_KICK, P_SNARE, P_CLAP, P_HAT, P_RIM, P_TOM, PARTS };
static const char *const BEAT[PARTS] = {
    "x.....x...x.....x.....x..x......",
    "....x.......x.......x.......x...",
    "............A...............A...",
    "x.x.x.x.x.x.x.xxx.x.x.x.x.x.x.x.",
    ".......x.........x.....x........",
    "..........................x.xx..",
};

/* sounds 1..6 of the kit with these models, the steps written, the clip rendered (bars of 16ths, then the tail) */
static void render(FILE *html, const char *file, const char *text, const uint8_t *models, uint32_t nsounds,
                   const char *const *rows, uint32_t steps, uint32_t bpm)
{
    char path[1024];
    uint32_t s, i, len, from = 0, play;
    double peak;
    FILE *f;
    fx_reset();
    F_prj.clock_out = 0;
    core_set_engine(&F_core, 0, ENG_KIT);
    core_set_bpm(&F_core, (int32_t)bpm);
    for (i = 0; i < nsounds; i++) {
        uint32_t lane = project_track_lane(&F_prj, 0, i);
        project_reset_sound(&F_prj, 0, i, models[i]);
        for (s = 0; s < steps && rows[i][s]; s++)
            if (rows[i][s] != '.') {
                fx_trig(lane, s, rows[i][s] == 'A' ? 127u : 100u);
                if (rows[i][s] == 'A')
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
    play = (uint32_t)(seq_spp(&F_core.seq) * (float)steps);
    len = play + 44118u;              /* the steps and a second of tail */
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
    printf("%-22s peak %6.2f dBFS\n", file, 20.0 * log10(peak + 1e-12));
    fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n",
            file, text);
}

int main(int argc, char **argv)
{
    static const char *const ABOUT[DRUM_COUNT - DRUM_CIRC0] = {
        "PUNCH, the first kit's kick: a rounded triangle sweeping down onto 49 Hz, held 40 ms, a long decay.",
        "BITE, its snare: two shells dropping at the hit, SNAPPY noise.",
        "SLAP, its clap: four bursts 12 ms apart and a room tail.",
        "SWOOP, its tom: three partials sweeping down together, a stick.",
        "STICK, its rim shot: a low tock and a high tick struck by a pulse.",
        "PUCK, the second kit's kick: small and tight, a sine dropping onto 45 Hz.",
        "SNIP, its snare: a short shell tone with snappy wires, folded down.",
        "BONK, its tom: a tone gliding down onto its note, a strike, a burst of noise.",
        "BLOOM, the third kit's kick: a resonator whose own feedback is the long boom.",
        "SHOT, its snare: two tuned shells and snappy noise.",
        "CROWD, its clap: three quick hands, then the main clap and a room.",
        "DONK, its cowbell: two drifting square tones through a band.",
        "PLUNK, its tom: a struck resonator with the head's noise.",
        "PALM, its conga: the tom's circuit, higher and brighter.",
    };
    static const char *const DRY = "x...x...A...x...";
    static const uint8_t CIRC_A[PARTS] = {DRUM_PUNCH, DRUM_BITE, DRUM_SLAP, DRUM_CHAT, DRUM_STICK, DRUM_SWOOP};
    static const uint8_t CIRC_B[PARTS] = {DRUM_PUCK, DRUM_SNIP, DRUM_SLAP, DRUM_CHAT, DRUM_STICK, DRUM_SWOOP};
    static const uint8_t ANALOG[PARTS] = {DRUM_THUMP, DRUM_SMACK, DRUM_HANDS, DRUM_CHAT, DRUM_TOCK, DRUM_THUD};
    static const uint8_t CIRC_C[PARTS] = {DRUM_BLOOM, DRUM_SHOT, DRUM_CROWD, DRUM_CHAT, DRUM_DONK, DRUM_PLUNK};
    char path[1024];
    FILE *html;
    uint32_t m;
    OUT = argc > 1 ? argv[1] : ".";
    snprintf(path, sizeof path, "%s/LISTEN.html", OUT);
    html = fopen(path, "w");
    if (!html) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(html, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>r10.groove 0.5.7: CIRCUIT "
                  "drums</title>\n<style>body{font:16px/1.5 system-ui,sans-serif;max-width:900px;margin:2em auto;"
                  "padding:0 1em}h2{margin:1.6em 0 .2em}\np{margin:.2em 0 .6em}.c{display:flex;align-items:center;"
                  "gap:1em;margin:.35em 0}audio{flex:0 0 300px;height:34px}</style></head><body>\n"
                  "<h1>r10.groove 0.5.7: the CIRCUIT drum family</h1>\n<p>Drum circuits modelled part by part (a "
                  "modified port of two GPL-3.0 drum modules, NOTICE), rendered by the firmware's own code on the "
                  "computer through the whole machine (the sequencer, the KIT engine, the chain, the mix, the master, "
                  "44.1 kHz). Every model at its default knobs. Fourteen models fitted; the second kit's hats and cymbal "
                  "and the third kit's cymbal and hats did not (docs/DESIGN.md &sect; Kit track). The projects are here too "
                  "(<code>*.r10g</code>): restore one with <code>tools/export_project.sh</code> to hear it on the FM-1 "
                  "once 0.5.7 is on it.</p>\n<h2>Each model dry</h2>\n<p>Four hits at 96 BPM, the third accented, no "
                  "sends.</p>\n");
    for (m = DRUM_CIRC0; m < DRUM_COUNT; m++) {
        char file[64];
        uint8_t one[1];
        const char *rows[1];
        one[0] = (uint8_t)m;
        rows[0] = DRY;
        snprintf(file, sizeof file, "dry-%s", DRUM_NAMES[m]);
        for (char *c = file; *c; c++)
            *c = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
        render(html, file, ABOUT[m - DRUM_CIRC0], one, 1, rows, 16, 96);
    }
    fprintf(html, "<h2>CIRCUIT against ANALOG</h2>\n<p>One two-bar beat at 92 BPM (kick, snare, clap on the "
                  "backbeats, hats, rim, a tom fill), the same closed hat (CLASSIC's C HAT) under each, every sound at "
                  "LEVEL 100 and its defaults.</p>\n");
    render(html, "loop-circuit-a", "CIRCUIT, the first kit: PUNCH, BITE, SLAP, STICK, SWOOP.", CIRC_A, PARTS, BEAT, 32,
           92);
    render(html, "loop-circuit-b", "CIRCUIT, the second kit's kick and snare: PUCK, SNIP (the rest as above).", CIRC_B,
           PARTS, BEAT, 32, 92);
    render(html, "loop-circuit-c", "CIRCUIT, the third kit: BLOOM, SHOT, CROWD, DONK (on the rim's steps), PLUNK.",
           CIRC_C, PARTS, BEAT, 32, 92);
    render(html, "loop-analog", "ANALOG, the sound-alikes: THUMP, SMACK, HANDS, TOCK, THUD.", ANALOG, PARTS, BEAT, 32,
           92);
    fprintf(html, "<p>Listen for: CIRCUIT's kick holds full level before it falls and its sweep is a drop you hear; "
                  "the snare's noise is its own gated burst over the shells; the clap's bursts are distinct; ANALOG's "
                  "are smoother and rounder.</p>\n</body></html>\n");
    fclose(html);
    printf("%s\n", path);
    return 0;
}
