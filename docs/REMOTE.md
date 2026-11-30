<!-- SPDX-License-Identifier: GPL-3.0-only
     Copyright (C) 2026 r10makesbeats -->
# The remote page

A page on this computer that plays a connected FM-1 running r10.groove over USB (Web MIDI, SysEx) and shows what it
answers: the panel under the mouse and the computer keyboard, the screen in words, the log, the crash history and the
debug stats, with a live CPU readout. Later firmware adds device telemetry, the screen mirrored and an on-device bench
(§ Proposed).

    tools/remote_web.sh            # serves it on 127.0.0.1:8770 (or the next free port), opens Chrome (else Edge)
    NO_OPEN=1 tools/remote_web.sh  # serve only; PORT=NNNN picks the port; Ctrl-C stops it

Plug the FM-1 in by USB (a data cable, no hub), switch it on, press **CONNECT** and allow MIDI with SysEx when Chrome
asks (once: after that the page connects by itself). Nothing leaves the computer. The script copies `web/remote/` and
fm1-base's `web/fm1panel.js` (the panel drawing) and `web/fm1ports.js` (the port search) into `build/remote_web/`.

## Using it

- **Finding the FM-1.** The page sends the screen reader's HELLO to every MIDI port three times (fm1-base's own way,
  `fm1ports.js`: other gear ignores it) and takes the port that answers with r10.groove's name; the header shows the
  name and version it gave. A port named like an FM-1 that does not answer is taken too, with a warning (the stock
  firmware, or update mode). Unplug and plug in again: the page finds it again by itself. The **Port** list picks one by
  hand (kept for next time).
- **Buttons and keys.** Pointer down presses, up releases (a drag off the button still releases it). **Shift-click**,
  or any click with **LATCH** on, holds a button or key until clicked again (an outline shows it): latch HOME, then
  click keys, for HOME + key; latch FX for the punch-ins. **RELEASE ALL** (or Esc) lets everything go and gives MASTER
  back to the pot.
- **Knobs.** Mouse wheel or drag up / down on SELECT, PRESETS, ALGORITHM, KNOB 1-4: a detent a wheel notch or 6 px of
  drag (up and wheel up turn clockwise). **MASTER** is the slider (or the MASTER knob); **POT** gives it back to the
  FM-1's own pot.
- **Computer keyboard** (ignored while typing in the script box; Cmd / Ctrl shortcuts pass through):

  | Keys | FM-1 |
  | --- | --- |
  | `Z X C V B N M , . /` | white keys F3 .. A4 |
  | `S D F H J L ;` | black keys F#3 G#3 A#3 C#4 D#4 F#4 G#4 |
  | `Q W E R T Y U I O` | white keys F4 .. G5 (F4-A4 on both rows) |
  | `2 3 4 6 7 9` | black keys F#4 G#4 A#4 C#5 D#5 F#5 |
  | `Space` / `Enter` / `Tab` / `` ` `` | PLAY / REC / HOME / FX, held while the key is held |
  | `-` / `=` | OCT- / OCT+ |
  | `Esc` | release all |

- **Script.** One line of `fm1_remote.py`'s commands (`press`, `release`, `tap`, `key K down|up`, `tapkey`, `turn ENC
  N`, `master N|pot`, `wait MS`, `listen`, `screen`, `log`, `crashes [--clear]`, `stats [--clear]`, `release-all`),
  run with the same bytes and the same pauses: `press HOME tapkey 6 tapkey 7 release HOME wait 500 screen`.
- **SCREEN pane.** LISTEN (on from the start) keeps the screen reader's channel open (a HELLO every 2 s): everything the
  FM-1 says is printed, and the last message shows in the drawn screen. **SCREEN** asks for the whole screen in words.
- **LOG pane.** **LOG** prints the log (fm1-base's crash, registers, supplies, then r10.groove's `groove ...` lines),
  **CRASHES** the crash history (function names need the ELF: `fm1_remote.py crashes --elf app/build/r10.groove.elf`),
  **STATS** the debug stats. The readout reads the app's lines as `tools/device_smoke.sh` does: CPU (`groove cpu`,
  core 1 measured), C2 JOB (`groove c2`, the second core's job as % of a block), EST (`est a/b`, the estimate per core),
  XRUNS (with the growth since the last ask), CORES (`gave_up` when 1: docs/FLASHING.md § 3), VOICES, REDO, SHEDS.
  **POLL** asks every 2 s and draws the last 3 minutes (the dotted line is 75 %, the smoke test's limit).

## The frames it uses

All fm1-base's (read there, never changed here); `web/remote/frames.js` builds and reads them, and
`tests/web/test_frames.mjs` checks its bytes against `fm1-base/tools/fm1_remote.py` command by command.

| Frame | What |
| --- | --- |
| `F0 7D 4C 43 01 b0 b1 F7` | the buttons held (bit = FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+), 7 bits a byte |
| `F0 7D 4C 43 02 k0 k1 k2 k3 F7` | the keys held (bit k = key k, F3 = 0 .. G5 = 26) |
| `F0 7D 4C 43 03 enc 64+n F7` | encoder (SELECT ALGO PRESET K1..K4 = 0..6) turned n detents, -63..63 a frame |
| `F0 7D 4C 43 04 lo hi F7` | MASTER 0..4096; 4097 the pot's own again. Each `4C 43` is answered `F0 7D 4C 43 op F7` |
| `F0 7D 4C 47 F7` | the log: one line a frame `F0 7D 4C 47 <ASCII> F7`, then `end` (device/main_fm1.c log_frame; app_log) |
| `F0 7D 4C 48 F7` / `.. 43 4C 52 F7` | the crash history / erase it (device/crashlog.c) |
| `F0 7D 4C 53 F7` / `.. 43 4C 52 F7` | the debug stats / erase them (device/dbgstats.c) |
| `F0 7D 53 52 01 01 F7` | the screen reader's HELLO (device/announce.c): answered `01 01 name 00 words-link`; again every 2 s |
| `F0 7D 53 52 03 F7` | WHERE: everything on the screen, as SAY frames `F0 7D 53 52 10 flags text F7` |
| `F0 7D 53 52 02 F7` | BYE: stop (sent when LISTEN is switched off and when the page closes) |

The page sends one frame at a time, 30 ms apart (60 ms after a press, so a click is held long enough to be scanned):
back to back the FM-1 may drop one, as `fm1_remote.py release-all` notes. Turns are summed for 25 ms into one frame.

## Proposed: the app-side frames for firmware 0.2

Nothing below exists in firmware 0.1. The page already reads these frames (`frames.js` `parseTelemetry`, the bench
table) and says "needs firmware 0.2" when nothing answers.

### How app SysEx gets in and out (what fm1-base has)

- **In:** `#define APP_SYSEX` in `app/app.h` and `int app_sysex(const uint8_t *p, uint32_t n)` in `app/app.c`. The
  main loop (device/main_fm1.c, after `app_loop`) offers each SysEx from USB to the platform's own readers first (the
  screen reader, log, crash history, stats, remote, then WiFi / Bluetooth ones when built), then to `app_sysex`; `p` is
  the bytes between F0 and F7, at most 640 (`OTA_FRAME_MAX`, felucca-bsp ota.c); return 1 when the frame is the app's.
  Longer frames would need `APP_SYSEX_BYTE` (every byte, in the USB interrupt). Main loop only, never the render.
- **Out:** `plat_sysex_send(frame, n)` puts a whole F0..F7 frame in the SysEx send ring: 128 USB-MIDI packets of 3
  bytes (`SXQ`, device/unity.c), about 384 bytes, sent before notes. It returns -1 with no computer, and it can wait up
  to 200 ms when the computer stops reading, so a periodic sender checks `plat_sysex_room()` first and skips a tick
  rather than wait. `plat_sysex_begin / put / end` stream one long frame (a put gives up after 30 ms without a packet
  read; an open stream is cut after 250 ms). `plat_usb_session()` changes on every new connection: drop a client then.
  These calls are built only with `APP_SYSEX`.
- **The id:** under `F0 7D` (non-commercial) fm1-base uses `4C 41`, `4C 43`, `4C 44`, `4C 47`, `4C 48`, `4C 53`, `4C 57`
  ("L" + a letter) and `53 52` ("SR"); the update framing (backup, mirror, installs) starts `F0 00 ..`. Proposed for
  r10.groove: **`F0 7D 52 47` ("RG") cmd ...**, 7-bit bytes. `52 47` appears nowhere in fm1-base's device code today;
  if fm1-base takes it later, the app moves (the page has the id in one place, `frames.js` `RG`).

| cmd | Direction | Frame |
| --- | --- | --- |
| `01` | host -> FM-1 | telemetry on at `hz` (1..30), `00` off: `F0 7D 52 47 01 hz F7`; a lease, off 5 s after the last one (as the screen reader's HELLO) |
| `01` | FM-1 -> host | a telemetry frame (below), `hz` times a second while on |
| `02` | | reserved: r10.groove's own screen strips, only if fm1-base's mirror can't be built in (below) |
| `03` | host -> FM-1 | the bench: `F0 7D 52 47 03 F7` |
| `10` | FM-1 -> host | a text line: `F0 7D 52 47 10 <ASCII> F7` (the bench's rows, "bench: stop first") |
| `11` | FM-1 -> host | the end of an answer: `F0 7D 52 47 11 n F7` (n lines sent, 7-bit) |

### Telemetry (`01`)

A 35-byte body, every value 7-bit, made in the main loop from what the app already keeps:

| Byte | Value | From |
| --- | --- | --- |
| 0 | version 1 | |
| 1, 2 | CPU % core 1, core 2's job % of a block | `plat_cpu_pct()`, `core.job_ticks` (as `groove c2`) |
| 3, 4 | the estimate % per core | `core.mix.core_pm[0..1] / 10` |
| 5, 6 | underruns, low 7 bits then the next 7 | `plat_xruns()` |
| 7 | cores running (1, 2) | `plat_cpu2_on()` |
| 8-15 | voices sounding per track | new: a per-track count from the pool (`vpool_voices` counts them all today) |
| 16-23 | engine id per track (`engines/engine.h`) | the project |
| 24-31 | each track's peak since the last frame, dB below full scale 0..126, 127 silent | `core.mix.trk_peak[]`, then `mix_meter_reset` |
| 32 | the master's peak (after the limiter), same scale | `core.mix.out_peak` (one value: the mix keeps no L / R today) |
| 33, 34 | send A and B input peaks | `core.mix.send_in[0..1]` |

41 bytes on the wire (14 USB-MIDI packets); at 10 a second 410 B/s. Sent only when `plat_sysex_room() >= 41`. Unknown:
whether resetting the meters every frame disturbs anything else that reads them (the host scenarios' `expect
meterreset` path does the same), and the cost of the per-track voice count (a loop over the pool, main loop only).

### The screen mirror

The screen has no framebuffer in RAM: the app draws 240 x <= 144 px canvas strips and blits them. fm1-base already
streams exactly that: `mirror = true` in `app/fm1.toml` (FM1B_MIRROR, device/mirror.c) hooks `lcd_blit` / `lcd_fill`
and sends each rectangle as it is pushed, run-length coded on RGB565 with a 64-colour cache, in the update framing
(`F0 pack7(00 59 cmd len24 body ~sum8) F7`), in its own 4 KB ring after the notes. A rect that does not fit is dropped
and its rows marked dirty; with `APP_REDRAW` the app is asked to draw them again, and a hash per 30 px row segment skips
what the viewer already has. Input reports (buttons, keys, the lights) come 50 a second at most. A host keeps it on
with a request every 2 s (off after 6 s). **Proposal: build 0.2 with `mirror = true` and an `app_redraw` (APP_REDRAW)
that sets `ui.redraw_all`, rather than a stream of our own.** The page already decodes it (`frames.js`
`createMirror`, checked in `tests/web/test_frames.mjs`): **MIRROR** draws the screen over the drawn panel and lights its
buttons and keys from the input reports.

Costs and unknowns: RAM about 20 KB (row hashes 240 x 8 x 4 = 7.5 KB and the events-mode state 6 KB in the pool, the
4 KB ring, ~2.5 KB of frame buffers) against r10.groove's pool margin (fm1-base keeps 8 KB of the pool spare by
default; app/fm1.toml sets no `pool_spare`: measure with a build); the flash for mirror.c; the main-loop time to code
each blit (bounded by the ring's room, never in the audio interrupt). If it does not fit, `RG 02` would carry r10.groove's own strips (y, h, seq, the same run-length code,
rate-limited to the ring's room, a strip that does not fit re-sent at the next redraw), which is mirror.c again with
fewer features: only worth it if the 20 KB can't be found.

### The bench (`03`)

While stopped (else one line "bench: stop first"), time on the FM-1 what `tools/bench.sh` estimates on the host:
each engine's voice (a note at the track's rate, 16 blocks of 256 frames into a scratch track buffer, the fastest
block), each FX type on a noise input, and the mix with no voices. One text line a row, then `11 n`:

    F0 7D 52 47 10 "bench engine VA us 312 pct 5.4" F7      (us: one block; pct: of a 5.8 ms block on one core)
    F0 7D 52 47 10 "bench fx DELAY us 120 pct 2.1" F7
    F0 7D 52 47 11 n F7

Unknowns to settle in the slice: where it runs (in the main loop the audio interrupt cuts into each timing, so take
the fastest of the 16; or one item per block inside the render while stopped, which is exact but must keep the
output silent); a scratch voice outside the pool (its state is `ENGINE_VOICE_BYTES`, the FX memory comes from
`core_attach`: the bench must use the track's own and put it back); the second core (time on core 1 only, and say so);
and the timing clock (`PLAT_TICKS_PER_US`, plat.h). The bench's numbers would replace the host estimate's calibration
(docs/DESIGN.md § CPU budget) with measured ones.

## Tests

    tests/web/test_page.sh        # both below; writes only build/remote_web/
    node tests/web/test_frames.mjs

`test_frames.mjs` compares `frames.js` with `fm1_remote.py` (35 command lines, byte for byte: python's `FM1` class run
with a stand-in port, `tests/web/remote_frames.py`), then the parsers and the mirror decoder on frames made there.
`test_page.sh` then loads the page in headless Chrome with a stand-in Web MIDI and FM-1 (`tests/web/page_harness.html`):
it must find the FM-1 by its HELLO answer, send the right frames for a click, a key, a latch, a wheel turn, LOG,
SCREEN, RELEASE ALL and a script, and fill the readout from the log lines. Neither needs a device.
