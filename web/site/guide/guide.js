// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
/* The r10.groove user guide (firmware 0.2.24), mounted into a panel of the site's page.
 * mountGuide(el, { section }) renders it into el and returns { show(section), destroy() }.
 * Sections: start, controls, screen, engines, fx, projects, combos ("engines/piano", "controls/home" pick inside).
 * Sources: docs/FIRST-PLAY.md, docs/DESIGN.md and app/src (the control map ctl/nav.c, the engines' tables). */

const esc = s => String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
/* escaped text with two marks: [X] a key you press or turn (glow), {X} a key you hold (sky) */
const fmt = s => esc(s).replace(/\[([^\]]+)\]/g, '<b class="g-k">$1</b>').replace(/\{([^}]+)\}/g, '<b class="g-h">$1</b>');
const IMG = n => `img/${n}.png`;
const img = (n, alt, cls = "g-img") => `<img class="${cls}" src="${IMG(n)}" alt="${esc(alt)}" width="240" height="240" loading="lazy" decoding="async">`;
let MOUNTS = 0;

/* ------------------------------------------------------------------ sections (the chooser is a grouped list) */
const SECTIONS = [
  ["START", [["start", "Quick start"]]],
  ["LEARN", [["controls", "Controls"], ["screen", "The screen"]]],
  ["SOUND", [["engines", "Engines"], ["fx", "FX"]]],
  ["MORE", [["projects", "Projects"], ["combos", "Every combo"]]],
];
const SECTION_IDS = SECTIONS.flatMap(([, l]) => l.map(([id]) => id));

/* ------------------------------------------------------------------ START: one line + one big screenshot a step */
const STEPS = [
  ["STEPS", "[SEQ] lit: tap white keys. Kick hits.", "page-kit", "The KIT page on track 1: the kick selected, its drum and curves, steps on the strip"],
  ["PLAY", "Press [PLAY].", "screen-playing", "The kit playing: the header, the KIT view, the step strip, the knob values"],
  ["SOUND", "Turn [ALGORITHM] to a track, press [SEL], turn [K1-K4].", "page-sel", "The SOUND page on the BASS track: a bass guitar picture, STYLE OCT DECAY BRIGHT on the knobs"],
  ["RECORD", "[SEQ] off, [REC], then [PLAY]: play the keys.", "page-prg", "GLO's REC bank: QUANT 1/16, STRENGTH 100 %, COUNT-IN 1 BAR"],
  ["MUTE", "Hold {HOME}, tap white keys 1-12.", "overlay-home", "HOME held: mute keys 1-12 lit for the tracks playing, the tools on the black keys"],
  ["PUNCH IN", "Hold {FX}, hold a white key.", "overlay-punch", "The punch-in layer, latched: 16 effects on the white keys, LP FILTER's values on the knobs"],
  ["SONG", "[GLO], [SELECT] to CHAIN: line patterns up.", "page-chain-play", "GLO's CHAIN bank playing: A1 A2 A2 A4, the entry playing lit"],
  ["SAVE", "Stop. {HOME} + [SAVE], pick a slot, [SAVE].", "overlay-picker", "The project picker: slot 01 NOW, slots 02-04 empty, DO SAVE"],
];

/* ------------------------------------------------------------------ CONTROLS: the panel's layers */
const KIT = ["KICK", "SNARE", "CLAP", "C HAT", "O HAT", "LO TOM", "MD TOM", "HI TOM", "RIM", "COWBEL", "SHAKER"];
const WN = ["F3", "G3", "A3", "B3", "C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5", "D5", "E5", "F5", "G5"];
const BN = ["F#3", "G#3", "A#3", "C#4", "D#4", "F#4", "G#4", "A#4", "C#5", "D#5", "F#5"];
const PUNCH1 = ["STUTTER", "TAPE STOP", "LP FILTER", "HP FILTER", "BITCRUSH", "VINYL BRAKE", "GATE CHOP", "PITCH DROP", "ECHO FREEZE", "REVERSE", "LOFI RADIO", "SC PUMP", "OCT DOWN", "WOBBLE", "HALF TIME", "ROLL"];
const PUNCH2 = ["SCRATCH", "BACKSPIN", "SPIN-UP", "DUB THROW", "WASH", "ECHO OUT", "RISER", "KILL LOW", "KILL MID", "KILL HIGH", "JET", "VOWEL", "RING", "GRAIN", "OCT UP", "DOUBLE TIME"];
const nums = (n, f) => Array.from({ length: n }, (_, i) => f(i));
/* a layer: hold = controls held first; b = buttons {NAME: text}; k = knobs {NAME: [label, text]};
 * w / bl = white / black keys [label, text] (null: unused); quiet = legend only for keys with a text */
const LAYERS = [
  { id: "panel", grp: "KEYS", tab: "The panel", how: "Nothing held", shot: "page-step",
    intro: "The left knobs move around. K1-K4 edit what the screen shows. The keys enter steps or play notes.",
    k: { MASTER: ["VOLUME", "The output."], SELECT: ["BANK", "The page's next four values."], PRESETS: ["PATTERN", "A1-D16. Playing: waits for the end."],
         ALGORITHM: ["TRACK", "Track 1-12."], KNOB1: ["VALUE", "The four values on the screen."], KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    b: { FX: "Tap: FX page. Hold: punch-ins.", SEL: "Sound page. Hold: kits or engines.", ENV: "Filter + envelopes.", LFO: "LFO 1-3.",
         EDIT: "The step: VEL LEN MICRO PROB ...", GLO: "Mixer, track, MIDI, record, master, chain.", HOME: "Hold: mutes, copy, undo, tempo.",
         SAVE: "Tap (stopped): save.", ARP: "Live chord + live arp.", SEQ: "Keys: steps or notes.", PLAY: "Start / stop.", REC: "Arm recording.",
         "OCT-": "Steps or octave down.", "OCT+": "Steps or octave up." } },
  { id: "step", grp: "KEYS", tab: "Step entry", how: "SEQ lit (how it starts)", shot: "page-kit",
    intro: "White keys are steps 1-16. Tap: a trig on or off, at full velocity.",
    b: { SEQ: "Lit: step entry.", "OCT-": "The 16 steps before.", "OCT+": "The next 16 (to 64)." },
    k: { ALGORITHM: ["TRACK", "The track on the keys."] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap: trig on / off. Hold + turn: a lock." : ""]),
    bl: KIT.map((s, i) => [s, i === 0 ? "KIT: pick the sound to edit, and hear it." : ""]),
    notes: ["22-sound kit: OCT- + OCT+ together flips sounds 1-11 / 12-22.", "Softer hits: VEL on EDIT, or a lock."] },
  { id: "play", grp: "KEYS", tab: "Play keys", how: "SEQ off", shot: "screen-playing",
    intro: "27 keys from F3, like a keyboard. REC on while playing: what you play records.",
    b: { SEQ: "Off: play keys.", "OCT-": "Octave down.", "OCT+": "Octave up.", REC: "On + playing: notes go on the steps.",
         ARP: "A chord or an arp from one key.", GLO: "PERFORM, K4 KEYS: PIANO or SCALE." },
    k: { ALGORITHM: ["TRACK", "The track you play."] },
    w: WN.map((n, i) => [n, i === 0 ? "Notes from F3." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["KIT: black keys and white 1-11 play its sounds.", "MIDI in plays and records the same."] },
  { id: "scale", grp: "KEYS", tab: "Scale keys", how: "GLO › PERFORM, K4 KEYS = SCALE", shot: "page-glo",
    intro: "White keys play the project's scale from the root. No wrong notes. Black keys rest.",
    b: { GLO: "GLOBAL bank: SCALE, ROOT. PERFORM bank: KEYS.", SEQ: "Off: play keys.", "OCT-": "Octave down.", "OCT+": "Octave up." },
    k: { KNOB4: ["KEYS", "PIANO or SCALE (PERFORM bank)."] },
    w: nums(16, i => [["R", "2", "3", "4", "5", "6", "7"][i % 7], i === 0 ? "Scale steps from the root (R)." : ""]),
    notes: ["No scale set: the major scale on the root."] },
  { id: "lock", grp: "EDIT", tab: "P-locks", how: "Hold steps, then turn", hold: ["W0", "W4"], shot: "page-edit",
    intro: "Hold one or more steps, turn K1-K4 on any page: the value is locked on those steps.",
    b: { SAVE: "Hold SAVE + turn: clear that lock.", EDIT: "Per step: VEL LEN MICRO PROB, COND RATCH RAMP ACCENT.",
         SEL: "TUNE bank: PITCH, FINE, NOTE.", GLO: "LO-FI bank: RATE for one note." },
    k: { KNOB1: ["LOCK", "Turn while steps are held."], KNOB2: ["LOCK", ""], KNOB3: ["LOCK", ""], KNOB4: ["LOCK", ""] },
    w: nums(16, i => (i === 0 || i === 4) ? ["HELD", i === 0 ? "Held steps take the lock." : ""] : null),
    notes: ["NOTE (SEL's TUNE bank, K3): the step plays its own note. Not on a KIT.", "A lock glows on the knob; the step gets a violet dot."] },
  { id: "rec", grp: "EDIT", tab: "Record", how: "Stopped: REC, then PLAY", shot: "page-prg",
    intro: "A count-in, then the pattern records what you play. REC while playing: in at once.",
    b: { REC: "Arm recording.", PLAY: "With REC: count-in, then record.", SEQ: "Off: play keys.",
         GLO: "REC bank: QUANT STRENGTH COUNT-IN. CLICK bank: CLICK LEVEL.", HOME: "HOME + black 10: quantise." },
    k: { ALGORITHM: ["TRACK", "The track you record."] },
    bl: [null, null, null, null, ["UNDO", "HOME + black 5: undo a take."], null, null, null, null, ["QUANT", "HOME + black 10: pull notes to the grid."], null],
    notes: ["A hit just before the downbeat lands on step 1.", "MIDI clock in: no count-in."] },
  { id: "live", grp: "EDIT", tab: "Live arp", how: "SEQ off · ARP: LIVE CHORD, again: LIVE ARP", shot: "page-arp", quiet: true,
    intro: "One key plays a chord or runs an arp. Each track keeps its own.",
    b: { ARP: "LIVE CHORD, again: LIVE ARP.", SEQ: "Off: play keys.", REC: "Records what you hear.", PLAY: "Playing: the arp locks to the grid." },
    k: { ALGORITHM: ["TRACK", "Each track keeps its own."],
         KNOB1: ["MODE", "UP DOWN UPDN RAND ORDER. CHORD bank: CHORD."], KNOB2: ["RATE", "1/4 .. 1/32. CHORD bank: VOICING."],
         KNOB3: ["OCTAVES", "1-4. CHORD bank: INVERT."], KNOB4: ["GATE", "Short .. legato. CHORD bank: ARP OFF ON LATCH."] },
    w: WN.map((n, i) => [n, i === 0 ? "One key: its chord. ARP on: the arp runs the held notes." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["LATCH: the arp runs on after you let go.", "A KIT ignores it. A MIDI track sends it as notes."] },
  { id: "home", grp: "HOLD", tab: "Hold HOME", how: "Hold HOME, then press", hold: ["HOME"], shot: "overlay-home",
    intro: "White keys mute tracks 1-12. Black keys are the tools.",
    b: { HOME: "Hold.", SAVE: "The project picker.", "OCT-": "SOLO page: white 1-12 solo.", "OCT+": "SOUNDS page: the kit's sounds.", SEQ: "+ a mute: the other MUTE AT." },
    k: { KNOB1: ["BPM", "Tempo."], KNOB2: ["SWING", "Swing."], KNOB3: ["PATTERN", "Pattern."], KNOB4: ["LEN", "The track's length, 1-64."] },
    w: nums(16, i => i < 12 ? ["MUTE " + (i + 1), i === 0 ? "Lit: playing. Blinking: waiting to land." : ""] : null),
    bl: [["TAP", "Tap tempo."], ["COPY", "The held step, else the page."], ["CP PAT", "Copy the pattern."], ["PASTE", "Paste."],
         ["UNDO", "Undo the last edit."], ["DOUBLE", "Length x2, steps repeated."], ["CLR TRK", "Clear the track."], ["FILL", "Fill on / off."],
         ["CLR PAT", "Clear every track's steps."], ["QUANT", "Quantise the track."], null],
    notes: ["MUTE AT (GLO › PERFORM): NOW, NEXT BAR or PATTERN. Tap a blinking key to cancel."] },
  { id: "sounds", grp: "HOLD", tab: "Kit sounds", how: "Hold HOME, press OCT+", hold: ["HOME"], shot: "overlay-home", quiet: true,
    intro: "Mute and solo the kit's sounds. OCT- or letting go of HOME goes back.",
    b: { HOME: "Hold.", "OCT+": "This page. Again: sounds 12-22.", "OCT-": "Back to the tracks." },
    w: nums(16, i => i < 11 ? [KIT[i], i === 0 ? "White 1-11: solo. Tap again to clear." : ""] : null),
    bl: KIT.map((s, i) => [s, i === 0 ? "Black 1-11: mute. Lit: playing." : ""]),
    notes: ["A muted sound still plays from its key."] },
  { id: "sel", grp: "HOLD", tab: "Hold SEL", how: "Hold SEL, then turn", hold: ["SEL"], shot: "page-sel",
    intro: "Kits on a KIT track, the engine list on the others. Turning only moves the cursor.",
    b: { SEL: "Hold. Press again: OK.", SAVE: "KIT: name and save the kit." },
    k: { PRESETS: ["BROWSE", "Kits (back past the first: ENGINE...) or engines."], KNOB1: ["PLACE", "Kit name: the letter's place."], KNOB2: ["LETTER", "The letter."], KNOB3: ["SLOT", "The kit slot, 1-10."] },
    w: nums(16, i => i === 0 ? ["OK", "Any white key: OK."] : null),
    notes: ["Another knob, another button or 4 s: cancel."] },
  { id: "fx", grp: "HOLD", tab: "Hold FX: page 1", how: "Hold FX (2 s: latched), then hold white keys", hold: ["FX"], shot: "overlay-punch",
    intro: "White keys are 16 effects, on while held. Hold FX 2 s: the layer stays open.",
    b: { FX: "Hold. 2 s: LATCHED. Tap: close.", "OCT+": "Page 2.", REC: "Playing: record into the lane.", SEQ: "Touch a punch-in, then SEQ: its lane." },
    k: { ALGORITHM: ["TARGET", "MASTER or a track."], KNOB1: ["RATE", "The held or last punch-in's values."], KNOB2: ["DECAY", ""], KNOB3: ["PITCH", ""], KNOB4: ["MIX", ""] },
    w: PUNCH1.map((p, i) => [p, i === 0 ? "Hold: on. K1-K4 edit it." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clear the pattern's lane."], null, null, null, null] },
  { id: "fx2", grp: "HOLD", tab: "Hold FX: page 2", how: "Hold FX, press OCT+", hold: ["FX"], shot: "overlay-punch2", quiet: true,
    intro: "Sixteen more: turntable moves, throws, a riser, kills. OCT- goes back.",
    b: { FX: "Hold, or latched.", "OCT-": "Page 1.", "OCT+": "This page.", REC: "Playing: record into the lane." },
    k: { ALGORITHM: ["TARGET", "MASTER or a track."], KNOB1: ["RATE", "Here: SCRATCH's values."], KNOB2: ["DEPTH", ""], KNOB3: ["STYLE", ""], KNOB4: ["MIX", ""] },
    w: PUNCH2.map((p, i) => [p, i === 0 ? "Hold: on. Open the layer a moment before." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clear the pattern's lane."], null, null, null, null] },
  { id: "lane", grp: "HOLD", tab: "Step FX", how: "FX held, touch a punch-in, SEQ", hold: ["FX"], shot: "overlay-punch",
    intro: "Step-enter a punch-in: the white keys are its lane's steps.",
    b: { FX: "Held or latched.", SEQ: "Lit: the lane. Again: back.", "OCT-": "Steps back.", "OCT+": "Steps 17-64.", HOME: "HOME + black 5: undo." },
    k: { KNOB1: ["VALUE", "Hold steps + turn: their own values."], KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap: in or out for a step." : i === 1 ? "Hold a step + tap a later one: one long entry." : ""]) },
  { id: "chain", grp: "SONG", tab: "Chain", how: "GLO, SELECT to the last bank", shot: "page-chain",
    intro: "Patterns in a row make a song. Up to 16 entries, saved with the project.",
    b: { GLO: "Then SELECT to CHAIN.", PLAY: "Runs the chain from the first." },
    k: { PRESETS: ["PATTERN", "Pick it, then K2 right: added."], KNOB1: ["CHAIN", "ON: PLAY runs the chain."], KNOB2: ["LENGTH", "Right: add. Left: drop the last."],
         KNOB3: ["STEP", "Pick an entry."], KNOB4: ["PATTERN", "Change it."] },
    notes: ["A pattern outside the chain pauses it: CHAIN PAUSED."] },
  { id: "save", grp: "SONG", tab: "Save", how: "Stop first · nothing saves by itself", shot: "overlay-picker",
    intro: "SAVE is lit while there are changes. Playing, it says STOP FIRST.",
    b: { SAVE: "Tap: save. In the picker: do it.", HOME: "HOME + SAVE: the picker." },
    k: { PRESETS: ["SLOT", "01-04."], KNOB1: ["SLOT", "01-04."], KNOB2: ["DO", "LOAD SAVE NEW CLEAR."] },
    notes: ["CLEAR asks first: SAVE = YES."] },
];

/* ------------------------------------------------------------------ SCREEN: the pages */
const PAGECARDS = [
  ["page-sel", "SEL (SOUND)", "The engine's picture, moving with the sound.", "4 ENGINE BANKS · TUNE",
   "The SOUND page on BASS: the bass guitar picture"],
  ["page-kit", "SEL ON A KIT", "The pads; the selected drum and its curves.", "DRUM · SOUND · SENDS · TUNE",
   "The SOUND page on a KIT: 11 pads, the kick drum, its decay and pitch curves"],
  ["page-env", "ENV", "The filter's curve, then the envelopes. The dot: the last note.", "FILTER · F ENV · AMP ENV",
   "The ENV page: the amp envelope, ATK DEC SUS REL on the knobs"],
  ["page-lfo", "LFO", "The shape at its depth. The dot: its phase.", "LFO 1 · LFO 2 · LFO 3",
   "The LFO page: a sine LFO to CUTOFF"],
  ["page-fx", "FX", "Inserts, sends, the delay's repeats.", "INSERT 1 2 · SENDS · DELAY · REVERB",
   "The FX page: two empty inserts, the delay and reverb sends, the delay's repeats"],
  ["page-glo", "GLO", "The mixer: 8 strips of 12, with meters.", "MIX · TRACK · LO-FI · MIDI · GLOBAL · REC · CLICK · PERFORM · MASTER · CHAIN",
   "The GLO page's MIX bank: faders and meters for tracks 1-8"],
  ["page-edit", "EDIT", "The step on a time line: hits, length, nudge.", "VEL LEN MICRO PROB · COND RATCH RAMP ACCENT",
   "The EDIT page: step 01 with three ratchets ramping down"],
  ["page-arp", "ARP", "The chord on a keyboard, the arp's notes in order.", "LIVE CHORD · LIVE ARP",
   "The ARP page: held notes on a keyboard, the arp's notes as bars, LATCH lamp"],
  ["page-prg", "GLO › REC", "Record grid, count-in, program change.", "QUANT STRENGTH COUNT-IN PRG CHG",
   "GLO's REC bank: GRID 1/16, COUNT-IN 1 BAR, PRG CHG BOTH"],
  ["page-chain", "GLO › CHAIN", "The song's patterns, the one playing lit.", "CHAIN LENGTH STEP PATTERN",
   "GLO's CHAIN bank: A1 A2 A2 A4, entry 3 selected"],
  ["overlay-home", "HOME", "Mutes and the tools while HOME is held.", "BPM SWING PATTERN LEN",
   "HOME held: mute keys 1-12 and the tool names"],
  ["overlay-punch2", "PUNCH-IN", "Hold FX: 16 effects a page.", "K1-K4: ITS VALUES",
   "The punch-in layer's page 2: SCRATCH to DOUBLE, SCRATCH's values"],
  ["overlay-picker", "PROJECTS", "HOME + SAVE: the 4 slots.", "SLOT · LOAD SAVE NEW CLEAR",
   "The project picker: 4 slots"],
];

/* ------------------------------------------------------------------ ENGINES (app/src/engines/*.c tables; CPU: voice/cost_tables.h, a voice's dearest, % of one core) */
const ENGINES = [
  { id: "kit", nm: "KIT", grp: "DRUMS", voices: "16", cpu: "7.0", img: ["page-kit", "The KIT page: the pads, the kick drum, its curves"],
    what: "Eleven drum sounds, one per black key, each with its own steps.",
    banks: [[["DRUM 1", "by model"], "DRUM 2", "DRUM 3", "DRUM 4"], [["DRUM 5", "by model"], "DRUM 6", "DRUM 7", "DRUM 8"],
            [["MODEL", "46 drums"], "LEVEL", "PAN", ["SIZE", "11 or 22"]], ["SEND A", "SEND B"]],
    tips: ["SIZE 22: 22 sounds, both kit slots.", "A sound's own delay and reverb: bank 4.", "A closed hat chokes the open hat.", "At most 2 KIT tracks."] },
  { id: "bass", nm: "BASS", grp: "BASS", voices: "2", cpu: "5.7", img: ["page-sel", "The SOUND page on BASS: the bass guitar, plucked where PLUCK says"],
    what: "A modelled string bass: finger, pick or slap.",
    banks: [[["STYLE", "FINGER PICK SLAP"], ["OCT", "±2"], "DECAY", "BRIGHT"], ["PLUCK", "PICKUP", "TONE", ["MUTE", "palm mute"]], ["NOISE", ["GLIDE", "slides"], "RELEAS", "VELO"]],
    tips: ["GLIDE up: a note over a held one slides.", "MUTE: short, thumpy notes."] },
  { id: "sub", nm: "SUB", grp: "BASS", voices: "1 (POLY 4)", cpu: "4.2",
    what: "A clean, tonal sub bass.",
    banks: [[["MODE", "LEGATO RETRIG POLY"], ["OCT", "±2"], ["WAVE", "sine .. square"], ["HARM", "small speakers"]], ["DROP", "D TIME", "GLIDE", "CLICK"], ["C TONE", ["DRIVE", "clean at 0"], "TONE", "VELO"]],
    tips: ["LEGATO: hold into the next note, GLIDE slides.", "POLY: chords of 4."] },
  { id: "piano", nm: "PIANO", grp: "KEYS", voices: "6", cpu: "~5.7",
    what: "A felt upright: soft and close, for lo-fi chords.",
    banks: [[["FELT", "darker, rounder"], "TONE", ["DECAY", "the ring"], ["RELEAS", "the damper"]], [["AGE", "drift, beating"], ["HAMMER", "action knock"], ["PEDAL", "damper thud"], "VEL"], [["OCT", "±2"]]],
    tips: ["HAMMER and PEDAL are silent at 0.", "The top keys have no dampers: they ring on.", "A new PIANO track starts with a 517 ms amp REL."] },
  { id: "keys", nm: "KEYS", grp: "KEYS", voices: "6", cpu: "4.6",
    what: "Four electric keyboards: TINE, REED, CLAV, TOY.",
    banks: [[["MODEL", "TINE REED CLAV TOY"], "TONE", ["BARK", "the growl"], "HAMMER"], ["BELL", "DECAY", "RELEAS", ["TREM", "tremolo"]], ["T RATE", "KEYTRK", "VEL", ["OCT", "±2"]]],
    tips: ["BARK: the growl a hard hit adds."] },
  { id: "organ", nm: "ORGAN", grp: "KEYS", voices: "8", cpu: "7.8",
    what: "Nine drawbars, percussion and the scanner vibrato.",
    banks: [[["16'", "0-8"], "5 1/3'", "8'", "4'"], ["2 2/3'", "2'", "1 3/5'", "1 1/3'"], ["1'", ["PERC", "OFF 2ND 3RD"], ["P DEC", "FAST SLOW"], "P LVL"], ["CLICK", "LEAK", ["VIB", "V1-V3 C1-C3"], ["OCT", "±2"]]],
    tips: ["PERC plays on a fresh chord.", "Fewer upper drawbars: cheaper voices."] },
  { id: "mallets", nm: "MALLETS", grp: "KEYS", voices: "6", cpu: "2.5",
    what: "Struck bars and bells: MARIMBA, VIBES, KALIMBA, STEELPN, GLOCK, XYLO, CHIMES, BELL.",
    banks: [[["MODEL", "8 models"], ["HARD", "the mallet"], "POS", "DECAY"], ["DAMP", ["RESON", "the tube"], ["TREM", "the motor"], "T RATE"], ["VEL", ["OCT", "±2"]]],
    tips: ["CHIMES, BELL: RESON is the hum, HARD the brightness.", "The cheapest melodic engine."] },
  { id: "va", nm: "VA", grp: "SYNTH", voices: "4", cpu: "7.2",
    what: "A two-oscillator synth: leads, basses, stabs.",
    banks: [[["WAVE 1", "SAW PULSE TRI SINE"], "WAVE 2", "MIX", "DETUNE"], ["OCT 2", "SEMI 2", "SHAPE", "SUB"], ["NOISE", ["SYNC", "OFF ON"], "SUB OC", "OCT"], ["FINE", ["GLIDE", "one note, sliding"], ["G MODE", "LEGATO RETRIG"]]],
    tips: ["GLIDE at 0: chords. Up: one note at a time.", "SYNC on, raise SEMI 2: a sync lead."] },
  { id: "fm2", nm: "FM2", grp: "SYNTH", voices: "4", cpu: "3.7",
    what: "Two-operator FM: bells, plucks, glassy keys.",
    banks: [["C RAT", "M RAT", "M FINE", "INDEX"], [["ENV", "index env"], "E ATK", "E DEC", "E SUS"], ["FEEDBK", ["M WAVE", "SINE HALF ABS"], "OCT", "FINE"], ["VEL", "KEY"]],
    tips: ["M FINE off 0: bells and metal.", "Short E DEC, ENV up: a pluck."] },
  { id: "wavetable", nm: "WAVETABLE", grp: "SYNTH", voices: "4", cpu: "12.8",
    what: "Morphing wavetables for leads and pads.",
    banks: [[["TABLE", "12 tables"], ["OCT", "±2"], ["POS", "the frame"], "WARP"], [["W MODE", "BEND SYNC MIRROR"], ["UNISON", "1-3"], "DETUNE", "SUB"]],
    tips: ["An LFO on POS: motion.", "UNISON 3 + MIRROR + SUB: the dearest voice."] },
  { id: "strings", nm: "STRINGS", grp: "ORCH", voices: "4", cpu: "9.0",
    what: "Bowed or plucked: BOWED, PIZZ, NYLON, STEEL, ELECTRIC, HARP, KOTO.",
    banks: [[["MODE", "7 instruments"], ["OCT", "±2"], ["SIZE", "the body"], ["ONSET", "the pluck or bow"]], ["BRIGHT", ["POS", "where"], "VIB", "V RATE"], ["V DLY", ["ENSEM", "solo .. section"], "NOISE", "DECAY"], [["STRUM", "0-80 ms"], ["DIR", "DOWN UP ALT"]]],
    tips: ["STRUM spreads a chord like a hand.", "HARP rings on after you let go."] },
  { id: "ensemble", nm: "ENSEMBLE", grp: "ORCH", voices: "6", cpu: "2.5",
    what: "A 70s string machine for slow pads.",
    banks: [["VIOLIN", "VIOLA", "CELLO", "TONE"], [["DEPTH", "ensemble"], "RATE", "BODY", ["OCT", "±2"]]],
    tips: ["Slow AMP ATK and REL: the swell."] },
  { id: "brass", nm: "BRASS", grp: "ORCH", voices: "6", cpu: "7.4",
    what: "Trumpet, horn, trombone, tuba, sax: solo or a section.",
    banks: [[["INSTR", "5 horns"], ["OCT", "±2"], "BRIGHT", "DYN"], ["ATTACK", "BREATH", ["SCOOP", "rise into it"], "VIB"], ["V RATE", "V DLY", ["MUTE", "OPEN STRAIT CUP HARMON"], ["ENSEM", "solo .. 3"]]],
    tips: ["MUTE changes the bell."] },
  { id: "flute", nm: "FLUTE", grp: "ORCH", voices: "1 (POLY 4)", cpu: "4.6",
    what: "Flute, low flute, pan pipe, recorder, whistle.",
    banks: [[["MODEL", "5 pipes"], ["OCT", "±2"], ["MODE", "LEGATO POLY"], "BREATH"], ["TONE", ["OVERBL", "the octave"], ["CHIFF", "the attack"], "VIB"], ["V RATE", "V DLY", "SLUR"]],
    tips: ["LEGATO: hold into the next note, it slurs."] },
  { id: "choir", nm: "CHOIR", grp: "ORCH", voices: "6", cpu: "9.7",
    what: "A small section of singers: vowels and hums.",
    banks: [[["VOWEL", "OO .. EE, MM"], ["OCT", "±2"], ["GENDER", "men .. women"], ["SIZE", "1-4 singers"]], ["SPREAD", "BREATH", "VIB", "V RATE"], [["SOFT", "slow entry"], "TONE"]],
    tips: ["An LFO on VOWEL: a slow morph."] },
  { id: "texture", nm: "TEXTURE", grp: "OTHER", voices: "1", cpu: "4.8",
    what: "A lo-fi bed: vinyl, tape, rain, room, radio, fire.",
    banks: [[["MODEL", "6 beds"], ["DENSTY", "more crackle"], "TONE", "LEVEL"], [["MOTION", "drift"], ["MIX", "events .. noise"]]],
    tips: ["Hold a note to keep it running. One bed a track."] },
  { id: "midi", nm: "MIDI", grp: "OTHER", voices: "-", cpu: "0",
    what: "No sound: the track plays other gear over MIDI.",
    banks: [],
    tips: ["Notes go out on the track's CHAN (GLO › MIDI), USB and wireless.", "TUNE: semitones transpose; the rest is pitch bend over BEND RNG.", "Tracks 8 and 12 start as MIDI."] },
];
const EGROUPS = ["DRUMS", "BASS", "KEYS", "SYNTH", "ORCH", "OTHER"];
const DEFAULT_TRACKS = ["KIT", "BASS", "KEYS", "VA", "FM2", "STRINGS", "BRASS", "MIDI", "ORGAN", "MALLETS", "TEXTURE", "MIDI"];

/* the KIT's 46 drum models (engines/kit_tables.c, kit_analog.c, kit_fm.c, kit_modal.c) */
const CL_K = "TUNE DECAY PITCH PTIME CLICK TONE PUNCH KNOCK", CL_S = "TUNE DECAY BODY SNAP TONE BDECAY PITCH CRACK",
      CL_C = "TUNE DECAY SPREAD COUNT RES TAIL SNAP BURST", CL_H = "TUNE DECAY METAL COLOR RES TICK SPREAD VARY",
      CL_N = "TUNE DECAY RES ATTACK GRAIN RATE TONE VARY", CL_M = "TUNE DECAY PITCH CLICK TONE DAMP SHAPE VARY";
const DRUMS = [
  ["CLASSIC", [["KICK", "A swept sine.", CL_K], ["SNARE", "Shell and wires.", CL_S], ["CLAP", "Noise bursts.", CL_C], ["C HAT", "Metal over noise.", CL_H], ["O HAT", "The same, longer.", CL_H],
    ["SHAKER", "Noise beads.", CL_N], ["TAMB", "Noise jingles.", CL_N], ["GUIRO", "A scrape.", CL_N], ["CABASA", "Noise beads.", CL_N], ["SNAP", "A finger snap.", CL_N],
    ["LO TOM", "Struck modes.", CL_M], ["MD TOM", "Struck modes.", CL_M], ["HI TOM", "Struck modes.", CL_M], ["CONGA", "Struck modes.", CL_M], ["BONGO", "Struck modes.", CL_M],
    ["COWBEL", "Struck modes.", CL_M], ["CLAVE", "Struck modes.", CL_M], ["RIM", "Struck modes.", CL_M], ["TIMBAL", "Struck modes.", CL_M], ["WOODBL", "Struck modes.", CL_M], ["TRIANG", "Struck modes.", CL_M]]],
  ["ANALOG", [["THUMP", "Sine kick; RAMP sweeps in.", "TUNE DECAY RAMP RTIME CLICK NOISE HARM CLIP"], ["BOOM", "Long kick.", "TUNE DECAY RAMP HOLD TICK NOISE DIRT DRIVE"],
    ["KNOCK", "Second kick.", "TUNE DECAY RAMP RTIME DAMP CLICK DRIVE HPF"], ["SMACK", "Snare.", "TUNE DECAY BDECAY BUMP SNAP WIRES RING CLIP"],
    ["HANDS", "Clap with a ROOM.", "TUNE DECAY COUNT RATE HARD RICH ROOM RES"], ["TOCK", "Rim.", "TUNE DECAY RIM RTUNE RLEN TONE BODY DRIVE"],
    ["THUD", "Tom.", "TUNE DECAY RAMP RTIME DAMP CLICK DRIVE HPF"], ["CLANG", "Cowbell.", "TUNE DECAY TONE BODY DAMP BUMP BEAT LINE"],
    ["CLACK", "A double strike.", "TUNE DECAY DUAL HARD SECOND RATIO CLICK BEND"], ["RATTLE", "Maracas.", "TUNE DECAY ATTACK RETURN GRAIN GLEN DAMP RES"],
    ["TIGHT", "Closed hat.", "TUNE DECAY GAP HPF LPF METAL TICK RING"], ["LOOSE", "Open hat.", "TUNE DECAY GAP HPF LPF METAL TICK RING"],
    ["WASH", "Cymbal.", "TUNE DECAY TOP TTUNE SIZE RICH PEAK TDEC"]]],
  ["FM DRUM", [["ZAP", "FM kick.", "TUNE DECAY PITCH PTIME FM RATIO CLICK DRIVE"], ["BEND", "FM tom.", "TUNE DECAY PITCH PTIME FM RATIO CLICK FILTER"],
    ["SPARK", "Snare.", "TUNE DECAY PITCH PTIME NOISE FILTER RES CLICK"], ["CHIP", "Closed hat.", "TUNE DECAY FM RATIO NOISE FILTER RES CLICK"],
    ["GLASS", "Open hat.", "TUNE DECAY FM RATIO NOISE FILTER RES CLICK"], ["SHEEN", "Cymbal.", "TUNE DECAY FM1 RATIO1 FM2 RATIO2 FILTER NOISE"]]],
  ["MODAL", [["SKIN", "Kick; TENS stretches it.", "TUNE DECAY TENS TTIME HAMMER STRIKE MODE2 DAMP"], ["SHELL", "Tom.", "TUNE DECAY RATIO POS SIZE SHELL DAMP HARD"],
    ["TAUT", "Snare with WIRES.", "TUNE DECAY TENS RING WIRES WDECAY HARD TONE"], ["SEEDS", "Shaker.", "TUNE DECAY GRAINS GLEN HARD ATTACK HISS VARY"],
    ["EDGE", "Rim.", "TUNE DECAY CRACK CTONE RIM HEAD SPREAD DAMP"], ["BRONZE", "Cymbal; GRAB chokes it.", "TUNE DECAY BRIGHT RING SPREAD NOISE GRAB STRIKE"]]],
];
const DMOD = DRUMS.flatMap(([f, ms]) => ms.map(([n, w, p]) => ({ f, n, w, v: p.split(" ") })));
const KITS = ["BOOM", "DUSTY", "CRISP", "LATIN", "CIRCUIT", "FM BITS", "MODAL", "MIXTAPE"];

/* ------------------------------------------------------------------ FX (app/src/fx) */
const INSERTS = [
  ["DRIVE", [["SAT", "Soft saturation.", "DRIVE TONE BIAS MODE MIX LEVEL"], ["CLIP", "A clipper: SMOOTH or GRIT.", "DRIVE CEIL KNEE MODE MIX"],
             ["CRUSH", "Bits and rate: aliased.", "BITS RATE MIX"], ["FUZZ", "FUZZ, RECTFY or FOLD.", "MODE DRIVE SHAPE TONE GATE MIX LEVEL"]]],
  ["DYNAMICS", [["COMP", "A compressor: PEAK, RMS, PUNCH.", "THRESH RATIO ATTACK RELEAS MAKEUP MIX MODE"], ["DUCK", "Sidechain from a track or a kit sound.", "SOURCE DEPTH ATTACK HOLD RELEAS CURVE MODE"],
                ["TRANSIENT", "More snap, or a softer hit.", "ATTACK SUSTN SPEED CLIP MIX OUT"]]],
  ["TONE", [["EQ3", "Low, mid, high.", "LOW LFREQ MID MFREQ MID Q HIGH HFREQ"], ["DJ FILTER", "Left: low-pass. Right: high-pass.", "FILTER RESO"]]],
  ["MOTION", [["CHORUS", "1-2 voices, toward a flanger.", "RATE DEPTH WIDTH VOICES FDBK MIX"], ["PHASER", "4-12 stages, synced or free.", "RATE DEPTH CENTER FDBK STAGES STEREO MIX"],
              ["GATE", "Gate patterns, TREM or PAN.", "MODE RATE PATTRN SHAPE DEPTH SWING SMOOTH"], ["RING", "Ring mod or AM.", "FREQ FINE KEY MODE SHAPE SWEEP MIX"]]],
  ["LO-FI", [["TAPE", "Wow, flutter, hiss, age.", "WOW FLUTTR SAT HISS AGE MIX"], ["VINYL", "Crackle, pops, wear.", "CRACKL POPS WEAR RUMBLE HISS"],
             ["SAMPLER", "An old sampler's colour.", "BITS RATE SPEED DRIVE NOISE MIX"]]],
];
const PINS = [
  ["PAGE 1", [["STUTTER", "Beat repeat.", "RATE DECAY PITCH MIX"], ["TAPE STOP", "Slows to a stop.", "TIME CURVE DARK MIX"], ["LP FILTER", "Glides in to CUTOFF.", "CUTOFF RESO DRIVE MIX"],
    ["HP FILTER", "Glides in to CUTOFF.", "CUTOFF RESO DRIVE MIX"], ["BITCRUSH", "Bits and rate.", "BITS RATE JITTER MIX"], ["VINYL BRAKE", "A platter stopping.", "TIME DARK WOW MIX"],
    ["GATE CHOP", "Chops in time.", "RATE DUTY EDGE DEPTH"], ["PITCH DROP", "Pitch dives.", "TIME DROP CURVE MIX"], ["ECHO FREEZE", "Holds a slice.", "SIZE LEVEL DARKEN DRY"],
    ["REVERSE", "Plays it backwards.", "SIZE SWELL TONE MIX"], ["LOFI RADIO", "A small speaker.", "BAND DRIVE NOISE MIX"], ["SIDECHAIN PUMP", "Ducks in time.", "RATE SHAPE OFFSET DEPTH"],
    ["OCTAVE DOWN", "An octave under.", "LEVEL TONE OCT DRY"], ["WOBBLE", "A filter wobble.", "RATE DEPTH SHAPE MIX"], ["HALF TIME", "Slowed 8ths.", "SPEED TONE MIX"],
    ["ROLL", "A drum roll.", "PATTRN START RISE FADE"]]],
  ["PAGE 2", [["SCRATCH", "Back and forth.", "RATE DEPTH STYLE MIX"], ["BACKSPIN", "Spun back.", "TIME SPEED CURVE MIX"], ["SPIN-UP", "Up to speed.", "TIME MODE DARK MIX"],
    ["DUB THROW", "Into the delay.", "SEND FDBK TONE TIME"], ["WASH", "Into the reverb.", "SEND DECAY DAMP DRY"], ["ECHO OUT", "Only tails go on.", "TAIL THROW SPACE CUT"],
    ["RISER", "Noise rising.", "TIME NOISE PITCH FILTER"], ["KILL LOW", "Isolator.", "FREQ DEPTH RESO"], ["KILL MID", "Isolator.", "LOW HIGH DEPTH"],
    ["KILL HIGH", "Isolator.", "FREQ DEPTH RESO"], ["JET", "A flanger.", "RATE DEPTH FDBK MIX"], ["VOWEL", "Two formants.", "VOWEL RESO SHIFT MIX"],
    ["RING", "Ring mod.", "FREQ SWEEP SHAPE MIX"], ["GRAIN", "Grain clouds.", "SIZE SPREAD PITCH MIX"], ["OCTAVE UP", "An octave over.", "LEVEL TONE OCT DRY"],
    ["DOUBLE TIME", "8ths, twice as fast.", "TONE MIX"]]],
];

/* ------------------------------------------------------------------ COMBOS */
const COMBOS = [
  ["MOVE AROUND", [["ALGORITHM", "Pick the track (1-12)."], ["PRESETS", "Pick the pattern (A1-D16)."], ["SELECT", "The page's next bank."],
    ["K1-K4", "The four values on the screen."], ["SEL ENV LFO FX GLO EDIT ARP", "Open a page. Again: its next bank."]]],
  ["PLAY", [["PLAY", "Start / stop."], ["REC", "Arm recording."], ["SEQ", "Keys: steps or notes."], ["OCT- / OCT+", "Step page, or octave."]]],
  ["STEPS + LOCKS", [["White key", "Trig on / off."], ["Black key (KIT)", "Pick the sound, hear it."], ["OCT- + OCT+ (KIT)", "22-sound kit: sounds 1-11 / 12-22."],
    ["{Step} + K1-K4", "Lock the value."], ["{SAVE} + turn", "Clear that lock."], ["{Step} + NOTE", "SEL › TUNE, K3: the step's note."], ["{Step} + RATE", "GLO › LO-FI: one note at 22 or 11 kHz."]]],
  ["SOUND", [["{SEL} + PRESETS", "KIT: kits. Others: the engine list."], ["SEL, white key", "Confirm the list."], ["GLO › TRACK, K3", "ENGINE."],
    ["SEL, last bank", "TUNE: PITCH FINE NOTE."], ["SEL bank 3 (KIT)", "MODEL LEVEL PAN SIZE."], ["SEL bank 4 (KIT)", "The sound's SEND A, SEND B."]]],
  ["RECORD", [["REC, then PLAY", "Count-in, then record."], ["REC (playing)", "In at once."], ["GLO › REC", "QUANT STRENGTH COUNT-IN PRG CHG."], ["GLO › CLICK", "CLICK LEVEL BEND RNG CPU MODE."]]],
  ["LIVE ARP", [["ARP", "LIVE CHORD: CHORD VOICING INVERT ARP."], ["ARP again", "LIVE ARP: MODE RATE OCTAVES GATE."]]],
  ["HOLD HOME", [["{HOME} + white 1-12", "Mute tracks."], ["{HOME} + OCT-", "SOLO page: white 1-12 solo."], ["{HOME} + OCT+", "The kit's SOUNDS page."],
    ["{HOME} + black 1", "Tap tempo."], ["{HOME} + black 2 / 3", "Copy step or page / pattern."], ["{HOME} + black 4", "Paste."], ["{HOME} + black 5", "Undo."],
    ["{HOME} + black 6", "Double the track."], ["{HOME} + black 7", "Clear the track."], ["{HOME} + black 8", "Fill on / off."],
    ["{HOME} + black 9", "Clear the pattern."], ["{HOME} + black 10", "Quantise the track."], ["{HOME} + K1-K4", "BPM SWING PATTERN LEN."],
    ["{HOME} + SEQ + a mute", "The other MUTE AT."], ["{HOME} + SAVE", "The project picker."]]],
  ["PUNCH-INS", [["{FX} + white 1-16", "On while held."], ["{FX} 2 s", "LATCHED."], ["{FX} + OCT+ / OCT-", "Page 2 / page 1."], ["{FX} + ALGORITHM", "MASTER or a track."],
    ["{FX} + K1-K4", "The punch-in's values."], ["{FX} + black 7", "Clear the step-FX lane."], ["{FX}, a punch-in, SEQ", "Its lane on the white keys."]]],
  ["SONG", [["GLO, last bank", "CHAIN LENGTH STEP PATTERN."], ["PRESETS + K2 right", "Add the pattern."], ["K1 ON + PLAY", "Run the chain."]]],
  ["GLO", [["GLO › MIDI", "CHAN CLOCK CLK OUT CLK OFS."], ["GLO › LO-FI", "RATE GRIT GLB RATE GLB GRIT."], ["GLO › PERFORM", "MUTE AT KEY VEL LEVEL KEYS."]]],
];

/* ------------------------------------------------------------------ the module */
export function mountGuide(el, { section } = {}) {
  const uid = "g" + (++MOUNTS) + "-";
  el.classList.add("guide");
  const off = [];                                  /* listeners to remove on destroy */
  const on = (t, ev, f, o) => { t.addEventListener(ev, f, o); off.push(() => t.removeEventListener(ev, f, o)); };
  const $ = s => el.querySelector(s), $$ = s => [...el.querySelectorAll(s)];

  const optgroups = (groups, cur) => groups.map(([g, l]) => `<optgroup label="${esc(g)}">${l.map(([v, n]) => `<option value="${esc(v)}"${v === cur ? " selected" : ""}>${esc(n)}</option>`).join("")}</optgroup>`).join("");
  const pick = (cls, label, groups, cur) => `<label class="g-pick"><span class="lab">${esc(label)}</span><select class="g-sel ${cls}">${optgroups(groups, cur)}</select></label>`;
  const kc = p => {
    if (!p) return `<span class="g-kc g-none"><b>--</b></span>`;
    const [n, h] = Array.isArray(p) ? p : [p, ""];
    return `<span class="g-kc"><b>${esc(n)}</b>${h ? `<i>${esc(h)}</i>` : ""}</span>`;
  };
  const bank = (lab, cells, cls = "") => `<div class="g-bk ${cls}"><span class="g-bn">${esc(lab)}</span>${[0, 1, 2, 3].map(k => kc(cells[k])).join("")}</div>`;
  const notes = l => l && l.length ? `<ul class="g-notes">${l.map(t => `<li>${fmt(t)}</li>`).join("")}</ul>` : "";
  const fact = (lab, html) => `<div class="g-fact"><span class="lab">${esc(lab)}</span><span>${html}</span></div>`;

  el.innerHTML = `
  <div class="plate g-bar">
    <h2 class="g-title px">r10.groove <span>guide</span></h2>
    <div class="lcd g-fw">FW 0.2.24</div>
    ${pick("g-secsel", "Section", SECTIONS.map(([g, l]) => [g, l]), SECTION_IDS[0])}
  </div>

  <section class="g-sec stack" data-sec="start" aria-labelledby="${uid}start">
    <div class="plate g-hero">
      <div class="stack">
        <h2 id="${uid}start">Quick start</h2>
        <p>Eight steps to a beat. Not installed yet? Use ${fmt("[UPDATE]")} on this page.</p>
      </div>
      <div class="chips">${["12 TRACKS", "17 ENGINES", "64 PATTERNS", "4 PROJECTS"].map(c => `<span class="chip">${c}</span>`).join("")}</div>
    </div>
    <div class="plate"><ol class="g-steps">${STEPS.map(([t, line, im, alt], i) => `<li class="g-step">
      <p class="g-line"><span class="g-num" aria-hidden="true">${i + 1}</span><span><b class="g-st">${esc(t)}</b> ${fmt(line)}</span></p>
      ${img(im, alt, "g-img g-big")}</li>`).join("")}</ol></div>
  </section>

  <section class="g-sec stack" data-sec="controls" aria-labelledby="${uid}controls" hidden>
    <div class="plate stack">
      <h2 id="${uid}controls">Controls</h2>
      <p class="g-muted">A layer is what the panel does while a button is held, or while the keys are in a mode.</p>
      ${pick("g-laysel", "Layer", [...new Set(LAYERS.map(l => l.grp))].map(g => [g, LAYERS.filter(l => l.grp === g).map(l => [l.id, l.tab])]), "panel")}
    </div>
    <div class="plate stack">
      <div class="g-layhead"><h3 class="g-laytitle"></h3><div class="g-how"></div><p class="g-intro"></p></div>
      <div class="g-keyleg"><span><i class="g-sw g-sw-h"></i>HOLD FIRST</span><span><i class="g-sw g-sw-p"></i>THEN PRESS / TURN</span></div>
      <div class="g-panelbox" tabindex="0" role="region" aria-label="FM-1 panel picture, scrolls sideways">
        <svg class="g-panel" viewBox="0 0 1000 640" role="img" aria-label="The FM-1 panel"></svg>
      </div>
      <p class="g-scrollhint">Drag or scroll the panel sideways.</p>
      <div class="g-legend"></div>
      <ul class="g-notes g-laynotes"></ul>
    </div>
  </section>

  <section class="g-sec stack" data-sec="screen" aria-labelledby="${uid}screen" hidden>
    <div class="plate stack">
      <h2 id="${uid}screen">The screen</h2>
      <div class="g-anat">
        ${img("page-step", "The kit playing: header on top, the KIT view, the step strip, the knob values at the bottom", "g-img g-mid")}
        <ol class="g-notes g-ol">
          <li><b class="g-k">HEADER</b> track, engine, pattern, tempo, lamps, CPU %.</li>
          <li><b class="g-k">PAGE</b> the big box, live.</li>
          <li><b class="g-k">STEPS</b> the 16 steps on the keys.</li>
          <li><b class="g-k">KNOBS</b> what K1-K4 turn. A lock glows.</li>
        </ol>
      </div>
      <div class="g-facts">
        ${fact("Steps", "Bar height: velocity. White cap: accent. Checker: sometimes. Lines: ratchets. Violet dot: locks. The playing step lights white.")}
        ${fact("Colours", "Each page has one: SEL green, ENV sky, LFO violet, FX teal, GLO lemon, EDIT tan, ARP slate.")}
        ${fact("CPU %", "Orange: the audio ran late since power-on. Flashing: making room.")}
        ${fact("Messages", "Orange frame: a warning. SAFE START: the last start failed; an empty project plays, your save is kept.")}
      </div>
    </div>
    <div class="plate stack">
      <h2>The pages</h2>
      <p class="g-muted">Press a page button, again for its next bank. K1-K4 edit what is shown.</p>
      <div class="g-cards">${PAGECARDS.map(([im, nm, line, banks, alt]) => `<div class="g-card">${img(im, alt)}<span class="g-cn">${esc(nm)}</span><span>${esc(line)}</span><span class="g-cb">${esc(banks)}</span></div>`).join("")}</div>
    </div>
  </section>

  <section class="g-sec stack" data-sec="engines" aria-labelledby="${uid}engines" hidden>
    <div class="plate stack">
      <h2 id="${uid}engines">Engines</h2>
      <p>Switch: hold ${fmt("{SEL}")}, turn ${fmt("[PRESETS]")}, then ${fmt("[SEL]")} or a white key. Or ${fmt("[GLO]")} › TRACK, K3.</p>
      <div class="lcd g-tracks" aria-label="A new project's tracks">${DEFAULT_TRACKS.map((t, i) => `<span><span class="g-dim">${i + 1}</span> ${t}</span>`).join("")}</div>
      ${pick("g-engsel", "Engine", EGROUPS.map(g => [g, ENGINES.filter(e => e.grp === g).map(e => [e.id, e.nm])]), "kit")}
    </div>
    <div class="plate stack g-edetail"></div>
    <div class="g-two">
      <div class="plate stack">
        <h2>Tune</h2>
        <p>SEL's last bank, on every engine.</p>
        <div class="g-bks">${bank("TUNE", [["PITCH", "±24 st"], ["FINE", "±100 ct"], ["NOTE", "a step's note"], null])}</div>
        ${notes(["NOTE: not on a KIT.", "Vibrato: LFO DEST FINE, DEPTH about 10, RATE about 5 Hz."])}
      </div>
      <div class="plate stack">
        <h2>Lo-fi rate</h2>
        <p>GLO › LO-FI: a track at 44, 22 or 11 kHz.</p>
        <div class="g-bks">${bank("LO-FI", [["RATE", "GLB 44K 22K 11K"], ["GRIT", "GLB CLEAN GRIT"], ["GLB RATE", "a ceiling"], ["GLB GRIT", "the project"]])}</div>
        ${notes(["CLEAN: darker. GRIT: the aliased crunch.", "Cheaper too: 22K about two thirds, 11K half."])}
      </div>
    </div>
  </section>

  <section class="g-sec stack" data-sec="fx" aria-labelledby="${uid}fx" hidden>
    <div class="plate stack">
      <h2 id="${uid}fx">FX</h2>
      <div class="lcd g-chain">TRACK › INSERT 1 › INSERT 2 › VOL PAN › MASTER<br><span class="g-dim">SEND A › DELAY · SEND B › REVERB</span><br>MASTER › INS 1 › INS 2 › EQ › COMP › LIMITER</div>
    </div>
    <div class="plate stack">
      <h2>Inserts</h2>
      <p>FX page, bank 1 or 3: K1 TYPE. Browse, then ${fmt("[FX]")}, ${fmt("[SEL]")} or a white key.</p>
      ${pick("g-inssel", "Type", INSERTS.map(([g, l]) => [g, l.map(([n]) => [n, n])]), "SAT")}
      <div class="g-insout"></div>
    </div>
    <div class="plate stack">
      <h2>Sends + master</h2>
      <div class="g-bks">
        ${bank("DLY 1", ["TIME", "MS", ["FDBK", "to 95 %"], "HP"])}${bank("DLY 2", ["LP", ["MODE", "MONO PING WIDE"], "MOD", ["LOFI", "gritty repeats"]])}
        ${bank("REV 1", ["SIZE", "DECAY", "PRE", "DAMP"])}${bank("REV 2", ["WIDTH", ["TYPE", "ROOM PLATE HALL"], "LOCUT", null])}
        ${bank("EQ", ["LOW", "MID", "MFREQ", "HIGH"])}${bank("COMP", ["THRESH", "RATIO", "ATTACK", "RELEAS"])}${bank("OUT", ["MAKEUP", ["GLUE", "comp mix"], ["CEIL", "the limit"], "LIM RL"])}
      </div>
      ${notes(["Delay and reverb: FX page, after the sends. The master: GLO, after PERFORM.", "The limiter is last: the output never passes CEIL."])}
    </div>
    <div class="plate stack">
      <h2>Punch-ins</h2>
      <p>Hold ${fmt("{FX}")}: 16 effects on the white keys. ${fmt("[OCT+]")}: 16 more. Hold 2 s: latched.</p>
      <div class="g-pair">${img("overlay-punch", "The punch-in layer, latched, page 1: LP FILTER touched, its values on the knobs")}${img("overlay-punch2", "The punch-in layer, page 2: SCRATCH touched, its values on the knobs")}</div>
      ${pick("g-pinsel", "Punch-in", PINS.map(([g, l]) => [g, l.map(([n]) => [n, n])]), "STUTTER")}
      <div class="g-pinout"></div>
      ${notes(["REC on while playing: they record into the pattern's step-FX lane.", "Step-enter it: touch a punch-in, then [SEQ]. Steps 1-16, OCT+ for more."])}
    </div>
  </section>

  <section class="g-sec stack" data-sec="projects" aria-labelledby="${uid}projects" hidden>
    <div class="plate stack">
      <h2 id="${uid}projects">Saving</h2>
      <div class="g-bks">${bank("SAVE", [["STOP", "first"], ["SAVE", "tap"], ["LIT", "unsaved changes"], null])}</div>
      ${notes(["Nothing saves by itself.", "The FM-1 starts on the project saved last."])}
    </div>
    <div class="plate stack">
      <h2>Slots + picker</h2>
      <div class="g-anat">
        ${img("overlay-picker", "The project picker: slot 01 in use, 02-04 empty", "g-img g-mid")}
        <div class="stack">
          <p>${fmt("{HOME}")} + ${fmt("[SAVE]")}: 4 slots.</p>
          <div class="g-bks">${bank("PICK", [["K1", "the slot"], ["K2", "LOAD SAVE NEW CLEAR"], ["SAVE", "does it"], null])}</div>
          ${notes(["NEW: an empty project. The slot keeps its copy until you SAVE.", "CLEAR: empties the slot now. It asks first: SAVE = YES."])}
        </div>
      </div>
    </div>
    <div class="plate stack">
      <h2>Kits</h2>
      <p>Presets are kits only. A sound lives in its project.</p>
      <div class="g-bks">${bank("KIT", [["SEL+PRESETS", "browse kits"], ["SEL+SAVE", "name, save"], ["10", "your slots"], null])}</div>
      <div class="chips">${KITS.map(k => `<span class="chip">${esc(k)}</span>`).join("")}</div>
    </div>
    <div class="plate stack">
      <h2>The FM-1's own</h2>
      <p>Kept for every project, across power-offs.</p>
      <div class="g-bks">${bank("GLO", [["CPU MODE", "CLICK, K4"], ["CLK OFS", "MIDI, K4"], ["PRG CHG", "REC, K4"], null])}</div>
      ${notes(["CPU MODE: LOW LAT (default) or POWER.", "CLK OFS: sync trim, -50 to +50 ms. Following a clock: -15 lines up.", "PRG CHG: IN picks patterns 0-63, OUT sends on channel 16."])}
    </div>
    <div class="plate stack">
      <h2>Backup + stems</h2>
      <p>${fmt("[PROJECTS]")} on this page: back up, restore, render stems.</p>
      ${notes(["Backups are .r10g files. A restore needs the FM-1 stopped.", "Stems render with the firmware's own code."])}
    </div>
  </section>

  <section class="g-sec stack" data-sec="combos" aria-labelledby="${uid}combos" hidden>
    <div class="plate stack">
      <h2 id="${uid}combos">Every combo</h2>
      <div class="g-filter"><label class="g-pick"><span class="lab">Find</span><input class="g-q" type="search" placeholder="HOME, mute, lock" autocomplete="off" spellcheck="false"></label><span class="lcd g-qn" aria-live="polite"></span></div>
    </div>
    ${COMBOS.map(([g, rows]) => `<div class="plate stack g-cgrp"><h3>${esc(g)}</h3><div class="g-tablebox"><table><tbody>${rows.map(([c, w]) => `<tr><td class="g-c">${fmt(c)}</td><td>${esc(w)}</td></tr>`).join("")}</tbody></table></div></div>`).join("")}
  </section>`;

  /* ---------------------------------------------------------------- pads flash on press (scoped) */
  on(el, "pointerdown", e => { const p = e.target.closest(".pad"); if (!p || !el.contains(p)) return; p.classList.add("flash"); setTimeout(() => p.classList.remove("flash"), 90); });

  /* ---------------------------------------------------------------- the panel SVG (geometry after fm1-base's panel, viewBox 1000 x 640) */
  const svg = $(".g-panel"), NS = "http://www.w3.org/2000/svg";
  const mk = (tag, a, p = svg) => { const e = document.createElementNS(NS, tag); for (const k in a) e.setAttribute(k, a[k]); p.appendChild(e); return e; };
  const txt = (p, x, y, s, size, fill, cls, rot) => { const t = mk("text", { x, y, "text-anchor": "middle", "font-size": size, fill, class: cls || "g-lbl" }, p); if (rot) t.setAttribute("transform", `rotate(-90 ${x} ${y})`); t.textContent = s; return t; };
  const C = { body: "#2e3337", tray: "#1c1f22", kw: "#c9cdd0", kb: "#9ea4a8", glow: "#b5ff3a", hold: "#7bd6ff", text: "#e6efe6", muted: "#a5b5a5", ink: "#000" };
  mk("rect", { x: 4, y: 4, width: 992, height: 632, rx: 44, fill: C.body });
  const screen = mk("image", { x: 300, y: 44, width: 236, height: 236, style: "image-rendering:pixelated", preserveAspectRatio: "none" });
  mk("rect", { x: 300, y: 44, width: 236, height: 236, rx: 4, fill: "none", stroke: "#000", "stroke-width": 6 });
  const ctl = {};
  const knob = (x, y, r, name, label) => {
    const g = mk("g", { class: "g-ctl" });
    mk("circle", { cx: x, cy: y, r: r + 5, fill: C.tray }, g);
    const face = mk("circle", { cx: x, cy: y, r, fill: "#16181a", stroke: "#4a4e52", "stroke-width": 2, class: "g-face" }, g);
    mk("line", { x1: x, y1: y - r + 5, x2: x, y2: y - r + 14, stroke: C.text, "stroke-width": 3, "stroke-linecap": "round" }, g);
    txt(g, x, y - r - 12, label, 9, C.muted, "g-nm");
    ctl[name] = { g, face, kind: "knob", lab: txt(g, x, y + r + 26, "", 24, C.glow) };
  };
  knob(105, 100, 24, "MASTER", "MASTER"); knob(215, 100, 24, "SELECT", "SELECT"); knob(105, 205, 24, "PRESETS", "PRESETS"); knob(215, 205, 24, "ALGORITHM", "ALGO");
  for (let i = 0; i < 4; i++) knob(610 + i * 104, 100, 22, "KNOB" + (i + 1), "K" + (i + 1));
  const button = (x, y, w, h, name, two) => {
    const g = mk("g", { class: "g-ctl" });
    const face = mk("rect", { x, y, width: w, height: h, rx: 8, fill: "#24282b", stroke: "#4a4e52", "stroke-width": 1.5, class: "g-face" }, g);
    txt(g, x + w / 2, y + h / 2 + (two ? -2 : 4), name, 9, C.text, "g-nm"); if (two) txt(g, x + w / 2, y + h / 2 + 12, two, 9, C.text, "g-nm");
    ctl[name] = { g, face, kind: "btn", txts: g.querySelectorAll("text") };
  };
  mk("rect", { x: 58, y: 258, width: 210, height: 58, rx: 14, fill: C.tray });
  button(72, 268, 82, 38, "OCT-"); button(170, 268, 82, 38, "OCT+");
  mk("rect", { x: 568, y: 160, width: 400, height: 140, rx: 18, fill: C.tray });
  ["FX", "SEL", "ENV", "LFO", "EDIT", "GLO"].forEach((n, i) => button(582 + i * 63, 174, 54, 48, n));
  ["HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"].forEach((n, i) => button(582 + i * 63, 236, 54, 48, n, n === "PLAY" ? "STOP" : undefined));
  const x0 = 36, y0 = 340, W = 928, H = 270, pitch = (W - 24) / 16, kw = pitch * 0.78;
  mk("rect", { x: x0, y: y0, width: W, height: H, rx: 18, fill: C.tray });
  [0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14].forEach((a, k) => {
    const g = mk("g", { class: "g-ctl" }), cx = x0 + 12 + (a + 1) * pitch, h = H * 0.33, y = y0 + H * 0.06;
    const face = mk("rect", { x: cx - kw / 2, y, width: kw, height: h, rx: kw / 2, fill: C.kb, class: "g-face" }, g);
    txt(g, cx, y + 16, "B" + (k + 1), 16, "#24292c");
    ctl["B" + k] = { g, face, kind: "black", lab: txt(g, cx + 6, y + h / 2 + 8, "", 20, C.ink, "g-lbl", true) };
  });
  for (let i = 0; i < 16; i++) {
    const g = mk("g", { class: "g-ctl" }), cx = x0 + 12 + i * pitch + pitch / 2, h = H * 0.52, y = y0 + H * 0.43;
    const face = mk("rect", { x: cx - kw / 2, y, width: kw, height: h, rx: kw / 2, fill: C.kw, class: "g-face" }, g);
    txt(g, cx, y + h - 10, String(i + 1), 16, "#3a4044");
    ctl["W" + i] = { g, face, kind: "white", lab: txt(g, cx + 6, y + h / 2 - 6, "", 20, C.ink, "g-lbl", true) };
  }
  const BASE = { knob: "#16181a", btn: "#24282b", black: C.kb, white: C.kw };
  const paint = (name, state, label) => {
    const c = ctl[name]; if (!c) return;
    c.g.classList.toggle("g-off", !state);
    const fill = state === "hold" ? C.hold : C.glow;
    if (c.kind === "knob") { c.face.setAttribute("stroke", state ? fill : "#4a4e52"); c.face.setAttribute("stroke-width", state ? 5 : 2); c.lab.textContent = label || ""; c.lab.setAttribute("fill", state === "hold" ? C.hold : C.glow); }
    else if (c.kind === "btn") { c.face.setAttribute("fill", state ? fill : BASE.btn); c.txts.forEach(t => t.setAttribute("fill", state ? C.ink : C.text)); }
    else { c.face.setAttribute("fill", state ? fill : BASE[c.kind]); c.lab.textContent = label ? label.slice(0, c.kind === "black" ? 8 : 11) : ""; }
  };
  /* legend <-> panel highlight */
  let legOf = {};
  const hi = (name, v) => { const c = ctl[name]; if (c) c.g.classList.toggle("g-hi", v); const d = legOf[name]; if (d) d.classList.toggle("g-hi", v); };
  for (const name in ctl) { on(ctl[name].g, "mouseenter", () => hi(name, true)); on(ctl[name].g, "mouseleave", () => hi(name, false)); }
  const legend = $(".g-legend"), laynotes = $(".g-laynotes");
  const legItem = (key, lab, desc, cls, name) => {
    const d = document.createElement("div"); d.className = "g-leg " + cls;
    d.innerHTML = `<span class="g-kk">${esc(key)}</span><span class="g-d">${lab ? `<b>${esc(lab)}</b>${desc ? " · " : ""}` : ""}${esc(desc || "")}</span>`;
    d.addEventListener("mouseenter", () => hi(name, true)); d.addEventListener("mouseleave", () => hi(name, false));
    legOf[name] = d; legend.appendChild(d);
  };
  let curLayer = null;
  const showLayer = id => {
    const L = LAYERS.find(l => l.id === id) || LAYERS[0];
    $(".g-laysel").value = L.id;
    if (L.id === curLayer) return; curLayer = L.id;
    $(".g-laytitle").textContent = L.tab; $(".g-how").textContent = L.how; $(".g-intro").textContent = L.intro;
    screen.setAttribute("href", IMG(L.shot));
    svg.setAttribute("aria-label", `The FM-1 panel, layer ${L.tab}: the controls it uses are lit`);
    legOf = {}; legend.replaceChildren(); laynotes.replaceChildren();
    Object.keys(ctl).forEach(n => { paint(n, null); ctl[n].g.classList.remove("g-hi"); });
    const held = new Set(L.hold || []);
    held.forEach(n => { paint(n, "hold", ctl[n] && ctl[n].kind !== "btn" ? "HOLD" : ""); if (ctl[n] && ctl[n].kind === "btn" && !(L.b || {})[n]) legItem(n, "", "Hold.", "g-hold", n); });
    const st = n => held.has(n) ? "hold" : "press";
    for (const n in (L.b || {})) { paint(n, st(n)); legItem(n, "", L.b[n], "g-" + st(n), n); }
    for (const n in (L.k || {})) { const [lab, desc] = L.k[n]; paint(n, "press", lab); legItem(n.replace("KNOB", "K").replace("ALGORITHM", "ALGO"), lab, desc, "g-press", n); }
    (L.w || []).forEach((v, i) => { if (!v) return; const n = "W" + i; paint(n, st(n), v[0]); if (!L.quiet || v[1]) legItem("W" + (i + 1), v[0], v[1], "g-" + st(n), n); });
    (L.bl || []).forEach((v, i) => { if (!v) return; const n = "B" + i; paint(n, "press", v[0]); if (!L.quiet || v[1]) legItem("B" + (i + 1), v[0], v[1], "g-press", n); });
    (L.notes || []).forEach(t => { const li = document.createElement("li"); li.innerHTML = fmt(t); laynotes.appendChild(li); });
    laynotes.hidden = !(L.notes || []).length;
  };
  on($(".g-laysel"), "change", e => { showLayer(e.target.value); emit("controls/" + e.target.value); });
  /* drag the panel sideways with a mouse (touch scrolls natively; the box is focusable, so arrow keys scroll it) */
  const box = $(".g-panelbox");
  let drag = null;
  on(box, "pointerdown", e => { if (e.pointerType !== "mouse" || e.button !== 0 || box.scrollWidth <= box.clientWidth) return; drag = { x: e.clientX, s: box.scrollLeft }; box.classList.add("g-drag"); });
  on(box, "pointermove", e => { if (drag) box.scrollLeft = drag.s - (e.clientX - drag.x); });
  const endDrag = () => { drag = null; box.classList.remove("g-drag"); };
  on(box, "pointerup", endDrag); on(box, "pointerleave", endDrag); on(box, "pointercancel", endDrag);

  /* ---------------------------------------------------------------- engines */
  const ed = $(".g-edetail");
  let kitSel = 0, curEng = null;
  const banksHtml = e => {
    const rows = e.banks.map((b, i) => bank("B" + (i + 1), b)).join("");
    const tune = bank("TUNE", [["PITCH", "±24 st"], ["FINE", "±100 ct"], e.id === "kit" ? null : ["NOTE", "a step's note"], null], "g-tune");
    return `<div class="g-bks">${rows}${tune}</div>`;
  };
  const kitModelHtml = () => {
    const m = DMOD[kitSel];
    return `<p class="g-kmdesc"><b class="g-k">${esc(m.n)}</b> ${esc(m.w)}</p><div class="g-bks">${bank("B1", m.v.slice(0, 4))}${bank("B2", m.v.slice(4, 8))}</div>`;
  };
  const showEngine = id => {
    const e = ENGINES.find(x => x.id === id) || ENGINES[0];
    $(".g-engsel").value = e.id;
    if (curEng === e.id) return; curEng = e.id;
    const kit = e.id === "kit";
    ed.innerHTML = `<div class="g-ehead"><h2>${esc(e.nm)} <span class="lab">${esc(e.grp)}</span></h2>
        <div class="lcd g-elcd"><span><span class="g-dim">VOICES</span> ${esc(e.voices)}</span><span><span class="g-dim">CPU</span> ${esc(e.cpu)}%</span></div></div>
      <p>${esc(e.what)}</p>
      <div class="g-ecols">
        <div class="stack">
          ${e.banks.length ? `<span class="lab">SEL banks · K1-K4</span>` : `<span class="lab">SEL · TUNE only</span>`}
          ${banksHtml(e)}
          ${notes(e.tips)}
        </div>
        ${e.img ? `<div class="g-eimg">${img(e.img[0], e.img[1], "g-img g-mid")}</div>` : ""}
      </div>
      ${kit ? `<div class="stack g-kit">
        <span class="lab">Drum models · SEL bank 3, K1 MODEL</span>
        ${pick("g-drumsel", "Model", DRUMS.map(([f, ms]) => [f, ms.map(([n]) => [String(DMOD.findIndex(m => m.f === f && m.n === n)), n])]), String(kitSel))}
        <div class="g-drumout">${kitModelHtml()}</div>
        <span class="lab">A new kit · black keys 1-11</span>
        <div class="chips">${KIT.map(s => `<span class="chip">${esc(s)}</span>`).join("")}</div>
        <span class="lab">Factory kits · hold SEL, turn PRESETS</span>
        <div class="chips">${KITS.map(s => `<span class="chip">${esc(s)}</span>`).join("")}</div>
      </div>` : ""}`;
    if (kit) $(".g-drumsel").addEventListener("change", ev => { kitSel = +ev.target.value; $(".g-drumout").innerHTML = kitModelHtml(); });
  };
  on($(".g-engsel"), "change", e => { showEngine(e.target.value); emit("engines/" + e.target.value); });

  /* ---------------------------------------------------------------- FX pickers */
  const insOut = $(".g-insout"), pinOut = $(".g-pinout");
  const showIns = n => {
    for (const [g, l] of INSERTS) for (const [nm, w, v] of l) if (nm === n) {
      const vals = v.split(" ").reduce((a, x) => { if (x === "Q" && a.length) a[a.length - 1] += " Q"; else a.push(x); return a; }, []);
      const rows = []; for (let i = 0; i < vals.length; i += 4) rows.push(bank(i ? "B2" : "B1", vals.slice(i, i + 4)));
      insOut.innerHTML = `<p><b class="g-k">${esc(nm)}</b> <span class="lab">${esc(g)}</span> ${esc(w)}</p><div class="g-bks">${rows.join("")}</div>`;
    }
  };
  const showPin = n => {
    for (const [pg, l] of PINS) l.forEach(([nm, w, v], i) => { if (nm === n)
      pinOut.innerHTML = `<p><b class="g-k">${esc(nm)}</b> <span class="lab">${esc(pg)} · W${i + 1}</span> ${esc(w)}</p><div class="g-bks">${bank("K1-K4", v.split(" "))}</div>`; });
  };
  on($(".g-inssel"), "change", e => showIns(e.target.value));
  on($(".g-pinsel"), "change", e => showPin(e.target.value));
  showIns("SAT"); showPin("STUTTER");

  /* ---------------------------------------------------------------- combos filter */
  const q = $(".g-q"), qn = $(".g-qn"), total = COMBOS.reduce((a, x) => a + x[1].length, 0);
  const filt = () => {
    const s = q.value.trim().toLowerCase(); let n = 0;
    $$(".g-cgrp").forEach(d => {
      const gname = d.querySelector("h3").textContent.toLowerCase(); let k = 0;
      d.querySelectorAll("tr").forEach(tr => { const hit = !s || gname.includes(s) || tr.textContent.toLowerCase().includes(s); tr.hidden = !hit; if (hit) k++; });
      d.hidden = !k; n += k;
    });
    qn.textContent = s ? `${n} / ${total}` : `${total}`;
  };
  on(q, "input", filt); filt();

  /* ---------------------------------------------------------------- sections */
  const emit = s => el.dispatchEvent(new CustomEvent("guide:section", { detail: { section: s }, bubbles: true }));
  let cur = null;
  const show = (s = "start") => {
    const [p, sub] = String(s).split("/");
    const id = SECTION_IDS.includes(p) ? p : p === "screens" ? "screen" : "start";
    if (id !== cur) { $$(".g-sec").forEach(x => { x.hidden = x.dataset.sec !== id; }); cur = id; }
    $(".g-secsel").value = id;
    if (id === "controls") showLayer(sub || curLayer || "panel");
    if (id === "engines") showEngine(sub || curEng || "kit");
  };
  on($(".g-secsel"), "change", e => { show(e.target.value); emit(e.target.value); });
  showLayer("panel"); showEngine("kit");
  show(section);

  return {
    show,
    destroy() { off.splice(0).forEach(f => f()); el.replaceChildren(); el.classList.remove("guide"); },
  };
}
