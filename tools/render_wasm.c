/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The export's renderer in the browser (web/site/projects/: the PROJECTS panel), built by tools/build_wasm.sh: the very
 * tools/render.c the desktop export runs (its main() left out), driven a pass at a time from JavaScript instead of a
 * fork a pass. The desktop tool forks every pass from one machine set up once, so each starts from the same bits; here
 * the worker (web/site/projects/render_worker.js) takes a copy of the whole linear memory after rw_setup and puts it
 * back before every pass: the same start, the same bits out. Files go through Emscripten's in-memory file system.
 *
 *   rw_setup(in, out, loops, rate, master, source, want_lo, want_hi)
 *                                                    the machine, the project file in, the patterns of want (a bit
 *                                                    a pattern, as --patterns) scanned, out/README.txt: the count of
 *                                                    patterns to render (< 0: an error)
 *   rw_pat(i, what)                                  pattern i's number (0), steps (1), longest track (2), cycle (3)
 *   rw_bpm()                                         the project's tempo
 *   rw_run(i, kind, track, lane, path, pdir)         one pass of pattern i into path (kind 0: master.wav, and
 *                                                    pdir/pattern.mid and pdir/.played)
 *   rw_plan(i, pdir)                                 after pattern i's master pass: its .played read (and removed),
 *                                                    the stems' passes planned with pattern i's own tracks and kits
 *                                                    (their count); rw_plan_pass(k, what):
 *                                                    kind (0), track (1), lane (2); rw_plan_path(k): the file
 *   rw_brk()                                         the heap's top (the worker copies the memory up to it) */
#define RENDER_NO_MAIN
#include "render.c"
#include <emscripten.h>
#include <unistd.h>

static opts_t w_o;
static pat_t w_pt[GROOVE_PATTERNS];
static uint32_t w_np;
static pass_t w_plan[STEM_PASSES];
static uint32_t w_nplan;

EMSCRIPTEN_KEEPALIVE int rw_setup(const char *in, const char *out, uint32_t loops, uint32_t rate, uint32_t master,
                                  const char *source, uint32_t want_lo, uint32_t want_hi)
{
    uint8_t *blob;
    size_t blen;
    int r;
    if (!loops || loops > 64u || (rate != 44100u && rate != 48000u))
        return -10;
    memset(&w_o, 0, sizeof w_o);
    w_o.loops = loops, w_o.rate = rate, w_o.master_on = master ? 1u : 0u, w_o.stems = 1, w_o.jobs = 1;
    machine_init();
    blob = read_file(in, &blen);
    r = project_load(blob, blen);
    free(blob);
    if (r)
        return r == -2 ? -2 : -1;
    w_np = scan_patterns((uint64_t)want_hi << 32 | want_lo, loops, w_pt);
    mkdirs(out);
    write_readme(out, &w_o, source, w_pt, w_np);
    fflush(stdout);
    return (int)w_np;
}

EMSCRIPTEN_KEEPALIVE uint32_t rw_pat(uint32_t i, uint32_t what)
{
    if (i >= w_np)
        return 0;
    return what == 0 ? w_pt[i].idx + 1u : what == 1 ? w_pt[i].steps : what == 2 ? w_pt[i].loop : w_pt[i].cycle;
}

EMSCRIPTEN_KEEPALIVE uint32_t rw_bpm(void) { return prj.bpm; }

EMSCRIPTEN_KEEPALIVE void rw_run(uint32_t i, uint32_t kind, uint32_t track, uint32_t lane, const char *path,
                                 const char *pdir)
{
    pass_t ps;
    if (i >= w_np)
        die("no such pattern", 0);
    ps.kind = kind, ps.track = track, ps.lane = lane;
    snprintf(ps.path, sizeof ps.path, "%s", path);
    mkdirs(pdir);
    run_pass(&ps, &w_pt[i], &w_o, pdir);
    fflush(stdout);
}

EMSCRIPTEN_KEEPALIVE int rw_plan(uint32_t i, const char *pdir)
{
    char path[4096];
    unsigned int tracks = 0;
    unsigned long long lanes = 0;
    FILE *f;
    snprintf(path, sizeof path, "%s/.played", pdir);
    f = fopen(path, "r");
    if (!f)
        return -1;
    if (fscanf(f, "%u %llu", &tracks, &lanes) != 2) {
        fclose(f);
        return -1;
    }
    fclose(f);
    remove(path);
    if (i >= w_np)
        return -1;
    on_pattern(w_pt[i].idx);          /* (0.5.8: this pattern's tracks and kits, as the desktop's parent takes them;
                                       * until then the set-up machine's pattern planned every pattern's stems) */
    w_nplan = stem_passes(pdir, tracks, lanes, w_plan);
    return (int)w_nplan;
}

EMSCRIPTEN_KEEPALIVE uint32_t rw_plan_pass(uint32_t k, uint32_t what)
{
    if (k >= w_nplan)
        return 0;
    return what == 0 ? w_plan[k].kind : what == 1 ? w_plan[k].track : w_plan[k].lane;
}

EMSCRIPTEN_KEEPALIVE const char *rw_plan_path(uint32_t k) { return k < w_nplan ? w_plan[k].path : ""; }

EMSCRIPTEN_KEEPALIVE uint32_t rw_brk(void) { return (uint32_t)(uintptr_t)sbrk(0); }
