# CPU status: why busy songs overload (2026-12-01)

Where the CPU investigation stands after 0.2.4 → 0.2.8. Read this before changing anything in the render, the voice
pool or the governor. The numbers are per mille of one core (1000 = a whole 5.8 ms block of 256 frames).

## The answer so far

**A song with many different engines costs about 1.7x the sum of its parts because the chip's instruction cache
thrashes.** The voice loop runs every voice for each 64-frame control chunk (`vpool_render_grp`, `voice/pool.c`: the
outer loop is the chunk, `GROOVE_CTL` = 64 frames; the inner loop is the voices). A busy song cycles through ~10
engines' code (LOFI's engines alone are ~92 KB of flash code) four times per block. Most of it reloads from flash
each time. The single-engine bench rows never see this: they repeat one engine, so its code stays cached.

The proof is from the 0.2.7 device bench (`build/device_bench_0.2.7.txt`, `cache` rows):

| Bench row | Measured | Sum of single-voice rows | Factor |
|---|---|---|---|
| 8 voices, VA only | 694 | 707 | 0.98 |
| 8 voices, KEYS only | 319 | 329 | 0.97 |
| 8 voices, 8 different engines | 654 | 386 | **1.70** |
| the same 8, each with an insert | 841 | 523 | **1.61** |

1.70x is exactly the overcost the governor sees on core 1 while LOFI plays (its measured ratio sits at 1.7-1.75).

## Ruled out (don't re-investigate)

- **The cores slowing each other down.** The 0.2.6 `cont` rows run the same work alone and beside a heavy job on
  the other core: x0.93-1.00 for voices, the master chain with a SAMPLER, and the reverb.
- **The serial mix after the cores join.** 0.2.5's CPU MODE POWER runs the sends and master one block behind on
  core 2 (+5.8 ms). It moved the cost to core 2 and gave no gain on the device; r10 heard no change. LOW LAT is the
  default again since 0.2.6. POWER is still selectable (GLO, CLICK bank, K4).
- **Live-only effects** (the split, timing, MIDI). The 0.2.7 `song` row plays the RAM project silently on one core
  and reproduces the live per-track costs (STRINGS 305 vs 300 live, CHOIR 255 vs 285, KEYS 136 vs 150, BASS 79 vs
  ~95, FLUTE 81 vs ~95, TEXTURE 81 vs ~90).
- **Per-track inserts as the big cost.** All track inserts in LOFI B together are ~110 of ~2050 (~5 %). r10 asked
  about FX buses instead of per-track inserts. Worth it only where one expensive effect sits on several tracks;
  re-check on TRAP and SOUL after the voice fix.
- **The "mix 8va" jump (348 → 496-501 since 0.2.5).** This is a bench accounting artifact, not a render regression:
  that row's own blocks read median 366, p90 390, max 396 (`mixq`), and 366 with the profiler's clock reads off
  (`mixn`). The render costs +5 % at most against 0.2.4's 348. Found and fixed in 0.2.8 (step 5 below).

## Where LOFI B's time goes (0.2.7, LOW LAT, live)

Core 1 averages 1150-1290 (it overruns), core 2 800-870; about 86 xruns a second.

| Track (engine) | Voices | Cost | Per voice | Single-voice bench |
|---|---|---|---|---|
| T6 STRINGS | 3 | ~300 | ~100 | 85 |
| T9 CHOIR | 3 | ~285 | ~95 | 65-93 |
| T3 KEYS (22 kHz GRIT) | 4 | ~150 | ~38 | 40 |
| T2 BASS | 1 | ~100 | ~100 | 53 |
| T7 FLUTE | 1 | ~100 | ~100 | 47 |
| T11 TEXTURE (rain) | 1 | 70-117 | | 38 |
| T4 SUB | 1 | ~60 | | 22-36 |
| T1 KIT, T8 KIT, T10 MALLETS, T12 TEXTURE (vinyl), T5 FM2 | | ~200 | | |

The rest: faders ~100, sends (delay + reverb) ~135, master chain with a SAMPLER slot ~120, inserts ~110,
seq/begin/split/overhead ~60. Voices are ~65 % of the total. Single-voice tracks show the cache cost most: each
one's code is reloaded for only one voice.

## Next steps (in order)

1. **Render voice-major.** Done in 0.2.8 (docs/DESIGN.md § Render, "The voices, engine by engine"): each engine's
   voices run through the whole span between events, in runs by engine, ticking at the same 64-frame points; the
   LFO outputs are kept per tick for the runs. Host renders match 0.2.7's to -138 dB before the master (float noise).
   Measure next (below): target `cache mixed8` ≈ its sum.
2. **Hot code in RAM** if (1) leaves a gap. About 10 KB of RAM is free above the 8 KB spare (0.2.8: 18,668 B free).
   The candidates are the shared voice chain (SVF, envelopes, the up-samplers: several are already `GRV_FAR` /
   `*_ram`) and the inner loops of STRINGS and CHOIR. fm1-base doesn't state the instruction cache size; both
   cores share one.
3. **Recalibrate the governor** (`tools/calibrate.py` from a device bench; never hand-edit
   `voice/cost_tables.h`) once (1) lands. The governor's per-core ratio (`core/govern.h`) covers the rest
   meanwhile.
4. **Cheaper STRINGS and CHOIR** (about 100 a voice each): the biggest honest costs left.
5. **Fix the "mix 8va" bench accounting.** Done in 0.2.8: not the timing but the state. A silent track's fader is
   skipped (`mix_sum`), so its send levels stayed where the last music left them (the `song` row, or what played
   before the bench); "mix 8va"'s first voiced block ramped them to 0 and woke the DELAY and REVERB for the whole
   item. `mixq` came after, with the faders already at 0. The mix items now start the faders from rest
   (`bench.c` BK_MIX setup; `test_bench.c` checks the sends stay asleep). The host shows it too (2.6 -> 2.2, = mixq).
   The row is safe for `tools/calibrate.py` again from a 0.2.8 bench.
6. Queued from before, after the CPU work: double-width PHASER/SAMPLER (an expensive insert takes both slots), FX
   buses where several tracks share an effect, then the sound additions (PIANO, STRINGS pluck modes + STRUM,
   VA GLIDE, MALLETS bells, CHOIR TALK).

## 0.2.8 on the device (2026-12-01)

Bench (`build/device_bench_0.2.8.txt`, LOFI loaded) against 0.2.7:

| Bench row | 0.2.7 | 0.2.8 |
|---|---|---|
| `cache mixed8` (8 engines) vs its sum | 654 (x1.70) | **467 (x1.18)** |
| `cache mixed8 fx` vs its sum | 841 (x1.61) | **658 (x1.23)** |
| `cache VA8 m1` / `KEYS8` | x0.98 / x0.97 | x0.97 / x0.95 |
| `song` (LOFI on one core) | 1844 | **1629** (-12 %) |
| `mix 8va` | 501 | **373** (= its `mixq` 371) |

Song rows per track: STRINGS 305 -> 269, CHOIR 255 -> 219, KEYS 136 -> 110, BASS 79 -> 56, FLUTE 81 -> 57,
TEXTURE (rain) 81 -> 50. LOFI B live (`build/telemetry_0.2.8_prof.txt`, 22 s playing): voices on both cores ~1010
(0.2.7 ~1350, -25 %), live per-track times match the song rows. **It still overruns**: core 1 averages 1020-1110
(0.2.7 1150-1290), about 85 xruns a second (half the blocks), core 2 620-690.

Core 1's block now: begin/seq/split/disp ~45, its voices ~445, tracks ~35, **wait ~155** (core 2 finishing), then
the serial tail: faders ~100, sends ~135, master ~120. So the critical path is core 2's job (~640) + the tail
(~355) + ~45. What's left, biggest first:

- **The serial tail, ~355** (faders + sends + master with a SAMPLER slot). POWER mode moving it wholesale gave
  nothing in 0.2.5, but the faders at ~100 for 12 tracks look heavy on their own: profile them.
- **The split's balance**: core 2's voices ~570 vs core 1's ~445, and core 1 waits ~155. The split works from the
  governor's estimates, which are 0.2.7's (x1.50 now): recalibrate (step 3) before judging it.
- **The remaining x1.2 cache cost** of mixed engines: step 2 (hot code in RAM).

## How to measure on the device

The commands are in `docs/FLASHING.md` and `docs/REMOTE.md`. With `PY=~/fm1-venv/bin/python`:

- `tools/device_telemetry.sh 75 --prof`: per-stage time on both cores, and per track the voice time and count,
  every second while playing. **Start it only after r10 says "go"**: two captures this session missed the playing.
- `tools/device_bench.sh --out build/device_bench_<ver>.txt`: stopped, silent, ~3 min. Its `song` rows use the
  project in RAM, so load the song to test first. The `cache`, `cont`, `mixq/mixp/mixn/mixcp` rows are new in
  0.2.6/0.2.7.
- Back up before every flash: `tools/export_project.sh --current --backup-only --out DIR` and `--slot N`.
- Flash: `~/fm1-venv/bin/python fm1-base/tools/fm1_install.py dist/r10.groove-<ver>.fwsc --yes`. The auto-mode
  classifier wants r10's explicit OK for each flash.
- Device slots now: 1 = r10's beat, 2 = r10's earlier project, 3 = LOFI, 4 = TRAP. Load tests are in
  `~/Music/r10.groove exports/load-tests/`. Backups for every version are in `~/Music/r10.groove exports/before-*`.
- Raw captures (gitignored, `build/`): `telemetry_0.2.4_songs.txt`, `telemetry_0.2.4_lofi.txt`,
  `telemetry_0.2.5_songs.txt`, `telemetry_0.2.6_prof.txt`, `telemetry_0.2.7_prof.txt`, and
  `telemetry_0.2.8_prof.txt`, `device_bench_0.2.4/0.2.6/0.2.7/0.2.8.txt`.

## Versions this round

| Version | Commit | What it is |
|---|---|---|
| 0.2.4 | `3c96e89`..`efdf065` | Inserts sleep, run on their group's core; honest insert estimates; RATE ceiling |
| 0.2.5 | `2e11527` | CPU MODE POWER, no gain |
| 0.2.6 | `2db3fec` | Stage profiler (telemetry v3), contention bench, LOW LAT default |
| 0.2.7 | `d0ddefa` | Per-track voice time (telemetry v4), cache/song/mix bench rows. |
| 0.2.8 | `869f785` | Voices render engine by engine (voice-major); "mix 8va" bench row fixed. **On the device now** |
