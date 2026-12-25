# r10.groove: design

r10.groove is an open-source (GPL-3.0) hip-hop groovebox firmware for the M-VAVE FM-1 pocket synth. This file is the
product's design reference: every later slice builds from it. A decision changes here first, then in the code.

Status: slices 1-6 (the sequencer, the voices and every engine, the FX and the mixer, storage) and slice 7's
engine room: the render split across the two cores with the one-core fallback (§ Render), the CPU budget for two
cores (§ CPU budget), the robustness checks and the 0.1.0 release build (docs/FLASHING.md, docs/FIRST-PLAY.md). The
CANDY-32 pages came next, then the lo-fi rate (§ Lo-fi rate) and a CPU pass on the engines, then live chords and a
live arp for play mode's keys (§ Live chords and arp). What each slice delivers is in § Build order.

## Platform and budgets

r10.groove is an app on [fm1-base](https://github.com/charlesvestal/fm1-base) (MPL-2.0), which sits on
[felucca-bsp](https://github.com/hugelton/felucca-bsp) (MPL-2.0). fm1-base gives the platform layer (`plat.h`): the
screen and canvas drawing, the panel, LEDs, audio, MIDI over USB / Bluetooth / TRS, journaled flash storage, CPU
meters, safe mode, the update path, the host simulator and the browser emulator. Both are a git submodule at a pinned
commit (`fm1-base/`, with felucca-bsp at `fm1-base/bsp/`).

### The app contract

| Hook | Where it runs | Rate | r10.groove uses it for |
| --- | --- | --- | --- |
| `app_init` | boot, before audio | once | settings, engines, the second core (slice 7: only here) |
| `app_render(lr, n, master)` | audio interrupt | every 256 frames (5.8 ms) | the sequencer clock, voices, FX, mix |
| `app_frame` | main loop | ~60 Hz | input, UI, saving |
| `app_tick` | 1 kHz timer interrupt | optional | MIDI clock out if needed (slice 5) |
| `app_tick_fast` | 10 kHz timer interrupt | optional | real-time MIDI bytes only, a few us at most |

### Hardware budgets

| Resource | Budget | Notes |
| --- | --- | --- |
| CPU | 2 cores, JieLi AC791N at 360 MHz (396 opt-in, off) | one render job per block goes to core 2 (§ Render) |
| Render budget | 256 frames at 44,117.6 Hz = 5.80 ms a block | over 90 % calls `app_overload`; underruns counted (`plat_xruns`: XR on the meter). 0.2.12, a trial: fm1-base's render-ahead (`audio_ahead = true` in `app/fm1.toml`; § Render "Render-ahead"): a block may run up to two halves long without a dropout, for one block more output latency |
| SRAM | ~511 KB total, no PSRAM | fm1-base's fixed layout: 32 KB RAM code, 96 KB .data/.bss, 336 KB pool |
| Bluetooth (own stack, MIDI only) | about +41-46 KB flash, +10 KB RAM, +1 KB pool | measured by fm1-base on the template |
| Flash | 1 MB part (UC25HQ80, JEDEC 0xB36014, or 0x856014) | app slot 737,212 B since 0.1.6 (`app_end = 0xB9000`; 581,564 before; fm1-base allows up to 0xE0000) |
| Flash writes | an erase silences audio 8-17 ms | save only while stopped |
| Screen | 240 x 240 RGB565 over SPI | a full push ~77 ms; draw changed strips only; canvas 240 x 144 px max per blit |
| Audio format | stereo interleaved int32 holding 24-bit samples | full scale +-8,388,607 |
| Controls | 7 detented endless encoders (no push), MASTER pot, 14 buttons, 27 keys | velocity and pressure from `lib/touch.h` |
| Battery | one Li-ion cell, its divider on the converter's channel 3 (10 bits, 6.6 mV a count: measured on one unit) | read only, in the main loop 4 times a second (0.3.8: § UI, The battery); no charger or power register is written |

### RAM and flash

**0.5.2 (headroom: WAVETABLE out, the mirror's hashes coarser)**, measured by `./build.sh`: image **629,880 B**
(-75,704: **107,332 B left** in the app slot; 0.5.1: 705,584, 31,628 left); SRAM **467,880 B of 491,264 used,
23,384 B free** (+9,248: 15,192 above the 8 KB spare; 0.5.1: 14,136). Two changes:
- **The WAVETABLE engine is gone** (r10, 2026-12-09: the flash and RAM go to the generators, chord follow, the ACID
  engine and the CIRCUIT drums; r10.beat keeps its own WTABLE). Its tables (`engines/wt_tables.c`, 70,464 B), its
  render, note-on and control hook, its picture, its bench rows and its cost terms: -75,704 B of flash; its RAM code
  (`wt_render`'s still and moving loops, `ram_code_allow` now VA's alone): +4,896 B of SRAM. Id 14 is retired, never
  reused (`ENG_RETIRED14`, § Engines); a project's track on it loads on VA (§ Projects, PROJECT_VERSION 21).
- **The screen mirror's row hashes at 60-pixel segments** (app.h `MR_SEGW 60`, fm1-base device/mirror.c; 30 until
  now): `mr_seg` 7,680 -> 3,840 B of the pool, the frame's `mr_mh` 1,024 -> 512 B of .bss: +4,352 B. The picture
  the viewer gets is the same; a row drawn again sends the segments that changed, 60 px each instead of 30 (a
  playhead's step: one more 30-px run, a few dozen bytes on the USB).
Nothing else a player hears, sees or saves moved: the host bench's render hashes (`BENCH_HASH=1`) are 0.5.1's to
the bit, 351 of 351 (its seven WAVETABLE rows are gone); a 0.5.1 file of the starter, LOFI, SOUL and DENSE BEAT
renders the same bytes through 0.5.2's load and renderer (171 WAVs and their MIDI files); the export's null tests pass; the
goldens pass as they were but the ENGINE list's HORN shot (WAVETABLE gone from the window; its own two shots are
gone). `tools/check_size_pass.sh` and
`tools/target_budget.sh` hold (the WAVETABLE row is gone from `tests/target_budget.txt`).

**0.4.3 (the flash pass's second round: the dev tools out of releases, the fonts packed)**, measured by `./build.sh
--release 0.4.3`: image **679,804 B** (-47,572: **57,408 B left** in the app slot; 0.4.2: 727,376); SRAM **475,636 B
of 491,264 used, 15,628 B free** (+2,004: 7,436 above the 8 KB spare); `PLAT_SPARE` 52 B left as before. With
STRUM's join (§ Strum) on top: image **681,708 B** (+1,904: `strum_join` 1,430 B; **55,504 B left**), SRAM **15,588 B
free** (-40: `seq_t.sj` 36 B, `core_t.rec_at`); a dev build 711,020 B, SRAM 13,536 B free. Nothing a
player hears moved: the export's renderer writes the same bytes as 0.4.2's for the seven load-test projects and
the starter (1,178 WAV and MIDI files, stems and the master chain), `tools/listen_fx.sh`'s 66 clips and
`tools/knob_reach.sh`'s 620 knobs (every engine and drum model) are the same, the goldens pass as they were, and
every function of the `o2` units is the same code to the byte as 0.4.2's but for the ones below. Four changes, each
measured against the build with it undone:
- **The on-device bench is a dev build's only** (`app/src/dev/bench.c`, docs/REMOTE.md § The bench): 29,308 B of
  flash and 2,052 B of RAM (`bench_t`; the app keeps its 28-byte `bench_io`). `./build.sh --dev [--release X.Y.Z]`
  builds it in (`GROOVE_DEV=1`, `tools/gen_dev.py`); a release answers the bench's frame "bench: not in this build".
  The dev unit is linked last and the flash pass puts its code and constants after every other unit's constants
  (`tools/size_pass.py` `DEV`), and what it reaches elsewhere counts for nothing in the pass's plan: a dev build and a
  release of 0.4.3 have all 1,293 other functions and all 567 constants in the flash at the same addresses (only RAM
  objects past the bench's `.bss` sit 2,052 B higher). What only the bench called stays in a release (`fxi_set`,
  `core_block_events` with `voice_event`, `rg_cat_dec1`: 328 B, the stub's `KEEP`) so that nothing after it moves.
  The init and reset functions the bench used to call from inside the render (`mix_init`, `fxd_init`, `fxr_init`,
  `fxp_init`, `fxm_reset` ...: 16) are no longer on the audio path's map and are built for size (about 970 B), in
  both builds; the render's own calls of them are none. The LOAD frame stays (`app.c`'s glue, ~300 B).
- **The fonts packed** (fm1.toml `font_pack`, fm1-base's Huffman-coded glyphs, the same pixels): 13,200 B, less the
  glyph cache's 356 B of code; the cache (app.h `APP_FONT_CACHE` 2,048 B, 64 slots) is 2,448 B of `.bss`. A full
  redraw's drawing on the host (10,000 of them over four pages, the best of nine runs): 93.4 us with the fonts
  unpacked, 95.0 packed without a cache, 93.6 with it (1,024 B: 94.9; 4,096 B: 92.4). The screen's push (about 77
  ms) is the SPI's and did not change. Not timed on a device.
- **Bluetooth's diagnostics out** (fm1.toml `ble_diag = false`): 4,224 B of flash and 2,400 B of RAM back (fm1-base's
  "~2.4 KB of RAM" is RAM saved); the radio log's "BT ll" line goes with it.
- **The maths copies that were the shared ones' twins** (`voice/gmath.c`): `kit_exp2` `kit_rsqrt` (and `kit_pow`,
  `kit_sqrt`, jumps there already) are names for `gm_*`; PIANO's `pn_exp2` `pn_sqrt` `pn_rsqrt` `pn_sin` are 4-byte
  jumps to them (said `const`, as the compiler knew the old ones: the note-on's code is the same bytes);
  the screen's `grv_sqrtf` `grv_sinf` are `gm_sqrtf` `gm_sinf`. Each old body was byte for byte the shared copy's
  (read off the 0.4.2 listing); every caller is the same code to the byte, only the calls' targets changed
  (`kfx_run`'s calls in its loop were calls before). 972 B. The unity build's own `fm_exp2f`, `fm_log2f`,
  `fm_powf` (644 B, byte for byte `gm_*`) stay: fm1-base's touch code calls them.

In the unity build the interrupt functions read static variables at other offsets than 0.4.2's (the bench's state
and Bluetooth's counters left the statics the compiler packs; `touch_update` came out with one register more):
`tools/check_size_pass.sh` holds, `tools/target_budget.sh`'s 40 rows hold, `tools/check_size_pass_host.sh`'s seven
load tests the same bytes. The dev build: image 709,112 B (28,100 B left), SRAM 13,576 B free.

**0.4.2 (six-note chords, NOTES, STRUM for every track: § Live chords and arp, § Strum)**, measured by `./build.sh
--release 0.4.2`: image **727,376 B** (+2,304: 9,836 B left in the app slot; 0.4.1: 725,072): the chord table and
its eleven new names, the list's order, the strum in `seq.c` and `live.c`, its five parameters, the ARP page's two
more banks; STRINGS' own strum (its chord tracking, two parameters, the wait in its render) came out. SRAM
**477,640 B of 491,264 used, 13,624 B free** (-2,984: 5,432 above the 8 KB spare): the pool +3,072 (the two
unpacked patterns' notes, 12 x 64 x 2 B each), .data + .bss -88 (STRINGS' two chords gone, 8 B of strum state in
`seq_t`). The voice caps of VA, FM2, SUB, FLUTE, WAVETABLE and HORN went from 4 to 6 at no RAM (their voices are
the pool's). **STRINGS stays at 4 slots**: two more are 8,872 B (`strings_slot_t` 4,436 B each), which would leave
4,752 B free, 3,440 B into the spare the build keeps; one more (5 slots) would leave 996 B above it and still cut
a six-note chord. `nav_t` is 56 B bigger (a key's chord is six notes, 27 keys): `PLAT_SPARE` has **52 B** left (108
before). The file formats are `PROJECT_VERSION` 19 (18's layout and size) and `PATTERN_VERSION` 12 (§ The pattern
pack): one way from 0.4.1.

**0.4.1 (HOME's latch, the player's defaults: § Controls, § Player defaults)**, measured by `./build.sh --release
0.4.1`: image **725,072 B** (+2,300: 12,140 B left in the app slot; 0.4.0 as flashed: 722,772): `seq/udefs.c` and
its table, the layer in `core.c`, the DEFAULTS frames, the latch in the control map and its badge. SRAM **474,656 B
of 491,264 used, 16,608 B free** (-720: the defaults' record and its packed sound set, `core.c` `grv_ud`, 680 B;
the settings record's 36 more bytes; no third sound-set head). `nav_t` is no bigger (the latch's byte sits in one
its layout left): `PLAT_SPARE` has 108 B left as before. The file formats are 0.4.0's (`PROJECT_VERSION` 18,
`PATTERN_VERSION` 11); the settings record is 48 B (12 before).

**0.4.0, slice 1 (twelve knobs a drum sound, the FX family reworked, ROLL, the HORN engine: § Kit track, § Engines)**,
measured by `./build.sh --release 0.4.0`: image **716,104 B** (+8,964: 21,108 B left in the app slot; 0.3.13:
707,140): the HORN engine and its picture, the AIRHORN's loop, the tone loop's retrigger, jump, width sweep, noise
and crush, the seven tables' 77 entries (1,848 B; 1,344 before) and the ROLL recipes (168 B), DRUM 9-12 and
ROLL in the control map. SRAM **466,220 B of 491,264 used, 25,044 B free** (+16: the pool's and the bench's per-engine tables for an eighteenth engine; a voice is `ENGINE_VOICE_BYTES` as before, no new static in the render). `nav_t` is 8 B bigger (the
MODEL list's keep holds twelve values, ROLL's two bytes sit in bytes the layout left): `PLAT_SPARE` has 108 B
left. Projects are version 18 (the same bytes: § Projects).

**0.3.13 (PITCH ENV, RESET to 128, a step's tap and hold, the fixes and hints of § Controls)**, measured by
`./build.sh --release 0.3.13`: image **707,140 B** (+8,032: 30,072 B left in the app slot; 0.3.12: 699,108): the
pitch envelope and its bank's picture, the hints' overlay and its list, the duplicate, `core_set_route`, the new
toasts. SRAM **466,204 B of 491,264 used, 25,060 B free** (+480: 20 B a voice for the pitch envelope, 24 voices).
`nav_t` is no bigger (the four new fields sit in bytes its layout left spare): `PLAT_SPARE` has 116 B left as
before. The file formats are 0.3.9's: four parameter ids appended (93-96), RESET's byte as it was.

**0.3.12 (the KIT's FX family: seven sound-effect models, the SFX kit: § Kit track)**, measured by `./build.sh
--release 0.3.12`: image **699,108 B** (+9,680: 38,104 B left in the app slot; 0.3.11: 689,428): `kit_fx.c`'s three
loops and their note-on / segment maths, the seven tables (1,344 B) and their choice names, three picture kinds (six
shape lists), the SFX kit. SRAM **465,724 B of 491,264 used, 25,540 B free** (+112: the registry's keyed tables,
`PARAM_KEYS` 48 -> 56; a voice is `ENGINE_VOICE_BYTES` as before, no new static). The file formats are 0.3.9's
(the model ids are appended). Without the flash pass the image (744,068 B) no longer fits the app slot:
`tools/check_size_pass.sh` takes that build as its reference when the slot is its one failure (it never ships).
`tools/target_budget.sh` has 39 rows (KIT FX added), `tools/check_size_pass_host.sh`'s seven load tests the same bytes.

**0.3.11 (the control map reworked: the MIXER, GLO in sections, REC's play keys, RESET ALL: § Controls)**, measured
by `./build.sh --release 0.3.11`: image **689,428 B** (+7,292: 47,784 B left in the app slot; 0.3.9: 682,136); SRAM
**465,612 B of 491,264 used, 25,652 B free** (+368: RAM code 24,084 B and the pool 346,364 B as they were, .data +
.bss 95,152 B (+368): the kit kept for a browse, `nav.c` `KIT_KEEP`, 360 B, and 8 B beside it; `nav.c` is a unit of
its own, so the unity build has no new static and `tools/check_size_pass.sh` passes). The control map's new state
(the MIXER's row and way back, the HOME tap, REC's sweep, a browse's kept model, the two questions, the save that
waits) is in `nav_t`, in `PLAT_SPARE`: 116 B of it left. The render and the file formats are 0.3.9's
(PATTERN_VERSION 10, PROJECT_VERSION 17: 0.3.9 opens a 0.3.11 save): `tools/target_budget.sh`'s 38 rows within their
bounds, `tools/check_size_pass_host.sh`'s seven load tests the same bytes.

**0.3.9 (mutes per pattern: MUTES on GLO's MUTE bank, PERFORM since 0.3.11, § Mutes)**, measured by `./build.sh --release 0.3.9`:
image **682,136 B** (+2,400: 55,076 B left in the app slot; 0.3.8: 679,736); SRAM **465,244 B of 491,264 used,
26,020 B free** (+16: RAM code 24,084 B and .data + .bss 94,784 B as they were, pool 346,364 B (+16): each of the
two unpacked patterns' own mutes 4 B, the seq's `mleft`, `mtake` and `mseen` 8 B; `core_t.undo_whole` sits in
padding). No new static in the unity build (`tools/check_size_pass.sh` as before). PATTERN_VERSION 10,
PROJECT_VERSION 17, `project_t` 43,996 B as it was (MUTES is the byte that was spare after SCOPE). The render pays
a compare a mute word a step and three words loaded when a pattern takes over (`tools/target_budget.sh`'s 38 rows
within their bounds). A PROJECT project with no pattern mutes renders as 0.3.8 did (the starter, its 7/8 2x
variant and two load-test songs: every file the same bytes) and saves the same bytes but the project's and each
pattern's version byte; 0.3.8's renderer refuses the saved file.

**0.3.8 (a track's SPEED, the pattern's time signature, a punch-in never louder, the battery in the header)**,
measured by `./build.sh --release 0.3.8`: image **679,736 B** (+8,548: 57,476 B left in the app slot; 0.3.7: 671,188;
the first two parts 5,388 of it, the punch-ins' guard 1,476, the battery 1,684: `core/batt.c`, the header's cell and its CPU label,
the log's two lines, and fm1-base's `plat_battery_raw` / `plat_battery_charging` with their reads of the supply);
SRAM **465,228 B of 491,264 used, 26,036 B free** (+140: RAM code
24,084 B as it was, .data + .bss 94,784 B (+16), pool 346,348 B (+124): the seq's `done[12]` 48 B, each unpacked
pattern's signature 4 B, the bar in `fxd_t` and `fxp_t` 4 B each, the send stash's 4 B, and the guard's fourteen
words in `fxp_t` 56 B: `FXP_STATE_WORDS` 273). The battery added nothing to it: its 12 B of state (`batt_t`) are in
`PLAT_SPARE`, outside the budget, and must stay there or in a section of their own: as an ordinary static of app.c
they moved where the compiler packs the unity build's statics, eight of fm1-base's interrupt functions (the scan's
timer, Bluetooth's, USB audio's) then came out with other instruction lengths with and without the flash pass, and
`tools/check_size_pass.sh` failed on them (in the one read through, `ble_hw_adv_stop`, the same work at other
addresses and registers: the check cannot prove that). PATTERN_VERSION 9,
PROJECT_VERSION 16, `project_t` 43,996 B as it
was. The guard's cost: 427 ns a block on the host (the median), 0.8 % of a device core by the host's ratio, in the
estimate as `CT_FXP_GUARD_PM` (a placeholder until a device bench: § Punch-in and step FX, CPU). The battery costs
the render nothing (no line of the audio path changed: `tools/target_budget.sh`'s 38 rows as they were) and the main
loop four readings a second of a value the key scan already takes, a few dozen integer operations each; fm1-base's
part reads three of the chip's power registers twice a second with interrupts off for the three transfers.

The battery against the first three parts: every one of the 103 screen goldens moved (the header's columns, the
cell and its number; six new ones, `head_*.png`), and the guide's ten quick-start captures were shot again.

What did not move, the first two parts against 0.3.7: every WAV the export's renderer writes for 0.3.7's own eight
files (the starter and the seven load-test projects) is the same bytes (1,152 files, 21 of them `pattern.mid` files
that differ only by the loop's downbeat notes, § Export, MIDI); 63 of the 99 screen goldens were the same pixels,
the other 36 moved only by the strip's bar mark (rows 178-179) or GLO's eighteenth bank dot; a pattern whose tracks
are all 1x in 4/4 packs to version 8's bytes but for the version byte. The guard against the first two parts
(their renderer and this one on the same files): with no punch-in engaged and no step-FX entry, the same bytes
(the starter, the time-signature project, cpu-max, lofi and soul: every file). A pattern with step-FX entries is
the case the guard is for, and its `master.wav` differs where the guard pulled a punch-in down: 8 of the
64-pattern project's 129 files, dense-beat's P01, P02 and P04, seq-torture's P01, trap's P02 (three more patterns
have entries that never passed the dry, and are the same bytes). One screen golden moved (`punch_latched.png`: the
empty slot's "--"). `tools/test.sh`, `target_budget.sh` (the punch-ins' row moved and the guard has one of its
own: the guard split `fxp_process` in three), `check_size_pass.sh`, the wasm byte-identity test (a fourth render:
the starter with OCTAVE UP and JET on the step-FX lane) and the unit suite under x86-64 gcc pass.

A punch-in's level against the dry, measured (the unit suite's `t_punch_guard` prints 0.3.8's; 0.3.7's are the
same measure taken on 0.3.7's code): the level over the 1.4 s a punch-in is held (from 50 ms after the engage), in
dB of the same span dry, each at its defaults on a hot drum and bass bar at 90 BPM and on a 220 Hz tone, then
0.3.7's loudest of the 16 corners of its values on either (the level, and the highest peak): in 0.3.8 every corner
is at or under the dry (the peak to 0.01 dB, the short level and the average inside the test's 0.5 dB: 0.31 and
0.24 dB at the most).

| Punch-in | Drums, 0.3.7 | Drums, 0.3.8 | Tone, 0.3.7 | Tone, 0.3.8 | 0.3.7's loudest corner | its peak | Against the aim (0 to -1 dB on the drums) |
|---|---|---|---|---|---|---|---|
| STUTTER | -2.1 | -2.1 | -0.0 | -0.0 | +0.0 | +0.0 | under -1 |
| TAPE STOP | -6.2 | -6.3 | -4.0 | -4.3 | +0.6 | +0.0 | meant to cut |
| LP FILTER | -1.1 | -1.1 | -0.8 | -0.8 | +9.9 | +13.5 | under -1 |
| HP FILTER | -19.3 | -19.3 | -15.3 | -15.4 | +9.1 | +15.6 | under -1 |
| BITCRUSH | -0.0 | -0.2 | +0.0 | -0.0 | +3.9 | +5.8 |  |
| VINYL BRAKE | -11.4 | -12.5 | -9.1 | -9.5 | +0.0 | +0.0 | meant to cut |
| GATE CHOP | -2.5 | -2.5 | -3.0 | -3.0 | +0.0 | +0.0 | meant to cut |
| PITCH DROP | -2.1 | -2.3 | -2.9 | -3.1 | +0.0 | +0.0 | under -1 |
| ECHO FREEZE | +0.9 | -0.1 | +4.3 | -0.0 | +2.5 | +6.0 |  |
| REVERSE | -0.3 | -0.5 | -0.1 | -0.1 | +0.0 | +0.0 |  |
| LOFI RADIO | -12.0 | -13.9 | -0.4 | -2.5 | +7.7 | +8.6 | under -1 |
| SIDECHAIN PUMP | -0.9 | -0.9 | -1.1 | -1.1 | +0.0 | +0.0 | meant to cut |
| OCTAVE DOWN | +0.8 | -1.9 | +1.0 | -3.1 | +2.0 | +6.0 | under -1 |
| WOBBLE | -0.1 | -0.2 | -0.0 | -0.0 | +0.3 | +0.0 |  |
| HALF TIME | -0.4 | -0.9 | -0.0 | -0.3 | +0.0 | +0.0 |  |
| ROLL | -2.2 | -2.2 | -0.0 | -0.0 | -0.2 | +0.0 | under -1 |
| SCRATCH | -2.8 | -2.8 | -0.0 | -0.6 | +0.9 | +0.0 | under -1 |
| BACKSPIN | -5.1 | -5.1 | -5.6 | -5.7 | +0.0 | +0.0 | meant to cut |
| SPIN-UP | -0.3 | -0.4 | -0.1 | -0.2 | +0.0 | +0.0 | meant to cut |
| DUB THROW | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | on the send bus |
| WASH | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | on the send bus |
| ECHO OUT | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | meant to cut |
| RISER | -0.1 | -1.7 | -0.6 | -1.5 | +0.7 | +6.5 | under -1 |
| KILL LOW | -10.5 | -10.5 | -0.1 | -1.9 | +3.0 | +6.7 | meant to cut |
| KILL MID | -0.0 | -0.5 | -0.2 | -1.2 | +0.1 | +3.5 | meant to cut |
| KILL HIGH | -0.1 | -0.1 | +0.0 | -0.0 | +0.2 | +4.0 | meant to cut |
| JET | -2.2 | -4.0 | -2.3 | -4.1 | +10.0 | +10.4 | under -1 |
| VOWEL | -14.6 | -14.6 | -1.6 | -4.1 | +18.1 | +18.9 | under -1 |
| RING | -4.6 | -4.6 | -4.7 | -4.7 | +0.0 | +0.0 | under -1 |
| GRAIN | -1.7 | -1.7 | -1.6 | -1.7 | +0.0 | +0.0 | under -1 |
| OCTAVE UP | +1.6 | -1.6 | +1.4 | -3.1 | +2.8 | +6.0 | under -1 |
| DOUBLE TIME | -0.4 | -0.4 | -0.1 | -0.1 | +0.0 | +0.0 |  |

Under -1 dB and not meant to cut, fourteen. Nine by the effect itself, where 0.3.7 had them (to 0.2 dB): STUTTER,
LP FILTER (-1.05), HP FILTER, PITCH DROP, ROLL, SCRATCH, VOWEL, RING, GRAIN. Five by the guard: OCTAVE DOWN and
OCTAVE UP (a layer on top of the dry: 2.7 and 3.1 dB down from 0.3.7's +0.8 and +1.6, the peak of the sum being
the ceiling), JET (1.8 dB down), RISER (1.6 dB: its noise on top of the dry), LOFI RADIO (1.9 dB). HALF TIME
(-0.9) and ECHO FREEZE (-0.1; +0.9 before, +4.3 on the tone) are inside the aim.

Not on a device at the time of writing: by ear, a 2x and a 1/2x track against the click, a slower track's early
MICRO across the bar, a SPEED turned while playing, the click and the count-in in 3/4 and 7/8, an LFO and the DELAY
at 1 BAR in 3/4; the render's cost with every track at 2x (twice the events a 16th: `SEQ_QUEUE` is 320,
`seq_t.drops` counts a full queue); and the guard: OCTAVE UP, OCTAVE DOWN and JET held on a full beat (no pump on
the kick, no dip as one is let go), RISER's and LOFI RADIO's level now, LP FILTER swept at full RESO, the guard's
cost on the meter with a punch-in held.

**0.3.6 (patterns pack smaller)**, measured by `./build.sh --release 0.3.6`: image **671,204 B** (+3,800: 66,008 B
left in the app slot; 0.3.5: 667,404); SRAM **465,088 B of 491,264 used, 26,176 B free**, to the byte as 0.3.5 (RAM
code 24,084 B, .data + .bss 94,768 B, pool 346,224 B: the core's three new flags sit in a byte that was spare).
PATTERN_VERSION 8, PROJECT_VERSION 15, `project_t` 43,996 B as it was (§ Storage, The pattern pack; The bank at its
end). Nothing a player hears or sees moved: every pattern unpacks to the pattern it was, the goldens pass as they
were, and the export's renderer writes the same bytes for 0.3.5's own seven load-test files with 0.3.5's code and
with this one (1,118 files).

- What a pattern takes in the bank, version 7 against 8 (`r10.groove_mkload --check` on files 0.3.5 wrote: it
  prints each pattern's bytes as saved and as the load repacks them; the last two rows the unit suite `pack`):

  | pattern | version 7 | version 8 | fit in 40,000 B |
  |---|---|---|---|
  | the busiest of the owner's own beats (4 bars, 108 notes played by hand, no locks) | 573 B | 314 B | 69 -> 127 |
  | LOFI A1, A2 (32 steps, 56 and 72 locks) | 438, 613 | 355, 512 | 91, 65 -> 112, 78 |
  | TRAP A1, A2 (32 steps, 64 and 80 locks) | 406, 529 | 354, 471 | 98, 75 -> 112, 84 |
  | SOUL A1, A2, A3 (64, 64 and 32 steps, 110, 110 and 70 locks) | 725, 793, 397 | 579, 648, 328 | 55, 50, 100 -> 69, 61, 121 |
  | DENSE BEAT A1 to A4 (32 and 64 steps, 180 to 300 locks) | 1,083, 1,762, 893, 1,772 | 948, 1,370, 775, 1,388 | 36, 22, 44, 22 -> 42, 29, 51, 28 |
  | SEQ TORTURE, CPU MAX | 1,797, 663 | 1,738, 577 | 22, 60 -> 23, 69 |
  | the tests' busy pattern (an 11-sound beat, 5 melodic tracks of 16 steps, 50 locks) | 565 | 492 | 70 -> 81 |
  | the tests' played pattern (4 bars, the owner's shape: `test_pack.c` `played`) | 523 | 321 | 76 -> 124 |

  64 patterns as busy as the owner's busiest are 20,096 B, half the bank (36,672 B at version 7); 64 of the three
  songs' average pattern (3,247 B in 7 patterns) are 29,687 B (35,666). The songs' single heaviest, SOUL A2, fits
  61 times, not 64, and DENSE BEAT's 28: what is left in those is mostly their locks, which are packed as before
  (lock rows were measured for 0.3.6 and left out: 7 to 14 % more where locks are a third of the bank, nothing on a
  played pattern, about as much code as everything here).
- DOUBLE (it took twice the bytes at version 7): 2 played bars doubled to 4 are 203 -> 295 B (x1.45: one byte for
  each step that comes again, and the lanes' longer step maps; 326 -> 630 B, x1.93, at version 7). LOFI A1 with
  every track doubled is 355 -> 607 B (x1.71; 438 -> 840, x1.92): its 56 locks become 112. A lane with more than
  31 steps stored in the half that repeats is out of a back-reference's reach and is written out again (16ths with
  micro-timing over 2 bars: 32 steps).
- Speed, on the computer (the same harness built against 0.3.5's tree and this one, 14 patterns, the faster of two
  runs; relative figures only: the device's are not known): `pattern_pack` x1.4 to x2.4 (the owner's busiest 3.3 ->
  5.9 us, DENSE BEAT A2 5.0 -> 9.6, SEQ TORTURE 3.8 -> 9.0; all 14 together x1.71), `pattern_packed_size` x1.4 to
  x2.5 (x1.84), `pattern_unpack` x0.96 to x1.14 (x1.01: the owner's 1.29 -> 1.27 us, CPU MAX 1.48 -> 1.69). The
  pack runs in the main loop (an edit's undo mark, a pattern change), never with the render held off; the unpack
  does, and is what it was. The pack's extra work is one more pass over the stored steps, and for each of them at
  most 31 compares of two words with the lane's steps before it.
- Stack: the packer's frame is 748 B (the lanes' used-step maps 272 as before, the counts 320) over 228 and 84. The
  static bound on this image, measured as 0.3.3's: the main loop **2,656 B of its 8,192** (2,372 before: `fm1_main`
  592 > `app_frame` 172 > `input` 136 > `nav_turn` 500 > `pick_to` 20 > `core_pick_pattern` 40 > `core_poll` 40 >
  `queue_pattern` 36 > `settle` 8 > `commit_from` 28 > `pack8` 748 > `put_all` 228 > `locks_put` 84: a pattern picked
  with a knob turn; the quantise path that was the worst is 2,372 still), the audio interrupt 2,256 and the second
  core's job 1,600 as they were. No heap, no table but the counts.
- The flash pass (`tools/size_pass.py`) keeps the pack and all it calls at their level by name (`pattern_pack`:
  `pack8`, `scan`, `put_all`, `lane_put`, `fields_size`, `fields_enc`, `opt_choose`, `notes_code`, `locks_put`,
  `used32` and the small helpers) and the unpack by the lock rule (`pattern_unpack`: `unpack6`, `step_dec`,
  `notes_dec`, `more_get`, `sfx_get`, `unpack_old`); `pattern_packed_size` is a call of `pack8` and nothing else.
  Built for size, as main-loop code: `commit_from`, `settle`, `queue_pattern`, `core_poll`, `remap_bank`,
  `project_bank_repack`, `project_sel_engine`. `memcpy` and `memset` are roots by name now (the compiler calls them
  where the IR names neither); they were kept before, by an audio function that spelled one out, and the plan and
  the image are the same with and without the two names (two builds, the images equal but for the build id).
- A load leaves no pattern in an older version (fixed before 0.3.6 went out; its first build kept every visited
  empty pattern of an older project as it was, 44 B each in a project of 0.2.x: the repack asked the packer for 0
  bytes, which it refuses, and copied the old bytes through. Nothing was lost, but `mkload --check` failed such a
  file). A project of 0.2.x with one played pattern and 15 visited empty ones: 1,612 B of bank as saved, 276 now
  (0.3.5: 452). Unit `pack` `test_repack_empty`; every older fixture's load now ends on "no entry older"
  (`fx_bank_old`). § Storage, The pattern pack.
- Three defects of a full bank fixed on the way (§ Storage, The bank at its end; unit suite `bankfull` reproduces
  each as it was): an engine change that left a pattern of the bank on the old engine's lock ids, a hand-over while
  playing that dropped the edits of the pattern left, and DOUBLE's cost above.
- The load-test projects (`tools/make_loadtests.sh`): the same projects in fewer bytes (LOFI 5,047 -> 4,863 B, TRAP
  4,931 -> 4,821, SOUL 5,911 -> 5,551, DENSE BEAT 9,506 -> 8,477, SEQ TORTURE 5,793 -> 5,734, CPU MAX 4,659 ->
  4,573), but 64 PATTERNS, which fills the bank by packed size: its steps are what they were and 10,077 locks
  (9,781) take the bank to 39,999 B.
- Not on a device yet (none was used). To check before 0.3.6 goes out: an update from 0.3.5 with projects in the
  slots (each loads as it was and plays the same; SAVE writes it smaller); a pattern change while playing and an
  UNDO on a busy pattern (the pack is the longer by the figures above: the main loop's feel, the screen's motion);
  the pick of a pattern with a knob turn on a busy pattern, then the log's `main N` (the stack's room: the bound
  above says 5,536 B never touched); the 64 PATTERNS project restored from the computer, a note added to its first
  pattern, then PRESETS turned while playing and while stopped (MEMORY FULL, the pattern stays with its note), CHAIN
  on (it waits on the pattern, MEMORY FULL once), SAVE (MEMORY FULL / NOT SAVED), a track's engine changed (MEMORY
  FULL, the engine as it was); 0.3.5 installed again over a project saved by 0.3.6 (OLD PROJECT, the slot left
  alone: read from 0.3.5's code, § The two extents, Going back).

**0.3.5 (the 40 KB bank)**, measured by `./build.sh --release 0.3.5`: image **667,404 B** (+996: 69,808 B left in
the app slot; 0.3.4: 666,408); SRAM **465,088 B of 491,264 used, 26,176 B free** (17,984 above the 8 KB spare; 0.3.4:
449,632 used, 41,632 free): RAM code 24,084 B (the same), .data + .bss 94,768 B (+32: the store's and the dump's new
fields), pool 346,224 B (+15,424: the bank). A project's pattern bank is 40,000 B (`GROOVE_BANK_BYTES`; 24,576
before), `project_t` 43,996 B (28,572), PROJECT_VERSION 14, PATTERN_VERSION 7 as it was. Nothing else a player sees
or hears moved: the goldens pass as they were, and the export's renderer writes the same bytes for 0.3.4's own
load-test files with 0.3.4's code and with this one (161 files of four projects).

- One copy in RAM, as before: the working project (`prj`, pool). A save writes the flash from it, a load reads the
  flash in place or copies a long record into it and reads it there (`projfile_read` with the project as its own
  source), a dump sends a slot 196 bytes at a time and a restore writes 448 at a time, both from the stack. No
  buffer is sized by the project: the bank's 15,424 B are the whole cost. The static stack bound on this image is
  as it was (the main loop 2,372 B of its 8,192, the audio interrupt 2,256, the second core's job 1,600).
- The flash for it was free: each of the five project regions gets a tail of 4 sectors in the part of the flash
  nothing used (0xE5000..0xF8FFF; § Storage, The two extents). The app slot, the store objects, the kit store and
  the settings are where they were, and `FMAP_LAYOUT` is the same, so nothing is erased or moved at the first start:
  a project saved by 0.3.4 or older stays where it is and loads as it did.
- A region takes 44,704 B (28,640 + 4 x 4,016), 708 B more than the biggest project: room for later project
  settings without another flash change.
- A save costs what the project needs: one that fits the first 28,640 B erases and writes no tail sector (as
  before: 1 to 7 erases). The fullest project erases 11 sectors instead of 7 and writes 172 pages instead of 112:
  about half as long again as 0.3.4's fullest save. An erase is one 8-17 ms window with the sound silenced (saves
  run stopped), so the four more are 32-68 ms; with the pages, an estimate of 0.1 s more at the very most. Not
  timed on a device.
- What 64 patterns need with today's pack (measured with `r10.groove_mkload --check` and the unit suite `pack`):
  the busiest pattern of the owner's own beats (4 bars, 108 notes played by hand) 573 B; the tests' busy pattern
  (an 11-sound beat, 5 melodic tracks of 16 steps, 50 locks) 565 B; the everyday load-test songs' patterns 397 to
  793 B; DENSE BEAT's (32 and 64 steps, 180 to 300 locks) 893 to 1,772 B. 40,000 B is 64 patterns of 625 B: all 64
  as busy as the first two (36,672 B), 50 of the songs' heaviest, 22 of DENSE BEAT's heaviest (24,576 B held 42,
  30 and 13). The 64 PATTERNS load test fills the new bank to 39,997 B.
- Tests (unit `store`): records of every length round the two extents' edges; the power cut at each erase and each
  page of four saves (188, 123, 281 and 27 cut points: the old copy or the new one, whole, every time, and the next
  save works); 200 saves of mixed lengths to the four slots with reboots; a region as 0.3.4 wrote it
  (`tests/unit/v13_region.h`, its own bytes) found, loaded and saved again; `tests/export/test_export.sh` puts the
  64 PATTERNS project (43,993 B) through the app on the host: restore, reboot, load, seven saves, two dumps, the
  same bytes.
- Not on a device yet (none was used). To check before 0.3.5 goes out: an update from 0.3.4 with projects in all
  four slots (they load as they were); a save and a load of a project past 28,640 B (64 PATTERNS, restored from the
  computer), its SAVE timed; a power-off during that save; an update from 0.3.5 to itself with such a project saved
  (the update's loader reads the tails' sectors: the project must still load after it).

**0.3.4 (the flash pass)**, measured by `./build.sh --release 0.3.4`: image **666,408 B** (-58,736: 70,804 B left
in the app slot; 0.3.3: 725,144, 12,068 left). SRAM to the byte as 0.3.3 (449,632 B of 491,264: RAM code 24,084 B,
.data + .bss 94,736 B, pool 330,800 B). Nothing a player hears, sees or saves moved: no format or layout change, the
goldens pass as they were, and the export's renderer built through the pass writes the same bytes for the seven
load-test projects (860 WAV, MIDI and text files, `tools/check_size_pass_host.sh`). Each step, the same tree with one
thing more:

| Step | Image, B | Change |
| --- | ---: | ---: |
| 0.3.3's tree | 725,144 | |
| a parameter's `min`, `max`, `def` as bytes (`param_def_t`, seq/params.h: 24 B an entry, not 28) | 721,368 | -3,776 |
| `WT_OFF` as 16-bit offsets (the generator checks they reach) | 721,208 | -160 |
| `boot_pack = true` (fm1.toml): the RAM code's and .data's load images stored LZMA-packed, 26,592 -> 13,452 B | 708,068 | -13,140 |
| the cold pass alone (`SIZE_PASS=cold`) | 689,520 | -18,548 |
| the maths pass alone (`SIZE_PASS=maths`) | 684,564 | -23,504 |
| both, as shipped | 666,408 | -41,660 |

- The pass is `tools/size_pass.py`, fm1.toml's `ir_pass`: fm1-base compiles the unity build and each `o2` unit to
  unoptimised IR, calls the script on each, and makes the code from what it writes. With the script copying every
  unit through (`SIZE_PASS=off`) the image is the one a build without `ir_pass` makes. It needs the whole program
  (which functions the audio path reaches): all the units' IR exists before its first call, so the first call reads
  them all and keeps the plan in `app/build/size_pass.cache.json`, keyed by the hash of every unit's IR, the
  assembled entry objects and the script itself; its output does not depend on the machine, the time or Python's
  hash seed (checked), and the package of two builds is the same file.
- **The cold pass**: every function no audio-path root reaches gets `minsize optsize` (925 functions: 350 in the
  `o2` units, 575 in the unity build, whose own share is 5,392 B). The roots: `app_render`, `core_job`, the hook
  table the render calls the platform through (`app_init.HK`), `app_overload`, `app_panic`, every C function an
  assembly entry calls, read off the build's own objects and the IR's asm blocks (today `fm1_alnk0_irq`,
  `fm1_timer5_irq`, the two Bluetooth interrupts, `fm1_cpu1_main`, `fm1_fault_c`), and every function whose address
  the code hands on or stores (a callback may be called from anywhere: the bench's output hook, the engines'
  control hooks). A new interrupt is a root by itself, and a root that is no longer there stops the pass (nothing
  is marked, the build says so). Kept at their
  level though the audio path does not reach them: `pattern_pack` (every edit's undo mark, every pattern change), and
  what runs while the render is held off: each function that takes the render lock (`core.c`'s `L` / `U`, or
  `core_lock` / `core_unlock`) and all that is called between the take and the give (the unpack, the paste, the
  quantise, DOUBLE, the lock edits, the clears, a track's engine or insert change). The largest: `nav_cells` 6,180
  -> 2,838 B, `nav_turn` 5,102 -> 3,678, `grv_draw` 8,588 -> 7,418, `params_format` 1,852 -> 758.
- **The maths pass**: fastmath's functions are static inline, so a note-on with ten `fm_exp2f` carries ten
  polynomials. A call of a big one (`fm_exp2f`, `fm_expf`, `fm_log2f`, `fm_powf`, `fm_sinf`, `fm_tanf`, `fm_sqrtf`
  and their kin) becomes a call of the one shared copy in `voice/gmath.c` (`gm_exp2f` ..: the inline function and
  nothing else; ten of the sixteen are linked, 1,712 B): 115 calls, in the engines' note-ons and control hooks
  (`kit_on` 10,482 -> 5,652 B, `keys_on` 5,848 -> 3,262, `br_on` 4,538 -> 2,882, `bass_on` 4,522 -> 3,322, `str_on`
  4,934 -> 3,428, `mal_on` 3,382 -> 2,376). A call stays inline when its block is in a loop, when an argument is a
  constant (inline it folds at compile time: 10 calls; and a helper called with constants only goes to a copy of
  the helper as it was, `NAME__fold`, so it still folds), and whenever its function is one the pass keeps whole:
  every audio-path function with a loop and all it calls by name, across the units; RAM code and all it reaches;
  the lock-held code above. The one kind of function with a loop that it does change is an event function: one
  that is handed a note (`engine_note_t`: the engines' note-on and control hooks and the helpers they pass the note
  to), called once a note-on or a control tick by the contract, so its loops are not sample loops.
- Why whole functions, and why less than the audit's 94 KB: the plan was to move every maths call that sits outside
  a loop, the block set-up at the top of the render functions too (48,716 B on this tree instead of 23,504). Built
  that way, the set-up's calls made the compiler lay those functions out and give out their registers anew: the
  sample loops of `sub_render`, `keys_render`, `organ_render`, `fxp_process`, `fxi_process` and the rest came out
  as other code, hardly one of them the same (`sub_render`'s, in instructions: 85 -> 92, 118 -> 129, 99 -> 111, 72
  -> 67), and two budget rows left their +10 % (cross-jumps between a switch's arms counted as loops). With no
  device bench in this pass that is not "nothing changes", so the rule became the one above and those 25,212 B are
  in the list below.
- What `tools/check_size_pass.sh` proves (it builds twice, the pass off and on, and compares the compiler's output
  function by function in the object files, before the linker gives addresses): RAM code is the same (39 functions;
  the linked RAM image is 24,084 B in both and differs in 25 bytes, all addresses); every function the pass keeps
  whole is the same to the byte in the `o2` units (the 70 hot functions `tools/target_budget.py` counts among them);
  no call of a shared copy ends up with only constants; every changed audio-path function with a loop is an event
  function (18: the note-ons and control hooks). One allowance, in the unity build: marking its cold functions
  changes which helpers are shared, so the compiler packs the unity build's static variables in another order, and
  61 audio-path functions there (the interrupts, the render's glue; the five flash-driver RAM functions and the
  second core's entry among them) read them at other offsets.
  Their instructions, registers and order are the same in the listing (numbers are not compared there: an offset
  cannot be told from another constant), but for `shim_ms`, where two instructions changed places. It does not
  prove speed: the same loops sit elsewhere in the flash (0.3.3's note on code placement applies in full).
- `tools/target_budget.sh` holds, every count as on 0.3.3 but one: the punch-ins' row 63,094 -> 63,292, which is the
  byte ranges' (`start_buffer`, a capture FX's start, reads them and is 22 instructions longer), not the pass's.
  The static stack bound on this image, as 0.3.3 measured it: the main loop 2,372 B of its 8,192 (2,388 before:
  `fm1_main` 592, `nav_key` 100), the audio interrupt 2,256, the second core's job 1,600, the fault path 1,028,
  all as they were.
- `-fdata-sections` (196 B on the tree before the pass) is not in: fm1-base makes a unit's code from its IR without
  the `o2_cflags`, so a code-generation flag does nothing once `ir_pass` is on (worth a note upstream).
- Not on a device yet (none was used for this pass). To check before 0.3.4 goes out: a cold start (the boot now
  unpacks the RAM images: two cores, the saved project and slots as they were, no crash record), safe mode, an
  update from 0.3.3 to it and from it to itself; `tools/device_bench.sh` against 0.3.3, the song and live rows first
  (the render's code is the same, its place in the flash is not), then the `noteon` rows (a note-on makes up to a
  dozen calls it did not: about 20 cycles each); the main loop's feel on the control map and a pattern change
  (its code is built for size now). Do not recalibrate the governor from single rows (0.3.3's note).
- After a change: a build prints one line, `size_pass: N functions built for size, M maths calls moved ..`; a
  `WARNING: size_pass:` line names a unit the script could not read and passed through unchanged (the image is
  bigger, never wrong), and `app/build/size_pass.json` has the numbers a unit. Run `tools/check_size_pass.sh` and
  `tools/check_size_pass_host.sh` after a change to the script, a fm1-base bump (the compiler, `build.py`) and
  before a release. A new engine needs nothing: its render loop is kept by the rule, its note-on and control hook
  are changed if they take the note. The build id (`FM1B_BUILD`) hashes the app's sources, not `tools/`: a change to
  the script alone gives another image under the same id.

Still available (measured on 0.3.1 by the flash audit unless said, not done): the block set-up maths of the render
functions and the FX's coefficient set-up out of line (25,212 B, measured on this tree; it moves every sample loop
of those functions: needs the device bench's engine and FX rows); the FX's control-rate maths inside their sample
loops out of line (17,136 B more; the same bench); note-on and control code built for size (11,236 B; slower
note-ons); the lock-held pattern operations built for size but for the unpack and the paste (about 3,000 B,
estimated; a quantise or a DOUBLE holds the render a little longer); the platform's two fonts (10,588 B; the splash
name smaller); the parameter tables with one-byte indexes (about 13,700 B, estimated before the byte ranges took
3,776 of it); lower case out of three faces
(2,850 B); `-fdata-sections` once fm1-base passes it on (196 B); and the test voice, a dev tool (2,793 B). Done in
0.4.3: the bench and the Bluetooth diagnostics out of releases, the fonts packed, the maths' twins (above).
Still there: the unity build's `fm_exp2f` `fm_log2f` `fm_powf` (644 B, the shared copies' twins: fm1-base's touch
code calls them, so it needs an upstream change or the pass on the unity build).

**0.3.3 (the RAM pass)**, measured by `./build.sh --release 0.3.3`: image 725,144 B (-120; 12,068 B left in the app
slot); SRAM **449,632 B of 491,264 used, 41,632 B free** (33,440 above the 8 KB spare; 0.3.2: 465,452 of 475,136,
9,684 free: 31,948 B came back): RAM code 24,084 B (-56), .data + .bss 94,736 B (-5,472), pool 330,800 B (-10,300),
and the budget itself 16,128 B bigger. Nothing a player hears, sees or saves moved: the export's renderer writes the
same bytes for the seven load-test projects before and after (333 WAV and MIDI files compared), the goldens pass as
they were, no format or flash layout change. What moved:
- The main loop's stack, `main_stack = 8192` (fm1.toml; fm1-base's default 24,320): its unused 16,128 B are SRAM
  budget now (475,136 -> 491,264). The static worst on this image is 2,388 B (`fm1_main` 608 > `app_frame` 172 >
  `input` 140 > `nav_key` 96 > `core_quantize` 140 > `pattern_quantize` 1,208), and 6,400 B if the interrupts'
  nested worst (4,012: Bluetooth 548, audio 2,256, the key timer 180, the fault path 1,028) ran on it too, which they
  do not. An overflow traps (the stack limit and the guard band move with the setting): a crash record, not damage.
  How it was measured: frames and direct calls from the image's listing with fm1-base's `tools/stack_depth.py`
  parser, each call through a pointer resolved from the source (the hook tables, the engines' ops); fm1-base's own
  `stack_check = true` cannot run on this app as shipped (it wants an `ir_pass`). The device's word on it: the log
  line `groove c2 .. main N` (`plat_stack_left(PLAT_STK_MAIN)`: the bytes of the stack never touched since the
  start; `plat_stack_least_ever` is -1 in a build without `debug_stats`, which is what the 0.3.3 package printed).
  Not read on a device yet.
- The store's buffer, `APP_STORE_BOUNCE 1` (app.h): fm1-base keeps one 256-byte page, not a whole payload (`st_buf`
  3,840 -> 256 B of .bss, -3,584); a load reads its payload (12..208 B here) twice.
- Budgets at their real size (each has its compile-time fits-check): an insert's state `FXI_STATE_WORDS` 72 -> 49
  (PHASER's and SAMPLER's 196 B; 92 B x 26 slots = 2,392), the REVERB's 96 -> 62 (136), the master's 64 -> 47 (68),
  the DELAY's 48 -> 43 (20), a punch-in value in a byte (`fxp_t.v`, 128; every range is inside one, unit suite fx),
  an engine's post block `ENGINE_POST_BYTES` 576 -> 568 (ENSEMBLE's; 96 B of `MIX_MEM_BYTES`, now 100,528).
- The live locks, `seq_t.act`, as 16-bit entries (the param id over 9 bits of value, -256..255, saturating: every
  registered range is inside, unit suite params): 1,088 B.
- The block's event list handed out in place (`seq_block_view`): the due events stay at the head of the seq's queue
  for the block and are dropped before the queue is next used (`out_drop`: the next block, a MIDI note in, a clock
  in), so `core_t.ev` is a pointer, not a second list of 320 events: 3,836 B.
- The voice pool (`vpool_t` 24,248 -> 21,756 B): a kit set's right and send channels at its rate once, not once a
  group (only the group with the KITs writes them: 640 B), the span's LFO values once (each group its own tracks'
  rows: 780 B), the lowered sets' histories at the length each rate reads (16 floats at 22 kHz, 22 at 11 kHz: 528
  B), a lane cache's engine change key in bytes (`vc_lane_t.eraw`, 244 -> 228 B a lane: 544 B). A set whose track
  left the KIT while its right or sends still flushed now ends mono (it read a slot that was no longer there).
- `nav` (772 B since 0.4.0) and the screen's state `grv_scr` (696 B), main-loop only, in `PLAT_SPARE`: 13,644 B of that room
  used, 180 B left.
- The tests' insert meter (`mix_t.ins_gmin`, the host's `expect insgainN`) is not in the device build
  (`MIX_INS_METER`, core/mix.h): 48 B, `peak1_ram` (36 B of RAM code), and two to four peak passes a block on every
  track with an insert. The governor's tables were measured with those passes: its estimate of such a track is a
  touch high until the next device bench.
- A restore piece's 448-byte buffer (`xf_restore`) is a local of its one call (.bss -448).
- `core_t` 52,096 -> 41,892 B. The static stack bound, the same way, on this image: the audio interrupt's deepest
  path 2,256 B (was 2,268), the second core's job 1,600 B of 2,560 usable (was 1,612): `render_set` keeps no value
  across its calls and `grp_voices` reads the events off the core (a pointer held there cost 16 B on both).
  `tools/target_budget.sh` holds (the voice chain 3,892 against 4,020, the mix's track 477 against 495).
- On the device (2026-12-03, one FM-1, `tools/device_bench.sh` on 0.3.1, 0.3.2 and 0.3.3 in turn, the rows in
  `build/device_bench_*.txt`): 0.3.3 starts on two cores, the slots and the boot project as saved, no crash record,
  no underrun. Per mille of a core, 0.3.1 / 0.3.2 / 0.3.3: the project as it plays, the LOFI load test's pattern A
  704.6 / 681.4 / 686.3 and B 762.1 / 763.2 / 767.1, an 8-voice song 491.2 / 490.8 / 488.7 (no underrun and no
  valve mute in any); a block of eight engines' voices 441.0 / 435.8 / 435.2; the render with nothing sounding 38.1
  / 37.6 / 34.6. The second core's job used 1,472 B of its stack (1,484 before): the static bound's 12 B. Open: the
  bench's standalone pool rows rose with 0.3.2, not with this pass (the empty pool's block 9.7 -> 12.9 -> 12.9; an
  engine row with one voice +13.7 % on average with 0.3.2, then -4.5 % with 0.3.3; with four voices +4.8 %, then
  -1.9 %), though the pool's code is the same to the instruction in the 0.3.1 and 0.3.2 images, 568 B later in the
  flash; the whole render's rows above did not follow. The cause is not found: do not recalibrate the governor
  (`tools/calibrate.py`) from these engine rows until it is. The bench's micro rows moved by a cycle a pass with
  0.3.3 (`micro` is the same code 270 B later: every loop's head changed its alignment). Not measured: the main
  loop's stack room (the 0.3.3 package's log line printed -1: the call above was corrected after it was built).

Still available (measured 2026-12-03, not done): the canvas at 240 x 64 or 240 x 48 drawn in bands (26,880 / 34,560
B; the main loop waits 13-26 ms more on a whole-box redraw); the screen mirror's ring at `MRQ 2048` (2,048 B; its
row hashes at `MR_SEGW 60` are done, 0.5.2); three RAM functions back in the flash (`kit_render_classic`,
`fm2_render`, `svf_run`; with `wt_render`, gone in 0.5.2, they were 9,810 B; needs a mixed-engine device bench
first); the undo snapshot in the bank's unused tail (8,192 B); steps of 6
and 7 bytes (7,168 B); the lane cache split by kind with integer change keys (about 2,500 B more); `OSC_SINE` as a
const table (4,100 B of RAM for 4,100 B of flash); the project head's values as bytes (about 1,800 B; it would hold
every later parameter to one byte).

**Part B (2026-12-01: 12 tracks, 64 patterns, the 22-sound kit)**, measured by `./build.sh`: image **644,820 B** of
737,212 (+2,840: 92,392 B left in the app slot); SRAM **435,356 B of 475,136 used, 39,780 B free** (31,588 above the 8
KB spare; was 63,468): RAM code 22,492 B (the same), .data + .bss 77,024 B (+4,192: the mix's 4 more track buffers, 4
KB), pool 335,836 B (+19,496: two unpacked patterns 22,452 B each, +3,088 each for 4 melodic lanes; `core_t`'s seq
lanes, live arps, MIDI notes, LFOs, lane caches, lo-fi sets and 8 more insert states; `project_t` +1,060; the FX
memory's 8 more insert lines and 4 post blocks, +6,400). `project_t` 28,552 B, 88 B under the project region's room
(28,640), the flash layout unchanged; the bank stays 24 KB. `PLAT_SPARE`: the kit save's bank copy shares a union with
the bench's copy of the project's head (3,848 B now, more than the bank's 3,612: `grv_spare`), 12,040 B of the room,
about 1.8 KB left. CPU (`tools/bench.sh`, host, against the commit before): the empty machine 430 -> 617 ns a block
(0.79 -> 1.16 % of a core: the 12-track loops of the seq, the LFOs and the mix), the starter 42.3 -> 43.6 %, the
starter + FX 56.9 -> 59.0 %, all 8 tracks + FX 118.4 -> 121.9 % (one core; on two the first core's share +1-3 points).
`tests/target_budget.txt` holds (the mix's per-track loop 508 against 602: `slot_live` out of line, its inlined early
outs had laid out as backward jumps that the count took for loops). The governor's tables (`voice/cost_tables.h`,
`CT_MIX_BASE_PM`) are 0.2.0's device bench: a device bench of this build should refresh them.

**0.2.24 (no playhead lane)**, measured by `./build.sh --release 0.2.24`: image 719,252 B (-288; 17,960 B left in
the app slot): r10 found the playhead's glow block gliding in its own lane above the steps read off the beat (it
showed the render-ahead's block and the screen's pace, not the sound), so it is gone: no drawing, no 30 fps pushes of
its lane, no position worked out a frame (`screen_view_t.run`, `grv_runner`, `grv_run_move`, px_run, runx). The
step itself is the beat now: the sounding trig's bar white, an empty step outlined in glow, pushed as its two cells
on each step change. Rows 158-161 are plain background (nothing else moved). 24 goldens lost the block, nothing else
changed. SRAM **465,452 B of 475,136 used, 9,684 B free** (16 B more: the two views' run fields, its pace stamp).

**0.2.23 (wide knobs)**, measured by `./build.sh --release 0.2.23`: image 719,540 B (+6,328; 17,672 B left in the
app slot): r10 found many knobs too subtle, so 196 knobs across the drums, the synths and the modelled instruments
reach much further at their ends while each registered default renders as before, to the bit (the KIT's 141 in
note-on maths through `kit_kw`, kit_tables.c; the synths' 25 through `osc_wide`, engines/osc.h, or a PF_MS / PF_HZ
lo / hi that keeps the default's value; the modelled instruments' 30 in each engine: § Kit, § Engines, the
modelled rule). No work a sample was added (`tools/target_budget.sh` within its +10 %). A widened drum knob whose
unit would lie at its ends shows a plain % or -100..+100 (`PF_PLAIN`); the synths' re-curved knobs were % or
+/- already. Every pitch drop is held under the voice's Nyquist at its start (a widened TUNE with PITCH +24 and an
LFO at 11 kHz; test_rate.c `test_wide_edges`). The factory kits store non-default values: they moved at most
2.2 dB (meter distance), none re-voiced. SRAM **465,468 B of 475,136 used, 9,668 B free** (+32: the sections'
rounding). No storage change: ids, raw ranges and defaults are as before. `tools/knob_reach.sh` (`--hit`,
`--cmp`) measured it; the listening page is r10's.

**0.2.22 (NOTE as a p-lock)**, measured by `./build.sh --release 0.2.22`: image 713,212 B (+736; 24,000 B left in
the app slot): the TRACK group's NOTE (id 92, its definition and flags), the render moving a locked trig's chord
(`notes_move`), a step's lowest note for the knob (`pattern_low_note`, `core_lock_base`), the TUNE bank's third knob,
its scale steps and its audition (`note_audition`, ended by the next value or `nav_frame` after 250 ms), NOTE in the
SOUND page's bank list. SRAM as 0.2.21, **465,500 B of 475,136 used, 9,636 B free**: the control map's six new
bytes (the audition's note, track and time) left the total as it was (the sections' rounding). No storage change: the lock format is the same and the
base is `track_t.note`, which projects already keep (PATTERN_VERSION 5, projects version 11).

**0.2.21 (the pattern chain, program change, an engine's own envelope start)**, measured by `./build.sh --release
0.2.21`: image 712,476 B (+3,396; 24,736 B left in the app slot): the chain's run (`core_poll`, the queue, the
picks) about 0.8 KB, its bank on GLO (the knobs, their texts and messages) 0.9, its view 0.7, program change in and
out and PRG CHG 0.4, the version 10 migration and the chain's checks 0.3, an engine's start 0.25. SRAM **465,500 B
of 475,136 used, 9,636 B free** (1,444 above the 8 KB spare): +28 B: the project's chain (20 B in the pool) and the
core's eight bytes; the control map's two fit its padding, the view's fit the main box's union.

**0.2.20 (the PIANO engine, a felt upright)**, measured by `./build.sh --release 0.2.20`: image 709,080 B (+6,928;
28,132 B left in the app slot): the engine about 5.9 KB (the strike 2.1 KB, its angles 1.0, the damper, the control
hook and the render 1.1, the two passes 0.24, the mechanism's noise 0.37, the maths kept out of line 0.6, tables and
parameters 0.5), its picture and window 0.9 KB, the wiring the rest. The strike's maths is out of line on purpose
(`pn_exp2`, `pn_sqrt`, `pn_rsqrt`, `pn_sin`, `pn_decay`: fastmath's are inline, a copy a call: 9.2 KB before). SRAM
**465,472 B of 475,136 used, 9,664 B free** (1,472 above the 8 KB spare): +1,232 B: the six slots 1,200 B
(`GROOVE_PIANO_SLOTS` x `piano_slot_t`, 200 B: twelve modes of 16 B and the owner's ticket), and 32 B of .bss (the
engine's pointer to them and its three counters, rounded up).

**0.2.19 (the KIT's picture: an instrument a kind of drum)**, measured by `./build.sh --release 0.2.19`: image
702,152 B (+1,488; 35,060 B left in the app slot): about 1.1 KB of tables (40 shape lists, 670 B; the 20 kinds'
descriptors, 400 B; the 46 models' kinds, 46 B) and 0.4 KB of code (`pic_dshapes` 334 B and `pic_drum`, less the one
drum's drawing they replace). SRAM as 0.2.18, **464,240 B of 475,136 used, 10,896 B free**: no new RAM (a model's
kind rides a spare byte of the main box's values).

**0.2.18 (a key's note always ends, the amp REL on the breath and bow engines, VA GLIDE, two bells)**, measured by
`./build.sh --release 0.2.18`: image 700,664 B (+1,932; 36,548 B left in the app slot), by the listing's symbols about
0.35 KB the keys' release (and a reload's MIDI note-offs), 0.15 KB the engines' release following REL, 0.9 KB VA's
GLIDE (0.4 of it the glide's step: two exp2), 0.5 KB the two bells. SRAM **464,240 B of 475,136 used, 10,896 B
free** (2,704 above the 8 KB spare): +108 B: RAM code +76 (VA's render asks whether a glide runs), the keys that
sound (4 B), each MIDI track's channel (12 B), 16 B of the pool.

**0.2.17 (the sound pictures: BASS, STRINGS in its seven modes, CHOIR, ORGAN, WAVETABLE, the KIT)**, measured by
`./build.sh --release 0.2.17`: image 698,732 B (+8,800; 38,480 B left in the app slot): BASS 0.9 KB, STRINGS 2.3 KB
(bowed and PIZZ 1.2, the five plucked instruments 1.1), CHOIR 0.7, ORGAN 0.6, WAVETABLE 0.65, the KIT 1.4, the
shared drawing (string blur, ellipse, polygon, shape lists, fingerboard, hand) 1.25, and what carries them (the
voices' levels, the tiles' hashes and push, the kit's curve values) 2.1; the graphs' maths out of line gave 1.7 KB
back. SRAM **464,132 B of 475,136 used, 11,004 B free** (2,812 above the 8 KB spare): 16 B less than 0.2.16: the
colours are a const table now (-38 B), the picture's memory shares the LFO scope's 54 bytes (one page at a time),
its live values the scope's bytes of the view, and the 72 tile hashes (144 B) are in `PLAT_SPARE`, outside the budget.

**0.2.16 (the screen's colour system, the new step strip, the mixer's meters, motion)**, measured by `./build.sh
--release 0.2.16`: image 689,932 B (+4,592: the pages' new drawing, the partial pushes; 47,280 B left in the app
slot); SRAM **464,148 B of 475,136 used, 10,988 B free** (2,796 above the 8 KB spare): .data + .bss +160 B: the
meters' levels in the mix (48 B, `mix_t.trk_lvl`), the view's and the shown view's meters, playhead and page
colours (48 B), the screen's paces and four more colours (28 B), the peak ticks and the motion's state (32 B).

**0.2.15 (STRINGS: the bowed frames in RAM passes, five plucked instruments, STRUM)**, measured by `./build.sh
--release 0.2.15`: image 685,340 B (+3,356: the instruments' rows and bodies, STRUM, the passes; 51,872 B left in the
app slot); SRAM **463,988 B of 475,136 used, 11,148 B free** (2,956 above the 8 KB spare): RAM code +1,004 B (the
bowed passes), .data + .bss +76 B (STRUM's two chords); the STRINGS slots unchanged.

**0.2.14 (CLEAR clears what plays, MIDI out held back, CLK OFS)**, measured by `./build.sh --release 0.2.14`: image
681,984 B (the starter beat's code is no longer linked: nothing on the device calls `core_demo`); SRAM **462,904 B
of 475,136 used, 12,232 B free** (4,040 above the 8 KB spare): +616 B: MIDI out's queue (96 packets and their due
frames, 592 B of the pool, `core_mq_t`), the offset's fields, the settings record's 4 more bytes.

**0.2.13 (the admission, the debt valve, cheaper note-ons: § CPU budget "0.2.13")**, measured by `./build.sh
--release 0.2.13`: image 681,412 B; SRAM **462,288 B of 475,136 used, 12,848 B free** (4,656 above the 8 KB spare):
+396 B: each lane's note cost kept a block and its lock flag (8 B a lane, 272 B of the pool), the valve's state and
the admission's counts (`core_t`), the bench's counts of them, KEYS' four model peaks (16 B of .bss).

**0.2.12 (the sends a block behind, the faders in the legs, the render-ahead trial: § Render)**, measured by
`./build.sh --release 0.2.12`: SRAM **461,892 B of 475,136 used, 13,244 B free** (5,052 above the 8 KB spare):
fm1-base's render-ahead 2,048 B (`audio_ahead`: a block kept aside), the mix 2,248 B (the third set of send buses' two
buffers, `mix_bufs_t.sh`, 2,048 B of .bss; `mix_snd_t`; `peak2_ram`, 48 B of RAM code).

**0.2.10 (the bench's late-block and note-on rows, docs/REMOTE.md § The bench)**, measured by `./build.sh --release
0.2.10`: image 671,524 B; SRAM **457,596 B of 475,136 used, 17,540 B free** (9,348 above the 8 KB spare): .data +
.bss +320 B (the bench: a live item's worst block and late sums, its results' small counts), the pool +8 B.

**0.2.9 (round A of the CPU program, § CPU budget "0.2.9: the path")**, measured by `./build.sh --release 0.2.9`:
image 665,892 B; SRAM **457,268 B of 475,136 used, 17,868 B free** (9,676 above the 8 KB spare): RAM code +496 B
(the faders' loops at rest: `fade_mono_k_ram`, `fade_st_k_ram`, `fade_send_k_ram`), .data + .bss +208 B (the bench's
live rows: their histogram), the pool +96 B (`core_t`: the split's kept units, the governor's third ratio and sums).

**0.2.8 (the voices engine by engine, § Render)**, measured by `./build.sh --release 0.2.8`: image 660,084 B; SRAM
**456,468 B of 475,136 used, 18,668 B free** (10,476 above the 8 KB spare): the pool +1,560 B (each group's LFO
outputs a chunk, `vc_grp_t` `son` / `samt`).

**0.2.7 (the per-track profile and the diagnostic bench rows, § CPU budget)**, measured by `./build.sh --release
0.2.7`: image 658,468 B; SRAM **454,908 B of 475,136 used, 20,228 B free** (12,036 above the 8 KB spare): .data +
.bss 95,304 B (+644: the window's per-track sums, the bench's song and cache figures).

**0.2.6 (the stage profile, § CPU budget)**, measured by `./build.sh --release 0.2.6`: image 654,804 B; SRAM **453,900 B
of 475,136 used, 21,236 B free** (13,044 above the 8 KB spare): .data + .bss 94,660 B (+196: `core_prof_t`).

**0.2.5 (CPU MODE, § Render)**, measured by `./build.sh --release 0.2.5`: image 650,788 B; SRAM **453,224 B of 475,136
used, 21,912 B free** (13,720 above the 8 KB spare): .data + .bss 94,464 B (+8,192: `mix_bufs_t.st`, POWER's stash of
a block's sum, send buses and master DUCK keys; the rest the tail's block in `mix_t`).

**0.2.4 (the inserts on both cores, § Render)**, measured by `./build.sh`: image 647,072 B; SRAM **444,676 B of
475,136 used, 30,460 B free** (22,268 above the 8 KB spare): .data + .bss 86,272 B (+9,248: `mix_bufs_t.rt`, a right
buffer a track, for the kit's 2 and the shared one).

**Before part B (2026-12-01, the room for it: 12 tracks, 64 patterns, a 22-sound kit)**, measured by `./build.sh`: image
**641,980 B** of 737,212 (was 689,412: -47.4 KB; 95,232 B left in the app slot); one packed SRAM budget (fm1.toml
`ram_layout = "packed"`, fm1-base `device/app_packed.ld`): **411,668 B of 475,136 used, 63,468 B free** with 8 KB kept
spare above it (55,276 B to spend; was 40,368 free, 32,176 above the spare, on the fixed map's numbers): RAM code
22,492 B, .data + .bss 72,832 B (was 76,448), pool 316,340 B (was 335,836). What moved:
- `ram_layout = "packed"`: the fixed map's slack (.bss's 21.8 KB under its 96 KB, the RAM code's 10 KB under its 32
  KB) is the one budget's now. The second core: its misreads are a unit's (fm1-base docs/SECOND-CORE.md, felucca-bsp
  `chip/fm1_cpu1.h`: a shared-RAM word now and then read wrong under load, on some FM-1s), not an address's, and the
  job's check word with `cpu2_fallback` covers them on either map; the packed map keeps `.ram_text` (the second
  core's RAM loop, `.c1_text`) where it was, at the SRAM's start, and NOINIT, the stacks and the reserved top where
  they were. fm1-base's packed map ran on an FM-1 (boots, plays, loads, saves; not with this app): a device check of
  this build on two cores is still to do (the telemetry's cores and `plat_cpu2_bad`).
- `PLAT_SPARE` (NOINIT's room past the reset-kept records, outside the SRAM budget, zeroed at boot as .bss): the
  clipboard (`clip_buf`, 8 KB, from the pool) and the kit save's bank copy (`grv_pbank`, 3,612 B, from .bss; the bench
  keeps the project's head in it): 11,804 B of the room, 2,020 B left. The screen mirror's wire buffer (`mr_wire`) is
  fm1-base's (`device/mirror.c`): not the app's to move.
- `APP_CANVAS_PX 240 x 120` (app.h): the biggest region the UI blits is the main box, 240 x 120 (head 24, steps 48,
  knobs 48 rows; fm1-base's own screens draw in strips, its splash 240 x 64): 57,600 B, 11,520 B less pool. The host
  scenarios expect `cv_cuts` 0 (no canvas cut short) and the goldens are the same.
- `font_trim = true` (fm1.toml): each glyph stored as its lit box, the same pixels (the goldens are the same): the
  terminus set about 61.8 KB -> 21.1 KB of flash. The sound presets' tables and code went too (§ Storage: about 6
  KB with the rest of the change); the idle inserts (§ FX) cost 16 B a slot (`fxi_t`).
- Not done then: the main loop's stack was fm1-base's default 24,320 B (`main_stack`, packed only): 8,192 B since
  0.3.3 (above, with the bound that allows it). Still not done: felucca-bsp's USB audio output ring (`uo_ring`, 8 KB
  .bss, `chip/usb.c`) goes only with `usb_audio_out = false`.

Measured by the slice-4 device build (`./build.sh`, `app/build/sizes.json`): image 237,140 B of the 581,564 B app
slot (slice 2: 160,712); .data + .bss 45,060 B of 96 KB; pool 210,308 B of 344,064 (336 KB): 133,756 B free for
slice 6's delay, reverb and punch-in buffers (their need: about 110-130 KB). The FX (slice 5A, rows below) take
98,628 B, the integration's buffers about 8 KB more: the pool then holds about 317,100 B (310 KB) of 336 KB, inside
the ~320 KB line.

Slice 5B (the FX wired in) measured by `./build.sh`: image 325,152 B of the 581,564 B app slot; .data + .bss 64,804 B
of 98,304 (+15.6 KB: the mix's block buffers, `mix_bufs_t`, in .bss where there was room); **pool 310,648 B of
344,064** (the ~320 KB line holds: 33,416 B free). The FX lines are one pool block, `MIX_MEM_BYTES` = 89,616 B (18
insert slots x 512, the delay, the reverb, the punch-in capture), carved by `core_attach`; the FX states (16 track
slots, `fxm_t` with its 2, `fxd_t`, `fxr_t`, `fxp_t`) live in `core_t` (pool); the two unpacked patterns grew 256 B
each (the step-FX lane).

| Item | RAM | Where | Notes |
| --- | --- | --- | --- |
| Canvas | 56.25 KB (240 x 120 x 2) | pool (fm1-base) | 69 KB (240 x 144) until 2026-12-01 (app.h `APP_CANVAS_PX`) |
| Project (`project_t`): 12 tracks, kit sounds, settings, the bank | 43,996 B (43.0 KB) | pool | the bank is 40,000 B of it (0.3.5; 27.9 KB with the 24 KB bank up to 0.3.4) |
| Two unpacked patterns (`pattern_t` x 2: playing + queued) | 2 x 22,452 B = 43.9 KB | pool | see below (19,364 B each with 8 tracks) |
| Undo + clipboard (a packed pattern each) | 2 x 8 KB | pool (undo), `PLAT_SPARE` (clipboard) | |
| Core (`core_t`): the seq 6,180 B (its queue of 320 events x 12 B, which a block's events are read from in place; the live locks 34 lanes x 16 x 2 B), the voice pool 21,756 B (24 voices x 280 B, 34 lane caches x 228 B, 36 LFOs), the mix's states 11,552 B (the FX states below, the tail, the meters), the rest 2,404 B | 41,892 B (40.9 KB) | pool | 0.3.3 (52,096 B before it; 23.4 KB at slice 3) |
| The lo-fi rate in the pool (`vpool_t`, inside the row above): each group's left scratch (`vc_grp_t.lo`, 32 floats), the KITs' right and send channels (`lo_kit`, 5 x 32 floats, one copy), the sets' interpolator histories (`h22` 12 x 16 floats, `h11` 12 x 22, a kit slot's `x22` 2 x 5 x 16, `x11` 2 x 5 x 22), their flags (`vc_set_t` 12 x 2) | 4,336 B | pool | 2026-11-29 (§ Lo-fi rate); 0.3.3 (5,504 B before it) |
| BASS strings (`GROOVE_BASS_LINES` x `bass_line_t`, 8,428 B each: 0.5.0's BODY added 32) | 16,856 B | pool | slice 3 |
| STRINGS slots (`GROOVE_STRINGS_SLOTS` x `strings_slot_t`, 4,436 B: two 1024-sample lines of 16-bit floats) | 17,744 B | pool | slice 4 |
| BRASS slots (`GROOVE_BRASS_SLOTS` x `brass_slot_t`, 256 B) | 1,536 B | pool | slice 4 |
| PIANO slots (`GROOVE_PIANO_SLOTS` x `piano_slot_t`, 200 B: twelve modes) | 1,200 B | pool | 0.2.20 |
| The engines' sine table (`OSC_SINE`, 1025 floats, filled at boot) | 4 KB | .bss | slice 3 |
| Nav (`nav_t`, 772 B), the render's two float buffers | 0.7 KB + 2 KB | `PLAT_SPARE` (0.3.3), .bss | |
| FX: DELAY line (`FXD_MEM_BYTES`: 27,304 12-bit samples at half rate, 1.24 s, mono line, stereo taps) | 40,956 B | pool | slice 5A, `app/src/fx/` |
| FX: REVERB (`FXR_MEM_BYTES`: 100 ms pre-delay, 2 diffusers, 8 lines, 16-bit at a third of the rate) | 14,868 B | pool | slice 5A |
| FX: punch-in capture (`FXP_MEM_BYTES`: 8,192 frames of 12-bit stereo; also REVERSE's and ECHO FREEZE's) | 24,576 B | pool | slice 5A |
| FX: insert slot lines (`FXI_MEM_BYTES` 512 B x 26: 24 track slots + 2 master; CHORUS and TAPE use them) | 13,312 B | pool | slice 5A (18 slots then) |
| FX: the engines' post blocks (`ENGINE_POST_BYTES` 568 B x 12 tracks: ENSEMBLE's line, ORGAN's scanner) | 6,816 B | pool | the end of `MIX_MEM_BYTES` (100,528 B with the four rows above) |
| FX: states (24 `fxi_t` x 272 B, `fxm_t` 1,704 B with its 2 slots and the limiter's 32-frame lookahead, `fxd_t` 228 B, `fxr_t` 292 B, `fxp_t` 1,188 B) | 9,940 B | pool (in `core_t`) | 0.3.3 (32-bit sizes; `fxi_t` was 364 B); 0.3.8: the bar in `fxd_t` and `fxp_t`, 4 B each |
| FX total | 110,468 B (107.9 KB) | pool | budget ~110 KB |
| Mix block buffers (`mix_bufs_t`, 38 of 256 floats: 12 track buffers, 12 right ones (a kit track's pair, a widened track's right: 0.2.4, was 2 kit + 1 shared), the 2 stereo send buses, the third set's bus B (0.2.12); CPU MODE POWER's stash (0.2.5: a sum, 2 send buses, 2 master DUCK keys; LOW LAT: the other sets of send buses)) | 38,912 B | .bss | slice 5B (`core/mix.h`) |

The project is bigger than slice 1's
48 KB guess because all 16 (64 since 2026-12-01) patterns can't live unpacked in RAM: one unpacked pattern was 18,980 B
(22,452 B with 12 melodic lanes: 12 x 64 x 8 B + 4 notes, the rest as below) (8 melodic lanes of
64 steps x 8 B + 4 chord notes, 22 kit lanes x 64 x 8 B, a 384-entry lock pool x 4 B), so 16 would be 297 KB. So only
the playing and the queued pattern are unpacked; the others live packed in the project's bank (§ Storage, The pattern
pack: PATTERN_VERSION 8 since 0.3.6 (7 since 0.3.2, 6 since 0.3.1), an empty pattern no bytes, a busy one (11 kit lanes, 5
melodic tracks of 16 steps, 50 locks) 492 B with chords on two tracks, 420 B with single notes; 565 B at version 7,
2,098 B at version 5). The bank holds 40,000 B (0.3.5; 24,576 before): 81 times that busy pattern, so all 64
patterns can be that busy, and a pattern change that cannot be packed back says MEMORY FULL and stays on the
pattern (§ Storage, The bank at its end).

Slice 6A (storage) measured by `./build.sh`: image 253,656 B (+16.5 KB: the store code and the factory presets);
.data + .bss 49,156 B (+4 KB: a preset save's bank copy, 3,612 B); the pool unchanged (210,308 B before the FX). The
flash budget for saves is in § Storage.

The KIT's newer families (ANALOG, FM DRUM, MODAL, 2026-11-29) measured by `./build.sh`: image 615,592 B of 737,212
(+30,816 B over 0.1.8's 584,776: their loops and note-ons about 25 KB, their tables 5.6 KB, the 4 factory kits; the
note-ons' maths out of line, `kit_t60` ..., saved 23 KB against inlining it); RAM code `.ram_text` 20,156 B (+60: the
dispatch into CLASSIC's RAM loop); .data + .bss 76,368 B of 98,304 (+228: the registry's 48 keys); **pool 332,992 B
of 344,064 (11,072 B free, unchanged)**: their voices fit `ENGINE_VOICE_BYTES`. With SAT's anti-aliasing (§ FX, the
same day): image 622,600 B (114,612 B left in the app slot).

The lo-fi rate and the CPU pass (2026-11-29) measured by `./build.sh`: image 381,884 B of 581,564; .data + .bss
68,296 B of 98,304; **pool 315,992 B of 344,064 (28,072 B free)**: the rate's 4.2 KB in the voice pool and 4 B more in
each BASS, STRINGS and BRASS slot (their voice's rate). The second core's job's static worst stack 1,348 B (was 1,048:
the interpolators' work buffers) of 2,816.

Mutes and solos of kit sounds, MUTE AT, KEY VEL (2026-11-29) measured by `./build.sh`: image 420,004 B; **pool
320,816 B of 344,064 (23,248 B free)**: the seq's mute words and their copy in each of the 8 step-ring entries (168 B
with the project's 12).

The slice-2 engines (SUB, ORGAN, MALLETS, ENSEMBLE, 2026-11-29) measured by `./build.sh`: image 415,956 B of 581,564
(+34 KB: four engines, their factory sounds, the post hook); .data + .bss 68,316 B of 98,304; **pool 320,648 B of
344,064 (23,416 B free)**: the tracks' post blocks, 8 x 576 = 4,608 B at the end of `MIX_MEM_BYTES`. The voices need
nothing attached (SUB 104 B, ORGAN 128, MALLETS 120, ENSEMBLE 44: inside `ENGINE_VOICE_BYTES`).

The remote (0.1.4: telemetry, the bench, the correction, the screen mirror) measured by `./build.sh`: image 436,960 B
of 581,564; .data + .bss 75,316 B of 98,304 (+7 KB: the mirror's 4 KB ring and 1 KB of row hashes, the bench's state
about 1 KB, the answers' queue); **pool 330,688 B of 344,064 (13,376 B free)**: the mirror's row hashes and frame
buffers, about 9.8 KB (docs/REMOTE.md § The screen mirror). The bench keeps the project's head (2,692 B) in the preset
save's bank copy (idle while the bench runs: no save can start).

Live chords and arp (2026-11-29) measured by `./build.sh`: image 444,604 B of 581,564; .data + .bss 75,492 B of
98,304 (+176: the control map's chord per key); **pool 331,216 B of 344,064 (12,848 B free)**: +528 B, the seq's 8
live arps (`seq_arp_t`, 40 B each), their record ring (16 x 8 B) and the project's `project_live_t` (8 x 8 B).

The slice-3 engines (FLUTE, CHOIR, WAVETABLE, TEXTURE, 2026-11-29) measured by `./build.sh`: image 544,112 B of
581,564 (+99.5 KB; **37,452 B left in the app slot**): WAVETABLE's tables 70,464 B (`engines/wt_tables.c`, below), the
four engines' code about 26 KB, their 32 factory sounds; .data + .bss 75,508 B of 98,304 (+16); **pool 332,968 B of
344,064 (11,096 B free)**: +1,752 B, CHOIR's 6 slots (`GROOVE_CHOIR_SLOTS` x 292 B). FLUTE (116 B), WAVETABLE (72 B)
and TEXTURE (120 B) voices fit `ENGINE_VOICE_BYTES` and need nothing attached: FLUTE is a source-filter model (no bore
line), so it costs no pool at all. The flash left is the tight budget now: the slot cannot grow past 0x92FFF while
the projects sat at 0x97000 (§ Flash budget). 0.1.6 moved them up instead (4 slots, `app_end = 0xB9000`): the app
slot is now 737,212 B.

The device CPU pass (0.1.7, § CPU budget) measured by `./build.sh`: image 579,888 B of 737,212; RAM code `.ram_text`
20,068 B of 32,768 (16,024 B the app's `.app_ram`); .data + .bss 76,004 B of 98,304; **pool 332,992 B of 344,064
(11,072 B free)**: +16 B, the voice groups' busy masks and the master's rest flags.

Backup, restore and export (0.1.6, § Export) measured by `./build.sh`: image 547,368 B of **737,212** (189,844 B left;
the transfer code about 3 KB); .data + .bss 76,004 B of 98,304 (+496: a restore piece's 448-byte buffer, the dump's and
the restore's state); **pool 332,976 B of 344,064 (11,088 B free)**: +8 B, the voice pool's export masks. No RAM
buffer for a project: a dump streams the project in RAM (or a slot's copy in place in the flash) a piece at a time
into the SysEx ring, a restore writes each piece straight into its region.

Slice 7 (two cores, `crash_history`) measured by `./build.sh --release 0.1.0`: image 334,716 B of 581,564; RAM code
`.ram_text` 4,052 B of 32,768 (fm1-base's; the app has none: § Render); .data + .bss 68,040 B of 98,304; **pool
311,116 B of 344,064** (32,948 B free). The second core's stack: fm1-base's default 2,816 B; the job's static worst
(fm1-base `tools/stack_depth.py --fn core_job`, every indirect call taken to every address-taken function) is
1,048 B. The interrupt stack's nested worst, the same way: 6,920 B of 7,936.

## Tracks

- 12 tracks (8 before 2026-12-01, part B: § RAM and flash). Each track plays an internal engine (OUT = INT) or sends MIDI out (USB + BLE) on its own channel
  (OUT = MIDI, CHAN 1-16); the MIDI engine is MIDI out by definition: picking it sets OUT = MIDI, and picking an
  internal engine on a track whose engine was MIDI sets OUT = INT (0.2.4: OUT stayed MIDI, so the default MIDI tracks
  8 and 12 stayed silent after a pick; `project_set_engine`; an internal engine's OUT = MIDI stays as set, and a load
  changes nothing). A MIDI track sends its notes and velocities,
  and for a p-locked parameter with a CC in its definition (LEVEL 7, PAN 10, DLY SEND 91, REV SEND 93, TONE 74, ...) the CC
  just before the note. A KIT on MIDI sends each sound's General MIDI percussion note (its model's).
- A MIDI track's tuning (2026-11-30): PITCH's base or lock, rounded, transposes its notes (each note-off goes to the
  note its note-on went out as, whatever PITCH does meanwhile); the rest (PITCH's fraction, the LFOs' moves on PITCH
  or FINE, FINE) goes out as pitch bend on its channel over BEND RANGE (GLO's ENGINE bank, K4 BEND RNG, 1-24 semitones, default 2:
  the common receivers' default; set it to the receiver's), just before a note when it moved and every 2 blocks
  (11.6 ms) while it moves (changes of 2 steps of 16384 and up). A KIT on MIDI keeps its drums' notes unmoved, no
  bend. A KIT of SIZE 22 sends all 22 sounds' General MIDI notes (each its model's).
- The TRS jack is MIDI in only (the FM-1 has no MIDI out jack).
- The default project: 1 KIT, 2 BASS, 3 KEYS, 4 VA, 5 FM2, 6 STRINGS, 7 BRASS, 8 MIDI (channel 8), 9 ORGAN, 10 MALLETS,
  11 TEXTURE, 12 MIDI (channel 12): tracks 9-12 without steps, VOL 62 like the starter's quieter tracks (headroom for
  all twelve; `project_new_tracks`). A project saved by an older firmware (8 tracks) gets the same tracks 9-12, empty
  (§ Projects). Since 0.2.14 that is the whole project a user meets: every pattern empty (r10: "no starter content,
  projects should be empty"; a first start, NEW, CLEAR on the slot in use, the fallback from a bad slot:
  `grv_empty`, app.c). The factory kits are presets and stay. Until then pattern 1 (A1) was a
  lo-fi starter (`core_demo`), which the tests and tools keep (the unit fixtures, the host scenarios' `demo`
  command, `tools/render.c --starter`); the device never calls it: a boom-bap beat on the kit (the last 8th an open hat, choked by the next closed one),
  a bass line, minor-ninth chords on the keys; a lead (VA), bells (FM2), a pad (STRINGS) and stabs (BRASS) wait
  muted on tracks 4-7 (HOME + white 4-7). The keys and the pad play at 22 kHz (§ Lo-fi rate: RATE 22K, CLEAN by the
  project's GRIT; a touch darker, about two thirds of their voices' CPU). The mix leaves headroom for all seven at once; the FX are light: a little
  reverb on the keys, the bells and the pad, a delay on the lead (and a touch on the bells), the master's glue COMP
  and LIMITER at their defaults, the reverb's DECAY a shorter 38.
- Engines sit behind the contract in `engines/engine.h` (note_on with a parameter getter that applies locks and
  LFOs, note_off, render; an optional control hook per tick), chosen at `engine_ops()`. Slice 2's test voice
  (`engines/testvoice.c`) is left for an unknown engine id only.

## Parameters

Every sound parameter is addressed by a one-byte id (`app/src/seq/params.h`): p-locks, LFO destinations, MIDI CCs
and the knobs name parameters by id only, so the sequencer never knows what one does.

| Ids | Group | Table chosen by |
| --- | --- | --- |
| 0-15 | ENGINE | the track's engine |
| 16-23, 24-31, 32-39 | FILTER, FILTER ENV, AMP ENV | one table each |
| 40-47, 48-55, 56-63 | LFO 1, 2, 3 | one table each |
| 64-71, 72-79 | INSERT 1, 2 | the slot's FX type (its first id) |
| 80-87 | MIXER: LEVEL PAN DLY SEND REV SEND (+4 spare; VOL, SEND A, SEND B on the screen until 0.3.11: the ids are `PID_VOL` .. `PID_SEND_B` still) | one table |
| 88-111 | TRACK: RATE GRIT (§ Lo-fi rate), PITCH FINE (90, 91), NOTE (92), PITCH ENV's AMOUNT ATTACK DECAY CURVE (93-96, 0.3.13: § Per-track voice chain), STRUM's TIME MODE SHAPE HUMAN TAPER (97-101, 0.4.2: § Strum), 102-111 spare for later per-track parameters | one table |
| 112-119 | DRUM: a kit sound's model parameters 1-8 | the sound's drum model |
| 120, 125-127 | DRUM: its parameters 9-12 (0.4.0: `pid_drum`; the FX family's models register them, nothing there for the others) | the sound's drum model |
| 121-124 | KIT: LEVEL PAN DLY SEND REV SEND | one table |

TRACK's PITCH (-24..+24 semitones, 0) and FINE (-100..+100 cents, 0) tune every engine on top of its own tuning
(2026-11-30: SEL's last bank, TUNE; a KIT's are on its KIT bank since 0.3.11; lockable, LFO-able): the pool hands their sum to the engine as
`engine_note_t.pitch` (§ Engines), a KIT's sounds all together on top of each one's TUNE, a MIDI track as transposition
and bend (§ Tracks). An LFO on PITCH moves it unrounded (DEPTH 1: +-0.48 semitones, a wide vibrato); on FINE, DEPTH 10
is +-20 cents. No CC (a MIDI track bends instead).

TRACK's NOTE (0.2.22, id 92; 0..127, shown as a note name, MIDI 60 = C4) is a trig's note as a p-lock: a lock moves
the step's notes (§ Sequencer). Its base is the track's note (`track_t.note`, what a newly tapped step gets):
`project_base` / `project_set_base` read and write that, so there is one copy (`track_t.p[92]` is never used and
stays 0; `reset_range` skips it, a new track's note is its own, not a registered default). Flags `PF_NOMOD` (not an
LFO destination: `core_dest_ok`; PITCH is the one to modulate) and `PF_INKEY` (a detent goes to the next note of the
project's scale, chromatic with SCALE OFF: `scale_move`). No CC. The one special case outside the registry: a held
step's knob starts from that step's own lowest note, not the base (`core_lock_base`).

**A kit sound's MODEL is not a parameter (0.4.0).** Until 0.4.0 it was id 120, never lockable (`PF_NOLOCK`). A
lock keeps 7 bits of id and only 125-127 were spare, so to give a model twelve parameters MODEL left the id space:
it is a field of the sound (`ks_model`), named `KP_MODEL` (130, past the registry's 128 and the note-on's two
questions) where the old calls still ask for it (`project_base`, `project_set_base`, `seq_value`, the voice's `get`,
`params_def` for the MODEL list's definition): no lock and no LFO can name it. Parameters 9-12 took 120 and the three
spare ids; LEVEL, PAN and the sends kept 121-124, so **no lock and no LFO destination moved** and nothing is remapped
on load. `params_group` answers DRUM for 120 and 125-127.

Ids 0-111 are a track's (`track_t.p`), 112-127 each kit sound's own (`ksound_t`: `ks_get` / `ks_set`). A definition (`param_def_t`)
holds the name (6 characters), the raw range and default (within -4096..4095: a lock keeps 13 bits since 2026-12-01,
14 before, the lane took the bit for 12 tracks' 34 lanes; every registered range is -100..127 today, `test_tracks12.c`
checks them all), how it shows
(INT, %, +/-, pan, a list, a note, ms, Hz, semitones, on/off), a curve for the physical value (linear, exponential,
square, between lo and hi), the CC a MIDI track sends, and NOLOCK.

How a later slice adds its parameters (nothing else changes: the pages show them, locks and CCs reach them):

1. Write a `static const param_def_t` table for the group, in id order.
2. Register it at boot from the module's register function (called by `core_register_params`, `core/core.c`):
   `params_register(PG_FILTER, 0, FILTER_PARAMS, 6)`; for a keyed group, once per key:
   `params_register(PG_ENGINE, ENG_BASS, BASS_PARAMS, 12)`, `params_register(PG_DRUM, DRUM_KICK, KICK_PARAMS, 8)`,
   `params_register(PG_INS1, FX_COMP, COMP_PARAMS, 7)` (and `PG_INS2`).
3. In the voice, read each value at note-on through `engine_note_t.get(ctx, id)` (the locked value on a locked trig),
   or per block with `seq_value(seq, track, lane, id)` for a continuous one.

A new project takes every registered default (`project_defaults`); a new engine or drum model resets its own ids.

## Sequencer

- Up to 64 steps per track, with its own length (1-64) per track: odd lengths and polymeter work. Each track counts
  its own loops (pattern step / its length): A:B and FIRST read that count.
- **RESET (0.3.2): a track's own restart point** (`ptrack_t.reset`, per pattern per track like LEN and SWING; OFF, the
  default, or 1-128: `PTRACK_RESET_MAX`, 64 until 0.3.13. A LEN stays 1-64. The byte and its place in the pack are
  as they were, so the format is unchanged; a RESET past 64 is one 0.3.12 and older refuse to read: they open that
  pattern empty). A RESET longer than LEN x the step's length plays whole passes and cuts the last short: LEN 48,
  RESET 80 plays steps 1-48, then 1-32, then starts over; with LEN 64 at 1x a RESET of 128 is two whole passes, the
  same as OFF. OFF: the track runs free as above. RESET N: the track goes back to its step 1 every N pattern
  steps, whatever its length: LEN 3, RESET 16 plays 1 2 3 1 2 3 1 2 3 1 2 3 1 2 3 1, then 1 again on pattern step 17
  (a 3-step figure that lines up with the bar every bar); LEN 16, RESET 6 plays steps 1-6 only. The pattern step counts
  from the pattern's start: PLAY, or a queued pattern taking over (`seq_t.pnext`), so the windows run from there and a
  RESET longer than the pattern keeps counting while the pattern repeats. One helper places a track for the render,
  the playhead, live record and the screen (`pattern.h` `ptrack_step`: two divides a track a step, the old cost);
  every lane of a KIT follows its track's RESET, and the trigs, locks, micro-timing, ratchets and arps are the step's
  where it is. Conditions: each start at step 1 is a new pass, whether the length or the reset brought it there
  (a window of N steps holds ceil(N / LEN) passes, the last cut short): FIRST is the pattern's first pass only, A:B
  counts on across the windows (LEN 3, RESET 8, 1:2 on step 1: pattern steps 1 7 12 17 23 ..). The renderer's loop
  rule takes RESET as the track's length (§ Export).
- **SCOPE (0.3.2, `project_t.scope`, GLO's TRACK bank K4): TRACK (the default) or ALL.** TRACK: LEN, RESET and HOME's
  DOUBLE act on the selected track. ALL: LEN and RESET set every track to the selected track's new value (a turn of
  one detent from 16 makes every track 17), DOUBLE doubles every track of 32 steps or fewer (the old DOUBLE); the
  knobs' labels say ALL LEN / ALL RST. Saved with the project; a project from before loads with TRACK. Why: DOUBLE
  doubled every track, and HOME's LEN knob never named a track, so a DOUBLE then a LEN turn read as "every track
  changes" (the 0.3.1 report; the lengths themselves were always per track).
- **SPEED (0.3.8): a track's own step rate** (`ptrack_t.speed`, per pattern per track like LEN, RESET and SWING;
  GLO's TRACK bank K3 since 0.3.11, beside LEN and RESET; the TIME bank's K1 before). Seven values, in the knob's order 1/8x 1/4x 1/2x 3/4x 1x 3/2x 2x; 1x is the default and every
  older pattern's. A 2x track plays 32nd-note steps, 1/2x 8ths, 3/2x triplet 16ths, 3/4x dotted 16ths. The stored
  ids are 0 = 1x, then 1/8x 1/4x 1/2x 3/4x 3/2x 2x (`SPD_*`, append only).
  - **The model.** Pattern time counts in ticks of 1/24 of a 16th from the pattern's start (`seq_t.pnext` x 24). A
    track's step lasts 24 / speed ticks (`SPD_TICKS`: 2x 12, 3/2x 16, 1x 24, 3/4x 32, 1/2x 48, 1/4x 96, 1/8x 192: all
    whole), so where a track is stays a pure function of pattern time: `ptrack_at` (pattern.h) gives the step, the
    pass and the ticks into the step for the render, the playhead, live record and the screen; `ptrack_step` is the
    same on a 16th's first tick (at 1x the old two divides; another speed one more). RESET still counts 16ths of the
    pattern from its start: a window of RESET x 24 ticks holds the track's steps from its step 1, the last cut short.
  - **What scales with the speed**: everything measured in the track's steps. A step's note length, its
    micro-timing (1/24 of ITS step), its ratchets and its arp are spread over the track's step (`fire` gets the
    track's frames a step); live record lands a note on the track's own step and quantises on QUANT's grid in the
    track's own steps; the playhead, the keys' lights and `seq_track_step` follow the track (a 2x playhead moves
    twice a 16th: the seq publishes the pattern step and the frames into it). Swing: on the track's own off-steps,
    the odd points of its speed grid counted on the global tick (the grid's parity at the pattern's start is the
    global 16th's, so at 1x it is the old swing to the frame), delayed by the swing share of ITS step.
  - **What stays on the 16th grid**: the live arp's RATE, the LFOs' and FX's synced rates, the click, MIDI clock,
    RESET, the step-FX lane.
  - **Timing in the render.** A 16th is still processed half a 16th ahead. A faster track fires its one or two
    steps that start inside the 16th at their tick. A slower track's step can be pulled half of ITS step early by
    micro-timing, which is more than the look-ahead, so its step is processed as many ticks early as that takes
    (`SPD_EARLY`: half its step less half a 16th; 1/2x a 16th early, 1/8x 3.5), judged with the mutes as they will
    stand on its own 16th (a NEXT BAR mute asked later than that misses the slow track's first step of the bar). At
    the pattern's end a slow track's steps past it wait when a pattern is queued (they are the next pattern's) and
    run on when none is: a pattern queued after that point takes over one pass later (`seq_t.edge`; 1x-only
    patterns never see it). The first steps of a pattern taking over (and of PLAY) are processed on its first 16th:
    there a slow track's step can be at most half a 16th early.
  - **The pattern's end** (a queued pattern, the chain, MUTE AT PATTERN: `pattern_master_len`): the longest track
    in time, LEN x 24 / speed ticks, made up to a whole 16th. It can pass 64 (LEN 64 at 1/8x: 512); the step-FX
    lane is 64 steps and wraps inside it (`pattern_sfx_step`).
  - **A change while playing**: the track is where it would be at the new speed, no restart; the notes sounding
    keep their note-offs (already queued), so nothing hangs.
  - **SCOPE ALL**: a SPEED turn sets every track to the selected track's new speed (the label says ALL SPD).
- **Time signature (0.3.8), per pattern** (`pattern_t.beats`, `pattern_t.unit`; GLO's KEY+TIME bank since 0.3.11, the TIME bank's K2 and K3 before: K3 BEATS 1-16, K4
  UNIT 4 8 16; 4/4 the default and every older pattern's). A step stays a 16th; a bar is BEATS x 16 / UNIT steps
  (`pattern_bar`, 64 at most: 16/4), a beat 16 / UNIT steps (`pattern_beat`: /4 every 4 steps, /8 every 2, /16 every
  step). Bars count from the pattern's start. The bar drives:
  - the click (one a beat, accented on the bar's first), the count-in (COUNT-IN bars of the pattern about to
    play, its beats on the screen), MUTE AT NEXT BAR (§ Live record, § Mutes);
  - the step strip's marks (§ UI): every beat, a stronger mark where a bar starts, placed by the track's speed;
  - the synced rates named in bars, which follow the playing pattern's bar: an LFO's SYNC 8 / 4 / 2 / 1 BAR,
    PHASER's 4 / 2 / 1 BAR, GATE / TREM's 1 BAR, the DELAY's 1 BAR, the punch-ins' BAR times (TAPE STOP, BACKSPIN,
    SPIN-UP, PITCH DROP's sweep, RISER, JET) and the sweeps over a bar (ROLL's RISE and FADE, the RING punch-in's and
    the RING insert's SWEEP, GATE's RANDOM draw). Note values (1/2, 1/4, 1/8T ...) stay what they are and GATE's
    pattern stays 16 steps. The bar reaches them where the tempo does, a block or a control tick at a time
    (`seq_bar`; `fxi_clock`, `fxd_bar`, `fxp_bar`; the tail's stash carries it with its tempo): at 4/4 the factor is
    exactly 1;
  - the export's loop rule and its MIDI file (§ Export).
  - **Step pages stay 16 steps** on the white keys in every signature.
  - **Changing it** (`core_set_sig`, an undo snapshot first): a track whose LEN is a whole number of bars of the
    old signature keeps that many bars in the new one (4/4 -> 3/4: 16 -> 12, 32 -> 24; past 64, the most whole bars
    that fit); a LEN that was not whole bars is left alone; RESET converts the same way, up to its own 128 (`sig_convert_max`). Steps past the new length
    keep their data. HOME's UNDO brings the old signature and lengths back.
  - **An empty pattern** (never written: no bytes in the bank) takes the signature of the pattern it was picked
    from (`sig_inherit`: a pick while stopped, a queued pick, the chain's hand-over). A signature alone does not
    make a pattern written: an otherwise empty pattern still goes back to the bank as no bytes. CLEAR PATTERN keeps
    the signature, as it keeps the lengths, speeds and swings.
- 64 patterns per project (16 before 2026-12-01), in four banks of 16: PRESETS turns 1-64, shown A1-A16, B1-B16,
  C1-C16, D1-D16 (`project_pattern_name`; the header, the toasts). One packed bank holds them (24 KB then, 40,000 B
  since 0.3.5):
  a pattern never written is 0 bytes (an empty pattern: `pattern_unpack`'s), so 64 empty ones cost nothing and a bank
  that is full says MEMORY FULL as before. Copy / paste of a pattern works across all 64. Live chaining: the next pattern is queued and starts at the end of the current one (the
  pattern's end: every `longest track length` steps). While stopped a pick is at once. Without a queue
  the tracks run on freely (polymeter keeps evolving).
- **The chain (0.2.21): song mode as pattern chaining** (`project_chain_t`: up to 16 entries, each a pattern, and
  CHAIN on / off; `core.c` `core_poll`). With CHAIN on, PLAY starts at the first entry (picked at once, whatever
  PRESETS showed) and every entry hands over at its pattern's end, the last to the first again. Every hand-over is
  the live queue's own: the main loop unpacks the next entry's pattern into the spare slot and the render takes it
  at the end of the one playing, so the lengths rule (the longest track), the mutes waiting on PATTERN, the
  count-in and an EXT clock's steps are exactly a queued pattern's. The next entry is queued once the entry's
  first step is out (queued before step 0 it would take over on it). The pattern playing goes to the bank when the
  next is queued (0.3.6): with no room for it the chain waits on it, says MEMORY FULL once and tries again a pass
  later (§ Storage, The bank at its end). A pattern twice in a row is not queued (the
  playing copy holds the edits made while it plays: a second copy from the bank would lose them): the render
  counts the pattern's ends (`seq_t.ends`) and the chain moves to the next entry on one. The main loop works a
  step behind the render's look-ahead at most; a pattern shorter than the main loop's frame can repeat once more.
  - A pattern picked by hand while it runs (PRESETS, a program change in) plays next, and the chain goes on from
    its place in the list (the first after the entry that played, round the end); taken back before the end, the
    chain's own next is queued again. A pattern the chain does not hold plays and stays: the chain pauses
    (`CORE_CHAIN_PAUSED`; CHAIN PAUSED on the screen, PAUSED in the bank) until one it holds is picked. PRESETS
    counts from the pattern picked by hand or playing (`core_picked`), never from the chain's own queued next.
  - CHAIN turned on while playing joins at the pattern playing's place (not in the list: paused); turned off, or
    a stop, lets go and takes the chain's own queued pattern back (the one playing stays). With an EXT clock the
    clock's start is the render's: PLAY has set the first entry, and a start that comes without PLAY joins at the
    pattern selected. An edit while it runs re-arms from the list as it is (`core_chain_changed`). An empty
    chain that is on does nothing.
  - Editing (GLO's CHAIN bank, a section of its own before DEVICE: § Controls): K1 CHAIN, K2 LENGTH (a detent right: the pattern on PRESETS
    joins the end; left: the last entry goes; a quick turn left empties it), K3 ENTRY (an entry; STEP until 0.3.11), K4 PATTERN (that
    entry's pattern). Each edit is a toast and a line for the screen reader (CHAIN ON / OFF, CHAIN ADD A2, CHAIN
    REMOVE A4, CHAIN EMPTY, CHAIN FULL).
  - Not in the export: the renderer makes a folder a pattern (it turns the chain off as it loads). The chain as
    one song would be a new pass (its own length rule, MIDI file and stems across hand-overs): not done.
- **Program change (0.2.21)**, PRG CHG on GLO's MIDI bank (K4; the REC bank's K4 until 0.3.11): OFF (default), IN, OUT, BOTH; the device's
  (`settings_t.prg`), not the project's. IN: a program change 0-63 on any channel (the FM-1 has no receive
  channel: notes in are any channel too) picks pattern A1-D16 as PRESETS does, queued while playing, at once
  while stopped; above 63 it is ignored. The render takes it (`core_midi_in`), the main loop picks
  (`core_take_pc`, `nav_frame`). OUT: when the pattern playing changes (a pick while stopped, a hand-over by
  hand or by the chain; never a pattern that follows itself) its program change goes out on channel 16
  (`CORE_PRG_CHAN`: no track's own channel, a new track's is 1-12, so a synth a MIDI track plays never has its
  patch changed by a pattern), through the MIDI hold like every MIDI out: with the pattern's first step (the
  render sends it on that step's event, from the slot that took over: `pc_pat`), not when the main loop learns of
  it. A pattern a program change in asked for is not sent back (`pc_quiet`), and one that does not change the
  pattern sends nothing: no echo loop. OFF is the default so that a DAW's stray program changes cannot switch
  patterns unasked.
- Pattern double: duplicates the content to 2x the length (64 at most).
- Mutes and solos of tracks and of a kit's sounds, landing at once, on the next bar or at the pattern's start
  (§ Mutes).
- P-locks on every parameter (engine, filter, envelopes, LFOs, FX sends and inserts, mixer, the track's RATE GRIT
  PITCH FINE and, since 0.2.22, NOTE: below), stored as a sparse lock
  pool (step, param, value entries shared by the pattern), not a full per-step parameter copy. An entry is 32 bits:
  lane 6 (34 lanes: 12 melodic, 2 x 11 kit), step 6, parameter id 7, value 13 (`seq/pattern.h` LOCK_MAKE; PATTERN_VERSION
  5, 2026-12-01: 5 and 14 before, read by `pattern_unpack`).
- Swing: global (50-75 %) and per track (GLB: the global, or its own 50-75 %), on the off-beat 16ths of the
  global grid (so an odd-length track keeps the groove's swing); a track at another SPEED swings on its own
  off-steps (above). Micro-timing per step: a nudge in 1/24ths of the track's step, up to half a step either way.
- **SWING TYPE (0.5.3, shared spec § 1)**: the swing's shape, the project's (`project_lofi_t.swtype`, `SWT_*`: the old
  spare byte of the lo-fi globals, in the sound set) and each track's own (`track_t.swtype`: 0 GLB, the project's,
  else 1 + `SWT_*`; the track's old spare byte, in the set: per pattern like the swing amounts). A template is a table
  of tick offsets a 16th (24 ticks a 16th) at full amount; the swing AMOUNT (the track's own, else the project's)
  scales it: 50 % none, 75 % the table (`swt_ticks` x (swing - 50) / 25). Micro-timing still adds on top. STRAIGHT
  is the swing as it always was (the default: every older project, the same frames to the float: `process_step`
  keeps its expression). The others count the 16th from the pattern's start (a beat's or bar's shape stays on the
  pattern's beats; STRAIGHT counts the global 16th as before):

  | TYPE | period (16ths) | ticks at 75 % | feel |
  |---|---|---|---|
  | STRAIGHT | 2 | 0 +12 | the off-beat 16ths up to half a step late (today's) |
  | 16 SHUF | 4 | 0 +10 +2 +14 | a rolling 16th shuffle: both off 16ths late, the beat's last the most |
  | 8 SHUF | 4 | 0 +12 +24 +12 | the 8ths swing: the "and" up to a 16th late, the 16ths between follow |
  | TRIPLET | 4 | 0 +8 +16 +8 | toward the triplet grid: at 75 % the beat is 0, 1/3, 2/3 (and the last 16th on 5/6) |
  | LAZY | 8 | 0 -2 -4 -2 +8 -2 -4 -2 | late snare (beats 2 and 4), early hats (the off-beats a little ahead) |
  | DRUNK | 32 | a fixed seeded table, -5..+6 | small offsets on every step, the same every loop |

  A track at another SPEED counts its own steps from the pattern's start, the ticks scaled by its step's length.
  An early offset never pulls a trig more than half its step before its grid time (the look-ahead: `seq_t.tmin`).
  The live arp's grid follows the same shape (seq.c `arp_swing`: the template's points, the places between
  stretched). GATE's SWING and live record's grid keep the STRAIGHT shape (the amount only). GLO's FEEL bank: TYPE
  (the project's), TRK TYPE (the selected track's: GLB or its own), LOCK (below); TYPE is dimmed when no track would
  hear it (every track with GLB at 50 %, or on its own type), TRK TYPE while the track's swing is 50 %.
- Probability (%) per step, and conditions: A:B cycles (B 2-8), FILL / NOT FILL, FIRST / NOT FIRST, PRE / NOT PRE,
  LAST / NOT LAST (0.5.3, appended: ids `COND_LAST` 42, `COND_NLAST` 43, after 8:8 on the knob). A step with both
  plays when both pass. PRE / NOT PRE read the last judged result on the same lane (a step with a probability or
  another condition); they are not judged themselves. The dice are a xorshift seeded from the project at every start,
  so a run repeats exactly. FILL is a latch (HOME + black 8).
- **LAST / NOT LAST (0.5.3)**: LAST is true on the pattern's final pass before it changes: a pattern queued (picked
  while playing, a program change in), or the chain's next entry being another pattern. With nothing queued and the
  chain off (or a chain of one pattern, or the next entry the same pattern again: it follows itself), LAST never
  fires and NOT LAST always does. It is the pattern's pass, not the track's: a 4-step track plays LAST on all four
  of its repeats in a 16-step pattern's last pass. The render reads a queue at once (a pattern picked halfway through
  a pass makes LAST true from the next step on); the chain arms its next entry only after the pass's first step is
  out, so the main loop also tells the render beforehand whether the pass about to start ends in a change
  (`seq_t.last_arm`, latched at each pass's start into `last_pass`: `core_poll` when it arms an entry, `core_play`
  for the first). (r10.groove has no SONG mode: the chain is the song.)
- **LOCK (0.5.3, per track)** freezes the outcomes of the track's dice: PROB rolls, the step arp's RANDOM and WALK,
  STRUM's RANDOM and HUMAN throws, and the live arp's RANDOM and WALK, so a happy accident repeats every loop of
  the track. Stored in the set (`track_t.lock`, the track's other old spare byte; its seed in the track words 110
  and 111, `PID_LSEED`, never a registered parameter: `project_clamp` keeps them), so it is saved with the project
  and per pattern like the sounds. How: the dice stay the one xorshift (an unlocked track draws exactly as before:
  every render hash holds). At each loop start of a track the render notes the dice's state (`seq_t.lk_cap`).
  Turning LOCK on (`core_set_lock`) takes the state noted at the start of the loop playing as the seed; from the
  track's next loop start its own copy of the dice restarts from that seed every loop and steps on every draw any
  track makes, as the dice did in the loop it was taken from, and the track takes its draws from the copy. So the
  loop that was playing repeats exactly whenever the draws around it repeat (the track is the only one rolling, or
  every rolling track loops with it and the others' outcomes do not change how many draws they make); otherwise the
  locked loop is a fixed loop from the same seed, still the same every loop. Stopped, it takes the last loop heard
  (before anything played, the first loop's). Off rolls fresh again at once. The live arp's draws on a locked track
  come from the seed, restarted at each loop start and each run's first note. On GLO's FEEL bank, K3.
- **More arp modes (0.5.3)**, appended to both arps' modes (`ARP_CONVERGE` .. `ARP_WALK`, 6-10; the step arp's mode
  takes bit 6 of `step_t.arp` as its fourth bit: `ARP_MODE`, `ARP_MAKE`; older bytes never set it): CONVERGE the
  outside notes inward (low, high, second, second from the top ..), DIVERGE the middle outward (CONVERGE backwards),
  PINKY the top note between every other note (1 T 2 T 3 T ..), THUMB the bottom note between every other note
  (B 2 B 3 B 4 ..), WALK a random walk of one place up or down a note (from the bottom; an end turns back; the
  dice, so LOCK freezes it). Names on the box: CONV DIVG PINKY THUMB WALK.
- Ratchets 1-8 per step, evenly in the step, with a velocity ramp (-100..+100 %: the last hit's velocity relative to
  the first; each hit 3/4 of its slot at most).
- A chord per step (up to 6 notes since 0.4.2, `GROOVE_CHORD`; 4 before) and an arp per step (mode UP DOWN UPDOWN RANDOM ORDER, rate 1 1.5 2 3 4 6 8 notes
  a step: 1.5 is 3 notes in 2 steps, a live 1/16T recorded; stored as index 6, the knob's order puts it second) that
  plays the chord's notes in turn for the step's length (a note that starts inside the length plays: a default 0.75
  step at x4 is 3 notes; before 2026-11-29 a float rounding dropped the third). An arp step ignores the ratchet.
- Per step: accent (+20 velocity on MIDI, louder on the voices), velocity, note length (1/8 step to 16 steps).
- **ACCENT and SLIDE on melodic steps (0.5.6, shared spec § 4).** EDIT's third bank ACCENT+SLIDE (K1 ACCENT, K2
  SLIDE) applies to melodic and MIDI tracks. Kits used to show a blank bank here. Since 1.0 they skip it and
  go straight from PROB to GEN. Drum ACCENT stays on K1 of the first bank. ACCENT is `SF_ACCENT`
  as it always was: ACID louder with a sharper sweep that stacks; the engines that had an accent of their own keep it
  (BASS BRASS STRINGS SUB KEYS MALLETS PIANO VA FM2 ENSEMBLE: louder or brighter); ORGAN FLUTE CHOIR TEXTURE HORN,
  which had none, hear it as +20 velocity (`pool.c` `ACC_VEL_ENGINES`: a 0.5.1-0.5.5 GEN 3 ACCENT on those five is now
  heard); MIDI sends +20. SLIDE is `SF_SLIDE` (0x40, a flags bit never set before: the pack writes the flags byte
  whole). A SLIDE step's last note holds into the lane's next trig (`seq.c` `slide_end`: one step past it at most,
  the fallback when that trig does not play), its note-off marked (`SEQ_OFF_SLIDE`); the next trig that plays takes
  it over (`slide_into`): a held note of a pitch it plays again is tied (no second note-on, its note-off ends the
  held one), any other is let go one frame after its note-on, so a gliding voice (ACID LEGATO, SUB LEGATO, FLUTE
  LEGATO, BASS and VA with GLIDE) slides from the held one with no new attack and every other engine plays legato
  with no gap; on MIDI out the same order (the receiver's legato). An arp step ties nothing; a ratchet's last hit
  slides. The GLIDE time is the engine's (ACID 60 ms at its start).
- P-locks apply from their trig until the lane's next trig. On a KIT track a lock lives on the sound's lane, so a
  lock of a track parameter (VOL, a filter) acts on that sound's voices only.
- **NOTE locks** (0.2.22, melodic and MIDI tracks; EDIT's first knob since 0.3.11, SEL's TUNE bank K3 before: § Controls): a lock of NOTE (id 92) plays the trig on
  that note. A chord step (live record, a recorded arp: up to 6 notes) moves whole: its lowest note becomes the
  lock's and the others keep their intervals, each clamped into 0..127 (`notes_move`, `seq.c` `fire`); its arp and
  ratchets play the moved chord. The step's stored notes stay as they are (SAVE + turn gives them back). It is the
  trig's only: the render moves the notes and holds no lock for it (not an `EV_LOCK`). A PITCH lock stacks on top
  (NOTE picks the note, PITCH transposes it); a MIDI track sends the locked note, its note-off to it. Glow, SAVE +
  turn, copy / paste, QUANTIZE, undo and live record's knob locks are every lock's. A KIT has no NOTE (its drums
  have PITCH).
- Live record (REC, § Live record below): a played note lands where it was played in the track's loop, moved toward
  the QUANT grid by STRENGTH; notes on the same step in one pass build a chord; the note's held time is its length.
  Knob moves on a parameter page while recording are written as p-locks on the steps with a trig the turn passes
  (0.3.11, § Live record: never on a step without one, never a new trig). MIDI notes in record
  the same way.
- **GEN (EDIT's last three banks; `seq/gen.c`, `nav.c` `turn_gen`, `core_gen`): tools that rewrite the selected lane at
  once.** The lane: the track's, or on a KIT the selected sound's own, over steps 1 .. the track's LEN (never the
  playing position). A turn is heard at once as a preview, kept only when COMMITted (below); afterwards they are
  ordinary steps: nothing of a tool is stored, no format changed (the values are this boot's only; GEN 1's and MOVE's
  readouts start from their defaults with each visit). Every GEN knob writes when turned:
  - **GEN 1 RHYTHM: one fill, TYPE's** (0.5.1, r10: "a pick one type situation"; until then EUCLID, EVERY and DENSITY
    were three fills on three knobs, and turning one after another wiped the last). K1 **TYPE** EUCLID / EVERY /
    RANDOM / MAP / BREAK (a picklist since 0.5.4; a plain knob of three before); K2-K4 follow it in place, each type
    with its own values for the visit: on EUCLID, EVERY and RANDOM K2 the type's amount, K3 its own **ROTATE**, K4
    **SEED**, live on RANDOM only (dimmed, turning nothing, on EUCLID and EVERY). Any of them, TYPE too, writes the
    type's fill with its values at once. **EUCLID**: K2 **HITS** 0 .. LEN
    (default 5) spread evenly, running-sum form: step i (from 0) is a trig when (i x hits) mod LEN < hits, so the
    first is on step 1 (E(3,8): 1 4 7); K3 **ROTATE** 0 .. LEN-1 (step s plays what step s - ROTATE would).
    **EVERY**: K2 **EVERY** (a picklist: 2 3 4 6 8 16, default 4) a trig every N steps from step 1; K3 its own
    **ROTATE**: EVERY 8 + ROTATE 4 is the backbeat, 5 and 13. **RANDOM**: K2 **DENSITY** 0-100 % (default 50): step s
    is a trig when hash(SEED, i) mod 100 < DENSITY (i = s - ROTATE, wrapping: its ROTATE turns the roll), so for one
    SEED turning it up only adds steps; K4 **SEED** 1-99, the roll (turning it rolls again at the DENSITY on show;
    MUTATE rolls with it too).
    **MAP** (0.5.4, an X/Y drum density map; shared spec § 2): K2 **X** and K3 **Y** 0-100 walk a 5 x 5 grid of nodes
    (one each 25), each node a bar of three parts, KICK SNARE HATS, a weight 0-255 a 32nd; between nodes the four
    around mix bilinearly. K4 **DENSITY** 0-100 % is the selected sound's part's own (three values, default 50 %):
    a 16th is a hit when its weight is over 255 - DENSITY (0 %: nothing; 100 %: every step the map has), its 32nd
    after it when that one is (written half a step late, MICRO +12), and a weight over 192 writes an ACCENT. The map
    is one bar of 16ths: a longer lane repeats it, a shorter one takes its first steps. MAP and BREAK write each hit's
    MICRO (and ACCENT or velocity) as theirs; a rest keeps its data. The node tables are const flash (2,400 B,
    `seq/gen_map.c`, ported from a GPL-3.0-or-later pattern generator: NOTICE). No CHAOS or SEED (r10's GEN is
    "extremely small and fast", four knobs a bank): GEN 2's MUTATE is its seeded variation. **BREAK** (0.5.4, a
    hip-hop break generator): K2 **STYLE** (a picklist) BOOM (boom-bap: the backbeat on 2 and 4, syncopated kicks),
    LAZY (the snare and hats behind the beat), HALF (half time: the snare on 3), BREAK (the classic breakbeat's kicks
    and snares), SHUFFLE (16th hats and ghosts pushed toward the triplet); K3 **BUSY** 0-100 % (default 30) the extra
    kicks and hats, K4 **GHOST** 0-100 % (default 30) the ghost snares. Each style is a table of weighted candidates a
    part a 16th (`seq/gen.c` BRK: 9 its core, always; 1-8 heard at BUSY or GHOST x weight / 8 by a fixed roll a step,
    so turning up only adds hits, and a longer lane's bars differ a little) with velocities (kicks 120 / 70-112, the
    backbeat 118, ghosts 28-56, hats by their place) and each style's MICRO; the rule: a kick never on the style's
    backbeat snare. No SEED knob (the same room): the roll is fixed, MUTATE varies it. **Lanes**: on a KIT each part
    writes the first sound of its kind (`core_gen_parts`: kind by the model's General MIDI note, `gen_part`: a kick;
    a snare before a clap before a rim; a closed hat before a pedal or open one, then shakers, a tambourine, a cabasa,
    a ride), but the selected sound takes its own kind's part, and a sound of no kind (toms, congas, bells, effects)
    takes HATS: select a sound to point a part at it. On a melodic lane MAP and BREAK write its one lane as the KICK
    part (a bass line on the kick's rhythm). Switching TYPE away from MAP or BREAK rewrites the selected lane only;
    UNDO or leaving takes the whole preview back, all three lanes.
  - **GEN 2 MOVE** (relative: what a detent does). **SHIFT** moves the lane a step later or earlier inside LEN,
    wrapping; **REVERSE** mirrors it inside LEN; notes, velocities, flags and p-locks travel with their steps.
    **INVERT** makes trigs rests and rests trigs. **MUTATE** a small variation, seeded by GEN 1's SEED and a count: two
    random steps, a trig and a rest change places (the trig with its data), else the first flips. SHIFT and MUTATE act
    once a detent, REVERSE and INVERT once a turn of an odd count. The readouts: SHIFT's net steps this visit, REVERSE and
    INVERT ON / OFF, MUTATE's count.
  - **GEN 3 HATS** (a KIT). K1 **STRONG** and K2 **SOFT** alternate on steps 1, 3, 5, 7 and so on. Each sets
    velocity from 1 to 127, starting at 100 and 70. K3 **GHOST** sets the intervening steps to rests (OFF, the
    default) or hits at velocity 1 to 127. Turn any of these three to write the rhythm on the selected sound only.
    The cycle starts at step 1, stops at LEN and keeps each step's other edits. The grid shows velocity by height.
    K4 **ACCENT** still works independently on the current hits. These values carry over between visits this boot.
  - **GEN 3 NOTES** (a melodic track). K1 **TYPE** (0.5.4) RANDOM / LOOP / LEARN, a plain knob, RANDOM again each visit; K2-K4
    follow it. **RANDOM**: K2 **RANDOM**, K3 **RANGE**, K4 **ACCENT** (until 0.5.4 K1-K3, K4 blank). K2 **RANDOM** 1-99 (NOTES until 0.5.1: renamed so it is plain where notes are randomized), a
    roll: each trig's note from the project's KEY + SCALE (OFF: the major scale on KEY, as KEYS SCALE), degree
    hash(RANDOM, i) mod (the scale's degrees x RANGE) up from the lane's lowest note (found at the visit's first roll,
    so rolls do not climb; the track's note when no trig has one), snapped into the scale; only trigs change, a chord
    keeps its shape (its lowest note goes there), a NOTE lock follows. K3 **RANGE** 1-4 octaves (rolls RANDOM's value
    again over the new range). K4 **ACCENT** OFF, 2 .. 16 (a number, not a picklist): every Nth note from the lane's
    first trig (a chord is one note) gets the accent, the others lose it; OFF clears the lane's.
    **LOOP** (0.5.4, a shift-register melody): K2 **LENGTH** 2-16 (default 8), K3 **CHANGE** 0-50 % (default 0), K4
    **SEED** 1-99. A 16-bit register starts from SEED's hash and goes round LENGTH 16 times unchanged (so its history
    is the loop's own); then a step at a time its low byte picks the trig's degree, 0-255 over the scale's degrees x
    RANGE from the base note as RANDOM's (RANGE: GEN 3's, set on RANDOM's view; no room for a fourth knob), and the
    register moves along: its LENGTH-th bit comes round, flipped at CHANGE % (0 %: a locked loop repeating every
    LENGTH steps; 50 %: each bit a coin). The steps run on rests too, so the loop keeps the grid; only trigs change
    (the rhythm is GEN 1's), a chord keeps its shape, a NOTE lock follows. CHANGE acts over the lane: a lane longer
    than LENGTH is the loop's passes evolving; another SEED is a new loop. **LEARN** (0.5.4, a first-order chain): K2
    **SEED** 1-99 (LOOP's value: one SEED for both), K3 K4 blank. The line it learns is the lane as the preview found
    it (each step's lowest note, `gen_t.src`, taken at the preview's first write: after a COMMIT the committed lane):
    a hit / rest chain (the counts of each step's next, round the lane's end) and each note's followers (the next
    note after each place it is played, round the end). A new line of the same LEN: hit or rest by the chain, a hit's
    note one of the last note's followers by the roll (the first any note of the line), so every note and every move
    is one the lane had; it writes trigs, a step turned off keeping its data. With under 3 notes in the lane it plays
    LOOP with LOOP's values and says UNDER 3 NOTES / LOOP INSTEAD.
  - A trig a tool turns off keeps its step's data and locks, as a tapped-off step does; a trig turned on gets back what
    its step held, and a step never used is a plain one (default velocity and length, the track's note on a melodic
    lane, as a tap's). So EUCLID down and up, INVERT twice, REVERSE twice give the lane back as it was. The hash is a
    few multiply-xorshift rounds of (seed, step): no table, the same roll every time.
  - **Preview, then COMMIT** (0.5.1, r10: "you should be able to commit the sequencer, so you can change things
    without worrying about messing with the settings accidentally"). The first GEN turn takes an UNDO mark: its
    snapshot is the preview's base (`core_t.gen_pend`). If the pattern exceeds the undo buffer, the turn leaves
    the pattern unchanged and shows TOO BIG / NO PREVIEW. The lane plays and shows the preview; the title says
    PREVIEW: SAVE = COMMIT and SAVE blinks. **A tap of SAVE on a GEN bank COMMITs it** (COMMITTED; the project is not
    saved): the committed lane is the next base, the knobs' values stay, and the next turn marks again, so one UNDO
    takes back one commit (until that next turn: one level of undo). With nothing pending SAVE is the project's as
    ever; SAVE + turn too. **Leaving with a preview pending puts the pattern back as it was before it** (UNDO's
    snapshot: steps, notes, locks; NOT COMMITTED / GEN UNDONE): another page or the STEP banks, another track or
    sound, the picker (`nav_frame`); a pattern picked or a queued one taking over goes back too (`core_pick_pattern`,
    `core_poll`: the pattern leaves as it was before the preview, silently). The three GEN banks are one visit. Any
    other edit's mark (a step tapped, live record, HOME's COPY PASTE DOUBLE CLEAR QUANTIZE, an edit from the
    browser's editor, which also clears it on every POKE) keeps the preview, committed, so nothing done by hand is
    lost; UNDO with one pending takes the preview back. A project load, RESET ALL or a change of engine drop the
    snapshot: the preview stays as it is.
  - **Cost**: 2,488 B of the app slot at first (`gen_run` about 1 KB, `turn_gen` about 300 B, the knob strip, the
    lane's picture and the tables the rest), the same after 0.5.1's one-fill GEN 1, and 336 B more for the preview
    and COMMIT and RANDOM's ROTATE: image 705,584 B (31,628 B left); 36 B of SRAM (14,136 B free: the knobs' state, a
    static of nav.c's, and `gen_pend`), no render work. 0.5.4's MAP BREAK LOOP LEARN: 4,884 B of the app slot, the node
    tables 2,400 B of it (image 638,324 B, 98,888 B left); 80 B of SRAM (23,100 B free: the new values and LEARN's
    line of 64 notes in the same static), no render work.
    The new lane is made on the main loop outside the render lock (built for size by the flash pass), then written
    back under the lock in one copy with its locks (`gen_put`, `pattern_lock_move`, which QUANTIZE now shares): the
    render never sees half a lane. The lane's image is 960 B of the main loop's stack (`core_gen`).
- Tap tempo; copy / paste of a step, a page (all of a track's lanes) or a pattern; one level of undo (the last edit
  gesture of the pattern: a tap, a knob turn while steps are held, a paste, a double, a clear of a track or of the
  whole pattern, a visit to the GEN banks; sound edits are not
  undone); pattern double (every track up to 32 steps doubles, longer ones stay).
- In-key mode for melodic tracks: a scale (MAJOR MINOR DORIAN PHRYGIAN MIXOLYDIAN HARMONIC MINOR, minor and major
  pentatonic, BLUES) and a root per project. The keys snap to the scale (a key between two scale notes plays the
  lower); NOTE (a step's NOTE lock, the track's note) moves along the scale. MIDI in is not snapped.
- **KEYS** (GLO's PERFORM bank, K4, `project_perf_t.keys`, project-wide, 2026-12-01): PIANO (the keys as above) or
  SCALE: on a melodic track in play mode the 16 white keys play the project's scale in order (`live.c`
  `live_scale_key`): white 1 the root in octave 3 (the lowest root at or above C3, MIDI 48), each next key the next
  degree (a 7-note scale: 2 octaves + 2 notes; a pentatonic: 3 octaves + 1); with SCALE OFF (chromatic) the major
  scale on the root. OCT- / OCT+ shift octaves as before; the black keys are silent (and dark). The live chord (IN
  KEY and SHAPES), the live arp, KEY VEL and live record take the mapped note (a recording is the note heard). A
  KIT's keys, MIDI in and step entry are as before. Unit-tested (`test_live.c` `scale_keys`), host:
  `tests/host/keys_scale.txt`.
- MIDI clock (GLOBAL CLOCK): INT runs on its own and, with CLK OUT on, sends clock (24 ppqn), start and stop to USB
  and BLE; EXT follows clock in from USB, BLE or the TRS jack (start, stop, continue; a step every 6 clocks, the
  tempo measured from them; PLAY waits for the clock). MIDI notes in (any channel) play the selected track.
  **CLK OFS** (0.2.14; GLO MIDI K4, the device's setting, `settings_t.clk_ofs`, -50 .. +50 ms, saved once stopped
  like CPU MODE; `core_t.clk_ofs`) trims the FM-1 against its sync partner. INT (the FM-1 leads): its MIDI out
  against its own sound, + later, - earlier as far as MIDI out is held back (5.8 ms with render-ahead, nothing
  without: § Render "MIDI out held back"). EXT (the FM-1 follows): its steps against the clock in
  (`seq_t.ext_ofs`): the step boundary a clock gives is taken that far after or before the clock, and the steps
  after it are placed from the boundary at the measured tempo as they always were (`seq_block`), so earlier costs
  no more guessing than no offset (the reach from the last clock is shorter). Limits of earlier: half a step at
  most (a trig's micro-timing may pull it another half); the first step after Start sounds on its clock (none came
  before it); on the very first clocks after power-on (no tempo measured yet) the second step does too; a sudden
  tempo jump takes two or three steps to settle with or without an offset (an early offset places a step a little
  sooner, on a little less of the new tempo: unit suite `midihold`: a 25 % jump's first step 19.6 ms out against
  14.7). As a follower the FM-1's sound is 14.5 ms after the clock on average (11.6 to 17.4: the clock waits up to
  a block, 5.8 ms, for the render that reads it, and the block is heard two blocks after its render starts):
  **CLK OFS -15 cancels it**.
- Timing: the sequencer (`app/src/seq/seq.c`) processes each grid step half a step ahead (micro-timing can pull a
  trig that early) and queues its events (notes, note-offs at their lengths, ratchet hits, arp notes, locks, clock
  ticks) at absolute frames; each render block hands out the ones inside it with their frame offsets, and the voices
  render up to each event's frame. Tempo changes keep the phase of the step in progress.
- Timing: the transport counts 16ths in samples inside the render and reports every step boundary as a frame offset
  in the block (`app/src/seq/transport.c`), so triggers, swing and micro-timing land on exact frames. Tempo changes
  keep the phase of the step in progress.

### Live record

- **Count-in.** PLAY from stopped with REC armed (`core_play` reads `seq.rec`, which nav keeps in step with its REC)
  asks the transport for `req_pre` = COUNT-IN bars x the bar's steps of the pattern about to play (`pattern_bar`:
  16 in 4/4, 12 in 3/4, 14 in 7/8; with CHAIN on, its first entry's) with the start. The seq
  puts step 0 that many steps ahead (`seq.next`), queues the count-in's clicks on its beats and publishes
  `counting` and `cnt_at` (the downbeat's frame) until step 0's EV_STEP is handed out. MIDI clock out's START goes
  with step 0. With an EXT clock there is no count-in (PLAY waits for the clock; `req_pre` stays 0). REC pressed
  while playing punches in at once. The screen shows the beats left (`core_count_beat`, in the signature's beats)
  as a big digit over the page, the bar's beats under it (`core_count_beats`: a bar's first taller).
- **Where a note lands.** `rec_tick` (core.c) gives the time played in 1/24-step ticks of the track's loop, in the
  track's own steps (its SPEED: `ptrack_at`'s step and the ticks into it, scaled to 24 a step). During a
  count-in only its last half step (of the track's) counts: a note there is early for step 0 (a negative tick, at most 11 early);
  earlier ones are heard (live) but not recorded. Then `quant_tick` moves it STRENGTH % of the way to the nearest
  point of the grid (QUANT: OFF, 1/16, 1/8, 1/4 = every 1, 2, 4 steps; the loop's end, the next step 0, is a grid
  point too, so odd lengths snap to their downbeat; a tie goes to the earlier point), and `quant_split` makes it a
  step (wrapped at the track's length) + micro (-11..+12, a micro past +12 is the next step, early). OFF keeps the
  micro-timing as played; 1/16 at 100 % is the old QUANT ON. A note recorded behind the seq's lookahead (half a step)
  plays from the next pass (it sounded live this one).
- **QUANTIZE after the fact** (HOME + black 10, `core_quantize` under the lock hook): the same maths on the track's
  trigs already there (every lane of a KIT; only the held steps if any), each with its step data, notes and p-locks
  (`pattern_quantize`: the lane's pool entries rewritten, then sorted again). Two on one step: the louder stays (a
  tie: the one already there) and the other goes with its locks. An undo snapshot first; again pulls closer. With
  QUANT OFF it says QUANT OFF and does nothing.
- **The click** (CLICK OFF / REC ONLY / ALWAYS, LEVEL): EV_CLICK on every beat of the playing pattern's signature,
  counted from the pattern's start (`pattern_beat`: every 4th step in /4; pid 1 on a bar's first beat, from the
  count-in on; until 0.3.8 every 4th step from PLAY, which is the same until a pattern whose length is not whole
  beats hands over), queued by the seq while the setting says so (REC ONLY: `seq.rec`); with CLICK
  OFF the count-in is silent. `dispatch` hands it to `mix_click` only: never a voice, a MIDI message or a step.
  `click_run` adds a sine blip (a rotating phasor, 2 kHz accented / 1 kHz, a ~55 ms decay, LEVEL squared) to the
  output after the master chain and its meter: no FX, no limiter. Fixed state in `mix_t`, nothing allocated; it runs
  only while sounding (tens of ms a beat), so its cost is not benched.
- **The settings** live in the project (saved with the song, beside QUANT): `project_t.quant` (QG_*) and
  `project_rec_t` (STRENGTH, COUNT-IN, CLICK, LEVEL), GLO's TEMPO bank (CLICK, LEVEL, COUNT-IN) and GROOVE bank (QUANT,
  STRENGTH) since 0.3.11; the REC and CLICK banks before.
- **REC and the keys** (0.3.11). Arming REC turns the keys into play keys (REC ON / PLAY KEYS): what REC records is what
  the hands play, with no SEQ press first. REC off puts back the mode it took them from, unless SEQ was pressed
  while it was armed (`nav_t.rec_flip`). A key held over the change ends there (`live_off`), as over SEQ's press.
- **REC's locks** (0.3.11; § Controls): REC lit while playing, a parameter's knob writes a lock on each step with a
  trig the turn passes (`nav.c` `turn_rec`). Never on a step without a trig, and never a new trig: `fire` reads a
  step's locks only when its trig plays, for every parameter (the track's mix and inserts included), so such a lock
  could not be heard. One turn is one sweep (it continues from the value it reached); REC LOCK and the name once a
  turn; NO NOTES / NOTHING TO LOCK on a lane with no trig.

### Mutes

- **What there is.** Each track's mute (HOME + white 1-12) and solo (the SOLO page, HOME + OCT-: white 1-12), and each
  kit's sounds' mutes and solos (the SOUNDS page, HOME + OCT+: black 1-11 mute, white 1-11 solo; a SIZE 22 kit's
  section B, sounds 12-22, one more OCT+ on). A soloed track plays with the other soloed ones
  only; inside a kit a soloed sound plays with the kit's other soloed sounds only (any solo there: only those). A track
  mute or solo outside the kit still decides whether the kit plays at all.
- **What a mute does.** A muted (or un-soloed) track or sound fires no trigs from the sequencer: no notes, no locks,
  no condition judged; its ringing notes ring out, and since it fires nothing it chokes nothing. The keys still play
  it (play mode, step entry's audition) and MIDI in too, so a muted sound can be edited; live record of a muted sound
  records it (the steps go in, silent until unmuted: the lane's own playback is what the mute stops).
- **MUTE AT** (GLO's PERFORM bank, K1, `project_perf_t.mute_tm`): NOW, NEXT BAR (pattern step % the bar's steps ==
  0, `pattern_bar`: 16 in 4/4; bars count from the pattern's step 0, so after a pattern change from its start), PATTERN (pattern step % the master length ==
  0: the longest track looping, the step a queued pattern takes over on). It covers all of them: tracks' and sounds',
  mutes and solos. Hold SEQ with HOME while tapping: the opposite for that tap (NOW: waits for the pattern's start;
  NEXT BAR, PATTERN: at once). HOME + SEQ changes nothing else (SEQ's step-mode flip waits for SEQ without HOME; a SEQ
  pressed before HOME has its flip put back by the first mute tapped while it is held). While stopped every change is
  at once. A change waiting blinks its key (8 frames lit, 8 dark: `nav_t.tick`, the LEDs have no blink of their own);
  the HOME and SOUNDS pages outline it in glow and say AT NEXT BAR / AT PATTERN (glow while one waits). Tapped again
  before it lands, it is cancelled.
- **MUTES** (0.3.9, r10's ask; GLO's PERFORM bank, K2 (0.3.9 and 0.3.10: a MUTE bank's), `project_t.mutes`: `MM_PROJECT` / `MM_PATTERN`): PROJECT, the
  default and what every project from before loads as: one set of mutes for the whole project, as above. PATTERN:
  each pattern has its own track mutes and its own kit sounds' mutes (`pattern_t.mute`, `kmute[2]`, by kit slot);
  the playing pattern's are the ones that play. The solos (the tracks' and the kit sounds') are the project's in
  both.
  - A tap edits the playing pattern's mutes, at MUTE AT as ever: the pattern's word is what was asked (`want`),
    written with the tap, as the project's is at a save.
  - Another pattern taking over (a queued one at its start, a chain's step) brings its own: they land on its first
    step before that step's trigs are judged (`seq.c mutes_take`, where an `at_pat` change lands), and `shown`
    follows with that step. A pick while stopped, a load: at once. An empty pattern has nothing muted: it does not
    take the mutes of the pattern left (unlike the time signature).
  - A tap still waiting when another pattern takes over lands on top of that pattern's mutes on its first step,
    with the value it asked for, and is stored with that pattern; the pattern left keeps the mutes it ended with
    (the tap never sounded there).
  - Who writes what: the render never writes `want` (the main loop's). On the takeover it loads `on` from the new
    pattern (the waiting bits on top), keeps what the pattern left sounded with (`mleft`) and counts `mtake`;
    until the main loop has answered (`mseen`: core.c `mutes_sync`, each `core_poll` and before every tap: `want`
    and the new pattern's words made `on`, the old pattern's made `mleft`, the timing bits dropped) the render
    judges those three words by `on` alone, so the stale `want` of the pattern before is never landed.
  - Switching PROJECT -> PATTERN: the mutes on now become the playing pattern's; every other pattern has what is
    stored with it (nothing, in a project that never used PATTERN). PATTERN -> PROJECT: the mutes on now stay as the
    project's set. In PROJECT the patterns' stored mutes are ignored and never written by a tap; they survive load,
    save, copy and repack and are back when MUTES is switched to PATTERN again.
  - CLEAR PATTERN clears the pattern's mutes (PATTERN: unmuted at once); a pattern copied and pasted brings its
    mutes. UNDO is the pattern's and leaves the mutes as they are, but an UNDO that puts a whole pattern back
    (after CLEAR PATTERN, after a pattern's paste: `core_t.undo_whole`) puts its mutes back with it.
  - A pattern that holds nothing but mutes is still no bytes in the bank (`pattern_blank`, like one holding only
    a time signature): an empty pattern's mutes go when it is left.
  - While MUTES is PATTERN the HOME layer's MUTE page and the SOUNDS page name the pattern whose mutes they show,
    before their title's text and in its style: "A1 MUTE 1-12", "A1 TRACK 1" (the playing pattern's name, as the
    header writes it; it follows a queued pattern taking over: the name is in the page's view, so the page
    redraws). The MUTE AT line at the right is as in PROJECT, and in PROJECT both pages are 0.3.8's to the pixel.
    The SOLO page is never tagged: solos are the project's. (A PAT word before the MUTE AT line was tried and
    dropped before release: "PAT AT NEXT BAR" read as one phrase.) The longest title, "D16 TRACK 12 B", ends at x
    142; AT NEXT BAR starts at 164.
- **How it lands** (`seq/seq.h`): six 16-bit words (`SM_*`: tracks' mutes, solos (12 bits), each kit slot's sounds'
  mutes, solos (11 bits)). A SIZE 22 kit's sounds 12-22 are its other slot's word's (the slot they live in), and its
  solos are both words together: a solo in either section leaves only the soloed ones of both. The main loop writes `want` and, per bit, `at_bar` / `at_pat` (the timing first, then the change); the render
  owns `on`: at each block start a bit in neither lands (all of them while stopped), and `process_step` lands the
  waiting ones on their boundary step before that step's trigs are judged, so the change is heard from the boundary's
  frame (micro-timing and swing as for any trig of that step). `shown` (what plays, for the LEDs and the screen) is
  published with each step's EV_STEP. A cancel flips `want` back. Unit-tested (`test_mutes.c`): odd lengths, the exact
  frames of the bar and the pattern's start, the cancel, SEQ, kit solos, live notes of a muted sound.
- **Saved** like the track mutes, in the project: `project_t.mute` / `solo` (16 bits since version 10) and `project_perf_t.kmute` / `ksolo` (by kit
  slot: they stay with the slot, as its sounds and lanes do), what was asked (`want`). Not undone (UNDO is the
  pattern's), as before. MUTES (0.3.9) is `project_t.mutes`, the byte that was spare after SCOPE (the project's size
  stays); a pattern's own mutes are in its pack, only when it has any (§ The pattern pack: 5 to 9 bytes). With
  MUTES PATTERN the project's words hold the set on at the save, and a load plays the playing pattern's.
- **KEY VEL** (PERFORM K3; one knob since 0.3.11: PLAYED, the keys' own touch, then 1-127; ON / FIXED and a LEVEL knob beside it before, the two stored fields still under it): a number plays the FM-1's own keys at
  that velocity: live play, live record, a kit's audition (`nav_key`). MIDI in keeps its velocity; step entry's taps stay at
  127.

### Live chords and arp

- **What.** Play mode's keys on a melodic track (SEQ off) play the track's live chord and run its live arp. Per track,
  in the project (`project_live_t`, `seq/project.h`): CHORD, NOTES, VOICING, INVERT, ARP (OFF ON LATCH), MODE, RATE,
  OCTAVES, GATE; the ARP page's LIVE CHORD and LIVE ARP banks (§ Controls). A KIT ignores them; MIDI in plays single
  notes as before (no chord, no arp: a later slice could route it through the same path).
- **The chord** (`seq/live.c` `live_chord`, the main loop's): OFF the note; IN KEY stacks the project's scale in thirds
  from the key (scale degrees, so every key of the scale gives its diatonic chord); a pentatonic or BLUES stacks in
  its seven-note parent (minor pentatonic and blues: the minor scale; major pentatonic: the major), so a key still
  makes a triad; with no scale (OFF, chromatic) IN KEY stacks the major scale on the key itself (the major family on
  every key). SHAPES are semitones over the key. **A chord is 6 notes at most** (0.4.2: `LIVE_CHORD_MAX` =
  `GROOVE_CHORD`, what a step holds; 4 until 0.4.1, when the 9ths left out their 5th), built from the root up:
  root, 3rd, 5th, 7th, 9th, then the 11th or the 13th. The table (`SHAPE`; the ids are stored, so the chords of
  0.4.2 are appended after OCT and the list's order is the control map's, § Controls):

  | CHORD | notes over the key | |
  |---|---|---|
  | IN KEY: TRIAD, 7TH, 9TH | degrees 1 3 5, + 7, + 9 | 9TH has its 5th since 0.4.2 (five notes) |
  | IN KEY: 11TH | 1 3 5 7 9 11 | where the third is major and the 11th perfect (they rub a minor ninth apart: the scale's I and V) the 3rd is left out: 1 5 7 9 11 |
  | IN KEY: 13TH | 1 3 5 7 9 13 | the 11th left out |
  | MAJ, MIN, SUS2, SUS4, POWER, OCT | 0 4 7; 0 3 7; 0 2 7; 0 5 7; 0 7 12; 0 12 | as before |
  | 6, MIN6 | 0 4 7 9; 0 3 7 9 | new |
  | MAJ7, MIN7, DOM7 | 0 4 7 11; 0 3 7 10; 0 4 7 10 | as before |
  | ADD9, MIN ADD9 | 0 4 7 14; 0 3 7 14 | new (no 7th) |
  | MAJ9, MIN9, DOM9 | 0 4 7 11 14; 0 3 7 10 14; 0 4 7 10 14 | MIN9 has its 5th since 0.4.2; MAJ9 and DOM9 new |
  | DOM11 | 0 7 10 14 17 | no 3rd (the usual voicing: the 11th would rub against it) |
  | MIN11 | 0 3 7 10 14 17 | all six: the minor third sits well under the 11th |
  | MAJ13, DOM13, MIN13 | 0 4 7 11 14 21; 0 4 7 10 14 21; 0 3 7 10 14 21 | no 11th (the usual voicing) |

  **NOTES** 1-6 (0.4.2; default 6, all) keeps the chord's first notes in that order, before it is turned: NOTES 3 of
  any chord is its triad, NOTES 1 the root (a bass line on a chord track). It lives in the high bits of
  `project_live_t.voicing` as the notes left out (0: all six, what every older project holds; `live_notes`), so the
  struct and the default sound set are the bytes they were. Then INVERT +n moves the lowest note up an octave n
  times, -n the highest down; then VOICING: SPREAD the 2nd, 4th and 6th from the bottom up an octave (open), DROP the
  second from the top down an octave (drop-2). Notes past MIDI's range fold by octaves; repeats go (an inverted OCT
  is one note). What is recorded is what was heard: a step holds the six. Several keys: each its own chord; the
  engine's voice cap is the limit (§ Voices: six on every chord engine but STRINGS' four and BASS' two; past it a
  chord takes its own oldest voices, the pool's usual stealing).
- **The keys** (nav.c `play_live`): a key's chord is worked out at its press and kept per key (`key_chord`, with
  whether it went to the arp), so its release lets go of exactly those notes whatever changed meanwhile. Without ARP
  they go out as live notes, each with its place in the chord (`core_live_chord`: the render's next block, where the
  track's STRUM spreads them, § Strum); with ARP they go into the track's arp
  (`core_live_arp`: the live ring with `SEQ_LIVE_ARP`, a note held or let go).
- **The arp** runs in the render (seq.c `arp_run`, after the block's steps, before its events are handed out), so its
  notes are queued events at exact frames like the sequencer's. Its list (`seq_arp_t`, 8 notes at most, in the order
  played, each with a count of keys holding it and the velocity it was played at: a fixed KEY VEL gives its velocity) plays in
  MODE's order (`live_arp_pick`, the step arp's own: UP DOWN sorted, UPDOWN without repeating its ends, ORDER as
  played, RANDOM from its own xorshift so a pattern's dice still repeat), the list again an octave up for each of
  OCTAVES. A run starts when a key goes down with none held: the first note at once, then the next on the grid; a key
  added while others are held joins without a restart. GATE is the note's share of its slot (5-100 %; 100 % lets
  the note go just after the next one starts: legato for a mono engine). Each note is a new strike, a one-note arp
  too: a note struck again takes over its own voice while that one rings out in its release (§ Voices), so a long
  release cannot pile the repeats into what sounds like one held note.
- **Its clock.** Playing: the global step grid. RATE in steps (1/4 4, 1/8 2, 1/8T 4/3, 1/16 1, 1/16T 2/3, 1/32 1/2:
  `live_rate_steps`), its points multiples of that from the start, so the triplets line up with the bar; the next
  note after a run's first is the first grid point at least half a note later. The track's swing moves the grid
  (`live_swing`): the off-beat 16ths half the swing later, as `process_step` plays them, the places between stretched
  to match (a 1/32 between swung 16ths stays between them). Stopped: its own frames at the project tempo (so it can be
  auditioned); PLAY moves it onto the grid at the next of its points, STOP back to its own clock. Decision: it runs
  stopped too, not only while playing.
- **LATCH** keeps the notes (count 0) after their keys go; the next key pressed with none held replaces them and
  starts over. ARP turned OFF stops the arp at once (its notes' note-offs are queued); LATCH turned off drops what it
  kept. A MIDI track sends the arp's notes as MIDI (dispatch, as any note).
- **Live record** (REC, playing): a chord's notes go through `core_record` as played notes (the first replaces the
  step's notes, the rest build its chord; 6 at most). The arp's notes do not: the render puts each one it plays into a
  ring (`seq_arec_t`: its place in the pattern in 1/24 steps, from its grid point (before the swing), or the frame for
  a run's first note; the note, its velocity, whether it started a run or the held notes changed), and the main loop
  (`nav_frame` -> `core_record_arps`) writes them: at 1/16 or slower each note onto its step through the live record
  maths (QUANT, STRENGTH, the count-in's last half step), length GATE's share of its slot, the step's own arp and
  ratchet cleared (playback matches); faster than a step (1/16T, 1/32) a run is one step's own arp: the run's first
  note's step (quantised) gets the held notes as its chord (6 at most, in the order played; OCTAVES fill the room left
  an octave up), MODE, rate x1.5 or x2, its length growing with the run (a new step when the run restarts, the loop
  comes round or it passes 16 steps or the track's length). The step arp restarts its order at the step and holds 6
  notes: a run with more notes or octaves than that plays back shorter.
- Unit-tested (`test_live.c`): every chord type's notes (each of the 27 ids has its row), NOTES 1-6 on each, in
  several scales, voicings and inversions, the arp's order in every mode with octaves, gate, the rates, swing on the
  grid, latch, OFF, a KIT; record (1/16 note by note, 1/32 and 1/16T as a step's arp, played back); the keys through
  the control map. Host: `tests/host/live_arp.txt`, `chord_strum.txt`.

### Strum

0.4.2. **A track setting for every engine and for a MIDI track**: a chord's notes start one after another. Five
parameters in the TRACK group (ids 97-101, `seq/params.h` `PID_STRUM`, `voice/chain.c`; lockable, not LFO
destinations), on the ARP page's STRUM bank and TAPER on its last (§ Controls). All five are 0 in every project
from before (the ids were spare and `project_clamp` kept them 0): no strum, the chord as it always played.

| | range | |
|---|---|---|
| TIME | 0-250 ms in 2 ms steps (raw 0-125: a parameter's range is a byte) | the whole chord's spread, first note to last, whatever its size; 0: together |
| MODE | UP, DOWN, ALT, RANDOM | UP low note first, DOWN high first (by pitch, whatever order the step holds them in); ALT a chord each way in turn, low first after every start; RANDOM a new order each chord |
| SHAPE | -100..+100 | 0 the gaps even; + they close up along the chord (a note's place u, 0 first to 1 last, bent toward 1 - (1 - u)^3: a rake that speeds up), - they open out (toward u^3); the first and last notes stay |
| HUMAN | 0-100 % | each note up to 10 ms off its place (never before the chord's start) and up to a quarter softer, its own two throws; works with TIME 0 (a block chord loosened) |
| TAPER | -100..+100 | - later notes softer (the last at 40 % of the chord's velocity at -100), + the first ones softer; never over the chord's velocity. MODE says which note is "later", with TIME 0 too |

- **Where** (`seq/seq.c`, the maths in `seq/live.c` `live_strum`): in the sequencer, as each note's own start frame
  and velocity, so the pool, the governor's admission, the two cores' split and a MIDI track's receiver get every
  note when it sounds. (Until 0.4.1 STRINGS alone strummed, as a wait inside the engine with every voice taken at
  the chord's frame; that reached no other engine and no MIDI track.) Output latency is unchanged: a chord's first
  note is where the chord was.
- **Step chords** (`fire`): the track's five values with the trig's own locks on top, read where the chord is queued
  (a lock is that chord's strum, not the lane's from then on). RANDOM and HUMAN take the project's dice (the
  generator probability uses), and only when one of them is on: a run repeats, and a pattern with no strum throws
  what it always threw.
- **Live chords**: a key's chord arrives as live entries that carry each note's place and the chord's size
  (`seq_live_chord`, three bits each in the live word); the drain (`seq_block_view`) gives each its frame from the
  track's live values. ALT alternates between live chords and step chords alike (a bit a track).
- **The join** (0.4.3, `seq.c` `strum_join`; until 0.4.1 STRINGS' own, lost in 0.4.2): with TIME above 0, single
  notes that arrive within 30 ms of the last one (`SEQ_STRUM_JOIN`; several keys pressed together, a chord over
  MIDI in, up to six) are one chord, strummed with the track's live STRUM (MODE by pitch over the notes gathered so
  far, SHAPE, HUMAN, TAPER, ALT's turn per chord). No note waits for one that may follow: the first sounds at once,
  as played (a note alone is untouched, HUMAN and TAPER included), and each later one takes its place from the
  first one's frame, never before it arrived. Notes that arrive on one frame (one block's MIDI in) are a chord of
  that frame, ordered in full; a note still waiting in the queue moves to its new place as others join (a note-off
  of its key queued since moves with it, the 30 ms hold kept); one handed out stays where it sounded, so a chord
  that straggles in against MODE's way keeps the order it could. A key's single note joins (its live entry's place
  bits say 1, `seq_live_chord` with n 1); an audition's (`seq_live`), a key's CHORD (strummed as above), arp input
  and a KIT's lanes do not. The state is one chord (`seq_t.sj`, 36 B). TIME 0: nothing of this runs.
  **REC** records what was heard: a note within 30 ms of the last one recorded on such a track goes onto that note's
  step as part of its chord (`core_record`, `core_t.rec_at`), whatever the grid says, and the step's strum plays it
  back by the track's STRUM. A STRINGS project from before 0.4.2 whose STRUM carried over to the track's
  (`project_strum_old`) joins notes again, as it did.
- **A note-off never overtakes its note.** A step's notes all end at the step's length, but a note whose start
  comes later than that sounds for 30 ms at least (`SEQ_STRUM_HOLD`; a step shorter than that: its own length). A
  key let go inside its strum: the notes already sounding end at once, each note still waiting in the queue ends 30
  ms after it starts (`live_off_at`; a live strum's queued note-ons are marked, so a step's note of the same pitch
  queued ahead is not mistaken for the key's).
- **Ratchets**: every hit is strummed, its spread kept inside the first half of the hit (TIME as set when it is
  shorter), every note off before the next hit's same note; ALT turns with every hit (x4 with ALT is down-up-down-up).
- **Arps are not strummed**: a step's own arp and the live arp play one note at a time already. A KIT's sounds and a
  single note alone have nothing to strum.
- **STRINGS' own STRUM and DIR** (engine ids 12 and 13, 0.2.15 to 0.4.1) are gone: one control a parameter. A project
  that had a STRUM there carries it when it loads, and so does every pattern's own sound set as it is read from the
  bank (`project_strum_old`, from `project_clamp`): TIME the same ms (first string to last), MODE from DIR (its DOWN,
  low string first, is UP; its UP is DOWN; ALT is ALT), TAPER -35 (the engine softened each later string 7 %: 21 %
  at the fourth, what TAPER -35 gives the last note). A DIR with STRUM 0 never sounded and carries nothing; locks
  on the two old ids are left where they are and do nothing. The engine lost its chord tracking (`strum_join`, two
  statics, the wait in its render, `ENGINE_NOTE_TRACK`).
- Unit-tested (`test_seq.c` `strum_events`: the offsets of every MODE, SHAPE's two ends and half way, TAPER, HUMAN,
  the note-off hold on a short and a long step, ratchets, a step's lock, an arp left alone, live chords and their
  early release; `test_live.c`: through the pool on STRINGS and VA, the carry-over; `test_store.c`
  `test_projfile_v18`: a 0.4.1 file's STRINGS strum in the events). Host: `tests/host/chord_strum.txt`.

### Chord follow and the conductor

0.5.5 (shared spec § 3). A melodic track can play in another track's chords, or in a progression the pattern holds:
its written notes stay as they are, and the sequencer moves them as they play.

- **FOLLOW** (per melodic track; TRACK group id 102, `PID_FOLLOW`; not lockable, not an LFO destination): OFF (the
  default: every project from before, the id was spare and 0), T1 .. T12 (a track), COND (the pattern's
  conductor). **FIT** (id 103, `PID_FIT`): ROOT (transpose only) or TONES (then each note to the nearest tone of the
  leader's chord; a tie goes down). Both are the track's values, so each pattern's sound set has its own, like STRUM.
  Where: the ARP page's fifth bank, FOLLOW (K1 FOLLOW, a picklist that steps over the track itself and over KIT
  tracks; K2 FIT, dimmed while FOLLOW is OFF; K3 K4 blank). A KIT neither follows nor leads (its ARP page is blank).
- **The transform** (`seq/follow.c`, ported from Skiff's chord follow, GPL-3.0-only: NOTICE): a following track's
  reference is the root of its own first step's chord (its first step with a trig, from step 1; a chord's root by
  Skiff's rule: the note with a fifth above it wins, then one with a third, then a flat fifth, else the lowest; a
  single note is its own root). The leader's chord is a set of pitch classes and a root. Every note the follower's
  step plays moves by the distance from its reference root to the leader's root, the nearest way (-5 .. +6
  semitones: it never drifts by octaves); with TONES each moved note then goes to the nearest pitch class of the
  leader's chord. Notes that land together (TONES can fold two onto one) play once. It runs in `fire` after the
  step's NOTE lock and before the arp, the ratchets and the strum, so the pool, MIDI out, the sound pictures, live
  record's arp ring and the export (stems and `pattern.mid`) all get the notes as heard. FOLLOW OFF: the notes as
  written, to the bit (nothing of this runs; the render hashes of every project without FOLLOW are unchanged).
- **The leader's chord.** A track leads with the notes of the last step it played (`seq_t.lead`: after its own
  follow, so chains work: A follows B, C follows A), held while it rests; a step held on with a long LEN is that
  chord until the next trig. Until it has played a step since PLAY, its chord is its lane's last step with notes
  (the one that would have rung into the loop's start), so the first pass sounds like the others. A muted leader
  keeps the chord it had (a muted track fires nothing). On each 16th the tracks are judged leaders first (by how
  many hops each is from a track that follows nothing; the order 1..12 when no track follows anything), so on one
  step the chord comes before the note that follows it. Live keys and MIDI in play as played and do not lead
  (step chords only). A loop of follows (A follows B, B follows A) plays as written for the tracks in it.
- **COND, the conductor** (per pattern, `pattern_t.cnd`): up to 16 chords, each a root (C .. B), a chord type (the
  live chords' list without OFF: § Live chords and arp; the IN KEY types stack the project's scale on the root) and
  a length in steps (4 .. 64 in fours; a new chord gets 16). The progression loops on its own length from the
  pattern's start (pattern step % its length: it may run across the pattern's end, polymeter allowed); empty means
  off (a track on COND plays as written). A pattern taking over starts its own conductor at its own step 1. 2 bytes a
  chord (`root | (len / 4 - 1) << 4`, the type), 34 B a pattern in RAM.
  Where: GLO's **COND** bank in the SONG section, right after KEY+TIME (the project's harmony): K1 CHORD (1 .. the
  chords + 1: the one after the last is the place a new one goes), K2 ROOT (OFF, C .. B: turned up from OFF on the
  free place a chord is added, the last one's type and the project's ROOT or the last one's root; turned down to
  OFF a chord is removed and the ones after it close up), K3 TYPE (the chord picklist), K4 LEN. TYPE and LEN are
  dimmed on the free place. Its picture: the 16 places in two rows of eight as CHAIN's (each chord's root, the
  chord sounding filled with glow while playing, CHORD's outlined in the page's colour, a free place a dash), the
  chord under CHORD by name, its length and the loop's. COND's turns are undone as the box's knobs are: one UNDO takes
  back every turn since the last button press.
- **Format.** PATTERN_VERSION 13: the conductor rides in the time part (`XT_CND`, bit 4 of its byte: a count, then
  two bytes a chord), written only for a pattern that has one, so every other pattern packs to version 12's bytes
  but for the number. PROJECT_VERSION 23, the same layout: a 14 to 22 loads as it is (ids 102 and 103 were spare,
  held 0: FOLLOW OFF), older firmware refuses a 23 rather than play a following track as written.
- **The editor**: TRACK dock has FOLLOW and FIT (the ARP page's FOLLOW bank moved there); PATTERNS has a COND group
  (the GLO bank's four knobs: the pattern's bytes go as a PAT POKE, `ed_unit` gives the count a byte and each
  chord its two).
- Unit-tested (`test_follow.c`): ROOT and TONES on a chord leader and a single-note leader, FOLLOW OFF giving the
  written notes back, a leader resting (its last chord held), a chain of two, the order on one step, a COND of 3 x
  16 steps over a 16-step pattern, the pack round trip and a version 12 pattern, a v22 file loading with FOLLOW OFF,
  and the events (the export's MIDI) as heard. Host: `tests/host/follow.txt`.

## Kit track

- One engine type is KIT. A kit holds 11 sounds, one per black key. At most 2 tracks are KITs (`GROOVE_KIT_SLOTS`):
  each pattern holds 2 x 11 kit lanes, and a third kit's lanes would cost 5.6 KB per unpacked pattern. A track that
  becomes a KIT takes a free kit slot (else KIT SLOTS FULL); its sounds and lanes stay with the slot.
- **SIZE 11 / 22** (2026-12-01, r10's call): a KIT is one 11-sound kit or one 22-sound kit; SIZE is K4 of SEL's KIT bank
  (MODEL PITCH FINE SIZE since 0.3.11: the kit's own bank; `track_t.kit22`). SIZE 22 takes the other kit slot too (refused with
  KIT SLOTS FULL while another KIT holds it; and while a 22 exists no second KIT can be made, the same message):
  sounds 1-11 are section A (its own slot's), 12-22 section B (the other slot's 11 sounds and lanes, as that slot had
  them). Sound i's lane is `GROOVE_TRACKS + (slot x 11 + i) % 22` (`project_track_lane`): a section's 11 lanes are in
  a row, and a lane's kit sound is always `ks`'s flat [lane - 12], whichever track owns it, so the render, the locks
  and the sounds' parameters work on lanes as before. SIZE 11 again lets the other slot go (its sounds and lanes stay
  there, for the next KIT that takes it). Decision: no data moves on a SIZE change (a 22 on slot 2 wraps round to slot
  1 for section B).
- **The sections on the keys.** The black keys (and white 1-11 in play mode) are the selected section's sounds. Play
  mode: OCT- / OCT+ pick section A / B (an octave means nothing on a kit; OCT- lit in B, OCT+ in A). Step entry, where
  OCT- / OCT+ page the steps: both together (the second pressed while the first is held) flip the selected sound's
  section, the first one's page move undone. The section shows on the screen: the KIT page's title KIT A / KIT B with
  the sounds numbered 1-11 or 12-22, an A / B in glow before the sound's name on the step strip, a SECTION toast. The
  SOUNDS page's section: § Mutes. A kit preset (11 sounds) loads into, and SEL + SAVE saves from, the selected sound's
  section (its slot). Copy / paste of a page on a kit: the selected section's 11 lanes. DUCK's SOURCE names the kit
  sounds by slot (K1 S1 .. K2 S11): a SIZE 22 kit on slot 1 has its sounds 12-22 as K2 S1-S11.
- Each sound has its own sub-sequence (a lane) with its own steps and p-locks, sharing the track's length. Select a
  sound with its black key; the 16 white keys then show and edit that sound's steps. (Per-lane length would be cheap:
  a byte per lane and a modulo in the render; left out to keep one length per track on the screen and the keys.)
- Every kit sound picks its drum model (MODEL, a grouped picklist: more than 3 choices) from six families; a kit
  mixes them freely. The ids are stored (`drum_model_t`, engines/engine.h): each family was appended whole, so the
  list's groups follow the ids (`drum_group`), and nothing was renumbered.

| Family (ids) | Models (6 characters on the screen) | Code |
| --- | --- | --- |
| CLASSIC (0-20) | KICK SNARE CLAP C HAT O HAT SHAKER LO TOM MD TOM HI TOM CONGA BONGO COWBEL CLAVE RIM TAMB TIMBAL GUIRO CABASA TRIANG WOODBL SNAP | kit.c: six loops (swept-sine kick, membrane snare, burst clap, square hats, noise family, modal family), written new |
| ANALOG (21-33) | THUMP (sine kick: a fixed thump, RAMP's sweep, a click, NOISE, HARM, CLIP), BOOM (long kick: swell, HOLD, TICK, DIRT, DRIVE), KNOCK (second kick: downward click, damped sine, HPF), SMACK (body sine, ring-modulated wires, held SNAP), HANDS (hands' band, narrow ROOM), TOCK (pitch-led tone, held saw rim), THUD (KNOCK's model as a tom), CLANG (pulse beating a sine, a line), CLACK (sine, DUAL strike, opposite-phase SECOND), RATTLE (gated grains), TIGHT / LOOSE (six squares over noise, hold then GAP), WASH (the squares as a cymbal, a TOP band) | kit_analog.c: eight loops, sound-alike from an MIT project's published fit notes (NOTICE) |
| FM DRUM (34-39) | ZAP (FM kick, waveshaper), BEND (FM tom, low-pass), SPARK (tone + resonant-band noise snare), CHIP / GLASS (carrier modulated by a sine and by noise, resonant high-pass), SHEEN (three-operator cymbal) | kit_fm.c: a modified GPL-3.0-only port (NOTICE), sampled transients replaced by a procedural click |
| MODAL (40-45) | SKIN (two head modes stretched at the strike), SHELL (head modes over two tube modes), TAUT (head modes, RING's longer mode, wires), SEEDS (seeds ringing in a shell band), EDGE (rim modes over a head mode, a crack), BRONZE (ten partials struck afresh, GRAB) | kit_modal.c: three loops, sound-alike from the same MIT project's notes |
| FX (46-52, 0.3.12; reworked 0.4.0) | the seven sound effects, 10 to 12 knobs each: the table below | kit_fx.c: three loops (TONE, REEDS, NOISE) in passes over 16-frame segments, written new |
| CIRCUIT (53-70; 0.5.7, its hats 0.5.9) | the first kit: PUNCH (kick: a diode-rounded triangle on a sweep, a hold, a beater click, SUB), BITE (snare: two triangle shells, SNAPPY noise), SLAP (clap: spaced bursts and a room), SWOOP (tom: three partials on a sweep, a stick, SUB), STICK (rim: two resonators struck by a pulse); the second kit: PUCK (kick: a swept sine, click and impulse, soft-clipped), SNIP (snare: a bent shell, wires from two noise bands, gated), BONK (tom: a glide onto its note, a strike, noise bands); the third kit: BLOOM (kick: a bridged-T resonator whose feedback is the boom; six knobs), SHOT (snare: two bridged-T shells, gated noise; seven), CROWD (clap: quick hands, a main clap, a room), DONK (cowbell: two drifting squares through a band), PLUNK and PALM (tom and conga: one resonator circuit; seven); the hats (0.5.9): SNICK and FIZZ (the first kit's closed and open hat: its recording, mu-law in flash; six knobs), CHICK and SWISH (the third kit's closed and open hat: six Schmitt squares through the hat circuit, in shared blocks) | kit_circuit.c: one loop a model (PLUNK and PALM share one, each kit's two hats one), a modified port of three GPL-3.0 drum modules (below, NOTICE); kit_hat_smp.c the recording (tools/gen_hat_sample.py) |

- **CIRCUIT (0.5.7)** is the family of component-level drum circuits, apart from ANALOG's sound-alikes: a modified
  port of three GPL-3.0 drum modules (NOTICE carries their terms):

  9W9 by A Thousand Details - https://github.com/athousanddetails/schwung-9W9
  6W6 by A Thousand Details - https://github.com/athousanddetails/schwung-6W6
  8W8 by A Thousand Details - https://github.com/athousanddetails/schwung-8W8

  Modified by r10makesbeats; not the originals, not made or endorsed by A Thousand Details. The first and third kits
  come through fm1-x0x's C ports for this chip; the second kit's are 6W6's, around the MIT drum voices it vendors.
  Kept: the circuit models, the fitted constants, the defaults. Changed: the substrate (every coefficient from the
  voice's rate, envelopes and closed forms as per-sample recursions, the diode rounding as a fitted polynomial, tanh as
  a normalised cubic, the third kit's rails as a Pade that is linear under 0.15 of the rail, each voice in the KIT's
  104 bytes) and, so every knob is heard and nothing passes full scale: PUNCH's and SWOOP's SUB (the module's
  second-oscillator mix, an octave under; their click and stick bands stay pinned as the module pins them), SWOOP's
  STICK twice the module's and longer as it rises, STICK's NOISE ringing 8 ms past the pulse and partly around the
  resonators (its DECAY sets their Q), SLAP's and STICK's high-pass before the stage and PUCK's DC block before its
  clip, DRIVE's make-up easing as it rises (0 is clean: no saturation but each circuit's own stage), and the third
  kit's output guard (a hit over 0.7 bends into 0.95: only the knobs' far corners reach it, the defaults play under
  it). Knobs the circuits do not have are not invented: BLOOM has six (TUNE DECAY TONE ATTACK BEND DRIVE), SHOT,
  PLUNK and PALM seven; their last places are blank (`kit_params`). PUCK's ATTACK and CLICK run the module's transient
  0 .. 1.5 (its 0.945 at 63 %); under 120/127 of it ATTACK fades the hit in over up to 20 ms, as 6W6 does. BONK is
  the second kit's low-tom spec without its three quietest layers (24-40 dB under the rest) to fit the voice.
  No choke group but the hats' (below), no held model, no beat lengths; each model's General MIDI note picks its part
  for GEN's MAP and BREAK (PUNCH 36, BITE 38, SLAP 39, SWOOP 45, STICK 37, PUCK 35, SNIP 40, BONK 43, BLOOM 36, SHOT 38,
  CROWD 39, DONK 56, PLUNK 47, PALM 63; SNICK 42, FIZZ 46, CHICK 42, SWISH 46). No factory kit (a new one would move `KIT_FACTORY` and every user kit's place).
  **The gate, model by model (r10: "if it doesn't fit on r10.groove, then it doesn't fit"):** each model had to fit
  the flash (`check_size_pass`), the 8 KB SRAM spare, the target budget's rows (+10 %), the KIT's 104-byte voice
  without growing any other voice, and a voice no dearer than the dearest kit model already there plus 10 % (the
  AIRHORN, 6.7-6.9 % of a core with the chain on the host bench: 7.5 %). Fourteen fitted (image 650,576 -> 681,824 B,
  55,388 B left in the app slot; SRAM free 22,980 -> 22,740 B, the registry's 16 more keys; host bench 3.0-5.7 % a
  voice with the chain; target budget 101-399 a model). Skipped: the second kit's hats and cymbal (32 coupled sine
  partials a sample, 24 at the least their author found lossless: about 4.6 times PUNCH's instructions a frame on the
  target, about 10 % of a core a voice with the chain, and 256-512 B of state), the third kit's cymbal and hats (a
  six-square metal bank, its drift and jitter, under three and two filter banks: about 400 and 270 B of state against
  the voice's 104). The third kit's tom and conga first measured 11-14 % (the rail's tanh and a range check inside the
  resonator's loop): the Pade, its linear region and the check moved to the block's end brought them to 4.6 %.
- **The CIRCUIT hats (0.5.9, ids 67-70; r10 asked for both kits' pairs, "the 808s w/ the cheaper math").** Two pairs,
  appended (no format change: a sound's model is a byte; `DRUM_COUNT` 71 under `PARAM_KEYS` 72). All four are in
  choke group 1 with every family's hats (`DRUM_CHOKE`): one kit has one hi-hat, the closed hat cuts the open one
  (and any hat cuts the others, as the existing hats do; the pool's 5 ms choke fade). No factory kit (it would move
  every user kit's place).
  - **SNICK and FIZZ** (the first kit's closed and open hat). The module's hats are a recording, not a circuit (its
    sampled cymbals, ER-99's, as 9W9 ships them): `assets/hat/hh.wav` (20,250 frames, 44.1 kHz, 24-bit) is checked in
    with its source and terms (`assets/hat/README.txt`), and `tools/gen_hat_sample.py` writes `engines/kit_hat_smp.c`
    / `.h` (checked in; `tools/test.sh` runs its `--check`): 8-bit mu-law (G.711), 37.4 dB under the signal, as
    fm1-x0x stores it but decoded by the expansion's few integer steps (`kc_mu`) in place of its 512 B table; its first
    17,408 frames (395 ms), the last 1,024 faded out from -36 dB (what follows is under -38 dB: those 2,842 B are the
    room a dev build needs, below), and a 100-window peak table (int8 eighths of log2, 100 B) for the level. The voice
    (in the KIT's 104 B) reads it on a 16.16 step, one sample a frame at the full rate at TUNE 0 as the modules play it
    (no interpolation there: the default open hat matches fm1-x0x's render within 0.06 dB in every third-octave
    1-20 kHz), linear between samples elsewhere, under the module's envelope (an exponential to -100 dB over DECAY).
    Six knobs: TUNE (-24 .. +24 st), DECAY (SNICK 10-500 ms, default 70: the module's 110 was told apart from FIZZ's
    450 too little once their levels are made up; FIZZ 20 ms-2 s, default 450), TONE (under 50 % a 1.5 kHz low-pass
    mixed in, over it the lows under 5 kHz taken out), START (into the first 60 % of the recording, squared; a 0.5 ms
    rise), HOLD (full level up to 250 ms before DECAY), DRIVE (the family's cubic). The level: each note-on finds the
    hit's peak from the recording's window peaks under its envelope (START, rate, HOLD, DECAY: `h9_peak`, 18 dB of
    make-up at most) and TONE's rough loss, into about 0.6 at an accent (the module's 0.95 / 0.85 between them).
  - **CHICK and SWISH** (the third kit's closed and open hat), r10.beat's names and knob set: TUNE (two octaves each
    way here, the bank's whole range; r10.beat's one was subtle), DECAY, TONE, HPF, RES, ATTACK (CHICK) / HOLD
    (SWISH), BODY, DRIVE. The circuit: six Schmitt squares (the module's frequencies, duty 0.4798, two-sample
    band-limited edges, a bounded drift every 256 samples, a jitter at every cycle; each hit its own bank, started at
    the module's staggered phases plus a draw of the hit's), two differentiators, the diode-gated envelope, the two
    Sallen-Key walls, one (closed) or five (open) flattening poles, the 200 Hz coupling. TONE's level is held at the
    metal's middle (7 kHz: fully on the open hat's five poles, half on the closed hat's one).
  - **Shared blocks.** Their state is about 300 B; a voice holds 104. A voice keeps its envelope and constants (64 B)
    and borrows the bank and filters (208 B) from `KC_H8_BLOCKS` (2) static blocks (448 B with their records): the
    KIT's tracks render on one core (`VPOOL_CLASS_KIT`), so a static needs no class of its own. A note-on takes a free
    block; with none, a block whose voice the pool ended or reused (its record's voice no longer holds it), then one
    of its own track's (`engine_note_t.rsv[0]`, the track + 1, 0.5.9: the hit has just choked that hat), then the one
    lent longest ago. A voice whose block was taken plays its last sample out on a 1.5 ms fall (no step, no click) and
    ends; a hit that ends gives its block back; `kit_seed_reset` frees them all (`kci_reset`). Unit suite kit circuit:
    a taken block's voice falls from where it was and ends within two blocks while the other plays to the bit as
    alone; a block whose voice was reused goes first.
  - **The cheaper maths** (each the same circuit): DRIVE through the family's cubic, not tanh; the Sallen-Key walls in
    the 5-coefficient form with the numerator folded (two multiplies fewer); the bank square by square over the chunk
    with phase and step in registers and the edge test as two wrapped compares (after Optimist, as fm1-x0x's
    bank_run); the KIT's one-word noise for the module's three-word generator; the open hat's discharge as a running
    subtraction; set-time constants in plain float (no float-float); the family's output guard. Measured against
    fm1-x0x's own render of the source at the defaults (third-octave bands 1-20 kHz, levels matched): CHICK within
    0.55 dB on average (2.4 at most), T-40 63 ms against 64; SWISH within 0.33 dB (0.6 at most), T-40 331 against
    343 ms. Host bench (engine with the chain's share, `tools/bench.sh`): SNICK 2.8 %, FIZZ 2.8 %, CHICK 3.8 %, SWISH
    7.0 % a voice (CHICK and SWISH timed two at a time: the blocks; the dearest kit model before was AIRHORN's 6.7,
    the gate 7.5); before the square-by-square bank SWISH read 8.1 %. Target budget: 111 (SNICK, FIZZ), 817 (CHICK,
    SWISH: the span and the bank). The governor's placeholders: `HOST_KIT` 67-70 (CT_KIT_PM 78, 78, 104, 193 per mille).
  - **The level (0.5.10).** r10 on the FM-1: "chick and swish are way too loud at their default 100, i turned it down
    to 6" (LEVEL is linear, raw / 100: 6 is 24.4 dB down). His projects play at RATE 22K, and the two differences'
    rate scaling was upside down (`44100 / sr` each, so x 16 at 22 kHz and x 256 at 11: the output guard squashed it
    near full scale, -1 dBFS through the master); the host renders were at 44.1 kHz, where it is x 1. Each difference
    is now scaled by `sr / 44100`. At 22 kHz CHICK then loses about 7 dB to 44.1 kHz (its band, 5-20 kHz, is half over
    the Nyquist, as the CLASSIC C HAT's 6), SWISH 0.5. The rest: 5 dB off both after DRIVE (`KC_H8_OUT`, DRIVE's input
    as before, so it bites the same), the pair's balance kept. Max 50 ms RMS of four hits (56, 98, 100, 127
    accented) at the defaults, 44.1 / 22 kHz: CHICK -30.9 / -38.2 dB (0.5.9: -25.9 / -13.4; r10's LEVEL 6 on 0.5.9 at
    22 kHz: -35.7), SWISH -26.1 / -26.5 (-21.1 / -9.1; LEVEL 6: -30.0); among the other families' hats at 44.1 kHz:
    C HAT -34.8, TIGHT -30.8, CHIP -25.0, SNICK -28.0; O HAT -29.5, LOOSE -25.9, GLASS -17.2, FIZZ -23.5. SNICK and
    FIZZ are unchanged (the same at every rate). A project saved with these hats plays them quieter at the same LEVEL.
    Unit suite kit families: a model at 22 kHz is never over 1.4 x its 44.1 kHz peak (0.5.9's CHICK and SWISH: 1.5,
    the guard's ceiling); CHICK's floor there is 0.3 x (0.4 the others').
  - **Image and RAM:** release image 681,824 -> 705,956 B (31,256 B left in the app slot); SRAM free 22,740 ->
    22,292 B (the 8 KB spare kept). The dev build (`./build.sh --dev`) no longer fitted at first (759,068 B: the
    bench's own 18.9 KB flash table on top): its FLASH16 row now reads the recording (`dev/bench.c` MI_FL, 16-bit
    words 68 B apart, 74 before: each read still a new cache line), the recording was cut to 395 ms and the hats'
    rare paths went out of line; the dev image is 735,708 B (1,504 B left), SRAM free 20,208 B. The next flash a
    release takes comes out of the dev build's 1.5 KB first.
- Each model has 8 parameters (ids 112-119; 0 is always TUNE, 1 DECAY but on the two models the note holds), the FX
  family's up to 12 (0.4.0: 9-12 are ids 120, 125, 126, 127; `kit_params`, § Parameters), plus the sound's own MODEL
  (a field, not a parameter), LEVEL, PAN, DLY SEND, REV SEND. The registry keys a table per model (`PARAM_KEYS` 72: 71
  models since 0.5.9).
- **The FX family (0.4.0).** The owner's verdict on 0.3.12's: TONE was a low-value knob on every model, and the
  palette should be wider. The rework takes the parameter set of the classic retro game sound-effect generators (its
  design, none of their code): a pitch path with its own attack and decay, a pitch jump after a time, a retrigger
  that restarts the pitch path but not the level, a pulse's width and its sweep, a noise mix, a fast vibrato, a
  punch, a sample-rate crush. Never released before, so the knob slots were reassigned freely: a project or a kit
  from 0.3.12 / 0.3.13 gets the new defaults (§ Projects) or its values clamped (a user kit).

  | Model | Knobs 1-4 | 5-8 | 9-12 |
  | --- | --- | --- | --- |
  | LASER | TUNE, DECAY (time), DIVE (-48..+48 st: where the pitch goes), P DEC (its way back to TUNE) | P ATK (its way out: at its lowest it starts at DIVE), CURVE, WIDTH (a sine under 15 %, then a pulse from square to 5 %), SWEEP (the width's move along the fall) | REPEAT (the pitch path restarts every 500..15 ms: a stutter), FLUTTR, TICK, CRUSH |
  | SIREN (held) | TUNE, RATE (0.1-40 Hz), DEPTH (0-48 st about TUNE), SHAPE (RISE FALL TRI 2TONE RANDOM) | SKEW (a ramp's bend, the triangle's lean, the steps' glide: a yelp at 0, a charging-curve wail at the top), WAVE (as WIDTH), ATTACK, RELEASE | SLIDE (the rate speeds up or slows while held, +-1.5 octaves a second: the dub siren's move), DRIFT (the pitch's way a second), CRUSH, NOISE (pitched noise) |
  | AIRHORN (held; id 48, HORN until 0.4.0) | TUNE, CHORD (UNISON ROUGH THIRD FIFTH CHIME), DETUNE, BLAT (how hard the bell clips) | SCOOP (it starts that flat: 30 ms and 20 more a semitone to come up), DROOP (the pitch falls as it is let go), BRIGHT (the bell's resonance, 0.7-3.2 kHz), AIR (breath: most at the start and the end) | RELEASE, WOBBLE (an unsteady pitch, to +-50 cents), REED (saw to pulse), blank |
  | RISER | TUNE, DECAY (beats), RANGE, RES | NOISE (noise against tone), TREM, TRATE, SWELL | REPEAT (the sweep in up to 16 restarts, each falling back a fifth of the way and ending a step higher), CRUSH, blank, blank |
  | ARCADE | TUNE, DECAY (time), PATTRN, SPEED | WIDTH, STEP, VIB, BLIP | JUMP (-24..+24 st, the whole run), J TIME (when), SWEEP, CRUSH |
  | ALARM | TUNE, DECAY (beats), INTERV, RATE | WAVE, BUZZ, DUTY, CHIRP | SWEEP (the width across each turn), CRUSH, blank, blank |
  | IMPACT | TUNE, DECAY (time), DROP, COLOR | NOISE, SLAM, RUMBLE, SWELL | PUNCH (the hit held at full level up to 0.3 s before it falls), CRUSH, blank, blank |

  The AIRHORN is a hand-held air horn reasoned from horn acoustics: two reeds 5-60 cents apart (ROUGH: about a
  semitone; THIRD: a truck's pair; FIFTH: a quieter third reed a fifth over; CHIME: three), their onsets 9 ms apart,
  a 12 ms attack, the bell's resonance (a band at BRIGHT, Q 3, 3.5 times over the reeds) and a 250 Hz high-pass
  **before** an asymmetric soft clip (`u / (1 + |u|)` pushed off centre by BLAT, its offset and DC taken out after):
  the blat (BLAT 0 is nearly clean reeds; it gets louder as it clips). Band-passed breath noise (2-4 kHz) at up to
  16 %, 2.5 times that in the first 50 ms and doubled in the release. The pitch scoops up, wobbles (a 5.3 Hz sine and a slow random part) and droops through the release, all
  the way by -24 dB. The clip is bounded, so no setting can raise the peak. The horn it replaced is the HORN engine
  (§ Engines).
  Every pitch is held between 16 Hz and 0.4 of the voice's rate (10 kHz for the tone loop). CRUSH holds samples
  (down to one new sample in 90, 490 Hz, whatever the voice's rate) and so cannot raise a peak. SIREN and ALARM sit
  2 dB under the short tone models: a sustained tone's loudest 100 ms stays within 3 dB of a kick's at the same LEVEL
  (`tools/listen_fx.sh` prints each clip's against the kick).
- **Held by the note (0.4.0: SIREN, AIRHORN; `kit_held`).** They sound until the note-off and then for their
  RELEASE: a key in play mode or a MIDI note for as long as it is down, a step for its NOTE LEN (EDIT, K3; a new
  step's 6 eighths is 0.75 of a step: set NOTE LEN for a longer one). The seq already sent `EV_NOTE_OFF` for kit
  lanes at the step's length; `vpool_note_off` calls the engine's `note_off`, and `kit_off` now starts the release of
  a held model (`kfx_off`: the hold's end becomes now; nothing on a one-shot). A note-off that never comes ends at
  `KX_CAP_S` (30 s). **A kit sound struck again takes the last hit's note-off with it** (`seq.c` `offs_to`): a
  note-off still to come on the lane moves up to the new hit, just before it, so the hit that takes over lets the
  old one go and the next note-off to arrive is its own (a long step's end never cuts the step struck over it: two
  short stabs and a long one work). One-shots hear no difference; a kit out over MIDI gets the same note-offs, the
  cut one's at the new note. Unit `kit fx` (held 0.1, 0.5 and 2 s at the three rates, the cap), `nav`
  (`test_nav_040`: a key, a pattern's three steps); scenario `fx_roll`.
- **ROLL (0.4.0, `kit_roll`).** A new random sound for an FX model: each of its knobs drawn from the model's recipe
  range (`KFX_ROLL`: the musical part of each range, as the generators' category buttons do; a list: every choice),
  LEVEL, PAN, the sends and MODEL untouched. The gesture, its way back and its dice: § Controls. 200 rolls a model
  render finite, under full scale, heard and ending (unit `kit fx`).
- **Lengths in beats (FX, 0.3.12; 0.4.0: RISER and ALARM only, SIREN and the AIRHORN are held by the note).** A kit
  one-shot ignores the note's length. So the long one-shots
  (RISER, ALARM) take their length from DECAY as a choice of beats (`PF_ENUM`: 1/16 1/8 1/4 3/8 1/2 3/4
  1 BAR 2 BAR; `kit_len_steps`: 1 BAR and 2 BAR are the playing pattern's bar, `pattern_bar`, the others 16ths); the
  short ones (LASER, ARCADE, IMPACT) keep DECAY as a time. The note-on asks the tempo and the bar through the note's
  own `get` / `getf` with two ids past the registry's 128 (`ENGINE_Q_STEP`: `seq_spp`, frames a 16th, the project's
  tempo while stopped and the clock's on EXT; `ENGINE_Q_BAR`: `seq_bar`; engines/engine.h, answered in pool.c
  `ctx_getf`): `engine_note_t` is unchanged and the render's timing untouched. The length is fixed at the hit (a
  tempo change moves the next hit's); swing is not in it. A caller that knows no tempo (a test's bare note) gets
  120 BPM in 4/4. The voice counts its frames: a sound is full to its length's last frame, then lets go in 40-50 ms.
  A RISER's sweep and SWELL reach their top on that last frame and its tremolo ends on a
  peak, so a RISER whose step is its length before a downbeat lands on it. IMPACT's SWELL is the other way: the
  noise rises first and the hit comes up to 0.6 s after its step. The SEL picture's level curve shows a beat
  length as its time at the tempo (app.c, `kit_len_steps`; a held model's: its RELEASE). Unit `kit fx` (test_kit_families.c): every choice at 90
  and 140 BPM and in 3/4 at the three rates lasts what it says, a RISER is loudest in its last 12 ms.
- FX's loops work in passes over segments of 16 frames (the chip's 16 registers): what makes a model (the pitch's
  path, the gate, the sweep, the filter's corner) is worked out once a segment (`kt_ctl`, `ka_ctl`, `kn_ctl`: the
  pitch and the filter step there, phase continuous; the level ramps a frame), the oscillators are polyBLEP
  (`osc_blep`), pitches are held under 0.4 of the voice's rate and 10 kHz (14 kHz for the noise's corner). No
  saturation in the family but the AIRHORN's bounded clip (0.4.0: what makes it a horn). Their costs are host
  placeholders (`tools/calibrate.py` `HOST_KIT` 46-52, x 2.5: 12-19 % of a core a voice in the estimate, about
  4.2-7 % on the host bench at 0.4.0) until a device bench times them. An older
  firmware has no table for ids 46-52: `project_clamp` loads such a sound as KICK (model 0, its values clamped to
  KICK's ranges), so a 0.3.12 project opened and saved on 0.3.11 loses its FX sounds; nothing else changes.
- Wide ranges: every knob is audible across its whole range, and its ends reach odd territory; only instability or
  runaway level is blocked. Each newer model's note-on divides its parts' worst-case peaks into about 0.9, so any
  knob mix stays under full scale; saturation (CLIP, DRIVE, DIRT, the waveshaper) is a mix-in, clean at 0.
  tests/unit/test_kit_families.c checks each family (both ends of every knob finite, bounded, ending and audible,
  the models told apart, level and length at 22 / 11 kHz; FX: § Lengths in beats above), test_kit.c every model (random knob mixes, DECAY's
  reach, the widened mapping), test_rate.c a tonal model of each in tune and every knob's ends under TUNE's ends
  and the track's PITCH at +-25 semitones at every rate.
- Widened knobs (0.2.23): a subtle knob is re-curved in its model's note-on, not in the registry: `kit_kw`
  (kit_tables.c) takes the registered range's fraction u and bends it past both ends, u - lo t^2 under the default
  and u + hi t^2 over it (t: the way from the default to that end), then maps it by the table's curve unclamped. So
  a knob at its registered default gives exactly the value it always did (every model's default hit renders
  bit-identical to 0.2.22), the steps beside it barely move, and the ends reach lo / hi of the range further out.
  Ids, raw ranges and defaults are unchanged. A widened knob whose unit would not say what plays at its ends (HZ,
  MS, ST) is shown as a plain number (`PF_PLAIN`: a %, or -100..+100 for a range under 0): SNARE PITCH, CLAP BURST,
  the hats' TUNE, the noise family's ATTACK, SMACK TUNE / BUMP / RING, RATTLE GLEN, TIGHT / LOOSE TUNE / LPF, WASH
  TTUNE / SIZE, BEND FILTER, SPARK PITCH / PTIME; the widened % knobs show their % as before. Level guards that only
  the widened ends reach (the kick's click, CLACK, a long CLAP burst, WASH's TOP, the FM hats' RES) keep peaks under
  full scale; DAMP under 0 (upper modes outlasting the first) is capped at 2.5 s past a short decay; every pitch
  drop is held under 0.45 of the voice's rate at its start and the squares' 16-bit increments under their wrap
  (a widened TUNE with the track's PITCH and an LFO at a lowered rate). No knob adds work a sample: the widening is
  note-on maths. `tools/knob_reach.sh` measured it (2026-12-02): 141 drum knobs changed, the defaults matched, the
  factory kits moved at most 2.2 dB (the meter's distance).
- What the widened ends do (beyond more of the same: CLICK, TICK, CRACK, SNAP, STRIKE, HARD, BODY, LINE, RING, POS,
  MODE2, TOP, RICH, KNOCK, NOISE up to 3-4x their old top; TUNE, PITCH, BUMP, ATTACK, PTIME, BURST, GLEN, LPF,
  FILTER, RES, SIZE, TTUNE, PEAK further out on their own scale):
  CLASSIC: KICK TONE's widened part also sets the click's length (a 20 ms thump at the dark end, a 1 ms tick at the
  bright one) and brings it forward, so TONE is heard at any CLICK; SNARE PITCH under 0 is a rise; the modal
  family's SHAPE closes the modes in on the first (a beating cluster) under its range and spreads them to 2.2x over
  it, DAMP under 0 lets the upper modes outlast the first, CLICK past its old top is louder still; the noise family's
  GRAIN past full is sparse short beads (a crackle) over a trace of the noise, and a model that shakes at random by
  default (SHAKER, TAMB, CABASA, SNAP) gates its noise by RATE's tick train as deep as RATE is up; the hats' SPREAD
  closes to a near-unison cluster or opens far past the wide set, TUNE +-36 semitones.
  ANALOG: CLANG BEAT moves the second voice from a fifth under to a fourth over, DAMP under 0 lets it and the line
  outlast the pulse, BUMP under 0 is a rise; SMACK RING falls to ~40 Hz (a flutter on the wires); HANDS HARD 275 Hz
  .. 12 kHz; TOCK TONE down to ~70 Hz; TIGHT / LOOSE LPF down to 500 Hz, TUNE +-18; WASH TDEC from 5 % of the decay
  to 2.7x it; RATTLE GRAIN past full is sparse grains.
  FM DRUM: ZAP / BEND FM to the phase limit, BEND FILTER down to ~35 Hz, SPARK PITCH / PTIME wider, CHIP / GLASS RES
  to a ringing whistle (more headroom), their FM to 2.2 (heard with NOISE low).
  MODAL: SKIN HAMMER under 0 is a metal hammer (a louder tick, a stronger upper mode), at the top a felt thud (no
  upper mode), DAMP under 0 lets the upper mode outlast the first; SHELL RATIO puts its extra mode from 0.5x to
  4.25x; TAUT TENS bends up to 60 %, relaxing to 75 ms; TAUT TONE from 285 Hz; SEEDS HARD down to ~390 Hz; EDGE
  DAMP under 0 lets the upper rim modes ring on; BRONZE SPREAD compresses or stretches the partials 3x, BRIGHT from
  very dark to flat, RING 2.5 % .. 2.5x.
  Still subtle at the defaults because another knob hides them (the meter's needs column): EDGE CTONE (RIM 0),
  WASH TTUNE / PEAK (TOP or TDEC up), CHIP / GLASS FM, RATIO, TUNE and ZAP RATIO (NOISE low / FM up), CLAVE /
  WOODBL SHAPE (TONE up), CABASA / TAMB TONE (TUNE down).
- A voice stays inside `ENGINE_VOICE_BYTES` (engines/kit_voice.h: a 24-byte head, then each family's union member,
  checked in its file); kit voices draw no amp envelope, filter or pan of their own beyond what makes the drum (the
  chain's are on top, as for CLASSIC). Note-on maths runs out of line (`kit_t60`, `kit_pow` ...: flash, not speed).
- Factory kits (store/factory.c): BOOM DUSTY CRISP LATIN (CLASSIC), CIRCUIT (ANALOG), FM BITS (FM DRUM), MODAL,
  MIXTAPE (ANALOG, FM DRUM and MODAL mixed) and SFX (0.3.12: FX's seven at their defaults over a CLASSIC kick, snare,
  closed hat and clap; appended, so the kits before it keep their places; 0.4.0: the reworked models' defaults, the
  format's 8 changed values a sound unchanged).

## Voices

- A shared voice pool of 24 voices (`GROOVE_VOICES`, `app/src/voice/pool.h`). A track holds at most its engine's
  cap (below); a kit sound at most 2: a new hit fades its sound's last one out over 5 ms (one drum struck again).
- Choke groups per drum model (`DRUM_CHOKE`, engines/engine.h): a hit fades out the kit's ringing voices of its
  group over 5 ms. Group 1: every family's closed and open hats (C HAT, O HAT, TIGHT, LOOSE, CHIP, GLASS): one
  hi-hat a kit, whichever families make it.
- BASS legato: with GLIDE above 0, a note over the track's held BASS voice goes to that voice (not restarted, its
  envelopes running on), and the string slides without a new pluck. SUB the same in LEGATO; in RETRIG a note takes
  the track's sounding SUB voice, held or releasing, restarts its envelopes from their level and the engine strikes
  a new attack gliding from the pitch it had; SUB holds one voice in both, 4 in POLY (`cap_of`).
- Stealing: in the track (or sound) at its cap, else in the pool when it is full: the oldest released voice first,
  then the oldest. A stolen voice's last output fades out over ~5 ms under the new note (no step, no click).
- A melodic note struck again while its own last voice rings out (released: the same track, lane and note) takes
  that voice over, its tail faded the same way (`restrike_voice`; not counted as a steal): one voice a note, as one
  tine or string a key, so a repeated note (a one-note live arp, a 16th-note line) re-strikes under any release
  instead of piling up tails. A held one (two keys or a chord and the arp on one note) is left alone.
- The pool publishes the voices sounding (`vpool_voices`) and an estimate of their load (`vpool_cpu_pm`, per mille
  of one core: the costs below summed) for the UI; host scenarios read them as `expect voices` / `expect cpu_est`.
  The header's CPU readout is the measured one, always visible: the busier core's % (`plat_cpu_pct` on the first,
  the second's job on the second), in the warning colour once the audio has underrun since boot (`plat_xruns`)
  and flashing while the estimate is over a core with nothing left to shed. The estimate itself (EST) is in the
  development log (`app_log`), the underrun count there and in the screen reader's summary; neither is on the screen.

### CPU budget (an estimate)

fm1-base cannot time device code on the host, so `tools/bench.sh` calibrates. Felucca measured its ANALOG engine
(Felucca-Engines, MIT) on the FM-1 at 17 % of one 360 MHz core for 8 voices: 2.125 % a voice. The bench renders
ANALOG on the host as Felucca runs it, and our voices through the whole machine (seq, pool, chain), and scales:
device % = host time / ANALOG's host time x 2.125 %. Measured 2026-11-29 on an Apple M3 Ultra (clang -O2
-ffp-contract=off):

| One voice, a 256-frame block (bench scenario) | % of one device core |
| --- | --- |
| the empty machine (seq + pool tick, the LFOs at depth 0), per block, not per voice | 0.9 (3.5 with slice 5B's always-on master chain) |
| KIT, 8 sounds hit every 186 ms (7.2 sounding on average), filter open / on | 3.1 / 5.5 (3.2 / 5.8 before the CPU pass) |
| BASS, re-plucked every 186 ms, filter open / on with its env | 4.4 / 6.8 |
| VA default (two saws) / + filter, env, LFO / worst (pulse + sync + sub + noise, filter) | 3.3 / 6.3 / 7.6 |
| FM2 default (no feedback) / + filter, env, LFO / worst (feedback, half-sine, filter) | 2.8 / 5.5 / 10.7 |
| KEYS, 4 struck every 186 ms (5.5 sounding): tine / reed / toy / clav | 2.8 / 3.3 / 2.0 / 3.1 (clav 4.9 before the CPU pass) |
| STRINGS bowed / plucked (re-plucked every 186 ms) | 5.1 / 6.9 (plucked 10.7 before the CPU pass) |
| BRASS (trumpet), held | 4.4 |
| SUB one held / worst (RETRIG every 186 ms, WAVE 100, HARM, DRIVE, CLICK: a lone voice, its track's share in it) | 3.7 / 5.0 |
| ORGAN 4 held, 88 8000 000 / 8 held, every drawbar out, PERC, LEAK 100, CLICK 100, VIB C3 | 2.7 / 4.2 |
| MALLETS, 4 struck every 186 ms (5.5 sounding): every model | 1.7-1.8 |
| ENSEMBLE, 4 held at DEPTH 100 (its post shared over the 4) | 2.8 |
| FLUTE POLY, 4 held (vibrato on) | 4.2 |
| CHOIR, 4 held: one singer / a section of four | 5.0 / 6.2 |
| WAVETABLE, 4 held: default / UNISON 3 / MIRROR 60 / dearest (UNISON 3, MIRROR, SUB) | 3.2 / 6.8 / 5.0 / 13.3 |
| TEXTURE, one bed held (DENSITY 100): vinyl / tape / rain / room / radio / fire (a lone voice: its track's share) | 3.5-4.6 |
| PIANO, 4 struck every 186 ms (0.2.20; twelve modes a voice; the host runs its passes of two slower than the device will: § Engines, PIANO) | 6.2 |
| the post hooks alone, a track: ORGAN's scanner at C3 / ENSEMBLE at DEPTH 100 | 1.7 / 2.9 |
| the starter (kit, bass, keys chords) | 46 (50 with the master chain, 5B) |
| the starter + FX: COMP on the kit, SAT on the bass, CHORUS on the keys, both sends, the master chain (5B) | 63 (the meter's estimate 57) |
| busy pattern: the kit's 8 sounds, the bass, 4 VA + 4 FM2 (chords), filter + env + LFO on the melodic tracks | 76 |
| the same with the dearest settings (kit filter, VA worst, FM2 with feedback) | 119 |

**The CPU pass (2026-11-29)**, the same sound (`tools/bench.sh` before and after; each engine rendered before and after
at every rate and compared: the difference at most -70 dB under the signal, most -110 dB and lower):

- STRINGS PLUCKED 10.7 -> 6.9 %: the string's read keeps its four Lagrange points decoded as they slide a place a frame
  (one 16-bit point decoded a frame, not four), and while the read's whole part holds over a call (nearly always) its
  weights ramp straight from the call's first frame to its last (the Farrow form per frame otherwise); the body's
  three resonances carry their gains in b0. -70 dB: the loop's rounding (its 16-bit line) takes another path.
- KEYS CLAV 4.9 -> 3.1 %: the three saws' slopes cancel, so a frame is the two pickups' pulse levels plus the
  polyBLEP residuals worked out only within a frame of a step; the onset's one-pole has its own loop for the pluck's
  first ms; the trapezoidal low-pass's sums reordered (the same filter, a shorter chain a frame waits on). The
  2.8 % aim is 0.3 short. REED stays 3.3 %: its eight-harmonic recurrence was tried as two interleaved chains and as
  Clenshaw's sum, both slower here, so it is unchanged (its harmonic caps are a table now, no divides).
- KIT 3.2 -> 3.1 %: the parts of a hit that have ended are no longer made: the kick's click noise after the click
  (under -120 dB), the snare's shell modes and pitch drop once under -120 dB (the wires alone), a modal drum's
  modes 2 and 3, its stick and drop once under -80 dB (mode 1 alone). The family loops' static sum (target budget)
  fell from 2,786 to 686, mostly the code's layout: read it with the bench.

**The KIT's newer families (2026-11-29, § Kit track):** host bench (`tools/bench.sh`, "KIT per model": the engine
alone, 4 voices struck every 186 ms, plus the chain's share a voice, 1.36 %, the CLASSIC models' median), % of a
core a voice: CLASSIC 2.74 (RIM) .. 4.03 (HI TOM); ANALOG 2.50 (TOCK) .. 4.03 (THUMP); FM DRUM 2.43 (CHIP) ..
4.74 (SHEEN: three sines, the noise and the high-pass a frame; BEND 4.12, GLASS 4.21); MODAL 2.96 (BRONZE, ten
partials: 6 / 8 / 10 benched 2.56 / 2.83 / 3.30 ns a frame engine-only, all under the CLASSIC hats' 4.9, so ten)
.. 4.20 (SHELL, six modes). Four sit over the dearest CLASSIC model (SHEEN by 18 %, BEND, SHELL and GLASS by 2-4 %). Their
loops run from flash (kit.c's CLASSIC loops stay RAM code: `kit_render` dispatches); the device bench times every
model automatically (`NVAR` is `DRUM_COUNT`: 150 more items, about 6 minutes in all). Until it does, the governor
counts them as placeholders: `tools/calibrate.py` `HOST_KIT` (the host figures above) x 2.5 (`HOST_KIT_X`; the
device read the CLASSIC models 1.0-1.3 x the host), so `CT_KIT_PM` holds 68 .. 132 per mille for models 21-45 (the
CLASSIC ones 28 .. 46, measured), noted in the generated header; a measured row always replaces its placeholder, and
the KIT's `VPOOL_COST_PM` stays the dearest measured model. Target budget (`tools/target_budget.sh`): a row a
family (CLASSIC 686, ANALOG 3,580, FM DRUM 13,128 (its 16-frame envelope segments nest a loop: a bound, not a
load), MODAL 462).

Caps (`VPOOL_CAP`): KIT 16 (one hit a sound plus the 5 ms fade of the one before; the -80 dB end of a drum), BASS
2 (`GROOVE_BASS_LINES`: one string each), VA, FM2, SUB (POLY), FLUTE (POLY) and HORN 6 (0.4.2: a six-note chord
whole; 4 until then: their voices are in the pool's own state, so the cap costs no RAM), KEYS 6, STRINGS 4 (`GROOVE_STRINGS_SLOTS`: a slot is 4,436 B, and two more would not fit above the 8 KB kept spare, § RAM and flash: a chord's fifth and sixth notes take its oldest voices there; the cost of a held six-note chord is six voices' estimates like any others, 43 % of a core on VA (77 % on WAVETABLE at its dearest until 0.5.2), and the governor's admission and shed treat them as before: no table is by cap), BRASS 6 (`GROOVE_BRASS_SLOTS`), PIANO 6 (`GROOVE_PIANO_SLOTS`, 0.2.20). The governor's estimate (`vpool_cpu_pm`, and the core split's weights) takes each voice's cost at its note-on from `vpool_voice_pm`: KIT by its sound's model, KEYS by its model, STRINGS by its mode, VA and FM2 lean or not, SUB in POLY (since 0.1.7 every figure is the on-device bench's, `voice/cost_tables.h`, below), so no model is underestimated; every other engine, and an out-of-range model, costs its `VPOOL_COST_PM`, the engine's dearest model, each at its rate (`VPOOL_RATE_PCT`, § Lo-fi rate) and a lowered track's interpolators once (`VPOOL_SET_PM`). The per-model figures quoted in this paragraph are the host bench's (before 0.1.7). KEYS' target was 2.8 % a voice (the tine before the 2026-11-29 re-voice): the reed is over it at 3.3 % (its eight pickup harmonics) and the clav at 3.1 % (4.9 before the CPU pass); the tine (2.8) and the toy (2.0) are on or under it. The target was <= 70 % of one core
for a busy pattern: the busy pattern above is at about 76 %, and the dearest settings at about 119 %, so slice 7's
second core is needed for a full pattern, not a margin. Lower caps were the other lever; a chord-breaking cap on
VA / FM2 was judged worse (open for review). The slice-2 engines (2026-11-29): SUB 4 in POLY, one voice in LEGATO
and RETRIG (`VPOOL_COST_PM` 50: its worst, a lone voice); ORGAN 8 (gospel chords: 42 a voice with a drawbar above 2'
out, 27 without, by `vpool_voice_pm`: 8 x 42 = 336 per mille at its dearest); MALLETS 6 (18); ENSEMBLE 6 (21, its
post 29 a track). The posts' `pm` (ORGAN 17, ENSEMBLE 29) joins the FX's estimate. The slice-3 engines (2026-11-29):
FLUTE 4 in POLY, one voice in LEGATO (43); CHOIR 6 (`GROOVE_CHOIR_SLOTS`; by `vpool_voice_pm` 46 + 4 a singer: 50 ..
62); WAVETABLE 4 (by `vpool_voice_pm` 13 + 18 an oscillator, 37 with MIRROR's second read, + 9 with the SUB: 31 ..
133; its dearest, 4 x 133, is half a core for one track, which the governor sheds from: a pad keeps UNISON or MIRROR,
rarely both; the engine went in 0.5.2, its id 14 a cap of 0); TEXTURE 1 (46: one bed a track, a new note crossfades over the steal's fade). KIT and BASS figures include their engines' own costs (their builder
measured them at 0.6x and 0.71x a two-oscillator voice).

An estimate, and a rough one: ANALOG is fixed point and ours float (the device's single-precision FPU may cost more
than the host ratio says); Felucca's 17 % includes its voice, modulation and FX overhead (so ANALOG alone is cheaper
and these numbers lean high); the host's out-of-order core flatters loops without a sample-to-sample chain (FM2
without feedback looks 4x cheaper than with it; an in-order core will not see that much).

**Two cores (slice 7).** The bench runs each block scenario split as the device does (§ Render; the job timed, the
first core's share the rest, the balance's clock simulated), 2026-11-29, M3 Ultra. Its kit hits now send the last
hit's note-off first, as the sequencer does (a full pool steals released voices first), so the busy rows above read
85 / 128 % on one core. The new "all 8 tracks" row: the kit's 8 sounds, the bass, 3-note chords on KEYS, VA, FM2 and
STRINGS, 2 on BRASS (22.5 voices sounding), with filter + env + LFO on VA and FM2, COMP on the kit, SAT on the bass,
CHORUS on the keys, TAPE on the lead, DJ FILTER on the strings, both sends from four tracks, the master chain.

| Block scenario | one core | two cores: first / second | the estimate's worst block, first / second |
| --- | --- | --- | --- |
| the starter | 49 | 22 / 28 | 28 / 45 |
| the starter + FX | 63 | 36 / 28 | 37 / 45 |
| busy pattern (5 tracks) | 85 | 40 / 46 | 50 / 59 |
| busy pattern, worst settings | 128 | 63 / 65 | 64 / 84 |
| all 8 tracks + typical FX | 126 | 63 / 51 | 79 / 65 |
| all 8 tracks + FX, worst settings | 163 | 86 / 71 | 93 / 67 |

So the starter and a typical busy pattern of every track sit under the ~75 % aim on each core; only every track
at its dearest settings at once goes over it (163 % of work cannot split under 82 % a core), and there the governor
and APP_OVERLOAD shed released voices. Caps unchanged (a 3- or 4-note chord stays whole); the governor's line
`MIX_CORE_PM` went from 1000 to 850 per core, because the estimate reads low for the dearest settings (FM2 with
feedback costs about twice its `VPOOL_COST_PM`).

**The FX estimate and the edit-time warning (0.2.4).** `voice/cost_tables.h` is 0.2.3's device bench
(`build/device_bench_0.2.3.txt`, `tools/calibrate.py`): SAT and CLIP count at their typical row (12.5 / 9.4 per mille
mono, +10 %: 14 / 11), not their dearest (the top DRIVE: 33 / 19, which read every slot 2.7 x over: `FXI_TYPICAL`);
COMP at 0.2.3's 9.4 (the table held 0.2.0's 7). The browse-then-confirm of an insert TYPE or a track's ENGINE (§
Controls) weighs the choice under its cursor (`core_cpu_high`): the project's fixed cost (every non-MIDI track's post
hook and inserts at their types' figures, a CHORUS widening what follows; the send buses if any track sends; the
master, its bands and slots; the machine) dealt to the cores as the split would (the dearest track to the lighter
core, the first starting with the sends and the master; one core: all of it), each at its governor's measured ratio.
Over `CORE_FIXED_HIGH_PM` (700, ~70 %) on either core, the picklist's hint reads CPU HIGH in the warning colour
(else SEL/KEY = OK) and the confirm's message too; the choice is still allowed. The header's CPU readout shows in the
warning colour (steady) while the project as it is sits over that line (a flash stays the governor's: over a core
with nothing left to shed). The load tests (probe, two cores, ratio 1): CPU MAX 59 / 58 %, DENSE BEAT 25 / 26 %.
0.2.9 weighs the same fixed costs on the block's path instead of each core's own total ("0.2.9: the path", below).

**From the target's code** (`tools/target_budget.sh`, after `./build.sh`): each hot function's loops in
`app/build/r10.groove.dis`, counted Felucca's way (an instruction in d loops weighs 4^(d - 1), a divide 9, a call
in a loop its callee), turned into cycles by ANALOG compiled with the same JieLi clang and flags (its count 602 =
173 cycles a frame on the FM-1: 0.29 cycles a counted unit). Since the lo-fi rate the chain's bound (12.9 %) sums the
full-rate voice's loops with the lowered ones' (the GRIT repeat, the CLEAN sets' interpolators): a full-rate voice
still runs only its own; the STRINGS and KEYS bounds sum the CPU pass's loop variants (2,490 and 779 counted units).
Before it, per voice, the chain's bound was 3.3 % (filter, gains)
+ 1.5 % (the control tick); the engines' 0.5 % (FM2) to 9.8 % (KIT: every drum family's loop summed); the insert
slot's bound 38 % (every FX type's loops summed). A bound and sensitive to the code's shape (both arms of every if,
every case of a switch), so it does not replace the bench: it is a regression check, `tests/target_budget.txt` at
+10 % (BUDGET_UPDATE=1 rewrites it). Where it can be compared, voice + chain: VA 7.4 % (bench 3.5-7.8), BASS 5.9
(4.9-7.3), STRINGS 9.9 (5.3 bowed, 10.1 plucked), BRASS 6.5 (4.6), KEYS 7.0 (bench 2.0-4.9 by model; the bound sums every model's loop): the bench is not optimistic by
more than about 2x anywhere. The device's own numbers come from `tools/device_smoke.sh` (the log's per-core load).

**On the device (0.1.4): measured, and a governor that does not trust the estimate.** The first reading on an FM-1
(0.1.3, a pattern with 4-7 voices sounding) measured about twice the estimate: core 1 56-61 % against 26-30 %, the
second core's job 14-22 % against 5-12 %; 4 underruns since power-on and 36 voices shed. So the tables above (one host
bench calibrated on one engine, ANALOG) read low on the chip, by about 2x, and the governor acted on half the load.
Two answers, both in 0.1.4:

- **The correction** (`core/govern.c`, `core_govern`): four times a second while playing, the main loop takes, per
  core, the measured load against the render's own estimate over the same quarter second, and moves a ratio a step
  of dt / (4 s + dt) towards measured / estimate, that target held to 0.7 .. 3.0 (`GOV_LO`, `GOV_HI`). Core 1's
  measurement is `plat_cpu_pct` (its whole render time, platform overhead and all: what makes it underrun) less its
  wait for the second core; core 2's is the job's time over the blocks core 1 waited for it (only then is the job's
  time exact). Not fed under 6 % of estimate (the fixed costs swamp the ratio) nor while stopped (the ratio holds;
  a load keeps it: the chip is the same). The render scales its estimate by the ratio wherever it acts: each core's
  shedding line (`MIX_CORE_PM`, mix_end) and the split's weights (core_split), so both act on what the chip takes
  even before the tables are recalibrated; `core_pm` and the log's `est` stay the raw estimate, the ratio shows in the
  telemetry (docs/REMOTE.md § Telemetry; the page's CORRECTION). Bounded both ways: a wrong reading can neither make
  the governor reckless (0.7) nor silence a pattern that plays (3.0, at which a 28 % estimate reads 84 %).
  Since 0.2.9 there are three ratios (`GOV_C1`, `GOV_C2`, `GOV_SER`), one for each part of the block's path (below,
  "0.2.9: the path"): with two cores and the render's clock, the first core's ratio is its parallel part alone (the
  block's start to its wait, timed by the render, against that part's estimate) and the third its serial part (the
  rest of `plat_cpu_pct` less the wait: the faders, the tail, the conversion, the platform's own; against the
  faders' and the tail's estimate). One core, or no clock: the first core's whole block as before, the third ratio
  following the first. The telemetry still carries the first two; the bench's live rows print all three.
- **The on-device bench** (`dev/bench.h`, a dev build's only since 0.4.3: `./build.sh --dev`; `tools/device_bench.sh`, docs/REMOTE.md § The bench): every engine and
  model at 44 / 22 / 11 kHz, 1 and 4 voices, the post hooks, every insert typical and dearest on both paths, the sends,
  the master, the punch-ins and the whole mix, timed on the chip with `plat_ticks24` inside the render (one timed
  block an audio block, the output silent, only while stopped), core 2 too for the engines at 44 kHz when asked
  (opt-in: its job's stack depth is bounded only loosely). Its rows beside
  these tables give the factors to recalibrate them (`VPOOL_COST_PM`, `KEYS_PM`, `STR_PM`, `VPOOL_RATE_PCT`, the FX
  `cost_pm`): the next step once a reading is in (the correction then sits near 1 and only follows the units' spread).

**On the device (0.1.7): the governor's numbers come from the chip.** The 0.1.6 bench (`build/device_bench_0.1.6.txt`)
read the whole pipeline 2-2.6x dearer than the host bench predicts: the empty machine 71 per mille (31 estimated),
the empty pool 22.5 (9), the master 34-59 (22-37), a VA voice 68-98 (33), eight VA voices and the mix 760 (295).

- **Calibration, one command:** `tools/calibrate.py build/device_bench.txt` writes `app/src/voice/cost_tables.h`
  (generated, "do not edit"), every table the estimate reads: `VPOOL_COST_PM` (each engine's dearest variant),
  KIT by the sound's model, KEYS by model, STRINGS by mode, VA and FM2 lean or not (VA two saws without sync, sub or
  noise; FM2 no feedback and a sine modulator), SUB in POLY, ORGAN low, CHOIR's base and singer (and until 0.5.2
  WAVETABLE's terms; the retired id 14 costs 0 now), the filter, `VPOOL_RATE_PCT` (the marginal voice
  at 22 / 11 over 44: (4 v4 - v1) / 3), `VPOOL_SET_PM` (a lowered track's interpolators, once a track and rate: why
  one voice at 22 kHz cost more than at 44), the inserts (each type's dearer of typical and dearest; EQ3 a band),
  the punch-ins, DELAY (and LOFI), REVERB, the master (base and a band), the post hooks and `MIX_BASE_PM` (the empty
  machine). A voice is its v4 row (4 held: its share of the track's fixed cost in it). Each figure + 10 %
  (`--margin`), then it prints the new tables beside every row. `tools/device_bench.sh` prints its governor column
  from the same header (through calibrate.py). The correction (`core/govern.c`) stays the backstop, now expected
  near 1. The host bench and `tools/target_budget.sh` stay the host's regression checks. The tables in 0.1.7 are
  0.1.6's bench, so they read high for what 0.1.7 made cheaper: recalibrate on 0.1.7's bench.
- **RAM code** (`groove.h` `GRV_RAM`: fm1-base's `.app_ram`, copied at boot, out of the flash cache's misses; it
  calls only RAM code, flash code reaches it through `GRV_FAR`, the build checks it): 16,024 B of the app's, 20,068 B
  with the platform's of 32,768. In it: the chain's filter loop (`svf_run`, a loop a type), a voice's gains into its
  track (`add_mono`, `add_stereo`), the lo-fi interpolators (`up2_a`, `up2_b`, `up_add`), VA's render (its glide
  step's `fm_exp2f` once a call through a pointer: `ram_code_allow`), KIT's, FM2's (and WAVETABLE's until 0.5.2), the master's
  LIMITER and its silence check, the mix's fader, sends, returns and meter loops, the app's 24-bit conversion. The
  fastmath one-liners are re-spelt forced-inline for those units (`ram_math.h`: the compiler kept `fm_minf` out of
  line in flash). BASS, BRASS and CHOIR stay in flash for now (per-call `fm_powf`, `fm_sqrtf`, `fm_exp2f` inside their
  renders: a split into a flash set-up and a RAM loop is next if the bench says RAM pays).
- **Fixed costs:** the pool walks only the voices that may sound (`vc_grp_t.busy`, set at a note-on, worked out
  again each tick: the empty pool no longer reads 24 voices 8 times a block); an LFO set whose three depths are 0
  (no lock, no LFO on another) costs a test; the master at rest (a silent block left its EQ, COMP and LIMITER as
  they were, its slots empty) skips the next silent block whole (`fxm_t.rest`: silence in, silence out, the same
  state: exact) and its meter; the LIMITER's queue, window and delay in locals. Host bench: the empty machine 2,202
  -> 434 ns a block.
- **Engines and punch-ins:** VA's loop in three forms (two saws and nothing else; any waves without sync, sub or
  noise; everything), its wave and its band-limiting always inline (0.1.6 called `wave` twice a frame with nine
  arguments on the stack); the oscillator, filter and kit helpers always inline (`GRV_INLINE`); STRINGS' Lagrange
  read inline (four calls a frame before); a punch-in held alone runs its own loop with its switch folded
  (`one_fx`), its capture read inline (two calls a frame for the pitch shifters). Host: PITCH DROP 8.2 -> 4.8,
  OCTAVE DOWN 7.8 -> 4.9, TAPE STOP 5.3 -> 3.6, BRAKE 6.4 -> 4.5, HALF TIME 5.5 -> 3.4 (per mille, host time); eight
  VA voices and the mix 34 -> 25; the busy pattern 85 -> 81 %, the starter 51 -> 49 %. The device gains more than
  the host shows (an in-order core pays for every call, spill and reload the host hides).
- **The same sound:** every bench item (421: each engine, model and rate, insert, send, master, punch-in, the mixes)
  rendered 200 blocks before and after on the host: identical to the bit. `tests/target_budget.txt` rewritten: the
  VA bound sums its three forms (2,240; a frame runs one), STRINGS' its inlined reads (5,543), the punch-ins' their
  ten one-FX loops (36,850); the chain's and the mix's RAM loops and the LIMITER have their own rows now.

**The 0.1.7 bench (round 2).** Per mille, 0.1.6 -> 0.1.7: the empty pool 22.5 -> 6.9, a VA voice (two saws) 68.5 ->
40.5, PITCH DROP 115 -> 72, OCTAVE DOWN 116 -> 73, eight VA voices and the mix 760 -> 500; but KIT, FM2 and
WAVETABLE, moved to RAM, did not change (32 -> 32, 46 -> 46, 136 -> 136), nor did the voice filter's cost (VA's
filtered variant minus its plain one: 10.8 -> 10.3). So RAM code does not pay on this chip (its flash cache holds a
block's loops); the gains were the work cut (calls, spills, idle work). RAM code stays where it is (the 32 KB region is
fm1-base's own, nothing else uses it: neutral, no cost), and BASS, BRASS and CHOIR stay in flash. "mix empty" barely
moved (70.9 -> 60.8): the bench reaches it with the master still releasing the master items' noise (the glue COMP's
550 ms), so it ran there. 0.1.8:

- **Finer bench items** (docs/REMOTE.md § The bench), so the chip says where it spends: `micro` rows time one
  primitive 256 times (a float add chain, independent multiplies, a multiply-add chain, a divide, float to int and
  back, a 16-bit line's read and write, a load right after a store, loads from the pool, .bss and the flash, denormal
  inputs, a branch on noise, a call, `fm_exp2f`, `fm_sin_turns`, the sine table, the 24-bit conversion), in cycles a
  pass; `stage` rows split a voice of 14 engine variants into the buffer's clear, the engine, the filter, the gains,
  the control tick and the whole tick (`vpool_prof`, voice/pool.h: the render adds each stage's ticks while the bench
  sets it, one test a chunk otherwise); `mixst` rows split the empty machine and eight VA voices into the output's
  clear, mix_begin, the sequencer, the voices, the tracks' faders, the sends, the master and the rest.
- **The master rests for real:** the LIMITER's gain is snapped back to 1 once a block when within 1e-6 of it (in
  float its release stalled a hair under 1 for good, -0.00001 dB, so the chain never rested after any limiting: under
  -120 dB); the rest test is now "silent in and out, the LIMITER at 1 with a silent delay, the COMP's reduction under
  0.0001 dB at its makeup, the EQ's states under 1e-12" (what a skipped block would still move changes the next sound
  by less than -150 dB); the bench's mix items start the master from scratch, so "mix empty" is the idle machine.
  Host: mix empty 3.0 -> 0.7 (x10 host per mille).
- **The control tick's reads:** a live value is the project's base read inline when the lane has no lock active and
  the track no LFO on (the control tick reads about 20 a lane and 10-15 a voice, each two calls and three loops
  before). Host: a voice 5-13 % cheaper (KIT 2.3 -> 2.0, VA 2.0 -> 1.8, STRINGS 4.7 -> 4.5), eight VA voices and the
  mix 25.3 -> 22.5.
- The tables (`cost_tables.h`) are 0.1.7's bench now (`tools/calibrate.py build/device_bench_0.1.7.txt`; its "mix
  empty" less the master, as before 0.1.8). Every bench item rendered before and after (the mix items' master reset
  in both): identical to the bit. `tests/target_budget.txt`: the control tick's bound 458 -> 869 (the value reads
  inline now, where they were calls the count does not follow).

**The 0.1.8 bench (round 3).** mix empty 61 -> 18.5 (the master's rest, real), eight VA voices and the mix 500 ->
427. The stage rows: the engine's render is most of a voice (WAVETABLE dearest 125, CHOIR four singers 79, STRINGS
72, ORGAN full 64, BRASS 59, VA worst 56 / default 24, BASS 41, KEYS 33 a voice), the control tick 3.5-12, the gains
3.3, the filter up to 5.6; eight VA tracks' faders 54 a block. The micro rows: every instruction costs the chip some
cycles (an int load, add and store a pass 14.7; a float add chain 8.6; a load and an add 11.6-12.6 from the pool,
.bss or the flash alike; a divide 15.6, a conversion about 14, denormals no dearer; a call 27.7, `fm_exp2f` 60,
`fm_sin_turns` 55, the sine table 40). So no instruction is the culprit; the count is, and above all the stack
traffic of loops whose values do not fit the 16 registers (the engines' inner loops spill 10-35 % of their
instructions to the stack and back). The engines have few per-frame transcendentals (WAVETABLE's sub sine, ORGAN's
scanner, a bass pluck's onset window): the rest is per call. Unrolling by two made the compiler's loops worse here
(it gives up its counted loop and post-increment loads, and spills more): kept rolled. 0.1.9:

- **The control tick:** an engine whose control hook depends only on its engine values (all but FM2, whose index
  envelope runs a tick; KIT and MIDI have none) skips it while those values (locks in) are what they were when it last
  ran and no LFO moves one of them: the lane's 16 engine values compared once a tick (`vc_lane_t.eraw`, a generation
  `egen`, the voice's `cgen`); a note-on runs it. Host: the control stage of a voice 0.3-0.5 -> 0.1-0.2 (x10 host
  per mille).
- **The faders:** a mono track with no sends this block (the usual one) has its own fader loop (`fader_mono_ram`):
  its signal read once, no right side kept, no export mask, nine live values: 18 instructions a frame and no spill,
  against 24 and two stack loads.
- **VA held still:** a fourth form for two saws whose every ramp is 0 this call (pitches, shape and gains at their
  targets: a held note), the ramps out of the loop: fewer live values (its loop 191 instructions with 26 stack
  accesses, against 221 and 41).
- **WAVETABLE:** with POS and the warp still over the call (a held note), the frame pair, its fraction and the warp
  are worked out once a call, not a frame (the per-frame float-to-int, clamp and the warp's int-to-float gone).
- `cost_tables.h` from 0.1.8's bench (`tools/calibrate.py build/device_bench_0.1.8.txt`; the new drum models 21-45
  keep their host x 2.5 placeholders). The same sound: every bench item (691, the new drums in) rendered before and
  after, also with engine values and an LFO moved under the voices, and the starter project's export (8 WAVs):
  identical to the bit. RAM code 18,440 B of the app's (22,484 with the platform's) of 32,768.
  `tests/target_budget.txt`: VA 6,044 (its four forms summed), WAVETABLE 3,616 (the still loops beside the moving
  ones), the control tick 1,156 (the engine values' check inline).

**The 0.2.0 bench (2026-11-30, `build/device_bench_0.2.0.txt`, 763 items): no placeholders left.** `cost_tables.h` is
`tools/calibrate.py build/device_bench_0.2.0.txt` (0.2.1): every engine, KIT models 0-45, the 32 punch-ins at their
defaults and their tops, every insert; calibrate.py takes a measured row over its `HOST_KIT` / `HOST_PIN` /
`HOST_FXI` placeholder and reported none left. The new items, per mille of a core (device, before the 10 % margin):

| Item | device per mille |
| --- | --- |
| PHASER typical (6 stages) mono / stereo; dearest (12 stages, FDBK) mono / stereo | 24 / 46; 39 / 74 |
| SAMPLER mono / stereo (typical and dearest alike) | 39 / 63 |
| FUZZ / FOLD typical mono / stereo; dearest | 21 / 41; 24 / 48 |
| TRANSIENT mono / stereo, typical .. dearest (CLIP on) | 14 .. 18 / 17 .. 27 |
| GATE / TREM, any | 6-8 |
| RING MOD, any | 9-12 |
| KIT ANALOG / FM DRUM / MODAL, a voice (v4) | 20 (m26) .. 47; MODAL SHELL / TAUT / EDGE 63 / 60 / 56 |
| punch-ins page 2 (the dearer of defaults and tops) | 38 (DUB THROW) .. 111 (RISER) |
| mix empty / eight VA voices and the mix | 23.6 / 339 |

Against the host x 2.5 placeholders: the six inserts read 0.13-0.34 x them, except SAMPLER at 1.27 x (its three
biquads a frame cost the chip what the host's out-of-order core hides; the placeholder was x 1); the page-2 punch-ins
0.44-0.51 x. PHASER's table row is its 12 stages; `fxi_cost_pm` takes (stages + 6) / 18 of it (the 6-stage row is
0.62 x the 12-stage one). The 8 VA + mix row moved 427 -> 339 since 0.1.8 (0.1.9's round 3).

**The 0.2.3 bench and 12 tracks (0.2.4).** 0.2.3 read "mix 8va" 339 -> 615 and its voices stage 251 -> 380, the
tracks' 45 -> 68 (x 1.5), while every engine row held: the bench's mix item played a VA voice on each of
`GROOVE_TRACKS` tracks, 12 since part B, so it timed 12 voices and 12 faders under the 8-voice name (calibrate.py's
check takes 8). It plays `BENCH_MIX_VOICES` (8) on tracks 1-8 again, the other four set up and silent (the 12-track
machine's fixed walk in it), and `test_bench` checks the count. The mix items also start the send buses from rest
(lines cleared, idle): `mix_end` counts a bus's idle blocks only when it runs, so the lines the send and punch-in items
fill with noise, and a bus awake from the session before the bench, carried over into whichever mix rows came next
(0.2.3's "mixst empty sends" 108: about a DELAY and a REVERB with their buses). Real 12-track costs trimmed with it:
a kit track's fader values (VOL, PAN, both sends, RING's PITCH) asked `kit_locked` for each of its 11 or 22 lanes
through `project_track_lane` (a call and two divides a lane, 4-5 times a block); the lanes are walked in place now (a
byte's test a lane without an active lock); a silent track's insert slots are asked (`slot_live`, out of line) only
when it has one. `tools/target_budget.py` has two per-block rows that scale with the track count (the count x the
tracks, x the ticks): the tracks stage's walk 36,864 (0.2.3: 37,884; 1d199dc 3,144 a track, 25,152 at 8 tracks) and
the voices stage's tick 299,616 (3,121 a track and tick; 1d199dc 3,295); a change of `GROOVE_TRACKS` moves both.

The FX (slice 5A, after the cost pass), by the same calibration (a 256-frame block of a drum and bass loop at the
defaults, 2026-11-29, M3 Ultra). `fx_cost_est` and the `*_cost_pm` helpers hold these figures for the CPU meter:

| FX at its defaults | % of one device core, mono / stereo |
| --- | --- |
| SAT / CLIP smooth / CLIP grit / CRUSH / DUCK | 0.3 / 0.7 / 0.4 / 0.4 / 0.5 (stereo 0.6 / 1.5 / 0.8 / 0.5 / 0.6) |
| COMP punch / RMS | 0.7 / 0.6 (0.9 / 0.8) |
| EQ3 flat / three bands; DJ FILTER centred / moved | 0 / 1.3; 0 / 1.3 (1.3; 1.6) |
| CHORUS (2 voices) / VINYL / TAPE | 1.6 / 1.6 / 2.8 (2.1 / 2.0 / 4.2) |
| DELAY (PING, MOD 10) / with LOFI | 2.3 / 2.9 |
| REVERB (a third of the rate) | 3.1 |
| master: EQ flat + glue COMP + LIMITER / EQ on | 2.2 / 3.5 |
| punch-in while one sounds: CRUSH, CHOP, PUMP, RADIO / TAPE STOP, BRAKE, ROLL, WOBBLE | 1.5-2.9 / 3.1-4.1 |
| punch-in: STUTTER, SWEEP LP / HP, REVERSE, FREEZE, HALF TIME / PITCH DROP, OCTAVE DOWN | 4.9-6.2 / 7.5, 8.5 |

The typical inserts sit at or under 1 % on the mono path; TAPE (wow line, saturation, two-pole age, hiss) and VINYL
and CHORUS are the dear ones. DELAY is 0.3 over its 2 % aim (the default wobble and the second tap). How: the mono
path, neutral settings free (SAT MIX 0, DJ centred, EQ flat, DUCK idle), coefficients and LFOs at control rate (32
frames), state in locals (the outputs' and the lines' byte stores alias struct fields), shorter recurrences, the
reverb at a third of the rate. Punch-ins are momentary and one capture FX at a time, but on a busy pattern their 5-8 %
needs the headroom; they are the next to trim (their state, too, sits behind the capture's byte stores). The bench
leans high for recurrent float code (above).

**CPU MODE POWER (0.2.5, § Render).** 0.2.4's telemetry (`build/telemetry_0.2.4_songs.txt`, `_lofi.txt`) read core 1
35-45 points over core 2 every time (LOFI pattern B 110-127 % with underruns on about half the blocks, core 2 65-90 %;
TRAP 60-95 against 30-60), and core 1's correction about 1.75 against core 2's honest 1.2: the tail (sends, master
punch-ins, the master chain) ran there alone after the wait. POWER moves it to the second core a block late. The
balancer weighs each core at its ratio, so `r10.groove_mkload --check` (CPU MODE POWER by default, `--lowlat` for
0.2.4's path, `--ratio 1.75,1.2` for the device's corrections) shows the effect as fewer sheds and lower worst blocks,
the averages staying balanced (ratio 1: LOFI's worst block 99.9 -> 84.7 % on core 1, 8 -> 0 voices shed; SOUL 34 -> 9
shed; at 1.75 / 1.2: DENSE BEAT 3,193 -> 1,475 blocks over, LOFI 1,515 -> 1,374, SOUL 3,574 -> 2,986). The device's
reading is the test: core 1's ratio should come down towards core 2's.

**The device's answer (0.2.5, `build/telemetry_0.2.5_songs.txt`): no gain.** POWER moved the tail to core 2, and core 2
rose 30-40 points (its correction 1.2 -> 2.1-2.5) while core 1 fell only about 5: LOFI B still underran on about half
the blocks (core 1 105-127 %), TRAP unchanged (70-95 / 50-85 %), and nothing better to the ear. So the per-item bench
(one core, nothing beside it) does not explain the two cores in play. Three readings fit: the cores slow each other
when both run (the shared code cache, the flash, the SRAM bus: in 0.2.4 the tail ran alone); the costs are 1.5-2x
the estimate in ways one item at a time cannot show; or serial work nobody modelled (the sequencer, the events, the
dispatch, `mix_begin`, the faders, the job's hand-over). 0.2.6 measures instead of guessing, and goes back to LOW LAT
as the default (POWER stays on GLO CLICK K4):

- **The stage profile in play** (`core.h` `core_prof_t`; docs/REMOTE.md § Telemetry, version 3): every block, the
  first core's begin, seq, split, dispatch, voices, tracks, wait, faders, sends, punch-ins, master, click, a stashed
  tail run inline, and the whole block; the second core's hand-over latency, voices, tracks, tail and its whole job;
  on the clock (`plat_ticks24`, read by both cores), summed and their worst block per quarter-second window, with the
  window's underruns. `tools/device_telemetry.sh --prof` prints it each second. Its cost: 30-60 clock reads a block
  (2 a voice chunk, about 20 fixed), each a call through the hook to a register read (the bench's `micro TICK`
  prices it): about 0.1 % of a block, on all the time.
- **The contention rows** (docs/REMOTE.md § The bench, `cont`): 4 VA voices, the master chain with a SAMPLER, the
  REVERB, each on core 1 and on core 2, alone and beside a hog on the other core (a TAPE insert at its dearest and a
  stream through the pool): the factor says whether two busy cores cost more than the sum of one each.

**What 0.2.6 measured (`build/telemetry_0.2.6_prof.txt`, `build/device_bench_0.2.6.txt`).** The cores do not slow
each other (the `cont` rows x0.93-1.00): that reading is out. LOFI B in LOW LAT: core 1's voices 540-680 per mille,
its wait 110-170, faders about 100, sends 135, master 120, tracks about 45, the whole 1150-1290; core 2's voices
680-800, tracks about 60, its job 800-870; about 17 voices (KEYS 4, STRINGS 3, CHOIR 3, then one each on KIT BASS SUB
FLUTE MALLETS and two TEXTURE). The voices cost about 1.7x their estimate, while every single-engine row matches its
estimate and the 673 rows 0.2.4 and 0.2.6 share have a median ratio of 1.00. One row moved: "mix 8va" 348 -> 496, its
`mixst` stages summing about 366 (0.2.4: 354). On the host the same render costs the same in 0.2.4 and now (the 8va
block 11.76 against 11.82 us, the clock reads included: no new work in LOW LAT), so the extra is the chip's, outside
the profiled stages or in some blocks only. 0.2.7 adds what tells those apart, and what tells a song from its rows:

- `mixq` / `mixp` / `mixn` / `mixcp` (docs/REMOTE.md § The bench): "mix 8va"'s spread, its total with the bench's
  profile on and with the render's own clock reads off, each of the render's own stages.
- Each track's voice time in the telemetry (version 4: `vpool_t.trk_tk`, a clock read after each voice rendered a
  chunk, about 70 a block for 17 voices: about 2.6k cycles, under 0.2 %), printed a line a track by `--prof`.
- `cache` rows: 8 voices of one engine against 8 of eight engines (and with an insert each), against the sum of the
  same run's single-voice rows. A song's voices are many engines' code each block; the per-item bench runs one.
- `song`: the project in RAM played 2 s on one core inside the bench, per track: a song's own costs (locks, LFOs,
  envelopes, many engines) beside its rows.

**The code's size and place (0.2.7's build, `app/build/o2` and the ELF's symbols).** Flash code 622 KB in all; the
render's hot part: the engines 143 KB (STRINGS 19.5, KEYS 15.7, KIT 9.2 + ANALOG 10.4 + MODAL 7.0 + FM 3.9, BASS 10.1,
MALLETS 9.5, BRASS 9.4, SUB 8.2, ORGAN 7.8, CHOIR 6.7, TEXTURE 6.0, FLUTE 6.0, ENSEMBLE 5.0), the inserts 61 KB, the
punch-ins 57 KB, the pool and chain 16.5 KB, the mix 10.9 KB, the sends 8.6 KB, the master 1.5 KB (its LIMITER in
RAM). RAM code 22.5 KB (fm1-base's flash driver and the second core's start 4.6 KB; the app's 18.5 KB: VA 6.4 KB,
WAVETABLE 4.5, KIT's classic models 4.2, the LIMITER 0.8, FM2 0.7, the SVF 0.4, the up-samplers, the gains, the
faders, sends, peaks and the 24-bit conversion). The engines LOFI plays (KEYS, STRINGS, CHOIR, KIT ANALOG, BASS, SUB,
FLUTE, MALLETS, TEXTURE) are about 92 KB of flash code, all of it read each block; fm1-base states one instruction
cache for both cores (docs/SECOND-CORE.md) and not its size; the data cache is 8 ways of 4 KB (plat.h, the flash's
data goes through it too). RAM for more hot code: 0.2.7's 12 KB above the 8 KB spare (§ RAM and flash), enough for
about one or two of those engines' render paths, not for the set.

**0.2.9: the path (what must fit a block).** 0.2.8 on the device, LOFI B in LOW LAT (docs/CPU-STATUS.md): the first
core's own work before its wait 527 per mille (begin, seq, split and dispatch 47; its voices and tracks 480), the
second core's job 640, then the first core alone: faders 100, sends 135, master 120. A block is over when
`fixed + max(first core's leg, job) + serial` is, here 640 + 355 + the fixed part; neither core's own total says so.
So from 0.2.9 the split, the governor and the edit-time warning share that model:

- **The split** balances the two legs (§ Render), with a trim from their measured difference.
- **The governor's test** (`mix_end`): `pre = GOV_C1(the first core's group's voices and tracks + MIX_BASE_PM)`,
  `job = GOV_C1(MIX_BASE_PM) + GOV_C2(the second core's group; POWER: its tail)`, `ser = GOV_SER(the faders, the
  punch-ins on a track, the tail the first core ran)`; a leg is hot when its path (`pre + ser`, `job + ser`) is over
  `MIX_CORE_PM` (850 until 0.2.12; 0.2.13: 880 with render-ahead, and the note-ons' own cost a block, averaged, counts
  in the path: "0.2.13" below). `mix_t.pre_pm`, `ser_pm` are the raw parts, `path_pm` the longer path at the ratios
  (`r10.groove_mkload --check` prints them a pattern). One core: the whole estimate against the same line, as before.
- **The three ratios** (`core/govern.h`): each part against its own measurement, above. 0.2.8's one first-core ratio
  read x1.50 on LOFI B while the tables were right for single engines (recalibrated on 0.2.8's bench they moved 1-3
  %): the excess was the serial part's (the faders had no estimate at all, the conversion and the platform's own
  work none) and the mixed-engine cache cost, and scaling the first core's voices by it in the split is part of why
  they came out light.
- **The edit-time warning** (`core_fixed_pm`): the same paths from the project's fixed FX: the tracks dealt between
  the legs (POWER: the sends and the master start the job's), each track's fader, sends and master as the serial
  part (LOW LAT); `pm[0]` the path through the first core's leg, `pm[1]` through the job; either over 700: CPU HIGH.
- **The tables** (`voice/cost_tables.h`) are 0.2.8's bench, with `CT_MIX_FADER_PM` (a sounding track's fader: the
  "mix 8va" faders stage over its 8 tracks). The mixed-engine factor (the `cache mixed8` rows: x1.18-1.23 their sums)
  stays out of the tables: it depends on how many engines' code share the cache at once (one engine: x0.97), and the
  legs' measured ratios carry it; `tools/calibrate.py` prints it.
- **Cheaper serial work** (the same sum to the bit; host, LOFI B: the faders 4.27 -> 2.67 us a block, the split 0.42
  -> 0.28, begin 0.38 -> 0.34): a track whose fader and send gains hold over the block (nearly all, nearly always)
  takes no ramp, stores no faded copy and feeds its sends in the same pass (`fade_mono_k_ram`, `fade_st_k_ram`,
  `fade_send_k_ram`, 496 B of RAM code; a bus at 0 is left out; a mono track with no sends takes one peak of its
  input; instructions a frame on the chip: mono 21 -> 13, stereo 27 -> 19, with a send 50 -> 31, with both 50 -> 39); a
  track with no lock and no LFO in play reads its insert, fader and send values straight from the project
  (`trk_plain`, `fxi_values`: until 0.2.8 every slot's eight values came through the lock-and-LFO getter every
  block, most of what the block's begin cost live over the bench's); the split keeps its units.
- **0.2.12** moves most of the serial part into the legs (§ Render "The serial part made parallel"): `pre` gains the
  first group's faders, `job` the second's and the send FX (the split starts the job's leg with them), `ser` is
  what is left after the join: the master, the punch-ins and the target track's fader (and the send FX when no job
  ran them, a refused or dropped job's block). `core_fixed_pm` follows: each track's fader with the track, the sends
  on the job's leg, the master as the serial part. No new table constant (`CT_MIX_FADER_PM`, `CT_FXD_*`, `CT_FXR_*`
  are 0.2.8's; the DELAY's lag costs it one more tap read a half-rate sample: a full bench of 0.2.12 will say).
- **Measured the way it plays:** the bench's `live` / `livex` rows (docs/REMOTE.md § The bench) run the project in
  RAM through this whole path on both cores, governed and as written, and give each block's first-core time (mean,
  p50 / p90 / p99, worst, blocks over a whole block) beside every stage; `tools/device_bench.sh --only live,livex`
  takes about 25 s.

**0.2.13: the governor guarantees the block (the admission, the debt valve, the lines).** 0.2.12 on the device with
CPU MAX in RAM (`--only live,livex`): the bench's head line, then a reset, no crash record. Why (fm1-base
`device/main_fm1.c` `fm1_alnk0_irq`, the render-ahead path): the interrupt acknowledges its half, copies out the block
rendered last time (`audio_commit`), renders the next, and returns; the copy is good unless a new half came due
inside it, so while every render runs past one half the interrupt is pending again at each return and is entered at
once: nothing drops, nothing is counted, and the main loop never runs. No screen, no keys, no USB, no feed of the
watchdog (the main loop's alone), which resets the FM-1 after about 8 s. (fm1-base means to drop a half when the
commit fails, but the half it tests is read at the interrupt's entry, after the lateness, so the test passes
however late the render was: docs/CPU-STATUS.md.) It came with 0.2.12's render-ahead trial: without it the interrupt
acknowledges the missed half after the render and the main loop keeps what is left of each half. Not the bench's
doing: any project whose blocks stay over a block does it in play (the governor shed released voices only, one a
block, and trusted an estimate the main loop could no longer correct). The parts, in `core/core.c`, `core/mix.c`
and `voice/pool.c`:

- **The lines** (`core/mix.h`, keyed on fm1-base's render-ahead through `GROOVE_AHEAD`, `groove.h`: the device's
  build passes `FM1B_AUDIO_AHEAD`, the host's tools take what `app/fm1.toml` ships with and `tools/test.sh` checks
  that): `MIX_CORE_PM`, the steady path, 880 with render-ahead (850 without); `MIX_CHORD_PM`, one block with its
  note-ons' own cost, 1500 (950 without: a late block is a dropout there). Why these: the render's budget is 960
  (`CORE_BLOCK_PM`: the block less the platform's output stage and copy, about 20, and a little for the main loop);
  a steady block at 880 gives back 80; a chord block at 1500 owes 540, repaid in 7 blocks (40 ms: a sixteenth at
  140 BPM is 18 blocks) and under where the valve starts to steal (600).
- **A note-on's own cost** (D2): the device's `noteon` rows (0.2.10, LOFI B) read 25-65 per mille for an engine's
  first note in a block (its code out of the cache) and 8-23 for the next ones; the worst block's 9 + 7 note-ons
  cost 316 that no estimate held. `tools/calibrate.py BENCH --noteon build/device_bench_0.2.10_lofi_b.txt` writes
  them by engine (`CT_NOTEON_COLD_PM`, `CT_NOTEON_WARM_PM`; an engine with no row takes its `NOTEON_NEAR` engine's
  since 0.4.4, BRASS as STRINGS, ORGAN as KEYS, ENSEMBLE as VA, else the dearest measured; the 0.4.4 dev bench
  strikes all three, so the next calibration has their own). The split deals each unit its notes' cost (cold: the first of its engine in the block),
  the governor's sums take it (each leg's estimate against its time), and a new note's steady cost counts only when
  it takes a voice more (`vpool_note_adds`: a legato slide, its own note or drum struck again, a track at its cap or
  a full pool take one over). The steady path counts the note-ons' cost a block averaged over 64 blocks
  (`core_t.non_avg`): a dense passage has it every block.
- **The admission** (`core.c` `admit`, before a block renders; r10's rule: steal the oldest, released notes first,
  then the oldest held, with a short fade; new notes always sound; the meter flashes). The path as the estimate has
  it with the block's new notes: steady (new voices in, the note-ons' average) against `MIX_CORE_PM`, and this
  block with its note-ons' own cost against `MIX_CHORD_PM`. Over either: `vpool_cut` on the leg that is over
  (released melodic, released kit, held melodic, held kit; the oldest of each), until it fits or the leg has none
  left. A cut voice ends as a note-on's steal ends one: off at once, its last output fading under `TAIL_K` (5 ms),
  nothing more of it rendered (a shed voice renders its 5 ms fade). It acts on a block with notes, or when the shed
  below found the path over with no released voice left (`mix_t.over`: held notes alone are over the line). A path
  that drifts over with released voices sounding stays the shed's (`mix_end`: one released voice a block and leg,
  faded). `mix_t.noshed` (the bench's livex): none. The export: none (its ratios are 0).
- **The debt valve** (`core.h` `core_valve_t`, after a block; measured, not estimated). Each render's time on the
  clock (`CP_TOTAL`) into a debt, per mille: `debt = max(0, debt + time - 960)`: what the renders are behind, 0
  exactly when the main loop runs again; `run`: blocks in a row with a debt. Steps:
  FAST (debt >= 600, or run >= 16: 93 ms without the main loop): an eighth of the debt is to come back a block; what
  the steady block's margin under 960 does not give of it is stolen (`vpool_cut`, either group, 4 voices a block at
  most; a voice's worth is its estimate at this block's own measure, no ratio of the main loop's).
  DEEP (debt >= 1000: the block render-ahead absorbs is used up): voices stolen until the steady block is at 500.
  MUTE (debt >= 2000, or run >= 64: 0.37 s): stealing did not help (the load is fixed FX, or the estimate is far
  out). The block's output fades to nothing, every voice ends, and for 43 blocks (0.25 s) the render runs the
  sequencer and MIDI out only (`mute_block`: no voices, inserts, sends or master; `mix_hold` drops what one block
  hands the next and rests the send buses), then plays on (new notes; the first block fades in). The hold doubles
  each time it comes again within 4 s (to 2 s). That is the answer for a load of fixed FX: there is nothing to
  steal, and a few FX bypassed would change the mix in a way nobody could read, so everything rests, the meter
  flashes, and the main loop has nearly all the time to let r10 take an FX out. One core, POWER, nothing shed
  (`noshed`: FAST and DEEP off, the mute armed): the same measure. Armed by the app on the FM-1 only
  (`core_t.vlv.on`): the host's clock is the computer's (a stall of the process would read as a late block).
  A window with muted blocks feeds the governor's ratios nothing (`core_acc_t.mute`).
- **Cheaper note-ons** (D3, the same output): a note-on zeroed its lane's value cache, so every note mapped the
  lane's 19-23 chain values from scratch (two envelopes' curves, the filter's log), each note of a chord again: now
  read again only when a lock is or was on the lane, and mapped only where a value moved (`lane_again`); a note's
  full-rate cost (`full_pm`, up to ten value reads) once a block and lane, where the split asked it and the note-on
  again (`lane_full`, `vpool_t.blk`); the note-on hands the note it built to its first control (`engine_note`
  once); the DUCK slots' walk a note-on from the block's begin (`mix_t.ducks`); KEYS worked out its model's loudest
  harmonic sum (96 phases x 8 harmonics, a per-model constant) at every note-on: once a model now. Host, a chord's
  notes, warm, with the split's question: KEYS 1289 -> 316 ns a note, KIT 346 -> 206, VA 293 -> 169, FM2 374 -> 257,
  BASS 564 -> 449, STRINGS 507 -> 377, BRASS 422 -> 311. What is left of BASS and STRINGS is the string itself (the
  line's 2,048 / 2 x 1,024 samples cleared, three or four `fm_powf`, the body's filters): not waste. The tables'
  note-on figures are 0.2.10's (before this): a `noteon` bench of 0.2.13 will lower them.
- **Seen:** the bench's live rows have a valve row (`live LOWLAT valve debt D admit A fast F deep E mute M`); a
  livex the valve muted ends there (`livex LOWLAT abort blk N debt D`); every other bench item runs with the valve
  off and the bench itself rests 8 blocks after 64 late ones in a row. The log: `groove valve debt D mute M`,
  `groove steal admit A fast F deep E`. `r10.groove_mkload --check` prints the voices stolen at admission, the
  dearest block as the admission saw it and the largest step between two output samples. Unit suite `valve`.
  Host load tests at ratio 1, before -> after (shed + stolen at admission; blocks over; largest sample step): CPU
  MAX 240 + 0 -> 8 + 293, 871 -> 15, 0.082 -> 0.077 (its path 137 % -> 82 % avg); DENSE BEAT 100 -> 19 + 30, 9 -> 0,
  0.198 the same; LOFI 9 -> 5 + 16, 1 -> 0; SOUL 117 -> 32 + 87, 31 -> 7; SEQ TORTURE 2 -> 3 + 0; TRAP and 64
  PATTERNS none. The export's renders are bit-identical.

**0.4.4: the tables from 0.4.3's bench, and cheaper loops (the same sound).** `voice/cost_tables.h` is
`tools/calibrate.py build/device_bench_0.4.3.txt` (its engine rows agree with 0.3.6's to 0.97-1.04, the median
1.00, so placement is not what moved them). The old tables were 0.2.8's: STRINGS bowed 89 -> 68 a voice, PIANO 57 ->
39 and HORN 110 -> 70 (their placeholders), CHOIR of four 101 -> 94, the FX drums 46-52 117-192 -> 38-69, MALLETS
by model (`CT_MALLETS_PM`: 25-26, CHIMES and BELL 32), the DELAY 33 -> 46, a lowered track's set 16 -> 23 (22 kHz)
and 24 (11 kHz) from the lone-voice rows, the punch-ins from their own rows with the guard in them (FREEZE 35 -> 53,
REVERSE 34 -> 54, CRUSH 49 -> 64, RADIO 55 -> 71; `CT_FXP_GUARD_PM` 0), the note-ons from 0.4.3's (KEYS cold 72 ->
34, warm 26 -> 8: a four-note chord 150 -> 58), the empty machine 36 -> 45. The render's changes, each the same
samples to the bit on the host (the load tests, STRESS 12, the bench's every row, the FX clips, the chord clips,
the knob sweeps): the SAMPLER insert's filters and history in locals, a loop for each of mono / stereo and DRIVE
off / on; nine punch-ins (SWEEP LP / HP, KILL MID / HI, RADIO, RING, CRUSH, CHOP, PUMP) held alone get a loop of
their own; CHOIR and BRASS run their singers / players as passes into a buffer (the sum in the same order), then the
rest (CHOIR's formants as a pass each, worked out again only when the eased vowel, gender or pitch moved): 339 ->
253 instructions a frame for four singers, BRASS 291 -> 194 for three players, in the target's listing; WAVETABLE
reads one frame when POS sits on one; FM2's control hook is skipped while its index envelope sustains and the values
hold, HORN's like every pure engine's; BASS works out its read's four weights only when the delay moved; ENSEMBLE's
BODY divide once a block when BODY holds; the master LIMITER at unity (nothing over the ceiling, the window and the
queue at 1) only moves its delay; TAPE's head in locals. Host bench (% of a core): BASS 6.4 -> 5.0, FM2 3.4 -> 2.9,
WAVETABLE at its dearest 13.4 -> 11.3, SAMPLER mono 3.3 -> 2.8, RADIO 5.8 -> 4.7, PUMP 4.9 -> 4.0, RING 6.8 -> 5.9;
CHOIR and BRASS read slower on the host (6.8 -> 13.3, 5.2 -> 6.3: the computer ran the four formants / three players
side by side in its vector unit, which the chip has not): the device decides. Release image 691,380 B (45,832 B
left), SRAM 14,780 B free (RAM code +724: WAVETABLE's one-frame loops, the LIMITER's; CHOIR's slots +72).

**1.0 on-device calibration.** The full FM-1 run supplies ACID, CIRCUIT, CODEC and all sounding engines'
note-on costs. The reduced-rate KIT rows price each model separately. Subtract the CLEAN interpolator once
per track and rate before sharing out the measured cost. Four hits on mutually choking hats leave only one
sounding voice. The split, admission and the triggered voice use the same model and rate. The lean VA estimate
also covers eight separate tracks using the voice stage of the eight-VA mix. SAT and smooth CLIP interpolate
between the typical and maximum costs as drive rises. SAT with TUBE or TONE uses the maximum. The live CPU correction,
admission thresholds and debt valve remain in force.

## Per-track voice chain

Engine -> SVF -> amp ADSR x velocity -> volume and pan (the track's, a kit sound's on top). Code: `app/src/voice/`.

- Control ticks of 64 frames (`GROOVE_CTL`, 1.45 ms): the LFOs run, each voice reads its lane's live values once
  (base or lock, plus the LFOs), runs its envelopes and sets targets for its filter coefficients, amp and pan,
  which it reaches by a straight ramp over the tick: locks, knobs and LFOs never zipper. A lane's inputs are mapped
  (the exp curves) again only when one moved. Engines get the same tick (`engine_control`) to ramp their own
  parameters, and `engine_note_t.getf` for values finer than a raw step (engines/engine.h). An engine's own
  per-block values that sit inside a feedback loop ramp a sample at a time too, with their smoothing counted in
  frames, not calls (the pool splits a tick at every event): BASS's loop gain and loop filter once stepped at
  note-off, and the pickup's velocity term made each step a click (0.14-0.48 a sample; now under 0.01).
- Filter (FILTER 16-21): CUTOFF 20 Hz - 18 kHz (exp), RESO (to Q ~17: k >= 0.06, so it rings but never
  self-oscillates; the input drops by 1 / (1 + RESO) so the level cannot run away), TYPE LP / BP / HP, KEYTRK
  (0-100 %: an octave an octave at 100, about C4), ENV (+-100 %: +-7 octaves of the filter envelope), VEL (+-100 %:
  velocity 1 sits 4 octaves from 127). Trapezoidal SVF, drive-free. Bypassed while it would do nothing (LP, 17 kHz
  up, no resonance, no env / vel / key amount: kit voices stay cheap); it warms up on its input when it comes in.
- Envelopes (FILTER ENV 24-29, AMP ENV 32-38): ATK 0.5 ms - 10 s, DEC and REL 1 ms - 20 s (exp), SUS 0-100 %,
  A CRV and D CRV (-100..+100). Each stage runs a straight time and bends it: bend(x, k) = x / (x + k (1 - x)),
  k = 2^(curve / 20). D CRV +50 (the default) gives the exponential-feel decay and release, which still end at
  their time; A CRV +20 a snappy, slightly convex attack. A note-off releases from the level reached (no jump); a
  retrigger attacks from where it is. AMP VEL (0-100 %, default 100): gain = 1 - VEL (1 - velocity / 127).
  Defaults leave an engine as it is: the filter open, AMP S 100 % R 152 ms; FILTER ENV D 235 ms S 0 R 152 ms.
- **PITCH ENV (0.3.13; TRACK ids 93-96, `chain.h` `CH_PE_*`, `pool.c` `penv_*`): a pitch envelope on every melodic
  track.** AMOUNT (-48..+48 semitones, 0 = off), ATTACK (the envelopes' ATK map, 0.5 ms - 10 s; its minimum is no
  attack at all), DECAY (the envelopes' DEC map, 1 ms - 20 s; default 147 ms), CURVE (-100..+100 as A CRV / D CRV,
  default +50: fast, then slow). At a note-on the voice's pitch offset starts at 0, goes to AMOUNT over ATTACK
  (1 - bend(1 - t, k)) and comes back to 0 over DECAY (bend(1 - t, k)); with ATTACK at its minimum the note starts
  AMOUNT away and falls or rises onto its pitch over DECAY (the drop into a bass note, the chirp on a pluck). It is
  added to the tuning the engine is handed (`engine_note_t.pitch`, where PITCH, FINE and an LFO on PITCH already
  arrive), at the note-on and on every control tick while it runs (1.45 ms; the engine eases between as it does a
  vibrato: no steps heard, nothing to interpolate), so every engine has it from one implementation. The note plus
  the offset stays inside what a PITCH of +-24 could already reach from the keys (-24..151), so no engine is handed a
  pitch it never saw. The four values are read at the note-on and kept for the note (20 B a voice): a lock on a step
  is that note's for its whole fall, past its step (like RATE and GRIT); a knob turned under a held note counts
  from the next note. It restarts where the filter envelope does: every fresh voice and a legato RETRIG; a legato
  SLIDE (BASS and VA with GLIDE, SUB and FLUTE LEGATO) lets it run on. AMOUNT 0: nothing runs (one compare a tick
  and note-on), the samples are the same to the bit (unit suite `pitch`, five engines); while it runs the engine's
  control hook is called every tick, as under an LFO on PITCH (not in the governor's tables: a few float operations
  and the hook, at most for ATTACK + DECAY of a note). Not on a KIT's voices (a drum has its own sweep) and not on a
  track out over MIDI: ENV has no PITCH ENV bank there (§ Controls) and the pool skips a kit voice whatever the
  track's values say. Lockable; not LFO destinations (`PF_NOMOD`: the DEST lists are as they were); no CC. An engine
  change's remap by name (below) never lands an engine's ATTACK or DECAY on them (`remap_id` stops before id 93).
  **Old projects:** the ids were spare and `project_clamp` kept them 0, so a project from 0.3.12 or before holds 0
  in all four: AMOUNT 0 is off (it sounds as it did), ATTACK 0 is its minimum, DECAY's raw range is -64..63 so that
  0 is its default (the same map and display as the other envelopes' DEC), and CURVE 0 is a straight line (a new
  project, a new track and RESET ALL give +50). Nothing is rewritten on load: 0 is inside every range.
- An engine's own start for the chain (0.2.21; `engines/engine.h` `engine_start`, `seq/project.c`
  `project_set_engine`): a track that gets an engine (a new project's tracks, the picker, GLO's ENGINE) starts
  each chain value the engine names at the engine's, every other at the registry's as before. PIANO names the amp
  REL, 517 ms (raw 80): under the registry's 152 ms a note is gone 60 ms after the key and neither its damper nor
  its note-off noise is heard. A change of engine moves a named value from the old engine's start to the new
  one's only while it still sits on the old start: a value the user has turned is kept. Nothing is applied on a
  load: a saved project plays as saved (a project from before 0.5.0 has its releases carried over once: below).
  The other struck and plucked engines need no start of their own since 0.5.0 (below): the registry's 152 ms is
  the REL their damper was made for. A KIT's envelope is one-shot.
- The amp envelope is the chain's on every engine, its release too (0.2.18; `engines/engine.h` `ENGINE_REL_MS`,
  unit suite `amprel`). An engine keeps sounding for as long as the chain's release runs, so REL is heard over its
  whole range. The engines with a breath or a bow of their own (BRASS, FLUTE, CHOIR, bowed STRINGS) used to let it
  go at a fixed speed and were silent about a tenth of a second after the key whatever REL said: now their own
  release (a T60) is the instrument's natural one or three times the amp REL, whichever is longer (the pool hands
  the engine the amp REL in ms with the note, `engine_note_t.rel`): the level heard is the chain's envelope (the
  breath has fallen 3 dB half way through it, 8 dB at its end) and the tone darkens under it, as a player's does
  letting a note go. Read at the note-on: a REL turned under a held note counts from the next one. Nothing else
  had a release of its own: VA, SUB, ENSEMBLE, ORGAN and TEXTURE sound until the chain ends them; FM2's
  own envelope is its modulation index (the tone, not the level). ATK, DEC and SUS are the chain's alone
  everywhere (an engine's breath or bow onset is slower than a fast ATK: the instrument's nature).
- **The amp REL is the only release, on every melodic engine (0.5.0; `engines/engine.h` `engine_rel_q`,
  `engine_damp`; units `amprel`, `relmig`).** Until 0.5.0 the struck and plucked engines closed their own damper at
  the note-off (BASS RELEASE, KEYS RELEASE, PIANO RELEASE, MALLETS DAMP; plucked STRINGS a hand of its own, from its
  DECAY): the shorter of it and REL was heard, so REL above the damper's time did nothing (the owner: "I increased
  the release in the amp env and nothing changed for the bass"). Now those knobs are gone and the damper follows
  REL: at the note-off its T60 is the damper the engine's knob held at its default, times REL over the REL a track
  of the engine starts with (`engine_rel_q`: the registry's 152 ms; PIANO's start 517 ms). So a track at its start
  values plays as it did to the bit (the stock sound set and a new track sound as before), and REL scales the
  release over its whole range: the amp envelope always ends the note at REL, the damper inside it.

  | engine | damper's T60 at the note-off | share of REL |
  |---|---|---|
  | BASS | 71 ms at REL 152 ms (the old RELEASE's default); the loop's top halved first, as the fingers do | 0.47 |
  | KEYS | 157 ms at 152 ms; the strike's partials sooner (1 / sqrt of their ratio); the clav's felt half that | 1.03 |
  | PIANO | 150 ms in the middle at REL 517 ms; up to 2.7 x in the bass, none above G6 | 0.29 |
  | MALLETS | 1.05 s at 152 ms; the upper modes sooner | 6.9 |
  | STRINGS plucked | each MODE's hand at 152 ms: PIZZ 320 ms, NYLON 160, STEEL 180, ELECTRIC 200, HARP 5 s, KOTO 2.5 s (the shorter of it and the string's own ring after the hand, from DECAY, as before) | 2.1, 1.05, 1.18, 1.32, 33, 16 |

  Short REL: the string, tine or bar is stopped the way a hand or a felt stops it (the upper partials first), never
  with a click: a damper changes a loop gain the render eases over about 10 ms (BASS, plucked STRINGS) or a decay
  rate (KEYS, PIANO, MALLETS), and its T60 has a floor (4 ms; PIANO 10 ms). Long REL: a damper is never slower than
  the note was dying already (BASS's loop gain since 0.5.0 too: a mute longer than the held string's T60 used to
  lengthen it), so the note rings out at the instrument's own decay and the envelope fades it at REL: a held pedal's
  ring. The shares differ because each engine's old default damper was its instrument's (a felt upright's damper is
  quick, a mallet bar's ring long): kept, so that a project's default sound did not move. Read at the note-on, as
  the breath engines read theirs (a lock on REL is that note's; a REL turned under a held note counts from the next
  one). The voices live as long as REL says (the pool's released voices are the governor's first to shed,
  `shed_mask`; the cost tables are per voice and need no change).
- The amp SUS on a struck or plucked engine (BASS, KEYS, PIANO, MALLETS, STRINGS in a plucked MODE; 0.5.0): its
  notes decay by themselves, there is no sustain to hold, so the ENV page shows SUS dimmed (`nav.c` `sus_idle`,
  the way STRUM's idle knobs are: it still turns, and a project that has it under 100 % plays as saved). ATK, DEC
  and REL stay live.
- **Old projects keep their releases (PROJECT_VERSION 20, 0.5.0; `core.c` `rel_migrate`, `seq/project.c`
  `project_rel_track`).** A file of version 19 or older loads with `project_t.chain.mig` set (`PRJ_MIG_REL`: a note
  to `core_reload`, never in a saved file); `core_reload` then, after the bank's sounds are read
  (`sets_migrate`), goes through every pattern: its sounds (written out, named or the default) and its locks. Each
  BASS, KEYS, PIANO, MALLETS and plucked STRINGS track gets the amp REL whose release carries the energy the old one
  did (`engine_rel_match`: the chain's envelope at the old REL over a damper of the old knob's time, against the
  envelope at the new REL over the damper the new REL gives, both under the instrument's own ring at C4; the
  nearest raw step, a REL step being 8 %), its freed knob the new knob's default, an LFO that went to the old knob
  sent to REL. A step locked on the old knob or on REL gets a REL lock that plays its release (its own values: its
  locks, else the track's; the old knob's lock goes; none when it comes out at the track's new REL); a REL lock on
  a STRINGS step whose MODE is locked is dropped (which release it had is the lock's: counted). Each pattern is
  written back as it was written (`commit_from`); a pattern the bank has no room for keeps its bytes. The log's
  `groove rel moved N dropped D` counts the last load's locks. A track at its start values is untouched (the match
  of the start is the start: a project never moved off them loads byte for byte). Older firmware refuses a 20.
  Unit `relmig`: `tests/unit/v19_project.h`, a version 19 file written by 19519a3's own code (the five engines,
  three patterns: their own sounds, a named set, locks on the old knobs and on REL, short REL over long dampers and
  long REL over short ones) with the levels it played in that tree, measured again by the same code
  (`relmig_play.h`, 23 ms windows, each track alone): the held windows match to 0.05 dB, each release's energy
  within 0.5 dB (measured: 0.38 dB at most), its first 100 ms within 1.5 dB, its length to -40 dB within two
  windows. Energy, not samples: the damper and the envelope share the release in other proportions now, so a
  residual against the old samples would measure that, not the release; 0.5 dB of energy is about 12 % of an
  exponential tail's length, under what tells two plays of a damped note apart.
- A kit voice's amp envelope is one-shot: the note-off does not release it (drum models end themselves); A, D and S
  still shape the hit, so REL does nothing on a KIT track (flagged for review).
- LFOs (40-46, 48-54, 56-62): SHAPE (SINE TRI SAW SQUARE S&H SMOOTH), RATE 0.05-40 Hz (exp) while SYNC is FREE,
  DEPTH +-100 % of the destination's whole range, DEST (OFF or a lockable parameter the track has now: a grouped
  picklist, `core_dests`: OFF, TRACK (PITCH FINE RATE GRIT), ENGINE (the engine's own ids only; none on MIDI), FILTER,
  F ENV, AMP ENV, LFO 1-3, INSERT 1 / 2 (the slot's type's), MIXER, and on a KIT the selected sound's DRUM and KIT
  ids; the knob strip shows the name, with F / A / 1-3 in front for the envelopes' and the LFOs'),
  SYNC (FREE, 8 bars .. 1/64 with dotted and triplet 1/4 and 1/8; a synced FREE LFO restarts at its phase when the
  transport starts), MODE (FREE; RETRIG: restart on every note of the track; 1 SHOT: one cycle from the note, then
  hold), PHASE (the restart point). One set per track, not per voice. A KIT track's LFO on a DRUM / KIT id (112-127)
  moves that parameter of every sound of the kit (each sound's own value plus the offset; the range sound 1's
  model's: a model's id 0 is always TUNE, 1 DECAY); the list names them after the selected sound's model. A drum
  model reads its parameters at the hit, so the LFO's value lands per hit. On a track that is no KIT those ids are
  nothing (the pool ignores them).
- An engine change (and an insert's TYPE change: the same within the slot) remaps by name (`core_set_engine`,
  `core_set_insert`, core.c `remap_id`): every LFO DEST and every p-lock of the track's melodic lane on an id the
  change took away goes to the new table's parameter of the same 6-character name (TONE -> TONE, OCT -> OCT,
  DECAY -> DECAY; then the TRACK and MIXER names: an engine's FINE -> FINE, a kit sound's PAN -> PAN), else an
  engine's or a drum's PITCH or TUNE goes to the track's PITCH, else the DEST turns OFF and the lock goes. A lock's
  value keeps its place in the range (the same value where the ranges agree, or both are semitones). Done in the
  playing pattern and a queued one (the render held off), then in every other pattern of the bank (the spare slot,
  only while nothing is queued: a pattern queued meanwhile keeps the old ids). Locks under other ids can take more
  bytes, so the bank's room is checked first (0.3.6: the same pass with nothing written) and a change it has no
  room for is refused whole: MEMORY FULL, the engine or the insert as it was (§ Storage, The bank at its end). UNDO's snapshot is dropped when locks
  moved (it would bring the old ids back); the engine change itself has never been undoable (UNDO is the pattern's). Modulation adds to the live value (clamped
  to the range) and is never written into the base or a lock. An LFO may move another LFO's parameters (a tick
  late for a lower-numbered one). Defaults: LFO 1 on CUTOFF, 2 on VOL, 3 on PAN, at depth 0 (which costs nothing).
- Envelope and LFO feel match a modern wavetable-synth reference: exponential-feel curves, snappy attacks.
- No denormals: filter states and ramps flush below 1e-20; a voice ends at exact zero.

## Engines

**1.0** keeps the registered defaults. MALLETS follows SPREAD while a bar rings, preserving
phase and calculating each upper mode's damping from its shifted frequency on a DECAY turn.
A SUB click can ring into a retrigger but its stored energy is bounded. A BASS slide updates
the string's damping at the new pitch. Above its default, HORN DROOP bends sooner in the release.
At reduced rates, the CIRCUIT hats keep their filters inside the available band so CHICK
and SWISH still have a distinct high end and a bright TONE keeps SNICK and FIZZ audible.
The listening checks cover all three engine rates.

| Engine | What it is |
| --- | --- |
| KIT | 11 drum sounds, one per black key (above) |
| BASS | a string bass model built from scratch that can sound like a bass guitar: finger / pick / slap, pluck position, pickup tone, palm mute, fret noise (subtle at its default, a long scrape at 100 %); BODY (0.5.0, RELEASE's place): a hollow wooden body, a 160 Hz resonance (Q 3.3) lifted and the bare string taken down, the level kept (0 % the electric string as it was; knob_reach 6.7 dB) |
| VA | 2 oscillators (SAW PULSE TRI SINE, polyBLEP), one SHAPE knob every wave answers (pulse width, a second saw slid against the first, the triangle's skew, the sine's phase bend), OSC 2 octave / semitone / detune and hard sync (band-limited restart), a sub square (-1 or -2 oct), noise; OCT and FINE for the whole voice. GLIDE (0.2.18, id 13; 0 - 1 s, 0 off) and G MODE (id 14: LEGATO, RETRIG; the pool's, not lockable): below |
| FM2 | 2-operator FM: modulator SINE / HALF / ABS at ratio 0.25-16 + fine, carrier ratio 0.5-12, INDEX + its own index envelope (ATK DEC SUS), feedback, velocity and key scaling of the index; the index is held under Nyquist folding |
| STRINGS | BOWED: a section or a solo of up to three polyBLEP saws with a bow-position comb, a bow-following low-pass, bow-hair noise and a body that SIZE slides from violin to double bass; PIZZ (the plucked mode until 0.2.14, unchanged): a Karplus-Strong string (16-bit float lines: in tune within 5 cents) through the same body; 0.2.15: NYLON, STEEL, ELECTRIC, HARP, KOTO on the same string, each with its own pluck, losses and body (its own STRUM until 0.4.1: § Strum) |
| BRASS | trumpet, horn, trombone, tuba, a sax-like reed; solo or a section of saws through a breath-ridden low-pass, a lip-attack overshoot, a scoop, a bell formant, mutes (straight, cup, harmon) |
| KEYS | four instruments, told apart by the numbers (`tools/keys_timbre.py`, test_keys.c): TINE a tine electric piano (a round near-sine with a strong 2nd harmonic from an asymmetric pickup, a bell ping at a stretched 7th and a strike tick, a bark of upper harmonics on a hard hit that fades as the note does, T60 6.5 s at C4); REED a reed electric piano (odd-rich, square-ish and nasal even when soft, a growl that lifts harmonics 7 and 9 by 10 dB and more on a hard hit, a clank, a quick first decay, T60 2.8 s); TOY struck metal bars (no harmonics: bar modes x2.756 and x5.404 and a twin a few cents sharp, bright, T60 1.1 s, almost no body); CLAV a plucked keys through two pickups. RING (0.5.0, RELEASE's place): how long the strike rings against the note, the bell ping and the tick (TOY: its bar modes; CLAV: its brightness snap) x1/8 .. x16 of the model's, the model's own at its default (48 %; knob_reach 7.1 dB). Modal: the fundamental as a unit phasor, the pickup's harmonics from it by the sine recurrence at per-model table weights (soft / full bark, ramped per block, fading as a^p), up to three strike partials as damped phasors; harmonic k is capped at 2 / k of the fundamental (no harsh state). Amplitude tremolo (the contract is mono: LFO 3 on PAN for a pan tremolo) |
| MIDI | no sound: the track's notes go out over USB and BLE MIDI on its channel |
| SUB | (id 8) a tonal sub bass for real bass lines: WAVE sine .. triangle .. rounded square, HARM (2nd and 3rd for small speakers), DROP / D TIME (a pitch drop on the attack), GLIDE, CLICK / C TONE, DRIVE (a mix-in: clean at 0), TONE; MODE LEGATO (one voice, overlapping notes slide), RETRIG (one voice, a new attack gliding from the last pitch), POLY (4 voices) |
| ORGAN | (id 9) a drawbar tonewheel-style organ: 9 drawbars (16' .. 1', 0-8) as sine partials, single-trigger PERC (2ND / 3RD, FAST / SLOW, P LVL), key CLICK, LEAK, the scanner vibrato / chorus (VIB V1-3, C1-3) in the post hook; up to 8 voices |
| MALLETS | (id 10) modal struck bars, tines and bells: MARIMBA, VIBES, KALIMBA, STEEL PAN, GLOCK, XYLO, and (0.2.18) CHIMES and BELL, each its own mode ratios and decays (the bells: below); HARD (the mallet), POS, DECAY, SPREAD (0.5.0, DAMP's place: the upper modes' ratios to the first ^0.35 .. ^1.8, drawn in toward a harmonic bar or spread out to a gong's; each moved mode rings as one there would, the damping growing with the frequency; the model's own tuning at its default, 70 %), RESON (the tube / box / shell), TREM / T RATE (the motor) |
| ENSEMBLE | (id 11) a 70s divide-down string machine: 8' and 4' saws with a VIOLIN / VIOLA / CELLO tone balance and TONE, the chain's slow envelope, and per track (the post hook) BODY and the three-phase ensemble (DEPTH, RATE) |
| FLUTE | (id 12) the breath-driven flute family, a source-filter model: FLUTE, ALTO (low flute), PAN pipe, RECORDER, WHISTLE; BREATH, TONE, OVERBL (to the octave register, always clean), CHIFF, breath VIB (V RATE, V DLY), MODE LEGATO (slurs over SLUR) / POLY |
| CHOIR | (id 13) a small section of formant voices: VOWEL (OO OH AH EH EE MM), GENDER (bass .. soprano formants), SIZE 1-4 singers with SPREAD (detune, entry), BREATH, VIB / V RATE, SOFT (the onset), TONE |
| (retired) | (id 14) WAVETABLE until 0.5.2: removed for the flash (r10, 2026-12-09); the id is never reused (`ENG_RETIRED14`, in no list); a project's track on it loads on VA (below) |
| TEXTURE | (id 15) a played lo-fi bed: VINYL, TAPE, RAIN, ROOM, RADIO, FIRE; DENSITY, TONE, LEVEL, MOTION, MIX; a held note is a running bed |
| PIANO | (id 16, 0.2.20) a felt upright: a bank of up to twelve damped phasors a voice (the string's stretched partials, the twins of a second string, the case's knock); FELT, TONE, DECAY, STRIKE (0.5.0, RELEASE's place: where the hammer meets the string), AGE, HAMMER and PEDAL (the mechanism's noise, mix-ins), VEL, OCT: below |
| HORN | (id 17, 0.4.0) a horn section as a synth, the KIT's old horn sound effect pitched from the note: one to three polyBLEP reeds (VOICES; each a saw to a narrow pulse: REED) SPREAD from a unison to a chord (a fifth over, a fourth under) and DETUNEd against each other, a band two octaves or so over the note mixed over them (BODY: the honk), a low-pass (BRIGHT); BLOOM starts the pitch under the note while the tone opens, DROOP lets it fall and close through the chain's release. 8 parameters, 124 B a voice, no slot, 4 voices |
| ACID | (id 18, 0.5.6) a squelchy mono bass synth: a saw or a square shaped from a saw (WAVE) into a resonant diode-ladder-style low-pass (CUTOFF, RES up to self-oscillation over its top 5 %), opened by a decaying envelope (ENVMOD, DECAY: the filter's only); a step's ACCENT is louder with a short sharp sweep that stacks on accents in a row (ACCENT, the amount); DRIVE a level-matched clip mixed in; GLIDE (60 ms) and MODE LEGATO / RETRIG / POLY as SUB's. 9 parameters, 128 B a voice, no slot, one voice (6 in POLY) |

**VA's GLIDE (0.2.18, `engines/va.c`, `voice/pool.c`).** At 0 the engine is the four-voice poly synth it was, bit
for bit (the renders null against 0.2.17's). Above 0 the track plays one voice (`cap_of`) that slides to each new
note the house's way (BASS, SUB): the pitch's offset from the note falls to 0.25 % in GLIDE ms whatever the
interval (an exponential approach: an octave and a semitone take the same time), both oscillators and the sub with
it, the phases running on; it is stepped once a render call (a control tick at most: `va_glide`, flash code the RAM
loop calls through a pointer only while a glide runs) and ramped across the call, and the chain's key tracking reads
the same offset (`va_t.goff`). G MODE is how a new note takes the voice (`legato_voice`): LEGATO slides only from a
note still held, the envelopes carrying on, and a note after a gap starts on its own pitch; RETRIG slides from
whatever still sounds, held or releasing, and starts the envelopes again from their level. GLIDE is lockable (a
slide on one step: the pool reads it at the note), G MODE is not. Unit: `voice` (`va_glide`: the time at two
intervals and at 22 kHz, no step at the note, the key tracking, the two modes, GLIDE 0 the same samples).

**Wide knobs (0.2.23, `engines/osc.h` `osc_wide`).** r10 found many synth knobs too subtle. A widened knob keeps its
registered default exactly (the default renders as before, to the 16-bit sample) and opens toward its ends: the
knob's place u is moved from its default's ud by k e^3 / s^2 (e = u - ud, s the room on that side), so near the
default it barely changes and each end goes k times its room further. This is the engine's own mapping: the screen
shows the knob as before (a % or a +/- value). The PF_MS / PF_HZ knobs were widened by their lo / hi instead, the
default's ms / Hz kept, so the screen shows the real value: SUB C TONE 40 Hz-17.7 kHz and TONE 25 Hz-12.2 kHz,
BASS TONE 60 Hz-32 kHz (held under the voice's Nyquist), KEYS T RATE 0.1-24.5 Hz, MALLETS T RATE 0.3-26.7 Hz (and
until 0.5.0 BASS RELEASE 4 ms-1.75 s, KEYS RELEASE 3 ms-11.4 s, MALLETS DAMP 3 ms-11.6 s: the amp REL's now). Re-curved: VA DETUNE (+-3 semitones at the ends) and
SHAPE (the saw's second saw half a cycle on at the ends: an octave up), FM2 KEY (+-3 octaves of index per 2
octaves), SUB CLICK (rings to 320 ms; a lower C TONE rings longer), BASS NOISE (x5,
to a 92 ms scrape), KEYS TONE (-1.4 .. +2.9 dB a harmonic, past the old top held to its sum: brighter, not louder),
HAMMER, BARK (struck models; the clav's BARK as it was), BELL, ORGAN P LVL (x4), CLICK (to 64 ms and 6 kHz, its
level down by the fourth root), LEAK (x10: -10 dB), MALLETS HARD, TEXTURE DENSTY (x3.6 the events, past the old top
softer each), TONE (+-4 octaves) and MOTION (x8 faster, +-3 octaves of colour). Only instability and runaway level
are blocked: every engine's unit test still holds every knob's ends and random mixes under full scale, and
test_rate.c (`test_wide_edges`) renders every engine and drum knob at both ends under the track's PITCH at +-25
semitones, a low and a high note, at 44 / 22 / 11 kHz (finite, no denormal, no blow-up, a drum under full scale).
`tools/knob_reach.sh` measures them (under the REL a track of the engine starts with: PIANO's 517 ms).

**Wide knobs, the modelled instruments (0.2.23).** STRINGS: BRIGHT (bow pressure) reaches down to a feather-light,
almost flautando bow and up past its old top (plucked: only the dull end widened); VIB to +-100 cents, V RATE 0.85
.. 10.85 Hz; ENSEM to +-27 cents (plucked: +-21 and a 30 ms second string, its level held); NOISE: the bow's steady
air to 8x, the bite's burst held at 1.5x (the finger's noise too: never a scrape). SIZE kept its range (past the
violin and the bass the body moved the sound less, and a big steel body broke the plucks' full-scale bound). BRASS:
VIB to +-100 cents, V RATE 1 .. 10 Hz; SCOOP to a rip of 3.5 semitones up into the note (in tune by 0.4 s); ATTACK
under 20 % slows to a soft swell (a quarter second at 0), over its default the lip's overshoot goes on to a blat;
BREATH: the steady air to 12x, the onset's chuff held at 1.5x; DYN to 2x; ENSEM to +-15 cents and 40 ms late
entries. PIANO, ENSEMBLE, FLUTE and CHOIR: in their own sections below.

**The bells in MALLETS (0.2.18, `engines/mallets.c`).** Two models on the same five-phasor voice, every phasor a
partial (no mallet click: HARD brings the fifth up and its low-pass still shapes the strike). Ratios against the
note played, from T. D. Rossing, *Science of Percussion Instruments* (World Scientific, 2000) and Fletcher and
Rossing, *The Physics of Musical Instruments* (2nd ed., Springer, 1998, ch. 21):

| Model | Partials (ratio of the strike note; level; T60 at C4) | Why |
|---|---|---|
| CHIMES | mode 4: 2.000 (1.0; 6.5 s), mode 5: 2.988 (0.80; 5.0 s), mode 6: 4.173 (0.55; 3.6 s), mode 3: 1.210 (RESON; 8.0 s), mode 7: 5.556 (0.40 x HARD; 2.2 s) | a free tube's modes go as (2n + 1)^2: 9 : 25 : 49 : 81 : 121 : 169 : 225; the strike note is no mode but the pitch the ear makes of modes 4, 5, 6 (nearly 2 : 3 : 4), an octave under mode 4 |
| BELL | prime 1.0 (1.0; 3.6 s), tierce 1.2 (0.70; 3.0 s), nominal 2.0 (0.85; 2.0 s), hum 0.5 (RESON; 7.0 s), quint 1.5 (0.30 x HARD; 1.6 s) | the five named partials of a cast bell tuned the usual way: the minor third (tierce) over the prime is what makes it a bell and not a bar |

The decays follow what both books say of bars and bells (damping grows with frequency: the lowest partial rings
longest, the hum of a bell above all) and are set by ear for a small instrument, not copied from a table. A
glockenspiel was already there: GLOCK is a free steel bar's 1 : 2.76 : 5.40. Five partials are what a voice's 128
bytes hold (80 of them the phasors): a sixth (a bell's twelfth at 3.0, a chime's mode 2 at 0.617) would need 16
bytes a voice the limit does not have and a fifth more work a frame, so the five that make each read as itself
are the ones kept. Modes over 0.43 of the voice's rate are dropped as on every model; each partial is where its
ratio says inside 5 cents at 44, 22 and 11 kHz (unit `mallets`, which also tells every model's spectrum from every
other's and finds every knob audible on the new two).

Id 17 is HORN (0.4.0, `engines/horn.c`): what 0.3.12's drum model 48 was (three saw-to-pulse reeds through a band
and a low-pass), with its beats length gone: the note's pitch (in tune inside 0.4 cents at 44, 22 and 11 kHz, C1 to
C7: units `rate`, `horn`), the chain's amp envelope, filter, velocity and pan. SPREAD, DETUNE, REED, VOICES, BLOOM
and DROOP are the note's; BRIGHT, BODY and the track's tuning are read in the control hook and ramped a frame (the
pitch steps once a 16-frame pass, phase continuous). The level is normalised by the reeds' count and the band's
share: every knob's ends and 200 random mixes stay under 0.95. Named HORN on the screen (short: HRN), in the ENGINE
list's SYNTH group after FM2 (after WAVETABLE until 0.5.2); BRASS, the modelled trumpet / horn / trombone, is another engine. Its picture:
the KIT's horn kind, one a reed (§ UI). No factory presets (presets are kits only). Its cost is a host placeholder
(`HOST_ENG`: 6.6 % of a core a voice with three reeds, x 1.5) until a device bench times it; the on-device bench has
its `eng HORN` and `noteon HORN` rows (the bench's end frame is `11 29` now).

Id 18 is ACID (0.5.6, `engines/acid.c`, shared spec § 4): after fm1-x0x's bass engine (GPL-3.0-only, plain C on
this chip) and the open filter model it ports (MIT; both in NOTICE): the ladder's coefficient fits (four coupled one-pole stages, the feedback through a
150 Hz high-pass), the 44 Hz pre-filter high-pass and the envelope-to-cutoff mapping (its depth growing with the
cutoff) are theirs; the rest is the house's. It runs at the voice's rate with no oversampling (r10 likes the grit;
the 22 and 11 kHz rates hold the corner under 0.45 of the rate), in 16-frame passes: at each pass's end the
envelopes advance in closed form and the coefficients are worked out, inside it they ramp; a pass is two loops (the
oscillator and its high-pass; the ladder, the level, DRIVE and the ceiling) in a copy per WAVE and per DRIVE on or
off (the chip's 16 registers). The feedback is soft-clipped (x - 4x^3/27 held to +-1.5: no divide), which holds a
self-oscillation's level; RES's skew is the circuit's up to 95 %, then r climbs to 1.6 over the last 5 % (the
ladder sings above about 2.4 kHz at 96 %, above 450 Hz at 100 %: the feedback's high-pass keeps the lowest corners
from it, as the circuit's does); the output's gain follows RES (the pass band's loss and the bass's: RES is no level
knob, flat inside 1.5 dB from 10 to 95 %) and comes down again past 1; a soft ceiling at 0.85 holds a screaming top
(knob_reach: RES 100 % is +6.9 dB, the box's limiter after it). An accented note decays in 180 ms whatever DECAY
says, its level rises with its envelope (punch) and it adds a charge (one a note, draining over 250 ms, rounded over
15 ms) that lifts the cutoff by up to 1.6 octaves x ACCENT past a knee: four accented 16ths reach x2 the first's
corner (unit `acid`). An unaccented note sits ACCENT x 0.45 lower. DRIVE drives a clip from x2 to x12 at a gain of
0.72 / sqrt(drive) (knob_reach: -0.2 dB at 100 %: never louder), mixed in by DRIVE. The voice: LEGATO is one voice
that a held note slides (no new attack: a step's SLIDE) and a note after a gap attacks again on (`legato_voice`
gives RETRIG for a releasing voice: the filter and the accent's charge carry over, so accents in a row stack);
RETRIG glides every note; POLY 6 voices, no glide. A track that gets ACID starts with the amp REL at 10 ms
(`engine_start`, raw 30): notes stay apart, SLIDE joins them. Named ACID (short ACD), in the ENGINE list's BASS group
after SUB. Its picture: a little bass box, the wave in one window and the filter's answer in the other (§ UI). Its
cost is a host placeholder (`HOST_ENG`, x 1.5) until a device bench times it; the on-device bench has its `eng ACID`
and `noteon ACID` rows. Flash code (the 8 KB SRAM spare kept for later).

Ids 12-15 are slice 3's (FLUTE, CHOIR, WAVETABLE, TEXTURE; 14, WAVETABLE, retired in 0.5.2). Id 16 is PIANO (0.2.20): `ENGINE_IDS` went from 16 to
32 for it (the ENGINE group is keyed per engine, `PARAM_KEYS` 48 then, 56 since 0.3.12; the core keeps a bit an engine in a 32-bit word;
the 16 was the preset store's, which had a bank for every id but MIDI's until 2026-12-01). An engine id and its
parameter ids are stored: appended, `PROJECT_VERSION` unchanged (a project from before has no track with id 16;
0.2.19 and older refuse a project that has one: `project.c` checks the id against its own `ENG_COUNT`).

**PIANO (0.2.20, `engines/piano.c`, id 16): a felt upright.** Soft, close, a little dark: the piano of lo-fi and
boom-bap loops. A struck string is its partials ringing down, so a voice is a bank of damped rotating phasors, the
MALLETS form (z *= r e^jw: exact pitch and decay in one complex multiply, no table, no delay line: a waveguide
string wanted RAM the machine does not have, and a harmonic recurrence reads as an electric piano).
- The modes, twelve at most, by register (`piano_partials`):

  | Keys | Partials | Twins | Thump | Modes |
  |---|---|---|---|---|
  | A0-B1 | 10 (below F1 the first partial, which no soundboard gives, is left out for the eleventh) | 0 | 2 | 12 |
  | C2-B3 | 8 | 2 | 2 | 12 |
  | C4-B5 | 6 | 3 | 2 | 11 |
  | C6 up | 4 | 2 | 2 | 8 |

  A partial is at k f0 sqrt((1 + B k^2) / (1 + B)): a stiff string's, the first on the note (`rate`: in tune at 44,
  22 and 11 kHz). The eighth is never one: the hammer strikes an eighth of the way along, that partial's node, and
  each partial's share of the strike is sin(k pi / 8) / k. A twin is the note's second string, 0.2 .. 41 cents off
  (AGE) and ringing three times as long, 24 .. 0 dB under the first: the slow beat and the two-stage decay of a real
  unison (the first partial falls fast, then the tail takes over about 30 dB down). The thump is two short modes of
  the case (105 and 235 Hz, T60 110 and 70 ms). A mode over 0.43 of the voice's rate is left out; one under -100 dB
  is dropped (the last live one takes its place), one 55 dB under the strike's strongest is never made.
- The instrument's tables, an anchor an octave from A0, a straight line in the log between (`piano_inharm`,
  `piano_t60`):

  | | A0 | A1 | A2 | A3 | A4 | A5 | A6 | A7 |
  |---|---|---|---|---|---|---|---|---|
  | B | 6e-4 | 4e-4 | 2e-4 | 2.5e-4 | 6.5e-4 | 1.9e-3 | 6e-3 | 1.5e-2 |
  | T60 of the first partial, s | 8 | 7 | 5 | 4 | 2.4 | 1.8 | 1.3 | 0.7 |

  Partial k rings T60 / (1 + 0.12 (k - 1)). The strike's low-pass (18 dB an octave) has its corner at 1.06 kHz at
  C5 with bare hammers and a firm strike, 0.38 octaves an octave with the key below C5 and 0.18 above, up to 1.5
  octaves with the velocity (VEL); the soundboard gives 12 dB an octave less under 170 Hz.
- Where the numbers come from. The research's starting points (B and T60 by register, the two-stage decay as a
  twin string, a hammer low-pass that follows the key) and two recorded uprights, measured with
  `tools/piano_timbre.py` (per note: B by a fit over the partials found, each partial's level and T60, the knee of
  the two-stage decay, the onset, the centroid, the knock under the note). The owner's sample library was not at
  `~/Music/Samples` on the build machine, so the references are the two upright pianos of the Versilian Community
  Sample Library (CC0, public domain) found in the owner's documents: one sampled every whole tone in two layers
  (45 notes each), one every C and G in three. Neither has a practice felt: FELT 0 is tuned to them, FELT's own
  range (the corner down 1.6 octaves, the onset 2 .. 10 ms, the ring to 0.6 x) is the research's. Model against
  reference, the medians of a register (level of partial k under the strongest, dB; T60 of the first partial over
  its first 20 dB, s):

  | | B | partial 2 | 3 | 4 | 6 | T60 | knee, dB | centroid at 50 ms, Hz |
  |---|---|---|---|---|---|---|---|---|
  | C2-B3, FELT 0 against the medium layers | 2.4e-4 / 2.6e-4, 1.3e-4 | 0 / 0, -7 | -1 / -7, -12 | -4 / -12, -15 | -17 / -20, -19 | 5.6 / 4.9, 4.7 | 33 / 29 | 348 / 267, 234 |
  | C4-B5, FELT 0 against the medium layers | 8.5e-4 / 8.4e-4, 7.9e-4 | -4 / -11, 0 | -15 / -18, -14 | -25 / -25, -17 | -44 / -41, -25 | 2.5 / 2.7, 1.6 | 33 / 22, 35 | 704 / 627, 998 |
  | C6 up, FELT 0 against the medium layers | 8.1e-3 / 8.2e-3 | -22 / -32, -23 | -65 / -61, -45 | | | 1.0 / 1.6, 1.0 | 40 / 48, 29 | |
  | C4-B5, the defaults (FELT 70) against a soft layer | | -17 / -18 | -30 / -32 | -41 / -41 | | 1.9 / 2.5 | 32 / 29 | 536 / 530 |

  The gaps that remain: under C4 the model's partials 3 and 4 are 6 to 9 dB stronger than the recordings' and in
  the bottom octave its first four are 3 to 8 dB stronger (the soundboard's corner is kept at 170 Hz for the
  low-mid's warmth: the recordings ask for about 220); the strike's 10-90 % rise is 4 to 8 ms against 10 to 20 (the
  recordings' includes the room and the partials' own build-up); the knock under the note is -25 dB at HAMMER's
  default against -16 to -24; there is no eighth partial; no room, no sympathetic strings.
- The knobs. FELT (default 70 %): the practice felt: the corner down, the onset rounder, the ring shorter. TONE
  (50 %): the strike tilted -11 .. +11 dB an octave. DECAY (50 %): every ring x0.16 .. x6.3 (the first partial's
  T60 at least 40 ms). STRIKE (50 %; 0.5.0, where RELEASE was): where the hammer meets the string, an eighth of the
  way along at its default (that partial's node: PN_STRIKE, the instrument's tone to the bit), x1/4 at 0 (near the
  end: every partial, glassy and bright), x4 at 100 % (the middle: the even partials gone, hollow and dark); each
  partial sin(k pi x) / k, the level normalised as before (knob_reach 13 dB). The damper at note-off (the amp
  REL's since 0.5.0: 150 ms in the middle at REL's 517 ms start, scaled by REL) is up to 2.7 x in the bass (longer,
  heavier strings), an upper partial sooner (1 / sqrt of its number), never slower than the note was dying; above
  G6 there are no dampers, as on the instrument. AGE (25 %): the twins louder and further off (to a honky-tonk upright at the top), and each key up to
  9.6 cents out by a hash of its number: the same key always off the same way. HAMMER (50 %): the case's knock and 25 ms of the
  felt's noise at the strike (a harder strike: more). PEDAL (30 %): 90 ms of low noise at the note-off, the damper
  and the key coming back; noise only: there is no sustain pedal. VEL (70 %): how much velocity opens the felt
  (timbre only: the chain sets the level). OCT. HAMMER and PEDAL are mix-ins, silent at 0 (unit `piano`). No
  width: a voice is mono, the track has a widener.
  0.2.23 widened TONE, DECAY, RELEASE (gone in 0.5.0) and AGE (r10: "odd but musical"): each knob is re-curved about its default
  (a quadratic that keeps the default's slope), so the default sounds to the bit as before; PEDAL and HAMMER kept
  their ranges (a louder thud breaks the DC bound of the note-off's noise; a stronger knock leaves the strings no
  headroom).
- With the chain's envelope. The amp envelope is the chain's (§ Per-track voice chain) and REL is the release
  (0.5.0): it sets the damper (0.29 x REL in the middle) and fades over it; PEDAL's noise lives under it. A PIANO
  track starts with REL at 517 ms (`PIANO_START`): at the registry's 152 ms the damper would be 44 ms and PEDAL a
  tick. Everything else is the strike's (read at the note-on, the damper's time too); PEDAL is read as the key goes
  up; the track's PITCH / FINE turn the string modes under a held note (`piano_control`: their rotations again from one sine and cosine, ring and phase
  kept).
- Cost. The render turns the modes two at a time: the chip has 16 registers for everything, and a pass of two
  keeps its eight values in them (17 instructions a frame, none on the stack); a pass of four spilled (57, 22 of
  them stack accesses). Twelve modes: 102 instructions a frame, straight into the output once the onset is over.
  MALLETS' loops are 64 to 84 instructions a frame and KEYS reed's 104 to 151, and the device timed those at 22.5
  and 41.8 per mille a voice with the chain: on that line a twelve-mode PIANO voice is about 34 per mille at 44.1
  kHz, 22 at 22 kHz. No device bench has timed it: the governor's table takes 34 x 1.5 and the margin, 57 per
  mille (`tools/calibrate.py` `HOST_ENG`: a placeholder until a bench holds `eng PIANO m0 r44 / r22 / r11 v1 / v4`
  and `noteon PIANO`). The host bench says 6.2 % because a desktop core runs passes of two slower than wider ones
  (4.6 % with passes of four): it is not the estimate here. `tools/target_budget.sh` counts the pass, the odd
  mode's and the noise's loops (133). A note-on calls one sine twice (the first partial's rotation), a square root
  and a short series a partial, and no exponential per mode; its engine part is 1.8 x KEYS' on the host (220 ns
  against 121), so a warm note-on is about 30 per mille where KEYS' is 23; the governor's note-on tables give it
  the dearest measured engine's (72 cold, 26 warm) until the bench's `noteon PIANO` row.
- Memory. A voice is a handle and the strike's values (96 B of `ENGINE_VOICE_BYTES`); its modes are in one of six
  slots (`piano_attach`, a class in pool.c `ENG_CLASS`: the byte's last bit). A new note takes a free slot, else
  one no voice has rendered for 64 calls (the pool ended its voice: nobody tells the engine), else the oldest
  note's. Cap 6 (`GROOVE_PIANO_SLOTS`).


The slice-2 engines (2026-11-29), in detail:

- **SUB** (`engines/sub.c`, id 8): a tonal sub bass for real bass lines (the boom a kit kick cannot pitch). The
  fundamental is a unit phasor (its rotation set once a block, so a glide or the drop steps the pitch per block with
  the phase continuous); harmonics 2..7 by the sine recurrence (band-limited, faded out before 0.4 of the voice's
  rate). WAVE morphs sine -> triangle -> a Lanczos-rounded square, HARM adds the 2nd and 3rd (small speakers), DROP /
  D TIME a pitch drop on the attack, CLICK / C TONE / VELO a damped-sine transient (velocity moves only it), DRIVE a
  level-matched rational-tanh saturation mixed in (exactly clean at 0), TONE a one-pole low-pass over all of it.
  MODE (the pool's, not lockable): LEGATO one voice, overlapping notes slide over GLIDE with no new attack; RETRIG one
  voice, a new attack every note gliding from the last pitch; POLY 4 voices. Level normalised (the oscillator's peak
  scanned when WAVE / HARM move: 0.7, the click at most 0.25). 104 B a voice, no shared state; host time about 0.9x a
  KEYS tine voice at WAVE 0 (only harmonics 2-3 run), about 1.5x with odd harmonics + DRIVE + click.
- **ORGAN** (`engines/organ.c`, id 9): a drawbar tonewheel-style organ for gospel, soul and jazz chords. Nine drawbars (16' .. 1', 0..8,
  3 dB a step) are sine partials: harmonics 1 3 2 4 6 8 10 12 16 of f / 2, made by one unit phasor and the sine
  recurrence (band-limited, no table), up to the highest harmonic heard in fours (a low registration runs a 4- or
  8-step recurrence: about half the cost of all nine out). Partials above the top wheel (5.9 kHz) fold back an
  octave; the weights are mixed at control rate, ramped when they move, and normalised by their sum (all out never
  runs away). PERC (2ND / 3RD, FAST 0.3 s / SLOW 1.2 s T60, P LVL) is single trigger: only a note that starts with no
  other note of the track held (`engine_note_t.legato` NONE). CLICK: a few ms of filtered noise at the key's contacts
  (on and, softer, off); LEAK: the unplayed harmonics, faintly. The scanner vibrato / chorus (VIB OFF V1-3 C1-3) is the
  engine's post hook on the track's sum (a 128-sample float line at the full rate swept at 6.9 Hz, 0.3 .. 1.0 ms;
  C mixes it half and half with the dry), 536 of the track's 576 post bytes. No velocity on the level, no envelope of
  its own: the factory sounds set a quick release and AMP ENV VEL 0.
- **MALLETS** (`engines/mallets.c`, id 10): modal struck bars and tines. Six models, each its own mode ratios and decays:
  MARIMBA (1 : 3.93 : 9.2, warm, short, a tube), VIBES (1 : 4 : 10, long, the motor tremolo), KALIMBA (a tine,
  1 : 5.93 : 16.4, its box), STEELPN (near-harmonic 1 : 2 : 3, the shell's twin 7 cents up: the shimmer), GLOCK
  (1 : 2.76 : 5.40, bright, long), XYLO (1 : 3 : 6, short, hard). A voice is five damped rotating phasors (the bar's
  three modes, the RESONATOR at the fundamental with its own longer decay, the mallet's contact click): exact pitch and
  decay, no table, a mode under -120 dB dropped. HARDNESS (with velocity: timbre only) is a low-pass in mode space and
  the soft mallet's onset (0.15..3 ms); POSITION moves the mode balance (the fundamental never under half); DECAY
  x0.25..x4; SPREAD (0.5.0) the upper modes' tuning; the note-off damper (upper modes first) the amp REL's. TREM / T RATE on every model, one motor phase shared by
  every MALLETS voice (a class in pool.c ENG_CLASS). 120 B a voice, no attached memory.
- **ENSEMBLE** (`engines/ensemble.c`, id 11): a 70s divide-down string machine. A voice is two phase-locked polyBLEP saws
  (8' at the note, 4' an exact octave up from the same phase) through one one-pole tone low-pass; VIOLIN / VIOLA /
  CELLO are a tone balance on those two saws (bright and 4'-heavy .. dark and 8'-heavy: their levels blend the saws'
  weights and the corner; any full blend at one loudness; 0.2.23: a section past its default rises to 4x a full section and takes the
  blend over; TONE moves the corner -3 .. +3.2 octaves, +-1.65 before), TONE moves the corner, OCT; 44 B a voice, no envelope (the
  chain's AMP ENV makes the swell: the factory sounds set slow ATK / REL). Per track, in the post hook
  (`ENSEMBLE_POST`): BODY (two normalised resonant peaks, ~900 Hz and 2.6 kHz: gentle at the default, a boxy nasal honk at
  the top, 4x), then the three-phase ensemble: three taps of a short delay 120 degrees apart on a slow (RATE
  0.05..1.09 Hz; 0.15..0.8 before 0.2.23, whose row the default still reads: to the bit) plus a fast (x9) sine, 2.3..7.8 ms,
  left and right different blends of the three (width; each blend sums to 1, so the level holds: a chord measured
  -0.4 dB at full DEPTH), the lows under ~180 Hz dry and centred; DEPTH 0 is the dry voices, mono. Its memory: 568 of
  the track's 576 post bytes (88 B of state, a 240-sample 16-bit line at half rate: 10.9 ms); its tail ~12 ms.
- **FLUTE** (`engines/flute.c`, id 12): a source-filter flute, chosen over a bore waveguide for its sound per cycle and
  its memory (no delay line, no slot: 116 B a voice) and because it is in tune by construction (overblown too). The
  tone is eight harmonics of one unit phasor by the sine recurrence (each faded out under 0.4 of the voice's rate),
  weighted by the model's recipe (FLUTE, ALTO darker and breathier, PAN a closed pipe: odd over even, much air,
  RECORDER little air and a quick clean speech, WHISTLE bright), tilted by TONE and by the breath's pressure (a
  fuller breath is brighter; velocity adds: timbre only). The jet's noise is white noise through a two-integrator
  band-pass at the sounding pitch (normalised by its Q and corner: the same air at every pitch and rate), pulsing with
  the tone, plus a little broadband air. An internal breath envelope (two cascaded one-poles: the air leads the tone)
  starts and ends the note like a flute; the chain's envelope still sets the level. OVERBL blends toward the octave
  register (harmonic 2j takes the recipe's j): no squeal or split note is reachable. CHIFF: a noise burst at the pipe's
  pitch and harmonics 2-4 spitting in, decaying in 16-34 ms. VIB: breath vibrato (the level +-18 %, the pitch to +-100
  cents: 3.75 at the default, as before) after V DLY; V RATE 1 .. 10 Hz. BREATH reaches twice its old most: the
  pitched air grows, the broadband hiss stays at its old most. MODE (the pool's): LEGATO one voice, an overlapping note slurs there over SLUR (`legato` SLIDE: no
  new chiff, the breath runs on); POLY 4.
- **CHOIR** (`engines/choir.c`, id 13): a section of formant voices. Each singer is a polyBLEP saw a few cents off the
  note (SPREAD: to +-33 cents) entering a few ms late (to 120 ms), with its own vibrato (VIB to +-100 cents,
  V RATE 0.6 .. 10.6 Hz); the section's sum through a
  spectral tilt (a one-pole: darker while the voices come in, TONE and velocity open it; 0.2.23: under the default the tilt's floor falls to a quarter, a hummed, muffled
  section, over it the top goes on to ~13 kHz) and the breath (aspiration
  noise pulsing with the voice) goes through four parallel TPT band-passes: the vowel's formants (published sung-vowel
  measurements for a bass and a soprano section, widened a little), their coefficients set once a control tick from
  the eased VOWEL and GENDER (formants interpolated in log frequency), each level lifted by its centre over F1's to the
  0.8 (the saw's fall), the width held to Q 14 at most (no whistle). A note over F1 lifts F1 above it (as a trained
  singer tunes it). SOFT is the onset (20..350 ms). The section's state lives in slots (`choir_attach`, 292 B,
  `GROOVE_CHOIR_SLOTS` 6, a class in pool.c ENG_CLASS), as BRASS does.
- **WAVETABLE** (id 14, 2026-11-29 to 0.5.2): removed (r10, 2026-12-09) for the flash its generated tables took
  (70,464 B of 12 tables x 8 frames, mip-mapped) and the RAM its render loops took; the later slices need both.
  `engines/wavetable.c`, `wt_tables.c`, `tools/gen_wavetables.py` and its tests are gone (git history keeps them).
  The id stays as `ENG_RETIRED14`: stored ids are append-only, so it is never reused, sits in no list
  (`ENG_LISTED` 17 of the 18 ids; `ENG_TAKES` refuses it in `project_set_engine`, `nav_set_engine` and the
  editor's ENGINE verb) and has no voice (cap 0, cost 0). **Old projects:** a track saved on it loads on VA
  (`seq/project.h` `project_retired`, the precedent Wavecraftr's own engine removal): VA's defaults (two saws: the
  nearest plain sound to the default table's), the track's OCT carried to VA's OCT, everything else the track holds
  kept: level, pan, sends, inserts, filter, envelopes, LFOs, tuning, strum, steps and notes. Its locks on the old
  engine's knobs go (on OCT: to VA's OCT), an LFO on one of them turns OFF (on OCT: VA's OCT); a lock with the same
  id on a track that never was on it stays (core.c `old_migrate` reads each pattern's set as stored before it moves
  anything). A pattern the bank has no room to rewrite keeps such locks, its set still read as VA (`sset_unpack`).
  The player's defaults record (`udefs_fix`) and the DEFAULTS page read a 14 as VA. Unit `wtmig`
  (`tests/unit/v20_project.h`, written by 0.5.1's own code); listening pair in r10.groove-listen/10-wavetable-
  removal-2026-12.
- **TEXTURE** (`engines/texture.c`, id 15): a played bed. Per sample a noise through three one-poles (the hiss: the
  TONE corner less a low one; the rumble), events struck at random into one damped rotating phasor retuned per event
  (vinyl's clicks, rain's drops, radio's crackle, fire's crackles and pops), the hum's and the whistle's unit phasors;
  per call MOTION's two slow random walks (level / density, colour: TAPE's quick one is its wow), the clusters (RADIO's
  bursts, FIRE's), each noise's level normalised by its band (the bed sits the same at every rate). MIX balances
  events against noise; the note moves the colour (+-1 octave over +-2 octaves from C4). One voice a track
  (VPOOL_CAP 1); it runs while the note is held and ends with the chain's envelope. 120 B a voice.

- **The track's tuning** (`engine_note_t.pitch`, 2026-11-30): PITCH + FINE / 100 in semitones (locks and LFOs in, a
  float: an LFO is a vibrato), worked out by the pool for the voice's lane at its note-on and every time its control
  hook runs (round 3's skip re-runs the hook while PITCH or FINE move, and every tick while an LFO is on them:
  `eng_gen` counts them with the engine's 16 values). Each engine adds it where it makes its pitch, at the note-on and
  in the hook, phase continuous and stepped once a tick at most (as a glide): VA and FM2 in their pitch
  sums; SUB and FLUTE on top of note, glide / slur and drop (SUB's glide runs between notes, the tuning on top);
  KEYS, ORGAN and MALLETS turn their phasors' rotations (the partials' decays kept; a partial pushed past the top
  goes); BASS's string period eases there over about 1 ms (a slide under way keeps its pace), STRINGS' and BRASS'
  per-call increments and loop delays ramp there; CHOIR's singers and formant rule follow; ENSEMBLE's saws;
  TEXTURE's colour moves as a note would; a KIT voice takes it at its hit on its model's TUNE (`kit_tune`: semitones
  added, Hz scaled, held between two octaves under the knob's range and its top: the region the kit's tests hold).
  test_rate.c holds every engine to it (+7.37 at the note-on, -5.5 moved under the note) at 44 / 22 / 11 kHz. CPU:
  nothing while it is still; while an LFO moves it the hook runs every tick (host bench: KEYS tine +31 %, MALLETS
  vibes +36 %, BASS +14 % a voice).
- Parameters followed under a held note (2026-11-30, the audit): BASS's BRIGHT, MUTE, DECAY and RELEASE, KEYS' DECAY
  (the note's own ring; the strike's partials keep theirs) and RELEASE, STRINGS' plucked DECAY, MALLETS' DECAY and
  DAMP were the note-on's only (an LFO or a lock on them did nothing to a held note); now the hook takes them (0.5.0:
  the release knobs went; the damper is the note-on's REL; BASS BODY is followed, KEYS RING, PIANO STRIKE and MALLETS
  SPREAD are the strike's).
  Still the note-on's (the strike's, a choice, or costly): STYLE PLUCK PICKUP NOISE GLIDE VELO (BASS), MODEL HAMMER
  BELL KEYTRK VEL (KEYS), MODE ONSET V DLY and plucked POS ENSEM NOISE (STRINGS), INSTR MUTE ATTACK SCOOP V DLY
  (BRASS), MODE DROP D TIME GLIDE CLICK C TONE VELO and OCT (SUB), PERC P DEC P LVL CLICK (ORGAN), MODEL HARD POS
  RESON VEL (MALLETS: RESON would have to create the resonator's mode or renormalise the level), MODEL MODE CHIFF
  V DLY SLUR OCT (FLUTE), SIZE SOFT (CHOIR), MODEL (TEXTURE).
- **Legato** (`engine_note_t.legato`, set by the pool: § Voices): NONE a fresh voice; HELD a fresh voice while another
  note of the track is held and sounding (the notes of one chord all come as NONE: ORGAN's single-trigger percussion);
  SLIDE the sounding voice moved to the new note, no new attack (BASS with GLIDE, SUB LEGATO, FLUTE LEGATO); RETRIG the sounding
  voice (held or releasing) with a new attack from the pitch it had, the chain's envelopes restarted from their level
  (SUB RETRIG).
- **The post hook** (`engine_post_t`, engines/engine.h; 2026-11-29): an engine whose sound is one process over the
  track's sum, not one per voice, gives `engine_post(id)` a reset, a run and its cost. The mix (`core/mix.c mix_end`,
  the first core, once a block) runs it on the track's mono voice sum at the full rate after the voices and before
  the inserts, stereo out (the track is stereo from there: the right buffer is the kit slot's or the widen buffer,
  as CHORUS does); it keeps calling it with silence while it returns 1 (its tail) and resets it when the track's
  engine comes to it. Its memory is the track's `ENGINE_POST_BYTES` (576 B, state and line in one), 8 of them at the
  end of `MIX_MEM_BYTES` (4,608 B of pool): every track may be ENSEMBLE or ORGAN, no cap. It reads the track's live
  values (`tget`: base or lock, plus the LFOs) once a block; its `pm` joins the FX's estimate. ENSEMBLE's ensemble
  and BODY, ORGAN's scanner use it; the voices stay the chain's.
- Modelled instruments: odd but musical (r10, 0.2.23). Wide ranges reach stranger, still playable territory at the
  ends (a flautando bow, a breathy horn or flute, a huge vibrato, a honky-tonk upright, a rip into the note), never a
  squeak, a broken scratch, harsh noise, crackle or an unstable state; only instability and runaway level are
  otherwise blocked. Dirt comes only from FX, saturation is never baked in. A widened knob is re-curved about its
  registered default (in the engine, or a PF_MS / PF_HZ lo / hi that keeps the default's value), so the default
  sounds to the bit as before.
- Engine ids are stored in projects (`app/src/engines/engine.h`): append only, never renumber.
- The rate contract (§ Lo-fi rate): a voice renders at `GROOVE_SR >> rsh`, given at its note-on in
  `engine_note_t` (`rsh`, `sr`, `dt`; `engine_note_rate` sets them) and fixed for its life. Every per-sample constant
  an engine makes comes from `n->sr` / `n->dt` (pitch increments, decays, one-pole and filter coefficients, polyBLEP's
  dt, Nyquist guards, ms in samples, a Karplus-Strong period); a fixed per-sample constant made for 44.1 kHz moves to
  the rate with `dsp_kpow` / `dsp_c1` (engines/dsp_kit.h); `render`'s n counts frames at the rate (a tick is
  `ENGINE_CTL(rsh)` of them); an engine whose render needs the rate keeps `rsh` or `sr` in its state. No engine
  names `GROOVE_SR` (`tools/test.sh` fails one that does). Envelopes on `env_run` take the tick's full-rate frames
  (`GROOVE_CTL`) as before. `tests/unit/test_rate.c` holds every engine in tune at all three rates.

**STRINGS in 0.2.15 (`engines/strings.c`).** Three things.

*The plucked instruments.* MODE (stored, appended): BOWED, PIZZ, NYLON, STEEL, ELECTRIC, HARP, KOTO; seven choices,
so the knob shows the picklist while it turns. One string model (the loop with its Lagrange read, the triangle
pluck, the bridge's slope, the three-resonance body) and a row of constants an instrument (`PL`): the pluck's
rounding and where ONSET takes it (a nail or a pick .. the finger's pad), where POS plucks, how many harmonics the
loop keeps over BRIGHT (the instruments' loops sit at dozens of harmonics and take a little off the top each
period, where the pizzicato's thump keeps eight), DECAY's scale and its fall with the register (high strings ring
shorter), what note-off does (a hand damps a guitar's string in 160-200 ms; a harp's rings on for 0.6 of its
decay, a koto's for 0.4), the pluck's pull on the pitch (cents sharp at a hard pluck, falling back in 40-70 ms: a
koto's 40 cents are its voice; its vibrato is VIB's full depth (to +-100 cents since 0.2.23) where a pizzicato's is a third), the finger or pick
noise, and a body (`BODY`): a nylon guitar's box (air near 100 Hz, the top an octave up), a steel-string's
(stiffer, more hill), a harp's long board, a koto's, and for ELECTRIC no box but a pickup: its resonance, and its
place along the string as a comb in the pluck itself (SIZE: bridge to neck), which costs the ringing string
nothing. Every knob means what it meant: SIZE the body (ELECTRIC: the pickup's place), ONSET the pluck's
hardness, BRIGHT the loop, POS the pluck's place, VIB / V RATE / V DLY the vibrato, ENSEM a second string a few
cents off (a doubled course), NOISE the finger or pick, DECAY the ring. Levels: each instrument's loudest pluck
anywhere stays under full scale (its level is taken back at BRIGHT's top, ONSET's hard end and up the register:
those peak far higher than they sound louder). PIZZ is to the bit what PLUCKED was (every new factor is 1 or 0
for it). No stiffness (a string's inharmonicity would cost an all-pass a frame in the loop): not built. The cost
is the plucked string's (no new per-frame work); the slots did not grow (a compile-time check holds
`strings_slot_t` at 4,436 B: the new state lives in fields the bowed mode alone used). Unit tests: every mode in
tune over its range and at 44 / 22 / 11 kHz, a held string only dies away, no DC, the six plucked spectra apart
(the closest pair 6.5 dB in a band), the koto's bend, the register's decay.

*STRUM* was the engine's own from 0.2.15 to 0.4.1 (STRUM 0-80 ms, DIR: a wait inside the engine before a note
started). Since 0.4.2 it is the track's, for every engine, played by the sequencer (§ Strum), and the engine's two
parameters, its chord tracking and the note's track in `engine_note_t` are gone; an older project's values carry
over when it loads.

*The bowed frames in passes* (§ CPU budget: the device's dearest voice, 72 per mille in the engine alone). One loop
did a frame's whole chain with some fifty values live on a chip with sixteen registers: 487 instructions a frame
in the target's listing, 108 of them loads and stores. Now each part is its own short loop over the call's frames
(the saws, the comb, the bow's envelope, its low-pass, the hair noise, the body's three resonances), handing the
next its result through scratch in the slot (the 4 KB the plucked lines use: in BOWED the comb's line takes 2 KB
of it as floats, the scratch the rest), run from RAM (`GRV_RAM`, 1,004 B): 199 instructions a frame for a section
(142 solo), 28 loads and stores. The same operations in the same order: the same output but for the comb's line,
floats now where it held 16-bit floats: -75 to -79 dB under the signal on nine phrases (sizes, solo and section,
low and high, 44 and 22 kHz; the plucked ones identical). The hair-noise pass is skipped at NOISE 0. Expected on
the device: a bowed voice's bench row from 80 per mille to about 45-52 (not measured: a bench of 0.2.15 will say,
and should refresh `CT_STR_PM`, which still charges a bowed voice 89). Not applied, for r10's ear
(`~/Music/r10.groove exports/listen-strings-0.2.15/`): a section of two players (-13 %), a body of two resonances
(-6 %), both (-20 %), and the 22 kHz CLEAN rate that exists as the track's RATE (-37 % a voice).

## Lo-fi rate

**1.0** fixes the project ceiling at voice start. The admission estimate and the trigger
resolve the current locked and modulated RATE through the same ceiling. Sustaining notes keep
their starting rate. The screen uses the same ceiling on the unmodulated settings.

A lower engine rate, for lo-fi character and to save CPU (2026-11-29). Code: `voice/pool.c` (the voices, the sets),
`voice/chain.c` (RATE, GRIT), `seq/project.h` (`project_lofi_t`), the engines (the rate contract, § Engines).

- **The settings.** The project's RATE (44 / 22 / 11 kHz, default 44) and GRIT (CLEAN / GRIT, default CLEAN): GLO's
  LO-FI bank, K3 and K4 (`project_lofi_t`, saved with the song). Each track's RATE (GLB: the project's, 44K, 22K,
  11K) and GRIT (GLB, CLEAN, GRIT), ids 88 and 89 (TRACK group, `CH_TRACK`), GLO's LO-FI K1 and K2. The project's
  RATE is a ceiling (r10, 0.2.4; `vpool_rate`): a track plays at the lower of its own RATE and the project's (GLB =
  the project's, as before), so a project at 11K pulls every track to 11 kHz and one at 44K leaves a 22K track at 22
  kHz (before, a track's own RATE overrode the project's either way). GRIT stays an override (the track's, or GLB the
  project's): open whether it should follow the same rule. Every internal
  engine, KIT included; a MIDI track ignores them. Presets do not carry them (a track setting, not a sound).
- **Per note.** A voice takes its RATE and GRIT at its note-on (the lane's value: a lock and an LFO apply, so a
  p-locked step plays that note at its own rate, at no cost: lockable) and keeps them for its life; a change while
  notes sound reaches the next notes, the ringing ones ring out as they were: no switch inside a voice, no click.
  Kit sounds are lanes: a lock on a kit sound's lane lowers that sound.
- **The render.** At 22 kHz (rsh 1) the engine and the voice chain (filter, amp and pan gains) render half the
  frames, at 11 kHz (rsh 2) a quarter; the envelopes and LFOs tick on the full-rate clock (their times hold), the
  chain's ramps step per voice frame, the filter's coefficients are worked out at the voice's rate (its cutoff held
  under 0.45 of it). A pass of the pool over frames `from .. from + n` covers the rate's frames `from >> rsh ..
  (from + n) >> rsh`: a note-on lands on the rate's grid, up to 1 or 3 frames early.
- **Back to 44.1 kHz, before the track's inserts.** GRIT: each frame written 2 or 4 times into the track's buffer
  (zero-order hold, no image filter: the aliasing and the images are the point; `render_grit`). CLEAN: a track's
  voices at one rate sum at that rate in the group's scratch (`vc_grp_t.lo`), then the track's interpolator
  (`vc_set_t`) doubles the rate once (22 kHz) or twice (11 kHz): a 16-tap equiripple polyphase halfband (8
  multiplies a low-rate frame; flat to 8 kHz, -1.3 dB at 10 kHz, every image 51 dB down or more, a 0.18 ms delay),
  then for 11 kHz a 6-tap one (48 dB down from 16.5 kHz). A kit track's set also carries its stereo pair and its
  sounds' sends (`vc_setx_t`, by its kit slot) while a panned or sent sound plays, and each runs on `VPOOL_FLUSH`
  frames after its last voice so the filters' tails come out (`render_set`). The FX, the sends and the master always
  run at 44.1 kHz. Unit-tested: a sine's first image 77 / 81 dB down CLEAN at 22 / 11 kHz, 17 / 19 dB GRIT.
- **CPU.** A voice counts at its rate's share of its cost (`VPOOL_RATE_PCT`, per engine, from `tools/bench.sh`'s
  lo-fi rows: the engine and the chain at the rate, the set's interpolator shared out). Half the rate is not half the
  cost: the per-voice and per-call work stays (the control tick, the parameter reads, the engines' per-call setup).

| A voice at 44 / 22 / 11 kHz CLEAN (bench, 2026-11-29) | % of one device core | factor at 22 / 11 |
| --- | --- | --- |
| KIT, 8 sounds | 3.1 / 2.1 / 1.4 | 0.67 / 0.45 |
| BASS | 4.9 / 3.6 / 2.8 | 0.73 / 0.57 |
| VA + filter, env, LFO (GRIT: 0.69 / 0.46) | 6.2 / 4.0 / 2.7 | 0.65 / 0.44 |
| FM2 default | 2.9 / 2.2 / 1.6 | 0.76 / 0.56 |
| KEYS tine / clav | 2.8 / 2.1 / 1.6; 3.1 / 2.2 / 1.6 | 0.74 / 0.56; 0.72 / 0.51 |
| STRINGS bowed / plucked | 5.1 / 3.3 / 2.3; 6.9 / 4.5 / 3.2 | 0.65 / 0.45; 0.66 / 0.47 |
| BRASS (trumpet) | 4.4 / 3.0 / 2.2 | 0.68 / 0.51 |
| SUB worst (the oscillator is cheap: the chain and the set dominate) | 5.0 / 4.3 / 3.7 | 0.87 / 0.75 |
| ORGAN full | 4.2 / 2.7 / 1.7 | 0.65 / 0.41 |
| MALLETS vibes | 1.8 / 1.3 / 1.0 | 0.75 / 0.54 |
| ENSEMBLE (the voice; its post stays at the full rate) | 2.1 / 1.7 / 1.3 | 0.81 / 0.62 |
| FLUTE POLY | 4.2 / 3.0 / 2.2 | 0.70 / 0.52 |
| CHOIR four singers | 6.2 / 4.2 / 3.1 | 0.67 / 0.50 |
| WAVETABLE dearest (its reads halve with the rate) | 13.3 / 7.3 / 4.2 | 0.55 / 0.32 |
| TEXTURE rain (a lone voice: the set dominates) | 4.6 / 3.9 / 3.3 | 0.85 / 0.72 |
| PIANO (0.2.20; not in the sum below) | 6.2 / 3.4 / 2.3 | 0.55 / 0.37 |
| HORN three reeds (0.4.0; not in the sum below) | 6.7 / 4.6 / 3.2 | 0.69 / 0.48 |
| all of them, summed | | 0.69 / 0.50 |

## FX

**1.0** leaves headroom for DUB THROW and WASH returns while held. Compensation follows
the send amount with the existing block ramps. For both MASTER and track throws, the two channels share a
peak ceiling from the dry sum since the throw began. A second comparison follows
the energy of that same sum and the mix with returns over 250 ms, before the
master chain. A sustained return can raise the average even when every peak fits.
The tighter of the two limits sets the gain. The gain recovers over 100 ms while
held and ramps back to unity on release so the tail can ring out. Track throws follow
the target’s LEVEL and PAN before entering the shared buses.
The target timing check measures independent insert kernels separately from dispatch.
The three bench builds use the same production render path. See CPU-STATUS.md for
the calibration and diagnostic groups.

- Per track: 2 insert slots, each one of SAT, CLIP, COMP, CHORUS, EQ3, DJ FILTER, CRUSH (bit / rate), TAPE (wow,
  flutter, saturation), VINYL (crackle, wear), DUCK (sidechain from any track or kit sound), and since 2026-11-30
  PHASER, GATE / TREM, FUZZ / FOLD, SAMPLER, TRANSIENT, RING MOD, plus CODEC (0.5.11).
- 2 send buses: DELAY (tempo-synced, ping-pong, filtered feedback; may run at a reduced rate to save RAM) and REVERB.
  Delay and reverb are sends only, because of RAM.
- Master: 2 free insert slots, then a fixed EQ, COMP (glue) and LIMITER (always last).
- FX are characterful, for hip-hop loop design. Saturation is never baked in: it is always a mix-in.
- FX ids are stored in projects (`app/src/fx/fx.h`): append only.
- Code (slice 5A): `app/src/fx/` as pure DSP modules, tested in `tests/unit/test_fx.c`. Every placement has the same
  contract: `X_init(x, mem, bytes)` (its pool block, or NULL), `X_set(x, i, raw)` (a float raw value: LFO-fine), a
  stereo in-place `X_process`, and `X_reset`. Targets are recomputed once a block when a value moved and ramped across
  it. `fx.h`'s header comment lists the exact integration calls. Prefixes `fxi_` (insert slot), `fxd_` (delay),
  `fxr_` (reverb), `fxm_` (master), `fxp_` (punch-in); the unit fixture already owns `fx_reset` / `fx_run`.
- Inserts run mono by default (`fxi_process_mono`: before the pan, on the track's mono buffer, about half the cost);
  `fxi_process` is the stereo path (the master's slots, and a track from a slot that widens: `fxi_widens`, CHORUS;
  PHASER with STEREO up; GATE in PAN mode:
  copy the buffer to a right one there and run that slot and the ones after it stereo; the pan then balances).
  `fx_cost_est(type)` / `fxi_cost_pm(slot, stereo)` and `fxd_ / fxr_ / fxm_ / fxp_cost_pm` give the CPU meter each
  one's cost (per mille of a core, the bench's figures below; 0 at a neutral setting, and 0 asleep).
- Idle inserts (2026-12-01, `fx.h` FXI_IDLE_FRAMES; r10's call: "TAPE/VINYL hiss fades out after ~1.5 s of silence:
  OK"). Until then a slot only rested when the master's two were empty, and a voiceless track ran its inserts on
  silence forever: r10's project (master TAPE + CLIP, CLIP on the kit, CLIP + DUCK on the bass) burned 160-200 per
  mille of a core stopped. Now every slot (track and master) counts the frames its input has been silent (every frame
  under -90 dBFS, `FXI_SILENT`, the send buses' and the master's line too) and, of those, the ones its own output
  stayed under it with its hidden state settled (COMP's gain reduction under 0.01 dB, DUCK's envelope idle,
  TRANSIENT's followers under -60 dB). After 0.25 s of that it sleeps: it settles that state where a long silence
  would have taken it (COMP's reduction 0, DUCK's envelope 0, TRANSIENT's followers 0, gain 1), and a call with silent
  input then leaves its input as it is (`fxi_t.ran` 0: no cost). The first frame over the line wakes it in that call;
  a DUCK also wakes for its key (a note of its source, or its source track's audio). A wake from silence starts at the
  values set while it slept (`recompute(f, 2)`: no ramp from the old ones, PHASER and SAMPLER without the fresh slot's
  fade-in, VINYL's draws kept: the filters are at rest after the silence). 0.2.4 (the load-test probe): a slot starts
  asleep (`fxi_init`, `fxi_type`, `fxi_reset`: a fresh state is silent; awake only when a type change has an output
  step to fade, `fxi_t.sleep` 2 until it meets silence, so a type switched in under the audio runs as before), so a
  LOAD costs nothing stopped from its first block (before: every slot, the master and the sends awake 0.5-2.5 s after
  a load, the CPU MAX project's estimate 115 % stopped; the buses ~4.5 s); the line went from exactly 0 in and -100
  dBFS out to -90 dBFS both, the wait from 0.5 s to 0.25 s. Its lines are a few ms (CHORUS 512 B, TAPE 2.9 ms), so the
  output check is what keeps a tail: a CHORUS's feedback, a PHASER's allpasses, SAT's DC filters ring out first (the
  unit test runs every type against a twin that never sleeps: bit for bit the same until it sleeps, the twin under
  -90 dBFS while it does). On waking, the types without a free-running phase (SAT, CLIP, COMP, EQ3, DJ FILTER, DUCK,
  FUZZ, TRANSIENT) match the twin's first block exactly; the others' LFO phase (CHORUS, PHASER, GATE stopped, RING's
  carrier, TAPE's wow), CRUSH's sample clock and the noises' draws stood still while asleep, so they differ from the
  twin as a later start would, without a step. TAPE's HISS, VINYL's noises (crackle, pops, rumble, hiss) and SAMPLER's
  NOISE hold for 0.75 s of silent input, then fade out straight over 0.75 s (gone at 1.5 s), come back at once with
  the input, and the slot sleeps 0.25 s later (about 1.75 s); a fresh one is silent until its first input. The mix
  skips a voiceless track whose slots all sleep (and no DUCK key moves) as one with none; the master chain rests
  (`fxm_t.ran` 0) once both slots sleep or are NONE and its own EQ, COMP and LIMITER are at rest (its delay and EQ
  states under -90 dBFS, the COMP's reduction under 0.01 dB: then settled to 0). Stopped after a LOAD, the FX cost 0
  from the first block (the master's chain runs once); after playing, about 0.5 s after the last tail went under
  -90 dBFS (the noise floors about 1.75 s; the unit test `t_idle_inserts`); while playing, a silent or muted track's
  inserts cost nothing after 0.25 s of silence.
- Insert slots (`fxi_t`, any type; `fxi_type` switches with a 1.5 ms declick of the step): the slot's ids are TYPE
  then 7 values (64-71, 72-79); `fx_register_params` registers each type's table in both groups, and
  `fxi_control(slot, getf, ctx, PID_INS1)` reads them live.
  - SAT: DRIVE (0-30 dB), TONE (tilt), BIAS (even harmonics), MODE (TAPE / TUBE: the low half bends sooner), MIX,
    LEVEL. The cubic soft clip (x - 4/27 x^3 to |x| = 1.5) with first-order antiderivative anti-aliasing (the curve's
    mean between two inputs: closed form, no divide, inside the cubic; +-1 past a knee; a call with one divide where
    a knee or 0 is crossed), half a sample late (the dry too: MIX does not comb); the bias's DC taken off by an 8 Hz
    two-pole low-pass of each 32-frame chunk's mean, ramped across the next chunk (no recursion a sample, no step);
    louder small signals, quieter peaks (g^-0.4). 2026-11-29 (r10: "a weird metallic sound on the kick"): the curve
    ran raw (a driven kick folded its harmonics back as inharmonic partials) and the DC came off in 32-frame steps
    (a staircase at 1.38 kHz). Energy off the harmonics of a bin-exact sine (0.8), before -> after: the staircase at
    50 Hz -40 -> -86 dB (every setting); 1,250 / 3,100 Hz at 18 dB -41 / -22 -> -53 / -30 dB, at 30 dB -21 / -15 ->
    -28 / -25 dB; 6 dB -44 / -51 -> -68 / -72 dB (tests/unit/test_fx.c t_sat_alias bounds it). Host, scalar: +34 %
    at the defaults, +4 % at the dearest (a device bench recalibrates `CT_FXI_COST_PM`); flash about +7 KB.
  - CLIP: DRIVE (0-36 dB), CEIL (where it clips and its output), KNEE (hard .. round), MODE (SMOOTH: first-order
    antiderivative anti-aliasing; GRIT: the raw clip, aliasing on purpose), MIX.
  - COMP: THRESH, RATIO, ATTACK (0.1-100 ms), RELEASE (10 ms - 2 s), MAKEUP, MIX (parallel), MODE (PEAK, RMS, PUNCH:
    peak with a dual release: transients recover fast, sustained loudness slowly). Log-domain gain smoothing, a 6 dB
    soft knee, stereo-linked, its detector once every 8 frames.
  - CHORUS: RATE, DEPTH, WIDTH, VOICES 1-2, FDBK (towards a flanger), MIX. A half-rate 16-bit mono line (11.6 ms in
    the slot's 512 B, band-limited like a bucket-brigade chorus), stereo taps; only above ~160 Hz (the lows stay dry
    and centred: a chorused bass cancels itself at 6 ms).
  - EQ3: LOW shelf (30-600 Hz), MID peak (100 Hz - 8 kHz, Q 0.3-6), HIGH shelf (1.5-16 kHz), +-15 dB; a flat band
    costs nothing.
  - DJ FILTER: one knob, low-pass left (20 kHz -> 40 Hz), high-pass right (12 Hz -> 9 kHz), dry and free in the
    middle; RESO to Q ~7, the input dropping ~5 dB at the top so the peak stays bounded.
  - CRUSH: BITS 1-16 (continuous), RATE (44.1 kHz -> 300 Hz, sample and hold: the aliasing is the point), MIX.
  - TAPE: WOW (a sine plus drift, up to ~1 % at 1.4 Hz), FLUTTER, SAT (mixed in; SAT's anti-aliased curve since
    2026-11-29: 3,100 Hz at the top -21 -> -30 dB off its harmonics), HISS, AGE (low-pass 20 -> 2.5 kHz
    and a rising low cut), MIX. A 128-frame stereo line (2.9 ms) read 1.45 ms back: TAPE adds 1.45 ms latency; the
    dry of MIX comes off the same line (no comb).
  - VINYL: CRACKLE (density), POPS, WEAR (band-limits and narrows), RUMBLE, HISS. It makes its own noise in silence.
  - DUCK: SOURCE (OFF, a track, or a kit sound of kit slot 1 or 2; default kit 1's kick: § Mixer), DEPTH, ATTACK, HOLD,
    RELEASE, CURVE (the release's bend), MODE (TRIG: an envelope from each key note, `fxi_duck_hit(slot, frame)`;
    FOLLOW: the key's audio, `fxi_duck_key(slot, buf)`, -12 dBFS ducks fully).
  - 2026-11-30, six more (ids 11-16, appended; r10's picks). The TYPE picklist's groups: DRIVE SAT CLIP CRUSH FUZZ;
    DYNAMICS COMP DUCK TRANSIENT; TONE EQ3 DJ FILTER; MOTION CHORUS PHASER GATE RING (RING sits in MOTION: at a low
    FREQ it is a tremolo; no one-item SPECTRAL group); LO-FI TAPE VINYL SAMPLER. Their state fits `fxi_t.st` (288 B):
    none uses the slot's 512 B line or any new pool memory; the transport they sync to (`fxi_clock`: the grid's place
    at the block's first frame, `gnext - (next + n) / spp` after the seq ran, frames a 16th, playing, the track's
    swing, its PITCH) is kept inside PHASER's, GATE's and RING's state, so `fxi_t` did not grow. Stopped, a synced one
    runs on at the tempo from where it was; playing, it is phase-locked to the song's place (a jump in: SMOOTH's edge).
  - PHASER: RATE (`PF_RATE`: raw -9..-1 a division 4 BAR .. 1/32, 0..100 free 0.02-12 Hz), DEPTH (+- 0-3 octaves),
    CENTER (120 Hz - 5 kHz), FDBK (+-0.9, the input lowered with it), STAGES (4 6 8 12), STEREO (the right sweep up to
    half a cycle ahead), MIX (50: the deepest notches). First-order allpasses on one coefficient: stages / 2 notches
    (unit-tested); the coefficient (one tan) every 32 frames, straight between; CENTER and DEPTH eased (~6 ms), FDBK
    and MIX ramped. It widens while STEREO and MIX are up, and a second after STEREO went to 0 (the sides meet
    first); on the mono path the right side's state follows the left, so a widening starts with no step.
  - **Bars (0.3.8).** Every rate or time here that is named in bars (PHASER's 4 / 2 / 1 BAR, GATE / TREM's 1
    BAR, RING's SWEEP "a cycle a bar", GATE's RANDOM "a bar at a time", the DELAY's 1 BAR, the punch-ins' BAR
    times and their sweeps over a bar) is the playing pattern's bar: BEATS x 16 / UNIT steps (§ Sequencer, Time
    signature), 16 in 4/4. The note values stay what they are.
  - GATE / TREM: MODE (GATE: RATE is a step of a 16-step PATTRN, 16 patterns, the last RANDOM drawn a bar at a time;
    TREM / PAN: RATE is a cycle), RATE (1 BAR .. 1/32), SHAPE (square: on steps join .. a sine bump each), DEPTH,
    SWING (TRACK at its minimum, else 50-75 %: the inverse of the seq's swing on the grid's place), SMOOTH (0.5-40
    ms). Worked out every 16 frames, straight between, then SMOOTH's one-pole. PAN balances the sides at equal power
    (it widens). No MIX: DEPTH is the mix of a gain.
  - FUZZ / FOLD: MODE FUZZ (fxu_soft driven 0-48 dB, anti-aliased as SAT's, SHAPE its bias), RECTFY (half .. full
    wave by SHAPE, centred, then the curve: the octave up), FOLD (a triangle folder 1-8 folds, first-order
    antiderivative anti-aliasing: a divide a sample); DC off at 12 Hz, TONE's tilt, GATE (-72 .. -12 dBFS before the
    curve, a 6 ms follower: sputter), MIX (the dry half a sample late), LEVEL. Energy off the harmonics of a bin-exact
    sine (0.8) (test_fx.c t_fuzz_alias): 108 Hz at the top FUZZ -40, RECTFY -40, FOLD -57 dB; 1,255 Hz at 60 % -29 /
    -27 / -35, at the top -27 / -24 / -28 (first order, no oversampling: a kick and a bass stay clean; a high note
    at the top drive keeps some fold-back, SAT's at its top is alike).
  - SAMPLER: BITS (8-16, 12), RATE (39 32 26 22 16 11 8 kHz), SPEED (0-24 st: the rate lowered by them, as if
    sampled fast and played back down: darker and grittier, the pitch kept), DRIVE (the curve at 12 dB, mixed in),
    NOISE (the converter's floor at the rate: it hisses in silence, up to -44 dBFS), MIX. A 4-pole anti-alias filter
    at 0.42 x the rate, sample and hold at it, quantised, a 2-pole reconstruction at 0.45 x (the hold's images partly
    left). A new rate glides (~45 ms) so the filters do not ring. Unlike CRUSH it filters: dark, not aliased.
  - TRANSIENT: ATTACK (+-15 dB on onsets), SUSTN (+-12 dB on tails), SPEED (the slow detectors x 0.35-2.8), CLIP (a
    soft clip after, anti-aliased, mixed in), MIX, OUT. Every 8 frames on the chunk's peak, stereo-linked: a fast
    follower; a slow-attack copy of it (onsets: their difference); a slow-release copy (tails). On a drum
    (test_fx.c): ATTACK +100 +13.5 dB on the first 2 ms, -100 -12 dB, the tail untouched; SUSTN +100 the tail +7 dB.
  - RING MOD: FREQ (0.5 Hz - 5 kHz), FINE (+-1 st), KEY (FREE, x1/2 x1 x3/2 x2 x3 x4 the track's last note and its
    PITCH; the master's: any track's; C3 until a note), MODE (RING, AM: the input kept), SHAPE (SINE, TRI, SQUARE: a
    soft-clipped sine), SWEEP (+-2 octaves, a cycle a bar), MIX. The carrier a rotating pair (no function a sample).
  - Their cost: no transcendental call a sample (coefficients every 8-32 frames, ramped); 0 at a neutral setting
    (MIX 0; GATE DEPTH 0; TRANSIENT with nothing to do); PHASER's meter scales by its stages. Host bench (tools/bench.sh
    "inserts", % of a core, defaults mono / stereo, dearest mono / stereo): PHASER 10.5 / 11.2, 18.8 / 21.5 (6 and 12
    stages: a recursive chain, the host's worst case; the device ran EQ3 / DJ FILTER's chains at 0.4-0.55 x the
    host); GATE 1.5 / 1.6, 1.6 / 2.1; FUZZ 2.8 / 5.5, 3.6 / 7.3; SAMPLER 3.1 / 5.0; TRANSIENT 1.0 / 1.5, 2.8 / 3.7;
    RING 1.4. Their device figures (0.2.0's bench, § CPU budget) are in `CT_FXI_COST_PM` since 0.2.1: PHASER 24 /
    46 per mille (74 at 12 stages stereo), SAMPLER 39 / 63, FUZZ 21 / 41, TRANSIENT 14-27, GATE ~7, RING ~10. Flash: about 21 KB (PHASER's stages specialised mono / stereo, the other five one
    copy each); RAM and pool: none.
  - CODEC (0.5.11, id 17, last in LO-FI). The track and master slots share three controls, all 0–100 %.
    In 0.5.14, AMOUNT up to its default of 60 % restores the 0.5.11 sound. Once per packet (384 frames,
    about 8.7 ms), the effect makes one random draw for each of three upper bands. Highs and details masked
    by louder bands are more likely to fade out. Above 60 %, the top two bands get a boost when they come
    through, and the remaining detail is quantized more coarsely. The bass passes through. Both channels
    share the decisions and the fades. GLITCH (0) uses the fourth draw for a whole packet dropout, restoring
    the timing of 0.5.11. MIX (100) blends the result with the dry input. MIX at 0, or AMOUNT and GLITCH
    both at 0, passes the dry input. The existing slot holds the state. The insert id and its three values
    fit the existing project format. The extra TYPE changed the editor's parameter fingerprint in 0.5.11.
- DELAY (`fxd_t`, 40,956 B): one 12-bit line at half rate (22 kHz: 1.24 s), truncated toward zero (a dying loop
  ends in silence). TIME: FREE (5 ms - 1.2 s) or 1/32 .. 1 BAR with dotted and triplet values; a division too long for
  the line halves until it fits (still in time); a time change glides like tape. MODE: MONO, PING (left at T, right
  at 2T, the loop from 2T: T at most 0.62 s, a 1/4 from 97 BPM), WIDE (right at 3/4 T). What goes into the
  line (send + feedback) passes HP and LP, so each repeat is one pass more filtered; a soft limiter (|out| <= 1) on
  the feedback and FDBK at most 95 %: it cannot run away (unit-tested at the top
  with loud input, every mode). MOD wobbles the read; LOFI crushes the loop (bits, sample hold, darker), so each
  repeat is grittier. A mono line with stereo taps (not two lines) is what fits the RAM.
- REVERB (`fxr_t`, 14,868 B): an 8-line FDN at a third of the rate (14.7 kHz; the approach of Felucca's HALL, new
  code), 16-bit lines, pre-delay 0-100 ms, 2 allpass diffusers, Hadamard mixing, damping in 4 of the lines (the mix
  takes every echo through them), 2 drifting lines. SIZE, DECAY
  (0.2-12 s RT60), PRE, DAMP, WIDTH, TYPE (ROOM / PLATE / HALL), LOCUT.
- Master (`fxm_t`): 2 insert slots, EQ (LOW shelf 100 Hz, MID peak 200 Hz - 5 kHz, HIGH shelf 8 kHz, +-12 dB), glue
  COMP (RMS, stereo-linked; THRESH, RATIO 1-10, ATTACK 1-50 ms, RELEASE 50 ms - 1.5 s, MAKEUP, GLUE mix), LIMITER
  (CEIL -12..0 dB, its release): a 32-frame (0.73 ms) lookahead brickwall, the sliding minimum of the needed gain
  (one frame longer than the lookahead) with a release, box-averaged: no step, never over CEIL (unit-tested), plus
  a last clamp. Its latency is 0.73 ms. Send and master values are not track parameters: `FXD_PARAMS`,
  `FXR_PARAMS`, `FXM_PARAMS` are tables for the UI, stored with the project (slice 6).

## Punch-in and step FX

- 32 momentary FX in two pages of 16 on the white keys while the punch-in layer is open (FX held, or latched):
  character for hip-hop loop design, each unique, depths that go far, and never louder than the sound they play on
  (below). The target is MASTER by default, or a chosen track. With REC on they are written to a per-pattern step-FX
  lane.
- **A punch-in never makes the signal louder (0.3.8, the owner's rule: "it can only be the same volume or slightly
  lower").** Held, latched or from the step-FX lane, on the MASTER or on a track, in both CPU MODEs (the guard is
  inside `fxp_process`, so every caller has it):
  - **The ceiling is the dry level: its peak, its short level and its average.** `fxp_process` measures the target
    before the punch-ins (the dry) and after them, 16 frames at a time: each side's peak, its mean square through a
    5 ms one-pole (the short one) and through a 1 s one (the average). One gain of at most 1 for both sides (no
    image shift) holds the output under the dry on all three: the peak and the short mean square under the dry's
    highest of each in the last 35 to 70 ms (two windows of 35 ms, the older dropped as a new one starts: flat
    between a bass note's crests, no droop, and as far back as OCTAVE UP's heads read), the average under the
    dry's own. The gain goes down at once: a chunk's gain is never over the goal measured on that very chunk (the
    whole call's goals are known before any is applied: the block is in hand, so no lookahead and no latency; a
    call's first chunk ramps down from the last call's gain and holds each frame to the peak reference
    meanwhile). It comes back up over about 150 ms, a straight line between the 16-frame points. It runs only
    while a punch-in sounds, and for the few ms its gain takes to return to 1 on the dry after the last one let
    go (`guard_tail`; `fxp_sounding` holds until then: no step at the end).
  - **A punch-in that plays older sound in place of the dry** (`GD_HOLD`: STUTTER, TAPE STOP, VINYL BRAKE, ECHO
    FREEZE, REVERSE, HALF TIME, ROLL, SCRATCH, BACKSPIN, SPIN-UP, GRAIN, DOUBLE TIME: a repeat falls where the dry
    is between hits) is held to the dry's highest peak and short level since it was engaged, not to the last 70
    ms: the windows stop turning while it sounds. SCRATCH and BACKSPIN play what came before the engage, so the
    reference also follows the target while the layer is open (the pre-roll's 372 ms, two windows of it). Repeated
    hits can fill gaps in the beat. STUTTER also follows the dry signal's 500 ms average to keep a train of
    repeats from getting louder than its source. ECHO FREEZE plays its old sound on top of the dry and uses
    the highest average since engagement. The other GD_HOLD effects retain the peak and short limits alone.
  - **What it holds down.** The ones that add: ECHO FREEZE's, OCTAVE DOWN's and OCTAVE UP's layer on top of the dry
    (LEVEL stays: it is how much of the layer is heard; the sum is what the guard holds), JET's feedback, VOWEL's
    and LOFI RADIO's make-up, a filter's resonance, BITCRUSH at one or two bits, RISER's noise and LOFI RADIO's
    static (both are the punch-in's output: with the dry silent they are silent too, less than before 0.3.8, never
    more). And anything that only moves the phase: a KILL's two bands, or a layer under the dry, can stand a
    waveform's peak 1 to 3 dB up at the same level, and the peak is the ceiling: those sit that much under.
  - **Quieter is fine; the floor is best effort.** The aim is 0 to -1 dB of the dry. A filter or a band that takes
    sound away sits lower, and stays there: no make-up was added (a lift that follows the level pumps with the
    kick, and a lift held to the dry's peak is a limiter by another name), no limiter, no default retuned. Meant
    to cut, so with no floor at all: GATE CHOP, SIDECHAIN PUMP, the three KILLs, TAPE STOP, VINYL BRAKE, BACKSPIN,
    SPIN-UP, ECHO OUT's cut, and any MIX / DEPTH / DRY turned down. The measured levels: § RAM and flash, 0.3.8.
    Unit suite `fx` (`t_punch_guard`: all 32 at their defaults and at all 16 corners of their values, on a hot drum
    and bass bar and on a tone: peak to 0.01 dB, the short level and the average to 0.5 dB, each one's floor at
    its defaults) and `mix` (through the mix: MASTER and a track, a key and the lane, both CPU MODEs); host
    `tests/host/punch_loud.txt`.
  - **The send punch-ins** (DUB THROW, WASH, ECHO OUT) put the target into a bus at unity at most, together too
    (`fxp_sends` caps the sum). The DELAY caps feedback at 95 %. A track throw follows LEVEL and PAN and
    stays out of other tracks’ stems. For either target, `throw_guard` compares the mix including both returns
    with the dry sum. Repeats can fall between the original notes and tails continue after release.
  - **No DRIVE, GAIN or boost knob on a punch-in, from now on.** LP FILTER's and HP FILTER's DRIVE and LOFI RADIO's
    DRIVE are gone (0.3.8): they were the knobs that made a punch-in louder, and a knob whose job the guard takes
    back is a dead knob. Their slot is left empty (the stored values keep their places; since 0.3.11 the knobs close
    up over it: CUTOFF RESO MIX and BAND NOISE MIX on K1-K3, `nav.c` `pin_slot`, the UI's map only),
    the drive inside is fixed at the old default (the filters clean, LOFI RADIO 40 %), and a value an older project
    or a recorded step-FX entry holds in that slot is ignored: it stays in the file as stored (`project_clamp` and
    the pattern's unpack leave an empty slot's byte alone) and `fxp_values` plays it as the slot's 0. Nothing to
    convert, no version bump (`fx.h` `fxp_has`: a value is a knob when it is inside the count and has a name). A punch-in's colour comes from what it does to the sound, not from level.
- Code (`fxp_t`, `fx.h` `fxp_id_t`, stored: append only; page 2 appended 2026-11-30): each has up to 4 values
  (`FXP_PARAMS[id][4]`, `param_def_t` tables with raw ranges of 255 steps at most, `FXP_NP` how many), the most
  useful first, DEPTH or MIX last where it fits; continuous values are FX settings (no p-locks); a choice of more than
  3 shows the picklist. Each fades in and out over 8 ms (unit-tested click-free at engage and release, at its
  defaults and with every value at its bottom and its top, |out| < 4 on a 0.5 tone) and costs nothing once out. The
  fade's goal while held is the MIX (or DEPTH): a turned MIX slews at the fade's pace; DRY / LEVEL slew over 5 ms;
  coefficients move every 16 frames; a loop's choice (RATE, SIZE, PATTRN, START, SPEED) turned while it plays starts
  it over (fade out, a fresh capture). `fxp_engage(p, id, bytes)` / `fxp_release` set request bits from the main
  loop; `fxp_set` changes a value live; the render applies them.

On the FM-1 each punch-in has one spelling, 7 letters at most (0.3.11, `fx.h` `FXP_NAMES`: the overlay, the lane
editor, the step strip, the messages and the guide all say it; the lane editor had the longer names of the tables
below until then). Page 1: STUTTER TAPSTOP LOWPASS HIPASS, CRUSH BRAKE CHOP DROP, FREEZE REVERSE RADIO PUMP, OCT DN
WOBBLE HALF ROLL. Page 2: SCRATCH BK SPIN SPIN-UP THROW, WASH ECH OUT RISER KILL L, KILL M KILL H JET VOWEL, RING
GRAIN OCT UP DOUBLE. The tables keep the long names and each value's stored slot (K1-K4 as stored: the knobs close up
over an empty one).

| # | Page 1 | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- | --- |
| 1 | STUTTER (beat repeat) | RATE 1/4 1/4T 1/8 1/8T 1/16 1/16T 1/32 | DECAY (the repeats fade) | PITCH -12..+12 st a repeat (to +12 / -24) | MIX |
| 2 | TAPE STOP | TIME 1/8 .. 1 BAR | CURVE | DARK (darker as it slows) | MIX |
| 3 | LP FILTER (a DJ's filter: engaged, it glides from open to CUTOFF in ~30 ms; turned, it glides there) | CUTOFF 80 Hz-14 kHz (817 Hz) | RESO | (empty since 0.3.8: DRIVE before) | MIX |
| 4 | HP FILTER (the same, from 20 Hz up) | CUTOFF 40 Hz-8 kHz (597 Hz) | RESO | (empty) | MIX |
| 5 | BITCRUSH | BITS 1-16 | RATE 44.1 kHz .. 1.4 kHz | JITTER (the hold's clock) | MIX |
| 6 | VINYL BRAKE | TIME 1/16 .. 1/2 | DARK | WOW (the platter wobbles) | MIX |
| 7 | GATE CHOP | RATE 1/8 .. 1/32, triplets | DUTY 10-90 % | EDGE 10 .. 0.5 ms | DEPTH |
| 8 | PITCH DROP | TIME (glide) | DROP 1-24 st | CURVE (slow start, then dive) | MIX |
| 9 | ECHO FREEZE | SIZE 1/16 .. 1/2 (3/16, 3/8) | LEVEL | DARKEN (a pass) | DRY |
| 10 | REVERSE | SIZE 1/16 .. 1/2 | SWELL | TONE | MIX |
| 11 | LOFI RADIO (its drive fixed at 40 %) | BAND | (empty since 0.3.8: DRIVE before) | NOISE (static into the band) | MIX |
| 12 | SIDECHAIN PUMP | RATE 1/2 .. 1/16 | SHAPE (the dip's curve, ^1 .. ^8) | OFFSET (in the beat) | DEPTH |
| 13 | OCTAVE DOWN | LEVEL | TONE | OCT -1 -2 | DRY |
| 14 | WOBBLE | RATE 1/2 .. 1/32 | DEPTH | SHAPE SINE TRI RANDOM | MIX |
| 15 | HALF TIME (an 8th from each beat line, slowed: in time at 1/2) | SPEED 1/2 1/3 1/4 | TONE | MIX | |
| 16 | ROLL | PATTRN BUILD (1/8 -> 1/16 -> 1/32) STEADY TRIPLT SWING RANDOM (each start split 1, 2 or 4) | START 1/4 1/8 1/16 | RISE 0-12 st over a bar | FADE -100 (in) .. +100 (out) over a bar |

| # | Page 2 | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- | --- |
| 1 | SCRATCH (turntable: back and forth over the last audio, in time) | RATE 1/4 1/8 1/8T 1/16 | DEPTH (how far back) | STYLE BABY, CHIRP (forward stroke only), TRANS (8 cuts) | MIX |
| 2 | BACKSPIN (the last audio spun back to a stop) | TIME 1/8 .. 1 BAR | SPEED 1-8 x | CURVE | MIX |
| 3 | SPIN-UP (from a stop to speed; up to speed it plays half the TIME late: in time) | TIME | MODE ENGAGE (stops, spins up), RELEASE (held: stopped; let go: spins up, then back to live) | DARK | MIX |
| 4 | DUB THROW (into the DELAY, its feedback up while held; the tail rings) | SEND | FDBK (capped 95 % by the delay) | TONE (the delay's LP) | TIME SAME 1/16 .. 1/2 (the delay glides there) |
| 5 | WASH (into the REVERB, DECAY up) | SEND | DECAY | DAMP | DRY |
| 6 | ECHO OUT (the moment thrown in, then the dry and the buses' input cut: only the tails) | TAIL (feedback / decay) | THROW 1/16 1/8 1/4 | SPACE (delay .. reverb) | CUT |
| 7 | RISER (noise band rising, the target pitched up and high-passed) | TIME 1/2 .. 4 BAR | NOISE | PITCH 0-24 st | FILTER |
| 8 | KILL LOW (isolator: 24 dB/oct, two SVF stages) | FREQ 40-800 Hz | DEPTH | RESO | |
| 9 | KILL MID (low-pass under LOW + high-pass over HIGH) | LOW 100 Hz-2 kHz | HIGH 800 Hz-12 kHz | DEPTH | |
| 10 | KILL HIGH | FREQ 1-12 kHz | DEPTH | RESO | |
| 11 | JET (flanger: a triangle sweep 0.05-7 ms, feedback bounded) | RATE 2 BAR .. 1/8 | DEPTH | FDBK -100..+100 (85 % at most) | MIX |
| 12 | VOWEL (two formants, by hand: no sweep of its own) | VOWEL A E I O U (a morph, shows the nearest letter; glided) | RESO | SHIFT -100..+100 (the throat's size: the formants +-0.6 oct) | MIX |
| 13 | RING (ring mod, a rotating phasor) | FREQ 30 Hz-3 kHz | SWEEP +-3 oct over a bar | SHAPE SINE SQUARE | MIX |
| 14 | GRAIN (two triangle-windowed heads, each grain from a new place, half rate) | SIZE 10-200 ms | SPREAD | PITCH jitter 0-12 st | MIX |
| 15 | OCTAVE UP | LEVEL | TONE | OCT +1 +2 | DRY |
| 16 | DOUBLE TIME (the 8th before, at twice the speed, twice: in time, an octave up; from a beat line) | TONE | MIX | | |

- Old step-FX entries (PATTERN_VERSION 2: two depths a, b) migrate on unpack (`fxp_from_v2`): the same sound where a
  knob kept its meaning (STUTTER 1/4 1/8 1/16 1/32 -> the same rates, TAPE STOP's time to the nearest choice, ...),
  the new values at their defaults (ROLL's old build speed is gone: BUILD).
- **Time knobs dropped (2026-12-01, PATTERN_VERSION 4, PROJECT_VERSION 9; the ids kept).** SWEEP LP / HP became LP /
  HP FILTER (no TIME, no MODE: a held filter a hand moves), HALF TIME and DOUBLE TIME lost SIZE, VOWEL lost RATE (no
  triangle of its own: K1 is the vowel, K3 SHIFT, a throat size; RANGE had no job left without a sweep). Version 3
  entries migrate on unpack (`fxp_from_v3`; version 2's straight to these): LP / HP's CUTOFF from the old DEPTH
  (LP 2 kHz x 2^(-4.32 DEPTH), HP 300 Hz x 2^(3.7 DEPTH): the old sweep's end), RESO kept, DRIVE 0, MIX 100; HALF
  TIME's SPEED TONE MIX and DOUBLE TIME's TONE MIX shifted down; VOWEL its defaults. A version 8 project loads with
  these five punch-ins' values at their defaults (`FXP_V4_IDS`), the others kept.
- **HALF TIME and DOUBLE TIME's chunk** is an 8th (2 steps), on the beat grid: playing, the first chunk starts on the
  next beat line (a press up to a 64th late counts as on it; the dry plays until then; `fxp_clock`, the mix's grid
  place); stopped, at once. Decision (2026-12-01): the brief asked for one beat, but a beat does not keep the
  capture's quality at 90 BPM: HALF TIME would record a beat at 1/4 rate (1/2 speed; 1/11 at 1/4) and DOUBLE TIME at
  1/6 (the low-pass 4.4 kHz -> 2.2 kHz after the slowdown, an octave darker than the old default), so the longest
  aligned chunk that keeps the old default's (SIZE 1/8) rate is used: HALF TIME half rate at 1/2 (1/4 at 1/3, 1/6 at
  1/4, as before), DOUBLE TIME a third (its read now lags 1.5 chunks, not 2: the old default recorded at a quarter).
- One shared capture buffer (24,576 B: 8,192 frames of 12-bit stereo) serves the 18 that play recorded sound; one of
  them runs at a time (engaging another fades the first out, then starts). The capture starts at the engage (a
  stutter's first repeat is the live sound) at the full rate when what the FX needs fits (186 ms), else at 1/2,
  1/3 .. 1/16 of it, as a sampler holds a long sample at a lower rate: at 90 BPM a 1/16 stutter is full rate, 1/8
  half rate, 1/4 quarter rate (darker); long tape stops start dull; a pitched-up STUTTER or ROLL holds twice its
  length. Loop and chunk ends crossfade over 3 ms; a stop reads two capture frames behind its head. SCRATCH and
  BACKSPIN read the **pre-roll**: while the layer is open (`fxp_t.arm`, the main loop) or the lane has one of them in
  the next 4 steps (`arm_lane`, the render) and no capture FX runs, the buffer records the target at half rate (372
  ms); they read back from its end at the engage (a jump-free start: the newest frame is the live sound). The meter
  counts the pre-roll at 2 per mille. The eleven that need no buffer stack on top (sweeps, kills, VOWEL, radio, RING,
  crush, chop, pump); chop and pump count from their engage.
- The send punch-ins (DUB THROW, WASH, ECHO OUT) run in the mix (`fxp_sends`, at the block's start): their fades a
  block at a time; what the target adds into each bus (a track's after its punch-ins and fader, the MASTER's dry sum before the
  returns), what its dry keeps, the buses' other input (ECHO OUT on the MASTER), all ramped across the block; the
  DELAY's FDBK / LP / TIME and the REVERB's DECAY / DAMP weighted toward theirs while they play, let go over about 1.5 s
  after (95 %), then they stop sounding.
- The gestures: hold FX; the 16 white keys are the page's punch-ins (white 1 STUTTER .. 16 ROLL; OCT+ page 2:
  SCRATCH .. DOUBLE TIME, OCT- back: the lit OCT points to the other page), held = engaged with the project's values
  for it, let go = released (each key releases the punch-in it engaged, FX up, page flipped or not). **Latch**: FX held
  over 2 s (`NAV_LATCH_MS`; shown when it passes, FX still down) keeps the layer open after FX goes up (LATCHED on the
  overlay, FX's LED at the middle level); the keys stay hold-to-play, so a hand is free for the knobs; a press of FX
  under 2 s closes it (and opens nothing). Since 0.4.1 a page's button closes it too (SEL ENV LFO EDIT GLO ARP: the
  latch ends and that page opens, as it was left) and so does HOME, which is then HOME as ever (a tap the MIXER, a
  hold its layer); SEQ still opens the lane editor and OCT+ page 2. A project loaded or begun ends it. A quick tap
  of FX without the latch is the FX page, as before. **Knobs**:
  K1-K4 edit the punch-in held or touched last (`nav_t.pin_sel`; the overlay underlines its key and name, the knob
  strip shows its values, closed up over an empty slot): `core_pin_value` writes the project's value and sets it live. While the layer is open
  ALGORITHM picks the target (MASTER, TRACK 1-12; saved in the project, `project_fx_t.pin_target`; 0.3.11: from
  MASTER the first click right is the selected track, the one in hand, then on by one; left walks down to TRACK 1,
  then MASTER; the overlay shows it in large type with ALGORITHM = TARGET), the lit white keys
  are the page's punch-ins sounding, and black 7 clears the playing pattern's step-FX lane (the overlay's hint rows
  say so: BLK 7 CLEAR STEP FX, SEQ STEPS, OCT+ PAGE 2, and FX CLOSE while latched). A key engage applies at
  the next block (5.8 ms), not quantised.
- **The lane editor** (2026-12-01): in the layer, touch a punch-in's key (it engages while held, as always), then SEQ:
  the white keys are steps 1-16 of the step-FX lane for that punch-in (`nav_t.sfx_edit`; OCT- / OCT+ page through
  17-64 within the pattern's master length; "STEP FX" and the punch-in's name on the overlay, the lane's steps there
  and in the step grid). A tap (down and up within 350 ms, as a lane's step since 0.3.13: a step held longer and
  let go changes nothing) places it for one step (len 4 quarter steps) with the project's values for it; a tap
  where it plays (its step, or a span over it) takes that entry out; a step holding another punch-in gets replaced.
  A held step + a tap of another: one entry over both and the steps between (len = steps x 4, 255 at most; its own
  entries inside the span go). Held steps + K1-K4: each one's entry's own values (the knob strip shows the first held
  step's, glowing like a p-lock; a step without one gets one first). LEDs as step entry's: its steps at the middle
  level, another punch-in's dim, the playhead (the master length's step) and held steps bright, past the length
  dark; SEQ lit. SEQ again, or the layer closing (FX up unlatched, a tap of FX latched), is the punch-in keys again
  (SEQ in the layer never flips step entry). Stopped or playing; each edit is one undo level (HOME + UNDO); entries
  that move several fields go through `core_sfx_put` (the render held off). Host: `tests/host/punch_lane.txt`.
- **The browser's editor** (0.5.0, docs/REMOTE.md § The editor UI): GRID's FX lane edits the same lane with the same
  calls (run on the browser's copy, sent as one POKE of the entries: `ed_poke` writes them with the render held off),
  and PUNCH plays the punch-ins live through the editor's verb `ED_V_PUNCH` (`core/edit.c` `ed_punch`: `core_punch`
  as a held key, REC records it, no layer opened on the FM-1, let go when the editor's lease ends; id 127 the pre-roll's
  wish, bit 1 of `fxp_t.arm` beside the layer's bit 0). The values the editor pokes into `project_t.pin` are set live
  (`core_pin_value`). Host: `tests/host/punch_editor.txt`.
- Storage: each punch-in's values are project-wide (not per track or per target: one sound per effect, the same
  wherever it plays), `project_t.pin[32][4]` (raw - min, PROJECT_VERSION 8, 128 B; versions 2-7 migrate with the
  defaults; version 8 as above). The step-FX lane (`pattern_t.sfx`, PATTERN_VERSION 4; 2 and 3 migrate): one entry a step, 64 steps, on the pattern's master
  length (the longest track): `sfx_t` {id = the punch-in + 1 (0 none), len in quarter steps 1..255, v[4] the values
  as recorded}. With REC on and playing, a punch-in's press writes it at the nearest step (past half way: the next)
  with the project's values, its release the length held and the values it ended on (a knob turned while held is
  recorded; turned later, it changes nothing recorded). Playback: the step's grid frame (EV_STEP) engages it with the
  entry's values, `len` quarter steps later releases it, both at their exact frame (the punch-in's process splits
  there); a punch-in held on its key is the hand's (the lane leaves it alone); a stop releases the lane's. It packs into
  the bank after the locks: 7 bytes an entry (step, id, len, 4 values; version 2's 5 bytes still unpack), the count in
  the header's spare u16; undo and the pattern clipboard carry it, a page copy does not.
- CPU: one punch-in sounds on top of the machine; `CT_FXP_COST_PM` (the device bench's `pin NAME` and `pin NAME max`
  rows: the defaults, every value at its top) feeds the meter and the governor. The guard (0.3.8) is three short
  loops a block on top while any of them sounds (the dry's peak and squares, the output's, the gain; a divide and
  two square roots a 16-frame chunk at most): `CT_FXP_GUARD_PM`, 0 since 0.4.4: the `pin` rows of a 0.3.8 or later
  bench time the guard with each punch-in, so it is in `CT_FXP_COST_PM` (a stack counts it once a punch-in, on the
  safe side; `tools/calibrate.py HOST_PIN_GUARD` stays for an older bench). Its state is 14 words of
  `fxp_t` (`FXP_STATE_WORDS` 273; 258 at 0.3.7, 259 with the bar). Page 2's are host bench x 2.5
  placeholders (`tools/calibrate.py HOST_PIN`) until a device bench times them: host 5-9 % of a core for the capture
  and filter ones, 0.8 % for the send ones (which wake the DELAY / REVERB, their own cost). Page 1's ten capture FX
  keep the folded one-FX loop (their switch a constant); page 2's capture FX share one out-of-line loop (a switch a
  frame: +30-60 % on the host, 27 KB less flash).
- RAM and flash (2026-11-30, `./build.sh`): image 663,800 B of 737,212 (+27,372 B over 0.1.10's 636,428); .data + .bss
  76,448 B; **pool 335,836 B of 344,064 (8,228 B free: the build's 8,192 B headroom line, just)**: `fxp_t` 1,312 B
  (values as int16, the state 1,032 B), the patterns' lanes +2 x 128 B, the project +128 B.
- The six new inserts (2026-11-30, § FX): image 685,124 B (+21,324 B; 52,088 B left in the app slot); .data + .bss
  and the pool unchanged (8,228 B free): their state lives in the slot's `st`, the transport too (a first try with
  it in `fxi_t` cost 228 B of pool and broke the headroom line).
- The time knobs dropped, the lane editor, KEYS (2026-12-01, 0.2.2): image 689,396 B (+4,272 B; 47,816 B left in the
  app slot); .data + .bss 76,448 B and the pool 335,836 B unchanged (8,228 B free): the new punch-in state (the
  filters' and VOWEL's glides, the grid place, the chunk's wait) fit `pin_t` by dropping two unused fields, the
  editor's state is `nav_t`'s (.bss), KEYS the old spare byte of `project_perf_t`.

## Mixer

- Per track: volume, pan, send A / B, mute / solo.
- The MASTER pot is the master volume.

Slice 5B, `app/src/core/mix.c` (`core_render` calls `mix_begin`, the voices, `mix_end`). The routing:

```
voices ─> track t's mono buffer (a kit track's stereo pair once a panned sound plays; a kit sound's own
          DLY SEND / REV SEND go from the voice to the buses, after its LEVEL and PAN)
track t ─> INSERT 1 ─> INSERT 2 (mono; from a slot that widens, CHORUS, stereo) ─> [punch-ins, target track t]
        ─> LEVEL x PAN ─┬─> master sum
                        ├─> x DLY SEND ─> DELAY bus ─> fxd_process (100 % wet) ─> master sum
                        └─> x REV SEND ─> REVERB bus ─> fxr_process (100 % wet) ─> master sum
master sum ─> [punch-ins, target MASTER] ─> master INSERT 1 ─> INSERT 2 ─> EQ ─> glue COMP ─> LIMITER
           ─> (app.c) MASTER volume ─> 24 bits
```

**The sends run a block behind (0.2.12, LOW LAT; decided with the product owner 2026-12-01).** The DELAY and REVERB
work on the send buses of the block before: the buses a block's voices and faders fill are run through the two FX
during the next block (on the second core, beside its voices: § Render), and their returns join that next block's
master sum. So a send's return is one block (256 frames, 5.8 ms) later than its dry sound, and both FX take that back
out: the dry sound keeps its latency, **the DELAY's echoes land on the frames they always did** (its heard taps read
a block less far back; the loop that feeds back keeps its length, so every repeat is in time), and **the REVERB's
pre-delay is a block shorter** (255 of the 256 frames: it works in thirds of the rate; with PRE at its default 10 ms
the reverb is one frame late, with PRE under 5.8 ms it starts up to 5.8 ms later). Limits: a DELAY time under 5.8 ms
plus 3 half-rate samples (FREE MS at its very bottom; WIDE's right tap under 7.9 ms) cannot be taken back whole, so
that tap sounds as soon as it can. The same lag and the same compensation on one core, in the host simulator and in
the export, so they sound like the FM-1. POWER (the whole tail a block late) runs the sends in their own block, with
no lag to take out. `fx/fx_send.c` has the DSP, `core/mix.h` the buffers, `tests/unit/test_fx.c` and `test_cpu2.c`
(`send_lag`) the proofs: the DELAY's lagged output is the unlagged one's a block on to the bit; in the mix, heard
alone, its echoes are on their old frames to the bit; the REVERB with PRE 0 is exactly a block late, with PRE 10 ms a
frame late (the rest 65 dB under it: its lines' slow wobble updates every 16 samples, 5 off).

- The track's values (inserts, LEVEL PAN DLY SEND REV SEND: the MIXER page's four rows; VOL, SEND A and SEND B until
  0.3.11) are read once a block: the base or the track lane's lock plus
  the LFOs (`vpool_value`), so p-locks and LFOs reach them; a KIT track takes the lock from the first of its
  sounds' lanes with that parameter locked now. The gains ramp across the block. LEVEL 100 is unity (127: +2 dB); pan
  is constant power (a stereo track: the balance); sends are post-fader, linear (SEND 127 = unity).
- A kit sound's LEVEL and PAN stay per voice, scaled so a centred sound is 1 a side: with the track's pan the result
  is the old single-stage law. Kit sounds' DLY SEND / REV SEND are per voice (pre-insert).
- MASTER is applied after the LIMITER: the chain sees the same mix whatever the pot, and the output never passes the
  ceiling (default -1 dBFS).
- Free when idle: a track with no voice and no insert awake is skipped (an insert sleeps after 0.25 s under -90 dBFS in
  and out, and starts asleep: § FX, idle inserts); a send bus whose input and return have been under -90 dBFS for
  0.5 s is skipped (0.2.4; until then -100 dBFS for 1.5 s). 0.2.12: the bus's input peak is one pass over the pair,
  and the return's is looked at only while the input is silent (four passes a bus a block before: about 12 per mille
  for the two buses on the chip).
- The faders in the legs (0.2.12, LOW LAT; § Render): each group of tracks is faded on the core that rendered it,
  right after its inserts, into the sum (the first core's) or a partial sum (the second's, added after the join) and
  into its own set of send buses. The sum is the same to the bit on one core (the tracks in their order); with two
  cores the two partial sums add in another order (float noise). The punch-ins' target track is faded after the
  join (the punch-ins are one machine fed by the block's events); POWER fades after the join as before.
- Mute and solo stay the sequencer's (a muted track fires no notes: its ringing notes and FX tails ring out; § Mutes).
- DUCK keys (`fxi_duck_source`): SOURCE 1..12 a track, 13..34 a kit sound (13: kit 1's first sound, the kick: the
  default; before PROJECT_VERSION 10 they were 1..8, 9..30, moved up as an older project loads). TRIG: each note-on of the source (`fxi_duck_hit` at its frame); FOLLOW: a track's buffer
  (`fxi_duck_key`; a lower track keys after its own inserts, before its fader since 0.2.4; the two stay on one core);
  a kit sound has no buffer of its own, so FOLLOW from a kit sound keys from its hits.
- CPU: each block the mix sums `fxi_cost_pm` of every slot that ran (mono or stereo), the post hooks, the sends that
  ran, the master, the punch-ins, plus `vpool_cpu_pm` and 9 for the machine: `mix.total_pm`; each core's share in
  `mix.core_pm[]` (each core: its group's voices, post hooks and inserts, and since 0.2.12 in LOW LAT its faders; the
  second also the send FX it runs; the first the punch-ins, the master and the machine), the dearer one driving the
  governor. Since 0.2.9 a sounding track's fader counts too
  (`MIX_FADER_PM`, from the bench's "mix 8va" faders stage). The
  governor: a block's path over `MIX_CORE_PM` (880 with render-ahead, 850 without, § CPU budget "0.2.13"; two cores, 0.2.9: the longer of the two parallel legs plus the
  first core's serial part, § CPU budget "0.2.9: the path"; one core: the whole), the long leg's oldest released
  voice fades out over 5 ms (`vpool_shed_grp`), one a block and leg; when none is left the header's CPU flashes in
  the warning colour. A render over 90 % triggers `app_overload`. The next four blocks (23 ms) shed on the
  longer leg even when the estimated path fits. Each new overload restarts that response. After four blocks
  without another report, only the path estimate can trigger this shedding. The header keeps the measured
  overload visible for half a second, independently of admission and the debt valve.
  0.2.13 (§ CPU budget): before a block with
  new notes the admission steals the oldest voices to hold the lines, and after each block the debt valve steals or
  mutes by the clock; either flashes the CPU for a quarter second (`mix_t.warn`). The render's work stays bounded: no
  allocation, fixed loops over 12 tracks, 26 slots and 2 buses.

## Controls

**1.0 panel.** GLO identifies the section and position. Hold EDIT, GLO or ARP for a short reference.
FX keeps its immediate performance layer with key hints. On KIT the blank ACCENT+SLIDE bank is skipped,
and MAP and BREAK identify the affected drum lanes. DEVICE shows audio diagnostics. The SAVE hint follows
the same priority as the button. A GEN preview can only reach flash after commitment. If a queued save
comes due during preview, revert the preview and save the committed pattern. A held SAVE commits the
preview on release and leaves a previously queued save active. The two operations have distinct labels.
SAVE blinks twice as fast during a preview. If a protected queued save reaches a stop with the picker
open, keep the draft name and destination and ask the player to finish the save explicitly.

An insert TYPE browse uses the render's own declicked switch to hear factory defaults until confirmation.
Only the selected insert is overridden. CPU HIGH choices are silent in the picker, with the previous
insert still in place. Cancelling restores the project values, locks and modulation on the next block.
The old effect's audio tail is lost when switching. No project bytes or undo data are changed by audition.
An edit from the computer, a stop or a sound set handover ends the audition.

The panel: 7 detented endless encoders without push (SELECT, ALGORITHM, PRESETS, K1-K4), MASTER (a pot), 14 buttons
(FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+), 27 keys F3..G5 (16 white + 11 black) with velocity
from `touch.h`.

The control map is a state machine apart from the hardware (`app/src/ctl/nav.c`), unit-tested like hands on the
panel.

- White keys = steps 1-16 of the page (SEQ lit: step entry); OCT- / OCT+ page through steps 1-64 within the
  track's length. A tap toggles a trig (at velocity 127: softer hits and ghost notes come from VEL or a p-lock);
  a held step takes knob turns (below). Live record keeps the played velocity.
  **A tap is a key down and up within 350 ms** (0.3.13, `NAV_STEP_TAP_MS`). A step held longer and let go with no
  knob turned changes nothing: an on step stays on, an off step stays off (until then any release without a knob
  toggled it, so holding a step to read it on EDIT switched its note off). The time counts from the newest step
  key's press (`nav_t.step_ms`, 16 bits of the clock); `nav_frame` marks the keys held past it (`held_long`), so a
  step held long stays untouched even when another is tapped beside it. The same for a KIT's lanes (the same keys)
  and for the step-FX lane editor's steps (§ Punch-in and step FX). Both fields sit in bytes the layout left spare:
  `nav_t` is no bigger. Scenario `step_hold`, unit suite `nav`.
- A note played on the keys ends when its key is let go, whatever happened while it was down (0.2.18,
  `nav_t.live_keys`, scenario `key_release`): the key remembers the track, the note (or the live chord's notes, or
  the arp's) it was pressed with, so HOME or FX held at the release, another track on ALGORITHM, another octave or
  an open picklist change nothing; SEQ ends what is down at once (the keys turn into steps under the fingers). A
  MIDI track's note-off goes out the same way, to the channel its note-on went out on; a project loaded, started
  new or cleared under a held key lets the MIDI tracks' notes go before the core is rebuilt (`core_reload`).
  Until 0.2.17 the release only sent the note-off in play mode with HOME up and the punch-in layer closed: a key
  held over a SEQ tap, or let go with HOME or FX held, sounded for good.
- SEQ toggles the keys between step entry and playing notes (in the punch-in layer it opens the step-FX lane editor
  instead, § Punch-in and step FX); arming REC turns them into play keys too (below). In play mode OCT- / OCT+ shift the octave (+-3; it says OCTAVE +1, 0.3.11), a melodic track's 27 keys are
  notes from F3 (KEYS SCALE: the 16 white keys the scale in order, the black ones silent, § Sequencer), and a KIT's
  black keys (and white keys 1-11) play its sounds.
- On KIT tracks the black keys select the sound and play it at the key's velocity (in step entry an audition,
  playing or stopped, never recorded, even with REC on while playing).
- ALGORITHM = track 1-12, PRESETS = pattern A1-D16 (queued while playing), SELECT = the page's bank of 4 values. K1-K4 edit the
  4 values shown in the bottom strip.
- **A page's button again goes to its next section's first bank, and wraps; SELECT walks every bank** (0.3.11, one
  rule on every page; until then the button stepped one bank). The sections (`nav_page_sections`): SEL: the engine's
  banks > TUNE (a KIT: DRUM > MIX > KIT); ENV: FILTER > F ENV > AMP ENV > PITCH ENV (0.3.13, where the track has it); LFO: LFO 1 > 2 > 3; FX: INSERT 1 > INSERT 2
  > DELAY > REVERB. GLO shows TRACK > SONG > MASTER > CHAIN > DEVICE and the position within each multi-bank
  section. EDIT groups the three GEN banks into one section. Each ARP bank is its own section. The other
  pages show the groups as dots (§ UI).
- Pages (banks of 4):
  - **SEL** = the engine's parameters (up to 4 banks), then TUNE: the track's PITCH and FINE and two blank places.
    A KIT has four banks (0.3.11, `NAV_KIT_BANKS`), named beside the dots: DRUM 1-4 and DRUM 5-8 (the selected
    sound's model's 8), MIX (the selected sound's LEVEL PAN DLY SEND REV SEND), KIT (MODEL, the kit's PITCH and FINE:
    every sound's on top, SIZE 11 / 22). MODEL is a list chosen by ear (below).
    **DRUM 9-12 (0.4.0)**: a fifth bank, third on show, only for a sound whose model has those parameters (the FX
    family: `kit_wide`); an ordinary drum has four banks and four dots as before (no dead knobs), and a model with
    fewer than twelve leaves the last places blank. `nav_t.bank[PAGE_SOUND]` keeps 0..3 for the four every drum has
    and `NAV_KIT_WIDE` (4) for DRUM 9-12 wherever it is shown, so MIX stays MIX whichever drum is picked next and a
    sound without the bank shows DRUM 5-8 in its place; `nav_bank` is the place on show (the title's dot, SELECT's
    walk, the host's `pagebank`), `nav_page_sections(PAGE_SOUND, 2)` the sections with it (DRUM's three, MIX, KIT).
    Scenario `fx_roll`, unit `nav` (`test_nav_040`), golden `kit_drum912`.
  - **ENV** = FILTER, FILTER ENV, AMP ENV (6 banks), then PITCH ENV (0.3.13, `NAV_ENV_PITCH`: AMOUNT ATTACK DECAY
    CURVE, a seventh bank and a section of its own) on a melodic track that plays inside. A KIT has the six: the
    bank is not there (no dead knobs), and the bank on show steps back to AMP ENV's second when the track on show
    has none (`fit_sound`: ALGORITHM, an engine change, OUT, a load). A track out over MIDI (0.5.0, `nav.c`
    `env_midi`) has two: FILTER's first (CUTOFF RESO TYPE KEYTRK) and AMP ENV's first (ATK DEC SUS REL), the banks a
    lock of which sends a CC (CUTOFF 74, RESO 71, ATK 73, DEC 75, REL 72: `core.c` `dispatch`); nothing else on the
    page reaches the receiver, so FILTER's second, F ENV and AMP ENV's second are not there, and TYPE, KEYTRK and SUS
    are dimmed. The stored bank stays the real one (0 or 4: the screen's pictures and the knobs read it,
    `nav_env_bank`); `nav_bank` is its place among the two, and SELECT and ENV again walk the two. On a BASS, KEYS,
    PIANO, MALLETS or plucked STRINGS track AMP ENV's SUS is dimmed (§ Per-track voice chain). Its picture: the note's
    pitch a rule across the middle, the curve up or down from it by AMOUNT (the square root of its share of 48
    semitones: an octave is half the height, a semitone still shows), ATTACK and DECAY on a steady axis, the handles
    at the peak and the landing, OFF while AMOUNT is 0, and a glowing dot where the newest note's pitch is now
    (pushed alone: `grv_penv_dot`). **LFO** = LFO 1-3 (6).
  - **FX** = INSERT 1-2 (4: TYPE + 3 values, then 4, per slot), DELAY (2), REVERB (2): 8 banks. The track's sends
    into the two buses are the MIXER's rows (0.3.11: the SENDS bank went).
  - **GLO**, 19 banks in five sections (0.3.11; FEEL added after GROOVE in 0.5.3, COND after KEY+TIME in 0.5.5; `NAV_GLO_*`). No bank holds a dead knob: a value the settings beside
    it switch off is dimmed (CHAN and BEND RNG on a track that plays inside, OUT on the MIDI engine, RATE and GRIT on
    a MIDI track, the click's LEVEL with CLICK OFF, STRENGTH with QUANT OFF, ENTRY and PATTERN on an empty chain).
    - TRACK (the selected track's, with ALGORITHM): **TRACK** = LEN RESET SPEED SCOPE (each track's LEN as a bar on
      64 steps, its RESET a rule across it, its SPEED under it; SCOPE ALL lights every strip and the knobs say ALL
      LEN / ALL RST / ALL SPD; SPEED: 7 choices, a picklist); **ENGINE** = ENGINE (browse, then confirm) OUT CHAN
      BEND RNG (a MIDI track's channel and the MIDI tracks' bend range, 1-24 semitones); **LO-FI** = RATE GRIT (the
      track's, lockable) GLB RATE GLB GRIT (the project's; § Lo-fi rate).
    - SONG: **TEMPO** = BPM CLICK LEVEL COUNT-IN (LEVEL: the click's); **GROOVE** = SWING TRK SWING QUANT STRENGTH
      (the project's swing, the selected track's own (GLB: the project's), live record's grid: a picklist, and how
      far a note moves to it); **FEEL** (0.5.3) = TYPE TRK TYPE LOCK, a blank place (the project's SWING TYPE, the
      selected track's: GLB or its own, its LOCK: § Sequencer; its picture: 16 steps where the track's swing and type
      put them over their straight grid, the two types, each track's LOCK lamp); **KEY+TIME** = SCALE ROOT BEATS UNIT (the pattern's time signature: BEATS 1-16 over
      UNIT 4 8 16); **COND** (0.5.5) = CHORD ROOT TYPE LEN, the pattern's conductor (§ Chord follow and the conductor);
      **PERFORM** = MUTE AT (NOW NEXT BAR PATTERN) MUTES (PROJECT PATTERN, § Mutes) KEY VEL KEYS (PIANO
      SCALE, § Sequencer). KEY VEL is one knob (0.3.11): PLAYED, the keys' own touch, then 1-127: every key at that
      velocity (`project_perf_t.key_vel` and `key_lvl` under it, as stored before; PLAYED keeps the level it left);
      **MIDI** = CLOCK CLK OUT CLK OFS PRG CHG (the last two the device's, § Sequencer).
    - MASTER: **MASTER 1** (2 banks: the master's insert 1, TYPE + 7), **MASTER 2** (2), **EQ** (LOW MID MFREQ
      HIGH), **COMP** (THRESH RATIO ATTACK RELEASE), **COMP + LIMIT** (MAKEUP GLUE CEIL LIM REL).
    - **CHAIN** = CHAIN LENGTH ENTRY PATTERN (§ Sequencer; ENTRY was STEP until 0.3.11). Its view: CHAIN ON / OFF /
      PAUSED, what LENGTH would add (the pattern on PRESETS), the length of 16, and the 16 places in two rows of
      eight: an entry is its pattern's name in a box, the entry playing filled with glow, ENTRY's outlined in the
      page's colour, a free place a dash.
    - **DEVICE** = CPU MODE alone (the device's own, § Render); the other three places are blank, not knobs (CLK OFS
      and PRG CHG are the device's too and stay beside the clock, on MIDI: one knob a value).
    Until 0.3.11 GLO was 19 banks in the order they had been added (MIX TRACK TIME ENGINE LO-FI MIDI GLOBAL REC CLICK
    MUTE PERFORM, the master's 7, CHAIN), with free knobs given to whatever came next (PRG CHG on REC, BEND RNG and
    CPU MODE on CLICK).
  - **EDIT** = the step's options, the held steps', else the selected step's (the last one touched): NOTE VEL NOTE
    LEN MICRO, then PROB COND RATCH RAMP (0.3.11; before: VEL LEN MICRO PROB, COND RATCH RAMP ACCENT). On a KIT K1 is
    ACCENT (its sounds have no note); a melodic track's stored accents still play, without a knob. RAMP is dimmed and
    turns nothing while RATCH is x1. NOTE is the step's note as a NOTE lock (§ Sequencer; SEL's TUNE bank K3 until
    0.3.11): with steps held it locks their note, starting from each one's own lowest note, along the scale in in-key
    mode; with none held it locks the selected step's, makes no trig for it, and is the note the next tapped step
    gets; while stopped each new value is heard on the track at the step's velocity for `NAV_AUD_MS` (250 ms; the
    next value ends the last one first; silent while playing). EDIT's knobs never write at the playhead, REC lit or
    not. Then (0.5.6) **ACCENT+SLIDE** = ACCENT SLIDE and two blank places, a melodic or MIDI track's (skipped on a
    KIT: its ACCENT is the first bank's K1; § Sequencer, ACCENT and SLIDE). Then three GEN banks (§ Sequencer, GEN): **GEN 1 RHYTHM** TYPE (EUCLID / EVERY / RANDOM / MAP / BREAK), its
    knobs following it (its amount, its ROTATE, SEED; MAP: X Y DENSITY; BREAK: STYLE BUSY GHOST), **GEN 2 MOVE** SHIFT
    REVERSE INVERT MUTATE, **GEN 3 NOTES** TYPE (RANDOM / LOOP / LEARN) and its knobs (RANDOM RANGE ACCENT; LENGTH
    CHANGE SEED; SEED), or **GEN 3 HATS** on a KIT (STRONG SOFT GHOST ACCENT). Each knob acts on the selected lane (MAP and BREAK: the KIT's kick, snare and hat lanes), played at once as a preview that a tap of SAVE
    COMMITs and leaving takes back. Pressing EDIT walks the sections NOTE, PROB, ACCENT+SLIDE (melodic and MIDI
    only) and GEN. Through 0.5.0 each bank was its own section. On a KIT, MAP and BREAK show the current 16
    steps for kick, snare and hats together. Other GEN views show the whole lane with 16 steps per row.
    A trig is filled, an accent uses the text colour and a rest is outlined. On HATS, height shows velocity.
    The browser editor lists the first three banks (two on a KIT). GEN and its UNDO stay on the FM-1.
  - **ARP** (melodic and MIDI tracks; 0.4.2: four banks, 0.5.5 five, each its own section, the page's button walks them): **LIVE
  CHORD** (CHORD: a grouped picklist, the knob in the list's order: OFF; IN KEY TRIAD 7TH 9TH 11TH 13TH; TRIADS MAJ
  MIN SUS2 SUS4 POWER OCT; 6 + 7: 6 MIN6 MAJ7 MIN7 DOM7; 9THS ADD9 MIN ADD9 MAJ9 MIN9 DOM9; 11 + 13: DOM11 MIN11
  MAJ13 DOM13 MIN13. NOTES 1-6; VOICING CLOSE SPREAD DROP; INVERT -3..+3), **STRUM** (TIME 0-250 ms; MODE: a
  picklist UP DOWN ALT RANDOM; SHAPE -100..+100; HUMAN 0-100 %: the track's parameters, § Strum, so a held step
  locks that chord's and REC + a turn writes locks), **LIVE ARP** (ARP OFF ON LATCH; MODE: a picklist UP DOWN UPDN
  RAND ORDER, then (0.5.3) CONV DIVG PINKY THUMB WALK; RATE: a picklist 1/4 1/8 1/8T 1/16 1/16T 1/32; OCTAVES 1-4) and **GATE+TAPER** (the arp's GATE 5-100 %
  in 5s, the strum's TAPER -100..+100, two blank places) and (0.5.5) **FOLLOW** (FOLLOW: a picklist OFF T1 .. T12
  COND, the track itself and KIT tracks stepped over; FIT ROOT TONES, dimmed while FOLLOW is OFF; two blank places:
  § Chord follow and the conductor). LIVE is what the keys make (§ Live chords and arp); STRUM
  is the track's, step chords too. A knob the knobs beside it leave nothing to do is dimmed, never shown live:
  NOTES, VOICING and INVERT with CHORD OFF; MODE, RATE, OCTAVES and GATE with ARP OFF; STRUM's SHAPE with TIME 0,
  its MODE with TIME and TAPER 0. Until 0.4.1 the page was two banks (LIVE CHORD with ARP as its fourth knob, LIVE
  ARP with GATE). Decision (2026-11-30, r10): a step's own chord and arp (its notes, ARP RATE: what live record
  writes, a chord or a run faster than a step) are stored and played, not edited here (EDIT's NOTE lock moves a
  step's chord).
  A place with nothing on it is blank (0.3.11: "--" boxes until then), on every page.
- **The MIXER** (0.3.11): a tap of HOME (down and up within 350 ms, `NAV_HOME_TAP_MS`, with no key, knob or other
  button used, and not the press that closed the project list, the naming or a browse, nor with the punch-in layer
  open) opens it from anywhere; a second tap goes back to the page and bank it was opened from; a page's button
  leaves it like any page (HOME lit while it is on). It is the one place for a track's level, pan and sends: GLO's
  MIX bank and FX's SENDS bank went. All 12 tracks stand on it with their meters (§ UI). SELECT picks the row: LEVEL,
  PAN, DLY SEND, REV SEND (the names say where a send goes: SEND A and SEND B until 0.3.11, and the level was VOL;
  labels only, the ids are as stored); K1-K4 are that row's value of four tracks, the selected track's four (1-4,
  5-8, 9-12: ALGORITHM moves them), each knob named by its track ("5 BAS"). The row is kept between visits. Held
  steps + the selected track's knob = a p-lock as on any parameter page; the other three refuse while a step is held
  (LOCK / TRACK 5 ONLY: the steps on the keys are not theirs); SAVE held + that knob clears the lock. REC lit while
  playing, each knob writes on its own track. A track whose OUT is MIDI has no strip (its knob reads MIDI, dimmed; a
  turn says MIDI TRACK / LOCKS SEND CC: only a lock of it means something, the CC before the note).
- Hold a step (or several) + turn a knob on a parameter page = p-lock (the step gets a trig if it had none; the knob
  strip shows the lock in glow). Hold SAVE + turn = clear that lock (on the held steps; without a held step, on the
  whole lane); SAVE held for any turn, whatever it turned, saves nothing on its release (0.3.11: a step value, an ARP
  or GLO knob turned under SAVE was followed by a save).
- **REC lit while playing, a parameter's knob = motion recorded as locks** (0.3.11). A lock is read with its step's
  trig and no other way (`seq.c` `fire`: the mix's and the inserts' values too), so one on a step without a trig
  would never be heard: the turn writes on each step with a trig it passes and never makes a trig (the owner's
  report: until 0.3.11 a turned knob left notes behind). One turn (detents within 700 ms, `NAV_RECLOCK_MS`) is one
  sweep: it goes on from the value it has reached, not from each step's own; it says REC LOCK and the parameter's
  name once, and the strip shows its value in glow meanwhile. A lane with no trig at all: NO NOTES / NOTHING TO LOCK,
  nothing written.
- SAVE commits a pending GEN preview first. Otherwise a plain tap saves the project or, while playing,
  queues a save for the stop (SAVES AT STOP). A second tap with no preview cancels the queue.
  Before 0.3.11 the player had to stop first. Protected slots still require confirmation (§ Storage). HOME +
  SAVE the project picker, SEL + PRESETS browses kits and SEL + SAVE saves one on a KIT track (SEL + SAVE on other
  tracks: NO PRESETS, § Storage; neither leaves SEL's own bank step behind); on a melodic or MIDI track SEL + PRESETS
  is the ENGINE picker (below). **SEL + white 1-12** = that track, on its SOUND page (0.3.11: no trig, no note, the
  key's release nothing; it says TRACK 6 / STRINGS).
- Hold FX = punch-in FX on the keys (§ Punch-in and step FX); a tap (FX released with no key or turn) is the FX
  page, or its next section. In the layer, SEQ = the step-FX lane editor for the punch-in touched last (white keys its
  steps: tap on / off, hold + tap a span, hold + K1-K4 that entry's values; OCT- / OCT+ its pages; SEQ again: back).
- A list of more than 3 choices shows as a picklist in the main box. The small ones (QUANT, an LFO's DEST, CHORD,
  MODE, RATE, a punch-in's choices ...) stay live: each detent applies, and the list stays up
  1.5 s after the last one (`NAV_PICK_MS`, by the clock: 0.2.2 counted it in input polls, which run between frames
  too, and the list vanished in under 0.2 s).
- Browse, then confirm (2026-12-01, r10): the big changes, the track's ENGINE and an insert's TYPE (the track's on the
  FX page, the master's on GLO), use a grouped list. An insert can be heard while browsing. Confirm to change the project.
  Turning opens the list (cursor on the value in place, moved by the turn) and moves the cursor; the title row says
  SEL/KEY = OK, HEAR SEL=OK during insert audition, or CPU HIGH when the candidate exceeds the budget.
  Confirm with SEL, the current page's button (GLO, FX) or a white key (the press does only that: no bank
  step, no trig, no note); the list closes and a toast names the new engine or type. Cancel, nothing changed: a turn
  of another knob (which then does its own), any other button (which then does its own) or 8 s untouched
  (`NAV_BROWSE_MS`; 4 s until 0.3.11: too short to listen). The black keys still play meanwhile. A refused ENGINE (a
  third kit slot, § Kit track) says KIT SLOTS FULL on the confirm and changes nothing. A new type takes its own
  defaults (`project_set_insert`).
  - **A kit sound's MODEL is such a list too, chosen by ear** (0.3.11; until then each detent swapped the drum and
    reset its 8 knobs, with no way back): the model under the cursor is the one that plays, on the sound's key and in
    the pattern, with its own 8 values (the sound's mix kept); a confirm keeps it; a cancel, another sound's black key
    or the time-out put back the old model and its 8 values exactly as they were (`nav_t.br_keep`).
  - The TYPE list: NONE; DRIVE: SAT CLIP CRUSH FUZZ; DYNAMICS: COMP DUCK TRANSIENT; TONE: EQ3 DJ FILTER; MOTION:
    CHORUS PHASER GATE RING; LO-FI: TAPE VINYL SAMPLER CODEC (`nav.c` FX_ORDER). The ENGINE list: DRUMS: KIT; BASS: BASS SUB ACID (0.5.6); KEYS: PIANO KEYS ORGAN MALLETS;
    SYNTH: VA FM2 HORN (0.4.0; WAVETABLE between FM2 and HORN until 0.5.2); ORCH: STRINGS ENSEMBLE BRASS FLUTE CHOIR; OTHER: TEXTURE MIDI (`nav.c` ENG_ORDER, the
    UI's order only: the ids are stored).
  - The ENGINE picker has two doors: GLO's ENGINE bank, K1; and SEL + PRESETS on the track itself (a melodic or MIDI
    track: the list at once; a KIT track: the kits as before, and turning back past the first kit and EDITED reaches
    the top entry ENGINE..., which opens the list with its cursor on KIT, the kit on the track kept). Once open,
    PRESETS moves the cursor with or without SEL: letting SEL go does not cancel (the list waits for a confirm or a
    cancel), and SEL pressed again confirms.
  - **EDITED** (0.3.11): SEL + PRESETS puts each kit it turns to on the track. The kit as it stood when the browse
    began is kept for that browse as the list's entry before the first kit (unless it is a preset exactly as loaded):
    turning back to it puts it on the track again (KIT / EDITED). The browse begins on it, so the first click right
    is the first kit. One kit's worth, 360 B (`nav.c` `KIT_KEEP`). The keep is this SEL hold's, for this track and
    section (0.3.13): SEL's press and any change of track drop it, and the browse takes it whenever it holds none for
    the track and section on show. Until then only the hold's first use took it, so SEL + a white key, ALGORITHM or
    a SIZE 22 kit's other section first and an edited kit was overwritten with no EDITED entry, and a keep left by
    an earlier browse could come back as EDITED.
- **0.3.13's fixes and small things** (unit suite `nav` `test_nav_0313`, scenario `fixes_0313`):
  - *OUT under a note.* GLO's OUT goes through `core_set_route`: under the lock the track's voices are let go (their
    release), or the notes it has out over MIDI get their note-offs on the channel they went out on, then the byte
    changes. The render sends each event where the track plays at that moment, so a note sounding over the flip had
    its note-off sent to the other side and hung. (A KIT's drum notes over MIDI are not tracked: one-shots.)
  - *Steps and the layers.* A step let go while the punch-in layer is open is let go (it stayed held for good).
    Steps held when HOME goes down are the layer's targets: letting them go toggles nothing, COPY and PASTE too,
    whichever is let go first. `nav_frame` puts the step page back on the track's last page, nothing held, when the
    pattern or its length changed under a later page (a pick, UNDO, PASTE, a hand-over: the keys were dark and dead).
  - *Saving a kit while playing.* SAVE in the naming (SEL + SAVE) says STOP FIRST / TO SAVE and stays open with the
    name as typed (it closed first and the name was gone).
  - *PASTE with an empty clipboard* (NOTHING / TO PASTE) leaves UNDO's snapshot alone. *DOUBLE with SCOPE ALL* says
    what it did: DOUBLE / ALL, DOUBLE / 10 TRACKS (the ones of 32 steps or fewer), OVER 32 / ALL (none).
  - **A recorded take is one UNDO.** While REC is lit and the transport plays, the snapshot is taken once, before
    the take's first note or lock (`nav_t.take`, `mark`), and not again until REC goes off or the transport stops
    (`nav_frame`): played notes, the live arp's, MIDI in and REC's knob locks all belong to it. Until then every
    key re-armed UNDO and only the last note went. Outside a take UNDO is as before (the first edit after a press).
  - **An empty pattern says so.** A pick (PRESETS, HOME + white 13-16, a program change in) of a pattern that holds
    nothing reads PATTERN A2 / EMPTY (queued: NEXT A2 / EMPTY; `core_pattern_empty`: the bank's entry, the playing
    one as it is in RAM); a pattern with something in it PATTERN / A2 as before.
  - **Duplicate a pattern: HOME + black 3, twice.** The first press is COPY PATTERN as always (black 3 copies the
    pattern in every context; a step or the page is black 2). Pressed again with nothing touched between (any other
    key, knob or button but HOME ends it; `nav_t.dup_pat`), the copy goes into the next empty pattern after the one
    playing, wrapping over all 64 (`core_dup_pattern`), and that pattern is picked as PRESETS would: at once
    stopped, at the playing pattern's end while playing. It says A2 = COPY OF / A1. No empty pattern: NO EMPTY /
    PATTERN; no room in the bank: MEMORY FULL; nothing changed either way. A pattern change drops UNDO's snapshot
    (as every pick does), so the duplicate is not undone by UNDO: CLEAR PATTERN on it is the way back.
  - **ROLL (0.4.0): SEL + OCT+** on a KIT sound whose model is one of the FX family's rolls a new sound of that model
    (§ Kit track: `kit_roll`), says ROLL / LASER and, while stopped, plays it. The gesture was free: with SEL held
    OCT- / OCT+ did their plain work (a page of steps, the octave), and HOME's eleven black keys are all taken.
    **SEL + OCT-** puts back the values the roll replaced (ROLL BACK / LASER), and again brings the roll back: the two
    sets change places. There is no UNDO mark (UNDO is the pattern's; a kit sound's values never were in it): the
    values before the last roll are kept in the MODEL list's keep (`nav_t.br_keep`, `nav_t.roll` the sound), so a
    MODEL list opened since, or another sound rolled, drops them (NO ROLL / TO TAKE BACK). On any other sound the two
    buttons do what they did. SEL's bank step is undone as a browse does. The dice: the clock at the press, the
    project's seed and a count of rolls (no two alike on the device; a scripted run repeats). It is on SEL's hints
    (below) when it applies: OCT+ OCT- / ROLL / BACK.
  - **Hints while SEL or SAVE is held** (`nav_hint`, `NAV_HINT_MS` 500, `GRV_MK_HINT`): the button held alone, with
    nothing used since its press (a key or a knob starts the wait again; no other button, no list, no punch-in
    layer), puts a list in the main box of what the other controls do meanwhile, only what works on the track and
    page on show. SEL: PRESETS BROWSE KITS (a KIT) or PICK ENGINE (any other track), WHITE 1-12 GO TO TRACK, and on
    a KIT SAVE NAME + SAVE KIT. SAVE: K1-K4 CLEAR A LOCK (where a knob on show is a lockable value), and what
    letting go does, with COMMIT PREVIEW first, then CANCEL THE SAVE, SAVE AT STOP or SAVE PROJECT. The time is kept in
    `home_ms` (HOME's own only while HOME is down): no new state. Goldens `hint_sel` (0.4.0: on an FX sound, with
    ROLL's line), `hint_save`.
- Hold HOME = the shift layer (on the screen once it is used or held 200 ms, `NAV_HOME_SHOW_MS`, so a tap, the MIXER,
  does not flash it; the keys, the knobs and the lights are the layer's from the press): white 1-12 mute tracks 1-12,
  **white 13-16 the pattern's bank A B C D, its number kept (A5 -> C5), as a PRESETS turn: at once stopped, queued
  while playing** (0.3.11); HOME + OCT- the SOLO page (white
  1-12 solo them; OCT+ or HOME let go: back); black 1 TAP tempo (it says the tempo the taps made: TAP / 92), 2 COPY (a held
  step, else the page), 3 COPY PATTERN (again at once: DUPLICATE into the next empty pattern, 0.3.13, below), 4 PASTE (PASTE / STEP, PAGE or PATTERN: what went in), 5 UNDO, 6 DOUBLE, 7 CLEAR TRACK (CLEAR / TRACK 3), 8 FILL (latch), 9 CLEAR PATTERN
  (every lane's steps and p-locks, the kit's 11 lanes too, and the step-FX lane; the sounds, mixer, FX, the tracks'
  lengths and swings stay; UNDO brings it back), 10 QUANTIZE (the track's trigs, or the held steps, to the QUANT
  grid by STRENGTH: § Live record), **11 RESET ALL** (below); K1 BPM, K2 SWING, K3 LEN, K4 RESET (0.3.2: the selected track's, or every
  track's with SCOPE ALL, § Sequencer; PATTERN left HOME's K3 for it: PRESETS picks the pattern). DOUBLE doubles the
  selected track (SCOPE ALL: every track of 32 steps or fewer); OVER 32 when it cannot. HOME + OCT+ flips the layer
  to the SOUNDS page (the selected track's kit, else the first KIT track's; no KIT: it says NO KIT and the keys do
  nothing): black 1-11 mute the kit's sounds, white 1-11 solo them; on a SIZE 22 kit OCT+ again shows section B
  (sounds 12-22), OCT- back to A; OCT- on A or HOME let go goes back (the next HOME starts on the tracks). The pages
  in a row along OCT- / OCT+: SOLO < HOME > SOUNDS A > SOUNDS B; OCT- / OCT+ lit where there is one. HOME + SEQ + a mute or solo: the opposite MUTE AT for that tap (§ Mutes). HOME + OCT- / OCT+
  no longer page the steps.
  - **HOME's latch** (0.4.1, the owner's pick: "like the FX latch"; `nav_t.home_latched`). HOME held over 2 s
    (`NAV_LATCH_MS`, the punch-in latch's time; whatever keys and knobs were used meanwhile; said HOME / LATCHED as
    it passes, HOME still down) keeps the layer open with HOME up: a LATCHED badge at the end of the layer's title
    row (HOME, SOLO and SOUNDS alike; MUTE AT's text stands left of it, without its AT where the row is short) and
    HOME's LED at the middle level, as FX's. Latched is held in every way: K1-K4 BPM SWING LEN RESET, the keys'
    mutes, solos and functions, OCT- / OCT+ along SOLO < HOME > SOUNDS (the page kept), SEQ for the opposite MUTE AT,
    SAVE for the picker (`nav_home` is held or latched). It ends with a press of HOME under 2 s (HOME / CLOSED;
    that press opens no MIXER, the next tap does), with a page's button or FX, which then does its own (a page's
    button opens its page as it was left, with no step to the next section; FX is the FX page or the punch-in
    layer), with the picker opening and with a project loaded or begun (`nav_loaded`: RESET ALL too). The layer's
    page goes back to the tracks when the latch ends, as it did when HOME was let go. One layer at a time: HOME
    does not latch while the punch-in layer is open, and its press closes a latched punch-in layer. Host expect key
    `homelatched`; scenario `home_latch`, unit `test_nav_home_latch`; golden `home_latched`.
  - **RESET ALL** (HOME + black 11, 0.3.11, the owner's pick: "the pattern and every track's sound, mixer and FX back
    to default"; `core_reset_all`). The pattern on PRESETS becomes one never used (steps, locks, step FX, every
    track's LEN RESET SPEED and swing, 4/4, its own mutes), every mute and solo goes off, and every track's engine,
    sound, mixer strip, inserts and LFOs, the live chords and arps, both kits, the DELAY, the REVERB, the master
    chain, the punch-ins' values and target and the lo-fi rates are a new project's. Kept: the other patterns (their
    locks follow the engines and inserts through `core_set_engine` / `core_set_insert`, as with any change of
    those), the chain, the tempo, the scale and its root, the rest of what the project sets for playing and
    recording (swing, QUANT, the click, KEY VEL, the clock), and the device's settings. The sounds' part has no
    UNDO (the snapshot and the clipboard held the old engines' ids: both are emptied), so it asks once, in the
    picker's CLEAR's form: RESET ALL? / BLACK 11 = YES on the screen (black 11 and its name in glow) and to the
    reader; black 11 again does it (RESET ALL); any other key, knob or button, or HOME let go, takes the question
    back. Stopped only: while playing black 11 says STOP FIRST / TO RESET ALL and asks nothing (every engine and
    insert it changes walks the bank with the render held off). No room in the bank for another pattern's locks
    under the new ids: MEMORY FULL / RESET IN PART (the pattern emptied, the engines changed up to there). HOME +
    black 9 CLEAR PATTERN stays as it was.
- LEDs (three levels: bright, the middle one, dim): in step entry the playhead and held steps bright, the page's
  trigs at the middle level (with p-locks too, since 2026-11-30: the screen's step grid marks the locks), steps past
  the length dark; the selected kit sound bright and the sounds with trigs on the page dim; the page's button (the
  MIXER: HOME);
  OCT- / OCT+ when there is a page or an octave that way;
  PLAY green while playing, red while playing with REC armed; REC, SEQ, HOME while held, SAVE while the project has
  unsaved changes (blinking while a save waits for the stop). In the HOME layer: unmuted tracks bright, muted dim (the SOLO page: solos bright), white 13-16
  the pattern's bank (the one in use bright, the others dim), the function keys black 1-11 dim, FILL bright when on, black 11 blinking while RESET ALL? stands, OCT- / OCT+ lit toward the SOLO and SOUNDS pages; on the SOUNDS page the playing sounds' black keys bright, muted dim,
  solos' white keys bright, OCT- lit; a mute or solo waiting for its boundary blinks. While anything is soloed
  (a track; on the SOUNDS page a sound of that kit) the mute keys show what is heard: only the soloed ones bright
  (a soloed one muted dim), every other one dark, muted or not (2026-11-30). While FX is held: the
  punch-ins sounding bright, the others dim. The dim layer's pulse is the app's (`APP_DIM_LEVELS`, `plat_dim_ns(1600)`
  in `app_ui_init`: glow 1's width), so the middle level stays at fm1-base's 1 frame in 8: with glow 1 it was 1 in
  12, a multiple of the key probe's 3-frame cycle, and on about one boot in 3 it locked onto the probe frame and the
  top row (key ids 34..40: white keys 13-16, the top C#, D#, F#) never showed it (0.1.7; § Upstream notes).
- PLAY starts and stops (EXT clock: the clock does). REC arms live record; PLAY from stopped with REC armed counts
  in first (§ Live record); REC while playing punches in at once. **Arming REC turns the keys into play keys**
  (0.3.11: REC ON / PLAY KEYS, SEQ's light out, what the keys sound ended as SEQ's press ends it): what REC records
  is what the hands play. REC off puts back the mode it took them from (REC OFF / STEP ENTRY), unless SEQ was pressed
  while it was armed: that is the player's own choice and stays.
- Under the project list and the naming the keys do nothing (0.3.11: they still set steps and played); a key still
  takes a question back.

## UI

- CANDY-32 pixel look, the r10makesbeats brand (Wavecraftr `docs/BRAND.md`), scaled to 240 x 240, in the SMOKE
  shell (the house shell for products that are not one FX family). Tokens: `app/src/ui/theme.h`, the one source.
  - The shell body as 12 hard colour bands, never a gradient; menu boxes and the header / footer strips in the menu
    colour (4 bands, top band + 4 % white); the 2 x 2 checker dither (black at 0.09) over the body and every box.
  - Bevels, not shadows: 2 px light top-left, dark bottom-right, a 1 px black edge, a 4 px hard drop at 35 %.
  - Pixel type: fm1-base's Terminus bitmap set (`X0X_FONTSET=terminus`, set by `build.sh`), never the antialiased
    set. Every coordinate on the 2 px grid.
  - Text sits on menu boxes and the dark strips only, never on the raw body bands.
  - Status lamps switch colour, never opacity: lit #FF5070, off #9A9A9A, on black.
  - Data marks that tell sounds apart (tracks, kit sounds) use the shell's four voice colours in order.
  - The colour system (0.2.16, the owner's mockups in `docs/mockups/screens/`). Each page has a colour: it is the
    rule under the header, the chip behind the page's name (black text), the dot of the bank on the knobs, the lit
    blocks of the knobs' LED bars, and on the page itself whatever the knobs are on (a selected pad, the edited
    curve, the lit node, the chosen cell).

    | Page | Colour | Token |
    |---|---|---|
    | SOUND, KIT | glow | `TH_GLOW` |
    | ENV | sky blue | `TH_VOICE2` |
    | LFO | violet | `TH_VOICE3` |
    | FX, the punch-ins and their lane editor | teal | `TH_VOICE4` |
    | GLO (every bank), the MIXER | lemon | `TH_LEMON` |
    | EDIT | tan | `TH_TAN` |
    | ARP | slate blue | `TH_SKY` |
    | HOME, SOUNDS, the project picker, the name editor | text white | `TH_TEXT` |
    | the count-in | the record lamp's red | `TH_LAMP_ON` |

    A picklist keeps the colour of the page it opened on. A track has a colour too, the four voice colours in turn
    (tracks 1, 5, 9 glow; 2, 6, 10 voice 2; 3, 7, 11 voice 3; 4, 8, 12 voice 4): its chip in the header, its chip and
    its fader on the mixer. Glow keeps one more meaning on every page: what moves with the sound (the playhead, the
    envelopes' stage dots, the LFO's dot, a meter's bar, the arp's note sounding). White is the thing happening this
    instant (the step firing, a pad sounding) or held under a finger. Hot stays for warnings and limits only.
  - The brand's faint scanlines are left out on the device: the panel is small and they would cost text contrast.
- WCAG AA: 4.5:1 for text, 3:1 for large text, outlines and dimmed text, measured on the RGB565 colours against the
  lightest background band (`tests/unit/test_theme.c` holds every pair; a new pair on screen adds a line there).
- More than 3 choices: a grouped picklist. Numbers: turn to change.
- One control per parameter (the knob strip), plus at most one display handle on the page for the key ones. Displays
  show live values (what is heard, not a canned pattern). Graph axes stay steady: no auto-zoom, no rescale while a
  knob turns. No decoration: no clock, no level meters on the FX pages.
- The regions (`app/src/ui/screen.c`), each pushed only when what it shows changed (a byte compare of its part of
  `screen_view_t`, filled by `view()` in app.c); a full-screen push is about 77 ms over SPI, a 48-row strip ~15 ms
  (1.34 us a pixel):
  - HEAD (rows 0-23): the track number on its track colour (1-12: the chip widens for two digits), the engine (a lowered track: its short name and a 22K / 11K tag in
    glow), a KIT track's last kit preset; the pattern as A1 .. D16 (> the
    queued one in glow); the tempo; a black lamp chip (play triangle glow / grey, rec dot red / grey); **CPU** and
    the measured % of the busier core, in the label colour at rest (warning colour after an underrun, flashing when
    the governor has nothing left, and for a quarter second after it stole voices or muted: 0.2.13); a thin rule;
    the battery (0.3.8, § The battery below); the rule under the strip in the page's colour.
    - The columns (0.3.8, `screen.c` `GRV_HX_*`), fixed, each as wide as its fullest, so nothing moves when a
      figure gains a digit: the track's chip at 4 (16 px; 22 for 10-12, 26 before), the engine 4 px after it; the
      pattern **ends** at 94 (the queued one takes that place and the playing one moves left of it: `D15>D16`
      begins at 52); the tempo at 98 (three digits); the lamps' chip at 118 (22 px, 26 before: its pads 2 px);
      `CPU` at 146 and its % at 166 (to 190 at 100%); a rule at 192 (2 px, the outline colour); the plug mark at
      196 (6 px), the cell at 204 (8 px), its % at 214 (to 238 at 100%).
    - Why the label and the rule (the owner's first look at 0.3.8, the cable in): the header read `8% [cell] USB`,
      and the `8%` was taken for the battery's charge. A figure without a name beside a battery is the battery's.
      So the CPU figure carries its name, the battery's number carries its own % and stands right of its cell,
      and a rule stands between the two groups (at the fullest, `CPU 100%`, the rule and the plug mark stand 2 px
      apart; at rest the CPU's figure is shorter and the plug's place empty, so each group has air).
    - What is never cut: the tempo, the pattern (the queued one too), `CPU` and its %, the battery. What gives
      way, in this order, is what stands between the track's chip and the pattern: the KIT's preset (the letters
      that fit, 4 px short of the pattern; fewer than three of a longer name: none), then the 22K / 11K tag (2 px
      short), then the engine's long name for its three-letter one (which always fits: track 12 with `D15>D16`
      queued leaves it 4 px). At rest: the tag always; a preset's first 5 letters on tracks 1-9 (4 beside a
      pattern A10 .. D16; 4 and 3 on tracks 10-12), and none beside a tag. While a pattern is queued, until the
      hand-over: no tag and no preset, and an engine's name of 7 letters by its three. The preset's whole name is
      on the KIT's page. The fullest header is the goldens' `head_full.png` and `head_full_usb.png`.
  - MAIN (24-143): a menu box with the page's name on its chip, its bank's name and a dot per bank, and the page's visual
    editor or an overlay. The dots stand in the page's sections (0.3.11, `nav_page_sections`: 2 px more between two
    sections; the bank on the knobs in the page's colour, the rest of its section lighter than the other sections'),
    so the eye sees where the page's button will jump. A KIT's bank is also named beside its dots (DRUM 1-4, DRUM
    5-8, MIX, KIT), right of the sound's name. LIVE: what of it moves with the sound, pushed alone at most every 40 ms (§ Motion below:
    the pixels that changed, not a rectangle of the page, since 0.2.16).
    TOAST: a message for 1.3 s over the box's top (warnings such as STOP FIRST, SAFE START, MEMORY FULL or a
    FAILED in the warning colour with a hot outline).
  - STEPS (144-191): the 16 steps of the lane on the keys, 14 px apart, each a black well 12 x 18 px (0.2.16). A trig
    is a bar in voice 2 standing on the well's floor, its height the step's velocity (4 px at 1, 18 px at 127, in
    2 px); the bar of the step sounding is white. An accent splits the bar's top 2 px off (a white cap over a black
    line). A 2 x 2 checker: it plays only sometimes (probability or condition). Ratchets: black lines cut the bar
    into that many parts (as many as 2 px parts fit: 4 at the default velocity; the count is EDIT's RATCH). An empty
    step is its floor line: brighter on a beat and twice as tall (4 px) where a bar starts, by the pattern's
    signature and the track's SPEED (0.3.8; 4/4 at 1x: beats on steps 1, 5, 9, 13 and a bar on 1 of every page;
    7/8: beats every 2 steps, a bar every 14; a 2x track in 4/4: beats every 8 steps), and it is outlined in glow
    while the playhead is on it. A held step is framed in white. P-locks: a violet dot under the step. The selected step (EDIT, ARP): a
    white bar under it, around the dot. The playhead is the step itself (the white bar, the glow outline): 0.2.24
    dropped its gliding lane above the steps (rows 158-161 are plain background now), which read off the beat
    (render-ahead latency and the screen's pace). Steps past the track's length are left out. The title
    row: STEP nn, a SIZE 22 kit's section, a kit sound's name, the page's boxes.
  - KNOBS (192-239): K1-K4 left to right, label and value (a lock in glow, and the value REC is writing as locks
    while its turn lasts), a 12-block LED bar for numbers, lit in
    the page's colour; the strip's rule in it too. A place with nothing on it is blank (0.3.11; "--" until then); a
    value the settings beside it switch off is dimmed. A name of 9 letters (TRK SWING) is drawn 2 px further left,
    clear of the next cell's rule. A number with a unit ("235ms", "45%", "18.0k"): the number in
    the big font, the unit small beside it in the label colour.
- The battery (0.3.8; `core/batt.c`, `app.c` `grv_batt_read`, `screen.c` `grv_batt`). At the header's right end on
  every page: a cell standing up (8 x 16 px on the 2 px grid: a cap, a 2 px wall, five blocks lit from the bottom)
  and its charge right of it as a number with its own % sign, 0% .. 100% in steps of 5, both in the label colour
  like the CPU's; a 2 px rule stands between the CPU's group and the battery's.
  - **Always a number** (the owner's decision after the first look: a cell with `USB` beside it and no number sent
    the eye to the CPU's figure). Once the converter has answered, the number is there, on the cell and on USB
    power alike.
  - **Plugged into a computer:** a small plug mark left of the cell (6 x 12 px: two prongs, a body, a cord), and
    the number is the % of the reading with USB power in. That reading is the cell on its charger: 100% on a full
    cell, and **it reads high while the cell charges** (the charger lifts the cell's voltage). The screen does not
    say so (and never says charging: whether the chip's charger runs has not been proven on an FM-1); the guide
    and FIRST-PLAY do. On USB power the number follows the reading up and down, no latch (it moves a step once
    the reading is half a point past the step's edge, so it does not flicker on one), and nothing warns: no
    warning colour, no LOW BATTERY.
  - **Unplugged: the cell's own number at once.** When USB power comes or goes the average starts over and the
    number is back after the first 2 s of readings, as at a start (the cell hollow and no number for those 2 s:
    never a number from the other supply). There is no minute's wait (0.3.8's first build had one, with no number
    in it). The latch then starts from that first value: a cell just off its charger reads a little high and
    settles down over the next minutes, which the latch allows.
  - **The mark's one sign is the port** (`plat_battery() == 4`: a USB host has configured it and it is not
    suspended). The chip's own "5 V on the supply pin" (`plat_battery_charging() > 0`, the chip maker's kit's
    registers) is **not a usable sign on an FM-1**: measured on 2026-12-03, it reads 0, no 5 V, with the cable in,
    the port configured and the FM-1 running from it (the log: `usb 1 supply 0`). The code still ORs it in: it is
    0 there and changes nothing, and a board where it did answer would gain by it. So **a wall charger or a power
    bank is not seen** (nor a computer asleep with its port suspended): no plug mark, and the number is treated as
    the cell's. Plugged in while the FM-1 runs, the number stays where it was while the cell charges (it only
    falls); started on the charger, the first number is a cell being charged and reads high, and falls to the
    truth once the plug is pulled. Neither is the charge: the guide says so, and tells the player to unplug and
    switch off and on for a fresh number.
  - **Not read yet** (the first 2 s after a start or a change of supply; a converter that never answers; the
    browser's emulator, which has no battery): the cell hollow and nothing beside it (the plug mark still shows
    when the port says so). Never a number that was not measured.
  - **Low, on the cell only:** at 15% and under the cell and the number are in the warning colour; when the number
    first reaches 10% the message LOW BATTERY appears once (with the number; to a screen reader too, whose summary
    has BATTERY N, and BATTERY N USB POWER on the cable). It is a message like the others: nothing stops, nothing
    asks for a key. It can come again only after a new start or after USB power was in.
  - **The reading.** The battery's divider on the converter's channel 3, 10 bits. On the FM-1 the reading is the
    key scan's own (`fm1_an.batt`, felucca-bsp: one conversion about every 0.2 s while the keys' readings own the
    converter), not `plat_battery_raw`: fm1-base's average of it moves whole counts by a sixteenth of the
    difference and so stops within 15 counts (0.1 V, 10 to 20 points of %) of the truth. app.c reads it in the main
    loop four times a second, on the CPU readout's quarter second (never in the render: nothing was added to the
    audio path), and a compile-time check stops the build if a fm1-base bump renames or retypes it.
    `APP_BATTERY_RAW` (app.h) builds `plat_battery_raw` (the fallback while the keys' readings are off) and
    `plat_battery_charging`: fm1-base then reads three of the chip's power registers twice a second.
    **Nothing writes a charger or power register**, here or in fm1-base's part: there is no charge limit and no
    charger control (the idea was cancelled).
  - **The maths** (`core/batt.c`, pure, integer; unit suite `batt`, scenario `tests/host/battery.txt`): the
    reading -> an average of it x 256 (the mean of what came so far, then a time constant of 16 s; no % before 8
    readings) -> mV = counts x 4180 / `BATT_RAW_FULL` -> % by one Li-ion cell's curve under a light load, linear
    between 4.10 V 100, 4.00 V 85, 3.90 V 70, 3.80 V 50, 3.72 V 30, 3.65 V 15, 3.55 V 5 and 3.40 V 0 (under about
    3.3 V the converter's reference sags with the cell and the reading stops falling) -> the nearest 5 -> shown.
    **On the cell the number only falls**: a loud speaker sags the cell by tens of mV, and the number must not
    come back up when it stops. The latch starts over at a start and when USB power goes. So after a long loud
    passage the number may read 5 or 10 low until then: steady and a little early was chosen over a number that
    bounces.
  - **The scale is one constant, measured on one unit.** `BATT_RAW_FULL` (`core/batt.h`) is 630: the counts of a
    full cell, taken as 4.18 V (6.6 mV a count). Counts to volts is not documented (a 3.2 V reference and a
    divider of about 1/2 had suggested 640 .. 670, and 0.3.8 was first built with 655), so it was measured: one
    FM-1, 2026-12-03, a cell its owner had charged full, the cable in for minutes, the log's `groove batt raw 629
    avg10 6295` (docs/REMOTE.md § The battery's reading). The log is read over USB, so the measure is of the cell
    on its charger with the charger done, not of a cell at rest off the cable, and the 4.18 V is what such a cell
    is taken to stand at, not a meter's reading. Unit spread is a few % (the converter's reference, the divider's
    resistors): 10 counts are 66 mV, about 10 points of % between 3.9 and 4.1 V and 16 where the curve is
    steepest, so another FM-1 may read that far off until its own count is put in. The curve itself is a generic
    cell's, not this one's measured discharge.
  - The header is pushed only when what it shows changes (its strip whole, 240 x 24: a byte compare like every
    region): the number moves at most 20 times in a discharge. The simulator's cell is full (100% in the goldens,
    the widest number); a scenario sets it with `battery MV` and `supply 0|1` and reads `batt` (the number, -1
    none) and `batt_usb` (the plug mark).
- Motion (0.2.16; `screen.c` `screen_draw`, `app.c` `grv_motion`). What moves by itself is pushed as the few pixels
  that changed, never as its strip, at a pace of its own; a push that is not due is dropped, not queued (the next
  one draws the newest view).
  - The playhead: a step change pushes the two steps it left and reached (2 x 12 x 18 px), not the strip, never
    paced. At 120 bpm that is ~3,500 pixels a second (5 ms of SPI) where the whole strip a step cost 92,000 (123 ms)
    until 0.2.15 (0.2.16-0.2.23 also pushed a gliding block's lane, ~1,500 more: dropped in 0.2.24).
  - The MIXER's meters (0.3.11: its 12 strips; GLO's 8-strip mixer picture and its meters went with the MIX bank):
    beside each well a 4 x 44 px column (6 px until 0.3.11), -48 .. 0 dB, the level now as a glow bar (up at once, down 20 dB a second: the render keeps
    it, `mix_t.trk_lvl`, a block's peak after the fader, so no peak is lost between two frames) and a peak tick that
    holds 0.6 s, then falls about twice as fast (white; hot above -1.5 dB). A MIDI track has none. 30 pushes a
    second, each column only the rows its bar's end or its tick crossed: under 1,000 pixels a second for a beat on
    three tracks (~1 ms), ~10,000 (13 ms) if all twelve moved every frame.
  - The live parts of a page (25 pushes a second at most): the keys whose sounding turned (ARP, and SOUND for an
    engine without a picture: 10 px wide each; a picture, the KIT's with its pads too, is pushed by its tiles: §
    The sound pictures), an envelope's stage dot and the LFO's dot (the
    6 x 6 px it left and took), a random LFO's columns as they are written (4 x 70 px), LATCH's lamp, the arp's cycle
    when it moves on. Until 0.2.15 each page pushed its whole live rectangle every time: 374,000 pixels a second on
    the envelopes with a bass line playing (half a second of SPI a second), 348,000 on the LFO, 67,000 on the KIT;
    0.2.16: 2,500, 1,500 and 5,000. HOME's and SOUNDS' 4-row strip and the punch-ins' keys are still their rectangle.
    `tests/host/ui_motion.txt` proves the partial pushes: 110 shots while playing (0.2.17: every picture with keys
    down and let go), each against a whole redraw at the same instant (`redraw`), pixel for pixel
    (`tools/golden.py`).
  - Whole screens, playing the starter beat at 120 bpm (host, pixels a second; x 1.34 us = SPI): the envelopes 7,500
    (10 ms), LFO 6,500 (9 ms), the mixer 5,800 (8 ms); with their pictures (0.2.17) KIT 34,000 (46 ms; 10,000 in
    0.2.16) and a BASS's SOUND page 32,000 (43 ms; 5,700). Each push also
    redraws its page clipped to the region (CPU, not measured on the device: some 70 pushes a second).
  - A page change (another page, an overlay opened or closed): the main box as three strips of 40 rows top to
    bottom, 40 ms apart (26 ms of SPI each instead of one 77 ms push: the keys and knobs are read in between); the
    header and the knob cells change at once. A bank change or a value is one push as before. What changes during a
    wipe waits for its end (80 ms at most); another page change starts it over.
  - The level (`grv_motion`): 0 while the first core's measured audio load is under 80 % and frames come on time;
    1 (every pace halved: the meters 15 a second, the live parts 12) from 80 % or frames 24 ms
    apart; 2 (none: the meters 7 and the live parts 6 a second, a page change is one
    push) from 92 % or 48 ms. A song that leaves the main loop 15 % of a core (the everyday LOFI) runs at level 1:
    on the mixer 5,200 pixels a second, 7 ms of SPI in the 150 ms a second it has.
  - The host's `shot` is of a settled screen (app.c `app_host_cmd`: a wipe's strips all pushed, what moves drawn
    where it is now), so shots never catch half a page; `motion N` pretends a load, `expect px_*` counts the pixels
    pushed by kind (`tests/host/ui_motion.txt`).
- The sound pictures (0.2.17; `app/src/ui/pics.c`, the mockups' `lcd-sounds.js`): the SOUND page of an engine that
  has one shows the instrument in the main box's rows 44-129 (224 x 86 px) in place of the banks' map and the
  keyboard; the title row keeps SOUND, the engine's name and the bank dots. Rectangles, 2 px rows of ellipses and
  convex polygons, small const shape lists: no bitmaps.
  - What a picture is drawn from, and nothing else. (1) The knobs' values: the engine's 16 parameters as the knob
    strip has them (`scr_main_t.u.snd.x.p`: the base, or a held step's lock). (2) The sound: the track's six newest
    voices, each with its note, whether its key is down and its level now, 0-15 over 36 dB (`scr_pic_t`, filled by
    app.c `grv_view_pic`). The level is read off the voice's own output, the last sample it put out
    (`vc_voice_t.ol` / `orr`, the render's, read as they are once a frame), held up at once and let fall 60 dB a
    second: a few frames' samples give the envelope whatever the engine's own decay does, at no cost to the
    render. A new voice (its age stamp) starts a hit's clock, turns fingers over and turns the bow; a level that
    rises 3 dB in a frame says which string was just plucked. Never a canned loop: a silent track's picture is still.
  - BASS: the instrument from the front, four strings in fourths, the low one on top. The newest note's string is
    silent behind the finger that stops it and a blur in front of it as wide as its level, shaped by PLUCK; PLUCK
    and PICKUP have handles over the strings, MUTE is the palm's edge at the bridge, STYLE the hand (two fingers
    taking turns, a pick, the thumb). STRINGS: BOWED and PIZZ the instrument itself, SIZE its size and its open
    strings (violin, viola, cello, double bass), every sounding note its string, its finger and its blur; the bow
    crosses at POS, as wide as BRIGHT presses it, travels while the newest note is held (faster the louder) and
    turns on every new note; PIZZ has the plucking hand instead. NYLON and STEEL (six strings over a sound hole),
    ELECTRIC (a solid body, two pickups), HARP (14 strings, C red and F blue as on the instrument), KOTO (13, each
    over its bridge): a sounding note's string by its pitch, the hand on the string that began to sound last, so
    a STRUM is seen crossing. CHOIR: SIZE singers, GENDER how many are women, VOWEL the mouths' shape, as open as
    the level sounding (every singer's eyes on one row). ORGAN: the nine drawbars pulled as far as their values
    with their footages (bright: the bank on the knobs), and the wave the registration makes, as tall as the
    level. (WAVETABLE's, its table's frames on a stack, went with the engine in 0.5.2.) KIT: the kit as one row of pads (the one on the knobs in the
    page's colour, white while it sounds, outlined in voice 2 with trigs on the page), the selected sound's name in
    the title, and its picture: its instrument (below), whose size is TUNE and whose struck part lights with each
    hit as far as the level left, beside the curves its knobs make on a steady 1.5 s axis: the level (DECAY as a
    T60) and, for a model with a sweep (a TUNE in Hz with PITCH and PTIME: the kick's own formula), the pitch; the
    hit sounding is a dot on each, always on its line (`pic_kit_dot`): the pitch's at the hit's age, the level's where
    the curve has the hit's level now (an FX model's own envelope, `kit_fall`; a drum's by its own DECAY, a lock in). A model
    without those knob names has the instrument and the curves it has. PIANO (0.2.20): the upright from the
    player's side, 14 white keys in a window that follows the keys that are down (`pic_piano_win`, two keys a
    frame at most; app.c keeps it in the picture's own bytes), each key the string it sounds (OCT in). A key is
    bright up, half way while its note rings on, dark and lipless down, with the strike on it while it is new: as
    tall as the hit is loud, solid from bare hammers, striped and then dithered as FELT comes between. Above each
    key its string (a blur as wide as the note's level) and its damper: on the string at rest, lifted while the
    key is down, further the more PEDAL; above G6 there are none.
  - The KIT's instruments (0.2.19; `pic_drum`, `PIC_KIND`, `PIC_DRUM`): one picture a KIND of instrument, every
    model of the kind sharing it and showing its own curves, size and level. A kind is three small shape lists
    (`pic_dshapes`: 5 bytes a rectangle, an ellipse or a 2 px line, around the picture's middle, drawn at the
    sound's size): the instrument at rest; the part that is struck, drawn in white over it while the hit sounds,
    in four sizes by the level left; and the part that moves, by one of three rules: down on the instrument while
    the hit is new (0.1 s) and back after (a stick, a hand, a finger, the second clave, a beater), displaced as
    far as the level (the shaker's throw, the cabasa's turn, the guiro's scraper), or fixed (a hat's top cymbal:
    on the lower one closed, above it open; the light is on it). All from the hit's real age and level: a silent
    sound's picture is still. The 23 kinds (20 until 0.3.12) and the models that share them (the kind by what the model is: its
    General MIDI note says the same, but for SNAP, which has none):

    | Kind | Picture | Models |
    |---|---|---|
    | kick | the bass drum front on, on its legs: hoop, head, eight lugs | KICK, THUMP, BOOM, KNOCK (a size smaller), ZAP, SKIN, IMPACT |
    | snare | a shallow drum, its wires under it, a stick | SNARE, SMACK, SPARK, TAUT |
    | rim | the snare with a stick lying across its rim (the light at the rim) | RIM, TOCK, EDGE |
    | clap | two hands, the right one coming in, rays over them | CLAP, HANDS |
    | snap | a hand, its finger coming down on the palm, rays beside it | SNAP |
    | closed hat | two cymbals together on a stand | C HAT, TIGHT, CHIP |
    | open hat | the same stand, the top cymbal lifted | O HAT, LOOSE, GLASS |
    | cymbal | one larger cymbal on a stand, a stick | WASH, SHEEN, BRONZE |
    | tom | a deeper drum on legs, a stick, at three sizes | LO TOM, THUD, BEND (full); MD TOM, SHELL (a size smaller); HI TOM (two) |
    | timbale | two of the tom, the right one struck | TIMBAL |
    | conga | a tall wooden drum, a hand on its head | CONGA |
    | bongo | two small ones of the conga, the right one struck | BONGO |
    | cowbell | its body, the mouth's lip, the handle, a stick | COWBEL, CLANG |
    | clave | one stick lying, the other striking it | CLAVE, CLACK |
    | woodblock | a block of lighter wood with its slot, a stick | WOODBL |
    | tambourine | its frame, its head, four jingles in their slots | TAMB |
    | shaker | a maraca, thrown as far as its level | SHAKER, RATTLE, SEEDS |
    | cabasa | a cylinder of beads on a handle, turned as far as its level | CABASA |
    | guiro | a ridged gourd, the scraper along it as far as its level | GUIRO |
    | triangle | its three sides ringing white, a beater inside | TRIANG |
    | ray (0.3.12) | an emitter and its grip, the beam it throws lit by the level | LASER, RISER (a size smaller) |
    | horn (0.3.12) | a tube opening into a bell mouth, the mouth and the air before it lit | AIRHORN (HORN until 0.4.0), SIREN (a size smaller), ALARM (two); the HORN engine's picture draws the same shapes, one a reed (`pic_horn`: the note's in the middle, the second up and right, the third down and left, as far apart as SPREAD, the mouths lit by the level sounding; golden `pic_horn`) |
    | blip (0.3.12) | a small game screen with its pad and buttons, three blocks climbing on it lit | ARCADE |
  - Contrast: an instrument's body is a rim that reads on the box (wood, or voice 4 for the electric) around a
    darker face that its strings, hands and fittings read on; fingerboards are black with edge lines. The mockups'
    one-ink bodies, shade fingerboards and shade hair would not pass 3:1 (`test_theme.c`). The kit's: a drum is a
    hoop around its head, bronze a tan rim around a wood face, wood its rim around its dark face (the woodblock a
    light rim around wood, so its black slot reads); a hit's white reads on every face; a jingle is tan in a black
    slot. A stick is drawn under the white it makes (its tip ends in the light: never a pale tip on white); where
    it crosses a hoop's 2 px line is not a pair.
  - Pushing (`screen.c` `grv_pic_push`). A picture is a pure function of those two inputs, so it is redrawn only
    when one of them changed: at once for a knob, 12 times a second at most for the sound (6, then 3, by the
    motion's level). All of it goes into the canvas; its 72 tiles (28 x 10 px) are hashed, and only the tiles whose
    hash differs from the one last sent go to the panel, neighbours in a row as one transfer (more than 34: the
    whole picture). A page change's strips and the toast keep the hashes true (`grv_pic_tiles`). Not shown, a
    picture costs nothing. Measured on the host with the starter beat at 120 bpm: KIT 29,000 pixels a second
    (39 ms of SPI; with 0.2.19's instruments 27,000 with the kick on the knobs, 12,000 the snare, 17,000 the closed
    hat), BASS 27,000 (36 ms), 18,000 (24 ms) at motion level 1; each picture frame also redraws and hashes the
    19,264-pixel picture (CPU, not measured on the device).
  - A new engine's picture: a function in pics.c drawing from `u.snd.x.p` and `scr_pic_t` with the shared helpers
    (`pic_band` a string, `pic_ell`, `pic_poly`, `pic_shapes` / `pic_body`, `pic_fret`, `pic_board`, `pic_pluck`,
    `pic_singer`), its line in `PIC_FN`, a shot in `ui_pages.txt` and a pair in `ui_motion.txt`. A new drum model:
    its kind in `PIC_DRUM` (a new kind: its lists, its `PIC_KIND` line, a `pic_kit_*` shot).
- The pages: SOUND, for an engine without a picture yet: the engine's name, the 5 banks' map (the engine's 4, then
  TUNE; the one on the knobs bright) and a 3-octave keyboard lit by the track's notes sounding. ENV: the filter's response (20 Hz-18 kHz, -36..+24 dB) with the cutoff handle and FILTER ENV's reach, then
  the filter and amp envelopes on a steady axis (A, D, R 2-54 px by their raw values, S 28 px), the one on the knobs
  in the page's colour with its handles and a dark fill under it, a glow dot where the track's newest voice is in
  each. LFO: the destination's name,
  the shape at full depth (dimmed) and at DEPTH (the page's colour), the live glow dot at the LFO's real phase and output; S&H and
  SMOOTH draw the real output over the last cycle. FX: the track's chain (INSERT 1 > 2 > OUT; DELAY and REVERB,
  each bus's box showing the track's send into it), DELAY's taps on 2 bars (fading by FDBK, PING alternating), REVERB's pre-delay and tail.
  The MIXER (0.3.11): the 12 tracks, 18 px a strip: the track's number on a chip of its colour (red while soloed,
  hollow while muted or out by a solo); K1 .. K4 in the page's colour under the four on the knobs; the row's value
  as a bar in a black well (LEVEL in the track's colour; DLY SEND and REV SEND in voice 2 and voice 3; on the PAN row
  the level stays, dimmed, and the pan rails light), the selected track's well framed in white; its meter beside the
  well (§ Motion); PAN as a handle on a rail whose gap is the centre. A track out over MIDI has an empty well. (At
  18 px the engines' three letters do not fit: they are on the knob strip, "5 BAS".)
  GLO, a picture a bank (0.3.11): TRACK: eight of the tracks (1-8 while the selected track is one of them, else
  5-12; 28 px a strip), each one's LEN as a number and a bar on 64 steps, its RESET a rule across the bar and a number
  under it, its SPEED at the foot; ENGINE: each track's engine, INT or MIDI (in the page's colour) and a MIDI track's
  channel, the bend range under them; LO-FI: each track's rate as three cells (44 22 11, the one it plays filled:
  voice 2, the page's colour on the selected track, voice 3 for GRIT; a MIDI track dim) and CLN / GRT under; TEMPO:
  the bar's beats as the click plays them (the first taller and in the page's colour; outlined with CLICK OFF), the
  click's level as a bar, the tempo, the count-in; GROOVE: 16 steps as the selected track swings them (every other
  one late by its swing: 6 px at 75), the record grid's points filled, the grid, its strength as a bar, the two
  swings; KEY+TIME: the scale on an octave (root in the page's colour), the bar's beats, the signature and the bar in
  steps; PERFORM: MUTE AT as three cells and MUTES as two (the chosen one in the page's colour), KEY VEL and KEYS,
  and a key's touch -> the velocity played (the diagonal in voice 2 when PLAYED, a flat line in the page's colour at
  the level when fixed); MIDI: who leads the clock and whether it goes out as two nodes, CLK OFS as a mark on a rule
  of +-50 ms (a tick every 10), PRG CHG; the master chain with the EQ's
  curve and the COMP's transfer with the ceiling in hot; CHAIN (§ Controls); DEVICE: CPU MODE's two cells and what
  the chosen one means. EDIT: the step on a steady 48 px-a-step axis (micro
  offset, velocity, ratchet hits with the ramp, the note's length), a melodic step's note beside its number (0.3.11). ARP: the chord on the keyboard and the arp's
  order over one step; on the LIVE banks the live chord played last (or the arp's notes) on the keyboard with their
  names (the first in glow), LATCH's lamp (lit while it holds the arp with no key down), and the arp's cycle as it
  plays: a bar a note by pitch (26 px at most: under the names' row and LATCH's lamp), its width GATE's share, the one sounding in glow (16 of a longer cycle, around it;
  RANDOM: the list); ARP OFF dim when off. The keyboard, the names and the cycle are its live parts (rows 48-129,
  pushed whole only when the notes held change).
- The overlays: the picklist (a browse: SEL/KEY = OK in glow at the title row's right; CPU HIGH in the warning colour
  when the choice under the cursor would put a core's fixed cost over ~70 %: § CPU budget); HOME (0.3.11: every key of the layer is on it. The black keys 1-11 as boxes over the keys and by name under them: 1 TAP .. 10 QUANT, 11 RESET (RESET ALL: its box and name in glow and the title RESET ALL? BLK 11 = YES while its question stands); white 1-12 the mutes, or the solos on the SOLO page (title MUTE 1-12 /
  SOLO 1-12), 13-16 the pattern's bank A B C D (the one in use black on white), the tracks sounding under their keys; a hint row: OCT- SOLO, OCT+ SOUNDS, SAVE PROJECTS; a waiting mute outlined in glow, AT NEXT BAR / AT PATTERN at the title's right unless MUTE AT is NOW: `grv_when`; while MUTES is PATTERN the MUTE page's title names the playing pattern, A1 MUTE 1-12); SOUNDS
  (HOME + OCT+: the kit's 11 sounds as its black keys (a SIZE 22 kit: the section's, numbered 12-22 in B, TRACK n A / B
  in the title), filled voice 2 while playing, outlined voice 2 when out by a
  solo, dim when muted; white 1-11 the solos, filled in the lamp colour; a bar under a sound while it sounds; the 11
  names under them, dim when out, glow when soloed; while MUTES is PATTERN the playing pattern's name before TRACK n);
  punch-in while FX is held or latched (0.3.11: the target in large type, TARGET MASTER / TARGET TRACK 3, with
  ALGORITHM = TARGET beside it; the page's 16 punch-ins by key number and name in four columns, the ones sounding in
  glow, the one K1-K4 edit underlined; two hint rows: BLK 7 CLEAR STEP FX, SEQ STEPS, OCT+ PAGE 2, and FX CLOSE
  while latched; a REC lamp while writing. The row of 16 key boxes went for them); the project picker (4 slots, used
  / empty, NOW; a question in the title, CLEAR 03? SAVE = YES or LOAD 02? SAVE = YES, the latter over UNSAVED
  CHANGES WILL BE LOST in the warning colour); the name editor (8 letters,
  the cursor, the user slots).
- Tests: `tests/host/ui_pages.txt` shoots every page and overlay; `tools/golden.py` compares them with
  `tests/golden/` (a pixel differs past 24 a channel, a shot fails past 0.3 %); `--bless` after a look.
- The screen reader (fm1-reader): every message goes through `app_say`; the words file is `app/words.tsv`.

## Storage

**1.0 projects.** Version 25 inserts an eight-byte name (space, A-Z, 0-9, hyphen, zero padded) at byte
3,996 before the bank. The head is 4,004 bytes and a full project is 44,004 bytes. Version 2–24 projects
load unnamed. The pattern bank, slot addresses, previous sound sets and stable parameter IDs stay intact.
In HOME + SAVE, choose SAVE, set the name with K3 (position) and K4 (letter), then SAVE. Leaving cancels
the proposed name. Show the selected saved slot's tempo, stored pattern count and free bank bytes.
Replacing another occupied slot or a saved slot that failed to load needs explicit confirmation.
The same protection follows NEW or a remote RESTORE to the current slot until a successful save or load.
The picker keeps the draft in the existing preset-name scratch buffer. On a failed write the old name
stays in RAM. DUMP CURRENT refuses a pending GEN preview or a temporary kit MODEL. A queued save
cancels either preview before writing and checks the sound set generation before reverting a model.
Validate restored project headers with the same migration and range checks as LOAD before committing the
journal entry. Use only the first extent for the header and check the CRC over both extents.
Treat a pending PLAY as running for flash operations. Abandon an unfinished restore when its USB
session changes or 30 seconds pass between pieces. A new client can then back up the original slot.
DUMP must distinguish an empty slot from an occupied slot whose contents fail to read or verify.
A read failure stops the browser's restore before it can offer to write into the slot.

Slice 6A: projects, sound presets per engine, kit presets, and factory sounds and kits (`app/src/store/`). The sound
presets (factory and user) went on 2026-12-01 (r10's call): projects and kits stay.

- Save only while stopped: a flash erase silences the audio for 8-17 ms. LOAD, NEW, CLEAR, the picker's SAVE and a
  preset save while playing say STOP FIRST; a plain tap of SAVE while playing waits for the stop (0.3.11: SAVES AT
  STOP, § The gestures). Never write flash below 0x4000; keep the update entry and safe mode intact.
- Saving is explicit: SAVE writes the project, nothing saves on its own (no autosave on stop: a stop would then cost
  up to ~0.2 s of flash work and silence, and a quick idea would overwrite the saved project). SAVE is lit while
  the project has unsaved changes (`nav.dirty`: set by any edit, a knob turn, a step, a record, a preset, a mute;
  cleared by a save or a load).
- Records follow the settings pattern: a magic + version, a validate step that rejects anything out of range,
  defaults (or an empty project) when it fails. The reader migrates supported older versions and refuses newer ones.

### The slot store (journaled)

`store/jstore.c`: N slots in N + 1 flash regions of whole sectors, on `plat_data` / `plat_data_erase` /
`plat_data_write`. A region holds a 32-byte head (magic, slot, sequence number, length, the data's CRC-32, the tail's
length and CRC-32, the head's CRC-32) and the data. A save goes to a free region (round robin: the wear spreads),
erases only the sectors its data needs (skipping erased ones), writes the data, reads it back against its CRC, and
writes the head last; a power cut anywhere leaves the slot's previous copy current. The boot scans every head and
checks the CRCs; a slot's current copy is its valid region with the highest sequence number. CLEAR erases every copy
of a slot, the oldest first (0.2.14: and on the slot in use the working project becomes empty, § Controls).

### The two extents (0.3.5: a project region and its tail)

A project region is 7 sectors: the head and 28,640 B of data. That held every project up to 0.3.4 (28,572 B). The
40,000-byte bank makes a project up to 43,996 B, and the room for the rest is each region's own **tail**: 4 sectors
in the part of the flash that was free (`FMAP_TAIL_BASE` 0xE5000; region k's tail at 0xE5000 + k x 0x4000, five
tails, 0xF9000 left free). `jstore_tail` tells the store; a store without tails (the kit store) works as before.

- **Addressing.** A record's bytes are numbered from 0. Bytes 0..28,639 lie in the region after its head, as
  always. Byte 28,640 on lies in the tail, 4,016 bytes a sector: a tail sector's bytes 0xF00..0xF4F are never
  written (below), so its data sits at 0..0xEFF and 0xF50..0xFFF. The store's `run_at` maps a byte number to its
  place and to how many bytes follow it in one piece; the CRC, a write and a read all walk those pieces. A region's
  room is 28,640 + 4 x 4,016 = 44,704 B.
- **Reading.** `jstore_data` still gives a pointer into the flash, good for the first extent (all of a record up to
  28,640 B). `jstore_copy(slot, off, dst, n)` reads any part of a record from both extents. A load checks the
  project in place (`projfile_check` reads only the 3,996 bytes before the bank); a record past the first extent is
  then copied into the working project and read there. A dump of a slot reads it 196 bytes at a time
  (`xf_dump_slot`).
- **The head.** Its length and CRC-32 stay the first extent's, where they always were; the tail's length and its
  own CRC-32 take the 8 bytes that were spare and written 0. So a record that fits the first extent is, to the
  byte, the record 0.3.4 wrote, and one from 0.3.4 is a valid record here (tail length 0). A tail counts only after
  a full first extent.
- **A power cut.** A save takes the one free region (never the copy it replaces: that region's tail is not
  touched either, each region has its own). It erases the region's first sector first, which removes whatever head
  was there; then the other sectors it needs and the tail sectors it needs; writes the first extent, then the
  tail; reads both back against the CRC; writes the head last. Cut anywhere before the head is whole, the region
  has no valid head and the slot's old copy is current: there is never a mix of two saves. A tail byte gone bad
  later fails the tail's CRC and the copy is dropped like any other. The tails rotate with their regions: nothing
  to keep in step. Unit `store` cuts the power at every erase and every 256-byte page of a save, in one call and
  in a restore's pieces, and saves 200 times round the five regions.
- **Only what is needed.** A record that fits the first extent erases and writes no tail sector; a longer one only
  the tail sectors it reaches. A tail that still holds an older save's bytes, or 0.2.2's presets, is erased when a
  save needs it. `jstore_wipe` (a new layout's first start) leaves the tails alone: without a head they are nothing.
- **Why 80 bytes a sector stay erased.** The tails are in fm1-base's PLAT_XDATA1, which has a rule (its `plat.h`
  and `bsp/docs/FLASH.md`; the loader's code is `bsp/loader/ldr_core.c`): at the end of an install the update loader
  reads the 80 bytes at 0xF00 of every sector there; if bytes 0xF06..0xF07 are "AT" and the CRC-16 at 0xF00 holds
  over the 78 bytes after it, it takes them for an update record and clears them in place. The rule asks an app to
  keep bytes 0xF00..0xF07 erased. The tails keep all 80 erased, 72 bytes a sector more than the rule: then the
  bytes a loader, or the chip's own boot code that looks for the same record, reads at that place are those of an
  unused sector, whatever check it applies (an erased record's CRC-16 does not hold: 0xB613 against 0xFFFF). The
  head extents are in the data area, where the loader does not look. The price is 288 B of a region's room (700 B
  spare instead of 988).
- **The old kit bank.** 0.2.2 kept its presets where the tails are. A start still reads that store once for the
  KIT's bank when the kit store is empty (`preset_migrate`, in `app_init`), which is before anything can save, so
  the read comes before the first erase there. A tail's bytes are not taken for such a bank by chance: that needs
  the old magic and two CRC-32s.
- **Going back to 0.3.4** (read from its code, not tried on a device): it reads a slot saved by 0.3.5 as a valid
  record (of the first extent's bytes when the save is longer) of a project version it does not know. LOAD says OLD
  PROJECT / NOT LOADED, a start on that slot says OLD PROJECT / STARTED EMPTY, the slot shows as used, and the save
  stays as it is: 0.3.4 never writes the tails and never takes a region that holds a slot's current copy. It goes only
  when the player saves or clears that slot there. A backup of such a slot taken with 0.3.4 is cut at 28,640 B and
  does not restore: take backups with 0.3.5. Firmware before 0.3.4 refuses the project the same way (a version it does
  not know); 0.2.2 and older also write their presets over the tails: a long save then fails its CRC and the slot
  reads empty. The site's rollback warning says so before the install (it reads PROJECT_VERSION).
- **Going back from 0.3.6** (read from 0.3.5's code, not tried on a device): 0.3.5 reads a slot saved by 0.3.6 as a
  valid record, both extents, of a project version it does not know (15): OLD PROJECT, as above, and the save stays
  as it is. A backup of such a slot taken with 0.3.5 is whole (a slot's dump copies the record's bytes, whatever
  they are) and restores on 0.3.6; a backup made by 0.3.6 restored onto 0.3.5 is answered `restore: other version`
  and the slot keeps what it had. A project 0.3.6 has loaded but not saved is still 0.3.5's in its slot.
- **Save time.** § RAM and flash, 0.3.5.

### Flash budget (`store/flash_map.h`; app.c checks it against `plat.h` at compile time)

| Range | Size | What |
| --- | --- | --- |
| 0x4000..0xB8FFF | 737,212 B app slot | fm1.toml `app_end = 0xB9000` (0.1.6; was 0x93000, 581,564 B); the image: 547,368 B (0.1.6) |
| 0xB9000..0xDBFFF | 5 x 28 KB | projects: 5 regions of 7 sectors = **4 project slots** + 1 spare (PLAT_DATA_LO = app_end); each region's head and first 28,640 B |
| 0xDC000..0xDFFFF | 16 KB | store objects OBJ_PANEL, OBJ_BLE (A/B pairs) |
| 0xE0000..0xE4FFF | 20 KB | the update's staging (fm1-base; its crash history at 0xE2000): untouched |
| 0xE5000..0xF8FFF | 5 x 16 KB | 0.3.5: the project regions' tails (PLAT_XDATA1), 4 sectors each, 4,016 B of data a sector (§ The two extents). Before: 0.2.2's preset banks in the first 16 sectors, read once for the KIT's bank (`preset_migrate`), and free |
| 0xF9000..0xF9FFF | 4 KB | PLAT_XDATA1: free |
| 0xFA000..0xFBFFF | 2 x 4 KB | the kit store (PLAT_XDATA1, 2026-12-01): the KIT's user bank + 1 spare region |
| 0xFC000..0xFDFFF | 8 KB | OBJ_SETTINGS (A/B) |

- Why 4 projects (0.1.6, r10's call): the app slot was full (544 KB of 581 with about 90 KB of features queued), and
  the only room to grow it was the project area. A region must hold the biggest project (`project_t` 27,364 B + the
  head: 7 sectors, 1,276 B to grow) and a slot store needs one spare region: 5 regions are 35 sectors, from the store
  objects (0xDC000) down to 0xB9000, which takes the 24 KB that were free at 0xD6000..0xDBFFF too; the app slot ends
  there. 8 slots would cost 9 regions, 252 KB. Projects beyond 4 live on a computer now (§ Export: BACKUP, RESTORE).
- The move: an install of 0.1.6 writes code over 0x93000..0xB8FFF (fm1-base: a bigger slot loses what was kept below
  its end) and leaves 0.1.5's regions 5..8 and junk at 0xB9000..0xDBFFF. Nothing old can load as a project: the
  project heads carry a new magic ("GRP4"), and no old head lies at a new region's start. The first start of the new
  layout (`settings_t.layout` != `FMAP_LAYOUT` 2, `store/settings.c settings_layout`) erases every sector of the area
  that is not erased, in `app_init`, stopped, before the audio (35 sectors at most, under a second), when the store
  holds no copy of the new layout; then the settings are saved with the marker. A settings record lost later never
  costs a project (a store with a copy is never erased); a blank area needs no write (the marker goes in with the next
  settings save; until then each start reads the 140 KB again). The settings (OBJ_SETTINGS) and the presets
  (XDATA1) did not move and survive; a 0.1.5 settings record naming slot 5..8 comes back to slot 1. `fm1.toml` has no
  `app_clear_end`: the app's own start does the erase on every install path (m-bootloader's MIDI mode too).
- Free flash from 2026-12-01 (the sound presets went) to 0.3.4: XDATA1's 0xE5000..0xF9FFF, 21 sectors (84 KB) in
  one run, once a start of this firmware moved the kit bank out. 0.3.5 took 20 of them for the project regions'
  tails (§ The two extents); 0xF9000 is what is left (`FMAP_FREE_LO` .. `FMAP_FREE_HI`). The kit store took the
  top two sectors (0xFA000, 0xFB000), never used before, so the move writes nothing over what it reads: a start finds
  no kit bank in the kit store, scans 0.2.2's preset store (its geometry: `FMAP_PRE_*`), copies the KIT's bank (slot
  0, its newest copy, wherever the round robin left it) and saves it there; a power cut leaves the old one to move
  next time; a kit store with its copy is never touched by it again. Whatever uses the free run first must keep that
  one read ahead of its own first erase (a 0.2.2 unit's kits are still there until a start of this firmware).
  - The plan as it stood before 0.3.5 (done since, as the tails; kept for the reasoning): a project region could live there only with its data split around each
    sector's 0xF00..0xFFF (the loader's record bytes), 3,840 B of room a sector: 80,640 B in the 21 sectors. A slot
    store there needs whole regions plus a spare, so with `project_t` at 27,364 B (7 sectors of 3,840 = 26,880 B is
    already too small: 8 sectors) it is 2 regions (16 sectors) = **1 more project slot**, 5 sectors left, or, better,
    a store of its own for what a bigger pattern bank outgrows: the bank (24 KB in `project_t`, the last field) could
    grow into a second bank region kept beside the project (a project's patterns beyond the first bank's room packed
    there: 5 regions of 4 sectors, 15,360 B each, = 4 slots + a spare in 20 sectors, one per project slot). Either
    needs `jstore` to read and write around the 0xF00 hole (a region's data mapped into the sector's first 3,840
    bytes, today's `room` only stops at it) and a PROJECT_VERSION bump; not done here.
- The kit store is in XDATA1, where the update loader reads bytes 0xF00..0xF07 of a sector as its record, so a
  bank sector keeps 0xF00..0xFFF erased (a bank's room is 0xF00 - 32). Before 2026-12-01: the preset store grew in place on 2026-11-29
  from 8 regions (7 banks) to 16 (15: `JSTORE_MAXREG`), the same base, magic and head: the scan finds the old regions'
  copies where they are (test_store.c saves with the old geometry and reads with the new). Engines 0..6 keep banks
  0..6, engines 8..15 take 7..14 (MIDI had none). The 28 KB then free in XDATA1 could hold a
  project region only with the data split around each sector's 0xF00 bytes; not worth it before 1.0.
- The app slot cannot grow again without moving the projects (the compile-time check fails first).
- A save erases and writes only what the project uses: the struct up to the bank's used bytes (typically 4-10 KB, 1-3
  sectors; at most 7 up to 0.3.4, 11 with a full 40,000-byte bank: 7 and the tail's 4). A restore from the computer (§
  Export) is the same save in pieces (`jstore_begin / put /
  commit`): the head is written last, after the whole region reads back against the CRC and checks as a project of
  this firmware, so a restore cut off anywhere leaves the slot's old copy current.

### The pattern's sounds (0.4.0: `seq/sset.c`, `core/core.c`; PATTERN_VERSION 11)

Every pattern carries its own complete sound set, and a pattern never touched starts from the defaults (the owner's
call, 2026-12-06: "each pattern should by default be empty and have synth engines and whatnot set to the defaults.
Even the global params shouldn't carry over"). Until 0.4.0 the project had one set and only the steps were a
pattern's.

| A pattern's own (its sound set) | The project's | The device's |
| --- | --- | --- |
| Each track's engine, kit slot and SIZE, values 0..111 (engine, filter, envelopes, PITCH ENV, LFOs, inserts, LEVEL PAN and the sends); both kits' sounds; DELAY, REVERB, the master chain and its two inserts; the punch-ins' values and target; the lo-fi globals; the live chords and arps; tempo, swing, scale and root. And as before: steps, locks, LEN RESET SPEED, the time signature, the step-FX lane, its own mutes | Each track's OUT and MIDI channel, the note a new step gets, BEND RANGE, clock and clock out, quantise, count-in and click, MUTE AT, KEY VEL, KEYS, MUTES, the solos, SCOPE, the chain, the seed | `settings_t`, unchanged |

- **The working copy.** `project_t` keeps its layout and size (PROJECT_VERSION 18, 43,996 B). Its sound fields are
  the playing pattern's set: the render reads them as it always did (`seq_value`, `mix.c`), so the audio path did
  not change. `sset_is` names the bytes (3,773 of the 3,848 before `bank_len`: a "head"). `core.c` holds two heads
  in RAM (7,696 B): the default set (`core_t.defs`, `project_set_defaults`: what NEW and RESET ALL give) and the
  stage (`core_t.stage`: the queued pattern's set).
- **OUT is the project's, with one exception**: when a pattern's set makes a track a MIDI engine, or stops it being
  one, OUT follows as it does for a change of engine by hand (`set_after`), and the notes sounding on the side the
  track left end there. Without it a pattern with an instrument on a track that is MIDI elsewhere would be silent.
- **Packed** (`sset_pack`): what differs from the default set: a byte `SSET_BASE` (1), then runs: a skip from the
  end of the run before (one byte below 128, else two), a count 1-255, the bytes; positions are offsets in
  `project_t`, a run lies wholly in the set, and a run goes on over up to two unchanged bytes (a value's high byte).
  The default set packs to nothing; one knob is 5 B; the largest possible is 3,860 B. The reader (`sset_unpack`)
  refuses anything that does not parse or leaves the set's bytes, and, for bytes from a file, checks the ranges
  (`project_set_valid`) and clamps every value (`project_clamp`): refused, the pattern has the default set. The
  default set's bytes are therefore part of the format: `SSET_DEFAULT_CHECK` pins them in the unit suite, and a
  firmware that changes a default takes the next `SSET_BASE` and reads base 1 against the old bytes.
- **In the bank** an entry is the pattern's pack (PATTERN_VERSION 11: 10's bytes but for the number; none when the
  pattern has no steps) and then its sounds, read from the entry's end: a last byte 0..63 names the pattern that
  holds the very same set written out (1 B; never a chain: the named one always holds it); 0x40 is the default set;
  0x80 has the set's length before it (16 bits) and the set's bytes before that. No bytes at all: an empty pattern
  with the default set. `commit_from` picks the form: nothing for the default set, a name when another pattern holds
  the same bytes (the packer is exact: same set, same bytes), else written out. Copy-on-write follows: two patterns
  share a set until one is edited, and then that one is written out.
- **A set others name** is handed on before it changes or goes (`set_hand_on`): its bytes are moved inside the bank
  to the first pattern that named it (three reversals: no room needed, not a byte more), and the others name that
  one. So clearing, pasting over or editing a pattern never changes another pattern's sounds.
- **When the working set goes to the bank**: when the pattern is left (a pick while stopped; the pick or the
  chain's next while playing, before it is queued; again at the hand-over, with the edits made since), at SAVE and
  at a dump (`core_commit`). Never on a knob turn. No room: the same refusals as for steps (§ The bank at its end):
  the pick, the chain's next, SAVE and DUPLICATE say MEMORY FULL and nothing changes; a set that outgrew the bank
  between the pick and the hand-over waits in the stage with its pattern in the spare slot (`CORE_MEM_OWED`).
- **The hand-over while playing.** `queue_pattern` unpacks the queued pattern's set into the stage
  (`core_t.stage_on`). The sequencer takes the pattern over half a 16th before its first step (`process_step`);
  the sounds follow on the block that holds that step (`sets_take`, in `core_render` right after the sequencer
  and before the split and the second core's job: nothing renders while the set changes): the two heads change
  places (`sset_swap`, 943 words), OUT follows the MIDI engines, the transport takes the pattern's tempo
  (`transport_set_bpm`: the step in progress keeps its phase). The stage then holds the set of the pattern left,
  which `core_poll` commits with it once `stage_on` is 0 (so `pat_cur` now changes with the first step, not half a
  step before it). Voices are not cut: a voice of an engine its track has left rings out (`split_units` already
  handled that for a change of engine by hand), inserts whose type changed reset as for a change by hand. Cost: the
  exchange is 0.16 us on the host; on the device about 10,000 cycles, 28 us, 0.5 % of a block (an estimate: not
  timed on a device yet). A main-loop call that treats the pattern and its sounds as one (a pick, a copy, a paste,
  an engine change) in the half step between the two lands the sounds first (`sets_sync`).
- **Copy, paste, duplicate, CLEAR, RESET ALL, UNDO.** The clipboard holds the pattern's pack and its set written
  out; PASTE replaces both (the render held off) and DUPLICATE writes both into the next empty pattern (named, when
  another pattern holds the same set). CLEAR PATTERN empties the steps and keeps the sounds. RESET ALL (stopped
  only, asked once) makes the pattern one never used: steps, sounds, tempo, swing and key; left, it is 0 bytes.
  UNDO stays the steps'; the UNDO of a pattern's paste also brings back the sounds it replaced (kept behind the
  snapshot: `core_t.undo_set`). An engine or insert change moves only the playing pattern's locks: no other
  pattern is touched, and it can no longer say MEMORY FULL.
- **Projects from before** (versions 2 to 17, and an 18 of 0.4.0's first slice) have patterns with no sounds
  behind them (version byte up to 10: `SSK_NONE`). `core_reload` gives each the project's one set
  (`sets_migrate`): the first holds it written out, the others name it (1 B each), so every old song plays as it
  did (unit `sset`: 0.3.13's own file, every pattern's events) and each pattern's sounds are its own from then on.
  An empty pattern is a pattern never used: the defaults. The repack of older pattern versions now writes version
  10 (`project_bank_repack`), which the migration then makes 11. All or none: a bank with no room for the set (an
  older firmware's, filled to its end) keeps its patterns as they are (`core_t.legacy`): they play with the sounds
  at hand as they always did and are written as that firmware's; picking an empty pattern, PASTE of a pattern and
  DUPLICATE say MEMORY FULL until there is room, and then every pattern gets the set.
- **Measured** (host): the sound set of 0.3.13's fixture project 299 B, SOUL as 0.3.5 saved it 728 B; the load-test
  songs' one set: 64 PATTERNS 48 B, SEQ TORTURE 320, DENSE BEAT 589, TRAP 676, SOUL 689, LOFI 705, CPU MAX 1,368
  (two inserts on every track, a SIZE 22 kit); tempo + swing + key 8 B; eleven tracks' engines changed 216 B; a
  kit of eleven FX sounds on top 447 B. So a song of patterns that share sounds costs its set once and a byte a
  pattern; with a different 700-byte set and 500 B of steps in every pattern the 40,000-byte bank holds about 33
  patterns, and all 64 when the sets are near the defaults.
- The export renders a pattern a folder and picks each pattern first, so each plays with its own sounds and tempo
  (`tools/render.c on_pattern`); `r10.groove_mkload --check` prints each pattern's sound bytes and plays each
  picked. The `.r10g` file is the project's bytes as before.

### The pattern pack (`seq/pattern.c`, PATTERN_VERSION 13, 0.5.5: the conductor; 12, 0.4.2: a step's six notes; 11, 0.4.0: 10's bytes, § The pattern's sounds; 10 since 0.3.9, 9 since 0.3.8, 8 since 0.3.6, 7 since 0.3.2, 6 since 0.3.1)

A pattern in the bank, the undo and the clipboard is only what differs from an empty pattern, each part as small as
its common case allows (0.3.1, r10's scope: far more patterns a project). `pattern_pack` / `pattern_packed_size`
write version 12; `pattern_unpack` reads 2 to 12, and 6 to 12 with one reader: a 6 or a 7 is an 8 that uses none of
8's parts, an 8 is a 9 without the time part, a 9 is a 10 without the mutes, an 11 is a 10 with its sounds behind
it in the bank, and a 12 is an 11 whose steps may hold a fifth and a sixth note.

- **Version 13's conductor (0.5.5: § Chord follow and the conductor)**, only when a pattern has one: in the part
  behind the zero track word, under `x`'s bit 4, `XT_CND`, after the mutes and before the track word: a byte of
  chords (1..16), then two bytes each (`root | (len / 4 - 1) << 4`, the type; a root over 11 or the type OFF or past
  the list refused). A pattern with no conductor packs to version 12's very bytes but for the number (unit `pack`:
  the frozen packers' comparisons with the number moved to 13; unit `follow`: a conductor's 1 + 2n bytes, a 12 with
  the bit refused); 0.5.4 and older refuse a 13.

- **Version 12's six notes (0.4.2: § Live chords and arp)**. `pattern_t.note` is 12 x 64 x 6 bytes (4 before: +1,536
  B a pattern in RAM). In the pack a list runs to six notes (bit 7 still ends it), and the raw form has a second
  shape for a step with a gap and a note in its fifth or sixth place: a byte of 0x80 | a bit per place that holds a
  note (never a raw note's byte, which is 0..127 or 0xFF), then those notes. A gap in places 1-4 with nothing after
  them is the 4 raw bytes it always was. So **every byte of an 11 means what it did**: an older pattern unpacks into
  the six places with the last two empty, the bank's version 11 entries become 12 by their number alone
  (`project_bank_repack`: no byte moves, the sounds behind them untouched), and a pattern with no fifth or sixth
  note packs to version 11's very bytes but for the number (unit `pack`: 1,500 random and 600 played patterns
  against `tests/unit/pack_v11.c`, 0.4.1's packer; 600 more with up to six notes a step round trip). One way:
  0.4.1 and older refuse a 12 (and the project that holds it, PROJECT_VERSION 19) rather than drop notes.

- **Version 10's mutes (0.3.9, MUTES PATTERN: § Mutes)**, only when a pattern has any: a pattern with nothing
  muted packs to version 9's very bytes but for the version byte (unit `pack`: 600 played and 1,500 random
  patterns, with and without speeds and signatures, against the frozen packer of 0.3.8,
  `tests/unit/pack_v9.c`). They sit in the part behind the zero track word, under `x`'s bit 3, `XT_MUT`, after
  the signature and the speeds and before the track word: a 16-bit word, bits 0-11 the tracks muted, bit 12
  "kit slot 1's word follows", bit 13 "kit slot 2's follows" (never 0, the top two bits refused), then each of
  those words (bits 0-10 the sounds muted; never 0, the top five refused). Only the words that are not zero cost
  bytes: track mutes alone 5 bytes (2 when the pattern already has a speed or a signature: the two zero bytes
  and `x` are there), each kit slot's 2 more, 9 at most. `x` keeps bits 4-7 for a later part. A version 9
  reader refuses `XT_MUT` (and PROJECT_VERSION 17 keeps 0.3.8 from loading the project at all). The mutes alone
  do not make a pattern written: one that is blank but for them is no bytes in the bank (`pattern_blank`), as
  one that holds only a signature.

- **Version 9's time part (0.3.8): the tracks' SPEEDs and the time signature**, only when a pattern has any: a
  pattern whose tracks are all 1x in 4/4 packs to version 8's very bytes but for the version byte (unit `pack`:
  600 played and 1,500 random patterns against the frozen packer of 0.3.6, `tests/unit/pack_v8.c`). The header
  byte had no bit left, so the part sits behind the marker version 8 kept free: `PH_TRK` set and a track word
  `tm` of zero. After those two zero bytes comes a byte `x` of what follows (never 0; its bits 3-7 refused): bit 1
  `XT_SIG` a byte, BEATS - 1 in bits 0-3 and UNIT (0: /4, 1: /8, 2: /16) in bits 4-5 (the top two refused); bit 2
  `XT_SPD` a 16-bit word, bits 0-11 the tracks whose speed is not 1x (never 0, the top four refused), then a byte
  each, the speed's id 1-6; bit 0 `XT_TRK` the real track word and its bytes as at version 8 (a zero word refused
  here too). 7/8 costs 4 bytes, one track at 2x 6, both 7; ALL SPD 2x 17. A version 8 or older reader refuses a
  zero `tm`, so older firmware never misreads a pattern with a speed as one without (and PROJECT_VERSION 16 keeps
  it from loading the project at all). Version 9 refused `x`'s bits 3-7; version 10 took bit 3 (the mutes, above).

- Header: `'G' 'P' 10` and a byte of the parts present (track settings, RESETs, melodic lanes, long maps, each kit
  slot, locks, step-FX); each part only when present. An empty pattern is those 4 bytes (42 at version 5; the bank
  keeps none for it). Track settings: a 16-bit word `tm`, bits 0-11 the tracks listed, then a byte each (length,
  bit 7: a swing byte follows); a track not listed is 16 long with the project's swing. RESETs (7, the header's
  last free bit, `PH_RST`): a 12-bit mask of the tracks whose RESET is on, a byte each (1-64): 3 bytes for the
  first, 1 for each more; nothing while every RESET is OFF.
- Step maps sized to the lane: a melodic lane's map is ceil(length / 8) bytes of its track's length (8 when a step at
  or past the length holds something: the long-maps mask); a kit slot's lanes share one map size, its highest step
  used (the pattern does not know which track plays the slot), in the slot's 16-bit word with its 11 lane bits.
- Field-sparse steps: a presence byte (the flags as 0 / TRIG / TRIG + ACCENT / a byte, then VEL, LEN, and a byte for
  MICRO PROB COND RAMP ARP when any of them differs), then only those fields. A melodic step's notes in the top two
  bits: the default (60 alone), a list of 1-6 notes (bit 7 on the last; 1-4 until version 12), the same as the lane's
  step before (a held chord, a repeated note), or raw (the 4 bytes; 12: or the mask and its notes, above). A plain trig is 1 byte, a single-note step 2, a repeated chord 1. A step
  whose fields would take more than 7 bytes takes the dense form (every field bit-packed in 7), so a step is never
  more than version 5's 8 (12 with four notes; 14 with six). SF_LOCKS is never stored: the locks set it.
- Version 8's five parts (0.3.6). A pattern played by hand has a velocity on every step and micro-timing on most:
  in the owner's busiest pattern 108 of version 7's 573 bytes said "velocity 127" and 107 more only announced a
  micro byte. The four of them that are the pattern's are flagged in `tm`'s free bits and follow it in this order,
  a byte each, before the listed tracks:
  1. bit 15, the tracks' base length: every track not listed is this long, not 16 (a pattern DOUBLE made 32 long:
     the word and 12 bytes at version 7, 3 bytes now).
  2. bit 14, a base velocity: a step without a velocity byte has it, not 100; VEL then means "another one".
  3. bit 13, a base length: a melodic step without a length byte has it, not 6 (a kit step's stays 6).
  4. bit 12, a common mask (the bits of the step's MICRO PROB COND RAMP ARP byte): every written step carries
     those fields, after its length, with no byte to announce them; that byte stays for a step's other fields and
     may not name one the mask already carries.
  5. A back-reference: the presence byte `0x20 | k` (k 1-31; the dense form's bit with a count where version 7
     wants zeros, which its reader refuses) is a step with the fields of the lane's k-th stored step before it.
     Its notes follow as for any step, "the same" meaning that step's. One byte for a step that comes again: a bar
     played twice, a doubled pattern.
  A step in full: presence byte, [flags], [velocity if not the base], [length if not the base], [the common
  fields], [the byte for the others and those], [notes]; the dense form holds every field as it is, whatever the
  bases.
- The packer uses each part only where the bytes get fewer (`pack8`), so a pattern is never bigger than its version
  7 bytes: the tracks' base length is the commonest length, taken when its byte costs less than the bytes it
  saves (exact); a back-reference is taken when one of the 31 steps before has the very fields and that is
  fewer bytes than writing the step out (exact, a step at a time; equal: written out); the base velocity, the base
  length and the common mask are picked from counts over the steps a back-reference does not already make one
  byte (the commonest velocity and length against the default's count, and for the mask every set of the fields
  any step uses, costed from a count of each combination), then the whole pattern is counted with them and they
  are kept only when that is fewer bytes than without. `pattern_packed_size` and `pattern_pack` end on the same
  choice. A pattern with nothing to gain packs to version 7's bytes but for the version (unit `pack` checks both,
  and that each part is used in over 400 of 600 played patterns).
- What the reader refuses, and what that keeps for later: any flag, bit or byte a version does not have refuses
  the whole pattern (it comes in empty, the bank's bytes stay): a header bit past the version's, a bit of a
  16-bit word past what it holds (the RESET and lane masks' top four, a kit word's top two), a base or a field out
  of range, a mask byte's top three bits, a back-reference past the lane's steps, 8's parts in a 6 or a 7. A
  later version adds a field the same way, under a bit one of those checks refuses today, with a new version
  number. One combination is kept free on purpose, at no cost in bytes: a track word of zero (`PH_TRK` set, `tm`
  0), which no packer writes and every reader refuses: "more follows", if a version ever needs a part the header
  byte has no bit for. Version 9 took it (the time part above); its `x` byte kept bits 3-7 for the same use,
  version 10 took bit 3 (the mutes) and keeps 4-7.
- Locks: sorted (lane, step, id) as in RAM; a tag byte each (where: the same step with the id's rise in its top
  nibble, the next steps (1-16 later), a step byte, or a new lane; the id implied on a new step when it is the step
  before's first, else a byte; the value 1 byte signed or 2). A knob locked down a lane costs 2 bytes a lock (4 at
  version 5). When the compact form would be bigger than 4 bytes a lock (wide values on lone locks), the pool goes
  raw, version 5's entries. GROOVE_LOCKS stays 384 (LOCKS FULL).
- Step-FX entries as version 5 (7 bytes: step, id, length, 4 values), after the locks.
- Never bigger than version 7's bytes for the same pattern, and so never than version 5's without RESET (each
  part of 6 is at most its version 5 size). `test_pack.c` fuzzes 1,500 random patterns (a quarter of their tracks
  with a RESET) and 600 played ones against the packers of 0.3.5 (`tests/unit/pack_v7.c`) and 0.3.0: exact round
  trips, version 7's and 6's bytes read back as the same pattern, the worst 100 % of version 7. So an older bank
  shrinks or stays when it is repacked, and cannot run out of room: `project_bank_repack` (core_reload, every
  LOAD) packs each older entry again in place, in order, each written at or below where it was; an empty pattern
  becomes no bytes whatever its version kept for it (4 B at 6 and 7, 42 at 5, 44 before), with no call of the
  packer (it writes a header or refuses: it is never asked for 0 bytes). After the load every entry is this
  version's or no bytes, with two exceptions that stay as they are and still read: one that does not unpack (an
  empty pattern to the player, as before), and the one kind that takes more bytes now (a version 2 pattern of 21
  or more step-FX entries, 5 bytes each then) in a bank with no room for the difference; with room it is packed
  again after the others, the entries behind it moved. `r10.groove_mkload --check` fails a file that leaves any
  other entry in an older version.
- Measured (host, `tests/unit/test_pack.c`): the busy pattern 2,098 B at version 5, 565 B at 7, 492 B now (483 ->
  420 B with single notes); 1,500 random patterns 3,195,479 -> 3,192,682 B (random steps share nothing); 600 played
  patterns 267,267 -> 186,382 B (70 %); a project 0.3.5 saved (`tests/unit/v14_project.h`, SOUL) 1,915 -> 1,555 B.
  The load-test projects' banks (version 5 -> 6 or 7 -> 8): CPU MAX 1,954 -> 663 -> 577 B, DENSE BEAT 11,688 ->
  5,510 -> 4,481, SEQ TORTURE 2,522 -> 1,797 -> 1,738, LOFI 2,572 -> 1,051 -> 867, TRAP 2,206 -> 935 -> 825, SOUL
  4,578 -> 1,915 -> 1,555 (64 PATTERNS fills its bank whatever the version). Each pattern, the time and the stack:
  § RAM and flash, 0.3.6.

### The bank at its end (0.3.6: MEMORY FULL loses nothing)

The patterns' bytes are counted when a pattern goes back to the bank (`commit_from`: its size, the bank's entries
after it moved, then the pack in place), never while it is edited: the playing pattern lives unpacked. So a bank
with no room shows when a pattern is left, and what says MEMORY FULL then keeps the pattern as it is:

- A pick while stopped (`core_pick_pattern`): refused, the pattern stays (as before).
- A pick while playing, and the chain's next (`queue_pattern`): the pattern playing goes to the bank first, and
  with no room the pick is refused the same way: nothing is queued, a pattern that was queued stays queued, the
  pattern plays on with its edits. The chain waits on its pattern (it plays again), says MEMORY FULL once and
  tries again once a pass (`CORE_MEM_HELD`). Until 0.3.6 the pattern left was packed only at the hand-over, by
  `core_poll`, with the result ignored: the render had taken the next pattern by then, and the edits were gone
  without a word.
- Edits made between a pick and the hand-over that outgrow the bank (the pick fitted; the hand-over's pack does
  not): the pattern left stays in the spare slot as it is and is queued again, so it comes back at the end of the
  pattern that took over, with every edit; MEMORY FULL is said once (`core_take_full`). While it waits there
  (`CORE_MEM_OWED`) the slot is its only copy, so nothing else may take it until the bank has room: another pick
  and a pick of the pattern playing are refused, `core_commit` fails (SAVE: MEMORY FULL / NOT SAVED; a dump the
  same), and stopped, picking the pattern that waits takes the slot's copy, not the bank's older one.
- An engine or an insert type change (§ Per-track voice chain): the remap of every other pattern's locks runs
  first with nothing written (`remap_bank`, dry: patterns that grow counted against the room, those that shrink
  not credited, so every commit of the real pass fits in any order), from the selectors the change will leave
  (`project_sel_engine`). No room: `core_set_engine` / `core_set_insert` return -2 and nothing changed. Until
  0.3.6 the comment said a remap never grows a pattern; with version 6's locks it can (MIDI's three knobs locked
  on 16 steps, the track made a BASS: 124 -> 141 B), and a pattern that then did not fit kept the old engine's lock
  ids under the new engine.
- A repack on load cannot fail for room (§ The pattern pack: never bigger).
- An empty pattern takes no bytes: `commit_from` and the repack store nothing for a pattern that packs to the bare
  header (4 bytes each before, for every empty pattern visited; 44 each in a project of 0.2.x). Every way a
  pattern reaches the bank is `commit_from` (a pick, the hand-over, a remap; CLEAR, a paste and DOUBLE edit the
  unpacked pattern) or the repack, and neither asks the packer for 0 bytes.

Unit suite `bankfull` (`tests/unit/test_bankfull.c`): each case with the bank filled to the byte.

### Projects (`store/projfile.c`)

- The format is `project_t`'s bytes as they are (magic "1GRP", `PROJECT_VERSION`, `size` = sizeof), up to the
  bank's used bytes; the bank is the last field. Everything is saved: the 64 patterns (the playing one packed back
  first, `core_commit`), each track's engine, output and all 112 base values (sound, chain, LFOs, inserts, mixer), the
  kit sounds, tempo, swing, scale and root, clock settings, live record's (quantise grid and strength, count-in,
  click), the pattern playing, the mutes and solos (the tracks' and the kit sounds'), MUTE AT, MUTES (0.3.9; each pattern's own mutes are in its pack), KEY VEL and LEVEL, KEYS, each track's live chord and arp.
- A load checks the magic, the version and the size against this build's and the bank's lengths against the length
  before it copies anything (a version this build does not read, a later one's: OLD PROJECT, nothing changes), then `project_valid` and
  `project_clamp` (every base value into its parameter's range). Anything corrupt boots or loads an empty project
  (`project_defaults`; "BAD PROJECT" / "STARTED EMPTY"), never a crash.
- PROJECT_VERSION 2 (slice 5B): `project_fx_t fx` (88 B) after the kit sounds: the DELAY's 8 and the REVERB's 7 raw
  values, the master's 12 (EQ, glue COMP, LIMITER) and its two slots (TYPE + 7 each), the punch-in target; the
  tracks' inserts and mixer were already their parameters (ids 64-87). The patterns' step-FX lane is in the bank.
- PROJECT_VERSION 21 (0.5.2): the same layout and size (43,996 B), the same PATTERN_VERSION 12; **a 14 to 20 loads
  as it is** and then has its tracks on the retired engine id 14 (WAVETABLE) moved to VA (§ Engines, WAVETABLE):
  `chain.mig` bit 2 (`PRJ_MIG_RETIRED`, with bit 1 `PRJ_MIG_REL` for a 19 or older) is the note for `core_reload`,
  whose `old_migrate` reads each pattern's set as stored, moves its tracks and their locks and writes it back (one
  pass with the releases' carry-over). `project_clamp` leaves a retired track's engine values for that move (its OCT
  carries). Older firmware refuses a 21 (OLD PROJECT) rather than play a track on a missing engine. Proven by
  `tests/unit/v20_project.h` (unit `wtmig`).
- PROJECT_VERSION 20 (0.5.0): the same layout and size (43,996 B), the same PATTERN_VERSION 12; **a 14 to 19 loads
  as it is** and then has its struck and plucked tracks' releases carried to the amp REL (§ Per-track voice chain,
  old projects keep their releases: `chain.mig`, the old `project_chain_t.rsv[0]`, is the note for `core_reload`).
  The engine ids 10 (BASS), 6 (KEYS), 3 (PIANO) and 4 (MALLETS) now hold BODY, RING, STRIKE and SPREAD; the stock
  sound set keeps its bytes (`SSET_BASE` 1, `SSET_DEFAULT_CHECK` unchanged): each new knob's registered default is
  the old knob's default byte (BASS 60, KEYS 61, MALLETS 90; PIANO is not in the stock set: 50), and that byte is
  the engine's sound as it was (BODY's range starts there, RING's and SPREAD's neutral sits there). Older firmware
  refuses a 20 (OLD PROJECT) rather than read BODY as RELEASE. Proven by `tests/unit/v19_project.h` (unit `relmig`).
- PROJECT_VERSION 19 (0.4.2): the same layout and size (43,996 B); **a 14 to 18 loads as it is**. What changed is
  inside: the bank's patterns are PATTERN_VERSION 12 (§ The pattern pack: an 11's bytes with a new number), NOTES is
  in the high bits of each track's `project_live_t.voicing` (0 in an 18: all six), STRUM in TRACK ids 97-101 (0 in an
  18: none), and STRINGS' ids 12 and 13 hold nothing (an 18's STRUM and DIR carry to the track's, § Strum; in each
  pattern's own sounds too, as they are read). The default sound set's bytes are the same (`SSET_BASE` 1,
  `SSET_DEFAULT_CHECK` unchanged: every new value's default is 0), so an older set unpacks against the same
  defaults. The stored CHORD ids keep their meaning (new chords appended after OCT). Proven by `tests/unit/
  v18_project.h`, a file 0.4.1's own code wrote: it loads with seven bytes changed (the version and the STRINGS
  track's carried strum), its bank byte for byte but the patterns' numbers, every step's four notes where they were,
  and plays the note events 0.4.1 played on every lane but STRINGS', whose strum is now in the events. One way:
  0.4.1 and older refuse a 19 (OLD PROJECT) rather than drop a chord's fifth and sixth notes.
- PROJECT_VERSION 18 (0.4.0): a kit sound's twelve model parameters in `ksound_t`'s sixteen words as they were. The
  word that held MODEL (index 8, id 120's) now holds MODEL in its low byte and the model's parameter 9 in its high
  byte (every registered range fits a byte: `param_def_t`); parameters 10-12 are the three words that were spare.
  Read and written through `ks_model` / `ks_get` / `ks_set` (seq/project.h; a kit preset's rows too). So the layout
  and size are 14's to 17's (43,996 B), and **a 14 to 17 loads as it is**: an ordinary sound's sixteen words are
  byte for byte what was saved (parameter 9's byte and 10-12's words held 0, and its model registers nothing
  there), every lock where it was (no id moved: § Parameters). Its FX-family sounds (0.3.12 / 0.3.13, never
  released) get the reworked model's twelve defaults, LEVEL PAN and the sends kept (`project_fx_sounds_old`). Older
  firmware refuses an 18 rather than read a model out of that word. The pattern pack was PATTERN_VERSION 10 still
  in that slice; the second slice made it 11 with each pattern's sounds behind it (§ The pattern's sounds), the
  project's layout and version unchanged.
  tests/unit/v17_project.h is a project and a user kit bank as 0.3.13 itself wrote them (`test_projfile_v17`: the
  bytes, the locks, the events it plays, frame for frame); tests/unit/pack_v10.c is 0.3.13's packer, frozen for
  the formats to come. Version 18 is not released: the next slice goes on extending it.
- PROJECT_VERSION 17 (0.3.9): MUTES (`project_t.mutes`, PROJECT / PATTERN: § Mutes) in the byte that was spare
  after SCOPE, and the bank's patterns in PATTERN_VERSION 10 (a pattern's own mutes: § The pattern pack); the
  layout and size of 14 to 16 (43,996 B). A version 16 project loads as it is with MUTES PROJECT whatever the
  spare byte held, no pattern with mutes of its own, and plays as it did; its bank is repacked on load (the same
  bytes but each pattern's version byte: never more), 11 to 15 after their own steps. The next SAVE writes version
  17: with MUTES PROJECT and no pattern mutes the file is 0.3.8's bytes but for the two version numbers. One way:
  0.3.8 refuses a version 17 project (a slot reads empty there; the site's rollback warning reads
  PROJECT_VERSION) rather than play a PATTERN project with one set of mutes.
- PROJECT_VERSION 16 (0.3.8): the bank's patterns in PATTERN_VERSION 9 (the tracks' SPEEDs and the time signature:
  § The pattern pack); the layout and size of 14 and 15 (43,996 B). A version 15 project loads as it is and its
  bank is repacked on load (the same bytes but each pattern's version byte: never more), 11 to 14 after their own
  steps; every older pattern is 1x in 4/4. The next SAVE writes version 16. One way: 0.3.6 and 0.3.7 refuse a
  version 16 project (a slot reads empty there; the site's rollback warning reads PROJECT_VERSION) rather than
  play a 2x track at 1x.
- PROJECT_VERSION 15 (0.3.6): the bank's patterns in PATTERN_VERSION 8 (§ The pattern pack); the layout and size of
  14 (43,996 B). A version 14 project loads as it is (`layout_of` takes 14 as this layout) and the machine repacks
  its bank when it loads (`core_reload`: `project_bank_repack`: each pattern the same, in the same bytes or fewer,
  so it cannot fail for room); 11 to 13 the same after their own step. The next SAVE writes version 15, not
  before: a project saved by 0.3.5 stays in its slot as 0.3.5 wrote it until then. Old `.r10g` files and a RESTORE
  of an old backup load the same way, and the export renders them to the same bytes as before (0.3.5's seven
  load-test files, 1,118 files; the browser's renderer against the desktop one on two of them and a version 11
  file). 0.3.5 and older refuse a 15 rather than misread its bank: read from 0.3.5's code, `layout_of` knows 14,
  13 to 10 and 9 down, so `projfile_check` answers -2 and `grv_load` returns before anything is copied: LOAD says
  OLD PROJECT / NOT LOADED, a start on that slot OLD PROJECT / STARTED EMPTY, and the save stays as it is until the
  player saves or clears that slot there (§ The two extents, Going back). Unit `pack` `test_v14` (a file as 0.3.5
  wrote it: `tests/unit/v14_project.h`), `store` `test_v13`, `test_projfile_v12`.
- PROJECT_VERSION 14 (0.3.5): the bank is 40,000 B (`GROOVE_BANK_BYTES`), `project_t` 43,996 B; the 3,996 bytes
  before the bank and the patterns' format (PATTERN_VERSION 7) are 13's. The bank is the last field, so a version 11,
  12 or 13 project is this layout with a shorter bank: `layout_of` takes it at its own size (28,572:
  `PROJFILE_V13_BYTES`), `projfile_read` copies its bytes and zeroes the rest, and nothing is converted. It is
  written as version 14 by the player's next SAVE, not before: a project saved by 0.3.4 stays in its slot as 0.3.4
  wrote it until then. Old `.r10g` files and a RESTORE of an old backup load the same way. 0.3.4 and older refuse a
  14 (§ The two extents, Going back). Unit `store`: `test_v13` (a region and a backup as 0.3.4 wrote them).
- PROJECT_VERSION 13 (0.3.2): SCOPE (`project_t.scope`, TRACK / ALL) in the byte that was spare after the solos, and
  the bank's patterns in PATTERN_VERSION 7 (a track's RESET); the layout and size of 11 and 12 (28,572 B). A version
  11 or 12 project loads as it is with SCOPE TRACK (whatever the spare byte held) and every RESET OFF; its bank is
  repacked on load as below. 0.3.1 and older refuse a 13 rather than drop its RESETs (unit `store`
  `test_projfile_v12`).
- PROJECT_VERSION 12 (0.3.1): the bank's patterns in PATTERN_VERSION 6 (§ The pattern pack); the layout and size of
  11 (28,572 B). A version 11 project loads as it is (`layout_of` takes 11 as this layout) and the machine repacks its
  bank when it loads (`core_reload`: `project_bank_repack`, smaller, each pattern the same); the next SAVE writes
  version 12. 0.3.0 and older refuse a version 12 project rather than misread its bank (the site's rollback warning
  reads PROJECT_VERSION). Old `.r10g` files and a RESTORE of an old backup load the same way, and the export renders
  them to the same bytes as before (unit `store` `test_projfile_v11`, `pack`).
- PROJECT_VERSION 11 (0.2.21): the pattern chain, `project_chain_t chain` (20 B: n, on, 16 patterns, 2 spare)
  between `bank_len` and the bank: 28,572 B, 68 B under the region's room. A version 10 file is this version's
  head up to the chain and its bank 20 bytes lower: `projfile_read` copies it with that gap (the reader's own
  mechanism for a missing field) and the chain comes in empty and off; versions 2 to 9 go through version 9's
  layout as before and get the same. 0.2.20 and older refuse a version 11 project (the factory project loads).
  The device's PRG CHG is `settings_t.prg`, the first of the record's three spare bytes (0: OFF, what an older
  record holds).
- PROJECT_VERSION 10 (2026-12-01, part B): 12 tracks (`trk[12]`, `live[12]`), 64 patterns (`bank_len[64]`), the
  tracks' mutes and solos 16 bits (`mute`, `solo`, after `bend`), a KIT's SIZE (`track_t.kit22`, its spare byte):
  28,552 B (27,492 at 9), 88 B under the region's room (28,640: `FMAP_PRJ_REGION` - the head; the flash layout did not
  change). Versions 2 to 9 load: `projfile_read` reads the blob in version 9's layout (`projfile.h` `project_v9_t`,
  frozen; the gaps of 2 to 8 as before), then `upgrade_v9` moves every field up to its place in place, the last first
  (no second copy of the project in RAM), and fills what version 9 lacked: tracks 9-12 (`project_new_tracks`, no
  steps), patterns 17-64 empty (0 bytes), the 16-bit mutes, every KIT SIZE 11, DUCK's kit SOURCE + 4. The patterns stay
  in the bank in PATTERN_VERSION 4's bytes until a commit packs them anew: `pattern_unpack` reads 2 to 4 (a 44-byte
  header with 8 tracks' lengths, kit lanes 8.. moved up 4 to 12.., a lock's 5-bit lane and 14-bit value moved to this
  version's 6 / 13). A restore over SysEx of an older backup (a 0.2.x `.r10g`) is taken as it is (`projfile_check`
  accepts 2 to 9) and migrates when it loads. Unit-tested (`test_store.c` `test_projfile_old`: a busy project as
  version 9's blob, and cut down to each older one; a restore of it); the export renders an old `.r10g` the same way.
- PROJECT_VERSION 9 (2026-12-01): `project_perf_t.keys` (KEYS) where version 8 had a spare byte (0: PIANO), the same
  size; LP / HP FILTER, HALF TIME, VOWEL and DOUBLE TIME's values (`project_t.pin`) of a version 8 project at their
  defaults (their knobs changed: § Punch-in and step FX). Version 8 is read in place (no gap).
- PROJECT_VERSION 7 (2026-11-30): `project_t.bend` (BEND RANGE, 1-24 semitones) where version 6 had a spare byte:
  the same size and layout. A version 6 project loads with BEND RANGE 2 (and every older one, migrated as below);
  the tracks' PITCH and FINE (ids 90, 91) were spare ids, 0 in every saved project: in tune.
- PROJECT_VERSION 6: `project_live_t live[8]` (8 B a track: CHORD VOICING INVERT ARP MODE RATE OCTAVES GATE) after
  `perf`. A version 5 project loads (`projfile_read` moves its bytes after `perf` up 64 and sets every track's CHORD
  OFF, ARP OFF: UP 1/16, 1 octave, GATE 50 %), and versions 2 to 4 as below, with the same.
- PROJECT_VERSION 5: `project_perf_t perf` (12 B: each kit slot's sounds' mutes and solos, MUTE AT, KEY VEL, LEVEL)
  after `lofi`. Versions 2 to 4 load: `projfile_read` moves the bytes after the first field the version lacks up by
  what it lacks (4: 12 B, 3: 16, 2: 20; the fields after `fx` sit together before `bank_len`) and sets their defaults:
  nothing muted, NOW, KEY VEL ON at LEVEL 127 (and the older fields' as below).
- PROJECT_VERSION 4: `project_lofi_t lofi` (4 B: the project's RATE and GRIT) after `rec`. A version 3 project loads
  (`projfile_read` moves its bytes after `rec` up 4 and sets 44 kHz, CLEAN; its tracks' RATE and GRIT were spare ids,
  0: GLOBAL), and a version 2 one (8 bytes: both structs' defaults).
- PROJECT_VERSION 3: `project_rec_t rec` (4 B: STRENGTH, COUNT-IN, CLICK, LEVEL) after `fx`; `quant` became the
  grid (QG_*). A version 2 project still loads (`projfile_read` moves its bytes after `fx` up 4 and sets the rec
  defaults): its quant 1 / 0 reads as 1/16 / OFF (the same numbers) at 100 %.
- Growing `project_t`: change `PROJECT_VERSION` and `PROJECT_BYTES` together in
  `seq/project.h`, the one place. `store/projfile.c` fails the build when `sizeof (project_t) != PROJECT_BYTES` or
  the bank is not last or the biggest project no longer fits a region's two extents with 512 B to spare (700 B
  today); `tests/unit/test_store.c` pins the field offsets of the version. A new field before the bank moves the
  bank: the reader then needs that version's gap, as for version 10.
- Projects keep their slot numbers (01-04) and may have an eight-character name. The settings record (version 2: the tempo moved into the project)
  keeps the slot that loads at boot; an empty slot boots an empty project.

### Presets (`store/preset.c`, `store/factory.c`): kits only

- 2026-12-01 (r10's call): the sound presets went, factory (8 per engine) and user (a bank per engine), with their
  gestures on melodic tracks. A new track or engine starts from the engine's registered defaults (each a playable
  start: the first factory sounds were small turns of them, a release, a vibrato, so the defaults stayed as they
  were); a sound lives in the project. SEL + SAVE on a melodic (or MIDI) track says NO PRESETS / KITS ONLY and changes
  nothing; SEL + PRESETS there is the ENGINE picker (2026-12-01, § Controls). Flash: the factory sounds' tables and the sound preset code, about 12 KB; the 15
  sound banks' sectors (§ Flash budget). 0.2.2's saved sound presets are not carried over (a sound in a saved project
  stays).
- A kit preset: all 11 kit sounds (a `ksound_t`'s sixteen words each; 0.4.0: the same words hold twelve model
  parameters, § Projects, so the bank is the bytes it was and a kit saved by any older firmware loads as it is, an FX
  sound's old values clamped into the reworked ranges). 8-character names (A-Z 0-9 space -).
- One user bank for the KIT, saved whole into the kit store: 10 kits (360 B each); 3,612 B (the same bytes as 0.2.2's
  bank, which loads as it is). Browsing lists the factory kits, then the bank's filled slots. Banks are read
  in place from the flash; every value applied is clamped to its parameter's range.
- Factory content (read only, const tables in `store/factory.c`): 9 kits (BOOM, DUSTY, CRISP, LATIN, CIRCUIT, FM BITS,
  MODAL, MIXTAPE, SFX), each listed as the values that differ from the registered defaults. Generic names only.

### The gestures (docs § Controls)

- A fast blink means SAVE commits the current GEN preview and leaves any queued save in place. A slow blink
  means a save is waiting for the stop (`nav_t.save_wait`). Tap SAVE again to cancel that queue. At the stop,
  the machine rolls back any uncommitted preview before saving. A protected slot still needs confirmation.
- HOME + SAVE opens the project picker. PRESETS or K1 selects the slot. K2 selects LOAD, SAVE, NEW or CLEAR.
  On SAVE, K3 selects a position and K4 selects a character. The main box shows all four slots. SAVE runs
  the action. A page button or HOME cancels. Projects are empty (0.2.14), so NEW and CLEAR differ only in the saved slot: NEW starts an empty
  project in that slot and leaves its saved copy until a SAVE ("NEW PROJECT 03" / "NOT SAVED YET"); CLEAR empties
  the saved slot at once, and on the slot in use also what plays ("CLEARED 01" / "SLOT AND PROJECT EMPTY": every
  default, every pattern empty; the old project's undo and clipboard go with it), on another slot nothing but the
  saved copy ("SLOT 03 EMPTY" / "PLAYING IS KEPT"). CLEAR asks once: the first SAVE shows and says "CLEAR 03?" / "SAVE = YES" (the
  title strip keeps the question), the second does it; a knob, a key or any other button takes it back
  (`nav_t.prj_ask`).
  LOAD and NEW over unsaved work (SAVE lit) ask the same way (0.3.11; LOAD dropped it without a word before): the
  first SAVE says UNSAVED / SAVE = LOAD 02 and the list's title LOAD 02? SAVE = YES over UNSAVED CHANGES WILL BE
  LOST; the second does it. While playing every action says STOP FIRST and the list stays open with its choice
  (0.3.11: it closed and the choice had to be made again). The keys do nothing under the list.
- Hold SEL + turn PRESETS on a KIT track: browse the kits, each detent loads one; before the first kit EDITED, the
  kit as it stood when the browse began (0.3.11, § Controls: an edited kit was gone at the first detent before);
  back past that, ENGINE...:
  the ENGINE picker. The press of SEL still selects the SOUND page; its bank step is undone by the browse. Another
  track: the ENGINE picker (browse, then confirm: § Controls).
- Hold SEL + tap SAVE on a KIT track: name and save the kit as a user preset (another track: NO PRESETS): K1 the letter's place, K2 the
  letter, K3 or PRESETS the user slot (the main box shows the name's letters and the slots, filled when used); SAVE
  stores it (overwriting that slot). SEL's bank step is undone here too (0.3.11).
- The screen: the main box shows the picker or the name editor, the knob strip the values the knobs turn, the header
  a KIT track's last kit name after its engine.

## Render

1. Block start: apply the main loop's requests (tempo, play / stop, p-lock edits from the UI).
2. The sequencer advances and posts note events with frame offsets.
3. Voices render per track into that track's float buffer, chunked at the event offsets; then each track's post hook
   and inserts, in place (`mix_tracks`, on the core that rendered the track's voices).
   Since 0.2.12 (LOW LAT) each group's faders follow there too (`mix_fade`), and the second core's job also runs
   the DELAY and REVERB on the send buses of the block before (`mix_sends_job`; § Mixer "The sends run a block
   behind").
4. The punch-ins on their target, the faders, then sends, then the master chain (inserts, EQ, glue COMP, LIMITER last; § Mixer has the routing
   and `core/mix.c` the code), then MASTER gain and the
   24-bit conversion. Everything after the faders' sum is the **tail** (below: CPU MODE runs it a block late on the
   second core).

**The voices, engine by engine (0.2.8, `voice/pool.c` `render_span`).** A group's voices render in spans: the frames
between two of its events (a whole block when nothing happens), cut where the control ticks fall (`GROOVE_CTL`, 64
frames) into at most `VPOOL_SPAN` (5) chunks. Until 0.2.7 the loop was chunk-major: every voice for 64 frames, then
every voice again, so a song of ten engines pulled each engine's code (LOFI's engines are about 92 KB of flash code)
through the chip's instruction cache four times a block, and the 0.2.7 bench read 8 voices of 8 engines at 1.70 x the
sum of their single rows (8 voices of one engine: 0.98 x; docs/CPU-STATUS.md). Now:

- The span first counts its ticks and runs the group's LFOs for each (`span_plan`: they read the project, the seq and
  their own phases, nothing a voice writes), keeping what a voice's control reads of them per chunk: each LFO's on
  and offset, a track's three (`vc_grp_t` `son`, `samt`, 780 B a group).
- Then the voices go **run by run**: a run is one engine's voices (their first voice's order), and the lowered CLEAN
  sets they play in (a set renders once a chunk with all of its voices: a CLEAN voice joins the run of its set's first
  voice, so a track's old engine's voices may ride with the new one's); the stolen tails of ended voices are a run;
  the sets still flushing with no voice the last. Each run goes through the whole span, chunk by chunk: on a tick's
  first frame its tracks' LFO outputs are put back from that tick's copy, then each of its voices ticks (`voice_tick`:
  a silent one ends, else `control`, the envelopes, targets and the engine's hook, against the voice as it was after
  its last chunk), then each renders the chunk. One engine's code comes in once a span, and a chord's voices share it
  (and the lanes' cache, stamped by the tick's number, serves them once a tick as before).
- The group's count (busy voices, voices sounding, their estimate and each track's, `trk_pm`) is taken at the span's
  last tick, as the old per-tick walk left it; the LFOs end as that tick left them, which a note-on reads. A note-on
  that lands on a tick's first frame still ticks the whole group at once first (`tick_all`), and its own control
  covers the rest of the tick, as before. The per-track voice time (`trk_tk`) still leaves the ticks out; the bench's
  stage profile counts the LFO pass and each run's ticks as `PF_TICK`.
- What changes is only the order the voices add into a track (float noise: the load-test renders before and after
  match to -138 dB before the master, and under -96 dB after CPU MAX's master chain, whose nonlinear stages magnify the
  last bit); the notes, steals, envelopes and states are the same. Engines whose voices share state (`ENG_CLASS`) keep
  their voices' order: one engine is one run. A call longer than `VPOOL_SPAN` ticks (the export, the bench) goes in
  spans of that.

**The split (slice 7, `core_render`, `voice/pool.h` groups).** fm1.toml `cpu2 = true`, `cpu2_fallback = true`; the
second core starts in `app_init` (`plat_cpu2_set(1)`) or never. Each block, on the first core, after steps 1-2:

- The tracks fall into units that must stay on one core because their engines share state across voices
  (`vpool_units`): every KIT track together (the noise seed advances per hit), every BASS (the string lines),
  STRINGS (the slots), BRASS (the slots), KEYS (the tremolo's phase); a track whose old engine's voices still sound
  joins that engine's unit. VA and FM2 share nothing. The sine table is read-only after boot.
- A FOLLOW DUCK and the track it keys from are one unit too (`mix_duck_link`, `vpool_units`' link: 0.2.4).
- The units are dealt greedily, dearest first, to the lighter leg: weights are the voices' estimate at the last
  tick plus this block's new notes, plus each track's post hook and inserts at the last block (`mix_t.trk_fx`; a track
  that ran none and has a note now: its slots' types' figures), each at its leg's measured ratio. **What is balanced
  (0.2.9) is what runs side by side:** from the job's hand-over on, the first core's group against the second
  core's job. Neither leg starts with anything but the stashed tail on the second in POWER (`tail_pm`: its job runs
  it): the machine's fixed work (the block's begin, the sequencer, the split itself) comes before both legs, and what
  the first core runs alone after the join (the faders; in LOW LAT the sends and the master) follows whichever ends
  last, so it is no head start. Until 0.2.8 the first core started with that serial work (`fx1_pm + tail_pm +
  MIX_BASE_PM`) and the cores' whole blocks were balanced; with the tail a third of a block, LOFI B's first core then
  sat 155 per mille of every block waiting for a job a quarter longer than its own part (docs/CPU-STATUS.md): the
  block's path is the longer leg plus the tail, and it was about 100 per mille longer than it had to be.
- The trim from the legs' timing (`core_t.bias`, +-250 per mille; 0.2.9): each split block the render takes the
  legs' real difference (the first core's time from the hand-over to its wait, less the job's from the hand-over to
  its end: the job stamps its stages on the same clock) and the difference the split dealt for (`split_d`, the trim
  in it), and moves the trim an eighth of the way to what would have made them agree. So it learns what the estimate
  misses between the cores (the first core's own events, a cache-heavy mix of engines on one side), not the
  unevenness of the deal itself (whole tracks: the legs rarely come out equal, and chasing that would toss a track
  from core to core). A block on one core fades it by a sixteenth; so does a block whose legs' measured sum is under
  a quarter of their estimate (a clock that does not tell the estimate's time: the host simulator, a computer a
  hundred times the chip: there the trim stays out and the split is the estimate's own). Until 0.2.8 it fell by half the wait when the
  first core waited and rose by 2 when not, which a single chord change's wait swung by 100 or more and which could
  not make up a model 250 off. The estimate is rough; the timing is not.
- The units are kept from block to block (`core_units_t`, 0.2.9: the walk was most of the split's 8 per mille with
  nothing playing): they hold while every track keeps its engine and its FOLLOW link and no voice of an engine its
  track has left still sounds; a FOLLOW link is asked only of a DUCK slot. With 12
  tracks (2026-12-01) the same greedy deal runs over 12 (the units' masks 16 bits); tracks 9-12's engines (ORGAN,
  MALLETS, TEXTURE, MIDI) add no class: MALLETS joins the MALLETS unit as before, the others share nothing. Unit-tested
  (`test_tracks12.c`: tracks 9-11 sounding, some on the second core).
- `vpool_split` gives each group the voices it may touch this block: a voice sounding (or fading) stays with its
  track's group, the free ones go where this block's note-ons are. A group whose notes would find no voice at all:
  no split this block. Within a block each group steals only among its own voices (one core's pool overflow cannot
  take the other's voice); everything else (caps, choke, legato, the per-sound limit) is unchanged.
- One job (`core_job`): group 1's voices for the whole block, its events applied at their frames, into its tracks'
  buffers through its own `vpool_bus_t` (flags of its own; only the group with the kits gets the send buses, which
  kit voices write), then its tracks' post hooks and inserts (`mix_tracks(c, 1)`). The first core first gives every
  internal note its DUCK and RING keys (`mix_keys`, before `plat_cpu2_run`: nothing writes a slot while the job runs),
  then renders group 0's voices and handles every other event (MIDI out, the step FX, the counters), runs group 0's
  tracks (`mix_tracks(c, 0)`), then `plat_cpu2_wait`, merges the flags, and runs step 4 alone (`mix_end`).
- Until 0.2.4 every insert and post hook ran in step 4 on the first core: the load-test probe (DESIGN § CPU budget's
  load tests) read the CPU MAX project's first core at 95 % with no voice at all, its FX all there. Each track's right
  side now has a buffer of its own (`mix_bufs_t.rt`, +9 KB of .bss: a widened track holds it from its inserts to its
  fader), and the split runs stopped too when the tails cost (both cores share them). A FOLLOW DUCK reads its source
  after the source's inserts and before its fader (before 0.2.4: after the fader).
- What both cores read (the events, the project, the seq's live values, the parameter tables) nothing writes during
  the job; what each writes (its voices, its tracks' lanes, LFOs and buffers, its group's tick and stats) the other
  never touches. No `plat_cpu2_sync` is needed inside the job: `plat_cpu2_run` and `_wait` are the barriers.
- One core: the second never started (barred after an earlier failure, or it did not answer), was given up
  (`cpu2_fallback`: a misread, a fault, a job late past 8 ms), or would not take the job: the first renders group 1
  itself after group 0 (a job dropped before it ran is never run twice; a late or faulted one may glitch that one
  block), and from then on every track is in one group, the old pool exactly, the governor on one core's budget.
- The host simulator runs the job at once, in order; the unit tests (`test_cpu2.c`) run it at once, after the first
  core's share, refused and dropped: the same bits each time (with inserts on most tracks, a FOLLOW and a TRIG DUCK,
  a RING KEY; `stopped_tails`: the tails split stopped). The job's static stack (fm1-base `tools/stack_depth.py --fn
  core_job`, 0.2.4, with the app's units' IR from a host clang for the indirect calls): `mix_tracks`' deepest path 884
  B (`fxi_process` > `fxk_eq_run`); the voices' path, where five engine functions' indirect calls stay unresolved
  (taken to every address-taken function), bounds the job at 1,712 B of the 2,816 B stack.
- **The serial part made parallel (0.2.12, LOW LAT; `core/mix.h`).** 0.2.10 on the FM-1 (LOFI B as written): the
  legs about 640 each, then the first core alone for 336 per mille (faders 82, sends 135, master 119), and work done
  by one core alone counts on both cores' paths. So: (1) each group's faders run in its leg (`mix_fade`, after
  `mix_tracks`): the first core's into the output buffers and its set of send buses, the second's into a partial sum
  (`mix_bufs_t.st.l`, `r`) and a set of its own; (2) the send FX run in the job, on the stash: the block before's
  merged send buses (`mix_snd_t`: three sets of four buffers change roles each block, the stash's, the first
  group's, the second's; nothing is copied: 2 KB of new .bss, the rest POWER's stash, idle in LOW LAT); (3) after the
  join the first core adds the second's partial sum, joins the two send sets (one add, or none when only one group
  sent), takes the master's send punch-ins on the dry sum, adds the stash's returns and runs the master. The split
  starts the job's leg with the send FX's last cost; each track's weight includes its fader. Who touches what: during
  the legs each core writes only its group's tracks, gains, meters, its own sum and send set (a kit sound's own sends
  go to its group's set); the stash set is the job's alone; the punch-ins, the master and the merge are the first
  core's after the join. A job refused or dropped, no second core, the export: the first core fades both groups and
  runs the send FX itself, after the join: the same lag, the same sound. Out of POWER the first LOW LAT block runs
  on one core (POWER's last tail still holds the stash buffers); into POWER a block LOW LAT left stashed is still
  run and heard (moved out of POWER's set first if it is there).
- The governor (§ Mixer) splits too. Until 0.2.8: each core's estimate (`mix.core_pm[]`) against `MIX_CORE_PM` on
  its own. 0.2.9: the block's path, per leg (§ CPU budget, "0.2.9: the path"): the first core's parallel part plus its
  serial part, and the machine's fixed work plus the job plus that same serial part; a leg whose path is over sheds
  its own group's oldest released voice (when the serial part alone is the trouble, both do; a long leg with none
  to shed takes one from the other: the next split deals what is left again); APP_OVERLOAD sheds on the longer leg.
  0.2.13: the split deals the note-ons' own cost too, the admission steals on the leg that is over before the
  hand-over, and the debt valve acts after the join, on every voice (§ CPU budget "0.2.13").

**CPU MODE (0.2.5: POWER / LOW LAT; `core_t.cpu_mode`, `core/mix.h` the tail).** 0.2.4's device telemetry read core 1
35-45 points over core 2 in every pattern (LOFI pattern B 110-127 % with underruns on half the blocks, core 2 65-90 %):
step 4 ran on the first core after the wait, with the second idle, and the tail (the sends, a DELAY about 30 per
mille, a REVERB 47, the master's punch-ins, its two slots (a SAMPLER 67 stereo), EQ, COMP, LIMITER) was 25-40 % of a
core. POWER runs the tail one block late on the second core (the default in 0.2.5 only: on the device it gained
nothing, § CPU budget, so 0.2.6 defaults to LOW LAT and keeps POWER selectable):

- The tail is a `mix_tail_t`: one block's sum, its send buses, its timing (frames per step, the grid's place, playing,
  SWING: for the punch-ins, the master slots' clocks, the DELAY's sync), the step FX's engages when the MASTER is
  their target, the master slots' keys (`mix_mkey_t`: RING KEY's last note, DUCK TRIG's frames, which `mix_note` now
  queues instead of writing the slots) and a master FOLLOW DUCK's key track. LOW LAT builds it on the live buffers
  and runs it in `mix_end`: 0.2.4's sound, bit for bit (`r10.groove_mkload --lowlat` prints 0.2.4's numbers).
- POWER: after the wait, the first core runs the faders into l, r (and the punch-ins when a track is their target),
  then `tail_take` copies the block's sum, its send buses (kit voices write the live ones while the next block
  renders) and a master FOLLOW key into the stash (`mix_bufs_t.st`, 8 KB of .bss) and puts the last block's finished
  output in l, r. The click (and MASTER, the 24-bit conversion) follows on the first core as before. The next block's
  job runs the stash's tail (`mix_tail_job`) after its group's voices and tracks.
- Who touches what: while the job runs, the first core renders group 0 and handles the events: `mix_step` writes
  the lane's engages into `mix_t.pev` and its pre-roll wish into `mix_t.arm_req` (handed on at the faders), `mix_note`
  queues master keys into `mix_t.mk`, `mix_click` the click: none of them the tail's. The tail reads only its
  `mix_tail_t` and the stash, writes its buffers, the send and master FX (their values set by the tail itself now,
  `tail_values`, from the project), the punch-ins when the MASTER is their target (with their send work, `fxp_sends`,
  computed where they run: the tail, or the faders for a track), and its meters (`send_in`, `idle`, `out_peak`,
  `tail_pm`, `tail_c2`). The first core writes the stash and the tail's block only after `plat_cpu2_wait`. The main
  loop never runs during the job (the render holds the first core).
- One core this block (no split, the second off, the job refused or dropped): the stashed tail runs on the first
  core before the faders, so the output keeps its block's delay; a new punch-in target is reset only after it.
- The split (above) starts the second core with the stashed tail's last cost (`mix_t.tail_pm`) and the first with
  the faders and a track's punch-ins (`fx1_pm`; LOW LAT: both on the first, as 0.2.4). The split may hand the second
  core the tail alone (no track: every free voice stays the first's). Each core's estimate (`core_pm[]`, the meter,
  the shedding) counts the tail where it ran: the job's on the second, an inline one on the first, a refused or
  dropped job's still the second's (as its group's voices are). The edit-time warning (`core_fixed_pm`) deals the
  master and the sends to the second core in POWER.
- A turn of CPU MODE takes effect at the next block (`core_render` reads it once: `pmode`). Into POWER: that block's
  tail runs at once, its output fading out, and plays again next block fading in (a block's dip, no step). Into LOW
  LAT: the stashed tail runs, and its output crossfades into this block's over the block. The setting is the
  device's (`settings_t.cpu`, the record's old reserved byte), saved once stopped: 0.2.6 reads its 0 (a record from
  before 0.2.5, or 0.2.5's POWER) as LOW LAT and writes a deliberate POWER as 2, so a choice of POWER sticks.
- What moves 5.8 ms later in POWER: everything heard. What does not: MIDI out (notes, CCs, the clock), the click,
  the screen and the LEDs, which now lead the audio by a block; a punch-in or a knob on the master or the sends acts
  on the block being heard (it reaches the tail that plays next). The export (`tools/render.c`) and the unit
  fixtures keep LOW LAT (`core_init`'s), so exported audio has no offset.
- Unit-tested (`test_cpu2.c`): POWER on one core is LOW LAT 256 frames later bit for bit (sends, a kit sound's send,
  a master FOLLOW DUCK and RING, step-FX punch-ins on the MASTER with a DUB THROW and a SCRATCH's pre-roll), the first
  two blocks the first one faded out and in; split, the job's tail at once, after the first core's share, refused or
  dropped gives the same bits; against LOW LAT split it may differ where the groups differ (the voices' places), the
  bits the same with LOW LAT's groups forced; a switch every 40 blocks steps no more than the music. Host:
  `cpu_mode.txt`.
- RAM code (0.1.7, § CPU budget): the 0.1.6 bench showed the chip 2-2.6x the host's prediction everywhere, so the
  hottest loops (the chain's filter and gains, the interpolators, VA, KIT, FM2, WAVETABLE, the LIMITER, the mix's
  loops, the 24-bit conversion) run from RAM: 16 KB of the app's, 12.7 KB of the 32 KB left. Until 0.1.6 there was
  none (fm1-x0x had measured its split from the flash, 83 -> 53 %); the 0.1.7 bench says whether it pays.

**Render-ahead (0.2.12, a trial: `audio_ahead = true`, `app/fm1.toml`, 2026-12-01).** fm1-base copies out the block
rendered last time first, then renders the next, so a render may run up to two halves long before a half is dropped:
a chord's first block spikes to about 1700 per mille (docs/CPU-STATUS.md), and on a test build LOFI A, TRAP A and
TRAP B played with no dropouts. It costs 2 KiB of RAM and one block of output latency: **key to sound is now 11.6 to
17.4 ms** (5.8 to 11.6 before: the key's scan and the block it lands in, the block's render, and now the block held
back; POWER adds its own 5.8). MIDI out, the click's timing reference, the screen and the LEDs lead the audio by one
block more than before (POWER: two): the screen and the LEDs still do (the step cursor is 11.6 ms ahead of the
sound, well inside a screen redraw: left alone); MIDI out no longer (below).
To end the trial delete the one line in `app/fm1.toml`.

**MIDI out held back (0.2.14, `core_mq_t` in `core/core.h`; "what moves later" with render-ahead).** Everything
the render sends (`hk.midi`: notes, note-offs, CCs, bends, clock, start, stop) goes through a queue with a due
frame: its place in its block plus a wait, and leaves at the end of the render whose block holds that frame, in
the order queued. The wait is the hold (`core_t.mq.hold`: one block when `GROOVE_AHEAD`, set by app.c; 0 in the
export and the unit fixtures: sent at once, as before) plus CLK OFS while the clock is INT. With the hold alone
every packet leaves exactly one block later than 0.2.12 sent it: MIDI against the sound is where 0.2.10 had it
(MIDI leaves when a block's render ends and leads its sound by 5.8 ms less the render's time plus its place in the
block: about 3 to 5 ms on average). A wait of some ms moves the average by that much, though a packet still
leaves on a block's edge (the platform sends between renders: the same 5.8 ms grain MIDI out always had; a 1 kHz
tick could cut it and is not built). Earlier than the hold is not possible (nothing is sent before its block is
rendered): CLK OFS below -5.8 ms acts as -5.8 on INT. 96 packets (592 B): a flood past that leaves early, in
order, nothing dropped (`mq.early`). Nothing sticks: the queue runs every block (stopped; in the debt valve's mute,
`mute_block`), a load, NEW or CLEAR sends what waits before the core is rebuilt (`core_reload` ->
`core_midi_flush`), and the bench does before it takes MIDI out away. MIDI in is not delayed.

**Robustness.** Saves (projects, presets, the boot slot) only while stopped (`grv_stopped`); fm1-base's update
entry and safe mode untouched (nothing below 0x4000; its safe mode after two failed starts, REC held at power-on for
update mode). A start after a failed one (fm1-base's boot guard) leaves the saved project alone and plays the
factory one ("SAFE START"), so a project that crashes the FM-1 cannot lock it out; HOME + SAVE loads or clears it. A
settings record that fails its check is replaced by defaults; a project that fails its checks loads the factory one.
`crash_history = true` keeps crash records across power-offs (`tools/fm1_remote.py crashes`); `app_log` adds the
cores, load, underruns, jobs and sheds to `tools/fm1_remote.py log`. Boot adds the slot stores' scan to fm1-base's
start: at most about 270 KB of CRC (5 project regions, the kit store's 2, only what each holds), on the order of 10-20
ms. The host scenario `stress.txt` runs every track, chords, ratchets, every insert and punch-ins on two cores and
then one: finite, the limiter under its ceiling, the governor shedding on one core.

## Remote

Pages publishes the screen reader dictionary named in HELLO. Build it from the same words.tsv
and pinned generator as the firmware. Keep the v1 dictionary available by its content hash.

A computer talks to the FM-1 over USB-MIDI SysEx beside fm1-base's own frames (docs/REMOTE.md has the bytes): the page
(`tools/remote_web.sh`, web/remote/) and `tools/device_telemetry.sh` / `tools/device_bench.sh`. r10.groove's frames are
`F0 7D 52 47` cmd (`core/remote.h`): 01 telemetry on a lease (stops by itself 5 s after the last request or at a new
connection), 03 the bench (stopped only), 04 DUMP and 05 RESTORE (0.1.6, `core/xfer.h`, § Export), 06 LOAD, 07
DEFAULTS (0.4.1: the player's defaults written, read and cleared, § Player defaults), 08 the editor (0.5.0, § The
editor), 10 text lines and 11 an answer's end back. Rules: everything goes out from
`app_loop` (main loop), only into the room the SysEx ring has (`plat_sysex_room`): a telemetry frame without room is
skipped, the bench's rows wait for room (and the bench waits for its rows: a ring of 16 results); nothing waits for
the computer. The bench owns the machine while it runs (the render runs it instead of the sequencer, MIDI in dropped,
the panel ignored, saves impossible: nothing reaches them) and puts the project and the FX back after. The screen
mirror is fm1-base's (`mirror = true`, `APP_REDRAW`).

## Player defaults

0.4.1 (the owner's decisions: "set my own defaults from the site"; the fields, and that such patterns may take more
bank space). A player fills the site's DEFAULTS pad and presses SEND; the FM-1 keeps the values, and from then on
NEW, CLEAR, an empty slot at a start, RESET ALL and every pattern never used start from them. FACTORY on the pad
removes them.

- **The stock defaults never change.** `project_set_defaults` and `pattern_clear` are part of the project format
  (`SSET_BASE`, `SSET_DEFAULT_CHECK`: patterns are stored as what differs from that set) and stay as they are;
  `PROJECT_VERSION` and `PATTERN_VERSION` too. The player's defaults are a layer put on top where a default is taken.
- **The record** (`seq/udefs.h`, 36 bytes, version 1; docs/REMOTE.md § Defaults has the bytes): KEY VEL and LEVEL,
  KEYS, GLB RATE and GLB GRIT, BPM, SWING, SCALE and ROOT, a pattern's LEN and its time signature, COUNT-IN, CLICK
  and its level, QUANT and its strength, MUTE AT, MUTES, and each track's engine. `udefs_fix` holds every field to
  its range (`UDEFS_FIELDS`), allows two KITs (a third becomes the track's stock engine) and refuses a version it
  does not know.
- **Where it is kept.** With the device's settings (`settings_t.ud`: the record grew from 12 to 48 bytes by length,
  as it did for CLK OFS; a record of 12 has none; an older firmware reads the first 12 and drops the rest when it
  saves). Device-global: no project holds it. Written only while stopped.
- **In RAM** (`core.c` `grv_ud`, 680 B): the record and its sound set packed against the stock set exactly as a
  pattern's is (`sset_pack`; at most 640 B, a few hundred with every engine changed), built once when the record
  arrives or the FM-1 starts, in the staging head while nothing is queued. No third unpacked set: it is unpacked
  onto a head where it is needed (`sset_unpack`) and compared packed (`sset_same`).
- **Where it applies.** `core_udefs_new` after `project_defaults` (`grv_empty`: NEW, CLEAR on the slot in use, an
  empty or bad slot at a start): what the project keeps for all patterns (KEY VEL, KEYS, the click, the count-in,
  QUANT, MUTE AT, MUTES), the first pattern's sounds, its LEN and time signature. `set_of` for a pattern never used
  (a bank entry of no bytes): the sounds; the pick gives it the LEN, and the time signature of the pattern it was
  picked from, as before. `core_reset_all`: the engines (through `core_set_engine`, so the bank's locks follow), the
  sounds, LEN and time signature. A project in RAM is never changed by a write or a clear.
- **What is stored.** Under a player's defaults a bank entry of no bytes means "never used: starts from them", so
  `commit_from` writes one only for a pattern with no steps, their LEN and their sounds. Any other pattern stores
  what it really holds against the stock set: its sounds written out (or named, when another pattern holds the same:
  a byte), and the stock set itself as its one byte `SSET_T_DEFAULT`, even with no steps before it. So a project
  made under them loads on a device with other defaults, or none, and every pattern that holds anything sounds the
  same; only its patterns never used follow the device they are on. The cost the owner accepted: a pattern with
  steps stores its sounds as bytes (once a project: the others name it) where the stock set cost one byte. A full
  bank refuses the pick, as for any pattern that does not fit (MEMORY FULL; nothing lost).
- **The frames** `F0 7D 52 47 07`: write (CRC-32 checked, clamped, answered), read (the record in use, or the
  stock one), clear. Stopped only for the two that write the flash; "defaults: stop first" otherwise.
- **The site** `web/site/defaults/` (docs/REMOTE.md § The site's DEFAULTS pad). Its field table is checked against
  `udefs.c` by `tests/web/defaults/test_defaults.mjs`. The form follows the connected version. It preserves
  WAVETABLE through 0.5.1 and offers ACID from 0.5.6. SEND requires a successful read.
- Tests: unit `udefs`, `settings`; host `defaults`; expect keys `udefs`, `udefs_saved`.

## The editor

1.0.0 adds a library to PAGES. Each sound is a small recipe of engine knob values, applied deliberately to
a matching internal engine. The sound POKE identifies the expected engine. If the track changed engine
or switched to MIDI before the message arrived, the FM-1 refuses it before marking UNDO.
The selected track keeps its engine, notes, locks, mix and FX. The browser uses
the editor's acknowledged edits, stops on a stale selection or error and leaves SAVE to the player. Changing
the project layout requires a matching firmware and editor. A version string alone never enables writes.

0.5.0 (the owner's decisions: "look and feel more like a DAW-type setup and less like a clone of the device;
navigation much easier"). A DAW-style editor in a browser edits the pattern the FM-1 is on: a step grid of the 12
tracks (a kit opens into its sounds), the selected track's pages laid out at once with the FM-1's own names and
values, a mixer of 12 strips, the pattern list with the transport. Picking a pattern there switches the FM-1 (queued
while playing); the selected track and sound are linked both ways; the look is the FM-1's own CANDY-32 screen.
Part 1 (this release) is everything under that UI: the device's protocol, the copy of the machine in WebAssembly,
the site's modules and a test page (`web/site/editor/debug.html`). Part 2 builds the UI on them.

- **One model, run twice.** The browser keeps a copy of the machine built from the firmware's own C
  (`tools/edit_wasm.c`, `tools/build_wasm.sh --edit`: 413 KB, no render, `-Os`): views come from `nav.c` stepped
  through on the copy (`nav_slot`, `nav_cells`, `nav_banks`, `nav_page_sections`, `nav_pick` a window at a time for
  the lists), so a label, a value's text, its LED 0..256, a dimmed knob and a picklist's groups are what the FM-1
  shows. An edit runs the very `core_*` / `project_*` call on the copy; what changed goes as bytes, or the call
  itself goes when it must stay a call.
- **Three regions** (`core/edit.h`): HEAD, `project_t` before the bank (the playing pattern's sound set, the tracks,
  the bank's lengths, the chain and name, 4,004 B in version 25), PAT, the playing pattern as it is in RAM (`pattern_t`, 24,032 B since 0.5.5; 23,996 B before); BANK,
  the packed patterns (read only: a pick, a hand-over or a save writes it; the copy uses it to tell MEMORY FULL
  ahead). The version and layout fingerprint must match before editing.
- **Pull, then follow.** On connect the browser asks for each region; afterwards a change scan in `app_loop` hashes
  HEAD and PAT 128 B at a time (220 chunks, a sweep at most every 20 ms, 8 chunks a pass, only while an editor holds
  the lease) and sends a chunk whose hash moved since it was last sent: the panel's edits, MIDI's, a recording's and a
  verb's all reach the browser without a hook in any setter. A POKE that lands as sent updates the chunk's hash, so an
  edit is not echoed back. SYNC marks a sweep that found nothing more to send; CHECK compares each region's hash.
- **Writes.** POKE: HEAD bytes are checked as a load checks a project (`project_valid`) and held into range as a load
  holds it (`project_clamp`), with the render held off; the bytes a verb owns (an engine, OUT, a kit slot and SIZE,
  an insert's or master slot's TYPE, a kit sound's MODEL, the mutes, the bank's lengths, the chain) may come along
  unchanged and never changed. PAT: whole fields (a track's LEN SWING RESET SPEED, a step, a note, a step-FX entry),
  each held into range; SF_LOCKS stays the pool's; the header and the lock pool are not POKE's. LOCKS: lock entries
  set or cleared in one frame, checked (a lane of a track, a parameter registered and lockable, its range) and
  applied all or none under the lock hook, the pool sorted and the steps' SF_LOCKS kept by `pattern_lock_set`.
  VERB: the calls that must stay calls (an engine, an insert's TYPE, a kit's SIZE, a sound's MODEL, OUT, the time
  signature, BPM, a mute or solo tap, MUTES, a pick, the chain, UNDO, PLAY / STOP, the selection). Every write
  frame carries the generation and the pattern it was made against and is refused when either moved (a hand-over,
  a pick, a set taken over, a load); the first frame of a gesture calls `core_undo_mark`; a write sets `nav.dirty`
  (SAVE lit) like a knob's turn and keeps `core_t.set_hold` round HEAD's bytes. A repeated frame (its ACK lost) is
  answered again, not done twice. Saving stays the FM-1's, stopped only.
- **Version skew.** HELLO answers a fingerprint: the protocol, `PROJECT_VERSION`, `PATTERN_VERSION`, the sizes of
  `project_t`, `pattern_t`, the head and a sound set, `SSET_DEFAULT_CHECK`, a hash of the parameter registry and the
  FX tables (names, ranges, units, curves, lists) and of the layout. The browser edits only when its copy's matches;
  otherwise (or no answer: older firmware) it is read-only and says to UPDATE.
- **Following the device.** Telemetry version 5 adds the editor's block: the track and sound on show, the page and
  bank, the pattern playing, queued and picked, the generation, flags (editor linked, unsaved, REC, step entry,
  count-in, HOME), the step page, the chain's place, the pattern's 16th and each track's step sounding, the mutes
  and solos as they play and those waiting.
- **Pacing.** Main loop only, between audio blocks; one frame in a pass (at most 640 B), answers only into the room
  the SysEx ring has. The browser sends a frame at a time, 30 ms apart or more, and waits for each edit's ACK (again
  after 400 ms, four tries). On the host's USB model (48 B a ms) a full pull of HEAD and PAT takes about 0.75 s.
- **Cost.** About 6.8 KB of the app slot (the image 698,148 B at 0.5.0) and 568 B of SRAM (`ed_t`, in the pool:
  each chunk's hash, the force bits, the lease); telemetry frames 50 B longer.
- Tests: unit `edit`; host `editor`; `tests/web/editor/test_editor.sh` (the site's session against a stand-in FM-1 made
  of the same WebAssembly); expect keys `edon`, `edgen`, `edforce`.

## Export

In 1.0.0 PROJECTS can also create original examples locally from recipes through the editor's WebAssembly
model and pack them with core_commit. They open like any other project for preview, export or download.
Nothing is installed at boot. No project backups are distributed with the site.
Each export loads the same project bytes on every rendering worker, even when a second export uses
the same options and reads a different song from Current. UPDATE asks for explicit confirmation
before proceeding without a backup when the device does not answer HELLO.

RESTORE has an explicit destination and a separate confirmation. Open the file in the renderer first.
Check the slot over USB and offer the previous copy before replacement, recheck it at confirmation, then
write only on stopped 1.0 firmware. Wait for each acknowledgement and compare a complete DUMP byte for
byte before showing success. An interrupted verification leaves the result unknown. LOAD stays on the FM-1.

0.1.6 (r10's decisions). A project leaves the FM-1 as a backup and comes back from one; the computer turns it into
stems and MIDI with the firmware's own code.

- **The backup** (`.r10g`) is the bytes a save writes (`store/projfile.h`): `project_t` up to the bank's used bytes.
  DUMP sends the project in RAM (the playing pattern packed back first, the mutes stored: what SAVE would write; no
  flash access, so also while playing) or a saved slot's copy, read in place; RESTORE writes one into a slot, stopped
  only, a piece at a time straight into a free region of the slot store, the head last (§ Storage). Frames:
  docs/REMOTE.md § Backup and restore. A dump of the project in RAM takes its CRC at the start: an edit during the
  second it takes fails the computer's check, and it asks again.
- **The renderer** (`tools/render.c`, built by `./build.sh --host` as `app/build/host/r10.groove_render`; driven by
  `tools/export_project.sh`): app/src's modules on the computer, one core, no governor (the computer has the time),
  the send buses never skipped, the click off. For each pattern with a trig: `master.wav` (the whole chain, before
  the MASTER pot), a stem per track that played, a WAV per kit sound that played, `pattern.mid`; a README.txt.
  A kit sound's WAV is named for its model (`render.c` DRUM: every model has a name, a second sound of the same
  model gets " 2"; a static check fails the build when a model is appended without one). Until 0.5.8 the FX
  family's seven had none: two FX sounds of one kit both wrote `(null).wav`, and the parallel passes decided which
  one survived (the PROJECTS page's one-pass render kept another: STRESS 12's kit differed).
- **Stems carry their own sends.** Each pass renders the whole project, the same notes, steals and envelopes; only
  the stem's source reaches the output and the send buses: `mix_t.quiet` (a track's chain runs, its fader's sum and
  sends stay out: DUCK still keys from every track) and `vpool_t.quiet` / `nosend` (a lane's voices play, their
  output zeroed after the source; or their own sends dropped: another track's kit sounds). Both are 0 on the FM-1
  (a multiply by 1 in the fader loop, a branch a voice). `--master off` (default): `mix_t.no_master` skips the master
  chain, and the stems sum to the mix before it (to -130 dB: float rounding); `--master on` prints each stem through
  the master chain alone. A kit sound's stem has the kit track's inserts on it alone: a COMP there behaves otherwise
  than on the whole kit, so the sounds sum to the kit's stem exactly only when its inserts are linear. Every pass is
  its own process forked from one machine set up once, so the engines' statics (the kit's noise seed, the KEYS and
  MALLETS tremolos) and the dice start alike in every pass.
- **Length**: the longest track (with a trig) x N loops (4), made up to the next point where every such track's loop
  lines up again (and the step-FX lane's, when it has entries) when that cycle is 16 bars or less (else the longest x
  N). Since 0.3.8 a track's loop is its length in time (LEN x 24 / SPEED ticks, or its RESET; the rule counts in
  ticks, so a 3/2x track of 16 steps is 10 2/3 16ths and lines up with the rest after 32) and a bar is the
  pattern's (`pattern_bar`: 16 bars of 7/8 are 224 steps); the render's length is whole 16ths. A cycle of pre-roll (or the longest track's loop) plays first; the capture starts after it, with the tails of
  the loop before: the file loops seamlessly in a DAW. Mutes as saved (a muted track has no stem; with MUTES PATTERN, 0.3.9, each pattern's export plays that pattern's own mutes, its solos the project's, and the README lists them by pattern), the project's
  seed (`--seed` another): probability and conditions as that render played them, in the WAVs and the MIDI alike.
- **Rate**: the FM-1 runs at 44,117.6 Hz (`GROOVE_SR`); the capture is resampled (a Kaiser-windowed sinc, 256 taps,
  flat to about 21 kHz, 100 dB down past the lower Nyquist) to exactly 44,100 or 48,000 Hz, so a file's length is the
  bars' length at the tempo; 24-bit WAV.
- **MIDI**: SMF type 1, 960 ticks a quarter, the tempo and the pattern's time signature (a meta event FF 58: 4/4,
  3/4, 7/8 ...; the notes' times are the render's own, so the tracks' SPEEDs are in them; a loop that is not a
  whole number of frames, 14 steps at 120 BPM, has its downbeat's note a frame before the capture's rounded edge:
  since 0.3.8 that note is the file's first tick, not its last) on the first track, a track per track (named `T1 KIT`,
  `T2 BASS` ...: projects keep no preset names), the notes as played (swing, micro-timing, ratchets, arps, conditions,
  probability). Kit sounds on channel 10 by their model (the firmware's MIDI-out table, `DRUM_GM_NOTE`, but the toms
  41 / 45 / 48; every sound of a SIZE 22 kit, a WAV each too), the other tracks on channel N for track N, tracks 10-12
  one up (11-13: channel 10 is the drums'). A pattern's folder is P01 .. P64 (the README names each as on the FM-1:
  A1 .. D16); `--patterns` takes 1-64.
- **Load-test projects** (2026-12-01, 0.2.3): `tools/loadtests.c` builds four projects (CPU MAX, DENSE BEAT,
  64 PATTERNS, SEQ TORTURE: docs/FIRST-PLAY.md § Export and backup) through the core's own calls (project_defaults,
  core_set_engine, core_set_insert, core_step_toggle, core_lock_set, core_sfx_put, core_pick_pattern / core_commit),
  so their `.r10g` bytes are what a save writes; `tools/mkload.c` (`app/build/host/r10.groove_mkload`) writes them
  and `--check`s any backup: projfile_read, the round trip, then each pattern played from a fresh load with the
  second core's split as on the device (its job run on the first: the estimate per core is the device's split) at the
  governor's ratio 1, the peak, the voices shed and the blocks over a core. `tests/unit/test_loadtests.c` loads each
  back.

## Branding

- The firmware's name is r10.groove (on screen in lower case, its one exception to upper-case labels).
- No instrument or product brand names anywhere: code, comments, tests, docs, UI copy. No drum-machine model
  numbers, no electric-piano or synth brand names: describe sounds generically. Naming the target hardware (FM-1) and
  crediting open-source dependencies is fine.

## Upstream notes

Found here, for fm1-base (its files are not edited here: CLAUDE.md):

- **The LEDs' middle level and the key probe (0.1.7).** With `fm1_an.probe` set, the probe frame (phase 2) blanks PA6
  for cols 0..6 while `fm1__mid_ph` counts every frame; with `FM1_LED_MID_N_LO` 12 (a multiple of the 3-phase cycle)
  the mid frame locks to one phase and on 1 boot in 3 that is the probe phase, so ids 34..40 never show
  `plat_lights_mid`. Suggest advancing `fm1__mid_ph` only on non-probe frames (or carrying a missed mid frame), and a
  probe-on case in `input_rate_test`. r10.groove works around it with `plat_dim_ns(1600)` (§ Controls).

## Licence

The site links to the full licence and notices. Include the modified CIRCUIT sources' attribution
in the firmware metadata and RemoteFM1 credits as well as the source and documentation.

GPL-3.0-only (fm1.toml `licence`). The KIT's FM DRUM family (engines/kit_fm.c) is a modified port of a GPL-3.0-only
drum firmware, under that project's section 7 terms (no use of its names suggesting affiliation; modified versions
marked as different), and ANALOG and MODAL are re-implemented from an MIT project's published fit notes: both
credited, with their terms, in NOTICE only (no brand names anywhere else). fm1-base and felucca-bsp stay MPL-2.0 file by file (NOTICE). Bluetooth runs on
fm1-base's own stack (`ble_stack = "own"`): JieLi's closed BLE / WiFi libraries and fm1_open's `libfm1_engine.a` are
never linked. Felucca (GPL-3.0) and Felucca-Engines (MIT) code may be borrowed with attribution; check fm1-x0x's and
bb1-firmware's licences before borrowing from them.

## Build order

| Slice | Delivers (proposed order; adjust as slices land) |
| --- | --- |
| 1 | Scaffold on fm1-base, transport + test click, placeholder screen, test harness, this document |
| 2 | The whole sequencer (patterns, lengths, swing, micro-timing, conditions, probability, ratchets, chords, arps, p-locks, chaining, mutes / solo, live record, copy / paste / undo / double, in-key, MIDI out and clock), the parameter registry, the control map, test voices |
| 3 | The whole KIT (21 models), voice pool, filter, envelopes, LFOs |
| 4 | BASS, VA, FM2, STRINGS, BRASS, KEYS |
| 5 | LFO destinations and modulation, MIDI polish (clock out from the tick, CC in), sequencer extras found in use |
| 6 | FX (inserts, sends, master), punch-in / step FX, mixer, storage (projects, presets, factory content) |
| 7 | Second core and the fallback, two-core CPU budget, robustness, the 0.1.0 release (done); the CANDY-32 pages (done, 6B); CPU tuning on the device |
| 8 | The lo-fi rate (44 / 22 / 11 kHz per track and project, CLEAN / GRIT) and a CPU pass on the engines (done, 2026-11-29); 8 new engines, 6 inserts and 16 punch-ins next |
| 0.1.6 | The project area moved (4 slots, a 737 KB app slot), backup / restore over SysEx, the export (stems with their sends, MIDI) on the computer (§ Export) |
| Part B | 12 tracks, 64 patterns (A1-D16), a KIT of 11 or 22 sounds (two sections), HOME's SOLO page, PROJECT_VERSION 10 / PATTERN_VERSION 5 with the migration of 2 to 9 (2026-12-01; the engine picker and the release follow) |
