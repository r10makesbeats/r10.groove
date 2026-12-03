// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
/* The r10.groove user guide (firmware 0.2.24): one long page in the site's GUIDE panel, with a table of contents
 * (a sticky column on a wide screen; a sticky CONTENTS bar that opens a grouped list on a phone). Everything is on the
 * page: every quick-start step, every Controls layer, every engine, drum model, insert and punch-in; the contents
 * only fold their own sub-entries. mountGuide(el, { section }) renders it into el and returns { show(section),
 * destroy() }; show("engines"), show("start/3"), show("controls/home"), show("engines/piano"), show("fx/SAT") scroll
 * to the spot.
 * Numbers: a numbered list beside a picture of the FM-1 (fm1-base's lib/fm1panel.js, MPL-2.0, with the screen capture
 * in its bezel) has each target outlined in thin magenta on the device, and the number on a round magenta disc in a
 * margin outside the device, joined to its outline by a thin leader (callouts(): discs on the nearest free side,
 * leaders kept off other labels and each other). Nothing is drawn over a target. Round magenta is a colour and a shape
 * nothing on the FM-1's screen uses (its track badges are square, in the four voice colours).
 * Captures: "fw/NAME" is tests/golden/NAME.png (the host's 0.2.24 screens), copied by tools/make_pages.sh to
 * img/fw/NAME.png: write every capture as such a literal, so the build finds it.
 * Sources: docs/FIRST-PLAY.md, docs/DESIGN.md and app/src (the control map ctl/nav.c, the engines' tables). */
import { fm1Panel, PANEL_BTN, PANEL_WHITE_K, PANEL_BLACK_K } from "../lib/fm1panel.js";

const esc = s => String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
/* escaped text with two marks: [X] a key you press or turn (glow), {X} a key you hold (sky) */
const fmt = s => esc(s).replace(/\[([^\]]+)\]/g, '<b class="g-k">$1</b>').replace(/\{([^}]+)\}/g, '<b class="g-h">$1</b>');
const IMG = n => `img/${n}.png`;
const img = (n, alt, cls = "g-img") => `<img class="${cls}" src="${IMG(n)}" alt="${esc(alt)}" width="240" height="240" loading="lazy" decoding="async">`;
const slug = s => String(s).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "");
let MOUNTS = 0;

/* ------------------------------------------------------------------ the sections */
const SECTIONS = [
  ["START", [["start", "Quick start"]]],
  ["LEARN", [["controls", "Controls"], ["screen", "The screen"]]],
  ["SOUND", [["engines", "Engines"], ["fx", "FX"]]],
  ["MORE", [["projects", "Projects"], ["combos", "Every combo"]]],
];
const SECTION_IDS = SECTIONS.flatMap(([, l]) => l.map(([id]) => id));
const SECTION_NAME = Object.fromEntries(SECTIONS.flatMap(([, l]) => l));

/* ------------------------------------------------------------------ START: one step a row
 * acts: [text, { p: controls outlined with this number, s: [x, y, w, h] a box on the screen (capture pixels, 240 x
 * 240), lit: controls lit only }]. Controls: a button's label (SEQ, OCT+ ...), MASTER SELECT PRESETS ALGORITHM,
 * K1-K4, W1-W16 (white keys), B1-B11 (black keys) */
const STEPS = [
  { t: "STEPS", sub: "A kick on the beat.", shot: "fw/kit", alt: "The KIT page on track 1: the kick picked, its drum and curves, its steps on the strip",
    acts: [["Press [SEQ]: lit. The keys enter steps.", { p: ["SEQ"] }],
           ["Turn [ALGORITHM] to track 1, the KIT.", { p: ["ALGORITHM"], s: [1, 1, 36, 20] }],
           ["Black key 1 picks the kick.", { p: ["B1"], s: [35, 30, 27, 16] }],
           ["Tap white keys 1, 5, 9, 13.", { p: ["W1"], lit: ["W5", "W9", "W13"], s: [4, 162, 22, 26] }]] },
  { t: "PLAY", sub: "Hear it.", shot: "fw/step", alt: "The KIT playing: the play lamp lit, the playhead on the step strip",
    acts: [["Press [PLAY].", { p: ["PLAY"], s: [183, 3, 14, 18] }],
           ["The playhead walks the steps.", { s: [89, 161, 18, 26] }],
           ["Turn [MASTER]: the volume.", { p: ["MASTER"] }]] },
  { t: "SOUND", sub: "Shape a track.", shot: "fw/sound", alt: "The SOUND page on track 2, BASS: a bass guitar, STYLE OCT DECAY BRIGHT on the knobs",
    acts: [["Turn [ALGORITHM] to track 2, the BASS.", { p: ["ALGORITHM"], s: [1, 1, 50, 20] }],
           ["Press [SEL]: the sound page.", { p: ["SEL"], s: [5, 30, 44, 17] }],
           ["Turn [K1-K4]: four values.", { p: ["K1", "K2", "K3", "K4"], s: [1, 202, 238, 37] }],
           ["Turn [SELECT]: the next four.", { p: ["SELECT"], s: [196, 31, 38, 12] }]] },
  { t: "ENGINE", sub: "Swap the instrument.", shot: "fw/pick_engine", alt: "The engine list: DRUMS BASS KEYS, SUB picked, SEL or a key confirms",
    acts: [["Hold {SEL}.", { p: ["SEL"], s: [5, 30, 36, 17] }],
           ["Turn [PRESETS]: the engine list.", { p: ["PRESETS"], s: [99, 70, 133, 18] }],
           ["Tap a white key: OK.", { p: ["W1"], s: [155, 30, 78, 17] }]] },
  { t: "RECORD", sub: "Play it in.", shot: "fw/glo_rec_prg", alt: "GLO's REC bank: GRID 1/16, COUNT-IN 1 BAR, PRG CHG BOTH",
    acts: [["Press [SEQ]: off. The keys play notes.", { p: ["SEQ"] }],
           ["Press [REC].", { p: ["REC"] }],
           ["Press [PLAY]: a bar of clicks, then play.", { p: ["PLAY"], s: [7, 101, 94, 18] }],
           ["[GLO]'s REC bank: the grid and the count-in.", { p: ["GLO"], s: [5, 30, 30, 17] }]] },
  { t: "MUTE", sub: "Bring tracks in and out.", shot: "fw/home", alt: "HOME held: mute keys 1-12 lit for the tracks playing, the tools on the black keys",
    acts: [["Hold {HOME}.", { p: ["HOME"], s: [5, 30, 38, 17] }],
           ["Tap white keys 1-12: tracks on, off.", { p: ["W1", "W2", "W3", "W4", "W5", "W6", "W7", "W8", "W9", "W10", "W11", "W12"], s: [5, 61, 180, 32] }],
           ["Black keys: tools. Black 5 is UNDO.", { p: ["B5"], s: [4, 108, 44, 17] }],
           ["Turn [K1]: the tempo.", { p: ["K1"], s: [1, 202, 58, 37] }]] },
  { t: "PUNCH IN", sub: "Effects you play.", shot: "fw/punch_latched", alt: "The punch-in layer, latched: 16 effects on the white keys, LP FILTER's values on the knobs",
    acts: [["Hold {FX}.", { p: ["FX"], s: [5, 30, 62, 17] }],
           ["Two seconds: LATCHED. Let go.", { s: [143, 30, 54, 17] }],
           ["Hold white key 3: LP FILTER.", { p: ["W3"], s: [33, 51, 16, 22] }],
           ["Turn [K1-K4]: its values.", { p: ["K1", "K2", "K3", "K4"], s: [1, 202, 238, 37] }]] },
  { t: "SONG", sub: "Patterns in a row.", shot: "fw/chain_play", alt: "GLO's CHAIN bank playing: A1 A2 A2 A4, the entry playing lit",
    acts: [["Press [GLO].", { p: ["GLO"], s: [5, 30, 30, 17] }],
           ["Turn [SELECT] to CHAIN.", { p: ["SELECT"], s: [37, 30, 48, 17] }],
           ["Turn [PRESETS] to a pattern, [K2] right: added.", { p: ["PRESETS", "K2"], s: [9, 63, 112, 24] }],
           ["[K1] ON, then [PLAY]: the song runs.", { p: ["K1", "PLAY"], s: [1, 202, 58, 37] }]] },
  { t: "SAVE", sub: "Keep it.", shot: "fw/project", alt: "The project picker: slot 01 now, slots 02-04 empty, DO SAVE on K2",
    acts: [["Stop: press [PLAY].", { p: ["PLAY"] }],
           ["Hold {HOME}, tap [SAVE].", { p: ["HOME", "SAVE"], s: [5, 30, 54, 17] }],
           ["Turn [K1]: the slot.", { p: ["K1"], s: [8, 48, 56, 38] }],
           ["[K2] to SAVE, press [SAVE].", { p: ["K2", "SAVE"], s: [59, 202, 61, 37] }]] },
];
/* the screen's anatomy on fw/step: [name, text, box] */
const ANAT = [["HEADER", "track, engine, pattern, tempo, lamps, CPU %.", [0, 0, 240, 22]], ["PAGE", "the big box, live.", [2, 26, 236, 120]],
  ["STEPS", "the 16 steps on the keys.", [2, 150, 236, 48]], ["KNOBS", "what K1-K4 turn. A lock glows.", [0, 200, 240, 40]]];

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
  { id: "panel", grp: "KEYS", tab: "The panel", how: "Nothing held", shot: "fw/step",
    intro: "The left knobs move around. K1-K4 edit what the screen shows. The keys enter steps or play notes.",
    k: { MASTER: ["VOLUME", "The output."], SELECT: ["BANK", "The page's next four values."], PRESETS: ["PATTERN", "A1-D16. Playing: waits for the end."],
         ALGORITHM: ["TRACK", "Track 1-12."], KNOB1: ["VALUE", "The four values on the screen."], KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    b: { FX: "Tap: FX page. Hold: punch-ins.", SEL: "Sound page. Hold: kits or engines.", ENV: "Filter + envelopes.", LFO: "LFO 1-3.",
         EDIT: "The step: VEL LEN MICRO PROB ...", GLO: "Mixer, track, MIDI, record, master, chain.", HOME: "Hold: mutes, copy, undo, tempo.",
         SAVE: "Tap (stopped): save.", ARP: "Live chord + live arp.", SEQ: "Keys: steps or notes.", PLAY: "Start / stop.", REC: "Arm recording.",
         "OCT-": "Steps or octave down.", "OCT+": "Steps or octave up." } },
  { id: "step", grp: "KEYS", tab: "Step entry", how: "SEQ lit (how it starts)", shot: "fw/kit",
    intro: "White keys are steps 1-16. Tap: a trig on or off, at full velocity.",
    b: { SEQ: "Lit: step entry.", "OCT-": "The 16 steps before.", "OCT+": "The next 16 (to 64)." },
    k: { ALGORITHM: ["TRACK", "The track on the keys."] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap: trig on / off. Hold + turn: a lock." : ""]),
    bl: KIT.map((s, i) => [s, i === 0 ? "KIT: pick the sound to edit, and hear it." : ""]),
    notes: ["22-sound kit: OCT- + OCT+ together flips sounds 1-11 / 12-22.", "Softer hits: VEL on EDIT, or a lock."] },
  { id: "play", grp: "KEYS", tab: "Play keys", how: "SEQ off", shot: "fw/sound",
    intro: "27 keys from F3, like a keyboard. REC on while playing: what you play records.",
    b: { SEQ: "Off: play keys.", "OCT-": "Octave down.", "OCT+": "Octave up.", REC: "On + playing: notes go on the steps.",
         ARP: "A chord or an arp from one key.", GLO: "PERFORM, K4 KEYS: PIANO or SCALE." },
    k: { ALGORITHM: ["TRACK", "The track you play."] },
    w: WN.map((n, i) => [n, i === 0 ? "Notes from F3." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["KIT: black keys and white 1-11 play its sounds.", "MIDI in plays and records the same."] },
  { id: "scale", grp: "KEYS", tab: "Scale keys", how: "GLO › PERFORM, K4 KEYS = SCALE", shot: "fw/glo_perform",
    intro: "White keys play the project's scale from the root. No wrong notes. Black keys rest.",
    b: { GLO: "GLOBAL bank: SCALE, ROOT. PERFORM bank: KEYS.", SEQ: "Off: play keys.", "OCT-": "Octave down.", "OCT+": "Octave up." },
    k: { KNOB4: ["KEYS", "PIANO or SCALE (PERFORM bank)."] },
    w: nums(16, i => [["R", "2", "3", "4", "5", "6", "7"][i % 7], i === 0 ? "Scale steps from the root (R)." : ""]),
    notes: ["No scale set: the major scale on the root."] },
  { id: "lock", grp: "EDIT", tab: "P-locks", how: "Hold steps, then turn", hold: ["W0", "W4"], shot: "fw/edit",
    intro: "Hold one or more steps, turn K1-K4 on any page: the value is locked on those steps.",
    b: { SAVE: "Hold SAVE + turn: clear that lock.", EDIT: "Per step: VEL LEN MICRO PROB, COND RATCH RAMP ACCENT.",
         SEL: "TUNE bank: PITCH, FINE, NOTE.", GLO: "LO-FI bank: RATE for one note." },
    k: { KNOB1: ["LOCK", "Turn while steps are held."], KNOB2: ["LOCK", ""], KNOB3: ["LOCK", ""], KNOB4: ["LOCK", ""] },
    w: nums(16, i => (i === 0 || i === 4) ? ["HELD", i === 0 ? "Held steps take the lock." : ""] : null),
    notes: ["NOTE (SEL's TUNE bank, K3): the step plays its own note. Not on a KIT.", "A lock glows on the knob; the step gets a violet dot."] },
  { id: "rec", grp: "EDIT", tab: "Record", how: "Stopped: REC, then PLAY", shot: "fw/glo_rec_prg",
    intro: "A count-in, then the pattern records what you play. REC while playing: in at once.",
    b: { REC: "Arm recording.", PLAY: "With REC: count-in, then record.", SEQ: "Off: play keys.",
         GLO: "REC bank: QUANT STRENGTH COUNT-IN. CLICK bank: CLICK LEVEL.", HOME: "HOME + black 10: quantise." },
    k: { ALGORITHM: ["TRACK", "The track you record."] },
    bl: [null, null, null, null, ["UNDO", "HOME + black 5: undo a take."], null, null, null, null, ["QUANT", "HOME + black 10: pull notes to the grid."], null],
    notes: ["A hit just before the downbeat lands on step 1.", "MIDI clock in: no count-in."] },
  { id: "live", grp: "EDIT", tab: "Live arp", how: "SEQ off · ARP: LIVE CHORD, again: LIVE ARP", shot: "fw/arp_live_arp", quiet: true,
    intro: "One key plays a chord or runs an arp. Each track keeps its own.",
    b: { ARP: "LIVE CHORD, again: LIVE ARP.", SEQ: "Off: play keys.", REC: "Records what you hear.", PLAY: "Playing: the arp locks to the grid." },
    k: { ALGORITHM: ["TRACK", "Each track keeps its own."],
         KNOB1: ["MODE", "UP DOWN UPDN RAND ORDER. CHORD bank: CHORD."], KNOB2: ["RATE", "1/4 .. 1/32. CHORD bank: VOICING."],
         KNOB3: ["OCTAVES", "1-4. CHORD bank: INVERT."], KNOB4: ["GATE", "Short .. legato. CHORD bank: ARP OFF ON LATCH."] },
    w: WN.map((n, i) => [n, i === 0 ? "One key: its chord. ARP on: the arp runs the held notes." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["LATCH: the arp runs on after you let go.", "A KIT ignores it. A MIDI track sends it as notes."] },
  { id: "home", grp: "HOLD", tab: "Hold HOME", how: "Hold HOME, then press", hold: ["HOME"], shot: "fw/home",
    intro: "White keys mute tracks 1-12. Black keys are the tools.",
    b: { HOME: "Hold.", SAVE: "The project picker.", "OCT-": "SOLO page: white 1-12 solo.", "OCT+": "SOUNDS page: the kit's sounds.", SEQ: "+ a mute: the other MUTE AT." },
    k: { KNOB1: ["BPM", "Tempo."], KNOB2: ["SWING", "Swing."], KNOB3: ["PATTERN", "Pattern."], KNOB4: ["LEN", "The track's length, 1-64."] },
    w: nums(16, i => i < 12 ? ["MUTE " + (i + 1), i === 0 ? "Lit: playing. Blinking: waiting to land." : ""] : null),
    bl: [["TAP", "Tap tempo."], ["COPY", "The held step, else the page."], ["CP PAT", "Copy the pattern."], ["PASTE", "Paste."],
         ["UNDO", "Undo the last edit."], ["DOUBLE", "Length x2, steps repeated."], ["CLR TRK", "Clear the track."], ["FILL", "Fill on / off."],
         ["CLR PAT", "Clear every track's steps."], ["QUANT", "Quantise the track."], null],
    notes: ["MUTE AT (GLO › PERFORM): NOW, NEXT BAR or PATTERN. Tap a blinking key to cancel."] },
  { id: "sounds", grp: "HOLD", tab: "Kit sounds", how: "Hold HOME, press OCT+", hold: ["HOME"], shot: "fw/sounds", quiet: true,
    intro: "Mute and solo the kit's sounds. OCT- or letting go of HOME goes back.",
    b: { HOME: "Hold.", "OCT+": "This page. Again: sounds 12-22.", "OCT-": "Back to the tracks." },
    w: nums(16, i => i < 11 ? [KIT[i], i === 0 ? "White 1-11: solo. Tap again to clear." : ""] : null),
    bl: KIT.map((s, i) => [s, i === 0 ? "Black 1-11: mute. Lit: playing." : ""]),
    notes: ["A muted sound still plays from its key."] },
  { id: "sel", grp: "HOLD", tab: "Hold SEL", how: "Hold SEL, then turn", hold: ["SEL"], shot: "fw/browse",
    intro: "Kits on a KIT track, the engine list on the others. Turning only moves the cursor.",
    b: { SEL: "Hold. Press again: OK.", SAVE: "KIT: name and save the kit." },
    k: { PRESETS: ["BROWSE", "Kits (back past the first: ENGINE...) or engines."], KNOB1: ["PLACE", "Kit name: the letter's place."], KNOB2: ["LETTER", "The letter."], KNOB3: ["SLOT", "The kit slot, 1-10."] },
    w: nums(16, i => i === 0 ? ["OK", "Any white key: OK."] : null),
    notes: ["Another knob, another button or 4 s: cancel."] },
  { id: "fx", grp: "HOLD", tab: "Hold FX: page 1", how: "Hold FX (2 s: latched), then hold white keys", hold: ["FX"], shot: "fw/punch_latched",
    intro: "White keys are 16 effects, on while held. Hold FX 2 s: the layer stays open.",
    b: { FX: "Hold. 2 s: LATCHED. Tap: close.", "OCT+": "Page 2.", REC: "Playing: record into the lane.", SEQ: "Touch a punch-in, then SEQ: its lane." },
    k: { ALGORITHM: ["TARGET", "MASTER or a track."], KNOB1: ["RATE", "The held or last punch-in's values."], KNOB2: ["DECAY", ""], KNOB3: ["PITCH", ""], KNOB4: ["MIX", ""] },
    w: PUNCH1.map((p, i) => [p, i === 0 ? "Hold: on. K1-K4 edit it." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clear the pattern's lane."], null, null, null, null] },
  { id: "fx2", grp: "HOLD", tab: "Hold FX: page 2", how: "Hold FX, press OCT+", hold: ["FX"], shot: "fw/punch_page2", quiet: true,
    intro: "Sixteen more: turntable moves, throws, a riser, kills. OCT- goes back.",
    b: { FX: "Hold, or latched.", "OCT-": "Page 1.", "OCT+": "This page.", REC: "Playing: record into the lane." },
    k: { ALGORITHM: ["TARGET", "MASTER or a track."], KNOB1: ["RATE", "Here: SCRATCH's values."], KNOB2: ["DEPTH", ""], KNOB3: ["STYLE", ""], KNOB4: ["MIX", ""] },
    w: PUNCH2.map((p, i) => [p, i === 0 ? "Hold: on. Open the layer a moment before." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clear the pattern's lane."], null, null, null, null] },
  { id: "lane", grp: "HOLD", tab: "Step FX", how: "FX held, touch a punch-in, SEQ", hold: ["FX"], shot: "fw/punch",
    intro: "Step-enter a punch-in: the white keys are its lane's steps.",
    b: { FX: "Held or latched.", SEQ: "Lit: the lane. Again: back.", "OCT-": "Steps back.", "OCT+": "Steps 17-64.", HOME: "HOME + black 5: undo." },
    k: { KNOB1: ["VALUE", "Hold steps + turn: their own values."], KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap: in or out for a step." : i === 1 ? "Hold a step + tap a later one: one long entry." : ""]) },
  { id: "chain", grp: "SONG", tab: "Chain", how: "GLO, SELECT to the last bank", shot: "fw/chain",
    intro: "Patterns in a row make a song. Up to 16 entries, saved with the project.",
    b: { GLO: "Then SELECT to CHAIN.", PLAY: "Runs the chain from the first." },
    k: { PRESETS: ["PATTERN", "Pick it, then K2 right: added."], KNOB1: ["CHAIN", "ON: PLAY runs the chain."], KNOB2: ["LENGTH", "Right: add. Left: drop the last."],
         KNOB3: ["STEP", "Pick an entry."], KNOB4: ["PATTERN", "Change it."] },
    notes: ["A pattern outside the chain pauses it: CHAIN PAUSED."] },
  { id: "save", grp: "SONG", tab: "Save", how: "Stop first · nothing saves by itself", shot: "fw/project",
    intro: "SAVE is lit while there are changes. Playing, it says STOP FIRST.",
    b: { SAVE: "Tap: save. In the picker: do it.", HOME: "HOME + SAVE: the picker." },
    k: { PRESETS: ["SLOT", "01-04."], KNOB1: ["SLOT", "01-04."], KNOB2: ["DO", "LOAD SAVE NEW CLEAR."] },
    notes: ["CLEAR asks first: SAVE = YES."] },
];

/* ------------------------------------------------------------------ SCREEN: the pages */
const PAGECARDS = [
  ["fw/sound", "SEL (SOUND)", "The engine's picture, moving with the sound.", "4 ENGINE BANKS · TUNE",
   "The SOUND page on BASS: the bass guitar picture"],
  ["fw/kit", "SEL ON A KIT", "The pads; the selected drum and its curves.", "DRUM · SOUND · SENDS · TUNE",
   "The SOUND page on a KIT: 11 pads, the kick drum, its decay and pitch curves"],
  ["fw/env", "ENV", "The filter's curve, then the envelopes. The dot: the last note.", "FILTER · F ENV · AMP ENV",
   "The ENV page: the filter envelope over the amp envelope, ATK DEC SUS REL on the knobs"],
  ["fw/lfo", "LFO", "The shape at its depth. The dot: its phase.", "LFO 1 · LFO 2 · LFO 3",
   "The LFO page: a sine LFO to CUTOFF"],
  ["fw/fx", "FX", "Inserts, sends, the delay's repeats.", "INSERT 1 2 · SENDS · DELAY · REVERB",
   "The FX page: two empty inserts, the delay and reverb sends, the delay's repeats"],
  ["fw/glo", "GLO", "The mixer: 8 strips of 12, with meters.", "MIX · TRACK · LO-FI · MIDI · GLOBAL · REC · CLICK · PERFORM · MASTER · CHAIN",
   "The GLO page's MIX bank: faders and meters for tracks 1-8"],
  ["fw/edit_ratchet", "EDIT", "The step on a time line: hits, length, nudge.", "VEL LEN MICRO PROB · COND RATCH RAMP ACCENT",
   "The EDIT page: step 01 with three ratchets ramping down"],
  ["fw/arp_live_arp", "ARP", "The chord on a keyboard, the arp's notes in order.", "LIVE CHORD · LIVE ARP",
   "The ARP page, LIVE ARP: a keyboard waiting for a key, MODE RATE OCTAVES GATE on the knobs"],
  ["fw/glo_rec_prg", "GLO › REC", "Record grid, count-in, program change.", "QUANT STRENGTH COUNT-IN PRG CHG",
   "GLO's REC bank: GRID 1/16, COUNT-IN 1 BAR, PRG CHG BOTH"],
  ["fw/chain", "GLO › CHAIN", "The song's patterns, the one playing lit.", "CHAIN LENGTH STEP PATTERN",
   "GLO's CHAIN bank: A1 A2 A2 A4, entry 3 selected"],
  ["fw/home", "HOME", "Mutes and the tools while HOME is held.", "BPM SWING PATTERN LEN",
   "HOME held: mute keys 1-12 and the tool names"],
  ["fw/punch_page2", "PUNCH-IN", "Hold FX: 16 effects a page.", "K1-K4: ITS VALUES",
   "The punch-in layer's page 2: SCRATCH to DOUBLE, SCRATCH's values"],
  ["fw/project", "PROJECTS", "HOME + SAVE: the 4 slots.", "SLOT · LOAD SAVE NEW CLEAR",
   "The project picker: 4 slots"],
];

/* ------------------------------------------------------------------ ENGINES (app/src/engines/*.c tables; CPU: voice/cost_tables.h, a voice's dearest, % of one core) */
const ENGINES = [
  { id: "kit", nm: "KIT", grp: "DRUMS", voices: "16", cpu: "7.0", img: ["fw/kit", "The KIT page: the pads, the kick drum, its curves"],
    what: "Eleven drum sounds, one per black key, each with its own steps.",
    banks: [[["DRUM 1", "by model"], "DRUM 2", "DRUM 3", "DRUM 4"], [["DRUM 5", "by model"], "DRUM 6", "DRUM 7", "DRUM 8"],
            [["MODEL", "46 drums"], "LEVEL", "PAN", ["SIZE", "11 or 22"]], ["SEND A", "SEND B"]],
    tips: ["SIZE 22: 22 sounds, both kit slots.", "A sound's own delay and reverb: bank 4.", "A closed hat chokes the open hat.", "At most 2 KIT tracks."] },
  { id: "bass", nm: "BASS", grp: "BASS", voices: "2", cpu: "5.7", img: ["fw/sound", "The SOUND page on BASS: the bass guitar, plucked where PLUCK says"],
    what: "A modelled string bass: finger, pick or slap.",
    banks: [[["STYLE", "FINGER PICK SLAP"], ["OCT", "±2"], "DECAY", "BRIGHT"], ["PLUCK", "PICKUP", "TONE", ["MUTE", "palm mute"]], ["NOISE", ["GLIDE", "slides"], "RELEAS", "VELO"]],
    tips: ["GLIDE up: a note over a held one slides.", "MUTE: short, thumpy notes."] },
  { id: "sub", nm: "SUB", grp: "BASS", voices: "1 (POLY 4)", cpu: "4.2", img: ["fw/sel_sub", "The SEL page on SUB: its picture and its first four values"],
    what: "A clean, tonal sub bass.",
    banks: [[["MODE", "LEGATO RETRIG POLY"], ["OCT", "±2"], ["WAVE", "sine .. square"], ["HARM", "small speakers"]], ["DROP", "D TIME", "GLIDE", "CLICK"], ["C TONE", ["DRIVE", "clean at 0"], "TONE", "VELO"]],
    tips: ["LEGATO: hold into the next note, GLIDE slides.", "POLY: chords of 4."] },
  { id: "piano", nm: "PIANO", grp: "KEYS", voices: "6", cpu: "~5.7", img: ["fw/pic_piano", "The SEL page on PIANO: its picture and its first four values"],
    what: "A felt upright: soft and close, for lo-fi chords.",
    banks: [[["FELT", "darker, rounder"], "TONE", ["DECAY", "the ring"], ["RELEAS", "the damper"]], [["AGE", "drift, beating"], ["HAMMER", "action knock"], ["PEDAL", "damper thud"], "VEL"], [["OCT", "±2"]]],
    tips: ["HAMMER and PEDAL are silent at 0.", "The top keys have no dampers: they ring on.", "A new PIANO track starts with a 517 ms amp REL."] },
  { id: "keys", nm: "KEYS", grp: "KEYS", voices: "6", cpu: "4.6",
    what: "Four electric keyboards: TINE, REED, CLAV, TOY.",
    banks: [[["MODEL", "TINE REED CLAV TOY"], "TONE", ["BARK", "the growl"], "HAMMER"], ["BELL", "DECAY", "RELEAS", ["TREM", "tremolo"]], ["T RATE", "KEYTRK", "VEL", ["OCT", "±2"]]],
    tips: ["BARK: the growl a hard hit adds."] },
  { id: "organ", nm: "ORGAN", grp: "KEYS", voices: "8", cpu: "7.8", img: ["fw/pic_organ", "The SEL page on ORGAN: its picture and its first four values"],
    what: "Nine drawbars, percussion and the scanner vibrato.",
    banks: [[["16'", "0-8"], "5 1/3'", "8'", "4'"], ["2 2/3'", "2'", "1 3/5'", "1 1/3'"], ["1'", ["PERC", "OFF 2ND 3RD"], ["P DEC", "FAST SLOW"], "P LVL"], ["CLICK", "LEAK", ["VIB", "V1-V3 C1-C3"], ["OCT", "±2"]]],
    tips: ["PERC plays on a fresh chord.", "Fewer upper drawbars: cheaper voices."] },
  { id: "mallets", nm: "MALLETS", grp: "KEYS", voices: "6", cpu: "2.5", img: ["fw/sel_mallets", "The SEL page on MALLETS: its picture and its first four values"],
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
  { id: "wavetable", nm: "WAVETABLE", grp: "SYNTH", voices: "4", cpu: "12.8", img: ["fw/pic_wavetable", "The SEL page on WAVETABLE: its picture and its first four values"],
    what: "Morphing wavetables for leads and pads.",
    banks: [[["TABLE", "12 tables"], ["OCT", "±2"], ["POS", "the frame"], "WARP"], [["W MODE", "BEND SYNC MIRROR"], ["UNISON", "1-3"], "DETUNE", "SUB"]],
    tips: ["An LFO on POS: motion.", "UNISON 3 + MIRROR + SUB: the dearest voice."] },
  { id: "strings", nm: "STRINGS", grp: "ORCH", voices: "4", cpu: "9.0", img: ["fw/pic_bowed", "The SEL page on STRINGS: its picture and its first four values"],
    what: "Bowed or plucked: BOWED, PIZZ, NYLON, STEEL, ELECTRIC, HARP, KOTO.",
    banks: [[["MODE", "7 instruments"], ["OCT", "±2"], ["SIZE", "the body"], ["ONSET", "the pluck or bow"]], ["BRIGHT", ["POS", "where"], "VIB", "V RATE"], ["V DLY", ["ENSEM", "solo .. section"], "NOISE", "DECAY"], [["STRUM", "0-80 ms"], ["DIR", "DOWN UP ALT"]]],
    tips: ["STRUM spreads a chord like a hand.", "HARP rings on after you let go."] },
  { id: "ensemble", nm: "ENSEMBLE", grp: "ORCH", voices: "6", cpu: "2.5", img: ["fw/sel_ensemble", "The SEL page on ENSEMBLE: its picture and its first four values"],
    what: "A 70s string machine for slow pads.",
    banks: [["VIOLIN", "VIOLA", "CELLO", "TONE"], [["DEPTH", "ensemble"], "RATE", "BODY", ["OCT", "±2"]]],
    tips: ["Slow AMP ATK and REL: the swell."] },
  { id: "brass", nm: "BRASS", grp: "ORCH", voices: "6", cpu: "7.4",
    what: "Trumpet, horn, trombone, tuba, sax: solo or a section.",
    banks: [[["INSTR", "5 horns"], ["OCT", "±2"], "BRIGHT", "DYN"], ["ATTACK", "BREATH", ["SCOOP", "rise into it"], "VIB"], ["V RATE", "V DLY", ["MUTE", "OPEN STRAIT CUP HARMON"], ["ENSEM", "solo .. 3"]]],
    tips: ["MUTE changes the bell."] },
  { id: "flute", nm: "FLUTE", grp: "ORCH", voices: "1 (POLY 4)", cpu: "4.6", img: ["fw/sel_flute", "The SEL page on FLUTE: its picture and its first four values"],
    what: "Flute, low flute, pan pipe, recorder, whistle.",
    banks: [[["MODEL", "5 pipes"], ["OCT", "±2"], ["MODE", "LEGATO POLY"], "BREATH"], ["TONE", ["OVERBL", "the octave"], ["CHIFF", "the attack"], "VIB"], ["V RATE", "V DLY", "SLUR"]],
    tips: ["LEGATO: hold into the next note, it slurs."] },
  { id: "choir", nm: "CHOIR", grp: "ORCH", voices: "6", cpu: "9.7", img: ["fw/pic_choir", "The SEL page on CHOIR: its picture and its first four values"],
    what: "A small section of singers: vowels and hums.",
    banks: [[["VOWEL", "OO .. EE, MM"], ["OCT", "±2"], ["GENDER", "men .. women"], ["SIZE", "1-4 singers"]], ["SPREAD", "BREATH", "VIB", "V RATE"], [["SOFT", "slow entry"], "TONE"]],
    tips: ["An LFO on VOWEL: a slow morph."] },
  { id: "texture", nm: "TEXTURE", grp: "OTHER", voices: "1", cpu: "4.8", img: ["fw/sel_texture", "The SEL page on TEXTURE: its picture and its first four values"],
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


/* ------------------------------------------------------------------ callouts: numbered discs outside a picture */
const NS = "http://www.w3.org/2000/svg";
const PIN = "#ff58d8";
const mkEl = (tag, a, p) => { const e = document.createElementNS(NS, tag); for (const k in a) e.setAttribute(k, a[k]); if (p) p.appendChild(e); return e; };

/* geometry: boxes are [x, y, w, h] */
const inter = (a, b) => a[0] < b[0] + b[2] && b[0] < a[0] + a[2] && a[1] < b[1] + b[3] && b[1] < a[1] + a[3];
/* the length of the segment p-q inside box b (Liang-Barsky), 0 when it misses */
function clipLen(p, q, b, pad = 0) {
  const dx = q[0] - p[0], dy = q[1] - p[1];
  let t0 = 0, t1 = 1;
  const x0 = b[0] - pad, x1 = b[0] + b[2] + pad, y0 = b[1] - pad, y1 = b[1] + b[3] + pad;
  for (const [pp, qq] of [[-dx, p[0] - x0], [dx, x1 - p[0]], [-dy, p[1] - y0], [dy, y1 - p[1]]]) {
    if (pp === 0) { if (qq < 0) return 0; continue; }
    const r = qq / pp;
    if (pp < 0) { if (r > t1) return 0; if (r > t0) t0 = r; } else { if (r < t0) return 0; if (r < t1) t1 = r; }
  }
  return t1 > t0 ? (t1 - t0) * Math.hypot(dx, dy) : 0;
}
const ccw = (a, b, c) => (c[1] - a[1]) * (b[0] - a[0]) - (b[1] - a[1]) * (c[0] - a[0]);
const crosses = (a, b, c, d) => ccw(a, c, d) * ccw(b, c, d) < 0 && ccw(a, b, c) * ccw(a, b, d) < 0;
/* the point of shape s nearest to p (a box: clamped onto its edge; a circle: on its rim) */
function nearest(s, p) {
  if (s.r != null) { const dx = p[0] - s.cx, dy = p[1] - s.cy, d = Math.hypot(dx, dy) || 1; return [s.cx + dx / d * s.r, s.cy + dy / d * s.r]; }
  const [x, y, w, h] = s.box;
  return [Math.max(x, Math.min(x + w, p[0])), Math.max(y, Math.min(y + h, p[1]))];
}
const boxOf = s => s.r != null ? [s.cx - s.r, s.cy - s.r, 2 * s.r, 2 * s.r] : s.box;

/* Lay out the callouts of one picture.
 *   svg: the picture (its viewBox is set here: the device box plus a margin for the discs)
 *   spec: { dev: [x, y, w, h] the device, entries: [{ n: "1", shapes: [{ box } | { cx, cy, r }] }],
 *           obstacles: [{ box, pen }] (labels and controls a leader should not cross), screen: box | null }
 * The discs sit outside dev, on the side that gives the shortest leader crossing the fewest obstacles, other leaders
 * and the screen's content; never on each other. A disc is about 32 px across on a wide screen, 27 px on a phone. */
function callouts(svg, spec) {
  const W = svg.getBoundingClientRect().width || svg.parentNode.getBoundingClientRect().width;
  if (!W) return false;
  const [dx, dy, dw, dh] = spec.dev, d = W < 600 ? 27 : 32;
  const R = Math.max(12, d * (dw + 48) / (2 * W - 4 * d)), M = 2 * R + 24, scale = W / (dw + 2 * M), px = 1 / scale;
  svg.setAttribute("viewBox", `${dx - M} ${dy - M} ${dw + 2 * M} ${dh + 2 * M}`);
  svg.dataset.dev = spec.dev.join(" ");
  const old = svg.querySelector(".g-callouts"); if (old) old.remove();
  const layer = mkEl("g", { class: "g-callouts", "aria-hidden": "true" }, svg);
  /* the outlines, each shape once */
  const drawn = new Set();
  for (const e of spec.entries) for (const s of e.shapes) {
    const key = JSON.stringify(boxOf(s)); if (drawn.has(key)) continue; drawn.add(key);
    const a = s.r != null ? ["circle", { cx: s.cx, cy: s.cy, r: s.r }] : ["rect", { x: s.box[0], y: s.box[1], width: s.box[2], height: s.box[3], rx: s.rx || 2 * px }];
    mkEl(a[0], { ...a[1], fill: "none", stroke: "#000", "stroke-width": 4.5 * px }, layer);
    mkEl(a[0], { ...a[1], fill: "none", stroke: PIN, "stroke-width": 2.5 * px, class: "g-tgt", "data-n": e.n }, layer);
  }
  /* the discs, one entry after another */
  const c = R + 14, sides = [
    t => [dx - c + t * (dw + 2 * c), dy - c], t => [dx - c + t * (dw + 2 * c), dy + dh + c],
    t => [dx - c, dy - c + t * (dh + 2 * c)], t => [dx + dw + c, dy - c + t * (dh + 2 * c)]];
  const placed = [], leaders = [];
  for (const e of spec.entries) {
    let best = null;
    for (const side of sides) {
      const len = side === sides[0] || side === sides[1] ? dw + 2 * c : dh + 2 * c, steps = Math.max(8, Math.floor(len / 14));
      for (let i = 0; i <= steps; i++) {
        const p = side(i / steps);
        if (placed.some(q => Math.max(Math.abs(q[0] - p[0]), Math.abs(q[1] - p[1])) < 2 * R + 10)) continue;   /* (their boxes apart) */
        let cost = 0; const segs = [];
        for (const s of e.shapes) {
          const a = nearest(s, p), L = Math.hypot(a[0] - p[0], a[1] - p[1]) || 1, b = [p[0] + (a[0] - p[0]) / L * R, p[1] + (a[1] - p[1]) / L * R];
          cost += L; segs.push([b, a]);
          const own = boxOf(s);
          for (const o of spec.obstacles) if ((o.label || !inter(o.box, own)) && clipLen(b, a, o.box, 2) > 0) cost += o.pen;   /* (its own label counts) */
          if (spec.screen) { const inside = clipLen(b, a, spec.screen) - clipLen(b, a, own); cost += Math.max(0, inside) * 3; }
          for (const [u, v] of leaders) if (crosses(b, a, u, v)) cost += 3000;
          for (const o of spec.entries) if (o !== e) for (const t of o.shapes) if (clipLen(b, a, boxOf(t), 1) > 0) cost += 900;
        }
        if (!best || cost < best.cost) best = { p, cost, segs };
      }
    }
    if (!best) continue;
    placed.push(best.p);
    const g = mkEl("g", { class: "g-disc", "data-n": e.n }, layer);
    for (const [b, a] of best.segs) {
      leaders.push([b, a]);
      mkEl("line", { x1: b[0], y1: b[1], x2: a[0], y2: a[1], stroke: "#000", "stroke-width": 4 * px, "stroke-linecap": "round" }, layer);
      mkEl("line", { x1: b[0], y1: b[1], x2: a[0], y2: a[1], stroke: PIN, "stroke-width": 2 * px, "stroke-linecap": "round", class: "g-leader" }, layer);
    }
    layer.appendChild(g);                                     /* (the discs over every leader) */
    const [x, y] = best.p;                                    /* (a round disc always: two digits get a smaller face) */
    mkEl("circle", { cx: x, cy: y, r: R + 3 * px, fill: "#fff" }, g);
    mkEl("circle", { cx: x, cy: y, r: R, fill: PIN, stroke: "#000", "stroke-width": 3 * px }, g);
    const t = mkEl("text", { x, y: y + R * 0.05, "text-anchor": "middle", "dominant-baseline": "central", class: "g-pintext", "font-size": R * (e.n.length > 1 ? 0.62 : 0.9) }, g);
    t.textContent = e.n;
  }
  for (const g of layer.querySelectorAll(".g-disc")) layer.appendChild(g);
  return true;
}

/* ------------------------------------------------------------------ the device: fm1-base's panel, a capture in its bezel */
const KNOB_OF = { K1: "KNOB1", K2: "KNOB2", K3: "KNOB3", K4: "KNOB4", ALGO: "ALGORITHM" };
const SCR = [302, 46, 232, 232];                             /* the capture inside the bezel (300, 44, 236 x 236) */
const scr = ([x, y, w, h]) => [SCR[0] + x * SCR[2] / 240, SCR[1] + y * SCR[3] / 240, w * SCR[2] / 240, h * SCR[3] / 240];
/* the device for one numbered list: shot (a capture or null), items [{ n, p: [controls], s: screen box, hold }],
 * lit [controls lit only] -> { svg, spec } */
function device(shot, label, items, lit = []) {
  const svg = mkEl("svg", { viewBox: "0 0 1000 640", class: "g-dev", role: "img", "aria-label": label });
  const P = fm1Panel(svg);
  if (shot) {
    const cp = mkEl("clipPath", { id: "g-scr-" + Math.random().toString(36).slice(2) }, svg);
    mkEl("rect", { x: SCR[0], y: SCR[1], width: SCR[2], height: SCR[3], rx: 8 }, cp);
    mkEl("image", { href: IMG(shot), x: SCR[0], y: SCR[1], width: SCR[2], height: SCR[3], preserveAspectRatio: "none", "clip-path": `url(#${cp.id})`, class: "g-scrimg" }, svg);
  }
  const box = g => { const r = g.querySelector("rect"); return ["x", "y", "width", "height"].map(a => +r.getAttribute(a)); };
  const label17 = (k) => { const n = k.label.length * 9.5 + 8; return [k.x - n / 2, k.y - k.r - 30, n, 22]; };
  /* every control: its shape, what to light */
  const ctl = at => {
    const b = P.buttonsByLabel[at];
    if (b) { const [x, y, w, h] = box(b.g); return { shape: { box: [x - 5, y - 5, w + 10, h + 10], rx: 12 }, bit: PANEL_BTN[at], g: b.g }; }
    const m = /^([WB])(\d+)$/.exec(at);
    if (m) {
      const key = (m[1] === "W" ? PANEL_WHITE_K : PANEL_BLACK_K)[+m[2] - 1], [x, y, w, h] = box(P.keys[key].g);
      return { shape: { box: [x - 4, y - 4, w + 8, h + 8], rx: w / 2 + 4 }, key, g: P.keys[key].g };
    }
    const k = P.knobs[KNOB_OF[at] || at];
    if (k) return { shape: { cx: k.x, cy: k.y, r: k.r + 9 }, knob: k, g: k.g };
    throw new Error(`guide: no control ${at}`);
  };
  /* a run of neighbours (K1 K2 K3 K4, white 1-12) becomes one box around them all */
  const group = list => {
    const out = []; let run = [];
    const kindOf = a => /^K\d$|^KNOB/.test(a) ? "K" : a[0] === "W" && /^W\d+$/.test(a) ? "W" : a[0] === "B" && /^B\d+$/.test(a) ? "B" : null;
    const idx = a => +a.replace(/\D/g, "");
    const flush = () => {
      if (!run.length) return;
      if (run.length === 1) out.push(ctl(run[0]).shape);
      else {
        const bs = run.map(a => boxOf(ctl(a).shape)), x0 = Math.min(...bs.map(b => b[0])), y0 = Math.min(...bs.map(b => b[1])),
              x1 = Math.max(...bs.map(b => b[0] + b[2])), y1 = Math.max(...bs.map(b => b[1] + b[3]));
        out.push({ box: [x0 - 4, y0 - 4, x1 - x0 + 8, y1 - y0 + 8], rx: 16 });
      }
      run = [];
    };
    for (const a of list) {
      const k = kindOf(a), last = run[run.length - 1];
      if (last && k && kindOf(last) === k && idx(a) === idx(last) + 1) run.push(a);
      else { flush(); run = [a]; }
    }
    flush();
    return out;
  };
  let bits = 0, keys = 0;
  const light = (at, hold) => {
    const c = ctl(at);
    if (c.bit != null) bits |= 1 << c.bit;
    if (c.key != null) keys |= 1 << c.key;
    if (hold) c.g.style.setProperty("--panel-lit", "#9ad8ff"), c.g.style.setProperty("--panel-lit-white", "#9ad8ff"), c.g.style.setProperty("--panel-lit-black", "#7bd6ff");
  };
  for (const at of lit) light(at);
  const entries = new Map();
  for (const it of items) {
    for (const at of it.p || []) light(at, it.hold);
    const shapes = [...group(it.p || []), ...(it.s ? [{ box: scr(it.s), rx: 3 }] : [])];
    if (!shapes.length) continue;
    const k = String(it.n);
    if (!entries.has(k)) entries.set(k, { n: k, shapes: [] });
    entries.get(k).shapes.push(...shapes);
  }
  P.lights(bits, keys);
  /* what a leader must stay off: every knob and its label, every button, the keys a little */
  const obstacles = [];
  for (const k of Object.values(P.knobs)) { obstacles.push({ box: [k.x - k.r - 9, k.y - k.r - 9, 2 * k.r + 18, 2 * k.r + 18], pen: 700 }); obstacles.push({ box: label17(k), pen: 900, label: true }); }
  for (const b of P.buttons) if (b) obstacles.push({ box: box(b.g), pen: 700 });
  for (const k of P.keys) if (k) obstacles.push({ box: box(k.g), pen: 120 });
  for (const e of entries.values()) for (const s of e.shapes) if (s.box && s.box[0] >= SCR[0] && s.box[1] >= SCR[1] && s.box[0] < SCR[0] + SCR[2]) obstacles.push({ box: s.box, pen: 900 });
  return { svg, spec: { dev: [4, 4, 992, 632], entries: [...entries.values()], obstacles, screen: shot ? SCR : null } };
}
/* a capture alone, its parts boxed and numbered (the screen's anatomy) */
function screenFig(shot, label, items) {
  const svg = mkEl("svg", { viewBox: "0 0 240 240", class: "g-dev g-scronly", role: "img", "aria-label": label });
  mkEl("image", { href: IMG(shot), x: 0, y: 0, width: 240, height: 240, preserveAspectRatio: "none", class: "g-scrimg" }, svg);
  const entries = items.map(it => ({ n: String(it.n), shapes: [{ box: it.s, rx: 2 }] }));
  return { svg, spec: { dev: [0, 0, 240, 240], entries, obstacles: [], screen: [0, 0, 240, 240] } };
}

/* a Controls layer -> its numbered items (a run of keys with the same kind of label is one item) */
function layerItems(L) {
  const items = [], held = new Set((L.hold || []).map(h => h.replace(/^W(\d+)$/, (_, i) => "W" + (+i + 1))));
  const add = (p, key, lab, desc, hold) => items.push({ p, key, lab, desc, hold });
  const KN = { MASTER: "MASTER", SELECT: "SELECT", PRESETS: "PRESETS", ALGORITHM: "ALGO", KNOB1: "K1", KNOB2: "K2", KNOB3: "K3", KNOB4: "K4" };
  for (const n of L.hold || []) if (/^[A-Z+-]+$/.test(n) && !(L.b || {})[n]) add([n], n, "", "Hold.", true);
  for (const n in (L.b || {})) add([n], n, "", L.b[n], held.has(n));
  let last = null;
  for (const n in (L.k || {})) {
    const [lab, desc] = L.k[n], k = n.startsWith("KNOB") ? "K" + n.slice(4) : n;
    if (!desc && last && last.lab === lab && /^K\d/.test(k)) { last.p.push(k); last.key = last.key.replace(/(-K\d)?$/, "") + "-" + k; continue; }
    add([k], KN[n] || n, lab, desc, false); last = items[items.length - 1];
  }
  const runs = (arr, P) => {
    let i = 0;
    while (i < (arr || []).length) {
      if (!arr[i]) { i++; continue; }
      let j = i; while (j + 1 < arr.length && arr[j + 1]) j++;
      const run = arr.slice(i, j + 1), keys = run.map((_, k) => P + (i + k + 1)), hold = keys.some(x => held.has(x));
      const labs = run.map(r => r[0]), descs = run.map(r => r[1]).filter(Boolean);
      const num = labs.map(l => /^(.*?)\s*(\d+)$/.exec(l));
      const lab = labs.length === 1 ? labs[0] : num.every((m, k) => m && m[1] === num[0][1] && +m[2] === +num[0][2] + k) ? `${num[0][1]} ${num[0][2]}-${num[num.length - 1][2]}`.trim() : labs.join(", ");
      add(keys, (P === "W" ? "WHITE " : "BLACK ") + (i + 1) + (j > i ? "-" + (j + 1) : ""), lab, descs.join(" "), hold);
      i = j + 1;
    }
  };
  runs(L.w, "W"); runs(L.bl, "B");
  return items.map((it, i) => ({ ...it, n: i + 1 }));
}

/* ------------------------------------------------------------------ the module */
export function mountGuide(el, { section } = {}) {
  const uid = "g" + (++MOUNTS) + "-";
  el.classList.add("guide");
  const off = [];                                  /* listeners to remove on destroy */
  const on = (t, ev, f, o) => { t.addEventListener(ev, f, o); off.push(() => t.removeEventListener(ev, f, o)); };
  const $ = s => el.querySelector(s), $$ = s => [...el.querySelectorAll(s)];
  const sid = s => uid + s;
  const num = (n, cls = "") => `<span class="g-n ${cls}" aria-hidden="true">${n}</span>`;
  const kc = p => {
    if (!p) return `<span class="g-kc g-none"><b>--</b></span>`;
    const [n, h] = Array.isArray(p) ? p : [p, ""];
    return `<span class="g-kc"><b>${esc(n)}</b>${h ? `<i>${esc(h)}</i>` : ""}</span>`;
  };
  const bank = (lab, cells, cls = "") => `<div class="g-bk ${cls}"><span class="g-bn">${esc(lab)}</span>${[0, 1, 2, 3].map(k => kc(cells[k])).join("")}</div>`;
  const notes = l => l && l.length ? `<ul class="g-notes">${l.map(t => `<li>${fmt(t)}</li>`).join("")}</ul>` : "";
  const fact = (lab, html) => `<div class="g-fact"><span class="lab">${esc(lab)}</span><span>${html}</span></div>`;
  /* the figures are built when they come near (figs[i]: () => { svg, spec }) */
  const figs = [];
  const fig = (make, cls = "") => { figs.push(make); return `<figure class="g-fig g-devfig ${cls}" data-fig="${figs.length - 1}"></figure>`; };
  const acts = list => `<ol class="g-acts">${list.map(([n, html]) => `<li>${num(n)}<span>${html}</span></li>`).join("")}</ol>`;
  const item = (sec, id, html, cls = "") => `<div class="g-item ${cls}" id="${sid(sec + "-" + id)}" data-sec="${sec}" data-item="${esc(id)}">${html}</div>`;

  /* ---- the sub-entries of the contents: [section, id, name] */
  const SUBS = {
    start: STEPS.map((s, i) => [String(i + 1), s.t, i + 1]),
    controls: LAYERS.map(l => [l.id, l.tab]),
    screen: [["anatomy", "Anatomy"], ["pages", "The pages"]],
    engines: [...ENGINES.map(e => [e.id, e.nm]), ["drums", "Drum models"], ["tune", "Tune + lo-fi"]],
    fx: [["chain", "The chain"], ["inserts", "Inserts"], ["sends", "Sends + master"], ["punch", "Punch-ins"]],
    projects: [["saving", "Saving"], ["picker", "Slots + picker"], ["kits", "Kits"], ["own", "The FM-1's own"], ["backup", "Backup + stems"]],
    combos: COMBOS.map(([g]) => [slug(g), g]),
  };
  const toc = SECTIONS.map(([g, l]) => `<li class="g-tocg"><span class="lab">${esc(g)}</span><ul>${l.map(([id, n]) => `<li class="g-tocs" data-sec="${id}">
      <div class="g-tocrow"><a class="g-tl" href="#guide/${id}" data-sec="${id}">${esc(n)}</a><button type="button" class="g-fold" aria-expanded="false" aria-controls="${sid("sub-" + id)}" aria-label="${esc(n)}: show its parts"><span aria-hidden="true">+</span></button></div>
      <ol class="g-tocsub" id="${sid("sub-" + id)}" hidden>${SUBS[id].map(([sub, name, k]) => `<li><a class="g-tl g-ts" href="#guide/${id}/${encodeURIComponent(sub)}" data-sec="${id}" data-item="${esc(sub)}">${k ? num(k, "g-n-s") : ""}${esc(name)}</a></li>`).join("")}</ol>
    </li>`).join("")}</ul></li>`).join("");

  const stepItems = s => s.acts.map(([, a], k) => ({ n: k + 1, ...a }));
  const layerHtml = L => {
    const its = layerItems(L);
    return item("controls", L.id, `<article class="plate g-layer">
      <header class="g-layhead"><h3>${esc(L.tab)}</h3><div class="g-how">${esc(L.how)}</div><p>${esc(L.intro)}</p></header>
      ${fig(() => device(L.shot, `The FM-1 for ${L.tab}: the controls it uses outlined and numbered, the screen on its own`, its))}
      ${acts(its.map(it => [it.n, `<b class="${it.hold ? "g-h" : "g-k"}">${esc(it.key)}</b>${it.lab ? ` <b class="g-lab">${esc(it.lab)}</b>` : ""}${it.desc ? ` · ${esc(it.desc)}` : ""}`]))}
      ${L.notes && L.notes.length ? notes(L.notes) : ""}
    </article>`);
  };
  const engineHtml = e => item("engines", e.id, `<article class="plate g-engine">
      <div class="g-ehead"><h3>${esc(e.nm)} <span class="lab">${esc(e.grp)}</span></h3>
        <div class="lcd g-elcd"><span><span class="g-dim">VOICES</span> ${esc(e.voices)}</span><span><span class="g-dim">CPU</span> ${esc(e.cpu)}%</span></div></div>
      <p>${esc(e.what)}</p>
      <div class="g-ecols">
        <div class="g-stack">
          ${e.banks.length ? `<span class="lab">SEL banks · K1-K4</span>` : `<span class="lab">SEL · TUNE only</span>`}
          <div class="g-bks">${e.banks.map((b, i) => bank("B" + (i + 1), b)).join("")}${bank("TUNE", [["PITCH", "±24 st"], ["FINE", "±100 ct"], e.id === "kit" ? null : ["NOTE", "a step's note"], null], "g-tune")}</div>
          ${notes(e.tips)}
        </div>
        ${e.img ? `<div class="g-eimg">${img(e.img[0], e.img[1])}</div>` : ""}
      </div>
      ${e.id === "kit" ? `<span class="lab">A new kit · black keys 1-11</span><div class="chips">${KIT.map(s => `<span class="chip">${esc(s)}</span>`).join("")}</div>
        <span class="lab">Factory kits · hold SEL, turn PRESETS</span><div class="chips">${KITS.map(s => `<span class="chip">${esc(s)}</span>`).join("")}</div>` : ""}
    </article>`);
  const card = (sec, id, name, tag, what, vals) => item(sec, id, `<div class="g-mcard"><div class="g-mh"><b class="g-k">${esc(name)}</b>${tag ? `<span class="lab">${esc(tag)}</span>` : ""}</div><p>${esc(what)}</p><p class="g-vals">${vals.map(esc).join(" · ")}</p></div>`, "g-mitem");

  el.innerHTML = `
  <div class="g-wrap">
    <nav class="g-toc" aria-label="Guide contents">
      <button type="button" class="g-tocbtn" aria-expanded="false" aria-controls="${sid("toclist")}"><span class="lab">Contents</span><span class="g-tocnow">Quick start</span><span class="g-caret" aria-hidden="true">v</span></button>
      <ul class="g-toclist" id="${sid("toclist")}">${toc}</ul>
    </nav>
    <div class="g-body">
    <div class="plate g-bar">
      <h2 class="g-title px">r10.groove <span>guide</span></h2>
      <div class="lcd g-fw">FW 0.2.24</div>
    </div>

    <section class="g-sec" data-sec="start" id="${sid("start")}" aria-labelledby="${sid("h-start")}">
      <div class="plate g-hero">
        <div class="g-stack">
          <h2 id="${sid("h-start")}">Quick start</h2>
          <p>Nine steps to a beat. Not installed yet? Press ${fmt("[UPDATE]")} on this page.</p>
        </div>
        <div class="chips">${["12 TRACKS", "17 ENGINES", "64 PATTERNS", "4 PROJECTS"].map(c => `<span class="chip">${c}</span>`).join("")}</div>
      </div>
      ${STEPS.map((s, i) => item("start", String(i + 1), `<article class="plate g-step" data-step="${i + 1}" aria-labelledby="${sid("st" + (i + 1))}">
        <header class="g-stephead">${num(i + 1, "g-n-big")}<div><h3 id="${sid("st" + (i + 1))}">${esc(s.t)}</h3><p class="g-sub">${esc(s.sub)}</p></div></header>
        ${fig(() => device(s.shot, `The FM-1 for step ${i + 1}, ${s.t}: ${s.alt}; the controls and the screen's parts this step uses outlined and numbered`, stepItems(s), s.acts.flatMap(([, a]) => a.lit || [])), "g-stepfig")}
        ${acts(s.acts.map(([t], k) => [k + 1, fmt(t)]))}
      </article>`)).join("")}
    </section>

    <section class="g-sec" data-sec="controls" id="${sid("controls")}" aria-labelledby="${sid("h-controls")}">
      <div class="plate g-stack">
        <h2 id="${sid("h-controls")}">Controls</h2>
        <p>A layer is what the panel does while a button is held, or while the keys are in a mode. Here is every layer.</p>
        <div class="g-keyleg"><span><i class="g-sw g-sw-h"></i>HOLD FIRST</span><span><i class="g-sw g-sw-p"></i>THEN PRESS / TURN</span></div>
      </div>
      ${LAYERS.map(layerHtml).join("")}
    </section>

    <section class="g-sec" data-sec="screen" id="${sid("screen")}" aria-labelledby="${sid("h-screen")}">
      ${item("screen", "anatomy", `<div class="plate g-stack">
        <h2 id="${sid("h-screen")}">The screen</h2>
        <div class="g-anat">
          ${fig(() => screenFig("fw/step", "The kit playing: header on top, the KIT view, the step strip, the knob values at the bottom; the four parts numbered", ANAT.map(([, , b], i) => ({ n: i + 1, s: b }))), "g-anatfig")}
          ${acts(ANAT.map(([n, t], i) => [i + 1, `<b class="g-k">${esc(n)}</b> ${esc(t)}`]))}
        </div>
        <div class="g-facts">
          ${fact("Steps", "Bar height: velocity. White cap: accent. Checker: sometimes. Lines: ratchets. Violet dot: locks. The playing step lights white.")}
          ${fact("Colours", "Each page has one: SEL green, ENV sky, LFO violet, FX teal, GLO lemon, EDIT tan, ARP slate.")}
          ${fact("CPU %", "Orange: the audio ran late since power-on. Flashing: making room.")}
          ${fact("Messages", "Orange frame: a warning. SAFE START: the last start failed; an empty project plays, your save is kept.")}
        </div>
      </div>`)}
      ${item("screen", "pages", `<div class="plate g-stack">
        <h2>The pages</h2>
        <p>Press a page button, again for its next bank. K1-K4 edit what is shown.</p>
        <div class="g-cards">${PAGECARDS.map(([im, nm, line, banks, alt]) => `<div class="g-card">${img(im, alt)}<span class="g-cn">${esc(nm)}</span><span>${esc(line)}</span><span class="g-cb">${esc(banks)}</span></div>`).join("")}</div>
      </div>`)}
    </section>

    <section class="g-sec" data-sec="engines" id="${sid("engines")}" aria-labelledby="${sid("h-engines")}">
      <div class="plate g-stack">
        <h2 id="${sid("h-engines")}">Engines</h2>
        <p>Switch: hold ${fmt("{SEL}")}, turn ${fmt("[PRESETS]")}, then ${fmt("[SEL]")} or a white key. Or ${fmt("[GLO]")} › TRACK, K3.</p>
        <div class="lcd g-tracks" aria-label="A new project's tracks">${DEFAULT_TRACKS.map((t, i) => `<span><span class="g-dim">${i + 1}</span> ${t}</span>`).join("")}</div>
      </div>
      ${EGROUPS.map(g => `<h3 class="g-grp">${esc(g)}</h3>${ENGINES.filter(e => e.grp === g).map(engineHtml).join("")}`).join("")}
      ${item("engines", "drums", `<div class="plate g-stack">
        <h2>Drum models</h2>
        <p>The KIT: SEL bank 3, ${fmt("[K1]")} MODEL. Any kit mixes them. Each model's eight knobs:</p>
        ${DRUMS.map(([f, ms]) => `<h3 class="g-grp">${esc(f)}</h3><div class="g-mgrid">${ms.map(([n, w, v]) => card("engines", "drum-" + slug(n), n, "", w, v.split(" "))).join("")}</div>`).join("")}
      </div>`)}
      ${item("engines", "tune", `<div class="g-two">
        <div class="plate g-stack">
          <h2>Tune</h2>
          <p>SEL's last bank, on every engine.</p>
          <div class="g-bks">${bank("TUNE", [["PITCH", "±24 st"], ["FINE", "±100 ct"], ["NOTE", "a step's note"], null])}</div>
          ${notes(["NOTE: not on a KIT.", "Vibrato: LFO DEST FINE, DEPTH about 10, RATE about 5 Hz."])}
        </div>
        <div class="plate g-stack">
          <h2>Lo-fi rate</h2>
          <p>GLO › LO-FI: a track at 44, 22 or 11 kHz.</p>
          <div class="g-bks">${bank("LO-FI", [["RATE", "GLB 44K 22K 11K"], ["GRIT", "GLB CLEAN GRIT"], ["GLB RATE", "a ceiling"], ["GLB GRIT", "the project"]])}</div>
          ${notes(["CLEAN: darker. GRIT: the aliased crunch.", "Cheaper too: 22K about two thirds, 11K half."])}
        </div>
      </div>`)}
    </section>

    <section class="g-sec" data-sec="fx" id="${sid("fx")}" aria-labelledby="${sid("h-fx")}">
      ${item("fx", "chain", `<div class="plate g-stack">
        <h2 id="${sid("h-fx")}">FX</h2>
        <div class="lcd g-chain">TRACK › INSERT 1 › INSERT 2 › VOL PAN › MASTER<br><span class="g-dim">SEND A › DELAY · SEND B › REVERB</span><br>MASTER › INS 1 › INS 2 › EQ › COMP › LIMITER</div>
      </div>`)}
      ${item("fx", "inserts", `<div class="plate g-stack">
        <h2>Inserts</h2>
        <p>FX page, bank 1 or 3: K1 TYPE. Browse, then ${fmt("[FX]")}, ${fmt("[SEL]")} or a white key. Every type:</p>
        ${INSERTS.map(([g, l]) => `<h3 class="g-grp">${esc(g)}</h3><div class="g-mgrid">${l.map(([n, w, v]) => card("fx", "ins-" + slug(n), n, "", w, v.split(" ").reduce((a, x) => { if (x === "Q" && a.length) a[a.length - 1] += " Q"; else a.push(x); return a; }, []))).join("")}</div>`).join("")}
      </div>`)}
      ${item("fx", "sends", `<div class="plate g-stack">
        <h2>Sends + master</h2>
        <div class="g-bks">
          ${bank("DLY 1", ["TIME", "MS", ["FDBK", "to 95 %"], "HP"])}${bank("DLY 2", ["LP", ["MODE", "MONO PING WIDE"], "MOD", ["LOFI", "gritty repeats"]])}
          ${bank("REV 1", ["SIZE", "DECAY", "PRE", "DAMP"])}${bank("REV 2", ["WIDTH", ["TYPE", "ROOM PLATE HALL"], "LOCUT", null])}
          ${bank("EQ", ["LOW", "MID", "MFREQ", "HIGH"])}${bank("COMP", ["THRESH", "RATIO", "ATTACK", "RELEAS"])}${bank("OUT", ["MAKEUP", ["GLUE", "comp mix"], ["CEIL", "the limit"], "LIM RL"])}
        </div>
        ${notes(["Delay and reverb: FX page, after the sends. The master: GLO, after PERFORM.", "The limiter is last: the output never passes CEIL."])}
      </div>`)}
      ${item("fx", "punch", `<div class="plate g-stack">
        <h2>Punch-ins</h2>
        <p>Hold ${fmt("{FX}")}: 16 effects on the white keys. ${fmt("[OCT+]")}: 16 more. Hold 2 s: latched. ${fmt("[K1-K4]")}: the held one's values.</p>
        <div class="g-pair">${img("fw/punch_latched", "The punch-in layer, latched, page 1: LP FILTER touched, its values on the knobs")}${img("fw/punch_page2", "The punch-in layer, page 2: SCRATCH touched, its values on the knobs")}</div>
        ${PINS.map(([pg, l]) => `<h3 class="g-grp">${esc(pg)}</h3><div class="g-mgrid">${l.map(([n, w, v], i) => card("fx", "pin-" + slug(n), n, "W" + (i + 1), w, v.split(" "))).join("")}</div>`).join("")}
        ${notes(["REC on while playing: they record into the pattern's step-FX lane.", "Step-enter it: touch a punch-in, then [SEQ]. Steps 1-16, OCT+ for more."])}
      </div>`)}
    </section>

    <section class="g-sec" data-sec="projects" id="${sid("projects")}" aria-labelledby="${sid("h-projects")}">
      ${item("projects", "saving", `<div class="plate g-stack">
        <h2 id="${sid("h-projects")}">Projects</h2>
        <div class="g-bks">${bank("SAVE", [["STOP", "first"], ["SAVE", "tap"], ["LIT", "unsaved changes"], null])}</div>
        ${notes(["Nothing saves by itself.", "The FM-1 starts on the project saved last."])}
      </div>`)}
      ${item("projects", "picker", `<div class="plate g-stack">
        <h2>Slots + picker</h2>
        <div class="g-anat">
          ${img("fw/project", "The project picker: slot 01 in use, 02-04 empty")}
          <div class="g-stack">
            <p>${fmt("{HOME}")} + ${fmt("[SAVE]")}: 4 slots.</p>
            <div class="g-bks">${bank("PICK", [["K1", "the slot"], ["K2", "LOAD SAVE NEW CLEAR"], ["SAVE", "does it"], null])}</div>
            ${notes(["NEW: an empty project. The slot keeps its copy until you SAVE.", "CLEAR: empties the slot now. It asks first: SAVE = YES."])}
          </div>
        </div>
      </div>`)}
      ${item("projects", "kits", `<div class="plate g-stack">
        <h2>Kits</h2>
        <p>Presets are kits only. A sound lives in its project.</p>
        <div class="g-bks">${bank("KIT", [["SEL+PRESETS", "browse kits"], ["SEL+SAVE", "name, save"], ["10", "your slots"], null])}</div>
        <div class="chips">${KITS.map(k => `<span class="chip">${esc(k)}</span>`).join("")}</div>
      </div>`)}
      ${item("projects", "own", `<div class="plate g-stack">
        <h2>The FM-1's own</h2>
        <p>Kept for every project, across power-offs.</p>
        <div class="g-bks">${bank("GLO", [["CPU MODE", "CLICK, K4"], ["CLK OFS", "MIDI, K4"], ["PRG CHG", "REC, K4"], null])}</div>
        ${notes(["CPU MODE: LOW LAT (default) or POWER.", "CLK OFS: sync trim, -50 to +50 ms. Following a clock: -15 lines up.", "PRG CHG: IN picks patterns 0-63, OUT sends on channel 16."])}
      </div>`)}
      ${item("projects", "backup", `<div class="plate g-stack">
        <h2>Backup + stems</h2>
        <p>${fmt("[PROJECTS]")} on this page: pull a project, render stems. ${fmt("[UPDATE]")} backs up first.</p>
        ${notes(["Backups are .r10g files.", "Stems render with the firmware's own code."])}
      </div>`)}
    </section>

    <section class="g-sec" data-sec="combos" id="${sid("combos")}" aria-labelledby="${sid("h-combos")}">
      <div class="plate g-stack">
        <h2 id="${sid("h-combos")}">Every combo</h2>
        <div class="g-filter"><label class="g-pick"><span class="lab">Find</span><input class="g-q" type="search" placeholder="HOME, mute, lock" autocomplete="off" spellcheck="false"></label><span class="lcd g-qn" aria-live="polite"></span></div>
      </div>
      ${COMBOS.map(([g, rows]) => item("combos", slug(g), `<div class="plate g-stack g-cgrp"><h3>${esc(g)}</h3><div class="g-tablebox"><table><tbody>${rows.map(([c, w]) => `<tr><td class="g-c">${fmt(c)}</td><td>${esc(w)}</td></tr>`).join("")}</tbody></table></div></div>`)).join("")}
    </section>
    </div>
  </div>`;

  /* ---------------------------------------------------------------- the figures: built near the view, laid out to their width */
  const built = new Map();
  const layout = f => { const b = built.get(f); if (b && callouts(b.svg, b.spec)) b.w = f.clientWidth; };
  const build = f => {
    if (built.has(f)) return;
    const b = figs[+f.dataset.fig]();
    built.set(f, b);
    f.append(b.svg);
    layout(f);
  };
  const ro = new ResizeObserver(es => { for (const e of es) { const b = built.get(e.target); if (b && Math.abs((b.w || 0) - e.target.clientWidth) > 24) layout(e.target); } });
  const near = new IntersectionObserver(es => { for (const e of es) if (e.isIntersecting) { build(e.target); ro.observe(e.target); near.unobserve(e.target); } }, { rootMargin: "800px 0px" });
  $$(".g-devfig").forEach(f => near.observe(f));
  off.push(() => { near.disconnect(); ro.disconnect(); });
  /* (the page check builds them all at once) */
  on(el, "guide:buildall", () => $$(".g-devfig").forEach(f => { build(f); ro.observe(f); }));

  /* ---------------------------------------------------------------- pads flash on press (scoped) */
  on(el, "pointerdown", e => { const p = e.target.closest(".pad"); if (!p || !el.contains(p)) return; p.classList.add("flash"); setTimeout(() => p.classList.remove("flash"), 90); });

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

  /* ---------------------------------------------------------------- the contents: jump, fold, follow the scroll */
  const btn = $(".g-tocbtn"), list = $(".g-toclist"), now = $(".g-tocnow");
  const openToc = v => { btn.setAttribute("aria-expanded", String(v)); el.classList.toggle("g-tocopen", v); };
  on(btn, "click", () => openToc(btn.getAttribute("aria-expanded") !== "true"));
  on(list, "click", e => { if (e.target.closest("a")) openToc(false); });
  on(document, "keydown", e => { if (e.key === "Escape" && btn.getAttribute("aria-expanded") === "true") { openToc(false); btn.focus(); } });
  on(document, "click", e => { if (!e.target.closest(".g-toc") && btn.getAttribute("aria-expanded") === "true") openToc(false); });
  const userOpen = new Set();
  const fold = (id, v) => {
    const li = $(`.g-tocs[data-sec="${id}"]`), b = li.querySelector(".g-fold");
    b.setAttribute("aria-expanded", String(v)); b.querySelector("span").textContent = v ? "-" : "+";
    li.querySelector(".g-tocsub").hidden = !v;
  };
  /* a section's parts show while you are in it, or after its + (- folds them, even the current one's) */
  $$(".g-fold").forEach(b => on(b, "click", () => {
    const id = b.closest(".g-tocs").dataset.sec, v = b.getAttribute("aria-expanded") !== "true";
    userOpen.delete(id); userOpen.delete("!" + id);
    userOpen.add(v ? id : "!" + id);
    mark();
  }));

  let cur = null, curItem = "";
  const mark = () => {
    $$(".g-tl").forEach(a => {
      const v = a.dataset.item != null ? a.dataset.sec === cur && a.dataset.item === curItem : a.dataset.sec === cur;
      a.classList.toggle("g-now", v);
      if (v) a.setAttribute("aria-current", "true"); else a.removeAttribute("aria-current");
    });
    for (const id of SECTION_IDS) fold(id, !userOpen.has("!" + id) && (userOpen.has(id) || id === cur));
    const sub = curItem && (SUBS[cur] || []).find(([s]) => s === curItem);
    now.textContent = (SECTION_NAME[cur] || "Quick start") + (sub ? ` · ${sub[1]}` : "");
  };
  /* "here": the first section / part crossing a band a third of the way down the window */
  const seen = new Map();
  const io = new IntersectionObserver(es => {
    for (const e of es) seen.set(e.target, e.isIntersecting);
    const secs = $$(".g-sec").filter(s => seen.get(s));
    const prev = cur + "/" + curItem;
    if (secs.length) cur = secs[0].dataset.sec;
    const items = $$(`.g-item[data-sec="${cur}"]`).filter(s => seen.get(s) && !s.classList.contains("g-mitem"));
    curItem = items.length ? items[0].dataset.item : "";
    if (prev !== cur + "/" + curItem) mark();
  }, { rootMargin: "-30% 0px -60% 0px" });
  $$(".g-sec, .g-item").forEach(s => io.observe(s));
  off.push(() => io.disconnect());

  const smooth = () => matchMedia("(prefers-reduced-motion: reduce)").matches ? "auto" : "smooth";
  const show = (s = "") => {
    const [p, ...rest] = String(s).split("/"), sub = decodeURIComponent(rest.join("/"));
    const id = SECTION_IDS.includes(p) ? p : p === "screens" ? "screen" : "start";
    let target = $(`#${CSS.escape(sid(id))}`);
    if (sub) {
      const t = [sub, slug(sub), "drum-" + slug(sub), "ins-" + slug(sub), "pin-" + slug(sub)].map(x => $(`#${CSS.escape(sid(id + "-" + x))}`)).find(Boolean);
      if (t) target = t;
    }
    cur = id; curItem = sub && (SUBS[id] || []).some(([x]) => x === sub) ? sub : ""; mark();
    requestAnimationFrame(() => target.scrollIntoView({ behavior: smooth(), block: "start" }));
  };
  cur = "start"; mark();
  if (section && section !== "start") show(section);

  return {
    show,
    destroy() { off.splice(0).forEach(f => f()); el.replaceChildren(); el.classList.remove("guide", "g-tocopen"); },
  };
}
