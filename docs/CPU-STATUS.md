# CPU status: why busy songs overload (2026-12-01; the 0.4.4 pass 2026-12-06)

Where the CPU investigation stands after 0.2.4 → 0.2.13. Read this before changing anything in the render, the voice
pool or the governor. The numbers are per mille of one core (1000 = a whole 5.8 ms block of 256 frames).

## 1.0 release checks

There are three on-device bench builds. The production image omits them. Each one
places the bench after the render code, uses the same wire format, and runs all of
its own rows when no `--only` list is given.

| Build | Rows | Use |
| --- | --- | --- |
| `./build.sh --dev` | Pool, engines, inserts, buses, master, punch-ins, mix and stages, noteon and span | Full input to `tools/calibrate.py` |
| `./build.sh --dev-live` | `song,live,livex` | Play the loaded project, including the governed and unrestricted runs |
| `./build.sh --dev-lab` | `micro,cont,cache` and the cache prerequisites | Measure chip primitives, contention and cache effects |

A request spanning builds is rejected before changing the selected pattern.
The host simulator includes the union. `tools/check_bench_groups.sh` runs the
three selections separately on the host and checks for silent output, valid rows,
completion and project restoration. Its stand-in clock cannot calibrate a device.

The static target budget now checks each insert independently. The old stereo total
counted several mutually exclusive kernels inside the dispatcher's backward branches.
The dispatchers retain their own rows. A missing insert symbol or missing budget row
fails the check.

The 1.0 calibration used all 1,104 rows from one FM-1 with both cores enabled.
Regenerate with `tools/calibrate.py build/device_bench.txt` after a complete
`--dev` run. Keep the log local. At 44 kHz, the 10% margin gives ACID 53 per
voice, CHICK 88, SWISH 90 and CODEC 45 mono or 74 stereo. All 17 sounding engines
have measured note-on rows. Each reduced-rate drum uses its own timings after
the shared CLEAN cost is removed. The eight-track VA mix measured 379 against
the revised estimate of 407. SAT in TUBE mode or with tone engaged uses the
higher estimate. Plain SAT and smooth CLIP interpolate between measured endpoints
above the default drive, including CLIP’s lowered ceiling. Insert selection
still uses the typical factory setting. These are estimates on one chip.

Check DENSE BEAT across the pattern boundary with `--dev-live` in both CPU modes.
Compare admission cuts, released voices, debt and underruns separately. Also test
held THROW and WASH during ordinary playback. The isolated punch-in rows time the
buses they wake but omit the mixer’s final comparison with the dry signal.

Use `tools/check_size_pass.sh` and `tools/check_size_pass_host.sh` on the same tree.
For listening, run `tools/listen_acid.sh`, `tools/listen_chords.sh` and
`tools/listen_hats.sh` with `GROOVE_RATE=44`, `22` or `11` and separate output
directories. Each rate is the project ceiling. The output stays at the DAC rate.

The following sections record earlier measurements and the versions they apply to.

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
  default again since 0.2.6. POWER is still selectable (GLO, DEVICE bank, K1).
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

## 0.2.9: round A of the CPU program (on the device 2026-12-01)

**Measured** (`build/device_bench_0.2.9_live.txt`, LOFI pattern A, LOW LAT, 10 s through both cores): block average
790 governed / 824 as written (p50 787, p90 844, p99 981, max 1324-1362), 14-15 late of 1723 blocks (0.2.8 live on
pattern B: ~1050, nearly every block late). Wait 155 -> 9, faders 100 -> 59, split 17 -> 12; legs 437 | 408. What is
left are the chord-change blocks: dispatch max 359, core 2 voices max 866 against 396: the note-ons themselves.
Pattern B (CHOIR, FLUTE, SUB added) is not measured yet: the live rows play the pattern that is current after LOAD.

The aim of the program: 12 tracks play with no underruns. Round A is the measuring stick and the cores' balance; the
voices themselves are rounds B-D. Nothing heard changes (the load-test songs render bit for bit as 0.2.8's).

- **A bench row that plays the song the way it plays**: `live` / `livex` (docs/REMOTE.md § The bench). The project in
  RAM through the real `core_render` path every audio block, both cores, the governor fed, the device's CPU MODE,
  silent, 10 s each: a block's whole first-core time (mean, p50 / p90 / p99, worst, blocks over 1000, the platform's
  underruns), every stage on both cores, the governor's ratios, sheds and steals; `live` governed, `livex` as written.
  `tools/device_bench.sh --only live,livex` takes about 25 s (`--only KINDS` runs any kinds of rows; `--load N` loads
  a saved slot first).
- **The split balances what runs side by side** (docs/DESIGN.md § Render): the first core's group against the second
  core's job, from the hand-over on. 0.2.8 counted the first core's serial tail (faders, sends, master: ~355) as its
  head start, so the job came out ~640 against the first core's ~480 of voices and tracks, and the first core waited
  155 a block: the block's path was `45 + 640 + 355`. Balanced, the legs are about 560 each: about 80-100 off every
  block. The trim from the cores' timing now compares the legs' measured difference with the one the split dealt
  for (an eighth of the way a block), in place of "-wait/2, +2".
- **The governor judges the path**: the longer leg plus the serial part against 850, each of the three parts at its
  own measured ratio (`GOV_C1`, `GOV_C2`, `GOV_SER`). 0.2.8 held each core's own total to 850, so the job at 640 read
  fine with 355 of tail behind it. Expect more sheds of released voices on LOFI B than 0.2.8 until rounds B-D bring
  the path under the line: that is the governor seeing the overrun it could not see.
- **Tables from 0.2.8's bench** (`tools/calibrate.py build/device_bench_0.2.8.txt`): the single-engine figures moved
  1-3 % (they were right), the empty machine 28 -> 36, and a sounding track's fader is new (6). So the x1.50 the
  first core's ratio read was never stale tables: it was the serial work the estimate left out (the faders, the
  conversion, the platform) and the mixed-engine cache cost (x1.18-1.23, left to the measured ratios).
- **Cheaper serial work on the first core**, the same bits: the faders at rest take no ramp and no faded copy and feed
  their sends in the same pass (instructions a frame on the chip: a mono track 21 -> 13, a stereo one 27 -> 19, a
  track with a send 50 -> 31, with both 50 -> 39: expect LOFI B's ~100 to read about 65); a track with no lock or LFO
  in play reads its insert and fader values straight from the project (the block's begin: 16 live against the
  bench's 6.5 was the 24 slots' values through the lock-and-LFO getter); the split keeps its units between blocks
  (8 with nothing playing, 17 playing). Host, LOFI B: faders -37 %, split -32 %, begin -9 %.
- **RAM**: 17,868 B free (0.2.8: 18,668): RAM code +496 B (the faders' loops), .bss +208 B, the pool +96 B. Round
  D's ~6 KB of hot voice code still fits above the 8 KB spare (9,676 B).
- **POWER may pay now.** On the estimate (probe, LOFI B): LOW LAT's path is legs 56 | 52 % then 25 % serial, POWER's
  legs 67 | 63 % then 6 %: about 8 % of a block shorter, because the tail runs beside the first core's leg. 0.2.5
  saw no gain with the old balance; measure both modes with the live rows before judging it again.

Measure next (stopped, LOFI in slot 3; about 25 s each):

    tools/device_bench.sh --load 3 --only live,livex --out build/device_bench_0.2.9_live_lowlat.txt
    (GLO, DEVICE bank, K1: POWER)
    tools/device_bench.sh --only live,livex --out build/device_bench_0.2.9_live_power.txt
    tools/device_bench.sh --only live,livex,song,cache,mix,mixcp --out build/device_bench_0.2.9_part.txt

Read: `live ... pm`'s p50 and p90 against 1000 and `late N of 1723`; `wait` near 0 and `voices` + `tracks` near
`c2 total` (the legs balanced); `faders`, `begin`, `split` against 0.2.8's 100 / 16 / 17; `gov A B C`. Then the full
bench once for the next calibration (`tools/device_bench.sh --out build/device_bench_0.2.9.txt`).

## 0.2.10: the late blocks' anatomy (measurement only)

0.2.9 on the device, LOFI pattern A: avg 790 (live) / 824 (livex), p99 981, max 1324-1362, 14-15 late of 1723; wait
155 -> 9, faders 59. The late blocks are chord changes (disp max 359, c2 voices max 866 against 396 on average), but
the stage maxima come from different blocks. 0.2.10 changes nothing in the render and adds what tells them apart
(docs/REMOTE.md § The bench): `--pattern P` (the song and live rows play that pattern: LOFI's heavy one is its
second, `--pattern 2`); in the live rows the worst block whole (its stages, events, spans, voices, steals) and the
late blocks' means, with how many had a note-on; `noteon` rows (a note-on cold, warm, as a chord, by part, for 12
engines) and a `span` row (one block as 1, 2 and 4 spans).

    tools/device_bench.sh --load 3 --pattern 2 --only live,livex,noteon --out build/device_bench_0.2.10_lofi_b.txt
    tools/device_bench.sh --load 3 --pattern 1 --only live,livex --out build/device_bench_0.2.10_lofi_a.txt
    tools/device_bench.sh --load 4 --pattern 2 --only live,livex --out build/device_bench_0.2.10_trap_b.txt

What to read first: `lmean ... noteon N none M` (are the late blocks the note-on blocks), `worst` / `lmean` `disp`
against `voices` and `c2voices` (the note-ons' own work on the first core against the voices' render), `spans`
(over 1 means the block was cut by events on different frames) with `span mixed8`'s s2 and s4, and `noteon X pm`
against `x4` and the parts (`lane`, `eng`, `ctl`). From the code, before any reading: each note-on sets its lane's
`stamp` to 0, so `lane_values` reads the lane's 19-23 values and maps the filter's and both envelopes' curves again
for every note of a chord (the lane cache only helps the ticks); and a note-on that lands on a tick's first frame
runs the whole group's tick inside `vpool_note_on` (`ensure_tick`), which the profile books as `disp`.

## 0.2.10 on the device: LOFI B and the chord block (2026-12-01)

`build/device_bench_0.2.10_lofi_b.txt` (`--load 3 --pattern 2 --only live,livex,noteon`):

- **LOFI B as written (livex): average 1018, 965 late of 1723**; governed 970, 430 late. 378 of the 430 late blocks
  have no note-on: the steady state itself is over. A late block's mean: begin/seq/split 38, legs ~640 each (voices
  ~570 + tracks ~55), then serial faders 82 + sends 135 + master 119. The song's whole work is about 1670 over two
  cores, so even a perfect split with nothing serial leaves ~835.
- **The worst block (1694-1726)** is a chord change: 9 + 7 note-ons, 8 + 3 note-offs, 7 steals, voices 16 -> 23, two
  spans a group. Core 1: dispatch 316 (its 9 note-ons) + voices 910 (563 steady); core 2's job 943. The split dealt
  without the note-ons' own cost, so core 1's leg was 1322 against 943.
- **A note-on costs 25-65 cold, 8-23 warm** (`noteon` rows): KEYS 65 / 23, BASS 60 / 20, STRINGS 56 / 20, MALLETS
  47 / 10, SUB 45 / 13, KIT 38 / 8, CHOIR 38 / 12, FLUTE 36 / 9, WAVETABLE 34 / 8, VA 33 / 10, TEXTURE 33 / 8, FM2
  25 / 11. The engine's own note_on is the biggest part (KEYS 37, BASS 37, STRINGS 35 cold), the lane's values 5-8,
  the scans 3-4, the cost lookups 3-4. Mostly cold flash code: a chord of four is cold + 3 x warm.
- **A split span costs**: the mixed 8-voice block 478 as one span, 581 as two, 742 as four.
- TRAP A on 0.2.9: 623-647 average, 1-2 late of 1723, max 1035.

## 0.2.12: round C, the serial mix off the path (not yet on the device)

LOFI B as written was `38 + 640 (each leg) + 336 (faders 82, sends 135, master 119)` = 1018: the song is about 1670
of work, and what one core does alone counts on both cores' paths. Round C makes most of the 336 parallel (LOW LAT;
docs/DESIGN.md § Render "The serial part made parallel", § Mixer "The sends run a block behind"):

- **The DELAY and REVERB run a block behind, in the second core's job**, on the send buses of the block before,
  and take the lag back out: the DELAY's echoes are on the frames they were (to the bit), the REVERB's pre-delay is
  a block shorter (PRE 10 ms: a frame late; PRE under 5.8 ms: up to 5.8 ms late). The same on one core and in the
  export. POWER keeps its own path.
- **Each group's faders run in its leg**; after the join the first core adds the second group's partial sum, the
  returns, and runs the master. +2,048 B of RAM (a third set of send buses; the other two are POWER's stash, idle in
  LOW LAT).
- **Why the sends read 135 against the bench's 77** (and the master with a SAMPLER slot 119-123 against 100): the
  bench's rows are the FX alone, run block after block with their code and lines in the caches. Live, the stage also
  made eight peak passes for the buses' meters and sleep (about 12 on the chip by their instruction count) and two
  sums of the returns (about 5), which leaves about 40 for code and data fetched cold after the voices (the two FX
  are 9.4 KB of flash code; the cache rows read a mixed block x1.18-1.7). Fixed: the meters take one pass a bus and
  look at the return only while the input is silent (about -7); the master's meter one pass; its slots' values
  straight from the project. Measured from now on: `cache sends` and `cache master SAMPLER` (each right after eight
  engines' voices against the same with none before). The DELAY's lag costs it one more tap read (a few per mille).
- **The estimates follow**: the job's leg has the send FX and its faders, the first core's its faders, the serial
  part is the master (and the merge, a few per mille the serial ratio carries).
- **Render-ahead trial** (`audio_ahead = true` in `app/fm1.toml`, one line): a block may run up to two halves long
  without a dropout; one block (5.8 ms) more output latency, 2 KiB of RAM. The live rows' `late` then counts blocks
  over one block (absorbed), `xr` the real dropouts.
- RAM: 13,244 B free (0.2.10: 17,540): 2,048 the render-ahead, 2,248 the mix.

Expected on LOFI B (livex): the legs about 750 each (640 + half the faders' 82 and the sends' ~135), the serial part
about 135-140 (master 119 and the merge), so a block about 925 against 1018. Renders: with no send and with only the
DELAY sent to, the same bits as 0.2.10; where the REVERB sounds, its return is a frame later (PRE 10 ms).

    tools/device_bench.sh --load 3 --pattern 2 --only live,livex,cache --out build/device_bench_0.2.12_lofi_b.txt
    tools/device_bench.sh --load 3 --pattern 1 --only live,livex --out build/device_bench_0.2.12_lofi_a.txt
    tools/device_bench.sh --load 4 --pattern 2 --only live,livex --out build/device_bench_0.2.12_trap_b.txt

Read: `c2 tail` (the send FX, was `sends` 135), `faders` and `sends` on the first core (what is left after the
join), `wait` near 0, `late` against `xr`, and `cache sends` / `cache master SAMPLER`.

## 0.2.12 on the device (2026-12-01): no dropouts on the four test patterns

`build/device_bench_0.2.12_*.txt` (`--load N --pattern P --only live,livex`, LOW LAT, render-ahead on, 10 s each).
`late` = blocks over 1000 (absorbed by render-ahead), `xr` = real dropouts:

| Pattern | as written (livex) avg / p99 / max | late | xr | governed (live) avg | late | xr |
|---|---|---|---|---|---|---|
| LOFI B | 953 / 1148 / 1501 | 292 | 0 | 911 | 59 | 0 |
| LOFI A | 766 / 949 / 1215 | 12 | 0 | 735 | 12 | 0 |
| TRAP B | 725 / 954 / 1092 | 8 | 0 | 678 | 11 | 0 |
| TRAP A | 602 / 780 / 917 | 0 | 0 | 595 | 0 | 0 |

LOFI B as written, a block's mean: core 1 begin/seq/split ~45, voices 622, tracks 59, faders 50 (in its leg), wait
18, then serial sends 21 (the returns' sum) + master 123; the job: voices 489, tracks 100, send FX 136 = 725. The
legs are even; what is left is the work itself (~1645 over two cores) and the master's 123 (its SAMPLER slot ~100).
LOFI B has little margin: at 953 the lateness of a chord block takes long to work off, and the main loop gets what
is left. Next: the governor keeps the path's average under a line by stealing at note-on (round D), then cheaper
note-ons, hot code in RAM (5 KB left above the spare), cheaper STRINGS / CHOIR.

## 0.2.13: round D, the governor guarantees the block

**On the device (2026-12-02, r10's report):** LOFI plays with no artefacts: 27 s of it, xruns 0, the valve's highest
debt 401 (under FAST's 600), no mutes, 202 voices stolen at admission, 52 shed.

**The CPU MAX reset (0.2.12 on the device).** `--only live,livex` with CPU MAX in RAM printed the bench's head line,
then the FM-1 reset ("groove cores 1 at start 1 gave_up 0 bad 0", no crash record). The cause is in how the audio
interrupt and the main loop share core 1 (fm1-base `device/main_fm1.c`, `fm1_alnk0_irq`, the render-ahead path):

    fm1_audio_ack_half();
    ok = audio_commit(half);        /* the block rendered last time: good unless a new half came due in the copy */
    render_block(aside);
    if (!ok && (fm1_audio_pending() & FM1_AUDIO_HALF)) fm1_audio_ack_half();
    if (!ok) { fm1b_dbg.late++; audio_xruns++; }

Render-ahead keeps a half that came due during the render pending on purpose, so the late block is caught up: the
interrupt is entered again as soon as it returns. What should bound that is the drop when the commit fails (`!ok`),
but `half` is read at the interrupt's entry, after the lateness: `audio_commit` then finds the half it was given
still free and succeeds, however many halves the last render ran over (it fails only when a half ends inside its
copy). So while the renders stay over a block on average, a half is pending at every return, nothing is dropped,
nothing is counted (LOFI B as written: 292 late blocks, xr 0), and the main loop gets no time at all. It alone
feeds the watchdog (`fm1_wdt_feed`): about 8 s later the chip resets, with no fault to record.
What made it possible is the render-ahead trial that came with 0.2.12 (not round C's mix work, and not the bench's
live rows, which only play the project): without it the interrupt acknowledges the missed half after the render
(the `#else` and aside-only paths), so the main loop keeps what is left of each half: dropouts, but alive, which is
why CPU MAX benched on 0.2.8-0.2.10. In play 0.2.12 does the same with any project that stays over a block (the
governor shed released voices only, and its ratios come from the main loop that no longer ran); `livex` makes it
certain (nothing shed). For fm1-base (upstream, not edited here): the commit's test cannot see a render more than
one block late.

**What 0.2.13 does about it** (docs/DESIGN.md § CPU budget "0.2.13"):

| Part | Rule | Numbers |
|---|---|---|
| Admission (before a block, estimated) | new notes always sound; over a line, the oldest voices are stolen first (released, then the oldest held), on the leg that is over, with the note-on steal's 5 ms fade | steady path <= 880, one block with its note-ons' own cost <= 1500 (render-ahead; 850 / 950 without) |
| Note-on cost | counted in the split, the admission and the governor's sums, by engine, cold (first of its engine in the block) and warm | `CT_NOTEON_*` from `build/device_bench_0.2.10_lofi_b.txt`: cold 28-72, warm 9-26 |
| Debt valve (after a block, measured) | debt = max(0, debt + render time - 960); run = blocks in a row with a debt | FAST: debt >= 600 or run >= 16: steals what the steady margin does not repay of debt / 8 a block (4 voices at most); DEEP: debt >= 1000: steals down to a 500 steady block; MUTE: debt >= 2000 or run >= 64: silence for 43 blocks, doubling to 344 while it keeps coming |
| Bench | `live` / `livex` rows play with the valve; a `livex` it mutes aborts with a line; other items: the bench rests 8 blocks after 64 late ones | `live LOWLAT valve debt D admit A fast F deep E mute M`, `livex LOWLAT abort blk N debt D` |

The mute is the answer when the load is fixed FX with nothing to steal: everything rests (no voices, inserts,
sends or master), the sequencer and MIDI out keep time, the meter flashes.

Cheaper note-ons (host, a chord's notes, warm, ns a note, before -> after): KEYS 1289 -> 316 (its model's peak sum
was worked out at every note-on: 96 phases x 8 harmonics), KIT 346 -> 206, VA 293 -> 169, FM2 374 -> 257, BASS 564 ->
449, STRINGS 507 -> 377, BRASS 422 -> 311 (the lane's values mapped again only where a lock moved one; the note's cost
and its engine note worked out once). BASS and STRINGS keep the string's own set-up (the line cleared, the powers).

Host load tests at the governor's ratio 1 (`r10.groove_mkload --check`), shed + stolen at admission / blocks over:

| Load test | 0.2.12 | 0.2.13 | Largest sample step |
|---|---|---|---|
| CPU MAX | 240 + 0 / 871 (path 137 % avg) | 8 + 293 / 15 (path 82 % avg) | 0.082 -> 0.077 |
| DENSE BEAT | 100 + 0 / 9 | 19 + 30 / 0 | 0.198 -> 0.198 |
| LOFI | 9 + 0 / 1 | 5 + 16 / 0 | 0.103 -> 0.103 |
| SOUL | 117 + 0 / 31 | 32 + 87 / 7 | 0.150 -> 0.151 |
| SEQ TORTURE | 2 + 0 / 0 | 3 + 0 / 0 | 0.396 -> 0.434 (the pool's own steals) |
| TRAP, 64 PATTERNS | 0 | 0 | the same |

To check on the device: CPU MAX plays and benches without a reset (`live` ends with its valve row, `livex` with
its abort line); LOFI B's `valve` row (how often FAST acts on a song at the line: the lines may want moving); a
`noteon` bench of 0.2.13 for the tables.

## 0.2.13 on the device (2026-12-02): the governor holds the line

`build/device_bench_0.2.13_*.txt` (LOW LAT, render-ahead on, 10 s each), governed / as written:

| Pattern | governed avg | admit + shed | as written avg | xr |
|---|---|---|---|---|
| LOFI B | 771 | 140 + 97 | 987 (the valve ends the livex row: `abort blk 60 debt 1666`) | 0 |
| LOFI A | 742 | 36 + 122 | 779 | 0 |
| TRAP B | 664 | 18 + 130 | 733 | 0 |
| TRAP A | 606 | 2 + 11 | 612 | 0 |

r10 played LOFI: no artefacts (27 s: xruns 0, valve debt max 401, no mute, admit 202, sheds 52). CPU MAX no longer
resets the FM-1, but it is not graceful: debt 2603, 5 mutes, deep 106, max block 3571, p50 23 (muted half the time):
the estimate is far off on a project that extreme. Open: LOFI B lands at 771 against a line of 880 (over-thinned;
the note-on tables predate 0.2.13's cheaper note-ons: re-read them from a 0.2.13 `noteon` bench).

## 0.2.15: the bowed STRINGS voice (not yet on the device)

STRINGS bowed was the dearest voice in LOFI (three voices about 270 of its 1290 of voice work; bench row 80.3 per
mille a voice of four, 72.2 of it the engine's own loop: 590 cycles a frame, where a two-saw VA voice takes 143).
The loop held some fifty live values on a sixteen-register chip: 487 instructions a frame in the target's listing,
108 of them loads and stores. 0.2.15 runs the same arithmetic as short passes from RAM (docs/DESIGN.md § Engines
"STRINGS in 0.2.15"): **199 instructions a frame for a section, 142 solo, 28 loads and stores**, 1,004 B of RAM
code, null against 0.2.14 at -75 dB or better. Expected: the bench row at about 45-52 per mille (a guess from the
listing: about 40 % less; the instruction mix changes, so measure it). `CT_STR_PM` still says 89 until a bench of
0.2.15 is calibrated in: the governor over-charges bowed voices until then (safe, but it steals earlier than it
must). Not applied (they change the sound; renders in `~/Music/r10.groove exports/listen-strings-0.2.15/`): two
players a section -13 %, a two-resonance body -6 %, both -20 %, RATE 22K CLEAN -37 % a voice. The plucked string
(81 per mille, PIZZ and the five new instruments) was left as it is: moving its bridge and body into passes
changed its listing by nothing worth the 0.5 KB of RAM it took.

## 0.4.4: the CPU pass (2026-12-06, not yet on the device)

The aim: more out of the chip with the sound unchanged and no added latency. Every change below renders the same
samples to the bit on the host as 0.4.3 with 0.4.4's tables (`git worktree` of 10f1097 + the new tables): the eight
load tests (STRESS 12 included: 3 patterns, stems off), the host bench's 358 renders (every voice, kit model,
punch-in, insert, rate and two-core row, `BENCH_HASH=1 tools/bench.sh`'s hash mode), `tools/listen_fx.sh`'s 65 clips,
`tools/listen_chords.sh`'s 34 and `tools/knob_reach.sh`'s table (80 WAVs of the load tests). The new tables alone change only what the governor steals on
an overloaded project (the host bench's FX-drum rows and its busiest two-core rows; no load test's render moved).

**The governor's tables** (`tools/calibrate.py build/device_bench_0.4.3.txt`; its engine rows agree with 0.3.6's
to x0.97-1.04, the median x1.00: not code placement). Fixed in calibrate.py first: the punch-ins' rows have timed
the guard with each since 0.3.8, so `CT_FXP_GUARD_PM` is 0 (it was added on top: twice); a lowered set's cost is
fitted to the lone-voice rows (`VPOOL_SET_PM` 16 -> 23 / 24: what one 22 / 11 kHz voice costs over the tables'
voice, the engines' median; the old fit took v1 - v4's difference against 44 kHz); MALLETS by model
(`CT_MALLETS_PM`); a note-on with no row takes its nearest engine's (BRASS as STRINGS, ORGAN as KEYS, ENSEMBLE as
VA) where it took the dearest. Old -> new, per mille a voice: STRINGS bowed 89 -> 68, PIANO 57 -> 39, HORN 110 ->
70, CHOIR of four 101 -> 94, FX drums 46-52 117-192 -> 38-69, MALLETS 25 -> 25-26 (CHIMES, BELL 32), DELAY 33 / 36
-> 46 / 49, REVERB 52 -> 53, the empty machine 36 -> 45; punch-ins FREEZE 35 -> 53, REVERSE 34 -> 54, CRUSH 49 -> 64,
RADIO 55 -> 71, STUTTER 47 -> 67; note-ons KEYS cold 72 -> 34 and warm 26 -> 8 (a four-note chord 150 -> 58 against
70 measured), PIANO 72 / 26 -> 53 / 11, HORN 72 / 26 -> 24 / 7.

**The render** (host bench % of a core, 0.4.3 -> 0.4.4; the device's figures are the next bench's):

| Change | Host before -> after |
|---|---|
| SAMPLER insert: filters, history and ramps in locals, a loop each for mono / stereo x DRIVE off / on (the master's slot too) | mono 3.33 -> 2.78, stereo 5.28 -> 5.06 |
| One stacking punch-in held alone: its own loop (SWEEP LP / HP, KILL MID / HI, RADIO, RING, CRUSH, CHOP, PUMP; ~0.7 KB each) | LP 8.82 -> 8.08, HP 9.06 -> 8.10, RADIO 5.80 -> 4.65, PUMP 4.88 -> 4.00, RING 6.80 -> 5.89, KILL MID 8.96 -> 8.40, KILL HI 7.41 -> 6.89, CHOP 4.31 -> 3.92, CRUSH 4.69 -> 4.57 |
| CHOIR in passes (singers into a buffer in order, then tilt / breath, then a pass a formant); formants worked out again only when the eased vowel, gender or pitch moved | 6.78 -> 13.30 (four singers; the host ran the four formants in its vector unit). Target listing: 339 -> 253 instructions a frame, 80 -> 43 loads and stores |
| BRASS in passes (players, then the breath filter, bell and mute: an open and a muted loop); its two powers skipped once the blat and scoop are 0 | 5.16 -> 6.25 (host vector unit again). Target listing: 291 -> 194 instructions a frame for three players, 199 -> 134 for one |
| WAVETABLE: one frame read when POS sits on one (the default's 0, the top) | default 3.55 -> 3.40, the dearest 13.39 -> 11.30 |
| FM2's control hook skipped while its index envelope sustains and the values hold | default 3.44 -> 2.89, + filter 5.86 -> 5.30 |
| HORN in the pure-control list (its 18th entry, a size check) | 6.65 -> 6.26 |
| BASS: the delay's four Lagrange weights again only when the delay moved; the comb's place and the pluck's length in locals | 6.43 -> 5.03, + filter 8.93 -> 7.56 |
| ENSEMBLE post: BODY's divide once a block when BODY holds | (no change on the host: its divide is cheap there) |
| Master LIMITER at unity: only the delay moves | (part of every block with a master) |
| TAPE: the head and its count in locals | (within noise) |

Busiest host rows: "busy pattern" 79.2 -> 78.0 %, "busy, worst settings" 99.6 -> 96.9 %. Not done: PHASER left
then right (the host read 22 -> 34 % on its dearest stereo setting: the two sides' stage chains run side by side,
split they wait on each other; the chip's FPU pipelines the same way, so it was reverted); BASS's pluck / ringing
split as two functions (the flash pass then changed `bass_render`'s set-up maths: check_size_pass refused it; the
weights and locals stayed); STRINGS plucked single-string forms, the drums' loops, the send FX's reduced-rate split,
cached `svf_coef_sr` (576 B of SRAM for about 5 per mille at full polyphony), TEXTURE's per-call constants (about 1
per mille), page 2's capture punch-ins folded (13.6 KB of flash). The near-identical item (ORGAN post / ENSEMBLE at
DEPTH 0 reported mono so their inserts run mono) was dropped untried: TAPE draws its hiss as two halves for two
sides and VINYL its crackle per side, so a stereo-equal input does not give a mono slot's output (far above -100
dBFS).

**The 22 kHz mystery** (a 1-voice 22 kHz track costs more than a 44 kHz one: VA two saws 36.7 against 31.7 per
mille on 0.4.3). From 0.4.3's rows: a 44 kHz track's fixed part is about 7.5, a 22 kHz one's 21 and an 11 kHz one's
21 too, though the halfband's arithmetic halves from 22 to 11 kHz (32 outputs of 16 taps a tick against 16 + 32 of
6): the extra 13-14 is a per-call cost of the set (render_set's two scans of 24 voices, the channels' clears, the
history copies, the call into RAM and code fetched for it), not the filter. 0.4.4's dev bench splits it: `stage VA m0
v1 r44|r22|r11 zero|eng|svf|add|ctl|tick` and, at 22 and 11, `set` (render_set before its voices: the scans, the
histories' starts, the clears), `loadd` (the voice's gains into the set's channels) and `up` (the interpolators with
their history copies and the sum into the track). No fix until those rows say which.

**STRESS 12** (`tools/make_loadtests.sh`, `stress-12.r10g`, 9,511 B, bank 5,515 B): every engine family over three
patterns' own sounds, six-note strummed chords, PITCH ENV, inserts on every track, both sends, SAMPLER and TAPE on
the master, step FX from both pages (stacked, and on a track in C), 22 and 11 kHz tracks. Host estimate per
pattern (`mkload --check`, ratio 1): path 83.0 / 81.9 / 82.6 % average, 126-127 % at worst; core 1 81.5 % avg,
core 2 52.7 %; 271-365 voices stolen at admission and 21-45 shed a pattern: the governor at its line throughout.

**RAM and flash**: release image 691,380 B (45,832 B left; 0.4.3 681,708), SRAM 14,780 B free (15,588), dev image
721,144 B; the dev and release builds have every flash function and constant at the same address but the bench's.

Measure next (the dev build `app/build/r10.groove-0.4.4-dev.fwsc`; STRESS 12 restored to an empty slot S):

    tools/device_bench.sh --out build/device_bench_0.4.4.txt
    tools/device_bench.sh --load S --pattern 1 --only live,livex --out build/device_bench_0.4.4_stress_a.txt
    tools/device_bench.sh --load S --pattern 2 --only live,livex --out build/device_bench_0.4.4_stress_b.txt
    tools/device_bench.sh --load S --pattern 3 --only live,livex --out build/device_bench_0.4.4_stress_c.txt
    tools/device_bench.sh --load 3 --pattern 2 --only live,livex,cache --out build/device_bench_0.4.4_lofi_b.txt

Read: `eng CHOIR m1 r44 v4` against 85.2 and `eng BRASS m0 r44 v4` against 68.1 (the passes: under, or revert
them), `eng BASS`, `eng FM2 m0`, `eng WAVETABLE`, `fx SAMPLER`, `pin RADIO / PUMP / SWEEPLP ...` against 0.4.3's;
the `stage VA m0 v1 r22` rows (the set's split); `noteon BRASS / ORGAN / ENSEMBLE`; then the live rows' `pm` and
`late` on STRESS 12, and `tools/calibrate.py build/device_bench_0.4.4.txt` for the next tables.

## How to measure on the device

The commands are in `docs/FLASHING.md` and `docs/REMOTE.md`. With `PY=~/fm1-venv/bin/python` (0.2.9: the scripts'
default when it exists):

- `tools/device_telemetry.sh 75 --prof`: per-stage time on both cores, and per track the voice time and count,
  every second while playing. **Start it only after r10 says "go"**: two captures this session missed the playing.
- `tools/device_bench.sh --out build/device_bench_<ver>.txt`: stopped, silent, ~6.5 min. Its `song` and `live` rows
  use the project in RAM, so load the song to test first (0.2.9: `--load N` does it). The `cache`, `cont`,
  `mixq/mixp/mixn/mixcp` rows are new in 0.2.6/0.2.7, `live` / `livex` and `--only KINDS` in 0.2.9.
- Back up before every flash: `tools/export_project.sh --current --backup-only --out DIR` and `--slot N`.
- Flash: `~/fm1-venv/bin/python fm1-base/tools/fm1_install.py dist/r10.groove-<ver>.fwsc --yes`. The auto-mode
  classifier wants r10's explicit OK for each flash.
- Device slots now: 1 = r10's beat, 2 = r10's earlier project, 3 = LOFI, 4 = CPU MAX (TRAP until 2026-12-01). Load tests are in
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
| 0.2.8 | `869f785` | Voices render engine by engine (voice-major); "mix 8va" bench row fixed |
| 0.2.9 | `4b4471f` | Round A: live bench rows, `--only` / `--load`; the split balances the parallel legs; the governor judges the path; tables from 0.2.8's bench; cheaper faders, begin and split. **On the device now** |
| 0.2.10 | `e9227b3` | Measurement only: `--pattern`, the worst block's and the late blocks' anatomy in the live rows, `noteon` and `span` rows |
| 0.2.12 | `c2f743f` | Round C: the DELAY and REVERB a block behind in the second core's job (compensated), the faders in the legs, the send stage's meters trimmed, `cache sends` / `cache master SAMPLER` rows; render-ahead trial (`audio_ahead`) |
| 0.2.13 | `fda5477` | Round D: the governor's admission at note-on (steal the oldest, new notes always sound), note-on costs in the split and the estimate, the measured debt valve (steal, then mute: the main loop always gets time), cheaper note-ons, the bench's valve row |
| 0.2.14 | `f0089e9` | Not CPU work: projects start empty (no starter beat); the picker's CLEAR clears what plays; MIDI out held a block with render-ahead (lined up with the sound as in 0.2.10), CLK OFS (ms, INT and EXT). 592 B for the MIDI queue |
| 0.2.15 | `5e0d6f1` | STRINGS: the bowed frames as RAM passes (487 -> 199 instructions a frame, the same sound); NYLON, STEEL, ELECTRIC, HARP, KOTO on the plucked string; STRUM |
| 0.2.16 | `5a2689e` | Not render work: the screen's new finish and motion. The main loop's side: what moves is pushed as the pixels that changed (the step strip 92,000 -> 5,000 pixels a second at 120 bpm, the envelopes' page 374,000 -> 2,500), and the motion halves, then stops, from 80 % / 92 % of the first core. The render gains one multiply a track a block (the meters' release) |
| 0.2.17 | `4d160f5` | Not render work: the SOUND pages' pictures. The render pays nothing (a voice's level is read off the last sample it put out); the main loop redraws a picture only when its values or its voices changed, 12 times a second at most (6, 3 by the motion's level), and sends the tiles that differ: KIT 29,000 pixels a second, BASS 27,000 with the starter beat |
| 0.2.18 | `dba1e04` | Fixes and sounds: a key's note always ends (SEQ, HOME or FX in between); the amp REL fades BRASS, FLUTE, CHOIR and bowed STRINGS (their voices now live as long as REL says: a long REL costs their CPU for that long, as on every other engine); VA GLIDE (one multiply-free compare a render call when off; a glide's step is two exp2 a call); MALLETS CHIMES and BELL (five modes, as the dearest model before) |
| 0.2.19 | `3781cf0` | Not render work: the KIT picture draws the selected sound's kind of instrument (20 kinds for the 46 models) from small shape lists, where it drew one drum; the same redraw and tile push as 0.2.17 |
| 0.2.20 | `ac7f8e1` | The PIANO engine (id 16): up to twelve damped phasors a voice, turned in passes of two (17 instructions a frame a pass on the target; a pass of four spilled to 57). Not timed on the device: about 34 per mille a voice at 44.1 kHz by the listing against MALLETS' and KEYS' measured rows; the governor counts 57 (x 1.5 and the margin) until a bench has `eng PIANO` and `noteon PIANO` rows. Cap 6 voices, six 200 B slots |
| 0.2.21 | (this commit) | Not render work, but for one byte compare a step (the program change out) and a count a pattern end: the pattern chain runs in the main loop on the live queue; PIANO tracks start with a 517 ms amp REL, so their voices live longer than under 152 ms (count on up to six) |
| 0.4.4 | (this commit) | The CPU pass: tables from 0.4.3's bench (calibrate.py fixed: the guard, the lowered set, MALLETS by model, the note-ons' nearest engine); SAMPLER, nine punch-ins, CHOIR, BRASS, WAVETABLE, FM2, HORN, BASS, ENSEMBLE, LIMITER, TAPE cheaper to the bit; STRESS 12; the 22 kHz split and every engine's note-on in the dev bench |
