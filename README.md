# r10.groove

A free, open-source hip-hop groovebox firmware for the FM-1 pocket synth.

![r10.groove playing on the FM-1's screen](docs/img/screen-playing.png)

12 tracks, 64 patterns, p-locks, swing, ratchets, chords and arps; drum kits, bass, keys, strings, brass, flutes,
choir, synths, organ, mallets, textures and MIDI out; inserts, sends, a master chain and 32 punch-in FX.

## Install

Open **<https://r10makesbeats.github.io/r10.groove/>** in Chrome or Edge on a computer and plug the FM-1 in by USB.
The page installs the newest release, and has the way back to the stock firmware.

| Browser | Installs? |
| --- | --- |
| Chrome, Edge, Opera (desktop) | Yes |
| Firefox (desktop) | Yes, after it asks you to add a site-permission add-on for MIDI |
| Safari, and every browser on iPhone and iPad | No (no Web MIDI) |

First steps on the FM-1: [docs/FIRST-PLAY.md](docs/FIRST-PLAY.md). Installing, recovery and going back to stock:
[docs/FLASHING.md](docs/FLASHING.md).

## Beta

Versions under 1.0 are the open beta: it works, it is still changing, and a new version may change how a project
sounds. Releases are on the [releases page](https://github.com/r10makesbeats/r10.groove/releases), each built and
signed from this source on GitHub.

**Found a bug?** [Open an issue](https://github.com/r10makesbeats/r10.groove/issues/new/choose) with the version, what
you did and what happened (and a project backup if it matters).

## Build from source

    git clone --recursive https://github.com/r10makesbeats/r10.groove
    cd r10.groove
    ./build.sh --host      # the host simulator (a C compiler, Python 3 with Pillow)
    tools/test.sh          # unit tests, the host scenarios, the screen goldens
    ./build.sh             # the firmware, app/build/r10.groove.fwsc (JieLi's toolchain; Docker on macOS)

Always build through `./build.sh`. The design is [docs/DESIGN.md](docs/DESIGN.md); releases are made as in
[docs/RELEASING.md](docs/RELEASING.md).

## Licence and credits

r10.groove is free software: GPL-3.0-only ([LICENSE](LICENSE)), Copyright (C) 2026 r10makesbeats. It comes with no
warranty.

Built on [fm1-base](https://github.com/charlesvestal/fm1-base) and
[felucca-bsp](https://github.com/hugelton/felucca-bsp) (both MPL-2.0, file by file), a git submodule at a pinned
commit. Every borrowed or vendored part, with its origin, authors and licence, is listed in [NOTICE](NOTICE).
