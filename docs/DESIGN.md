# r10.groove: design

r10.groove is an open-source (GPL-3.0) hip-hop groovebox firmware for the M-VAVE FM-1 pocket synth. This file is the
product's design reference: every later slice builds from it. A decision changes here first, then in the code.

Status: slice 1 of 7 (scaffold, test harness, this document). What each slice delivers is in § Build order.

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
| CPU | 2 cores, JieLi AC791N at 360 MHz (396 opt-in) | one render job per block may go to core 2 (slice 7) |
| Render budget | 256 frames at 44,117.6 Hz = 5.80 ms a block | over 90 % calls `app_overload`; no underrun detection |
| SRAM | ~511 KB total, no PSRAM | fm1-base's fixed layout: 32 KB RAM code, 96 KB .data/.bss, 336 KB pool |
| Bluetooth (own stack, MIDI only) | about +41-46 KB flash, +10 KB RAM, +1 KB pool | measured by fm1-base on the template |
| Flash | 1 MB part (UC25HQ80, JEDEC 0xB36014, or 0x856014) | app slot 581 KB, up to 823 KB with `app_end = 0xCE000` |
| Flash writes | an erase silences audio 8-17 ms | save only while stopped |
| Screen | 240 x 240 RGB565 over SPI | a full push ~77 ms; draw changed strips only; canvas 240 x 144 px max per blit |
| Audio format | stereo interleaved int32 holding 24-bit samples | full scale +-8,388,607 |
| Controls | 7 detented endless encoders (no push), MASTER pot, 14 buttons, 27 keys | velocity and pressure from `lib/touch.h` |

Working allocations (targets for later slices, to be measured on device and updated here):

| Item | Target RAM | Where |
| --- | --- | --- |
| Project (16 patterns x 8 tracks x 64 steps + kit sub-sequences + lock pool) | <= 48 KB | pool |
| Voice pool (24 voices, state + per-track filters / envs / LFOs) | <= 24 KB | .bss |
| Delay send (stereo, reduced rate when long) | <= 96 KB | pool |
| Reverb send | <= 48 KB | pool |
| Track render buffers (8 x 256 float, + per-core scratch) | 8 KB + 2 KB | pool |
| Canvas | 69 KB (240 x 144 x 2) | pool (fm1-base) |

## Tracks

- 8 tracks. Each track plays an internal engine or sends MIDI out (USB + BLE) on its own channel.
- The TRS jack is MIDI in only (the FM-1 has no MIDI out jack).
- The default project has track 1 = KIT.

## Sequencer

- Up to 64 steps per track, with its own length (1-64) per track: odd lengths and polymeter work.
- 16 patterns per project. Live chaining: the next pattern is queued and starts at the end of the current one. No
  song mode.
- Pattern double: duplicates the content to 2x the length (64 at most).
- Mutes and solo.
- P-locks on every parameter (engine, filter, envelopes, LFOs, FX sends and inserts, mixer), stored as a sparse lock
  pool (step, param, value entries shared by the pattern), not a full per-step parameter copy.
- Swing: global and per track. Micro-timing per step: a nudge in 1/24ths of a step, up to half a step either way.
- Probability (%) per step, and conditions: A:B cycles, FILL / NOT FILL, FIRST / NOT FIRST, PRE / NOT PRE.
- Ratchets 1-8 per step, with a velocity ramp.
- A chord per step (up to 4 notes) and an arp per step (mode, rate).
- Per step: accent, velocity, note length.
- Live record (REC), quantize on or off. Knob moves while recording are written as p-locks.
- Tap tempo; copy / paste of steps and patterns; one level of undo; in-key mode for melodic tracks.
- Timing: the transport counts 16ths in samples inside the render and reports every step boundary as a frame offset
  in the block (`app/src/seq/transport.c`), so triggers, swing and micro-timing land on exact frames. Tempo changes
  keep the phase of the step in progress.

## Kit track

- One engine type is KIT. A kit holds 11 sounds, one per black key.
- Each sound has its own sub-sequence with its own steps and p-locks. Select a sound with its black key; the 16
  white keys then show and edit that sound's steps.
- Every kit sound picks its drum model from a menu: kick, snare, clap, closed hat, open hat, shaker, low tom, mid tom,
  high tom, conga, bongo, cowbell, clave, rim, tambourine, timbale, guiro, cabasa, triangle, woodblock, snap.
- Each model has about 8 parameters.
- Wide ranges: every knob is audible across its whole range; only instability or runaway level is blocked.
- Written new for r10.groove: none of r10's existing drum engines are ported.

## Voices

- A shared voice pool of about 24 voices.
- Drum voices are cheap. Heavy engines are capped per track (4-6 voices).
- Stealing: the oldest released voice first, then the oldest.
- A CPU meter is always visible (the header's CPU readout, `plat_cpu_pct`).

## Per-track voice chain

- Engine, then a state-variable filter (LP / BP / HP) with its own ADSR and a +- amount, then an amp ADSR.
- 3 LFOs per track: sine, triangle, saw, square, S&H, smooth random; free or tempo-synced; depth; any destination
  parameter; free, retrig or one-shot.
- Envelope and LFO feel match a modern wavetable-synth reference: exponential-feel curves, snappy attacks.

## Engines

| Engine | What it is |
| --- | --- |
| KIT | 11 drum sounds, one per black key (above) |
| BASS | a string bass model built from scratch that can sound like a bass guitar: finger / pick / slap, pluck position, pickup tone, palm mute, subtle fret noise |
| VA | 2 oscillators |
| FM2 | 2-operator FM |
| STRINGS | bowed and plucked |
| BRASS | trumpet, horn, trombone |
| KEYS | tine and reed electric pianos, and a clav-like keys |
| MIDI | no sound: the track's notes go out over USB and BLE MIDI on its channel |

- Modelled instruments play like pros only: the controls map into the clean region, with no reachable harsh or
  poor-technique state. Dirt comes only from FX.
- Engine ids are stored in projects (`app/src/engines/engine.h`): append only, never renumber.

## FX

- Per track: 2 insert slots, each one of SAT, CLIP, COMP, CHORUS, EQ3, DJ FILTER, CRUSH (bit / rate), TAPE (wow,
  flutter, saturation), VINYL (crackle, wear), DUCK (sidechain from any track or kit sound).
- 2 send buses: DELAY (tempo-synced, ping-pong, filtered feedback; may run at a reduced rate to save RAM) and REVERB.
  Delay and reverb are sends only, because of RAM.
- Master: 2 free insert slots, then a fixed EQ, COMP (glue) and LIMITER (always last).
- FX are characterful, for hip-hop loop design. Saturation is never baked in: it is always a mix-in.
- FX ids are stored in projects (`app/src/fx/fx.h`): append only.

## Punch-in and step FX

- About 16 momentary FX on the white keys while FX is held: stutter / repeat 1/4 to 1/32, tape stop, filter sweep
  LP and HP, bitcrush, vinyl brake, gate chop, pitch drop, echo freeze, and so on.
- The target is MASTER by default, or a chosen track.
- With REC on they are written to a per-pattern step-FX lane.

## Mixer

- Per track: volume, pan, send A / B, mute / solo.
- The MASTER pot is the master volume.

## Controls

The panel: 7 detented endless encoders without push (SELECT, ALGORITHM, PRESETS, K1-K4), MASTER (a pot), 14 buttons
(FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+), 27 keys F3..G5 (16 white + 11 black) with velocity
from `touch.h`.

- White keys = steps 1-16; OCT- / OCT+ page through steps 1-64.
- SEQ toggles the keys between step entry and playing notes.
- On KIT tracks the black keys select the sound.
- ALGORITHM = track, PRESETS = pattern, SELECT = page. K1-K4 edit the 4 values shown in the bottom strip.
- Pages: SEL = sound / engine, ENV, LFO, FX, GLO = mixer / master, EDIT = step options, ARP = chord / arp.
- Hold a step + turn a knob = p-lock. Hold SAVE + turn = clear that lock.
- Hold FX = punch-in FX on the keys.
- Hold HOME = the shift layer: mutes on the keys, pattern pick, tempo / tap, copy / paste, undo.
- LEDs show the steps, the playhead, mutes and the selected sound.
- PLAY starts and stops. Slice 1: K1 = tempo, K2 = test click level, SAVE (stopped only).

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
  - The brand's faint scanlines are left out on the device: the panel is small and they would cost text contrast.
- WCAG AA: 4.5:1 for text, 3:1 for large text, outlines and dimmed text, measured on the RGB565 colours against the
  lightest background band (`tests/unit/test_theme.c` holds every pair; a new pair on screen adds a line there).
- More than 3 choices: a grouped picklist. Numbers: turn to change.
- One control per parameter. Displays show live values (what is heard, not a canned pattern).
- Redraw only changed strips: a full-screen push is about 77 ms over SPI. The screen is 4 strips (header 24 rows,
  main 120, steps 48, knobs 48), each redrawn only when its content changed (`app/src/ui/screen.c`).
- The screen reader (fm1-reader): every message goes through `app_say`; the words file is `app/words.tsv`.

## Storage

- Projects (patterns, sounds, mixer), sound presets per engine, kit presets, factory kits and presets.
- Records follow the settings pattern (`app/src/store/settings.c`): a magic + version, a validate step that rejects
  anything out of range, defaults when it fails.
- Save only while stopped: a flash erase silences the audio for 8-17 ms. SAVE while playing says STOP FIRST.
- Never write flash below 0x4000 (the boot area); keep the update entry and safe mode intact.

## Render

The render is designed to split across the two cores in slice 7:

1. Block start: apply the main loop's requests (tempo, play / stop, p-lock edits from the UI).
2. The sequencer advances and posts note events with frame offsets.
3. Voices render per track into that track's float buffer, chunked at the event offsets.
4. Track inserts, then sends, then the master chain (inserts, EQ, glue COMP, LIMITER last), then MASTER gain and the
   24-bit conversion.

Step 3 is the split point: one job per block for core 2 (half of the tracks into their own buffers), the other half
on core 1, `plat_cpu2_wait`, then steps 4 on core 1. Every job must also run on core 1 alone (`cpu2_fallback`):
some units misread memory on core 2. Nothing in steps 1-2 may be touched by core 2.

## Branding

- The firmware's name is r10.groove (on screen in lower case, its one exception to upper-case labels).
- No instrument or product brand names anywhere: code, comments, tests, docs, UI copy. No drum-machine model
  numbers, no electric-piano or synth brand names: describe sounds generically. Naming the target hardware (FM-1) and
  crediting open-source dependencies is fine.

## Licence

GPL-3.0-only (fm1.toml `licence`). fm1-base and felucca-bsp stay MPL-2.0 file by file (NOTICE). Bluetooth runs on
fm1-base's own stack (`ble_stack = "own"`): JieLi's closed BLE / WiFi libraries and fm1_open's `libfm1_engine.a` are
never linked. Felucca (GPL-3.0) and Felucca-Engines (MIT) code may be borrowed with attribution; check fm1-x0x's and
bb1-firmware's licences before borrowing from them.

## Build order

| Slice | Delivers (proposed order; adjust as slices land) |
| --- | --- |
| 1 | Scaffold on fm1-base, transport + test click, placeholder screen, test harness, this document |
| 2 | Sequencer core: patterns, per-track length, steps on the keys, the step page, the KIT engine's first models |
| 3 | The whole KIT (21 models), voice pool, filter, envelopes, LFOs |
| 4 | BASS, VA, FM2, STRINGS, BRASS, KEYS |
| 5 | P-locks, conditions, ratchets, chords / arp, live record, MIDI tracks |
| 6 | FX (inserts, sends, master), punch-in / step FX, mixer, storage (projects, presets, factory content) |
| 7 | Second core, CPU tuning on the device, polish |
