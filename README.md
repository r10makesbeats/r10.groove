# r10.groove

A free, open-source hip-hop groovebox firmware for the FM-1 pocket synth.

[What changed from 0.5.0 to 1.0.0](CHANGELOG.md) · [Install](#install) · [Quick start](https://r10makesbeats.github.io/r10.groove/#guide/start)

![r10.groove playing on the FM-1's screen](docs/img/screen-playing.png)

12 tracks, 64 patterns, p-locks, swing, ratchets, chords and arps; drum kits, bass, keys, strings, brass, flutes,
choir, synths, organ, mallets, textures and MIDI out; 17 insert effects including CODEC, sends, a master chain and 32 punch-in FX.

On a computer, the site's REMOTE pad edits the pattern the FM-1 plays, live over USB: a step grid, a piano roll,
every knob, the mixer, the patterns and the punch-ins (matching 1.0 firmware and Web MIDI).
Pick a synth track and open PAGES for two starting sounds per instrument. Each changes the engine controls
immediately and keeps the pattern, locks, filter and FX.

The 1.0 PROJECTS panel opens files and builds examples locally without MIDI. Pick NIGHTBUS for a swung beat with
an A2 fill, RIPPLE for an acid line or EMBER for half-time drums and sub. Press Preview, then Save .r10g to
download a copy. With an FM-1 linked, stop playback, check the destination slot and save its previous contents
before confirming a restore. Wait for verification. To hear the new project, open HOME + SAVE and choose LOAD.
New projects on the FM-1 still start empty.

**First sound on the FM-1.** On a fresh project, tap the first black key to preview the kick.
With SEQ lit, tap white keys 1, 5, 9 and 13, then press PLAY. To play chords, turn ALGORITHM to
3 KEYS and press SEQ so its light goes out.

## Learn it: the guide

**[Open the guide](https://r10makesbeats.github.io/r10.groove/#guide/start)**: ten steps from a fresh start to a small
saved song, each shown on the FM-1 with numbered callouts, then every control, instrument and drum model.

[![Quick start step 1 in the guide: the FM-1 with numbered callouts and the actions under it](docs/img/guide-quick-start.png)](https://r10makesbeats.github.io/r10.groove/#guide/start)

| Start here | Go deeper |
| --- | --- |
| [Quick start](https://r10makesbeats.github.io/r10.groove/#guide/start) | [Engines](https://r10makesbeats.github.io/r10.groove/#guide/engines) |
| [Controls](https://r10makesbeats.github.io/r10.groove/#guide/controls) | [Drum kit: every model and its knobs](https://r10makesbeats.github.io/r10.groove/#guide/kit) |
| [The screen](https://r10makesbeats.github.io/r10.groove/#guide/screen) | [FX](https://r10makesbeats.github.io/r10.groove/#guide/fx) |
| [Projects and export](https://r10makesbeats.github.io/r10.groove/#guide/projects) | [Every button combo](https://r10makesbeats.github.io/r10.groove/#guide/combos) |
| [Edit in your browser](https://r10makesbeats.github.io/r10.groove/#guide/editor) | |

## Install

Open **<https://r10makesbeats.github.io/r10.groove/>** in Chrome or Edge on a computer and plug the FM-1 in by USB.
The page installs the newest release, and has the way back to the stock firmware.

| Browser | Installs? |
| --- | --- |
| Chrome, Edge, Opera (desktop) | Yes |
| Firefox (desktop) | Yes, after it asks you to add a site-permission add-on for MIDI |
| Safari, and every browser on iPhone and iPad | No (no Web MIDI) |

Then follow the [guide's quick start](https://r10makesbeats.github.io/r10.groove/#guide/start). Installing, recovery and
going back to stock: [docs/FLASHING.md](docs/FLASHING.md).

## Release status

[r10.groove 1.0.0](https://github.com/r10makesbeats/r10.groove/releases/tag/v1.0.0) adds named projects,
verified slot restores, ACID bass, CIRCUIT drums, groove generators and chord following. Tracks that used
WAVETABLE in 0.5.0 now use VA and will sound different. GitHub builds the packages and signs their provenance.

If you already installed a test build labelled 1.0.0, choose **REINSTALL** in UPDATE to get the published build.

**Before upgrading**, back up Current and each used slot. Keep the original files. Earlier firmware cannot
open a project saved by 1.0. See [compatibility and recovery](docs/FLASHING.md) and the
[release checklist](docs/RELEASING.md).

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

CIRCUIT includes modified drum voices adapted by r10makesbeats and an ER-99 hi-hat recording by Matthew Cieplak.

- 9W9 by A Thousand Details - https://github.com/athousanddetails/schwung-9W9
- 6W6 by A Thousand Details - https://github.com/athousanddetails/schwung-6W6
- 8W8 by A Thousand Details - https://github.com/athousanddetails/schwung-8W8
