/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Listening material for 0.5.0's release (docs/DESIGN.md § Per-track voice chain: the amp REL is the only release):
 * BASS, KEYS, PIANO, MALLETS and plucked STRINGS (NYLON) each play a short phrase (three notes, each held 0.4 s,
 * 1.2 s apart) through the whole machine on the host (the unit tests' core: the engine, the mix, the master) with
 * the amp REL short (23 ms), at the track's start (152 ms; PIANO 517 ms) and long (3 s), and the freed places' new
 * knobs (BODY, RING, STRIKE, SPREAD) at their ends and default. 16-bit stereo WAVs and LISTEN.html in OUTDIR. Host only:
 * tools/listen_rel.sh OUTDIR. Built against the tree before 0.5.0 with -DLR_OLD (19519a3: tools/listen_rel.sh
 * OUTDIR OLDTREE) it writes the same phrases as that firmware played them, named -before, for the page to set
 * side by side. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fixture.h"
#include "voice/chain.h"
#include "engines/bass.h"
#include "engines/keys.h"
#include "engines/piano.h"
#include "engines/mallets.h"
#include "engines/strings.h"

int t_fail, t_checks;                 /* (fixture.c's runner counts) */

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

static uint32_t frames(float s) { return (uint32_t)(s * 44117.647f) / GROOVE_BLOCK * GROOVE_BLOCK; }

static void run(uint32_t from, uint32_t to)
{
    for (; from < to && from + GROOVE_BLOCK <= MAXF; from += GROOVE_BLOCK)
        core_render(&F_core, BL + from, BR + from, GROOVE_BLOCK);
}

typedef struct {
    const char *file, *name;
    uint8_t track, engine;
    int8_t mode;                      /* STRINGS' MODE (-1: none) */
    uint8_t notes[3];
    int8_t knob;                      /* the new knob's engine id (-1: none) */
    const char *knob_name, *knob_text;
} eng_t;

static const eng_t ENG[] = {
    {"bass", "BASS (track 2)", 1, ENG_BASS, -1, {33, 40, 36}, 10, "BODY",
     "0 % the bare electric string (as before), 100 % a hollow wooden body"},
    {"keys", "KEYS TINE (track 3)", 2, ENG_KEYS, -1, {60, 64, 67}, 6, "RING",
     "the bell and the tick x1/8 at 0, the model's own at 48 % (the default), x16 at 100 %"},
    {"piano", "PIANO (track 4)", 3, ENG_PIANO, -1, {60, 64, 55}, 3, "STRIKE",
     "the hammer near the end (bright, glassy) at 0, an eighth along at 50 % (the default), the middle (hollow) at 100 %"},
    {"mallets", "MALLETS MARIMBA (track 10)", 9, ENG_MALLETS, -1, {60, 64, 67}, 4, "SPREAD",
     "the upper modes drawn toward the first at 0, the model's tuning at 70 % (the default), spread out at 100 %"},
    {"mallets-vibes", "MALLETS VIBES (track 10)", 9, ENG_MALLETS, -1, {60, 64, 67}, 4, "SPREAD", ""},
    {"nylon", "STRINGS NYLON (track 6)", 5, ENG_STRINGS, 2, {52, 57, 60}, -1, "", ""},
};
#define NENG (sizeof ENG / sizeof ENG[0])

static void phrase(const eng_t *e, int32_t rel, int32_t kv, const char *name, FILE *html, const char *text)
{
    uint32_t i, len = frames(3.8f);
    double peak;
    fx_reset();
    if (e->engine != F_prj.trk[e->track].engine)
        core_set_engine(&F_core, e->track, e->engine);
    if (e->mode >= 0)
        project_set_base(&F_prj, e->track, 0, PID_ENGINE, e->mode);
    if (!strcmp(e->file, "mallets-vibes"))
        project_set_base(&F_prj, e->track, 0, PID_ENGINE, MAL_VIBES);
    if (e->engine == ENG_KEYS)
        project_set_base(&F_prj, e->track, 0, PID_ENGINE + 7, 0);   /* (TREM 0: the release, not the tremolo) */
    if (rel >= 0)
        project_set_base(&F_prj, e->track, 0, PID_AENV + CH_REL, rel);
    if (kv >= 0)
        project_set_base(&F_prj, e->track, 0, PID_ENGINE + (uint32_t)e->knob, kv);
    memset(BL, 0, sizeof BL), memset(BR, 0, sizeof BR);
    for (i = 0; i < 3u; i++) {
        core_live(&F_core, e->track, 0, e->notes[i], 100);
        run(frames(1.2f * (float)i), frames(1.2f * (float)i + 0.4f));
        core_live(&F_core, e->track, 0, e->notes[i], 0);
        run(frames(1.2f * (float)i + 0.4f), frames(1.2f * (float)(i + 1u)));
    }
    run(frames(3.6f), len);
    peak = wav(name, len);
    printf("%-34s peak %6.2f dBFS\n", name, 20.0 * log10(peak + 1e-12));
    if (html)
        fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>%s</span></div>\n",
                name, text);
}

int main(int argc, char **argv)
{
    static const struct { const char *tag, *text; int32_t raw; } REL[3] = {
        {"short", "REL 23 ms", 40}, {"start", "REL at the track's start (152 ms; PIANO 517 ms)", -1}, {"long", "REL 3 s", 105}};
    char path[1024], name[96], text[400];
    FILE *html = 0;
    uint32_t e, r;
    OUT = argc > 1 ? argv[1] : ".";
#ifndef LR_OLD
    snprintf(path, sizeof path, "%s/LISTEN.html", OUT);
    html = fopen(path, "w");
    if (!html) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(html, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>r10.groove 0.5.0: REL is the "
                  "release</title>\n<style>body{font:16px/1.5 system-ui,sans-serif;max-width:900px;margin:2em auto;"
                  "padding:0 1em}h2{margin:1.6em 0 .2em}h3{margin:1em 0 .2em;font-size:1em}\np{margin:.2em 0 .6em}"
                  ".c{display:flex;align-items:center;gap:1em;margin:.35em 0}audio{flex:0 0 300px;height:34px}</style>"
                  "</head><body>\n<h1>r10.groove 0.5.0: the amp REL is the release</h1>\n<p>Each clip: three notes, each "
                  "held 0.4 s, 1.2 s apart, rendered by the firmware's own code on the computer through the whole "
                  "machine (the engine at its defaults, the mix, the master chain, 44.1 kHz, velocity 100). "
                  "<b>Before</b> is 0.5.0 part 2 (19519a3): the engine's own release knob at its default under the "
                  "REL named, the shorter of the two heard. <b>After</b> is this build: REL is the release. At the "
                  "track's start REL the two are the same sound.</p>\n");
#endif
    for (e = 0; e < NENG; e++) {
        if (html)
            fprintf(html, "<h2>%s</h2>\n", ENG[e].name);
        for (r = 0; r < 3u; r++) {
#ifdef LR_OLD
            snprintf(name, sizeof name, "%s-rel-%s-before", ENG[e].file, REL[r].tag);
            phrase(&ENG[e], REL[r].raw, -1, name, 0, "");
#else
            if (html)
                fprintf(html, "<h3>%s</h3>\n", REL[r].text);
            snprintf(name, sizeof name, "%s-rel-%s-before", ENG[e].file, REL[r].tag);
            fprintf(html, "<div class=\"c\"><audio controls preload=\"none\" src=\"%s.wav\"></audio><span>before</span>"
                          "</div>\n", name);
            snprintf(name, sizeof name, "%s-rel-%s-after", ENG[e].file, REL[r].tag);
            phrase(&ENG[e], REL[r].raw, -1, name, html, "after");
#endif
        }
#ifndef LR_OLD
        if (ENG[e].knob >= 0) {
            static const char *const AT[3] = {"min", "default", "max"};
            const param_def_t *d;
            param_sel_t sel = {0, 0, {0, 0}};
            int32_t v[3];
            sel.engine = ENG[e].engine;
            d = params_def(&sel, PID_ENGINE + (uint32_t)ENG[e].knob);
            v[0] = d->min, v[1] = d->def, v[2] = d->max;
            fprintf(html, "<h3>%s (new: where the release knob was): %s</h3>\n", ENG[e].knob_name,
                    ENG[e].knob_text[0] ? ENG[e].knob_text : "as above");
            for (r = 0; r < 3u; r++) {
                char val[12];
                params_format(d, v[r], val);
                snprintf(name, sizeof name, "%s-%s-%s", ENG[e].file, ENG[e].knob_name, AT[r]);
                snprintf(text, sizeof text, "%s %s (%s)", ENG[e].knob_name, val, AT[r]);
                phrase(&ENG[e], -1, v[r], name, html, text);
            }
        }
#endif
    }
    if (html) {
        fprintf(html, "</body></html>\n");
        fclose(html);
        printf("%s\n", path);
    }
    return 0;
}
