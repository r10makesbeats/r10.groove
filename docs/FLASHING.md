# Flashing r10.groove 0.2.21 (macOS)

The package is `dist/r10.groove-0.2.21.fwsc` (772,455 bytes; SHA-256
`4d259746af9d97be8dc937af9c8e7815f524ed15476abe60a5037da6433232f5`). Build it again with
`./build.sh --release 0.2.21` and copy `app/build/r10.groove-0.2.21.fwsc` to `dist/` if it is missing. The FM-1
reports itself as `FM-1_47000221` after the install.

0.2.21 is song mode as a pattern chain, and program change (docs/FIRST-PLAY.md § Chain patterns into a song, §
Program change). GLO's last bank is CHAIN (turn SELECT right to the end): PRESETS picks a pattern, K2 LENGTH adds
it, K1 turns the chain on, PLAY runs it from the first entry, round and round; it is saved with the project. PRG
CHG is on GLO's REC bank (K4; OFF at first): program changes 0-63 pick patterns, and each pattern change sends one
on channel 16. A track switched to PIANO now starts with a longer amp REL (517 ms), so its damper and PEDAL are
heard. Projects, kits and settings carry over (a project saved by 0.2.21 does not load on older firmware); no
other control moved.

0.2.20 adds an engine: PIANO, a felt upright (docs/FIRST-PLAY.md § More engines; docs/DESIGN.md § Engines). Pick it
with SEL + PRESETS (it is the first of the KEYS group) or on GLO's TRACK bank. Its knobs: FELT, TONE, DECAY, RELEAS,
then AGE, HAMMER, PEDAL, VEL. Its SEL page shows the keyboard, the strings sounding and their dampers. Set ENV's amp
REL to 400 ms or more on a PIANO track: a new track's 152 ms cuts every note short. Listen first:
`~/Music/r10.groove exports/listen-piano-0.2.20/LISTEN.html`. Its CPU cost is an estimate until a device bench has
timed it (docs/CPU-STATUS.md). Nothing else changed; projects, kits and settings carry over, and a project that uses
PIANO does not load on 0.2.19 or older.

0.2.19 gives every drum its own picture on the KIT page (docs/FIRST-PLAY.md; docs/DESIGN.md § UI, The sound
pictures): where every sound showed the same drum, each now shows its kind of instrument: a kick, a snare with its
stick, two hands for a clap, a hand for a snap, a closed or an open hat, a cymbal, toms in three sizes, a conga, a
pair of bongos, a pair of timbales, a cowbell, claves, a woodblock, a stick across the snare's rim, a tambourine, a
shaker, a cabasa, a guiro with its scraper, a triangle with its beater. The 46 models share those 20 pictures by
what they are (BOOM is a kick, GLASS an open hat, BRONZE a cymbal). The part that is struck lights with each real
hit and fades with its real level; the stick, hand or finger comes down for the hit; the shaker, the cabasa and
the guiro's scraper move as far as the sound is loud. The curves beside it are as they were. No control moved and
nothing sounds different. Projects, kits and settings carry over.

0.2.18 is fixes and sounds (docs/FIRST-PLAY.md § More engines). A note played on the keys now always ends when its
key is let go: before, tapping SEQ with a key down, or letting a key go while HOME or FX was held, left the note
sounding for good (a MIDI track's note too). The amp envelope's REL now fades BRASS, FLUTE, CHOIR and bowed STRINGS
like every other sound; they used to stop a moment after the key whatever REL said. VA has GLIDE (SEL's last bank;
at 0 it is the chord synth it was) with G MODE LEGATO or RETRIG. MALLETS has two bells: CHIMES and BELL. On LIVE ARP
the cycle's bars no longer run into the LATCH label. Listen: `~/Music/r10.groove exports/listen-sounds-0.2.18/`.
Projects, kits and settings carry over; a project that used BRASS, FLUTE, CHOIR or bowed STRINGS has slightly
longer note ends at the default REL.

0.2.17 puts a picture of the instrument on the SEL page (docs/FIRST-PLAY.md; docs/DESIGN.md § UI, The sound
pictures) for BASS, STRINGS in each of its seven modes, CHOIR, ORGAN, WAVETABLE and the KIT; the other engines keep
their banks and keyboard for now. The picture moves with what is really sounding: a string blurs as wide as its
note's level, the bow travels while a note is held, mouths open as far as the choir is singing, a drum's head
lights with each hit and a dot runs down its decay curve. The knobs change it: where the string is plucked, where
the pickup sits, how far each drawbar is out. The KIT page's pads are one row now and the list of names is gone
(the selected sound's name is in the title). No control moved and nothing sounds different. Projects, kits and
settings carry over.

0.2.16 is the screen's new finish and its motion (docs/FIRST-PLAY.md § The colours; docs/DESIGN.md § UI). No
control moved and nothing sounds different. Every page has a colour (the line under the header, the chip behind
its name, its bank dot, the knobs' bars) and every track one (its number's chip). The step strip shows velocity as
the height of a step, the playhead glides in a lane of its own above the steps and the step it is on turns white.
The mixer has a level meter with a peak tick beside every fader where the "sounding" lamps were. A page change
draws the big box in three quick strips. What moves is drawn as the few pixels that changed, so the screen takes
far less of the processor than before, and it slows its motion down by itself when a heavy song leaves little
time. Projects, kits and settings carry over.

0.2.15 is about STRINGS (docs/FIRST-PLAY.md § More engines). MODE has five new plucked instruments (NYLON, STEEL,
ELECTRIC, HARP, KOTO; the old plucked mode is PIZZ now and sounds as it did), STRUM spreads a chord's notes like a
hand across the strings (DIR: DOWN, UP, ALT), and the bowed voices are worked out in a cheaper way with the same
sound (expected about 40 % less CPU a voice: to be measured). Projects, kits and settings carry over.

0.2.14 has three changes for playing (docs/FIRST-PLAY.md). Projects are empty: there is no starter beat any more,
so a first start, NEW, and the fallback from a bad slot all give twelve tracks with their sounds and no steps (the
factory kits stay). The project picker's CLEAR now clears what plays too when it is the slot you are in, says what
it did on another slot, and asks once before it does either ("CLEAR 03? SAVE = YES"); NEW starts an empty project
in a slot and leaves its saved copy until you SAVE. And MIDI is lined up with the sound again: MIDI out
and the clock wait the block that 0.2.12's safety block put on the sound, so synced gear hears the FM-1 where it
did before; a new CLK OFS (GLO's MIDI bank, K4, in ms) trims the FM-1 against its sync partner either way round
(-15 lines the FM-1's sound up with a master's clock). BEND RNG moved to GLO's CLICK bank, K3. Projects, kits and
settings carry over (the settings record grew by 4 bytes; an older one reads CLK OFS 0).

0.2.13 is round D of the CPU program (docs/CPU-STATUS.md): the governor now guarantees the block. Before a block
with new notes it steals the oldest voices (released notes first, then the oldest held, with a short fade) so the
new notes fit: they always sound, and the CPU meter flashes. And it measures every block on the clock: when the
renders fall behind anyway it steals more, and in the last resort mutes for a quarter second (longer if it comes
again), so the screen, the keys and USB always get their time. 0.2.12 could freeze and restart with a project far
over the machine (the CPU MAX load test); 0.2.13 cannot. Note-ons are cheaper (KEYS most). Projects, kits and
settings carry over.

0.2.12 is round C of the CPU program (docs/CPU-STATUS.md): in LOW LAT the DELAY and REVERB are worked out one block
behind on the second core and corrected for it (echoes land where they did; the reverb's PRE delay is shortened to
match, so with PRE under 6 ms the reverb starts up to 5.8 ms later), and each core fades its own tracks, so the first
core's work after the two meet is the master alone. It also tries fm1-base's render-ahead (`audio_ahead` in
`app/fm1.toml`): a busy chord change no longer drops out, at the price of one block (5.8 ms) more output latency
(MIDI out and the clock lead the sound by that much). Projects, kits and settings carry over. (There is no 0.2.11.)

0.2.10 is 0.2.9 with more to measure and nothing else changed (docs/CPU-STATUS.md): the bench can pick a pattern
first (`tools/device_bench.sh --pattern 2`: the song and live rows play it, and it stays picked), its live rows add
the worst block whole and the late blocks' means, and the new kind `noteon` times a note-on for 12 engines (cold,
warm, a chord, each part) and a block cut into spans. Projects, kits and settings carry over.

0.2.9 is round A of the CPU program (docs/CPU-STATUS.md): the two cores now share what they run side by side evenly
(the first core no longer waits for the second with its own serial mix still to do), the governor judges the whole
path of a block (the longer core, then the faders, sends and master) with tables from 0.2.8's bench, and the faders,
the block's start and the split cost less. The sound is the same to the bit. To measure it, the bench has `live` and
`livex` rows: the project in RAM played 10 s through the real two-core path, silent, with each block's time (mean,
p50 / p90 / p99, worst, blocks over) and every stage: `tools/device_bench.sh --only live,livex` (about 25 s, the
FM-1 stopped; `--load N` first loads saved slot N, replacing the project in RAM). Projects, kits and settings carry
over.

0.2.8 renders the voices engine by engine: each engine's voices run through the whole block (or up to the next note)
before the next engine's, so its code comes into the chip's code cache once a block instead of four times (busy songs
read about 1.7x the sum of their tracks in 0.2.7: docs/CPU-STATUS.md). The sound is the same (only the sum's order
changes). The bench's "mix 8va" row now agrees with its own blocks (`mixq`). Projects, kits and settings carry over.

0.2.7 is 0.2.6 with more to measure: each track's voice time in the telemetry (`tools/device_telemetry.sh --prof`
prints a line a track), and bench rows that play the project in RAM for 2 s (`song`: its first item, the transport
playing silently meanwhile), take "mix 8va" apart (`mixq`, `mixp`, `mixn`, `mixcp`) and test the code cache (`cache`:
8 voices of one engine against 8 engines). Nothing heard changes. Projects, kits and settings carry over.

0.2.6 is 0.2.5 measuring itself: CPU MODE is back to **LOW LAT** by default (0.2.5's POWER gave no gain on the FM-1;
an FM-1 left on POWER comes back on LOW LAT once, and POWER chosen again on GLO CLICK K4 stays), the telemetry carries
the render's stage profile while playing (each stage of each core, average and worst block per quarter second, the
underruns: `tools/device_telemetry.sh --prof`), and the bench adds the cores' contention rows (`cont`: work timed alone
and beside a hog on the other core) and a clock read (`micro TICK`). Projects, kits and settings carry over.

0.2.5 is 0.2.4 with **CPU MODE** (GLO's CLICK bank, K4): POWER, the default, runs the sends and the whole master chain
a block late on the second core (everything heard 5.8 ms later; the click and MIDI out 5.8 ms ahead of it), which
took 25-40 % of the first core in 0.2.4's telemetry while the second waited; LOW LAT plays as 0.2.4 did. The setting
is the FM-1's (not a project's), saved when you stop. Projects, kits and settings carry over unchanged (a 0.2.4
settings record reads POWER).

0.2.4 was 0.2.3 with the CPU work from the first device load tests: the inserts start asleep and sleep under
-90 dBFS after 0.25 s (no more overload right after a LOAD); each track's inserts and post hook run on its voices'
core (`mix_tracks`: the second core shares the FX); the insert estimate from 0.2.3's device bench (SAT / CLIP no
longer over-read, COMP no longer under-read) and **CPU HIGH** at the ENGINE / TYPE pick and in the header when a
core's fixed FX cost would pass about 70 %; the project's RATE is a ceiling for every track (GLB RATE 11K lo-fis the
whole beat); picking an engine on a MIDI track sets its OUT to INT.

New since 0.2.1 (0.2.2, then 0.2.3):

- 0.2.2 (d266d62): LP / HP FILTER (a DJ's filter), HALF / DOUBLE TIME on 8ths from the beat, VOWEL by hand; the
  step-FX lane editor (FX layer + SEQ: step-entering punch-ins); KEYS SCALE (GLO PERFORM K4).
- Room for the expansion (1d199dc): packed SRAM, trimmed fonts, a 240 x 120 canvas, idle inserts cost nothing. **The
  sound presets are gone** (factory and user): a new track or engine starts from the engine's own sound, and SEL +
  SAVE on a melodic track says NO PRESETS. Kit presets stay, and the user kits saved under 0.2.2 or older are
  carried over.
- 12 tracks, 64 patterns, a 22-sound kit (fc507b3): tracks 9-12 (ORGAN, MALLETS, TEXTURE, MIDI on 12), patterns
  A1-D16 (PRESETS), HOME + OCT- the SOLO page, a KIT's SIZE 22 (SEL's third bank: both kit slots; HOME + OCT+ again
  its sounds 12-22).
- This one: the picklists stay up 1.5 s after the last detent (they vanished in under 0.2 s before), and **browse,
  then confirm** for the big changes: the ENGINE (GLO TRACK K3, or SEL + PRESETS on the track itself; on a KIT track
  turn back past the first kit to ENGINE...) and an insert's TYPE only move a cursor until SEL, the page's button or
  a white key confirms (another knob, another button or 4 s untouched cancels). docs/FIRST-PLAY.md § More engines.

**Projects migrate:** a project saved under 0.2.2 or older loads (version 10 now) with tracks 9-12 added empty and
patterns 17-64 empty; the flash layout is unchanged, so projects, kits and settings stay. Sound presets saved under
0.2.2 are not carried over (a sound inside a saved project stays). Everything below about 0.2.2 and 0.2.1 still holds.

0.2.2 is 0.2.1 with: SWEEP LP / HP as LP / HP FILTER (CUTOFF RESO DRIVE MIX, a DJ's filter), HALF TIME and DOUBLE
TIME on 8ths from the beat (no SIZE), VOWEL by hand (VOWEL RESO SHIFT MIX); step-entering punch-ins (FX layer +
SEQ: the step-FX lane editor); KEYS SCALE (GLO PERFORM K4: the white keys play the scale in order). Projects move to
version 9 and patterns to version 4 (those five punch-ins' values start at their defaults; recorded entries are
carried over).

0.2.1 is 0.2.0 with the CPU meter and governor calibrated on 0.2.0's device bench (every engine, every drum model,
all 32 punch-ins, every insert: no placeholder costs left). New since 0.1.7:

- The KIT's three newer drum families (ANALOG, FM DRUM, MODAL) and the factory kits CIRCUIT, FM BITS, MODAL, MIXTAPE.
- SAT's fix: anti-aliased, no metallic ring on a driven kick, no DC staircase.
- Track PITCH / FINE (SEL's TUNE bank on every engine), the LFO DEST as a grouped picklist, LFOs and locks kept by
  name on an engine or insert change.
- The live arp's re-strike fix; the ARP page is live-only.
- Punch-ins: the latch (FX held over 2 s), 4 knobs each (K1-K4), page 2 (OCT+ / OCT-: SCRATCH .. DOUBLE TIME).
- Six new inserts: PHASER, GATE / TREM, FUZZ / FOLD, SAMPLER, TRANSIENT, RING MOD.

Projects move to version 8 and patterns to version 3; older ones are carried over. It keeps 0.1.6's flash layout:
projects, presets and settings stay. After installing, `tools/device_bench.sh` (stopped) and
`tools/calibrate.py build/device_bench.txt` recalibrate.

**Coming from 0.1.5 or older: 0.1.6 moved the project area** (a bigger app slot, 4 project slots instead of 8):
**projects saved under 0.1.5 or older are erased at the first start** (presets and settings are kept). 0.1.5 has no
backup, so note down anything you want to keep before installing. From 0.1.6 on, `tools/export_project.sh
--backup-only` keeps projects on the computer and `--restore` puts them back (docs/FIRST-PLAY.md § Export and backup).

## 1. Before you start

- A USB data cable (not a charge-only one) straight into the Mac, no hub.
- The FM-1 charged, or on USB power the whole time. Don't switch it off or pull the cable while it installs.
- For the command line only: Python 3 with the MIDI modules, once:

  ```sh
  python3 -m venv ~/fm1-venv
  ~/fm1-venv/bin/pip install mido python-rtmidi
  ```

  `tools/export_project.sh` (backup, export, restore) uses `~/fm1-venv/bin/python` by itself when it is there
  (`PY=...` another); rendering a backup with `--file` needs no MIDI modules. The renderer is C, built by
  `./build.sh --host` (the export builds it when it is missing: Xcode's command-line tools' `cc`). The export's own
  test (`tests/export/test_export.sh`, part of `tools/test.sh`) needs `python3` with numpy.

### Keep the stock firmware

The FM-1 has no way to read its firmware back out over USB, so "back up the stock firmware" means "keep M-VAVE's
package file". Download it now and keep it next to `dist/`:

- M-VAVE's FM-1 firmware (V16):
  <https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc>
- V15, if that link has moved on: the Internet Archive's copy,
  <https://web.archive.org/web/20261009203224id_/https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc>

`fm1-base/bsp/tools/fm1_rescue.sh` checks these two files by SHA-256 (V15 `db1642b2...`, V16 `d017fb65...`) and
finds them in `~/Downloads` or on the Desktop, so keeping them there helps later.

Sounds you saved under the stock firmware may not survive: r10.groove keeps its projects and presets in the
FM-1's data area. If they matter, note them down first.

## 2. Install

**With the web installer (the easy path, Chrome or Edge):**

```sh
cd "r10.groove"
tools/flash_web.sh
```

1. It builds the installer page for the newest `dist/r10.groove-*.fwsc` into `build/site/` (or give it a package:
   `tools/flash_web.sh dist/r10.groove-0.2.3.fwsc`).
2. It serves the page on this computer only (`http://127.0.0.1:8765/install/`, or the next free port) and opens
   it in Chrome.
3. Plug the FM-1 in by USB and press Install. Allow MIDI when the browser asks.
4. Wait until the page says Done. Then press Ctrl-C in the terminal to stop the server.

Coming from the stock firmware, leave it running as it is: the page switches the FM-1 to update mode itself. The
page also offers m-bootloader and has the way back to the stock firmware. Nothing is put online. Later the same
page goes on <https://r10makesbeats.github.io/r10.groove/install/>.

**With the command line (the fallback):**

```sh
cd "r10.groove"
~/fm1-venv/bin/python fm1-base/tools/fm1_install.py dist/r10.groove-0.2.3.fwsc
```

It finds the FM-1 by itself (`--port NAME` picks one), asks before it writes (`--yes` skips the question), installs,
waits for the restart and checks the identity. Exit code 0 is done. `fm1_install.py --info` only reads what the
FM-1 is running. It works from M-VAVE's firmware and from any fm1-base or Felucca firmware; over M-VAVE's "Open"
firmware it refuses and asks for the stock firmware first (section 5, then this). If it says it can't
find the FM-1, or the FM-1 does not answer, put it in update mode (below) and run the same command again: an
install that was cut off finishes the same way.

## 3. After the install

The FM-1 restarts into r10.groove with the project its slot holds (0.2.14: an empty one when nothing is saved: tap
some steps in first): press PLAY. Then, with the FM-1 still on USB:

```sh
PY=~/fm1-venv/bin/python tools/device_smoke.sh
```

It plays the project in the machine (load one worth hearing first: an empty one proves little), flips the mutes of
tracks 4-7, holds a punch-in, stops, puts the mutes back, and saves what the FM-1 says to
`build/device_smoke.txt`. Look for `groove cores 2` (both cores running), `xruns 0` and `redo 0`, and no new crash.
The header shows `CPU a/b%` (first core measured, second core's job) and `EST` (the estimate); `XR1`.. in red
means the audio ran out of time (underruns since power-on): tell the next session which pattern did it.

`groove cores 1` means the second core is off: `gave_up` says why (1 misread memory, 2 a job late, 3 barred after
an earlier failure, 4 faulted, 5 did not answer at start). Some FM-1s misread memory on the second core; on those
r10.groove runs on one core until it is switched off (the meter's CPU is then one number, and busy patterns shed
release tails sooner). Power off and on to try two cores again.

To play it from the computer and watch it at the same time, `tools/remote_web.sh` opens the remote in Chrome: the
panel under the mouse and keyboard, what the screen says, the log with CPU, EST and underruns polled live, the crash
history and the stats ([REMOTE.md](REMOTE.md)).

From 0.1.4, the device's own numbers (REMOTE.md § The app's frames):

```sh
PY=~/fm1-venv/bin/python tools/device_telemetry.sh 60    # a line a second for 60 s: CPU, estimate, correction, per track
PY=~/fm1-venv/bin/python tools/device_bench.sh           # stopped only: ~6.5 min, silent; build/device_bench.txt
                                                         # (--core2: the engines on the second core too, opt-in)
tools/device_bench.sh --only live,livex                  # 0.2.9: the project in RAM as it plays, 10 s governed and
                                                         # 10 s as written (about 25 s); --load N: slot N first
```

(From 0.2.9 both scripts use `~/fm1-venv/bin/python` by themselves when it exists; `PY=...` picks another.)

The bench refuses unless the FM-1 is stopped (it never stops it: press PLAY to stop first) and the FM-1 ignores its
panel until it ends (BENCH (SILENT) on the screen). Its table puts each measured row beside the governor's figure.

## 4. When something goes wrong

- **It shows "RESTARTED AFTER A CRASH"**, or a crash happened: `~/fm1-venv/bin/python fm1-base/tools/fm1_remote.py
  crashes --elf app/build/r10.groove.elf` prints the crash history (it survives power-offs), and
  `fm1_remote.py log` the last crash with the supplies and r10.groove's own lines. Keep both for the next session.
- **"SAFE START / SAVED NOT LOADED"**: the previous start crashed or hung, so this start played an empty project
  and left your saved one alone. If it happens again after loading that project (HOME + SAVE, LOAD), clear its slot
  (HOME + SAVE, K2 to CLEAR, SAVE).
- **Safe mode** (after two failed starts in a row the FM-1 shows "r10.groove SAFE MODE"): no sound, USB on. Press
  PLAY to try again, or REC for update mode, then install again (section 2), this package or another.
- **Update mode by hand**: hold **REC** while you switch the FM-1 on. The screen stays dark or shows the update
  mode; any installer can write the FM-1 from there (run `fm1_install.py` as above).
- **It won't start at all, even into safe mode**: the rescue script puts M-VAVE's firmware back through the chip's
  own update mode (macOS):

  ```sh
  bash fm1-base/bsp/tools/fm1_rescue.sh
  ```

  Follow what it prints (it asks you to hold REC while switching on if the FM-1 still starts). It needs Apple's
  command line tools and downloads JieLi's flash loader the first time.

## 5. Back to the stock firmware

Install M-VAVE's package the same way:

```sh
~/fm1-venv/bin/python fm1-base/tools/fm1_install.py ~/Downloads/FM-1.fwsc
```

(or M-VAVE's own updater, or the rescue script above). M-VAVE's loader rewrites the whole flash from the boot head
up, so the FM-1 is stock again afterwards; r10.groove's projects are gone with it.
