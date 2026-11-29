# r10.groove

r10.groove is a hip-hop groovebox firmware for the FM-1. It has 8 tracks: drum kits, modelled bass, keys, strings
and brass, synths and MIDI. Steps take p-locks, swing, ratchets and chords, and the FX punch in live.

![r10.groove playing: the header, the KIT view, the step grid, the knobs](manual/img/page-step.png "r10.groove on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk. The installer can put the stock firmware back.

- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- [First play](manual/) shows the screen, the keys and the knobs, and how to make a beat.
- [Download {{PKG}}](firmware/{{PKG}}) for the command-line installer:
  `python3 fm1-base/tools/fm1_install.py {{PKG}}`.
- The [Source](https://github.com/r10makesbeats/r10.groove) is under GPL-3.0. It's built on fm1-base and
  felucca-bsp (MPL-2.0), which come from Felucca by Leo Kuroshita, Hügelton Instruments.
