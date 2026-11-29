# r10.groove: design

r10.groove is an open-source (GPL-3.0) hip-hop groovebox firmware for the M-VAVE FM-1 pocket synth. This file is the
product's design reference: every later slice builds from it. A decision changes here first, then in the code.

Status: slice 2 of 7 (the whole sequencer on test voices, the parameter registry, the control map). What each slice
delivers is in § Build order.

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

### RAM and flash

Measured by the slice-2 device build (`./build.sh`, `app/build/sizes.json`): image 160,712 B of the 581,564 B app
slot; .data + .bss 40,908 B of 96 KB; pool 166,164 B of 336 KB (the canvas 69 KB + slice 2's 97 KB below).

| Item | RAM | Where | Notes |
| --- | --- | --- | --- |
| Canvas | 69 KB (240 x 144 x 2) | pool (fm1-base) | |
| Project (`project_t`): tracks, kit sounds, settings, the bank | 27.2 KB | pool | the bank is 24 KB of it |
| Two unpacked patterns (`pattern_t` x 2: playing + queued) | 2 x 18,980 B = 37.1 KB | pool | see below |
| Undo + clipboard (a packed pattern each) | 2 x 8 KB | pool | |
| Core (`core_t`): seq event queue, live locks, 48 test voices, scratch | 15.3 KB | pool | the voices go to slice 3's pool |
| Nav, the render's two float buffers | 0.4 KB + 2 KB | .bss | |
| Voice pool (24 voices, state + per-track filters / envs / LFOs), slice 3 | <= 24 KB | .bss | target |
| Delay send (stereo, reduced rate when long), slice 6 | <= 96 KB | pool | target |
| Reverb send, slice 6 | <= 48 KB | pool | target |
| Track render buffers (8 x 256 float, + per-core scratch), slice 3 / 7 | 8 KB + 2 KB | pool | target |

Pool total with every target: 69 + 97 + 96 + 48 + 10 = 320 KB of 336 KB. The project is bigger than slice 1's
48 KB guess because all 16 patterns can't live unpacked in RAM: one unpacked pattern is 18,980 B (8 melodic lanes of
64 steps x 8 B + 4 chord notes, 22 kit lanes x 64 x 8 B, a 384-entry lock pool x 4 B), so 16 would be 297 KB. So only
the playing and the queued pattern are unpacked; the other 14 live packed in the project's bank (only the steps that
differ from the default, plus the locks: an empty pattern packs to 44 B, a busy one (11 kit lanes, 5 melodic
tracks of 16 steps, 50 locks) to about 2 KB). The bank holds 24 KB: a typical project fits with room; a project of
16 very dense patterns does not, and a pattern change that cannot be packed back says MEMORY FULL.

Flash (slice 6): a project saves as the `project_t` record (27.2 KB at most: the bank is already packed). The app
image uses 160,712 B of its 581,564 B slot, so the slot's unused end (or `app_end` moved down from its 823 KB max)
and the store objects leave room for several projects; slice 6 picks where and measures.

## Tracks

- 8 tracks. Each track plays an internal engine (OUT = INT) or sends MIDI out (USB + BLE) on its own channel
  (OUT = MIDI, CHAN 1-16); the MIDI engine is MIDI out by definition. A MIDI track sends its notes and velocities,
  and for a p-locked parameter with a CC in its definition (VOL 7, PAN 10, SEND A 91, SEND B 93, TONE 74, ...) the CC
  just before the note. A KIT on MIDI sends each sound's General MIDI percussion note (its model's).
- The TRS jack is MIDI in only (the FM-1 has no MIDI out jack).
- The default project: 1 KIT, 2 BASS, 3 KEYS, 4 VA, 5 FM2, 6 STRINGS, 7 BRASS, 8 MIDI (channel 8), with a
  boom-bap starter beat on the kit in pattern 1 (so PLAY sounds at once).
- Until slice 3, every INTERNAL track plays the test voice (`engines/testvoice.c`): a sine blip at the note's pitch
  and the velocity's level; kit sounds blip at their model's pitch (the hats and shakers noise). It sits behind the
  engine contract (`engines/engine.h`: note_on with a parameter getter that applies locks, note_off, render), so
  slice 3 swaps real engines in at `engine_ops()` without touching the sequencer.

## Parameters

Every sound parameter is addressed by a one-byte id (`app/src/seq/params.h`): p-locks, LFO destinations, MIDI CCs
and the knobs name parameters by id only, so the sequencer never knows what one does.

| Ids | Group | Table chosen by |
| --- | --- | --- |
| 0-15 | ENGINE | the track's engine |
| 16-23, 24-31, 32-39 | FILTER, FILTER ENV, AMP ENV | one table each |
| 40-47, 48-55, 56-63 | LFO 1, 2, 3 | one table each |
| 64-71, 72-79 | INSERT 1, 2 | the slot's FX type (its first id) |
| 80-87 | MIXER: VOL PAN SEND A SEND B (+4 spare) | one table |
| 88-111 | TRACK: spare for later per-track parameters | one table |
| 112-119 | DRUM: a kit sound's model parameters (8) | the sound's drum model |
| 120-127 | KIT: MODEL LEVEL PAN SEND A SEND B (+3 spare) | one table |

Ids 0-111 are a track's (`track_t.p`), 112-127 each kit sound's own (`ksound_t.p`). A definition (`param_def_t`)
holds the name (6 characters), the raw range and default (within -8192..8191: a lock keeps 14 bits), how it shows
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
- 16 patterns per project. Live chaining: the next pattern is queued and starts at the end of the current one (the
  pattern's end: every `longest track length` steps). No song mode. While stopped a pick is at once. Without a queue
  the tracks run on freely (polymeter keeps evolving).
- Pattern double: duplicates the content to 2x the length (64 at most).
- Mutes and solo.
- P-locks on every parameter (engine, filter, envelopes, LFOs, FX sends and inserts, mixer), stored as a sparse lock
  pool (step, param, value entries shared by the pattern), not a full per-step parameter copy.
- Swing: global (50-75 %) and per track (GLB: the global, or its own 50-75 %), on the off-beat 16ths of the
  global grid (so an odd-length track keeps the groove's swing). Micro-timing per step: a nudge in 1/24ths of a
  step, up to half a step either way.
- Probability (%) per step, and conditions: A:B cycles (B 2-8), FILL / NOT FILL, FIRST / NOT FIRST, PRE / NOT PRE.
  A step with both plays when both pass. PRE / NOT PRE read the last judged result on the same lane (a step with a
  probability or another condition); they are not judged themselves. The dice are a xorshift seeded from the
  project at every start, so a run repeats exactly. FILL is a latch (HOME + black 8).
- Ratchets 1-8 per step, evenly in the step, with a velocity ramp (-100..+100 %: the last hit's velocity relative to
  the first; each hit 3/4 of its slot at most).
- A chord per step (up to 4 notes) and an arp per step (mode UP DOWN UPDOWN RANDOM ORDER, rate 1 2 3 4 6 8 notes a
  step) that plays the chord's notes in turn for the step's length. An arp step ignores the ratchet.
- Per step: accent (+20 velocity on MIDI, louder on the voices), velocity, note length (1/8 step to 16 steps).
- P-locks apply from their trig until the lane's next trig. On a KIT track a lock lives on the sound's lane, so a
  lock of a track parameter (VOL, a filter) acts on that sound's voices only.
- Live record (REC), quantize on or off (GLOBAL QUANT): a played note lands on the nearest step of the track playing
  (off: with its micro-timing); notes on the same step in one pass build a chord; the note's held time is its
  length. Knob moves on a parameter page while recording are written as p-locks on the step playing. MIDI notes in
  record the same way.
- Tap tempo; copy / paste of a step, a page (all of a track's lanes) or a pattern; one level of undo (the last edit
  gesture of the pattern: a tap, a knob turn while steps are held, a paste, a double, a clear; sound edits are not
  undone); pattern double (every track up to 32 steps doubles, longer ones stay).
- In-key mode for melodic tracks: a scale (MAJOR MINOR DORIAN PHRYGIAN MIXOLYDIAN HARMONIC MINOR, minor and major
  pentatonic, BLUES) and a root per project. The keys snap to the scale (a key between two scale notes plays the
  lower); the NOTE knobs move along the scale. MIDI in is not snapped.
- MIDI clock (GLOBAL CLOCK): INT runs on its own and, with CLK OUT on, sends clock (24 ppqn), start and stop to USB
  and BLE; EXT follows clock in from USB, BLE or the TRS jack (start, stop, continue; a step every 6 clocks, the
  tempo measured from them; PLAY waits for the clock). MIDI notes in (any channel) play the selected track.
- Timing: the sequencer (`app/src/seq/seq.c`) processes each grid step half a step ahead (micro-timing can pull a
  trig that early) and queues its events (notes, note-offs at their lengths, ratchet hits, arp notes, locks, clock
  ticks) at absolute frames; each render block hands out the ones inside it with their frame offsets, and the voices
  render up to each event's frame. Tempo changes keep the phase of the step in progress.
- Timing: the transport counts 16ths in samples inside the render and reports every step boundary as a frame offset
  in the block (`app/src/seq/transport.c`), so triggers, swing and micro-timing land on exact frames. Tempo changes
  keep the phase of the step in progress.

## Kit track

- One engine type is KIT. A kit holds 11 sounds, one per black key. At most 2 tracks are KITs (`GROOVE_KIT_SLOTS`):
  each pattern holds 2 x 11 kit lanes, and a third kit's lanes would cost 5.6 KB per unpacked pattern. A track that
  becomes a KIT takes a free kit slot (else 2 KITS MAX); its sounds and lanes stay with the slot.
- Each sound has its own sub-sequence (a lane) with its own steps and p-locks, sharing the track's length. Select a
  sound with its black key; the 16 white keys then show and edit that sound's steps. (Per-lane length would be cheap:
  a byte per lane and a modulo in the render; left out to keep one length per track on the screen and the keys.)
- Every kit sound picks its drum model from a menu: kick, snare, clap, closed hat, open hat, shaker, low tom, mid tom,
  high tom, conga, bongo, cowbell, clave, rim, tambourine, timbale, guiro, cabasa, triangle, woodblock, snap.
- Each model has about 8 parameters (ids 112-119), plus the sound's own MODEL, LEVEL, PAN, SEND A, SEND B.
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

The control map is a state machine apart from the hardware (`app/src/ctl/nav.c`), unit-tested like hands on the
panel.

- White keys = steps 1-16 of the page (SEQ lit: step entry); OCT- / OCT+ page through steps 1-64 within the
  track's length. A tap toggles a trig (at the key's velocity); a held step takes knob turns (below).
- SEQ toggles the keys between step entry and playing notes. In play mode OCT- / OCT+ shift the octave (+-3), a
  melodic track's 27 keys are notes from F3, and a KIT's black keys (and white keys 1-11) play its sounds.
- On KIT tracks the black keys select the sound (in play mode they also play it).
- ALGORITHM = track, PRESETS = pattern (queued while playing), SELECT = the page's bank of 4 values. K1-K4 edit the
  4 values shown in the bottom strip. A page button again steps to its next bank.
- Pages (banks of 4): SEL = the engine's parameters (a KIT: the selected sound's 8 model parameters, then MODEL
  LEVEL PAN, then SEND A B); ENV = FILTER, FILTER ENV, AMP ENV (6 banks); LFO = LFO 1-3 (6); FX = INSERT 1-2 (4);
  GLO = MIX (VOL PAN SEND A SEND B), TRACK (LEN SWING ENGINE OUT), MIDI (CHAN QUANT CLOCK CLK OUT), GLOBAL (BPM
  SWING SCALE ROOT); EDIT = step options (VEL LEN MICRO PROB, COND RATCH RAMP ACCENT); ARP = chord / arp (NOTE 1-4,
  ARP RATE; melodic tracks). EDIT and ARP act on the held steps, else on the selected step (the last one touched).
  A slot with nothing registered shows "--".
- Hold a step (or several) + turn a knob on a parameter page = p-lock (the step gets a trig if it had none; the knob
  strip shows the lock in glow). Hold SAVE + turn = clear that lock (on the held steps; without a held step, on the
  whole lane). A tap of SAVE (no turn) saves, stopped only.
- Hold FX = punch-in FX on the keys (slice 6; a tap is the FX page).
- Hold HOME = the shift layer: white 1-8 mute tracks 1-8, white 9-16 solo them; black 1 TAP tempo, 2 COPY (a held
  step, else the page), 3 COPY PATTERN, 4 PASTE, 5 UNDO, 6 DOUBLE, 7 CLEAR TRACK, 8 FILL (latch); K1 BPM, K2 SWING,
  K3 PATTERN, K4 the track's LEN.
- LEDs: the page's trigs dim, the playhead and held steps bright, steps past the length dark; the selected kit
  sound bright and the sounds with trigs on the page dim; the page's button; OCT- / OCT+ when there is a page or an
  octave that way; PLAY, REC, SEQ, HOME while held, SAVE while the tempo is unsaved. In the HOME layer: unmuted tracks
  bright, muted dim, solos bright, the function keys dim, FILL bright when on.
- PLAY starts and stops (EXT clock: the clock does). REC arms live record.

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
- The model is plain POD, versioned for this: `project_t` (magic "1GRP", version 1, `project_valid`) holds the
  tracks, kit sounds, settings and the bank; each bank entry is a packed pattern ('G' 'P', version 1, its size;
  `pattern_pack` / `pattern_unpack`, which refuses anything out of range or out of order). Before a save the playing
  pattern is packed back into the bank (`core_commit`). Slice 2 saves only the tempo (the settings record).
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
| 2 | The whole sequencer (patterns, lengths, swing, micro-timing, conditions, probability, ratchets, chords, arps, p-locks, chaining, mutes / solo, live record, copy / paste / undo / double, in-key, MIDI out and clock), the parameter registry, the control map, test voices |
| 3 | The whole KIT (21 models), voice pool, filter, envelopes, LFOs |
| 4 | BASS, VA, FM2, STRINGS, BRASS, KEYS |
| 5 | LFO destinations and modulation, MIDI polish (clock out from the tick, CC in), sequencer extras found in use |
| 6 | FX (inserts, sends, master), punch-in / step FX, mixer, storage (projects, presets, factory content) |
| 7 | Second core, CPU tuning on the device, polish |
