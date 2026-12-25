# r10.groove changelog

## 1.0.0 · 25 December 2026

Since [0.5.0](https://github.com/r10makesbeats/r10.groove/releases/tag/v0.5.0), you can generate a beat, make the bass follow a chord progression and name the finished project on the FM-1. The browser now lets you try three example projects and restore a backup to a specific slot.

### Before you update

- **Back up Current and each used slot separately.** Current can include unsaved edits. Version 1.0.0 opens 0.5.0 projects as UNTITLED. Saving writes project format 25, even with a blank name. **0.5.0 cannot open that save.** Keep the original files for rollback.
- **WAVETABLE has been removed.** Those tracks open on VA and sound different. Steps, octave, mix, effects, filter and envelopes carry over. Octave locks and modulation move to VA. Locks on other WAVETABLE controls are dropped and LFOs targeting them are disabled.
- **The browser editor now requires 1.0.0.** If you stay on 0.5.0, you can still use PANEL. If you installed an earlier test build labelled 1.0.0, choose REINSTALL in UPDATE.

[Install or recover](docs/FLASHING.md) · [Download 1.0.0](https://github.com/r10makesbeats/r10.groove/releases/tag/v1.0.0)

### Writing beats and melodies

- **[EDIT → GEN](https://r10makesbeats.github.io/r10.groove/#guide/controls/gen)** previews changes as the pattern plays. Tap SAVE to commit a preview or leave GEN to cancel. Committing keeps the edit in memory. Save the project separately.
  - **RHYTHM** fills steps with EUCLID, EVERY or RANDOM. MAP and BREAK can write kick, snare and hats together.
  - **MOVE** shifts, reverses, inverts or mutates a lane.
  - **HATS** sets strong, soft, ghost and accented hits on the selected kit sound. On melodic tracks, **NOTES** offers RANDOM, LOOP and LEARN. LEARN draws on the lane’s notes and rests to make a new phrase.
- **[GLO → FEEL](https://r10makesbeats.github.io/r10.groove/#guide/controls/feel)** adds 16 SHUF, 8 SHUF, TRIPLET, LAZY and DRUNK alongside STRAIGHT. Choose one for the project or override it per track. LOCK makes a track’s chance events repeat.
- **LAST** plays a step only on the final pass before a pattern change. **NOT LAST** skips it on that pass. Step and live arps gain CONV, DIVG, PINKY, THUMB and WALK.
- **[Chord follow](https://r10makesbeats.github.io/r10.groove/#guide/controls/follow)** lets a sequence follow another track or a progression of up to 16 chords in GLO → COND. Follow the root or fit each note to a chord tone. The written notes stay intact. MIDI output and exports follow what you hear.

### Instruments and effects

- **ACID** adds a resonant bass synth with saw and square waves, drive and glide. Use the new **ACCENT + SLIDE** step controls on melodic and MIDI tracks.
- **CIRCUIT** brings the kit from **53 to 71 drum models**. The 18 additions include 14 modelled drums and four hats. SNICK and FIZZ use a recording. CHICK and SWISH model a hi-hat circuit.
- **CODEC** adds low-bitrate texture to a track or the master. Try AMOUNT 60%, GLITCH 0% and MIX 100%. Raise GLITCH for short dropouts.
- **Insert previews** let you hear a new TYPE while playing. Press SEL to keep it. Stop, turn another knob or wait eight seconds to cancel and recover the previous settings and locks.

### Projects and the browser

- **HOME + SAVE** names projects with up to eight characters. The slot picker shows the saved name, tempo, starting pattern and available space. Replacing another occupied slot requires confirmation.
- **[PROJECTS](https://r10makesbeats.github.io/r10.groove/#projects)** opens local files and previews NIGHTBUS, RIPPLE and EMBER without Web MIDI. With an FM-1 connected, [restore a backup](https://r10makesbeats.github.io/r10.groove/#guide/projects/restore) to a checked slot and wait for verified readback. Choose LOAD on the FM-1 to play it.
- **REMOTE → PAGES** adds 32 starting sounds across 16 instruments. Applying one immediately replaces engine settings while keeping notes, locks, filter and effects. Save a copy first. UNDO cannot restore the previous sound.
- Hold EDIT, GLO or ARP for shortcut hints. **GLO → DEVICE** shows missed audio blocks, voice steals and active cores, with suggestions for the last warning.

### Sound and reliability fixes

- Track THROW, WASH and ECH OUT follow LEVEL and PAN. A track at zero sends no new audio. THROW and WASH now account for the level of the returning echoes and reverb while held. STUTTER follows the average level of the repeat.
- BASS slides update string damping, SUB retriggers limit click buildup, MALLETS responds to SPREAD while ringing and higher HORN DROOP settings bend sooner.
- New notes respect the project’s rate limit even with locks or modulation. Short CPU spikes cut fewer release tails. Dense arrangements can still shorten notes.
- A queued PLAY blocks a restore. An interrupted transfer no longer leaves backups locked after reconnecting. The editor rejects a sound if the track has switched engines since you selected it.
- Switching projects in the browser now updates the preview tempo. Exports use each pattern’s own tracks and correctly name individual drum FX stems.

[Read the guide](https://r10makesbeats.github.io/r10.groove/#guide/start) · [Compare the source](https://github.com/r10makesbeats/r10.groove/compare/v0.5.0...v1.0.0)
