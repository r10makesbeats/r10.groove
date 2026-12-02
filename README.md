# r10.groove

An open-source hip-hop groovebox firmware for the M-VAVE FM-1 pocket synth: 12 tracks and 64 patterns of drum kits,
modelled bass, keys, strings, brass, flutes and choir, synths, organ, mallets, textures and MIDI out, with p-locks,
swing, micro-timing, ratchets, chords, arps and punch-in FX. GPL-3.0.

**Status: 0.2.16.** The whole sequencer (12 tracks, 64 patterns A1-D16, p-locks, swing, conditions, ratchets, chords
and arps, live record, MIDI out and clock), 16 engines (kits of 11 or 22 sounds), 16 insert types, sends and the
master chain, 32 punch-in FX with a step-FX lane, projects and kit presets, stems and MIDI export, the second core
(CPU MODE LOW LAT by default; POWER runs the sends and master on it, 5.8 ms later), a stage and per-track profile of
the render in the telemetry, and the CANDY-32 pages. First steps: [docs/FIRST-PLAY.md](docs/FIRST-PLAY.md).

| | | |
| --- | --- | --- |
| ![The step grid and the KIT view, playing](docs/img/page-step.png) | ![ENV: the envelopes](docs/img/page-env.png) | ![LFO](docs/img/page-lfo.png) |
| ![GLO: the mixer](docs/img/page-glo.png) | ![FX held: the punch-ins](docs/img/overlay-punch.png) | ![The project picker](docs/img/overlay-picker.png) |
The design every slice builds from is [docs/DESIGN.md](docs/DESIGN.md).

Built on [fm1-base](https://github.com/charlesvestal/fm1-base) and [felucca-bsp](https://github.com/hugelton/felucca-bsp)
(both MPL-2.0), a git submodule at a pinned commit.

## Get the source

    git clone --recursive https://github.com/r10makesbeats/r10.groove
    # or, in a clone made without --recursive:
    git submodule update --init --recursive

## Layout

| Path | What |
| --- | --- |
| `app/` | the firmware: `app.c` / `app.h` (the contract with fm1-base), `fm1.toml` (build settings), `words.tsv` (screen reader) |
| `app/src/seq/` | sequencer: transport, patterns, steps, locks |
| `app/src/voice/` | voice pool, filter, envelopes, LFOs |
| `app/src/engines/` | KIT, BASS, SUB, KEYS, ORGAN, MALLETS, VA, FM2, WAVETABLE, STRINGS, ENSEMBLE, BRASS, FLUTE, CHOIR, TEXTURE, MIDI |
| `app/src/fx/` | inserts, sends, master chain, punch-in FX |
| `app/src/ui/` | the screen (CANDY-32 tokens in `theme.h`) |
| `app/src/store/` | saved records: settings, projects, kit presets |
| `tests/unit/` | pure-C unit tests of the modules |
| `tests/host/` | host simulator scenarios |
| `fm1-base/` | the platform (submodule; felucca-bsp inside it at `fm1-base/bsp/`) |

## Build

The host simulator needs only a C compiler and Python 3 with Pillow (fm1-base's `tools/setup_toolchain.sh` makes a
pinned `.venv` inside `fm1-base/`, which `build.sh` then uses):

    ./build.sh --host            # app/build/host/r10.groove_host
    ./build.sh --web             # the browser emulator (emcc): app/build/emu/

The firmware needs JieLi's toolchain, which on macOS runs in Docker (linux/amd64):

    fm1-base/tools/setup_toolchain.sh    # once: the toolchain, the SDK's three files, Node, into fm1-base/.toolchain/
    ./build.sh                           # app/build/r10.groove.fwsc

`build.sh` runs fm1-base's `tools/build.py` on `app/` with the pixel font set; always build through it.

## Test

    tools/test.sh              # unit tests, then the host simulator built and every scenario in tests/host/ run
    tools/test.sh unit         # the unit tests only
    tools/test.sh host NAME    # one scenario

Output goes to `build/tests/`: each scenario's WAV recordings and PNG screenshots in `build/tests/host/NAME/`. The
script exits non-zero on any failure.

## Install

The easy way: `tools/flash_web.sh` opens the web installer on this computer, in Chrome or Edge
(docs/FLASHING.md). Or, with the FM-1 connected over USB:

    python3 fm1-base/tools/fm1_install.py app/build/r10.groove.fwsc

After the install, `tools/remote_web.sh` opens the remote: the FM-1's panel played from the mouse and the computer
keyboard, the screen in words, the log and a live CPU readout, in Chrome or Edge ([docs/REMOTE.md](docs/REMOTE.md)).

## Recovery

- **Update mode:** hold REC while switching the FM-1 on. It starts in the chip's update mode, from which a firmware
  can be installed again even when r10.groove itself cannot be reached over USB.
- **Safe mode:** if r10.groove crashes or hangs twice while starting, the next start comes up in safe mode by itself:
  no audio, USB on, so a fixed firmware can be installed.
- **Back to the stock firmware:** felucca-bsp's rescue script puts M-VAVE's firmware back on an FM-1 that cannot
  start (macOS, Linux): `bash fm1-base/bsp/tools/fm1_rescue.sh`.

## Licence

GPL-3.0-only ([LICENSE](LICENSE)). fm1-base and felucca-bsp are MPL-2.0, file by file; see [NOTICE](NOTICE) for every
vendored part.
