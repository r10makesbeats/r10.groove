# r10.groove: first play

The FM-1 starts on the starter project: a boom-bap beat on track 1 (KIT), a bass line (2, BASS), minor-ninth chords
(3, KEYS), and four phrases waiting muted: a lead (4, VA), bells (5, FM2), a pad (6, STRINGS), stabs (7, BRASS).
Track 8 sends MIDI on channel 8. Nothing saves by itself: SAVE is lit while there are changes to keep.

**The knobs:** ALGORITHM picks the track, PRESETS the pattern (1-16; while playing, the new one waits for the end
of the one playing), SELECT the page's bank of four values, K1-K4 change the four values shown at the bottom. MASTER is the volume.

## Play

- **PLAY** starts and stops. **REC** arms live recording (notes you play while it runs go onto the steps).
- **SEQ** switches the keys between **step entry** (lit: how it starts) and **playing notes**. Playing notes: on a
  melodic track the 27 keys are notes from F3 (OCT- / OCT+ shift the octave); on the KIT the black keys and white
  keys 1-11 play its sounds.

## Steps

- In step entry the 16 white keys are steps 1-16 of the page: a tap puts a trig on or takes it off (at the key's
  velocity). OCT- / OCT+ page through steps 1-64 of the track's length.
- **Kit sounds:** on the KIT track the 11 black keys pick the sound whose steps you see and edit (the starter's kit:
  kick, snare, clap, closed hat, open hat, low / mid / high tom, rim, cowbell, shaker).

## P-locks

Hold one step or several and turn K1-K4 on any page: the value is locked on those steps (the step gets a trig if it
had none; the bottom strip shows a lock in glow). Hold **SAVE** and turn a knob to clear that lock (on the held steps,
or the whole lane with none held).

## Pages (press again for the next bank)

| Button | What K1-K4 edit |
| --- | --- |
| **SEL** | the sound: the engine's parameters (KIT: the selected sound's 8, then MODEL LEVEL PAN, then SEND A B) |
| **ENV** | FILTER, FILTER ENV, AMP ENV |
| **LFO** | LFO 1-3 (shape, rate, depth, destination, sync, mode, phase) |
| **FX** (tap) | INSERT 1 and 2 (TYPE from a grouped list, then its values), the track's SEND A B, DELAY, REVERB |
| **GLO** | MIX (VOL PAN SEND A SEND B), TRACK (LEN SWING ENGINE OUT), MIDI, GLOBAL (BPM SWING SCALE ROOT), then the master's inserts, EQ, COMP, MAKEUP GLUE CEIL and the limiter |
| **EDIT** | the step: VEL LEN MICRO PROB, then COND RATCH (ratchets) RAMP ACCENT |
| **ARP** | chords and arps on melodic tracks: NOTE 1-4, ARP RATE |

EDIT and ARP act on the held steps, else on the last step you touched.

## HOME (hold it)

- White 1-8 **mute** tracks 1-8, white 9-16 **solo** them (the lit keys are the tracks playing).
- Black keys: 1 TAP tempo, 2 COPY (a held step, else the page), 3 COPY PATTERN, 4 PASTE, 5 UNDO, 6 DOUBLE,
  7 CLEAR TRACK, 8 FILL (latches).
- K1 BPM, K2 SWING, K3 PATTERN, K4 the track's length.
- Try it now: hold HOME and tap white 4, 5, 6 and 7 to bring in the lead, bells, pad and stabs.

## Punch-in FX (hold FX)

While FX is held the 16 white keys are momentary effects, on while held: 1 STUTTER, 2 TAPE STOP, 3 SWEEP LP,
4 SWEEP HP, 5 BITCRUSH, 6 VINYL BRAKE, 7 GATE CHOP, 8 PITCH DROP, 9 ECHO FREEZE, 10 REVERSE, 11 LOFI RADIO,
12 SIDECHAIN PUMP, 13 OCTAVE DOWN, 14 WOBBLE, 15 HALF TIME, 16 ROLL. FX + ALGORITHM picks where they play (MASTER or
a track). With REC on while playing, they are written into the pattern's step-FX lane; FX + black 7 clears it.

## Save and presets

- **SAVE** (tap, stopped): saves the project to its slot. While playing it says STOP FIRST (saving silences the
  audio for a moment).
- **HOME + SAVE**: the project picker. PRESETS or K1 picks the slot (01-08), K2 the action (LOAD, SAVE, NEW, CLEAR),
  SAVE does it; a page button or HOME cancels. NEW is the starter project; CLEAR empties a slot.
- **SEL + PRESETS** (hold SEL, turn PRESETS): browse the track's presets (8 factory sounds per engine, 4 factory
  kits on the KIT, then your own); each detent loads one.
- **SEL + SAVE**: name and save the track's sound (or kit) as a preset: K1 the letter's place, K2 the letter, K3 or
  PRESETS the slot; SAVE stores it.

## The header

`EST` is the estimated load of the busier core, `CPU a/b%` the measured load of the first core and the second core's
share. Red `XR1`..`XR+` in place of EST means the audio ran out of time since power-on. "SAFE START" at power-on: the
last start failed, so the factory project plays and your saved one is untouched (docs/FLASHING.md).
