# r10.groove: first play

## Your first beat

On first boot the project is empty. After you save, the FM-1 opens the last slot you used.
If you already have a beat, [back it up](#export-and-backup) before following along.

1. Start on **1 KIT** with **SEQ** lit. Tap the first black key to hear the kick.
2. Tap white keys **1, 5, 9 and 13** to place four kicks. Press **PLAY** to hear the loop.
3. Tap the second black key for the snare. Tap white keys **5 and 13**. Press **PLAY** again to stop.
4. Turn **ALGORITHM** to **3 KEYS**. Tap **SEQ** so its light goes out, then play a chord.
   With SEQ lit, white keys enter steps. Switch it back on to program a pattern.
5. To keep the beat, [name it and save to a free slot](#save-and-presets).

Prefer to start with a finished pattern? Open [PROJECTS](https://r10makesbeats.github.io/r10.groove/#projects)
and preview NIGHTBUS, RIPPLE or EMBER. You can try all three without connecting the FM-1.

## Find your way around

The factory layout has twelve tracks with no steps programmed. You get a kit (1, KIT), a bass (2, BASS),
keys (3, KEYS), a lead (4, VA), bells (5, FM2), a pad (6, STRINGS), stabs (7, BRASS), MIDI on channel 8 (8),
an organ (9, ORGAN), mallets (10, MALLETS), a lo-fi bed (11, TEXTURE) and MIDI on channel 12 (12).
 SAVE lights up when you have changes to keep.

![The kit playing: the header, the KIT view, the step grid, the knobs](img/page-step.png)

**The screen:** the header shows the track (number, engine, a KIT's last kit preset), the pattern (A1 .. D16; a queued one after
`>`), the tempo, play and record lamps, the CPU load (CPU and a %) and, right of a thin line, the battery. The big box in the middle is the page you are on; under it
the 16 steps of the page; at the bottom what K1-K4 turn, left to right, with their values.

**The colours (0.2.16):** every page has one, on the line under the header, behind the page's name, on its bank dot
and in the knobs' little bars: SEL green, ENV sky blue, LFO violet, FX teal, GLO and the MIXER lemon, EDIT tan, ARP
slate blue (HOME and the pickers white). A track has one too (its number in the header and on the MIXER): green, blue,
violet, teal, then round again. Green also marks whatever moves with the sound (the playhead, the dots on the
curves, the meters), white what happens this instant (the step firing, a pad sounding).

**The knobs:** ALGORITHM picks the track (1-12), PRESETS the pattern (64: A1-A16, B1-B16, C1-C16, D1-D16; while playing, the new one waits for the end
of the one playing), SELECT the page's bank of four values, K1-K4 change the four values shown at the bottom. MASTER is the volume.
A place at the bottom with nothing in it has no knob. A value shown dim is switched off by a setting beside it (the
click's LEVEL while CLICK is OFF): its knob does nothing until that setting changes.

## Play

- **PLAY** starts and stops. **REC** arms live recording (notes you play while it runs go onto the steps; see
  Record live).
- **SEQ** switches the keys between **step entry** (lit: how it starts) and **playing notes**. Playing notes: on a
  melodic track the 27 keys are notes from F3 (OCT- / OCT+ shift the octave, and the screen says OCTAVE +1); on the
  KIT the black keys and white keys 1-11 play its sounds.
- **REC makes the keys play** (0.3.11): press REC and SEQ goes dark by itself (REC ON, PLAY KEYS), because what REC
  records is what you play. Press REC again and the keys are steps again (REC OFF, STEP ENTRY). To enter steps
  while REC is lit, press SEQ: the keys then stay as you set them.

## Steps

- In step entry the 16 white keys are steps 1-16 of the page: a tap puts a trig on (at full velocity, however hard
  you tap) or takes it off. Set softer hits and ghost notes afterwards with VEL on EDIT or with a p-lock.
  Only a quick tap does that (0.3.13): hold a step longer than a third of a second and let it go, and it stays as
  it was, on or off. So you can hold a step to read it on EDIT without switching its note off.
  OCT- / OCT+ page through steps 1-64 of the track's length.
- **Kit sounds:** on the KIT track the 11 black keys pick the sound whose steps you see and edit, and play it at the
  key's velocity so you hear what you picked (never recorded; the default kit: kick, snare, clap, closed hat, open
  hat, low / mid / high tom, rim, cowbell, shaker). SEL shows them as a row of
  small pads laid out like the black keys (the selected one in green, each flashing white while it sounds), and
  under them the selected sound: its instrument (0.2.19: a kick, a snare and its stick, hands for a clap, hats
  closed or open, a cymbal, toms, congas and bongos, a cowbell, claves, a shaker, a guiro, a triangle and more, and
  for the FX family a ray, a horn and a game screen: 23 kinds for the 71 models), the part that is struck lighting
  with every hit, and the curves its knobs make (how
  the level dies away with DECAY, how the pitch falls with PITCH and PTIME), with a dot on them where the hit is
  right now.
- **The KIT's four banks** (0.3.11; the name of the bank stands beside the dots): DRUM 1-4 and DRUM 5-8 (the
  selected sound's 8 knobs), MIX (the selected sound's LEVEL, PAN, DLY SEND, REV SEND) and KIT (MODEL, the whole
  kit's PITCH and FINE, SIZE). SELECT walks them; SEL again jumps DRUM, MIX, KIT.
- **A 22-sound kit:** SEL's KIT bank, K4 SIZE: turn it to 22 and the KIT takes both kit slots
  (no second KIT then). Sounds 12-22 are section B: in play mode OCT- / OCT+ switch the black keys between sounds
  1-11 (A) and 12-22 (B); in step entry press OCT- and OCT+ together. The KIT page says KIT A or KIT B.

![The KIT view](img/page-kit.png)

- **Drum models:** SEL's KIT bank, K1 MODEL, picks a sound's model from a list grouped in six families. You choose
  by ear (0.3.11): turn K1 and the list opens; the drum under the cursor is the one that plays, on its key and in
  the pattern. Press SEL or a white key to keep it. Turn another knob, press another button or wait 8 s and the
  old drum is back with its 8 knobs exactly as they were. Any kit
  can mix the families (the factory kits CIRCUIT, FM BITS and MODAL hold one family each, MIXTAPE mixes those three newer families):
  - **CLASSIC:** the first 21 (kick, snare, clap, hats, toms, hand percussion).
  - **ANALOG:** circuit-style drums: THUMP and BOOM kicks (RAMP sweeps in from above, CLIP / DRIVE grit them up),
    KNOCK, SMACK snare, HANDS clap with its ROOM, TOCK rim, THUD tom, CLANG cowbell, CLACK, RATTLE maracas, TIGHT
    and LOOSE hats (DECAY holds, GAP falls), the WASH cymbal.
  - **FM DRUM:** frequency-modulated drums: ZAP kick and BEND tom (PITCH / PTIME the drop, FM / RATIO the bite,
    CLICK the snap), SPARK snare, CHIP and GLASS hats, the SHEEN cymbal.
  - **MODAL:** struck physical drums: SKIN kick (TENS stretches it at the hit), SHELL tom, TAUT snare with its
    WIRES, SEEDS shaker, EDGE rim, the BRONZE cymbal (GRAB chokes it by hand).
  - **CIRCUIT** (0.5.7): drum circuits modelled part by part, two kits' worth: PUNCH kick (PITCH and PTIME the
    sweep, HOLD before the DECAY, SUB an octave under), BITE snare (SNAPPY noise, TONE its length), SLAP clap
    (COUNT bursts, SPREAD apart, a TAIL), SWOOP tom (a sweeping drop, STICK, RING), STICK rim (LOW and HIGH
    resonances); then the smaller PUCK kick (ATTACK, CLICK, TONE), SNIP snare (SNAPPY wires, BODY, SNAP) and BONK
    tom (GLIDE, SNAP); then BLOOM, a deep kick whose own feedback is the boom (DECAY), SHOT snare, CROWD clap
    (COUNT quick hands, then the main clap and a TAIL), DONK cowbell (two square tones, CLANK, EDGE, DETUNE), PLUNK
    tom and PALM conga (PITCH, SKIN, STRIKE). DRIVE is each circuit's own saturation, clean at 0; BLOOM has six
    knobs, SHOT, PLUNK and PALM seven. Since 0.5.9 two pairs of hats: SNICK (closed) and FIZZ (open), a recorded hat
    played short or let ring (TUNE, DECAY, TONE, START a softer edge, HOLD; six knobs), and CHICK (closed) and SWISH
    (open), the third kit's hat circuit (TONE, HPF and RES its filters, ATTACK or HOLD its envelope, BODY lower
    metal). Like every family's hats they cut each other as one hi-hat.
  - **FX** (0.3.12; reworked in 0.4.0 with up to twelve knobs a model): sound effects as kit sounds, with steps,
    locks, LEVEL, PAN and sends like any drum: LASER (a zap: DIVE is where the pitch goes, P ATK and P DEC how it
    gets there and back, REPEAT a stutter), SIREN (a dub siren: RATE, DEPTH, SHAPE, SKEW from a yelp to a wail, SLIDE
    speeding it up while held), AIRHORN (a hand-held air horn: CHORD, DETUNE, BLAT, a pitch that scoops up and droops
    as it stops), RISER (a build-up that arrives at TUNE at its end; REPEAT cuts it into steps), ARCADE (game blips:
    PATTRN COIN, JUMP, POWER, FALL, RANDOM; JUMP and J TIME), ALARM (two tones taking turns) and IMPACT (a deep hit
    with a long tail; PUNCH). Knobs 9-12 are on a third bank, DRUM 9-12, that only these sounds have: turn SELECT.
    A drum ignores its step's length, so RISER and ALARM set theirs with DECAY in beats: 1/16 to 2 BAR, at the tempo
    and the pattern's time signature. Put a RISER's step its DECAY before a downbeat and its top lands on it.
    **SIREN and AIRHORN are held by the note**: in play keys they sound while the black key is down; in a pattern
    they last the step's NOTE LEN (hold the step, EDIT, K3), then their RELEASE. **ROLL**: select one of the seven,
    hold SEL and press OCT+ for a new random sound of that model (ROLL / LASER on the screen); SEL + OCT- brings the
    one before it back. The factory kit SFX holds all seven over a kick, a snare, a hat and a clap.
  Every family's closed hat chokes every open hat in the same kit (one hi-hat).

- **The step grid:** a step with a trig is a blue bar, as tall as its velocity (a white cap split off its top: an
  accent); a checker means it plays only sometimes (a probability or a condition), black lines across it are
  ratchets, a violet dot under it means p-locks, and the white bar under a step is the one EDIT acts on. An empty
  step is a short line (brighter on the beats, taller where a bar starts). The playhead is the step itself: the one
  playing turns white as it fires (an empty one gets a green outline).
- **The lights:** in step entry the trigs are lit (with p-locks or not: the screen's step grid marks the locks), the
  playhead and held steps bright.
  PLAY is green while playing, red while recording.

## P-locks

Hold one step or several and turn K1-K4 on any page: the value is locked on those steps (the step gets a trig if it
had none; the bottom strip shows a lock in glow). Hold **SAVE** and turn a knob to clear that lock (on the held steps,
or the whole lane with none held).

**Record a knob (0.3.11):** with REC lit while it plays, turn a knob of the sound, the envelopes, an LFO, an insert or
the MIXER: the screen says REC LOCK and the knob's name, and the move is written as locks on the steps it passes.
Only steps that already have a note take a lock, because a lock is only heard with its step's note: the turn
never adds notes. On a track with no notes yet it says NO NOTES, NOTHING TO LOCK and writes nothing.

## Pages

**Turn SELECT to move one bank at a time.** Tap the page button again to jump to the next section.
The dots beside the page name show how the banks are grouped. On GLO, SONG 2/7 means the second bank in SONG.

Hold SEL, SAVE, EDIT, GLO or ARP alone for half a second to see tips for the current track. Holding FX
opens the punch-in keys straight away. Keep holding it for two seconds to latch the layer, then tap FX to close.
Some knobs need a second control to make their effect audible. For example, on SUB you can set D TIME
before you raise DROP. The screen reminds you which knob to turn.

| Button | Its sections and banks (K1-K4 in order) |
| --- | --- |
| **SEL** | the sound: the engine's banks, then TUNE (PITCH, FINE). A KIT: DRUM 1-4 and DRUM 5-8 (the selected sound's 8), then MIX (LEVEL PAN DLY SEND REV SEND), then KIT (MODEL PITCH FINE SIZE) |
| **ENV** | FILTER, then FILTER ENV, then AMP ENV (two banks each), then PITCH ENV (0.3.13: AMOUNT ATTACK DECAY CURVE; not on a KIT or a track out over MIDI) |
| **LFO** | LFO 1, then 2, then 3 (shape, rate, depth, destination, sync, mode, phase); DEST is a grouped list of what the track has now (OFF, TRACK, ENGINE, FILTER ... MIXER, a kit's DRUM and KIT) |
| **FX** (tap) | INSERT 1, then INSERT 2 (TYPE from a grouped list, then its values), then DELAY, then REVERB |
| **GLO** | five sections. TRACK (the selected track's): TRACK (LEN RESET SPEED SCOPE), ENGINE (ENGINE OUT CHAN BEND RNG), LO-FI (RATE GRIT GLB RATE GLB GRIT). SONG: TEMPO (BPM CLICK LEVEL COUNT-IN), GROOVE (SWING TRK SWING QUANT STRENGTH), FEEL (TYPE TRK TYPE LOCK), KEY+TIME (SCALE ROOT BEATS UNIT), COND (CHORD ROOT TYPE LEN), PERFORM (MUTE AT MUTES KEY VEL KEYS), MIDI (CLOCK CLK OUT CLK OFS PRG CHG). MASTER: the master's two inserts, EQ, COMP, then MAKEUP GLUE CEIL LIM REL. CHAIN (CHAIN LENGTH ENTRY PATTERN). DEVICE (CPU MODE) |
| **EDIT** | the step: NOTE VEL NOTE LEN MICRO (a KIT: ACCENT in NOTE's place), then PROB COND RATCH (ratchets) RAMP, then ACCENT+SLIDE (melodic and MIDI tracks only), then the generators GEN 1 RHYTHM, GEN 2 MOVE and GEN 3 NOTES (on a KIT, GEN 3 HATS) |
| **ARP** | chords, strum and arps on melodic tracks: the track's LIVE CHORD (CHORD NOTES VOICING INVERT), STRUM (TIME MODE SHAPE HUMAN), LIVE ARP (ARP MODE RATE OCTAVES), GATE+TAPER, then FOLLOW (FOLLOW FIT: see Chord follow and COND) |
| **HOME** (tap) | the MIXER: every track's LEVEL, PAN, DLY SEND and REV SEND (see The mixer) |

So GLO pressed again and again goes TRACK, TEMPO, the master, CHAIN, DEVICE and round; from TEMPO three clicks of
SELECT reach KEY+TIME. (Until 0.3.11 a button stepped one bank at a time, GLO had 19 banks in the order they were
added, and a track's level and sends were on GLO and FX.)

EDIT acts on the held steps, else on the last step you touched. **NOTE** (0.3.11, K1 on a melodic track) is the
step's note: hold steps and turn it to move their notes (along the scale when one is set); with no step held it
sets the last step you touched, and the next step you tap takes that note. Stopped, you hear each note as you
turn. RAMP is dim while RATCH is x1. Each page draws what its knobs do, and what the sound is doing right now:

| | |
| --- | --- |
| ![SEL](img/page-sel.png) | **SEL:** a picture of the instrument that moves with the sound (BASS, STRINGS in every MODE, CHOIR, ORGAN, the KIT and, 0.2.20, the PIANO; the other engines still show their four banks and the notes sounding). The knobs change the picture: where the string is plucked, how wide the bow lies, how far each drawbar is out |
| ![ENV](img/page-env.png) | **ENV:** the filter's curve, then the filter and amp envelopes; the dot is where the last note is |
| ![LFO](img/page-lfo.png) | **LFO:** the shape at its depth, what it moves, the dot at the LFO's real phase |
| ![FX](img/page-fx.png) | **FX:** the track's insert chain, the delay's repeats, the reverb's tail |
| ![GLO](img/page-glo.png) | **GLO:** each bank draws its own values: every track's length, reset and speed; the engine and where it plays; the tempo and the click; the swing and the grid; the scale and the time signature; the master chain; the chain's 16 places |
| ![EDIT](img/page-edit.png) | **EDIT:** the step on a time line: its hits (ratchets, their ramp), length and nudge |
| ![ARP](img/page-arp.png) | **ARP:** the live chord on the keyboard with its names, and the arp's notes in the order they play |

## The mixer (tap HOME)

![The MIXER](img/page-mixer.png)

Tap **HOME** (press and let go, touching nothing else): the MIXER opens from anywhere, HOME lit. Tap HOME again to
go back to the page you came from; any page's button leaves it too.

- All 12 tracks stand side by side: the track's number in its colour (red: soloed, hollow: muted), the row's value
  as a bar (the selected track's framed in white), and beside it a meter with a peak tick that holds a moment.
- **SELECT** picks the row: LEVEL, PAN, DLY SEND (into the delay), REV SEND (into the reverb). The FM-1 remembers the
  row for the next visit.
- **K1-K4** set that row for four tracks at once: 1-4, 5-8 or 9-12, the four that hold the selected track (turn
  ALGORITHM to move them). Each knob is named by its track: 2 BAS.
- Hold steps and turn the selected track's knob for a p-lock (the other three say LOCK, TRACK 2 ONLY: the steps on
  the keys are not theirs).
- A track that plays over MIDI has no strip: its knob says MIDI.

This is the one place for a track's level, pan and sends (0.3.11: GLO's MIX bank and FX's SENDS bank are gone;
VOL is now LEVEL, SEND A is DLY SEND and SEND B is REV SEND). A kit sound's own four are on SEL's MIX bank.

## HOME (hold it)

The screen shows the layer after a fifth of a second, so a tap (the MIXER) does not flash it; the keys and knobs
are the layer's from the moment HOME goes down.

- White 1-12 **mute** tracks 1-12 (the lit keys are the tracks playing; while a track is soloed only the soloed
  tracks' mute keys light: what you hear). HOME + OCT- is the **SOLO** page: white 1-12 solo the tracks (OCT+ back).
  HOME + OCT+ is a kit's **SOUNDS** page (black 1-11 mute its sounds, white 1-11 solo them; a 22-sound kit's sounds
  12-22 one more OCT+ on).
- White 13-16 pick the pattern's **bank**, A B C D (0.3.11): the number stays (A5 becomes C5). Like a turn of
  PRESETS: at once while stopped, at the end of the pattern while playing. The bank in use is the bright key.
- Black keys: 1 TAP tempo (the screen says the tempo your taps made), 2 COPY (a held step, else the page), 3 COPY
  PATTERN (press it again straight away to duplicate: the copy lands in the next empty pattern and that pattern is
  picked; the screen says A2 = COPY OF A1), 4 PASTE (it says what went in: STEP, PAGE or PATTERN), 5 UNDO, 6 DOUBLE (the selected track: twice the
  length, its steps repeated), 7 CLEAR TRACK, 8 FILL (latches), 9 CLEAR PATTERN (every track's steps, the sounds and
  mix stay; UNDO brings it back), 10 QUANTIZE (see Record live), 11 RESET ALL (below).
- K1 BPM, K2 SWING, K3 LEN and K4 RESET: the selected track's (see Length and reset). PRESETS picks the pattern.
- Try it now: with a few tracks playing, hold HOME and tap white 1 to mute the kit; tap it again to bring it back.
- **Latch** (0.4.1): hold HOME for more than 2 seconds and the layer stays open after you let go (the screen says
  LATCHED, the HOME button glows at half brightness), even if you used keys or knobs meanwhile. Everything works as
  with HOME held. A tap of HOME closes it (that tap does not open the MIXER); so does SEL, ENV, LFO, EDIT, GLO, ARP
  or FX, which then does its own job.

**Sounds per pattern (0.4.0):** every pattern has its own sounds: each track's engine and every value of it, both
kits, the MIXER, the inserts, the delay, the reverb, the master effects, the punch-in settings, the tempo, the swing
and the key. OUT and CHAN, the clock, the record settings and the chain stay the project's.

- Turn PRESETS to an empty pattern. The screen says PATTERN A2, EMPTY: every track has its default engine and the
  tempo reads 120.
- Turn PRESETS back to A1. Your sounds and your tempo are there again.
- Hold HOME and press black 3 twice to take your sounds along. The screen says A2 = COPY OF A1: A2 has A1's steps
  and sounds. Hold HOME and press black 9 (CLEAR PATTERN) to empty the steps and keep the sounds.
- Hold HOME and press black 3, turn PRESETS to another pattern, hold HOME and press black 4. The screen says PASTE
  PATTERN: that pattern now has the copied steps and sounds. HOME + black 5 (UNDO) straight after brings back both.
- While playing, a pattern you picked brings its sounds and its tempo on its first step.
- A project from older firmware had one set of sounds: after loading, every pattern that holds notes has it and
  plays as before; empty patterns start from the defaults.
- The screen says MEMORY FULL when the project has no room left for a pattern's sounds: nothing is lost, the pattern
  stays on the keys. Clear a pattern you do not need (CLEAR PATTERN, then RESET ALL on it) and try again.

**RESET ALL (HOME + black 11, 0.3.11):** a clean start without leaving the project. Stop first: while it plays the
FM-1 says STOP FIRST, TO RESET ALL and changes nothing. Stopped, it asks RESET ALL? BLACK 11 = YES; press black 11
again to do it, anything else (or let go of HOME) to take the question back.

- Reset: the pattern you are on (its steps, locks, lengths, time signature), every mute and solo, and every
  track's engine, sound, MIXER strip, inserts and LFOs, both kits, the delay, the reverb, the master chain and the
  punch-ins' values.
- Also reset (0.4.0): the tempo, the swing and the key, which are the pattern's own: 120, 50 %, SCALE OFF.
- Kept: the other patterns with their own sounds, the chain, the click and record settings, and the FM-1's own
  settings.
- UNDO does not bring the sounds back. Nothing is saved until you press SAVE, so the project picker's LOAD still
  brings back what you saved last.

![HOME held](img/overlay-home.png)

**Mute drums:** hold HOME and press OCT+ for the kit's SOUNDS page (the selected track's kit, else the first KIT
track). The black keys mute its 11 sounds (lit: playing, dim: muted; while a sound is soloed only the soloed ones
light), the white keys 1-11 solo them (several at once play together; tap again to clear). OCT- or letting go of HOME goes back. A muted sound plays nothing from the
steps, but its key still sounds it, so you can still edit and record it.

**Mute timing:** GLO's PERFORM bank (in the SONG section), K1 MUTE AT: NOW, NEXT BAR or PATTERN (when the pattern
comes round, where a queued pattern starts). It counts for every mute and solo, tracks and kit sounds. A waiting
change blinks its key until it lands; tap it again to cancel. Hold SEQ with HOME for the opposite on that tap (NOW
waits for the pattern; NEXT BAR and PATTERN go at once). Stopped, every change is at once.

**Mutes per pattern (0.3.9):** the same bank's K2, **MUTES**: PROJECT or PATTERN.

- PROJECT (how a project starts, and how every older project opens): one set of mutes for the whole project.
- PATTERN: each pattern has its own track mutes and its own kit sound mutes. Solos stay the project's. The HOME
  and SOUNDS pages then name the pattern in their title: A1 MUTE 1-12, A1 TRACK 1.
- You mute as before. A tap changes the pattern that is playing, and only that one.
- When another pattern takes over (one you picked, or the chain's next), its mutes start with its first step. A
  mute still waiting for NEXT BAR or PATTERN at that moment lands on the new pattern and stays with it.
- An empty pattern starts with nothing muted. A pattern with no steps does not keep its mutes when you leave it.
- COPY PATTERN and PASTE bring the pattern's mutes. CLEAR PATTERN clears them; UNDO right after brings them back.
- Turn MUTES to PATTERN and the mutes that are on become the playing pattern's. Turn it back to PROJECT and the
  mutes that are on stay, for every pattern; each pattern's own are kept for the next time you choose PATTERN.
- An export (see Export and backup) plays each pattern with its own mutes; a muted track has no stem there.
- MUTES is saved with the project. After you save a project with 0.3.9, older firmware cannot open it.

**Key velocity and scale keys:** GLO's PERFORM bank. K3 **KEY VEL** (one knob since 0.3.11): PLAYED plays the
FM-1's keys as hard as you hit; turn it right for 1-127 and every key plays at that velocity (MIDI in always keeps
its own). K4 **KEYS**: PIANO, or
SCALE: on a melodic track the 16 white keys play the scale set on GLO's KEY+TIME bank (SCALE, ROOT) in order, from the
root in octave 3 (no scale: the major scale on the root); OCT- / OCT+ move them an octave, the black keys rest.
Chords, the arp and recording follow the note you hear.

## Length and reset

Each track has its own **LEN** (1-64 steps) and **RESET** (OFF, or 1-128 since 0.3.13), set on HOME (K3, K4) or GLO's TRACK bank
(K1, K2), side by side. LEN is how many steps the track plays before it goes round. RESET is when it starts over at
step 1, counted in the pattern's steps from the start, whatever its length.

- RESET OFF (the default): the track goes round on its own. A 3-step track against a 16-step beat drifts: its first
  step lands somewhere new every bar, and comes back in line after 3 bars.
- LEN 3, RESET 16: the track plays 1 2 3 1 2 3 1 2 3 1 2 3 1 2 3 1, then starts again at 1 with the bar. The same
  3-step figure, in line with every bar.
- LEN 16, RESET 6: only steps 1-6 play, over and over.
- LEN 48, RESET 80: steps 1-48, then 1-32, then from the top: a long phrase that comes round every 5 bars.

**SCOPE** (GLO's TRACK bank, K4) says what LEN, RESET and DOUBLE act on: TRACK (the default) the selected track,
ALL every track at once (the knobs then say ALL LEN and ALL RST; DOUBLE doubles every track of 32 steps or fewer).
It is saved with the project. GLO's TRACK bank draws each track's LEN as a bar and its RESET as a line across it.
Conditions count each start at step 1 as a new pass, the reset's too: FIRST plays on the pattern's first pass only.
LAST (0.5.3) plays only on the pattern's last pass before another pattern takes over (one you picked while it
plays, or the chain's next entry); NOT LAST on every other pass. With nothing queued, LAST never plays. Both sit
after 8:8 on EDIT's COND.

## Speed and time signature

Each track's **SPEED** is on GLO's TRACK bank (K3, beside LEN and RESET). The pattern's time signature, **BEATS**
(K3) over **UNIT** (K4), is on GLO's KEY+TIME bank (in the SONG section, beside SCALE and ROOT).

- **SPEED** (0.3.8): 1/8x, 1/4x, 1/2x, 3/4x, 1x (the default), 3/2x or 2x, picked from a list. At 1x a step is a 16th
  note; at 2x a 32nd, at 1/2x an 8th, at 3/2x a 16th-note triplet, at 3/4x a dotted 16th. A step's length, its
  MICRO nudge, its ratchets and its arp go with the track's speed; swing delays every second step of the track. Live
  record lands a note on the track's own step. With SCOPE ALL the knob says ALL SPD and sets every track.
- The pattern ends when its longest track has played through: a 16-step track at 1/2x takes as long as 32 steps at
  1x. RESET still counts 16th notes from the pattern's start. Turn SPEED while it plays: the track goes on from
  where it would be at the new speed.
- **BEATS** 1-16 over **UNIT** 4, 8 or 16 (4/4 the default). A step stays a 16th note; a bar is BEATS x 16 / UNIT
  steps: 12 in 3/4, 14 in 7/8, 64 at most. The click, the count-in, MUTE AT NEXT BAR, the step strip's marks (a
  brighter line on every beat, a taller one where a bar starts) and the rates named in bars (an LFO's 1 BAR, the
  delay's 1 BAR, a punch-in's 1 BAR) follow it. A page still shows 16 steps.
- Changing it: a track whose LEN was a whole number of bars keeps that many bars (4/4 to 3/4: 16 becomes 12, 32
  becomes 24); any other LEN stays, and so do the steps past the new length. HOME + black 5 (UNDO) brings the old
  signature and lengths back.
- The signature is the pattern's, saved with it. An empty pattern takes the signature of the pattern you came from.
- A project saved by 0.3.7 or older loads as it was, every track at 1x in 4/4. After you save it with 0.3.8, older
  firmware cannot open it.

## Record live

- **REC, then PLAY** (from stopped): a **count-in** of one bar of clicks first (GLO's TEMPO bank, K4: COUNT-IN OFF, 1 BAR
  or 2 BARS). The screen counts the beats down with a big number; then the pattern plays from step 1 and records what
  you play (REC puts the keys in PLAY KEYS mode by itself; MIDI in records too). A hit in the last half step before the downbeat is early, not lost: it lands
  on step 1. With MIDI clock in (CLOCK EXT) there is no count-in: the clock starts the pattern.
- **REC while playing** punches in at once, no count-in. PLAY without REC plays as always.
- **One UNDO takes back a whole take** (0.3.13): everything recorded from REC on (or PLAY with REC lit) until REC
  goes off or the pattern stops, notes and knob moves alike. Hold HOME and press black 5.
- **The click** (GLO's TEMPO bank, K2 and K3): CLICK OFF, REC ONLY (the default: during the count-in and while recording) or
  ALWAYS, and its LEVEL. The first beat of each bar is higher. It goes straight to the output: not into the FX, the
  pattern or MIDI out. With CLICK OFF the count-in is silent (the screen still counts).
- **Checking dropouts.** Turn SELECT to the last bank on GLO, DEVICE. XRUN counts missed audio blocks,
  STEAL counts voices reused to play new notes and CORES shows how many cores ran the last block.
  When XRUN increases, try fewer inserts. If notes cut short, try a smaller chord or shorter releases.
  The message at the bottom suggests an adjustment for the last warning.
- **CPU MODE** (GLO's DEVICE bank, the last one; the FM-1's own setting, kept for every project and across power-offs, saved
  when you stop): **LOW LAT** (the default since 0.2.6) plays with no added delay. **POWER** hands the sends and the
  whole master chain to the second core and plays everything 5.8 ms (one block) later; on the FM-1 it did not give
  more room (0.2.5's test), so it stays an experiment. Turning it while playing fades over one block. In POWER the
  click, MIDI out and MIDI clock run 5.8 ms ahead of the sound you hear; exports never have the delay. Since 0.2.12,
  in LOW LAT, the DELAY and REVERB are worked out one block behind the dry sound and corrected for it: echoes land
  where they always did, and the reverb's PRE delay is shortened to match (with PRE under 6 ms the reverb starts up
  to 5.8 ms later). 0.2.12 also tries a safety block on the output (so a busy chord change does not click): every
  sound is 5.8 ms later than before. Since 0.2.14 MIDI out and the clock wait that block too, so gear synced to
  the FM-1 hears it where it did before 0.2.12. An FM-1 that
  ran 0.2.5 on POWER comes back on LOW LAT once; choose POWER again and it stays.
- **CLK OFS** (GLO's MIDI bank, K3, beside CLOCK and CLK OUT; the FM-1's own setting like CPU MODE: kept for every
  project and across power-offs, saved when you stop): a sync trim in milliseconds, -50 to +50, 0 by default.
  - **The FM-1 leads (CLOCK INT):** it moves the FM-1's MIDI out (notes, clock, start and stop) against the FM-1's
    own sound: + sends it later, - earlier. At 0, MIDI out is about 3 to 5 ms ahead of the sound (as it was before
    0.2.12), so try +4 if the other machine sounds early. Earlier stops at -6: MIDI cannot leave before its sound
    is worked out, so -6 to -50 all do the same.
  - **The FM-1 follows (CLOCK EXT):** it moves the FM-1's steps against the clock coming in: + later, - earlier.
    The FM-1's own sound comes out 14.5 ms after the clock on average (11.6 to 17.4): **-15 lines the FM-1 up
    with the master**. Earlier works from the second step on (the first step after Start cannot sound before its
    clock) and reaches half a step at most; after a sudden tempo jump give it two or three steps.
- **QUANT** (GLO's GROOVE bank, K3) is the grid notes snap to as you record: OFF (as played, with the micro-timing), 1/16,
  1/8 or 1/4. **STRENGTH** (K4; 0-100 %, 100 at first) moves a note that share of the way to the nearest grid point
  (dim while QUANT is OFF).
- **HOME + black 10 (QUANTIZE)** applies the grid and strength to the notes already on the track (every sound of a
  KIT, with their p-locks), or to the held steps only. Again pulls them closer; HOME + black 5 (UNDO) reverts it.
  Two notes on one step: the louder stays. With QUANT OFF it says QUANT OFF and does nothing.

## Live chords, strum and arp

In PLAY KEYS mode (SEQ off) a melodic track's keys can play a whole chord, or run an arp, from one key. The settings
are the track's own (saved with the project, and with each pattern's sounds), on the ARP page's four banks (ARP opens
on LIVE CHORD; press it again for STRUM, LIVE ARP, GATE+TAPER, then FOLLOW, see Chord follow and COND):

- **LIVE CHORD:** K1 **CHORD**, a picklist (0.4.2: chords of up to six notes): OFF; IN KEY: TRIAD, 7TH, 9TH, 11TH,
  13TH, built from GLO's SCALE and ROOT, so every key gives its chord in the key; TRIADS: MAJ MIN SUS2 SUS4 POWER
  OCT; 6 + 7: 6 MIN6 MAJ7 MIN7 DOM7; 9THS: ADD9 MIN ADD9 MAJ9 MIN9 DOM9; 11 + 13: DOM11 MIN11 MAJ13 DOM13 MIN13 (the
  same shape on any key). The big chords are voiced the way they are usually played: DOM11 has no third, the 13
  chords no 11th, and IN KEY's 11TH drops its third where the two would clash. K2 **NOTES** (1-6): how many of the
  chord's notes play, counted from the root up (1: the root alone, a bass line on a chord track). K3 **VOICING**
  (CLOSE, SPREAD: wide and open, DROP: the second note from the top an octave down), K4 **INVERT** (-3..+3: each +
  moves the lowest note up an octave, each - the highest down).
- **STRUM** (0.4.2: every engine and MIDI tracks, the chords you play and the chords in steps): K1 **TIME** (0-250
  ms for the whole chord; 0: together), K2 **MODE** (UP low note first, DOWN, ALT a chord each way, RANDOM), K3
  **SHAPE** (0 even; right: the gaps close up toward the end; left: they open out), K4 **HUMAN** (small random
  differences in timing and level). They are parameters like a sound's: hold a step and turn one to give that
  step's chord its own strum. A ratchet strums every hit (ALT: up, down, up, down); an arp is not strummed. With TIME
  above 0 it also strums several keys pressed together and a chord over MIDI in (0.4.3); the first note sounds at once.
- **LIVE ARP:** K1 **ARP** (OFF, ON while you hold keys, LATCH: it keeps running after you let go; the next keys
  you play replace its notes), K2 **MODE** (UP, DOWN, UPDN, RAND, ORDER as played; 0.5.3: CONV from the outside notes inward, DIVG from the
  middle outward, PINKY the top note between every other, THUMB the bottom note between every other, WALK one note
  up or down at a time), K3 **RATE** (1/4 1/8 1/8T 1/16
  1/16T 1/32), K4 **OCTAVES** (1-4).
- **GATE+TAPER:** K1 **GATE**, the arp's (5 % short and staccato .. 100 % legato); K2 **TAPER**, the strum's (left:
  each later note softer; right: the first ones).
- A knob the others switch off is dimmed: NOTES, VOICING and INVERT with CHORD OFF; MODE, RATE, OCTAVES and GATE
  with ARP OFF; STRUM's SHAPE with TIME 0.
- One key plays its chord; several keys each play theirs. With ARP on the arp plays the held notes (or their
  chords): the first note at once, then in time with the pattern and with the track's swing, each note struck
  again (one key's note too, repeated at RATE). Stopped, it runs on its own at the tempo, so you can try it out.
- **Recording** (REC) takes what you hear: a chord lands on its step with all its notes (a step holds six since
  0.4.2), the arp's notes land one by one on their steps (QUANT and STRENGTH as for played notes). An arp faster
  than a step (1/16T, 1/32) becomes that step's own arp instead: its chord the notes you held, the same mode, as
  long as you held them.
- Every engine plays six notes at once but STRINGS (four) and BASS (two): there a bigger chord's last notes take
  over from its first; NOTES picks which ones play.
- A KIT ignores CHORD and ARP. On a MIDI track the chord, its strum and the arp go out as MIDI notes. A fixed KEY
  VEL plays the arp at that velocity too.
- Saves: a project from 0.4.1 or older opens and plays as it was (a STRINGS track's own STRUM becomes the track's).
  Once saved by 0.4.2, older firmware cannot open it (OLD PROJECT).

The ARP page shows the chord on the keyboard with its notes' names, and the arp's notes in the order they play (the
one sounding in green, as wide as GATE), with LATCH's lamp lit while it holds the arp with no key down.

## Feel: swing types and LOCK (0.5.3)

GLO's **FEEL** bank sits right after GROOVE (GLO until the title says TEMPO, then SELECT two clicks right). Its picture
shows 16 steps where the selected track's swing puts them over the straight grid, and a LOCK lamp for each track.

- **K1 TYPE** is the project's swing shape: STRAIGHT (every second 16th late: the swing as it always was), 16 SHUF
  (a rolling 16th shuffle), 8 SHUF (the 8ths swing, the 16ths between follow), TRIPLET (toward the triplet grid),
  LAZY (a late snare on 2 and 4, the hats a little early) or DRUNK (small pushes and pulls on every step, the same
  every loop). SWING on GROOVE (or HOME + K2) is how much: at 50 % nothing moves, at 75 % the full shape.
- **K2 TRK TYPE** is the selected track's own shape: GLB follows TYPE. TYPE is dimmed while no track would hear it,
  TRK TYPE while the track's swing is 50 %.
- **K3 LOCK** (ON / OFF, per track) repeats the track's dice: PROB, a step arp's RAND and WALK, STRUM's RANDOM and
  HUMAN, and the live arp's RAND and WALK. Turn it ON when a loop you hear comes out right: that loop plays again
  every time round. Turn it OFF and the dice roll fresh at once. When other tracks roll dice too, the locked track
  still repeats one fixed loop, but it may not be the exact one you heard.
- The shapes are saved with each pattern's sounds, like the swing amounts. A project from before keeps STRAIGHT.
  RESET ALL turns LOCK off and keeps the shapes. The live arp follows the shape; GATE's SWING and live record's QUANT
  grid keep the straight one.

## Generators: EDIT's GEN banks (0.5.1, 0.5.4)

On a KIT, GEN fills EDIT banks 3–5, directly after PROB. On melodic and MIDI tracks, GEN fills banks
4–6 after ACCENT+SLIDE. A turn plays a **preview** on the selected lane. MAP and BREAK on a KIT can
change three lanes together. The title says PREVIEW: SAVE = COMMIT and SAVE blinks.
**Tap SAVE to keep it** (COMMITTED; the project itself is not saved). Leave the GEN banks (another page, track or
sound, a pattern change) and the lane goes back as it was (NOT COMMITTED). HOME + black 5 (UNDO) takes back one
commit. If you see TOO BIG / NO PREVIEW, the pattern won't fit in undo memory and GEN leaves it alone.

A fast SAVE blink means the generator is previewing. A slow blink means a save is waiting for you to stop.
If both are pending, tap SAVE to commit the preview and keep the queued save. Stop without committing
and the machine saves the earlier pattern. On a KIT, MAP and BREAK show kick, snare and hats together
for the current 16 steps. The highlighted row follows the selected sound.

- **GEN 1 RHYTHM:** K1 **TYPE** (a picklist) picks one fill, and K2-K4 follow it. **EUCLID**: HITS spread evenly,
  ROTATE. **EVERY**: a trig EVERY 2, 3, 4, 6, 8 or 16 steps, ROTATE (EVERY 8, ROTATE 4: the backbeat). **RANDOM**:
  DENSITY, ROTATE, SEED (a new roll). **MAP** (0.5.4): X and Y walk a map of drum grooves, DENSITY how many of the
  part's hits play; on a KIT it writes the kick, the snare and the hats at once (the selected sound takes its own
  part: select a sound to point a part at it), with accents and 32nd pushes. **BREAK** (0.5.4): STYLE (BOOM, LAZY,
  HALF, BREAK, SHUFFLE) writes a hip-hop break on the kick, snare and hats; BUSY adds kicks and hats, GHOST adds
  ghost snares. On a melodic track MAP and BREAK write the kick's part.
- **GEN 2 MOVE:** **SHIFT** moves the lane a step later or earlier, **REVERSE** mirrors it, **INVERT** swaps trigs
  and rests, **MUTATE** makes a small change each detent (also the way to vary MAP and BREAK).
- **GEN 3 HATS** on a KIT writes just the selected sound. Try black key 4 for the closed hat on a fresh kit.
  Press EDIT until GEN 1 RHYTHM, then turn SELECT two clicks right. Turn K3 **GHOST** to 35 and press PLAY.
  The bars show how hard each hit plays. K1 **STRONG** and K2 **SOFT** alternate on steps 1, 3, 5, 7 and so on
  (100 and 70 at first). K3 sets the velocity between those hits, or OFF for rests. All three go up to 127.
  Each turn writes that rhythm through LEN and keeps your timing, ratchets and locks. K4 **ACCENT** marks every
  Nth hit independently. Tap SAVE to keep the preview or leave the GEN banks to cancel.
- **GEN 3 NOTES** (a melodic track): K1 **TYPE**. **RANDOM**: new notes from the project's key and scale (RANDOM is
  the roll, RANGE 1-4 octaves, ACCENT every Nth note). **LOOP** (0.5.4): a short looping line, LENGTH 2-16 steps
  long; CHANGE (0-50 %) lets it drift each time round, SEED picks another line. LOOP uses the RANGE set on RANDOM.
  **LEARN** (0.5.4): a new line that only uses notes and moves the lane already has (SEED: another one). With under
  3 notes it says UNDER 3 NOTES and plays LOOP instead. RANDOM and LOOP keep your rhythm.
  LEARN can also change which steps are rests.
- A step a tool turns off keeps its data: EUCLID down and up again, INVERT or REVERSE twice give the lane back.

## Chord follow and COND (0.5.5)

A melodic track can play in another track's chords, or in the pattern's own progression, **COND**. Its notes stay
as you wrote them; they move as they play.

- **FOLLOW** is on the ARP page's fifth bank (ARP until the title says FOLLOW). K1 **FOLLOW**: OFF, T1-T12 (another
  track; the track itself and KIT tracks are skipped) or COND. K2 **FIT** (dimmed while FOLLOW is OFF): **ROOT**
  moves the whole line with the leader's chord root, the shortest way; **TONES** then moves each note to the nearest
  note of that chord.
- The leader leads with the chord of the last step it played, and keeps it while it rests or is muted. The keys you
  play live and notes in over MIDI do not follow.
- **COND** is GLO's bank after KEY+TIME (from TEMPO, four clicks of SELECT): up to 16 chords for the pattern. K1
  **CHORD** picks which chord the other knobs set; one past the last is NEW. K2 **ROOT**: on NEW, turn right to add
  a chord; turn left past C to remove one. K3 **TYPE** (the live chord's list; IN KEY follows the scale), K4 **LEN**
  4-64 steps in fours (a new chord lasts 16). The progression loops on its own length from the pattern's first step.
- What you hear is what goes out: MIDI tracks send the moved notes, and the export's stems and MIDI file have them.
  In the browser's editor FOLLOW and FIT are in the TRACK tab, COND in PATTERNS.

## ACCENT and SLIDE (0.5.6)

EDIT's third bank on a melodic or MIDI track, **ACCENT+SLIDE**: hold steps (or touch one) and turn K1 **ACCENT** or
K2 **SLIDE** to ON. A KIT skips this bank and goes straight from PROB to GEN 1 RHYTHM.
To accent a drum hit, use K1 on EDIT's first bank.

- **ACCENT** plays the step harder. ACID sweeps sharper and louder, and accents in a row sweep higher each time;
  engines with an accent of their own keep it; ORGAN, FLUTE, CHOIR, TEXTURE and HORN play it 20 velocity louder;
  MIDI sends +20.
- **SLIDE** holds the step's note into the next trig: a gliding voice (ACID, SUB or FLUTE on LEGATO, BASS and VA
  with GLIDE) slides there with no new attack, every other engine plays legato. A slide onto the same note is a tie.
  A slide whose next step does not play holds one step longer.
- The EDIT picture draws a slide as a rising tail; in the browser's editor ACCENT and SLIDE are in the held step's
  strip, and GRID marks a slide.

## Inserts

Turn TYPE while the beat plays to hear each effect at its factory settings. **HEAR  SEL=OK** means
SEL will keep it. When CPU HIGH appears, the previous effect keeps playing. Turn a different knob,
stop playback or wait eight seconds to cancel. Cancelling restores your settings and locks. Switching
effects cuts off the earlier effect's tail.

FX page, the INSERT 1 section's first bank (press FX again for INSERT 2): K1 picks the slot's TYPE from a grouped list (browse, then confirm with FX, SEL
or a white key, like the engine list below; the master's slots, in GLO's MASTER section, confirm with GLO), the other knobs and the
next bank are its values. Besides SAT CLIP CRUSH (DRIVE), COMP DUCK (DYNAMICS), EQ3 DJ FILTER (TONE), CHORUS (MOTION), TAPE
VINYL (LO-FI), seven more:

- **FUZZ / FOLD** (DRIVE): MODE FUZZ (up to 48 dB), RECTFY (the octave up: SHAPE half .. full wave) or FOLD (a
  wavefolder); SHAPE, TONE, GATE (a gate before the fuzz: dying notes sputter), MIX, LEVEL.
- **TRANSIENT** (DYNAMICS): ATTACK +- (snap a drum up or soften it), SUSTN +- (the tails), SPEED, CLIP, MIX, OUT.
- **PHASER** (MOTION): RATE (4 BAR .. 1/32 locked to the song, then free Hz), DEPTH, CENTER, FDBK +-, STAGES 4-12,
  STEREO (spreads the sides: the track turns stereo), MIX (50: the deepest notches, 100: a wobble).
- **GATE / TREM** (MOTION): MODE GATE (16-step patterns: TRANCE1, OFFBEAT, 3-3-2 .. RANDOM), TREM or PAN, RATE 1 BAR ..
  1/32 on the song's grid, PATTRN, SHAPE (square .. sine), DEPTH, SWING (TRACK: the track's), SMOOTH (the edges).
- **RING MOD** (MOTION): FREQ (0.5 Hz: a tremolo .. 5 kHz: metal), FINE, KEY (x1/2 .. x4 the track's last note),
  MODE RING / AM, SHAPE, SWEEP (+-2 octaves a bar), MIX.
- **SAMPLER** (LO-FI): an old sampler's colour: BITS (12 by default), RATE 39K .. 8K with its filters' darkness,
  SPEED (+N semitones: as if sampled fast and played back down, the pitch kept), DRIVE, NOISE, MIX.
- **CODEC** (LO-FI) gives a beat the sound of a low-bitrate MP3. Pick it after SAMPLER on a track, or in
  GLO → MASTER 1 for the whole mix. Leave K3 **GLITCH** at 0 % and K4 **MIX** at 100 %. Start with K2
  **AMOUNT** at 60 % for the original 0.5.11 sound. Listen for the shimmer on held chords and the way the
  hats break up while the bass stays steady. Turn AMOUNT up to 80 %, then 100 %, for more grain and
  sharper flashes of treble. Raise GLITCH for short dropouts. Lower MIX to bring back the clean attacks,
  or set it to 0 % to hear the dry signal.

## Punch-in FX (hold FX)

While FX is held the 16 white keys are momentary effects, on while held. Page 1: 1 STUTTER, 2 TAPSTOP (a tape
stop), 3 LOWPASS, 4 HIPASS, 5 CRUSH (a bitcrusher), 6 BRAKE (a record slowing down), 7 CHOP (a gate), 8 DROP (the
pitch falls), 9 FREEZE (an echo that holds), 10 REVERSE, 11 RADIO, 12 PUMP (sidechain), 13 OCT DN, 14 WOBBLE,
15 HALF (half time), 16 ROLL. **OCT+** flips the keys to page 2 (**OCT-** back): 1 SCRATCH, 2 BK SPIN (a backspin),
3 SPIN-UP, 4 THROW (into the delay), 5 WASH, 6 ECH OUT (an echo out), 7 RISER, 8 KILL L, 9 KILL M, 10 KILL H (cut
the lows, mids, highs), 11 JET, 12 VOWEL, 13 RING, 14 GRAIN, 15 OCT UP, 16 DOUBLE (double time). The lit OCT button
points to the other page. Each has one name everywhere on the FM-1 (0.3.11): the one written here.

- **Latch**: hold FX for more than 2 seconds and the layer stays open after you let go (the screen says LATCHED, the FX
  button glows at half brightness). The keys still play only while held, so one hand plays them and the other turns
  the knobs. A tap of FX closes it; so does a page's button (SEL, ENV, LFO, EDIT, GLO, ARP: its page opens) and
  HOME (0.4.1). A quick tap of FX without the latch still opens the FX page.
- **Knobs**: K1-K4 set the values of the punch-in held, or the one touched last (its keys' bar and its name are
  underlined; the knob strip shows its 4 values). Turn them while it plays: it follows smoothly. The values are kept
  per effect and saved with the project. Choices of more than 3 (STUTTER's RATE, ROLL's PATTRN ...) show a list.
- FX + ALGORITHM picks where they play, shown in large type as the TARGET: MASTER or a track. From MASTER the first
  click right is the track you are on, then on by one; left goes down to TRACK 1, then MASTER. With REC on while playing, they are written into the
  pattern's step-FX lane with the values they had (turning the knobs later does not change what was recorded);
  FX + black 7 clears the lane.
- **Step-entering punch-ins**: in the layer, touch a punch-in's key, then press **SEQ**: the white keys are now steps
  1-16 of that punch-in's step-FX lane (the screen says STEP FX and its name; OCT- / OCT+ page through 17-64). Tap a
  step to put it there for a step (with its current knob values), tap it again to take it out; hold a step and tap a
  later one for one long entry over both; hold steps and turn K1-K4 to give those entries their own values. Lit half
  bright: this punch-in; dim: another one. **SEQ** again goes back to the punch-in keys. Works stopped or playing,
  and HOME + UNDO takes the last edit back.
- LOWPASS and HIPASS are a DJ's filter: pressed, they glide in from open to CUTOFF; turn CUTOFF while holding to
  sweep. HALF and DOUBLE work on 8ths from the next beat (playing).
- **Punch-in levels.** While you hold a key or play a step effect, the FM-1 uses the original sound as a
  level reference. STUTTER follows the average level as it repeats. On a track, THROW, WASH and ECH OUT
  follow LEVEL and PAN. At LEVEL 0 the track sends no new sound to these effects. On MASTER, THROW
  and WASH include their returns in the level check. Existing tails can still ring out after release.
  Filters, KILLs and stops can make the sound quieter. LEVEL on FREEZE, OCT DN and OCT UP sets how much of
  the added layer you hear. A punch-in with fewer than four values
  shows them side by side from K1, and the places after them are blank (0.3.11: no empty knob in the middle).
  LOWPASS, HIPASS and RADIO had a DRIVE before 0.3.8 (RADIO keeps its old default drive inside); a project or a
  recorded punch-in from before plays as if it were at that default.
- SCRATCH and BK SPIN work on what just played: they reach back about a third of a second, so open the layer (or
  latch it) a moment before. THROW and WASH send the target into the delay / reverb with the feedback (or decay)
  up while held; the tail rings out after. ECH OUT throws the moment into the echoes and cuts the dry: only the
  tails go on. SPIN-UP's MODE RELEASE holds the record stopped while the key is down and spins it up when you let go.

| Page 1 | K1 | K2 | K3 | K4 | Page 2 | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| STUTTER | RATE | DECAY | PITCH | MIX | SCRATCH | RATE | DEPTH | STYLE | MIX |
| TAPSTOP | TIME | CURVE | DARK | MIX | BK SPIN | TIME | SPEED | CURVE | MIX |
| LOWPASS | CUTOFF | RESO | MIX | | SPIN-UP | TIME | MODE | DARK | MIX |
| HIPASS | CUTOFF | RESO | MIX | | THROW | SEND | FDBK | TONE | TIME |
| CRUSH | BITS | RATE | JITTER | MIX | WASH | SEND | DECAY | DAMP | DRY |
| BRAKE | TIME | DARK | WOW | MIX | ECH OUT | TAIL | THROW | SPACE | CUT |
| CHOP | RATE | DUTY | EDGE | DEPTH | RISER | TIME | NOISE | PITCH | FILTER |
| DROP | TIME | DROP | CURVE | MIX | KILL L | FREQ | DEPTH | RESO | |
| FREEZE | SIZE | LEVEL | DARKEN | DRY | KILL M | LOW | HIGH | DEPTH | |
| REVERSE | SIZE | SWELL | TONE | MIX | KILL H | FREQ | DEPTH | RESO | |
| RADIO | BAND | NOISE | MIX | | JET | RATE | DEPTH | FDBK | MIX |
| PUMP | RATE | SHAPE | OFFSET | DEPTH | VOWEL | VOWEL | RESO | SHIFT | MIX |
| OCT DN | LEVEL | TONE | OCT | DRY | RING | FREQ | SWEEP | SHAPE | MIX |
| WOBBLE | RATE | DEPTH | SHAPE | MIX | GRAIN | SIZE | SPREAD | PITCH | MIX |
| HALF | SPEED | TONE | MIX | | OCT UP | LEVEL | TONE | OCT | DRY |
| ROLL | PATTRN | START | RISE | FADE | DOUBLE | TONE | MIX | | |

![The punch-in layer, latched: page 1](img/overlay-punch.png)
![Page 2 (OCT+)](img/overlay-punch2.png)

## Chain patterns into a song

1. Press **GLO** until the title says CHAIN (from GLO's first bank: three more presses; GLO goes TRACK, TEMPO, the
   master, CHAIN).

   ![The CHAIN bank, empty](img/page-chain-empty.png)

2. Pick a pattern with **PRESETS**, turn **K2 (LENGTH)** one click right: it joins the chain. Do it again for each
   pattern in order; the same pattern twice plays twice.

   ![A chain of four](img/page-chain.png)

3. Turn **K1 (CHAIN)** to ON and press **PLAY**: it starts at the first one and runs through them, round and round.

   ![The chain playing: the entry playing is lit](img/page-chain-play.png)

- K2 left takes the last one off (a quick turn left empties the chain). K3 (ENTRY) picks an entry, K4 (PATTERN)
  changes it (both dim while the chain is empty). Up to 16 entries; the chain is saved with the project.
- While it plays, PRESETS still picks a pattern: it plays next and the chain carries on from there. A pattern that
  is not in the chain plays and stays, and the screen says CHAIN PAUSED; pick one that is in it to carry on.
- CHAIN OFF: PLAY plays the pattern on PRESETS, as before.

## Program change

On GLO's MIDI bank (in the SONG section), **K4 (PRG CHG)**: IN lets a program change (0-63, any channel) pick pattern A1-D16, OUT sends
one on channel 16 whenever the pattern changes, BOTH does both. It is the FM-1's own setting (OFF at first), kept
across projects.

![PRG CHG on the MIDI bank](img/page-prg.png)

## Save and presets

**Name a project.** Hold HOME and tap SAVE. K1 selects a slot and K2 selects SAVE.
Turn K4 one click to enter A, K3 one click to move right and K4 two clicks to enter B.
Tap SAVE to keep AB or HOME to cancel. A name has up to eight characters drawn from A–Z, 0–9,
spaces and hyphens. The name travels with the backup. Older projects appear as UNTITLED.
The picker shows the selected slot's saved name, tempo, starting pattern, number of stored patterns
and free bank bytes. The NAME line is the name you'll save.

**Before replacing a project**, check the slot and name. SAVE asks again when you choose another
occupied slot, start NEW over a saved project, restore a backup to the slot you're using or boot
without loading its contents. Press SAVE again to replace the saved copy, or HOME to leave it intact.
After restoring to the current slot, choose LOAD to play the restored project.

- **Tap SAVE** to save the project. If SAVE is blinking fast, that tap commits the GEN preview first.
  If no save is already queued, tap again to save the project. During playback a save waits until you stop
  because writing to flash briefly silences the audio. SAVE blinks slowly while it waits. Tap during
  the slow blink to cancel. Protected slots still need confirmation at the stop.
- **HOME + SAVE**: the project picker. PRESETS or K1 picks the slot (01-04), K2 the action (LOAD, SAVE, NEW, CLEAR),
  SAVE does it; a page button or HOME cancels. The keys do nothing while it is open. While playing it says STOP
  FIRST and stays open: stop, then press SAVE again. **LOAD and NEW ask first when you have unsaved changes**
  (0.3.11): UNSAVED, SAVE = LOAD 02, and the list says UNSAVED CHANGES WILL BE LOST; SAVE again does it, anything
  else takes the question back. Projects are empty (no starter beat), so **NEW** and **CLEAR**
  differ only in the saved slot. **NEW** starts an empty project in the slot you picked and leaves that slot's
  saved copy alone until you SAVE ("NEW PROJECT 03, NOT SAVED YET": LOAD still brings the saved one back).
  **CLEAR** empties the saved slot now: on the slot you are in (NOW) what plays becomes empty too ("CLEARED 01,
  SLOT AND PROJECT EMPTY"); on another slot only that saved slot goes and what plays stays ("SLOT 03 EMPTY,
  PLAYING IS KEPT"). CLEAR asks first: "CLEAR 03? SAVE = YES"; SAVE again does it, anything else takes it back. The screen shows the
  4 slots (used or empty, NOW the one you are in). From 0.1.6 the FM-1 keeps **4 projects** (it had 8): the room
  went to the firmware. Keep more on the computer (Export and backup, below). 0.1.6 erases the projects saved under
  0.1.5 once, at its first start; presets and settings stay.
- **How much fits** (0.3.6): a project's 64 patterns share 40,000 bytes. A pattern takes room only for what you
  put in it: an empty one takes none, a plain hit about 1 byte, a note about 2, a p-lock about 2. Since 0.3.6 a
  pattern you played by hand takes about half the room it did: a 4-bar pattern of 108 played notes takes 314 bytes
  (573 before), and a busy programmed one (an 11-sound beat and 5 melodic tracks of 16 steps, 50 p-locks) 492
  (565). All 64 patterns of a project can be that busy, with room to spare. A very dense one (64 steps, 300
  p-locks) takes about 1,400 bytes: 28 of those fit. DOUBLE no longer doubles the bytes: 2 played bars doubled to 4
  take about half as much again (p-locks still count twice).
  When the patterns no longer fit, the FM-1 says MEMORY FULL as you leave the pattern that grew, and stays on it
  with everything you put in, stopped or playing (the pattern chain waits on it); SAVE says MEMORY FULL and does
  not save; a new ENGINE or insert TYPE on a track with p-locks can say MEMORY FULL too (its p-locks in the other
  patterns need room), and then nothing changes. Clear steps, p-locks or a pattern you no longer need, then try
  again.
- **1.0** adds project names. Saving writes format 25, even if you leave the name blank.
  Keep a backup in the original format if you plan to return to earlier firmware.

**Earlier releases**

- **0.3.6** opened earlier projects in the same room or less. Firmware through 0.3.5 cannot open a 0.3.6 save.
- **0.5.8:** a project saved by 0.5.1 or older opens and plays as it did (a WAVETABLE track on VA, see More
  engines). The swing shapes start on STRAIGHT, LOCK and FOLLOW OFF, no step has a SLIDE, no pattern a COND. After
  you save it with 0.5.8, older firmware cannot open it: it says OLD PROJECT and leaves the save alone.
- **0.5.9:** no change to a save. A kit sound on one of the four new hats (SNICK, FIZZ, CHICK, SWISH) plays a KICK
  on older firmware.
- **0.5.10:** no change to a save. CHICK and SWISH play quieter at the same LEVEL: about 5 dB at 44K, and far
  quieter at 22K and 11K, where 0.5.9 played them much too loud. If you turned them down to fit, turn them back up.
- **0.5.11** adds CODEC without changing the save format. Use 0.5.11 or later to hear CODEC on a saved beat.
- **0.5.12** keeps your saved CODEC settings. AMOUNT sounds smoother on existing beats. Only GLITCH adds
  random dropouts.
- **0.5.13** adds movement and grain to CODEC even with GLITCH at 0 %. Saved settings stay the same.
  For a smoother sound on an existing beat, lower AMOUNT or MIX.
- **0.5.14** restores the original CODEC sound through 60 % AMOUNT and pushes it harder above 60 %.
  Saved values stay the same. Beats from 0.5.12 and 0.5.13 can sound rougher, and GLITCH uses the original
  dropout timing again.

![The project picker](img/overlay-picker.png)
- **SEL + PRESETS** (hold SEL, turn PRESETS) on a KIT track: browse the kits (9 factory kits, then your own); each
  detent loads one. Your kit as it was when you started turning is kept as **EDITED**, the entry before the first
  kit (0.3.11): turn back to it and nothing is lost. (Back past EDITED: ENGINE..., see More engines.) Presets are kits only (0.2.3: the sound
  presets are gone): on any other track SEL + PRESETS is the engine picker and SEL + SAVE says NO PRESETS. A new
  track or engine starts from the engine's own sound; shape it on SEL, ENV and LFO, and the project keeps it.
- **SEL + SAVE** on a KIT track: name and save the kit as a preset: K1 the letter's place, K2 the letter, K3 or
  PRESETS the slot (10 of them); SAVE stores it. Kits saved under 0.2.2 or older come along at the first start; sound presets saved
  there do not (a sound in a saved project stays: the project keeps every track's values).

## Your own defaults (0.4.1)

On the site, the DEFAULTS pad sets what a new project and an empty pattern start from on your FM-1: KEY VEL and its
LEVEL, the tempo, swing, scale and root, a pattern's LEN and time signature, GLB RATE and GLB GRIT, the click and
count-in, QUANT, MUTE AT, MUTES, KEYS, and the engine on each track. Plug the FM-1 in, press LINK, open DEFAULTS, set
the values and press SEND while the FM-1 is stopped: the screen says DEFAULTS, SAVED. From then on NEW, CLEAR, RESET
ALL and every empty pattern start from them. FACTORY (pressed twice) removes them. The project you are playing is
never changed, and a project made with your defaults plays the same on any FM-1.

## Edit in your browser

Open the site in a browser with Web MIDI. The REMOTE editor needs r10.groove 1.0.0 or newer.
Older firmware can still use PANEL. Back up your projects before updating.
Plug the FM-1 in, press LINK and open REMOTE to edit the current pattern. On a melodic instrument, open
PAGES to try two starting sounds. Each immediately changes the engine controls on that track.
Your notes, locks, filter and effects stay in place. Save a copy before trying sounds.
UNDO can take back a note edit but cannot bring back the old engine settings.

Choose GRID (every track's steps, 16 a page, LEN and SPEED in each row, the STEP FX lane last, the selected track's pages below), ROLL (a melodic track's
notes as a piano roll), PAGES, MIXER (a kit opens into its drums), PATTERNS (the 64 patterns, the chain, the song),
PUNCH (the 32 punch-ins as pads, played live) and PANEL (the FM-1's screen and panel, to press by hand). An edit there
happens on the FM-1 at once, and UNDO is the FM-1's; saving stays on the FM-1 (SAVE). The guide's Edit in your browser
section has every gesture and key.

## Export and backup

Finish a GEN preview or KIT model audition before backing up the current project. A backup of a
saved slot still reads the saved copy. Keep an original backup before upgrading. Once saved by 1.0,
a project uses format 25, which earlier firmware cannot open.

### In the browser

1. Press **LINK** and open [PROJECTS](https://r10makesbeats.github.io/r10.groove/#projects).
   Choose **Current**, then **Save .r10g**. Repeat for each occupied slot. Current includes unsaved edits.
   Keep each copy separately, even when two projects share a name. An empty pattern list can still belong
   to a saved project with custom sounds.
2. To make audio and MIDI files, pick the patterns, loop count and sample rate, then press **Export**.
   Leave **Master FX on stems** off to mix the stems yourself. The master WAV always includes the master chain.
3. To bring a project back, open **File** and select one .r10g. Stop the FM-1 and choose **Check slot**.
   If occupied, use **Download previous** to keep the old copy or **Cancel** to choose a different slot.
   Confirm **Write** or **Replace** only when ready. Keep USB connected until the slot is verified.
4. Restoring a slot leaves the current project in memory. To play the restored copy, hold **HOME**,
   tap **SAVE**, choose the slot with **K1**, set **K2** to **LOAD** and tap **SAVE**.
   If verification was interrupted, read the destination slot before attempting another write.

Project files exclude device settings, user defaults and the separate kit library.
See [compatibility and recovery](FLASHING.md#project-compatibility-and-recovery) before rolling back.

### From a Mac

Connect the FM-1 over USB. Backups and exports work with r10.groove 0.1.6 or later.
Stop playback before restoring a project.

```sh
tools/export_project.sh                    # the project playing now: backup + stems + MIDI
tools/export_project.sh --slot 2           # saved slot 2 instead
tools/export_project.sh --backup-only      # just the backup file (.r10g)
tools/export_project.sh --file "current.r10g" --loops 8 --rate 48000   # render a backup again, no FM-1 needed
tools/export_project.sh --restore "current.r10g" --slot 3              # a backup back into slot 3 (stopped)
```

The export lands in `~/Music/r10.groove exports/<name> <date>/` (`--out DIR` elsewhere): the backup `<name>.r10g`
first, a `README.txt` (tempo, swing, scale, the tracks, each pattern's length), and for every pattern with steps a
folder `P01` .. `P64` (A1 .. D16 on the FM-1):

- `master.wav`: the whole mix through the master chain, as the FM-1 plays it.
- `T1 KIT.wav`, `T2 BASS.wav` ...: each track alone, with its own share of the delay and the reverb (the snare's
  reverb is in the snare). By default before the master chain: the stems add up to the mix before the master's EQ,
  COMP and LIMITER (`--master on` runs each stem through the master chain on its own).
- `T1 KIT/kick.wav`, `T1 KIT/snare.wav` ...: each kit sound alone, with its own sends.
- `pattern.mid`: the notes as they played (swing, ratchets, arps, chance), kit sounds as drum notes on channel 10,
  each track on its own channel.

Each file is the pattern played 4 times (`--loops N`), longer when tracks of odd lengths (or RESETs) need it to line up again;
the loop before plays first, so the reverb and delay tails are in the file and it loops cleanly. The files are
24-bit at 44,100 Hz (or `--rate 48000`), exactly on the tempo grid of a DAW. The rendering runs on the Mac with the
firmware's own code, so it sounds like the FM-1 (one difference: the FM-1's MASTER knob is not applied).

The remote page (`tools/remote_web.sh`) has **BACKUP** (downloads the `.r10g`) and **RESTORE** (pick a file and a
slot) too; the stems come from the command line.

**Load-test projects** (0.2.3): `tools/make_loadtests.sh [OUTDIR] [--render]` builds eight backups on the Mac, with the
firmware's own code (`tools/loadtests.c`), into `~/Music/r10.groove exports/load-tests/` by default; restore one into
a slot to stress the FM-1 or to hear whether everyday use runs clean. The filenames below identify the
tests. Use HOME + SAVE to give a restored project a short name on the FM-1.

- `cpu-max.r10g`: all 12 tracks on internal engines (a 22-sound kit, BASS, SUB, KEYS, ORGAN, MALLETS, VA, FM2,
  a second VA with sync, sub and noise, STRINGS, CHOIR, BRASS), 4-note chords held over each other, two inserts a track, both sends
  up, the master's slots, EQ, COMP and LIMITER busy, 44 kHz, 95 BPM: far over a core on purpose, to watch the
  governor steal and shed voices, the meter flash and the XR count.
- `dense-beat.r10g`: a busy boom-bap / trap beat in C minor (90 BPM, swing 58): hat ratchets, ghost snares,
  conditions, a sub-bass line with PITCH locks, min9 keys with arp steps, a pad, a filtered lead, bells, eight step-FX
  punch-ins, 4 patterns of 32 and 64 steps with 180-300 locks each. A listening test too.
- `64-patterns.r10g`: all 64 patterns filled (lengths 8-64, sparse to busy, locks), the bank a few bytes short of full:
  switch patterns while playing; add a note, and leaving that pattern says MEMORY FULL.
- `seq-torture.r10g`: polymeter (5 to 64 steps), ratchets of 8 with ramps, x8 step arps, micro-timing at both ends,
  every condition, 4-note chords, live arps set, a 1/32 kit at 170 BPM, MIDI notes on channel 12.

Three everyday songs, the kind of thing you would make on the box (listening tests too: in key, peaks around -6 to
-3 dBFS). Each uses all 12 tracks on internal engines (a second KIT for extra percussion on track 8), with parts that
come and go, chords of 3-4 notes and 4-5 inserts:

- `lofi.r10g`: boom-bap / lo-fi in D minor, 86 BPM, swing 60: Dm9, Gm9, Bbmaj7, Am7. Kit with ghost snares, finger
  bass, tine keys at 22 kHz GRIT through TAPE, a strings pad, vibes, vinyl and rain beds; B adds a flute counter
  line, choir oohs, a sub under the bass and bells. COMP on the kit, SAT on the bass, SAMPLER on the master. 2 x 32.
- `trap.r10g`: trap in F harmonic minor, 140 BPM half time: a SUB sub bass that slides (LEGATO, GLIDE, PITCH locks), hat
  rolls of 2-4, bells over a choir pad ducked by the kick, keys arp; B brings a flute line, trombone stabs, a
  VA pad and glock. SAT on the sub bass, CLIP on the kit, CHORUS on the lead, the master's COMP harder; a ROLL
  punch-in in A, a TAPE STOP at B's end. 2 x 32.
- `soul.r10g`: soul / jazz sample-style in Eb major, 92 BPM: verse (64 steps: keys, organ, upright bass, flute),
  hook (64: strings, choir oohs, trumpet stabs, vibes, the sub doubling the bass, a cabasa), break (32: organ stabs,
  vibes, congas and bongos). CHORUS on the keys, TAPE on the strings, EQ3 on the brass, COMP on the kit, TAPE on the
  master, the master's COMP as glue.

One stress test that is still a song (0.4.4), to measure the CPU with everything busy and to listen to:

- `stress-12.r10g`: F minor, 88 BPM, swing 54: Fm9, Dbmaj9, Bbm9, C7b9, three patterns of 32 that switch engines
  through their own sounds. A: a 22-sound kit (the FX family, SHELL and EDGE among them), BASS, SUB at 22 kHz, tine
  keys at 22 kHz GRIT and PIANO in six-note chords strummed up and down, bowed STRINGS, CHOIR at 22 kHz, HORN stabs
  with PITCH ENV, a VA lead at its dearest (sync, the sub, noise), ENSEMBLE, MALLETS and a vinyl
  bed at 11 kHz. B: ORGAN, CHIMES, a strummed HARP, muted BRASS, an FM2 lead, a VA pad, FLUTE and two kits of 11.
  C: A's sounds with the punch-ins on the keys' track. Inserts on every track (SAMPLER, TAPE, PHASER, VINYL, CRUSH,
  GATE, DJ FILTER among them), both sends busy, SAMPLER and TAPE on the master, step-FX punch-ins from both pages,
  some stacked. Over a core on the governor's estimate on purpose: it steals as it plays.

The script also checks each one as the FM-1 loads it (a save right after writes the same bytes) and prints each
pattern's peak, the governor's CPU estimate per core and the most voices sounding at once
(`app/build/host/r10.groove_mkload --check FILE` does it for any backup); `--render` writes each pattern's
`master.wav` (2 loops) under `renders/`. On the FM-1, a track that was a MIDI track (8 and 12 in a new project) keeps
ROUTE at MIDI after you pick an engine: turn ROUTE to INT to hear it (the generator does).

## More engines

**Switching a track's engine:** hold SEL and turn PRESETS on the track (or GLO's ENGINE bank, K1 ENGINE). A grouped
list opens (DRUMS: KIT; BASS: BASS, SUB, ACID; KEYS: PIANO, KEYS, ORGAN, MALLETS; SYNTH: VA, FM2, HORN (0.4.0: one to
three reeds through a horn's body, SPREAD from a unison to a chord); ORCH: STRINGS,
ENSEMBLE, BRASS, FLUTE, CHOIR; OTHER: TEXTURE, MIDI). Turning only moves the cursor: nothing changes yet, and you can
let go of SEL. **Confirm** with SEL, the page's button (GLO) or any white key (SEL/KEY = OK on the screen); turn
another knob, press another button or wait 8 s to **cancel**. On a KIT track SEL + PRESETS browses the kits: turn back
past the first kit and EDITED to **ENGINE...** for the same list. The track takes the engine's defaults, a starting point to
shape on SEL, ENV and LFO; its LFO destinations and p-locks follow by name where the new engine has them. A third
KIT is refused (KIT SLOTS FULL: 2 kit slots, and a 22-sound kit takes both).

- **PIANO** (0.2.20): a felt upright, soft and close, for lo-fi and boom-bap chords. FELT is the practice felt
  between the hammers and the strings (up: darker, a rounder strike, a shorter ring; 0: bare hammers); TONE tilts it
  from close and dark to open; DECAY is how long the strings ring; STRIKE (0.5.0) where the hammer meets them,
  bright and glassy toward 0, hollow and dark toward 100 %. AGE is an
  old instrument: the strings of a note drift apart and beat, and each key sits a little out, always the same way.
  HAMMER mixes in the knock of the action at each strike, PEDAL the soft thud of the damper and the key at each
  note-off: both are silent at 0. VEL is how much playing harder opens the tone. The top octave and a half has no
  dampers, as on a real one: those notes ring on. The damper is ENV's amp REL (0.5.0): a track you switch to PIANO
  gets a REL of 517 ms (since 0.2.21) so the damper and PEDAL are heard; a REL you have set yourself is kept. Six
  notes at once.
- **ACID** (0.5.6): a squelchy mono bass: WAVE (SAW or SQR) into a resonant filter. CUTOFF and RES set the
  filter (RES sings at the top), ENVMOD how far each note sweeps it open and DECAY how long the sweep lasts. ACCENT
  is what an accented step does: louder, with a sharper sweep, and accents in a row sweep higher each time. DRIVE
  is clean at 0. GLIDE (0-500 ms) is the slide's time. MODE LEGATO slides a note held into the next, RETRIG strikes
  every note, POLY plays chords. Give its steps ACCENT and SLIDE on EDIT's ACCENT+SLIDE bank (see ACCENT and SLIDE).
  The note's release is ENV's amp REL.
- **SUB:** a tonal sub bass for bass lines; play legato (hold a note into the next) and GLIDE slides, RETRIG strikes
  every note, POLY plays chords; WAVE from sine to rounded square, HARM to hear it on small speakers.
- **ORGAN:** a drawbar organ for gospel and soul chords: the nine drawbars on SEL's first banks, PERC on a fresh
  chord, VIB for the scanner's vibrato and chorus.
- **MALLETS:** marimba, vibes, kalimba, steel pan, glock and xylophone for lo-fi melodies; HARD is the mallet, RESON
  the tube under the bar, TREM the vibes' motor. Two bells too (0.2.18): CHIMES, a tubular bell, and BELL, a small
  cast bell with its minor third; on them RESON is the low hum under the note and HARD how bright the strike is.
  SPREAD (0.5.0) moves the overtones: down draws them toward the note (rounder), up spreads them out (a gong's
  shimmer).
- **VA** (0.2.18): turn GLIDE up (SEL's last engine bank, before TUNE) and the synth plays one note at a time, sliding to each new one
  in that time. G MODE LEGATO slides only when you hold one note into the next; RETRIG slides every note and
  starts its envelope again. GLIDE at 0 is the chord synth it always was. Lock GLIDE on a step for a slide there.
- **REL on BRASS, FLUTE, CHOIR and bowed STRINGS** (0.2.18): ENV's amp REL now fades these as it does every other
  sound (they used to stop a moment after the key however long REL was); the tone darkens as the note goes.
- **REL on BASS, KEYS, PIANO, MALLETS and plucked STRINGS** (0.5.0): their own release knobs are gone; ENV's amp REL
  is the damper: short stops the string or the bar the way a hand does, long lets it ring out. SUS is grey on them
  (the notes fade by themselves). The freed places: BASS BODY (a hollow wooden body), KEYS RING (how long the bell
  and the strike ring), PIANO STRIKE, MALLETS SPREAD. A project from before plays as it did: its RELs are set to
  the release it had when it loads.
- **ENSEMBLE:** a 70s string machine for slow pads: VIOLIN / VIOLA / CELLO set the tone, DEPTH and RATE its lush
  ensemble (ENV's AMP ATTACK and RELEASE bring the slow swell).
- **FLUTE:** flute, low flute, pan pipe, recorder and whistle; hold a note into the next and it slurs there (MODE
  LEGATO), BREATH is the air, OVERBL lifts it to the octave, CHIFF the attack's spit, VIB the breath vibrato.
- **CHOIR:** sung pads: VOWEL from OO through AH to EE and a closed MM hum, GENDER from a men's section to a women's,
  SIZE 1-4 singers, SOFT for a slow, breathy entry.
- **WAVETABLE** went in 0.5.2 (its tables were a tenth of the flash, needed for what comes next). A project saved
  with a WAVETABLE track loads with that track on **VA** (two saws, VA's other values at their defaults, OCT kept),
  keeping its level, pan, sends, inserts, envelopes, filter, LFOs and steps; its locks and LFOs on WAVETABLE's own
  knobs go (OCT's move to VA's OCT). Save it again to keep it that way.
- **STRINGS** (0.2.15): MODE picks the instrument: **BOWED** (a section or a solo), **PIZZ** (the plucked mode it
  always had), and five plucked ones: **NYLON** and **STEEL** guitars, a clean **ELECTRIC**, a **HARP** (it rings
  on after you let go) and a **KOTO** (a hard pluck bends the note; VIB is its wide vibrato). The knobs mean the
  same on all of them: SIZE the body (ELECTRIC: the pickup, bridge to neck), ONSET the pluck (nail or pick .. the
  finger's pad), BRIGHT, POS where the string is plucked, ENSEM a second string beside it, NOISE the finger, DECAY
  the ring. To strum a chord use the track's **STRUM** (ARP's second bank, 0.4.2: every engine has it; STRINGS' own
  STRUM and DIR are gone, and a project that used them keeps its strum there). STRINGS plays four notes at once.
- **TEXTURE:** a lo-fi bed to hold under a loop: vinyl crackle, tape hiss and hum, rain, room tone, radio static,
  fire; hold a note to keep it running (one bed a track), DENSITY for more crackle, MOTION for drift.

## Pitch envelope (0.3.13)

Press **ENV** until the title says PITCH ENV (melodic tracks; a KIT and a track out over MIDI have none). Turn K1
**AMOUNT** to +12 and play a key: the note starts an octave up and falls onto its pitch. K3 **DECAY** is how long the
fall takes, K4 **CURVE** how it bends (to the right: fast, then slow), K2 **ATTACK** makes it travel to AMOUNT first
and then come back. AMOUNT goes from -48 to +48 semitones; at 0 the envelope is off. Hold a step and turn AMOUNT to
give only that note a drop. In a project made before 0.3.13 CURVE starts at 0 (a straight line): turn it to +50 for
the usual shape.

## Tune and vibrato

SEL's last bank is **TUNE** (press SEL again to jump to it): K1 **PITCH** (-24..+24 semitones) and K2 **FINE**
(-100..+100 cents) tune
the whole track (a KIT: they are K2 and K3 of its KIT bank and move every drum together, on top of each one's own TUNE; a MIDI track: whole semitones transpose
the notes, the rest goes out as pitch bend over **BEND RNG** (GLO's ENGINE bank, K4; set it to your synth's, 2 by default). Both
lock per step: lock PITCH -12 on a step for a drop. For a **vibrato**, LFO page: DEST **FINE** (the list's TRACK
group: OFF, PITCH, then FINE), DEPTH about 10 (+-20 cents), RATE about 5 Hz; DEST **PITCH** at DEPTH 1 is a wide one
(+-half a semitone). Changing a track's engine keeps the LFOs and locks that the new engine can take (by name: TONE
stays TONE; a drum's PITCH or TUNE becomes the track's PITCH); the rest turn OFF.

## Lo-fi rate

GLO's LO-FI bank (the third bank of GLO's TRACK section: press GLO, then two clicks of SELECT right from TRACK): K1 RATE plays the track's sound at 44, 22 or 11 kHz (GLB: the
project's), K2 GRIT how it comes back: CLEAN is just darker, GRIT keeps the aliasing and the steppy images (the
sampler crunch). K3 and K4 set the project's own: GRIT for every track on GLB; RATE is a ceiling for every track
(each plays at the lower of its own RATE and the project's: the project at 11K pulls every track to 11 kHz, at 44K
it leaves a 22K track at 22 kHz; GLB follows the project). A lower rate also costs less CPU: about two
thirds at 22 kHz, half at 11. The header shows 22K or 11K after a lowered
track's engine. A change reaches the next notes; hold a step and turn RATE to lower just that note.

## The header and messages

The % after **CPU** is the measured load of the busier core. It turns orange once the audio has run out of time since
power-on, and flashes while the machine is over its budget with nothing left to cut. Since 0.2.13 it also flashes
for a moment whenever the machine made room: a new note always sounds, and when it would not fit, the oldest notes
go first (released ones, then the oldest held, with a short fade). A project far over the machine is muted for a
quarter second at a time (longer if it keeps happening) while the meter flashes: take an FX or a track out. Messages appear for a moment in
a box over the page; warnings (STOP FIRST, MEMORY FULL, UNSAVED, RESET ALL?, a FAILED) have an orange frame. "SAFE START" at power-on:
the last start failed, so an empty project plays and your saved one is untouched (docs/FLASHING.md).

**The battery (0.3.8)** is at the right end, right of a thin line: a cell and its charge beside it in %, in steps
of 5. It is the only % there without a name: the other one says CPU. For the first two seconds after power-on, and
after you plug or unplug a computer's cable, the cell is hollow with no number while the FM-1 takes its readings.

- **On the battery** the number only goes down: playing loud pulls the battery's voltage down for a moment, and the
  number does not jump back up after. At 15% and under the cell and the number turn orange; at 10% the message LOW
  BATTERY appears once, and the music plays on.
- **Plugged into a computer** a small plug stands left of the cell, and the number is still there: it is what the
  battery reads with the cable in. On a full battery that is 100%. **While the battery charges it reads high**: do
  not take it for the charge until you unplug. It does not say whether the battery is charging. Pull the cable and
  the battery's own number is back in two seconds; just off the cable it reads a little high and comes down to
  where it belongs over the next minutes.
- **On a wall charger or a power bank** there is no plug mark, because the FM-1 cannot tell that one is there. The
  number is not the charge there either: it stays where it was, or reads high if you switched on while charging.
  For a fresh number, unplug, then switch the FM-1 off and on.

The number is an estimate from the battery's voltage: expect it to be a few points off, more in the middle of the
charge. Since 0.3.8 the pattern, the tempo, the lamps and the CPU % sit further left to make room. A KIT's preset
name shows its first letters there (the whole name is on the KIT's page), and it and the 22K / 11K tag step aside
while a pattern is queued.
