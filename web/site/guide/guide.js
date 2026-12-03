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
 * img/fw/NAME.png; "qs/NAME" is web/site/guide/shots/NAME.png (the quick start's, shot by tests/host/quickstart.txt),
 * copied to img/qs/NAME.png: write every capture as such a literal, so the build finds it.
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
 * acts: [instruction, { p: controls outlined with this number, s: [x, y, w, h] a box on the screen (capture pixels,
 * 240 x 240), lit: controls lit only }, result: what you see or hear]. Controls: a button's label (SEQ, OCT+ ...),
 * MASTER SELECT PRESETS ALGORITHM, K1-K4, W1-W16 (white keys), B1-B11 (black keys).
 * tests/host/quickstart.txt does every step as written, in order, from a fresh start: change both together. */
const STEPS = [
  { t: "STEPS", sub: "Program a kick drum pattern.", shot: "qs/steps", alt: "Track 1, the drum kit: KICK selected, its drum and its curves, the kick on steps 1, 5, 9 and 13",
    acts: [["Check that the top-left corner of the screen says 1 KIT.", { p: ["ALGORITHM"], s: [1, 1, 48, 20] },
            "Track 1 is the drum kit, and a fresh start opens on it. If you see another track, turn the ALGORITHM knob (left of the screen, lower right) until it says 1 KIT."],
           ["Check that the [SEQ] button is lit (right-hand buttons, bottom row).", { p: ["SEQ"] },
            "While SEQ is lit, the 16 white keys are the 16 steps of the pattern. If it is dark, press it once."],
           ["Press black key 1, the first key of the upper row.", { p: ["B1"], s: [35, 30, 27, 16] },
            "You hear the kick, and the screen shows KICK. The white keys now set the kick's steps."],
           ["Tap white keys 1, 5, 9 and 13.", { p: ["W1"], lit: ["W5", "W9", "W13"], s: [2, 150, 236, 48] },
            "Each key lights up softly: the kick will play on those four steps, one on every beat."]] },
  { t: "PLAY", sub: "Play the pattern and add a snare.", shot: "qs/play", alt: "The kit playing: SNARE selected, the snare on steps 5 and 13, the play lamp on in the header",
    acts: [["Press [PLAY] (bottom row, fifth button).", { p: ["PLAY"], s: [183, 3, 14, 18] },
            "PLAY turns green and the pattern loops. A marker moves along the 16 steps at the bottom of the screen."],
           ["Turn the [MASTER] knob (top left) to set the volume.", { p: ["MASTER"] },
            "MASTER is the output level of the whole FM-1."],
           ["Press black key 2.", { p: ["B2"], s: [35, 30, 27, 16] },
            "You hear the snare, and the screen shows SNARE. The kick keeps its steps; the white keys now set the snare's."],
           ["Tap white keys 5 and 13.", { p: ["W5"], lit: ["W13"], s: [2, 150, 236, 48] },
            "The snare plays on beats 2 and 4, over the kick."]] },
  { t: "SOUND", sub: "Add a bass line and change its sound.", shot: "qs/sound", alt: "Track 2, BASS: a picture of the bass guitar, its steps on the strip, STYLE OCT DECAY BRIGHT on the knobs",
    acts: [["Turn the [ALGORITHM] knob one click right.", { p: ["ALGORITHM"], s: [1, 1, 50, 20] },
            "The top-left corner says 2 BASS: track 2, a modelled electric bass. The screen shows its SOUND page, a picture of the bass."],
           ["Tap white keys 1, 4, 9 and 11.", { p: ["W1"], lit: ["W4", "W9", "W11"], s: [2, 150, 236, 48] },
            "The bass plays on those four steps, all on the same note."],
           ["Turn the four knobs [KNOB1]-[KNOB4] (top right, above the buttons).", { p: ["K1", "K2", "K3", "K4"], s: [1, 202, 238, 37] },
            "The bottom row of the screen names what each knob changes (STYLE, OCT, DECAY, BRIGHT) and shows its value. You hear each change."],
           ["Turn the [SELECT] knob (top left, next to MASTER) one click right.", { p: ["SELECT"], s: [196, 31, 38, 12] },
            "The four knobs now change the next four settings: PLUCK, PICKUP, TONE and MUTE. The dots at the top right of the page show which set you are on."]] },
  { t: "ENGINE", sub: "Swap the bass for another instrument.", shot: "qs/engine", alt: "The engine list on track 2: DRUMS, BASS and KEYS groups, SUB under the cursor, SEL/KEY = OK",
    acts: [["Hold the {SEL} button (top row, second button).", { p: ["SEL"] },
            "Keep holding it for the next action."],
           ["While holding SEL, turn the [PRESETS] knob (below MASTER) one click right.", { p: ["PRESETS"], s: [99, 70, 133, 18] },
            "A list of instruments (the engines) opens with SUB under the cursor. Nothing changes until you confirm."],
           ["Let go of SEL, then tap any white key.", { p: ["W1"], s: [155, 30, 78, 17] },
            "The screen says ENGINE SUB: track 2 now plays a sub bass, on the same steps. To close the list without a change, turn another knob instead."]] },
  { t: "RECORD", sub: "Record a keys part by playing it.", shot: "qs/record", alt: "Track 3, KEYS, recording: the record lamp red in the header, the notes played on the step strip",
    acts: [["Turn the [ALGORITHM] knob one more click right.", { p: ["ALGORITHM"] },
            "The top-left corner says 3 KEYS: track 3, an electric piano."],
           ["Press [SEQ].", { p: ["SEQ"] },
            "SEQ goes dark and the screen says PLAY KEYS: the keys now play notes instead of setting steps. Try a few."],
           ["Press [REC] (bottom row, last button).", { p: ["REC"] },
            "REC lights up and PLAY turns red. The pattern is playing, so recording starts at once."],
           ["Play a few white keys in time with the beat.", { p: ["W1"], lit: ["W3", "W5"] },
            "Each note is recorded onto the nearest step and plays back the next time the pattern comes round."],
           ["Press [REC] again.", { p: ["REC"] },
            "Recording stops and the pattern plays on with your notes. (From a stop, REC then PLAY first counts in one bar of clicks.)"]] },
  { t: "MUTE", sub: "Mute a track and change the tempo.", shot: "qs/mute", alt: "HOME held: tracks 1-12 on the white keys, the tools of the black keys listed below, BPM on the first knob",
    acts: [["Hold the {HOME} button (bottom row, first button).", { p: ["HOME"], s: [5, 30, 38, 17] },
            "While HOME is held, white keys 1-12 stand for tracks 1-12. A brightly lit key is a track you hear; a dim one is muted. The black keys light up too: they hold tools, used in step 8."],
           ["Still holding HOME, tap white key 1.", { p: ["W1"], s: [5, 61, 180, 32] },
            "Key 1 dims and the drums stop: track 1 is muted."],
           ["Tap white key 1 again.", { p: ["W1"] },
            "The key lights up brightly again and the drums come back."],
           ["Still holding HOME, turn [KNOB1].", { p: ["K1"], s: [1, 202, 58, 37] },
            "KNOB1 sets the tempo, shown as BPM on the bottom row. Let go of HOME when you are done."]] },
  { t: "PUNCH IN", sub: "Play effects over the beat.", shot: "qs/punch", alt: "The punch-in effects, latched: 16 effects on the white keys, LP FILTER held, its values on the knobs",
    acts: [["Hold the {FX} button (top row, first button) for 2 seconds, then let go.", { p: ["FX"], s: [143, 30, 54, 17] },
            "The screen says PUNCH-IN LATCHED. The white keys are now 16 punch-ins: effects that play only while you hold their key."],
           ["Hold white key 3.", { p: ["W3"], s: [33, 51, 16, 22] },
            "LP FILTER: the beat sounds muffled while you hold the key, and opens up again when you let go."],
           ["Keep holding it and turn [KNOB1].", { p: ["K1"], s: [1, 202, 58, 37] },
            "KNOB1 is the filter's CUTOFF: turn it left for a darker sound. The four knobs set the effect you are holding."],
           ["Let go of the key and tap [FX].", { p: ["FX"] },
            "The screen says PUNCH-IN CLOSED, and the keys play notes again."]] },
  { t: "PATTERN", sub: "Copy the beat to a second pattern, without the keys part.", shot: "qs/pattern", alt: "HOME held on pattern A2: the tools of the black keys listed, 3 CP PAT (copy pattern), 4 PASTE, 7 CLEAR",
    acts: [["Press [PLAY] to stop.", { p: ["PLAY"], s: [122, 3, 20, 16] },
            "The pattern stops. The top of the screen shows A1: the pattern you have built so far."],
           ["Hold {HOME} and press black key 3.", { p: ["HOME", "B3"], s: [118, 98, 52, 12] },
            "The screen says COPY PATTERN: every track of A1 is copied. While HOME is held, the screen lists the tool on each black key."],
           ["Turn the [PRESETS] knob (below MASTER) one click right.", { p: ["PRESETS"] },
            "The top of the screen shows A2: a second pattern, still empty."],
           ["Hold {HOME} and press black key 4.", { p: ["HOME", "B4"], s: [176, 98, 50, 12] },
            "The screen says PASTE: A2 now holds the same beat as A1."],
           ["Hold {HOME} and press black key 7.", { p: ["HOME", "B7"], s: [118, 110, 48, 12] },
            "The screen says CLEAR TRACK: the track you are on, 3 KEYS, is cleared in A2 only. A1 keeps its keys part."]] },
  { t: "SONG", sub: "Play A1 and A2 one after the other.", shot: "qs/song", alt: "GLO's CHAIN page playing: CHAIN ON, the chain A1 then A2, A1 highlighted as it plays",
    acts: [["Press [GLO] (top row, last button).", { p: ["GLO"], s: [5, 30, 30, 17] },
            "The GLO page opens: settings for the whole project."],
           ["Turn the [SELECT] knob right until the page says CHAIN.", { p: ["SELECT"], s: [37, 30, 48, 17] },
            "The chain is the list of patterns your song plays, in order. It is empty for now."],
           ["Turn [PRESETS] one click left, then [KNOB2] one click right.", { p: ["PRESETS", "K2"], s: [59, 202, 61, 37] },
            "PRESETS goes back to A1, and KNOB2 adds it to the chain: the screen says CHAIN ADD A1."],
           ["Turn [PRESETS] one click right, then [KNOB2] one click right.", { p: ["PRESETS", "K2"], s: [9, 63, 112, 24] },
            "The screen says CHAIN ADD A2. The chain is now A1, then A2."],
           ["Turn [KNOB1] one click right.", { p: ["K1"], s: [1, 202, 58, 37] },
            "The screen says CHAIN ON."],
           ["Press [PLAY].", { p: ["PLAY"] },
            "A1 plays, then A2, then A1 again, round and round. The pattern playing is highlighted in the list."]] },
  { t: "SAVE", sub: "Save your project.", shot: "qs/save", alt: "The project list: four slots, 01 marked NOW and USED, DO SAVE on KNOB2",
    acts: [["Press [PLAY] to stop.", { p: ["PLAY"] },
            "The FM-1 saves only while stopped. The SAVE button is lit: there are changes to keep."],
           ["Press [SAVE] (bottom row, second button).", { p: ["SAVE"] },
            "The screen says SAVED PROJECT 01 and the SAVE light goes out. The next time you switch on, this project loads."],
           ["Hold {HOME} and press [SAVE].", { p: ["HOME", "SAVE"], s: [8, 48, 56, 38] },
            "The project list opens: four slots, NOW marks the one you are in. To keep a copy in another slot, turn KNOB1 to it and press SAVE."],
           ["Press [HOME] to close the list.", { p: ["HOME"] },
            "The list closes and nothing is saved again."]] },
];
/* the screen's anatomy on fw/step: [name, text, box] */
const ANAT = [["HEADER", "The selected track's number and engine, the pattern, the tempo, the play and record lamps, and the CPU load.", [0, 0, 240, 22]],
  ["PAGE", "The page you are on. It is drawn live and moves with the sound.", [2, 26, 236, 120]],
  ["STEPS", "The 16 steps on the white keys, with the playhead moving over them.", [2, 150, 236, 48]],
  ["KNOBS", "What KNOB1-KNOB4 change, left to right, with their values. A locked value glows.", [0, 200, 240, 40]]];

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
    intro: "The four knobs on the left choose what you work on. The four knobs KNOB1-KNOB4 change the values on the screen. The keys enter steps or play notes.",
    k: { MASTER: ["VOLUME", "Sets the output volume."], SELECT: ["BANK", "Steps through the page's banks (its sets of four values)."],
         PRESETS: ["PATTERN", "Picks the pattern, A1 to D16. While playing, the new pattern starts when the current one ends."],
         ALGORITHM: ["TRACK", "Picks the track, 1 to 12."], KNOB1: ["VALUE", "Change the four values shown at the bottom of the screen."],
         KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    b: { FX: "Tap to open the FX page. Hold for the punch-ins: effects that play while you hold a white key.",
         SEL: "Opens the SEL page, the track's sound. Hold it and turn PRESETS to change the kit or the engine.",
         ENV: "Opens the ENV page: the filter, and the envelopes that shape the filter and the volume of each note.",
         LFO: "Opens the LFO page: three LFOs, slow waves that move a value up and down.",
         EDIT: "Opens the EDIT page: the step's own velocity, length, timing, chance, ratchets and accent.",
         GLO: "Opens the GLO page: the mixer, track and MIDI settings, recording, the master effects and the song chain.",
         HOME: "Hold it for mutes, copy and paste, undo and tempo.",
         SAVE: "Tap while stopped to save the project. It lights up while there are unsaved changes.",
         ARP: "Opens the ARP page: a chord or an arpeggio from one key when you play notes.",
         SEQ: "Switches the white keys between step entry (SEQ lights up) and playing notes.",
         PLAY: "Starts and stops the pattern.", REC: "Arms live recording. REC lights up while it is armed.",
         "OCT-": "In step entry, shows the previous 16 steps. When playing notes, moves the keys down an octave.",
         "OCT+": "In step entry, shows the next 16 steps. When playing notes, moves the keys up an octave." } },
  { id: "step", grp: "KEYS", tab: "Step entry", how: "SEQ lights up (how the FM-1 starts)", shot: "fw/kit",
    intro: "The 16 white keys are steps 1-16 of the selected track. Tap a key to put a trig (a hit) on that step, or to take it off.",
    b: { SEQ: "While it lights up, the white keys are steps.", "OCT-": "Shows the previous 16 steps.",
         "OCT+": "Shows the next 16 steps, up to the track's length (at most 64)." },
    k: { ALGORITHM: ["TRACK", "Picks the track whose steps the keys show."] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap to switch the step on or off, at full velocity. Hold it and turn a knob to lock a value on it." : ""]),
    bl: KIT.map((s, i) => [s, i === 0 ? "On a KIT track, picks the sound whose steps the keys show, and plays it so you hear it. It is never recorded." : ""]),
    notes: ["A 22-sound kit: press [OCT-] and [OCT+] together to switch the black keys between sounds 1-11 and 12-22.",
            "For a softer hit, hold the step and lower VEL on the [EDIT] page."] },
  { id: "play", grp: "KEYS", tab: "Play keys", how: "SEQ off", shot: "fw/sound",
    intro: "The 27 keys play notes from F3 upward, one semitone a key, like a small keyboard. With REC on while the pattern plays, what you play is recorded.",
    b: { SEQ: "While it is off, the keys play notes.", "OCT-": "Moves the keys down an octave.", "OCT+": "Moves the keys up an octave.",
         REC: "Arms recording: notes you play while the pattern runs go onto the steps.",
         ARP: "Opens the ARP page: a chord or an arpeggio from one key.",
         GLO: "On the PERFORM bank, KNOB4 KEYS switches the white keys between PIANO and SCALE." },
    k: { ALGORITHM: ["TRACK", "Picks the track you play."] },
    w: WN.map((n, i) => [n, i === 0 ? "Notes from F3 upward, white and black keys like a keyboard." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["On a KIT track the black keys and white keys 1-11 play the kit's sounds. On a 22-sound kit [OCT-] and [OCT+] switch between sounds 1-11 and 12-22.",
            "With a SCALE set on GLO's GLOBAL bank, a key outside the scale plays the nearest note in it.",
            "Notes coming in over MIDI, on any channel, play and record on the selected track the same way."] },
  { id: "scale", grp: "KEYS", tab: "Scale keys", how: "GLO's PERFORM bank, KNOB4 KEYS set to SCALE", shot: "fw/glo_perform",
    intro: "On a melodic track the 16 white keys play the project's scale in order, starting from its root. Every key is in the scale. The black keys are silent.",
    b: { GLO: "The GLOBAL bank sets SCALE and ROOT. The PERFORM bank's KNOB4 KEYS turns this mode on.", SEQ: "Must be off, so the keys play notes.",
         "OCT-": "Moves the scale down an octave.", "OCT+": "Moves the scale up an octave." },
    k: { KNOB4: ["KEYS", "On the PERFORM bank: PIANO plays every semitone, SCALE plays only the scale's notes."] },
    w: nums(16, i => ["NOTE " + (i + 1), i === 0 ? "The scale's notes in order, the root first, from octave 3." : ""]),
    notes: ["With SCALE OFF on the GLOBAL bank, the keys play a major scale on the root.", "Chords, the arpeggio and recording follow the note you hear."] },
  { id: "lock", grp: "EDIT", tab: "P-locks", how: "Hold steps, then turn a knob", hold: ["W0", "W4"], shot: "fw/edit",
    intro: "A p-lock is a value locked to one step. Hold one or more steps and turn KNOB1-KNOB4: the new value plays on those steps only.",
    b: { SAVE: "Hold SAVE and turn a knob to clear that knob's locks: on the held steps, or on every step when none are held.",
         EDIT: "With steps held, the EDIT page sets their own velocity, length, timing, chance, condition, ratchets, ramp and accent.",
         SEL: "The last bank, TUNE, has PITCH, FINE and NOTE to lock on a step.",
         GLO: "The LO-FI bank's RATE can lower the sample rate of one step's note." },
    k: { KNOB1: ["LOCK", "Turn while steps are held to lock the value on them. A step with no trig gets one."], KNOB2: ["LOCK", ""], KNOB3: ["LOCK", ""], KNOB4: ["LOCK", ""] },
    w: nums(16, i => (i === 0 || i === 4) ? ["HELD", i === 0 ? "The held steps take the lock." : ""] : null),
    notes: ["NOTE (SEL's TUNE bank, KNOB3) gives the step its own note. Stopped, you hear it as you turn. Not on a KIT track.",
            "A locked value glows in the knob strip, and the step gets a violet dot under it.", "A few values cannot be locked: the screen says NO LOCK."] },
  { id: "rec", grp: "EDIT", tab: "Record", how: "Stopped: REC, then PLAY", shot: "fw/glo_rec_prg",
    intro: "REC, then PLAY: a one-bar count-in (by default), then the pattern records what you play from step 1. REC while the pattern plays starts recording at once.",
    b: { REC: "Arms or disarms live recording.", PLAY: "With REC armed and the pattern stopped, plays the count-in, then records.",
         SEQ: "Must be off, so the keys play notes.",
         GLO: "The REC bank sets QUANT, STRENGTH and COUNT-IN. The CLICK bank sets the click and its LEVEL.",
         HOME: "Hold HOME for UNDO (black 5) and QUANT (black 10)." },
    k: { ALGORITHM: ["TRACK", "Picks the track you record onto."] },
    bl: [null, null, null, null, ["UNDO", "With HOME held, takes back the last take or edit."], null, null, null, null,
         ["QUANT", "With HOME held, moves the track's notes toward the QUANT grid."], null],
    notes: ["A hit in the last half step before the count-in ends lands on step 1.",
            "Following MIDI clock in (CLOCK EXT) there is no count-in: the clock starts the pattern.",
            "Turning a knob while recording locks that value on the step that is playing."] },
  { id: "live", grp: "EDIT", tab: "Live chord + arp", how: "SEQ off, then ARP (press again for LIVE ARP)", shot: "fw/arp_live_arp", quiet: true,
    intro: "On a melodic track one key plays a whole chord, or runs an arpeggio (the notes played one after another). Each track keeps its own settings.",
    b: { ARP: "Opens the LIVE CHORD bank. Press again for LIVE ARP.", SEQ: "Must be off, so the keys play notes.",
         REC: "Records what you hear: a chord lands as a chord, the arpeggio note by note.",
         PLAY: "While the pattern plays, the arpeggio follows its timing and swing. Stopped, it runs at the tempo on its own." },
    k: { ALGORITHM: ["TRACK", "Picks the track. Each track keeps its own chord and arp."],
         KNOB1: ["MODE", "The arpeggio's order: UP, DOWN, UPDN, RAND or ORDER (as played). On LIVE CHORD this knob is CHORD."],
         KNOB2: ["RATE", "How fast it plays, 1/4 to 1/32, with triplets. On LIVE CHORD: VOICING."],
         KNOB3: ["OCTAVES", "How many octaves it climbs, 1 to 4. On LIVE CHORD: INVERT."],
         KNOB4: ["GATE", "How long each note sounds, 5 % (short) to 100 % (legato). On LIVE CHORD: ARP, which is OFF, ON or LATCH."] },
    w: WN.map((n, i) => [n, i === 0 ? "One key plays its chord. With ARP on, the arpeggio plays the held notes." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["LATCH keeps the arpeggio running after you let go. The next keys you play replace its notes.",
            "A KIT track ignores the chord and the arp. A MIDI track sends them out as MIDI notes."] },
  { id: "home", grp: "HOLD", tab: "Hold HOME", how: "Hold HOME, then press a key or turn a knob", hold: ["HOME"], shot: "fw/home",
    intro: "While HOME is held, white keys 1-12 mute tracks 1-12 and the black keys are tools.",
    b: { HOME: "Hold it to open this layer.", SAVE: "Opens the project picker.",
         "OCT-": "Opens the SOLO page: white keys 1-12 solo tracks 1-12. OCT+ goes back.",
         "OCT+": "Opens the kit's SOUNDS page, to mute and solo drum sounds.",
         SEQ: "Hold SEQ as well while you tap a mute: that tap uses the opposite MUTE AT timing." },
    k: { KNOB1: ["BPM", "Sets the tempo, 30 to 300 BPM."], KNOB2: ["SWING", "Sets the project's swing, 50 to 75."],
         KNOB3: ["PATTERN", "Picks the pattern, like PRESETS."], KNOB4: ["LEN", "Sets the selected track's length, 1 to 64 steps."] },
    w: nums(16, i => i < 12 ? ["MUTE " + (i + 1), i === 0 ? "A key that lights up is a track playing, a dim one is muted. A blinking key is a change waiting to land." : ""] : null),
    bl: [["TAP", "TAP sets the tempo as you tap it in time."], ["COPY", "COPY copies the held step, or else the 16 steps on show."],
         ["CP PAT", "CP PAT copies the whole pattern."],
         ["PASTE", "PASTE puts back what you copied: a step onto the held step, a page onto the page on show, a pattern over this one."],
         ["UNDO", "UNDO takes back the last edit."], ["DOUBLE", "DOUBLE doubles every track of 32 steps or fewer: twice the length, its steps repeated."],
         ["CLEAR", "CLEAR clears the selected track's steps."], ["FILL", "FILL switches fill on or off, for steps with the FILL or !FILL condition."],
         ["CLR PAT", "CLR PAT clears every track's steps in this pattern; the sounds and the mix stay."],
         ["QUANT", "QUANT moves the selected track's notes toward the QUANT grid."], null],
    notes: ["MUTE AT (GLO's PERFORM bank) sets when a mute or solo lands: NOW, NEXT BAR or PATTERN. While stopped, every change is at once.",
            "Tap a blinking key again to cancel its change."] },
  { id: "sounds", grp: "HOLD", tab: "Kit sounds", how: "Hold HOME, press OCT+", hold: ["HOME"], shot: "fw/sounds", quiet: true,
    intro: "Mute and solo the kit's drum sounds. OCT-, or letting go of HOME, goes back to the tracks.",
    b: { HOME: "Keep it held.", "OCT+": "Opens this page. On a 22-sound kit, press again for sounds 12-22.", "OCT-": "Goes back: to sounds 1-11, then to the tracks." },
    w: nums(16, i => i < 11 ? [KIT[i], i === 0 ? "White keys 1-11 solo a sound. Tap again to clear the solo." : ""] : null),
    bl: KIT.map((s, i) => [s, i === 0 ? "Black keys 1-11 mute a sound. A key that lights up is a sound playing, a dim one is muted." : ""]),
    notes: ["It shows the selected track's kit, or else the first KIT track's.", "A muted sound still plays from its key, so you can still edit and record it."] },
  { id: "sel", grp: "HOLD", tab: "Hold SEL", how: "Hold SEL, then turn PRESETS", hold: ["SEL"], shot: "fw/browse",
    intro: "On a KIT track this browses the kits. On other tracks it opens the engine list, where turning only moves the cursor until you confirm.",
    b: { SEL: "Hold it to browse. With the engine list open, press SEL again to confirm.", SAVE: "On a KIT track, hold SEL and tap SAVE to name and save the kit." },
    k: { PRESETS: ["BROWSE", "On a KIT track, each turn loads the next kit; back past the first is ENGINE..., the engine list. On other tracks, it moves the engine list's cursor."],
         KNOB1: ["PLACE", "When naming a kit: which letter to change."], KNOB2: ["LETTER", "When naming a kit: the letter (A-Z, 0-9, - or a space)."],
         KNOB3: ["SLOT", "When naming a kit: the user slot, 01 to 10. Tap SAVE to store it."] },
    w: nums(16, i => i === 0 ? ["OK", "Any white key confirms the engine list."] : null),
    notes: ["Turning another knob, pressing another button or waiting 4 s cancels the engine list. Nothing changes.", "The 8 factory kits come first, then your own."] },
  { id: "fx", grp: "HOLD", tab: "Hold FX: page 1", how: "Hold FX, then hold white keys (hold FX over 2 s to latch)", hold: ["FX"], shot: "fw/punch_latched",
    intro: "Punch-ins are effects that play only while you hold their key. Holding FX turns the white keys into 16 of them. Hold FX for over 2 s and the layer stays open after you let go.",
    b: { FX: "Hold it for this layer. Held over 2 s it latches open (LATCHED). A tap of FX then closes it.", "OCT+": "Switches the keys to page 2.",
         REC: "With REC on while playing, the punch-ins you play are recorded into the pattern's step-FX lane (punch-ins placed on steps).",
         SEQ: "Touch a punch-in's key, then press SEQ to place it on steps." },
    k: { ALGORITHM: ["TARGET", "Where the punch-ins play: MASTER or one of tracks 1-12."],
         KNOB1: ["CUTOFF", "KNOB1-KNOB4 set the values of the punch-in held or touched last. Here they are LP FILTER's."], KNOB2: ["RESO", ""], KNOB3: ["DRIVE", ""], KNOB4: ["MIX", ""] },
    w: PUNCH1.map((p, i) => [p, i === 0 ? "Hold a key: its effect plays until you let go." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clears the pattern's step-FX lane."], null, null, null, null] },
  { id: "fx2", grp: "HOLD", tab: "Hold FX: page 2", how: "Hold FX, press OCT+", hold: ["FX"], shot: "fw/punch_page2", quiet: true,
    intro: "Sixteen more punch-ins: turntable moves, throws into the delay and reverb, a riser and kills. OCT- goes back to page 1.",
    b: { FX: "Hold it, or latch it.", "OCT-": "Goes back to page 1.", "OCT+": "Opens this page.", REC: "With REC on while playing, the punch-ins you play are recorded into the step-FX lane." },
    k: { ALGORITHM: ["TARGET", "Where the punch-ins play: MASTER or one of tracks 1-12."],
         KNOB1: ["RATE", "KNOB1-KNOB4 set the values of the punch-in held or touched last. Here they are SCRATCH's."], KNOB2: ["DEPTH", ""], KNOB3: ["STYLE", ""], KNOB4: ["MIX", ""] },
    w: PUNCH2.map((p, i) => [p, i === 0 ? "SCRATCH and BACKSPIN work on what just played, so open the layer a moment before." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clears the pattern's step-FX lane."], null, null, null, null] },
  { id: "lane", grp: "HOLD", tab: "Step FX", how: "FX held, touch a punch-in, then SEQ", hold: ["FX"], shot: "fw/punch",
    intro: "Place a punch-in on steps. The white keys become the steps of the step-FX lane for the punch-in you touched last.",
    b: { FX: "Keep it held, or latched.", SEQ: "Opens the lane, and SEQ lights up. Press again to go back to the punch-in keys.",
         "OCT-": "Shows the previous 16 steps.", "OCT+": "Shows the next 16 steps, up to 64.",
         HOME: "Once the layer is closed, HOME + black 5 (UNDO) takes the last lane edit back." },
    k: { KNOB1: ["VALUE", "Hold steps and turn to give those entries their own values."], KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap to place the punch-in on a step, or to take it off." : i === 1 ? "Hold a step and tap a later one for one long entry over both." : ""]) },
  { id: "chain", grp: "SONG", tab: "Chain", how: "GLO, then SELECT to the last bank", shot: "fw/chain",
    intro: "A chain plays patterns in a row, to make a song. It holds up to 16 entries and is saved with the project.",
    b: { GLO: "Opens the GLO page. Turn SELECT to its last bank, CHAIN.", PLAY: "With CHAIN ON, starts the chain at its first entry. It repeats from the top." },
    k: { PRESETS: ["PATTERN", "Picks a pattern. Turn KNOB2 right to add it to the end."], KNOB1: ["CHAIN", "ON: PLAY runs the chain. OFF: PLAY plays the pattern on PRESETS."],
         KNOB2: ["LENGTH", "One click right adds the pattern on PRESETS. One click left removes the last entry."],
         KNOB3: ["STEP", "Picks an entry to change."], KNOB4: ["PATTERN", "Changes the selected entry's pattern."] },
    notes: ["While the chain plays, PRESETS picks the next pattern and the chain carries on from it.",
            "A pattern that is not in the chain stops it moving on, and the screen says CHAIN PAUSED. Pick one that is in it to carry on."] },
  { id: "save", grp: "SONG", tab: "Save", how: "Stop first. Nothing saves by itself.", shot: "fw/project",
    intro: "SAVE lights up while there are unsaved changes. Saving works only while stopped: while playing, the screen says STOP FIRST.",
    b: { SAVE: "Tap to save the project to its slot. In the picker, tap to carry out the action.", HOME: "Hold HOME and tap SAVE to open the project picker, with SAVE chosen." },
    k: { PRESETS: ["SLOT", "Also picks the slot."], KNOB1: ["SLOT", "Picks the slot, 01 to 04."], KNOB2: ["DO", "Picks the action: LOAD, SAVE, NEW or CLEAR."] },
    notes: ["CLEAR asks first: tap [SAVE] again to confirm. Anything else takes the question back.",
            "NEW starts an empty project. The slot's saved copy stays until you SAVE.", "A page button or HOME leaves the picker."] },
];

/* ------------------------------------------------------------------ SCREEN: the pages */
const PAGECARDS = [
  ["fw/sound", "SEL: SOUND", "The track's sound. Engines with a picture show their instrument, moving as it plays.", "BANKS 1-4 · TUNE",
   "The SEL page on the BASS track: a bass guitar, with STYLE, OCT, DECAY and BRIGHT on the knobs"],
  ["fw/kit", "SEL ON A KIT", "The 11 sound pads, the selected drum, and the curves its knobs make.", "DRUM 1-4 · DRUM 5-8 · SOUND · SENDS · TUNE",
   "The SEL page on a KIT track: a row of 11 pads, the kick drum, and its decay and pitch curves"],
  ["fw/env", "ENV", "The filter's curve, then the two envelopes. The dot shows where the last note is.", "FILTER · F ENV · AMP ENV",
   "The ENV page on its F ENV bank: the filter envelope above the amp envelope, ATK DEC SUS REL on the knobs"],
  ["fw/lfo", "LFO", "The LFO's shape at its depth, and what it moves. The dot shows where it is now.", "LFO 1 · LFO 2 · LFO 3",
   "The LFO page: LFO 1, a sine wave moving CUTOFF"],
  ["fw/fx", "FX", "The track's two insert effects, and its sends to the shared delay and reverb.", "INSERT 1 · INSERT 2 · SENDS · DELAY · REVERB",
   "The FX page: two empty insert slots, then the delay and reverb sends"],
  ["fw/glo", "GLO", "Settings for the whole project. The MIX bank shows 8 of the 12 tracks, each with a fader and a level meter.",
   "MIX · TRACK · LO-FI · MIDI · GLOBAL · REC · CLICK · PERFORM · M INS 1 · M INS 2 · EQ · COMP · LIMITER · CHAIN",
   "The GLO page's MIX bank: faders and meters for tracks 1-8"],
  ["fw/edit_ratchet", "EDIT", "The selected step on a time line: its hits, its length and its nudge.", "VEL LEN MICRO PROB · COND RATCH RAMP ACCENT",
   "The EDIT page: step 01 with three ratchets, each quieter than the last"],
  ["fw/arp_live_arp", "ARP", "The live chord on a keyboard, and the arpeggio's notes in the order they play.", "LIVE CHORD · LIVE ARP",
   "The ARP page on LIVE ARP: a keyboard waiting for a key, MODE RATE OCTAVES GATE on the knobs"],
  ["fw/glo_rec_prg", "GLO: REC BANK", "How live recording snaps to the grid, the count-in, and program change.", "QUANT · STRENGTH · COUNT-IN · PRG CHG",
   "GLO's REC bank: GRID 1/16, COUNT-IN 1 BAR, PRG CHG BOTH"],
  ["fw/chain", "GLO: CHAIN BANK", "The song's chain of patterns. While it plays, the playing entry lights up.", "CHAIN · LENGTH · STEP · PATTERN",
   "GLO's CHAIN bank: CHAIN ON, entries A1 A2 A2 A4, entry 3 selected"],
  ["fw/home", "HOME", "Shown while HOME is held: the mute keys and the names of the tools.", "BPM · SWING · PATTERN · LEN",
   "HOME held: mute keys 1-12 and the black keys' tool names"],
  ["fw/punch_page2", "PUNCH-IN", "Shown while FX is held: 16 punch-in effects on the white keys, on two pages.", "KNOB1-KNOB4: THE PUNCH-IN'S VALUES",
   "The punch-in layer, latched, on page 2: SCRATCH to DOUBLE, with SCRATCH's values on the knobs"],
  ["fw/project", "PROJECTS", "Shown after HOME + SAVE: the 4 project slots, used or empty.", "SLOT · DO: LOAD SAVE NEW CLEAR",
   "The project picker: slot 01 is the current one (NOW), all four slots empty"],
];

/* ------------------------------------------------------------------ ENGINES (app/src/engines/*.c tables; CPU: voice/cost_tables.h, a voice's dearest, % of one core) */
const ENGINES = [
  { id: "kit", nm: "KIT", grp: "DRUMS", voices: "16", cpu: "7.0", img: ["fw/kit", "The KIT page: the pads, the kick drum, its curves"],
    what: "A drum kit of 11 sounds, one on each black key, each with its own steps.",
    banks: [[["TUNE", "the drum's pitch"], ["DECAY", "how long it rings"], ["PITCH", "sweep depth"], ["PTIME", "sweep time"]],
            [["CLICK", "beater click"], ["TONE", "click brightness"], ["PUNCH", "full-level hold"], ["KNOCK", "mid knock"]],
            [["MODEL", "46 drum models"], "LEVEL", "PAN", ["SIZE", "11 or 22 sounds"]], [["SEND A", "to the delay"], ["SEND B", "to the reverb"]]],
    tips: ["The first two banks hold the eight knobs of the selected sound's model; KICK's are shown here. Every model starts with TUNE and DECAY.",
           "SIZE 22 gives the kit 22 sounds and takes both kit slots, so no other KIT track fits.",
           "A closed hi-hat cuts off a ringing open hi-hat in the same kit.",
           "A project holds at most two KIT tracks."] },
  { id: "bass", nm: "BASS", grp: "BASS", voices: "2", cpu: "5.7", img: ["fw/sound", "The SOUND page on BASS: the bass guitar, plucked where PLUCK says"],
    what: "A modelled electric bass, played with the fingers or a pick, or slapped.",
    banks: [[["STYLE", "FINGER PICK SLAP"], ["OCT", "-2 to +2 octaves"], ["DECAY", "0.3 to 12 s"], ["BRIGHT", "dark to bright"]],
            [["PLUCK", "bridge to mid-string"], ["PICKUP", "neck to bridge"], ["TONE", "pickup tone"], ["MUTE", "palm mute"]],
            [["NOISE", "fret noise"], ["GLIDE", "slide, 0-250 ms"], ["RELEAS", "stop at key up"], ["VELO", "harder is brighter"]]],
    tips: ["With GLIDE above 0, a note played while another is held slides to its pitch.",
           "MUTE up gives short, thumpy notes."] },
  { id: "sub", nm: "SUB", grp: "BASS", voices: "1 (POLY 4)", cpu: "4.2", img: ["fw/sel_sub", "The SEL page on SUB: its picture and its first four values"],
    what: "A clean, tuned sub bass with a pitch drop, an attack click and glide.",
    banks: [[["MODE", "LEGATO RETRIG POLY"], ["OCT", "-2 to +2 octaves"], ["WAVE", "sine to square"], ["HARM", "2nd, 3rd harmonics"]],
            [["DROP", "0-24 semitones"], ["D TIME", "drop time"], ["GLIDE", "0-500 ms"], ["CLICK", "attack click"]],
            [["C TONE", "click pitch"], ["DRIVE", "clean at 0"], ["TONE", "low-pass"], ["VELO", "velocity to click"]]],
    tips: ["LEGATO plays one note at a time: hold a note into the next and it slides over GLIDE.",
           "RETRIG strikes every note again, gliding from the last pitch.",
           "POLY plays chords of up to 4 notes.",
           "HARM adds harmonics so the bass is heard on small speakers."] },
  { id: "piano", nm: "PIANO", grp: "KEYS", voices: "6", cpu: "~5.7", img: ["fw/pic_piano", "The SEL page on PIANO: its picture and its first four values"],
    what: "A modelled upright piano with felt over the hammers: soft and close, for lo-fi chords.",
    banks: [[["FELT", "darker, rounder"], ["TONE", "dark to open"], ["DECAY", "ring length"], ["RELEAS", "damper at key up"]],
            [["AGE", "detune, beating"], ["HAMMER", "action knock"], ["PEDAL", "damper thud"], ["VEL", "velocity to tone"]],
            [["OCT", "-2 to +2 octaves"]]],
    tips: ["HAMMER and PEDAL are silent at 0.",
           "The top keys have no dampers, so they ring on after you let go.",
           "A track switched to PIANO gets a 517 ms amp release (REL on the ENV page), so RELEAS and PEDAL can be heard."] },
  { id: "keys", nm: "KEYS", grp: "KEYS", voices: "6", cpu: "4.6",
    what: "Four modelled keyboards: a tine electric piano, a reed electric piano, a clav and toy metal bars.",
    banks: [[["MODEL", "TINE REED CLAV TOY"], ["TONE", "mellow to bright"], ["BARK", "growl"], ["HAMMER", "strike hardness"]],
            [["BELL", "bell ping"], ["DECAY", "ring length"], ["RELEAS", "damper at key up"], ["TREM", "tremolo depth"]],
            [["T RATE", "tremolo speed"], ["KEYTRK", "brightness by key"], ["VEL", "velocity to tone"], ["OCT", "-2 to +2 octaves"]]],
    tips: ["BARK is the growl a hard hit adds.",
           "On CLAV, TONE blends its two pickups and BELL sets the snap."] },
  { id: "organ", nm: "ORGAN", grp: "KEYS", voices: "8", cpu: "7.8", img: ["fw/pic_organ", "The SEL page on ORGAN: its picture and its first four values"],
    what: "A drawbar organ with nine drawbars, percussion and a scanner vibrato.",
    banks: [[["16'", "drawbar, 0-8"], "5 1/3'", "8'", "4'"], ["2 2/3'", "2'", "1 3/5'", "1 1/3'"],
            ["1'", ["PERC", "OFF 2ND 3RD"], ["P DEC", "FAST SLOW"], ["P LVL", "percussion level"]],
            [["CLICK", "key click"], ["LEAK", "tonewheel leak"], ["VIB", "OFF V1-V3 C1-C3"], ["OCT", "-2 to +2 octaves"]]],
    tips: ["PERC sounds only on a note played with no other note of the track held.",
           "V1-V3 are vibrato, C1-C3 chorus.",
           "With the 1 3/5', 1 1/3' and 1' drawbars at 0, each voice uses much less CPU."] },
  { id: "mallets", nm: "MALLETS", grp: "KEYS", voices: "6", cpu: "2.5", img: ["fw/sel_mallets", "The SEL page on MALLETS: its picture and its first four values"],
    what: "Modelled struck bars and bells: marimba, vibraphone, kalimba, steel pan, glockenspiel, xylophone, tubular chimes and a bell.",
    banks: [[["MODEL", "8 instruments"], ["HARD", "soft to hard mallet"], ["POS", "centre to end"], ["DECAY", "ring length"]],
            [["DAMP", "damper at key up"], ["RESON", "resonator"], ["TREM", "motor tremolo"], ["T RATE", "tremolo speed"]],
            [["VEL", "velocity to hardness"], ["OCT", "-2 to +2 octaves"]]],
    tips: ["On CHIMES and BELL, RESON sets the low hum and HARD the brightness of the strike.",
           "With ENSEMBLE, the lightest engine on the CPU."] },
  { id: "va", nm: "VA", grp: "SYNTH", voices: "4", cpu: "7.2",
    what: "A two-oscillator analog-style synth for leads, basses and stabs.",
    banks: [[["WAVE 1", "SAW PULSE TRI SINE"], ["WAVE 2", "SAW PULSE TRI SINE"], ["MIX", "osc 1 to osc 2"], ["DETUNE", "osc 2 detune"]],
            [["OCT 2", "osc 2, -2 to +2"], ["SEMI 2", "osc 2, -12 to +12"], ["SHAPE", "reshapes the waves"], ["SUB", "sub level"]],
            [["NOISE", "noise level"], ["SYNC", "OFF ON"], ["SUB OC", "-1 OCT or -2 OCT"], ["OCT", "-3 to +3 octaves"]],
            [["FINE", "-1 to +1 semitone"], ["GLIDE", "0 to 1 s"], ["G MODE", "LEGATO RETRIG"]]],
    tips: ["At GLIDE 0 it plays chords of up to 4 notes. Above 0 it plays one note at a time and slides to each new one.",
           "G MODE LEGATO slides only when you hold one note into the next; RETRIG slides every note and restarts its envelope.",
           "For a sync lead, turn SYNC on and raise SEMI 2."] },
  { id: "fm2", nm: "FM2", grp: "SYNTH", voices: "4", cpu: "3.7",
    what: "A two-operator FM synth for bells, plucks and glassy keys.",
    banks: [[["C RAT", "carrier, 0.5-12"], ["M RAT", "modulator, 0.25-16"], ["M FINE", "detunes the ratio"], ["INDEX", "FM amount"]],
            [["ENV", "envelope to index"], ["E ATK", "index attack"], ["E DEC", "index decay"], ["E SUS", "index sustain"]],
            [["FEEDBK", "modulator feedback"], ["M WAVE", "SINE HALF ABS"], ["OCT", "-3 to +3 octaves"], ["FINE", "-1 to +1 semitone"]],
            [["VEL", "velocity to index"], ["KEY", "index across keys"]]],
    tips: ["Move M FINE off 0 for bells and metal.",
           "For a pluck, keep E DEC short and raise ENV."] },
  { id: "wavetable", nm: "WAVETABLE", grp: "SYNTH", voices: "4", cpu: "12.8", img: ["fw/pic_wavetable", "The SEL page on WAVETABLE: its picture and its first four values"],
    what: "A wavetable synth that morphs through 12 tables, for leads and pads.",
    banks: [[["TABLE", "12 tables"], ["OCT", "-2 to +2 octaves"], ["POS", "through the frames"], ["WARP", "warp amount"]],
            [["W MODE", "BEND SYNC MIRROR"], ["UNISON", "1-3 oscillators"], ["DETUNE", "unison spread"], ["SUB", "octave-down sine"]]],
    tips: ["Put an LFO on POS for movement.",
           "UNISON 3 with MIRROR and SUB is the most CPU any single voice uses."] },
  { id: "strings", nm: "STRINGS", grp: "ORCH", voices: "4", cpu: "9.0", img: ["fw/pic_bowed", "The SEL page on STRINGS: its picture and its first four values"],
    what: "Modelled strings, bowed or plucked: a bowed section, pizzicato, nylon and steel guitars, a clean electric guitar, harp and koto.",
    banks: [[["MODE", "7 instruments"], ["OCT", "-2 to +2 octaves"], ["SIZE", "body size"], ["ONSET", "bow or pluck attack"]],
            [["BRIGHT", "bow pressure"], ["POS", "where it is played"], ["VIB", "vibrato depth"], ["V RATE", "vibrato speed"]],
            [["V DLY", "vibrato delay"], ["ENSEM", "solo to section"], ["NOISE", "bow or finger noise"], ["DECAY", "ring length"]],
            [["STRUM", "0-80 ms"], ["DIR", "DOWN UP ALT"]]],
    tips: ["STRUM spreads a chord's notes like a hand across the strings; at 0 they start together.",
           "HARP rings on after you let go."] },
  { id: "ensemble", nm: "ENSEMBLE", grp: "ORCH", voices: "6", cpu: "2.5", img: ["fw/sel_ensemble", "The SEL page on ENSEMBLE: its picture and its first four values"],
    what: "A 70s string machine for slow, wide pads.",
    banks: [[["VIOLIN", "bright section"], ["VIOLA", "middle section"], ["CELLO", "dark section"], ["TONE", "dark to bright"]],
            [["DEPTH", "ensemble depth"], ["RATE", "ensemble speed"], ["BODY", "body resonance"], ["OCT", "-2 to +2 octaves"]]],
    tips: ["For the slow swell, raise ATK and REL in the amp envelope on the ENV page."] },
  { id: "brass", nm: "BRASS", grp: "ORCH", voices: "6", cpu: "7.4",
    what: "Modelled brass: trumpet, horn, trombone, tuba or sax, solo or a section of three.",
    banks: [[["INSTR", "5 instruments"], ["OCT", "-2 to +2 octaves"], ["BRIGHT", "how open"], ["DYN", "harder is brighter"]],
            [["ATTACK", "soft to crisp"], ["BREATH", "breath noise"], ["SCOOP", "slide up into it"], ["VIB", "vibrato depth"]],
            [["V RATE", "vibrato speed"], ["V DLY", "vibrato delay"], ["MUTE", "open or 3 mutes"], ["ENSEM", "solo to section"]]],
    tips: ["MUTE OPEN plays without a mute; the other three settings put a different mute in the bell."] },
  { id: "flute", nm: "FLUTE", grp: "ORCH", voices: "1 (POLY 4)", cpu: "4.6", img: ["fw/sel_flute", "The SEL page on FLUTE: its picture and its first four values"],
    what: "A modelled flute family: flute, alto flute, pan pipe, recorder and whistle.",
    banks: [[["MODEL", "5 instruments"], ["OCT", "-2 to +2 octaves"], ["MODE", "LEGATO POLY"], ["BREATH", "air in the tone"]],
            [["TONE", "dark to bright"], ["OVERBL", "toward the octave"], ["CHIFF", "attack spit"], ["VIB", "vibrato depth"]],
            [["V RATE", "vibrato speed"], ["V DLY", "vibrato delay"], ["SLUR", "slur time"]]],
    tips: ["In LEGATO it plays one note at a time: hold a note into the next and it slurs over SLUR.",
           "POLY plays up to 4 notes."] },
  { id: "choir", nm: "CHOIR", grp: "ORCH", voices: "6", cpu: "9.7", img: ["fw/pic_choir", "The SEL page on CHOIR: its picture and its first four values"],
    what: "A small modelled choir of 1 to 4 singers, singing vowels or a hum.",
    banks: [[["VOWEL", "OO OH AH EH EE MM"], ["OCT", "-2 to +2 octaves"], ["GENDER", "men to women"], ["SIZE", "1-4 singers"]],
            [["SPREAD", "detune, timing"], ["BREATH", "breath noise"], ["VIB", "vibrato depth"], ["V RATE", "vibrato speed"]],
            [["SOFT", "slow entry"], ["TONE", "dark to bright"]]],
    tips: ["Put a slow LFO on VOWEL to morph between vowels."] },
  { id: "texture", nm: "TEXTURE", grp: "OTHER", voices: "1", cpu: "4.8", img: ["fw/sel_texture", "The SEL page on TEXTURE: its picture and its first four values"],
    what: "A lo-fi background bed: vinyl, tape, rain, room tone, radio or fire.",
    banks: [[["MODEL", "6 beds"], ["DENSTY", "more crackle"], ["TONE", "dark to bright"], ["LEVEL", "bed level"]],
            [["MOTION", "drift"], ["MIX", "events or noise"]]],
    tips: ["The bed runs while a note is held. Each track plays one bed."] },
  { id: "midi", nm: "MIDI", grp: "OTHER", voices: "-", cpu: "0",
    what: "No sound of its own: the track plays other instruments over MIDI.",
    banks: [],
    tips: ["Notes go out on the track's CHAN (GLO's MIDI bank), over USB and wireless MIDI.",
           "On the TUNE bank, PITCH transposes in whole semitones; the rest goes out as pitch bend over BEND RNG (GLO's CLICK bank).",
           "In a new project, tracks 8 and 12 are MIDI tracks."] },
];
const EGROUPS = ["DRUMS", "BASS", "KEYS", "SYNTH", "ORCH", "OTHER"];
const DEFAULT_TRACKS = ["KIT", "BASS", "KEYS", "VA", "FM2", "STRINGS", "BRASS", "MIDI", "ORGAN", "MALLETS", "TEXTURE", "MIDI"];

/* the KIT's 46 drum models (engines/kit_tables.c, kit_analog.c, kit_fm.c, kit_modal.c) */
const CL_K = "TUNE DECAY PITCH PTIME CLICK TONE PUNCH KNOCK", CL_S = "TUNE DECAY BODY SNAP TONE BDECAY PITCH CRACK",
      CL_C = "TUNE DECAY SPREAD COUNT RES TAIL SNAP BURST", CL_H = "TUNE DECAY METAL COLOR RES TICK SPREAD VARY",
      CL_N = "TUNE DECAY RES ATTACK GRAIN RATE TONE VARY", CL_M = "TUNE DECAY PITCH CLICK TONE DAMP SHAPE VARY";
const DRUMS = [
  ["CLASSIC", [["KICK", "A kick drum: a sine that sweeps down in pitch, with a beater click.", CL_K],
    ["SNARE", "A snare drum: a tuned shell under noisy wires.", CL_S],
    ["CLAP", "A hand clap: a few quick bursts of noise and a short tail.", CL_C],
    ["C HAT", "A closed hi-hat: metallic tones over noise.", CL_H],
    ["O HAT", "An open hi-hat: the closed hat's sound, ringing longer.", CL_H],
    ["SHAKER", "A shaker: a short burst of noise beads.", CL_N],
    ["TAMB", "A tambourine: bright, jingling noise.", CL_N],
    ["GUIRO", "A guiro: a ridged scrape made of fast ticks.", CL_N],
    ["CABASA", "A cabasa: crisp beads of noise.", CL_N],
    ["SNAP", "A finger snap: a short, sharp crack.", CL_N],
    ["LO TOM", "A low tom: a struck drum head that drops in pitch.", CL_M],
    ["MD TOM", "A mid tom: a struck drum head that drops in pitch.", CL_M],
    ["HI TOM", "A high tom: a struck drum head that drops in pitch.", CL_M],
    ["CONGA", "A conga: a tall hand drum.", CL_M],
    ["BONGO", "A bongo: a small, high hand drum.", CL_M],
    ["COWBEL", "A cowbell: a short metallic clank.", CL_M],
    ["CLAVE", "A clave: two hard wooden sticks struck together.", CL_M],
    ["RIM", "A rim shot: the stick on the rim of a drum.", CL_M],
    ["TIMBAL", "A timbale: a bright, metal-shelled drum.", CL_M],
    ["WOODBL", "A woodblock: a hollow wooden knock.", CL_M],
    ["TRIANG", "A triangle: a long, ringing metal ting.", CL_M]]],
  ["ANALOG", [["THUMP", "A circuit-style kick: a sine body with a pitch sweep from above (RAMP) and a beater click.", "TUNE DECAY RAMP RTIME CLICK NOISE HARM CLIP"],
    ["BOOM", "A long, booming kick that swells in (HOLD) before it decays.", "TUNE DECAY RAMP HOLD TICK NOISE DIRT DRIVE"],
    ["KNOCK", "A tighter kick: a downward click, then a sweeping sine.", "TUNE DECAY RAMP RTIME DAMP CLICK DRIVE HPF"],
    ["SMACK", "A circuit-style snare: a sine body under ring-modulated noise wires.", "TUNE DECAY BDECAY BUMP SNAP WIRES RING CLIP"],
    ["HANDS", "A hand clap of up to 8 hands, with a short room after it.", "TUNE DECAY COUNT RATE HARD RICH ROOM RES"],
    ["TOCK", "A rim shot: a short burst over a pitched tone.", "TUNE DECAY RIM RTUNE RLEN TONE BODY DRIVE"],
    ["THUD", "A circuit-style tom, built like KNOCK and tuned higher.", "TUNE DECAY RAMP RTIME DAMP CLICK DRIVE HPF"],
    ["CLANG", "A cowbell: a pulse wave beating against a sine.", "TUNE DECAY TONE BODY DAMP BUMP BEAT LINE"],
    ["CLACK", "A clave-like wooden click; DUAL adds a quieter strike just before it.", "TUNE DECAY DUAL HARD SECOND RATIO CLICK BEND"],
    ["RATTLE", "Maracas: a shake of noise grains; RETURN adds a second shake.", "TUNE DECAY ATTACK RETURN GRAIN GLEN DAMP RES"],
    ["TIGHT", "A closed hi-hat: six square waves over noise.", "TUNE DECAY GAP HPF LPF METAL TICK RING"],
    ["LOOSE", "An open hi-hat: TIGHT held about three times as long.", "TUNE DECAY GAP HPF LPF METAL TICK RING"],
    ["WASH", "A cymbal: six square waves with a bright top band.", "TUNE DECAY TOP TTUNE SIZE RICH PEAK TDEC"]]],
  ["FM DRUM", [["ZAP", "An FM kick: a sine modulated by a sine, with a fast pitch drop.", "TUNE DECAY PITCH PTIME FM RATIO CLICK DRIVE"],
    ["BEND", "An FM tom: ZAP's sound through a low-pass filter.", "TUNE DECAY PITCH PTIME FM RATIO CLICK FILTER"],
    ["SPARK", "An FM snare: a falling tone over noise, through a resonant filter.", "TUNE DECAY PITCH PTIME NOISE FILTER RES CLICK"],
    ["CHIP", "An FM closed hi-hat: a tone modulated by a sine and by noise, through a high-pass filter.", "TUNE DECAY FM RATIO NOISE FILTER RES CLICK"],
    ["GLASS", "An FM open hi-hat: CHIP held longer.", "TUNE DECAY FM RATIO NOISE FILTER RES CLICK"],
    ["SHEEN", "An FM cymbal: a tone modulated by two sines, with noise mixed in.", "TUNE DECAY FM1 RATIO1 FM2 RATIO2 FILTER NOISE"]]],
  ["MODAL", [["SKIN", "A modelled kick drum: two head tones that stretch at the hit (TENS) and relax.", "TUNE DECAY TENS TTIME HAMMER STRIKE MODE2 DAMP"],
    ["SHELL", "A modelled tom: the head's tones over the shell's own ring.", "TUNE DECAY RATIO POS SIZE SHELL DAMP HARD"],
    ["TAUT", "A modelled snare: the head's tones with WIRES under them.", "TUNE DECAY TENS RING WIRES WDECAY HARD TONE"],
    ["SEEDS", "A modelled shaker: seeds striking at random inside a shell.", "TUNE DECAY GRAINS GLEN HARD ATTACK HISS VARY"],
    ["EDGE", "A modelled rim shot: ringing rim tones over the head, with a crack of noise.", "TUNE DECAY CRACK CTONE RIM HEAD SPREAD DAMP"],
    ["BRONZE", "A modelled cymbal: ten ringing partials over noise; GRAB chokes it by hand.", "TUNE DECAY BRIGHT RING SPREAD NOISE GRAB STRIKE"]]],
];
const DMOD = DRUMS.flatMap(([f, ms]) => ms.map(([n, w, p]) => ({ f, n, w, v: p.split(" ") })));
const KITS = ["BOOM", "DUSTY", "CRISP", "LATIN", "CIRCUIT", "FM BITS", "MODAL", "MIXTAPE"];

/* ------------------------------------------------------------------ FX (app/src/fx) */
const INSERTS = [
  ["DRIVE", [["SAT", "Soft saturation that warms and thickens the sound. MODE picks TAPE or TUBE; DRIVE goes up to 30 dB.", "DRIVE TONE BIAS MODE MIX LEVEL"],
             ["CLIP", "A clipper that flattens the peaks at CEIL. MODE SMOOTH keeps it clean, GRIT keeps the aliasing.", "DRIVE CEIL KNEE MODE MIX"],
             ["CRUSH", "Lowers the bit depth and the sample rate for an aliased crunch. RATE goes down to 300 Hz.", "BITS RATE MIX"],
             ["FUZZ", "A fuzz, an octave-up rectifier or a wavefolder, picked with MODE. GATE makes dying notes sputter.", "MODE DRIVE SHAPE TONE GATE MIX LEVEL"]]],
  ["DYNAMICS", [["COMP", "A compressor that evens out the level. MODE picks PEAK, RMS or PUNCH; MIX under 100 blends in the dry sound.", "THRESH RATIO ATTACK RELEAS MAKEUP MIX MODE"],
                ["DUCK", "Lowers the track when another track or a kit sound plays. SOURCE picks what it listens to; it starts on kit 1's kick.", "SOURCE DEPTH ATTACK HOLD RELEAS CURVE MODE"],
                ["TRANSIENT", "Makes hits snappier or softer and tails longer or shorter. ATTACK and SUSTN boost above 0 and cut below.", "ATTACK SUSTN SPEED CLIP MIX OUT"]]],
  ["TONE", [["EQ3", "A three-band EQ: a low shelf, a mid peak and a high shelf, each up to 15 dB up or down.", "LOW LFREQ MID MFREQ MID Q HIGH HFREQ"],
            ["DJ FILTER", "A one-knob DJ filter. FILTER left of centre is a low-pass, right of centre a high-pass; the centre leaves the sound as it is.", "FILTER RESO"]]],
  ["MOTION", [["CHORUS", "A chorus that thickens and widens the sound. FDBK pushes it toward a flanger.", "RATE DEPTH WIDTH VOICES FDBK MIX"],
              ["PHASER", "A phaser that sweeps notches through the sound. RATE follows the song (4 BAR to 1/32) or runs free in Hz; STAGES sets 4 to 12.", "RATE DEPTH CENTER FDBK STAGES STEREO MIX"],
              ["GATE", "Chops the volume in time with the song. MODE GATE plays a 16-step pattern, TREM pulses the level, PAN moves it from side to side.", "MODE RATE PATTRN SHAPE DEPTH SWING SMOOTH"],
              ["RING", "A ring modulator for metallic, bell-like tones; MODE AM keeps the original under it. At a low FREQ it becomes a tremolo.", "FREQ FINE KEY MODE SHAPE SWEEP MIX"]]],
  ["LO-FI", [["TAPE", "Tape character: wow, flutter, saturation and hiss. AGE darkens the sound and thins the lows.", "WOW FLUTTR SAT HISS AGE MIX"],
             ["VINYL", "Record noise: crackle, pops and rumble. WEAR narrows and dulls the sound.", "CRACKL POPS WEAR RUMBLE HISS"],
             ["SAMPLER", "The colour of an old sampler: fewer bits and a lower rate, filtered dark rather than aliased. SPEED darkens it further and keeps the pitch.", "BITS RATE SPEED DRIVE NOISE MIX"]]],
];
const PINS = [
  ["PAGE 1", [["STUTTER", "Repeats a short slice of the sound in time. RATE sets the slice length; PITCH shifts each repeat.", "RATE DECAY PITCH MIX"],
    ["TAPE STOP", "Slows the sound to a stop like a tape machine losing power. TIME sets how long it takes.", "TIME CURVE DARK MIX"],
    ["LP FILTER", "A DJ low-pass filter that glides in to CUTOFF when you press it. Turn CUTOFF while holding to sweep.", "CUTOFF RESO DRIVE MIX"],
    ["HP FILTER", "A DJ high-pass filter that glides in to CUTOFF when you press it. Turn CUTOFF while holding to sweep.", "CUTOFF RESO DRIVE MIX"],
    ["BITCRUSH", "Lowers the bit depth and the sample rate for a crunchy, aliased sound. JITTER makes the rate unsteady.", "BITS RATE JITTER MIX"],
    ["VINYL BRAKE", "Slows the sound to a stop like a turntable's platter. WOW makes the platter wobble as it slows.", "TIME DARK WOW MIX"],
    ["GATE CHOP", "Chops the sound on and off in time. RATE sets the speed, DUTY how long each chop stays open.", "RATE DUTY EDGE DEPTH"],
    ["PITCH DROP", "Dives the pitch down. DROP sets how far, 1 to 24 semitones.", "TIME DROP CURVE MIX"],
    ["ECHO FREEZE", "Catches a slice of the sound and loops it while you hold. DARKEN makes each pass duller.", "SIZE LEVEL DARKEN DRY"],
    ["REVERSE", "Plays the sound backwards, one slice at a time. SWELL makes each slice rise in.", "SIZE SWELL TONE MIX"],
    ["LOFI RADIO", "Squeezes the sound into a small, distorted radio band. BAND moves the band; NOISE adds static.", "BAND DRIVE NOISE MIX"],
    ["SIDECHAIN PUMP", "Dips the volume in time, like a kick pushing a compressor. OFFSET moves the dip within the beat.", "RATE SHAPE OFFSET DEPTH"],
    ["OCTAVE DOWN", "Adds a copy one or two octaves below. LEVEL sets the copy, DRY the original.", "LEVEL TONE OCT DRY"],
    ["WOBBLE", "Bends the pitch up and down in time, like a warped record. SHAPE picks SINE, TRI or RANDOM.", "RATE DEPTH SHAPE MIX"],
    ["HALF TIME", "Slows the sound down an 8th note at a time, starting on each beat. SPEED picks 1/2, 1/3 or 1/4 of the speed.", "SPEED TONE MIX"],
    ["ROLL", "Repeats the sound as a drum roll that can speed up. PATTRN picks the roll; RISE pitches it up over a bar.", "PATTRN START RISE FADE"]]],
  ["PAGE 2", [["SCRATCH", "Scratches what just played back and forth, in time. STYLE picks BABY, CHIRP or TRANS.", "RATE DEPTH STYLE MIX"],
    ["BACKSPIN", "Spins what just played backwards to a stop, like a record pulled back. SPEED sets how fast.", "TIME SPEED CURVE MIX"],
    ["SPIN-UP", "Brings the sound up from a stop to full speed. MODE RELEAS holds it stopped until you let go.", "TIME MODE DARK MIX"],
    ["DUB THROW", "Throws the sound into the delay with its feedback up; the echoes ring on after you let go.", "SEND FDBK TONE TIME"],
    ["WASH", "Throws the sound into the reverb with a longer decay; the tail rings on after you let go.", "SEND DECAY DAMP DRY"],
    ["ECHO OUT", "Throws the moment into the echoes and cuts the dry sound, so only the tails go on. SPACE picks delay or reverb.", "TAIL THROW SPACE CUT"],
    ["RISER", "A build-up: a rising noise band while the sound pitches up and thins out. TIME sets its length.", "TIME NOISE PITCH FILTER"],
    ["KILL LOW", "Cuts the lows below FREQ, like a DJ mixer's isolator.", "FREQ DEPTH RESO"],
    ["KILL MID", "Cuts the mids between LOW and HIGH, like a DJ mixer's isolator.", "LOW HIGH DEPTH"],
    ["KILL HIGH", "Cuts the highs above FREQ, like a DJ mixer's isolator.", "FREQ DEPTH RESO"],
    ["JET", "A flanger: a sweeping, jet-like whoosh in time with the song.", "RATE DEPTH FDBK MIX"],
    ["VOWEL", "Shapes the sound into a vowel, A E I O U, by hand. SHIFT changes the size of the throat.", "VOWEL RESO SHIFT MIX"],
    ["RING", "Ring modulation for metallic tones. SWEEP moves the frequency over a bar.", "FREQ SWEEP SHAPE MIX"],
    ["GRAIN", "Breaks the sound into small grains and smears them. PITCH jitters each grain's pitch.", "SIZE SPREAD PITCH MIX"],
    ["OCTAVE UP", "Adds a copy one or two octaves above. LEVEL sets the copy, DRY the original.", "LEVEL TONE OCT DRY"],
    ["DOUBLE TIME", "Plays each 8th note twice at double speed, an octave up, in time with the song.", "TONE MIX"]]],
];

/* ------------------------------------------------------------------ COMBOS */
const COMBOS = [
  ["MOVE AROUND", [["[ALGORITHM]", "Picks the track, 1 to 12."], ["[PRESETS]", "Picks the pattern, A1 to D16. While playing, it starts when the current pattern ends."],
    ["[SELECT]", "Steps through the page's banks of four values."], ["[KNOB1-KNOB4]", "Change the four values shown at the bottom of the screen."],
    ["[SEL] [ENV] [LFO] [GLO] [EDIT] [ARP]", "Opens that page. Pressed again on its own page, moves to its next bank."],
    ["[FX] (tap)", "Opens the FX page. Tapped again there, moves to its next bank."], ["[MASTER]", "Sets the output volume."]]],
  ["PLAY", [["[PLAY]", "Starts and stops the pattern. Following MIDI clock in, the clock starts it instead."], ["[REC]", "Arms live recording."],
    ["[SEQ]", "Switches the white keys between step entry and playing notes."],
    ["[OCT-] / [OCT+]", "In step entry, the previous or next 16 steps. When playing notes, an octave down or up."],
    ["[OCT-] / [OCT+] (22-sound kit, playing notes)", "Switches the keys between sounds 1-11 and 12-22."]]],
  ["STEPS + LOCKS", [["[White key] (step entry)", "A tap switches the step on or off, at full velocity."], ["[Black key] (KIT)", "Picks the sound to edit and plays it."],
    ["[OCT-] + [OCT+] (22-sound kit, step entry)", "Switches the black keys between sounds 1-11 and 12-22."],
    ["{Step} + [KNOB1-KNOB4]", "Locks the value on the held steps (a p-lock). A step with no trig gets one."],
    ["{SAVE} + [knob]", "Clears that knob's locks: on the held steps, or on every step when none are held."],
    ["{Step} + [NOTE]", "On SEL's TUNE bank (KNOB3): gives the step its own note. Not on a KIT track."],
    ["{Step} + [RATE]", "On GLO's LO-FI bank (KNOB1): plays that one note at 22 or 11 kHz."],
    ["[EDIT] + [KNOB1-KNOB4]", "Sets the held steps', or else the last touched step's, VEL LEN MICRO PROB, then COND RATCH RAMP ACCENT."],
    ["[REC] on, playing + [knob]", "Records a lock onto the step that is playing."]]],
  ["SOUND", [["{SEL} + [PRESETS]", "On a KIT track, loads the kits one by one; back past the first is the engine list. On other tracks, opens the engine list."],
    ["[SEL], the page's button or a [white key]", "Confirms the engine or insert type under the cursor."],
    ["Another knob or button, or 4 s", "Cancels the engine or insert type list. Nothing changes."],
    ["[GLO] TRACK bank, [KNOB3]", "Opens the engine list for the selected track."],
    ["{SEL} + [SAVE] (KIT)", "Names the kit and saves it in one of 10 user slots."],
    ["[SEL] last bank", "TUNE: PITCH (-24 to +24 semitones), FINE (-100 to +100 cents) and, except on a KIT, NOTE."],
    ["[SEL] bank 3 (KIT)", "The selected sound's MODEL, LEVEL and PAN, and the kit's SIZE (11 or 22 sounds)."],
    ["[SEL] bank 4 (KIT)", "The selected sound's SEND A (delay) and SEND B (reverb)."],
    ["[FX] bank 1 or 3, [KNOB1]", "Picks the TYPE of INSERT 1 or INSERT 2 from a list."]]],
  ["RECORD", [["[REC], then [PLAY] (stopped)", "Plays the count-in, then records from step 1."], ["[REC] (playing)", "Starts recording at once, with no count-in."],
    ["[GLO] REC bank", "QUANT, STRENGTH, COUNT-IN and PRG CHG."], ["[GLO] CLICK bank", "CLICK, LEVEL, BEND RNG and CPU MODE."],
    ["{HOME} + [black 10]", "Moves the selected track's notes toward the QUANT grid."]]],
  ["LIVE CHORD + ARP", [["[ARP]", "The LIVE CHORD bank: CHORD, VOICING, INVERT, and ARP (OFF, ON or LATCH)."],
    ["[ARP] again", "The LIVE ARP bank: MODE, RATE, OCTAVES and GATE."]]],
  ["HOLD HOME", [["{HOME} + [white 1-12]", "Mutes or unmutes tracks 1-12."], ["{HOME} + [OCT-]", "The SOLO page: white keys 1-12 solo the tracks."],
    ["{HOME} + [OCT+]", "The kit's SOUNDS page: black keys 1-11 mute its sounds, white keys 1-11 solo them."],
    ["{HOME} + [black 1]", "Tap tempo."], ["{HOME} + [black 2]", "Copies the held step, or else the 16 steps on show."],
    ["{HOME} + [black 3]", "Copies the whole pattern."], ["{HOME} + [black 4]", "Pastes what you copied."], ["{HOME} + [black 5]", "Takes back the last edit."],
    ["{HOME} + [black 6]", "Doubles every track of 32 steps or fewer: twice the length, its steps repeated."],
    ["{HOME} + [black 7]", "Clears the selected track's steps."], ["{HOME} + [black 8]", "Switches fill on or off."],
    ["{HOME} + [black 9]", "Clears every track's steps in the pattern. The sounds and the mix stay."],
    ["{HOME} + [black 10]", "Quantises the selected track, or only its held steps."],
    ["{HOME} + [KNOB1-KNOB4]", "BPM, SWING, PATTERN and the selected track's LEN."],
    ["{HOME} + {SEQ} + a mute", "Uses the opposite MUTE AT timing for that tap."], ["{HOME} + [SAVE]", "Opens the project picker."]]],
  ["PUNCH-INS", [["{FX} + {white 1-16}", "Plays that effect while the key is held."], ["{FX} over 2 s", "Latches the layer open. A tap of [FX] closes it."],
    ["{FX} + [OCT+] / [OCT-]", "Page 2 or page 1 of the punch-ins."], ["{FX} + [ALGORITHM]", "Where the punch-ins play: MASTER or one of tracks 1-12."],
    ["{FX} + [KNOB1-KNOB4]", "The values of the punch-in held or touched last."],
    ["{FX} with [REC] on, playing", "Records the punch-ins you play into the pattern's step-FX lane."],
    ["{FX} + [black 7]", "Clears the step-FX lane."], ["{FX}, a punch-in, then [SEQ]", "Shows its step-FX lane on the white keys. [SEQ] again goes back."]]],
  ["SONG", [["[GLO], [SELECT] to the last bank", "The CHAIN bank: CHAIN, LENGTH, STEP and PATTERN."],
    ["[PRESETS], then [KNOB2] right", "Adds the pattern on PRESETS to the end of the chain."], ["[KNOB2] left", "Removes the chain's last entry."],
    ["[KNOB1] ON, then [PLAY]", "Plays the chain from its first entry, round and round."]]],
  ["PROJECTS", [["[SAVE] (stopped)", "Saves the project to its slot. While playing, the screen says STOP FIRST."],
    ["{HOME} + [SAVE]", "Opens the project picker, with SAVE chosen."],
    ["[PRESETS] or [KNOB1] (picker)", "Picks the slot, 01 to 04."], ["[KNOB2] (picker)", "Picks LOAD, SAVE, NEW or CLEAR."],
    ["[SAVE] (picker)", "Carries out the action. CLEAR asks first: [SAVE] again confirms it."]]],
  ["GLO", [["[GLO] MIX bank", "VOL, PAN, SEND A and SEND B for the selected track."], ["[GLO] TRACK bank", "The track's LEN, SWING, ENGINE and OUT (INT or MIDI)."],
    ["[GLO] LO-FI bank", "The track's RATE and GRIT, then the project's GLB RATE and GLB GRIT."],
    ["[GLO] MIDI bank", "The track's CHAN, then CLOCK, CLK OUT and CLK OFS."], ["[GLO] GLOBAL bank", "BPM, SWING, SCALE and ROOT."],
    ["[GLO] PERFORM bank", "MUTE AT, KEY VEL, LEVEL and KEYS."]]],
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
          <p>Ten steps from a fresh start to a small saved song: drums, a bass line, a recorded keys part, two patterns in a row. Each step builds on the one before. Not installed yet? Press ${fmt("[UPDATE]")} on this page first.</p>
        </div>
        <div class="chips">${["12 TRACKS", "17 ENGINES", "64 PATTERNS", "4 PROJECTS"].map(c => `<span class="chip">${c}</span>`).join("")}</div>
      </div>
      ${STEPS.map((s, i) => item("start", String(i + 1), `<article class="plate g-step" data-step="${i + 1}" aria-labelledby="${sid("st" + (i + 1))}">
        <header class="g-stephead">${num(i + 1, "g-n-big")}<div><h3 id="${sid("st" + (i + 1))}">${esc(s.t)}</h3><p class="g-sub">${esc(s.sub)}</p></div></header>
        ${fig(() => device(s.shot, `The FM-1 for step ${i + 1}, ${s.t}: ${s.alt}; the controls and the screen's parts this step uses outlined and numbered`, stepItems(s), s.acts.flatMap(([, a]) => a.lit || [])), "g-stepfig")}
        ${acts(s.acts.map(([t, , r], k) => [k + 1, `<span class="g-do">${fmt(t)}</span>${r ? `<span class="g-res">${fmt(r)}</span>` : ""}`]))}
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
          ${fact("Steps", "A step with a note is a blue bar; its height is how hard it plays. A white cap on top marks an accent. A checker pattern means the step plays only sometimes. Black lines across it are ratchets (repeats within the step). A violet dot under it means it has values locked to it. The step playing right now turns white.")}
          ${fact("Colours", "Each page has its own colour, on the line under the header: SEL green, ENV sky blue, LFO violet, FX teal, GLO lemon, EDIT tan, ARP slate blue.")}
          ${fact("CPU %", "The load of the busier of the two processor cores. It turns orange once the audio has run late since power-on, and flashes while the FM-1 makes room by ending the oldest notes.")}
          ${fact("Messages", "Messages appear for a moment over the page; a warning has an orange frame. SAFE START at power-on means the last start failed: an empty project plays, and your saved project is untouched.")}
        </div>
      </div>`)}
      ${item("screen", "pages", `<div class="plate g-stack">
        <h2>The pages</h2>
        <p>Each button in the top row, plus ARP, opens a page. A page holds its settings in banks of four; press the page's button again, or turn SELECT, for its next bank. The four knobs KNOB1-KNOB4 change the four values shown at the bottom of the screen.</p>
        <div class="g-cards">${PAGECARDS.map(([im, nm, line, banks, alt]) => `<div class="g-card">${img(im, alt)}<span class="g-cn">${esc(nm)}</span><span>${esc(line)}</span><span class="g-cb">${esc(banks)}</span></div>`).join("")}</div>
      </div>`)}
    </section>

    <section class="g-sec" data-sec="engines" id="${sid("engines")}" aria-labelledby="${sid("h-engines")}">
      <div class="plate g-stack">
        <h2 id="${sid("h-engines")}">Engines</h2>
        <p>An engine is the instrument a track plays. To change it, hold ${fmt("{SEL}")} and turn ${fmt("[PRESETS]")}: a list opens. Confirm with ${fmt("[SEL]")} or any white key; turn another knob to cancel. GLO's TRACK bank has the same choice on KNOB3 (ENGINE). A new project starts with these twelve tracks:</p>
        <div class="lcd g-tracks" aria-label="A new project's tracks">${DEFAULT_TRACKS.map((t, i) => `<span><span class="g-dim">${i + 1}</span> ${t}</span>`).join("")}</div>
      </div>
      ${EGROUPS.map(g => `<h3 class="g-grp">${esc(g)}</h3>${ENGINES.filter(e => e.grp === g).map(engineHtml).join("")}`).join("")}
      ${item("engines", "drums", `<div class="plate g-stack">
        <h2>Drum models</h2>
        <p>Each of a kit's sounds plays one drum model. To change the selected sound's model, open the SEL page's third bank (SOUND) and turn ${fmt("[KNOB1]")} (MODEL). A kit can mix models from every family. The SEL page's first two banks then hold the model's eight knobs, listed here:</p>
        ${DRUMS.map(([f, ms]) => `<h3 class="g-grp">${esc(f)}</h3><div class="g-mgrid">${ms.map(([n, w, v]) => card("engines", "drum-" + slug(n), n, "", w, v.split(" "))).join("")}</div>`).join("")}
      </div>`)}
      ${item("engines", "tune", `<div class="g-two">
        <div class="plate g-stack">
          <h2>Tune</h2>
          <p>The SEL page's last bank, on every engine, tunes the whole track.</p>
          <div class="g-bks">${bank("TUNE", [["PITCH", "-24 to +24 semitones"], ["FINE", "-100 to +100 cents"], ["NOTE", "a held step's note"], null])}</div>
          ${notes(["NOTE changes the note of the steps you hold. A KIT has no NOTE.", "For a vibrato, set an LFO on the LFO page to DEST FINE, DEPTH about 10 and RATE about 5 Hz."])}
        </div>
        <div class="plate g-stack">
          <h2>Lo-fi rate</h2>
          <p>GLO's LO-FI bank plays a track at a lower sample rate, for an older, grainier sound.</p>
          <div class="g-bks">${bank("LO-FI", [["RATE", "GLB, 44K, 22K or 11K"], ["GRIT", "GLB, CLEAN or GRIT"], ["GLB RATE", "limit for all tracks"], ["GLB GRIT", "for all tracks"]])}</div>
          ${notes(["GLB follows the project setting on KNOB3 and KNOB4. CLEAN only sounds darker; GRIT keeps the aliased crunch of an old sampler.", "A lower rate also uses less CPU: about two thirds at 22K, half at 11K."])}
        </div>
      </div>`)}
    </section>

    <section class="g-sec" data-sec="fx" id="${sid("fx")}" aria-labelledby="${sid("h-fx")}">
      ${item("fx", "chain", `<div class="plate g-stack">
        <h2 id="${sid("h-fx")}">FX</h2>
        <p>Each track runs through two insert effects, then its volume and pan, then into the master. Two sends feed a shared delay and reverb. The master has two inserts of its own, an EQ, a compressor and a limiter.</p>
        <div class="lcd g-chain">TRACK › INSERT 1 › INSERT 2 › VOL PAN › MASTER<br><span class="g-dim">SEND A › DELAY · SEND B › REVERB</span><br>MASTER › INS 1 › INS 2 › EQ › COMP › LIMITER</div>
      </div>`)}
      ${item("fx", "inserts", `<div class="plate g-stack">
        <h2>Inserts</h2>
        <p>An insert is an effect on one track. On the FX page, bank 1 sets INSERT 1 and bank 3 INSERT 2. ${fmt("[KNOB1]")} (TYPE) opens a list of types; confirm with ${fmt("[FX]")}, ${fmt("[SEL]")} or a white key. The other knobs, and the next bank, set its values. The types:</p>
        ${INSERTS.map(([g, l]) => `<h3 class="g-grp">${esc(g)}</h3><div class="g-mgrid">${l.map(([n, w, v]) => card("fx", "ins-" + slug(n), n, "", w, v.split(" ").reduce((a, x) => { if (x === "Q" && a.length) a[a.length - 1] += " Q"; else a.push(x); return a; }, []))).join("")}</div>`).join("")}
      </div>`)}
      ${item("fx", "sends", `<div class="plate g-stack">
        <h2>Sends + master</h2>
        <div class="g-bks">
          ${bank("DLY 1", ["TIME", "MS", ["FDBK", "to 95 %"], "HP"])}${bank("DLY 2", ["LP", ["MODE", "MONO PING WIDE"], "MOD", ["LOFI", "gritty repeats"]])}
          ${bank("REV 1", ["SIZE", "DECAY", "PRE", "DAMP"])}${bank("REV 2", ["WIDTH", ["TYPE", "ROOM PLATE HALL"], "LOCUT", null])}
          ${bank("EQ", ["LOW", "MID", "MFREQ", "HIGH"])}${bank("COMP", ["THRESH", "RATIO", "ATTACK", "RELEAS"])}${bank("OUT", ["MAKEUP", ["GLUE", "comp mix"], ["CEIL", "the limit"], "LIM RL"])}
        </div>
        ${notes(["Each track's SEND A feeds the delay and SEND B the reverb. Their settings are on the FX page, after the SENDS bank. The master's inserts, EQ, COMP and LIMITER are on the GLO page, after PERFORM.", "The delay's FDBK stops at 95 %, so the repeats never run away. The limiter is last: the output never goes above CEIL."])}
      </div>`)}
      ${item("fx", "punch", `<div class="plate g-stack">
        <h2>Punch-ins</h2>
        <p>A punch-in is an effect that plays only while you hold its key. Hold ${fmt("{FX}")} and the 16 white keys become punch-ins; ${fmt("[OCT+]")} switches to 16 more, ${fmt("[OCT-]")} back. Hold FX for more than 2 seconds and the keys stay as punch-ins after you let go (LATCHED); tap FX to close. The four knobs set the values of the punch-in you hold or touched last. FX with ${fmt("[ALGORITHM]")} picks what they play on: the master or one track.</p>
        <div class="g-pair">${img("fw/punch_latched", "The punch-in layer, latched, page 1: LP FILTER touched, its values on the knobs")}${img("fw/punch_page2", "The punch-in layer, page 2: SCRATCH touched, its values on the knobs")}</div>
        ${PINS.map(([pg, l]) => `<h3 class="g-grp">${esc(pg)}</h3><div class="g-mgrid">${l.map(([n, w, v], i) => card("fx", "pin-" + slug(n), n, "W" + (i + 1), w, v.split(" "))).join("")}</div>`).join("")}
        ${notes(["With REC on while playing, the punch-ins you play are recorded into the pattern, with their values.", "To place one on steps instead: touch its key, then press [SEQ]. The white keys become the steps of that punch-in; tap a step to put it there. SEQ again goes back."])}
      </div>`)}
    </section>

    <section class="g-sec" data-sec="projects" id="${sid("projects")}" aria-labelledby="${sid("h-projects")}">
      ${item("projects", "saving", `<div class="plate g-stack">
        <h2 id="${sid("h-projects")}">Projects</h2>
        <div class="g-bks"><p>A project is everything you make: all 64 patterns, the sounds, the mix and the chain. Press ${fmt("[SAVE]")} while stopped to save it to its slot.</p>
        ${bank("SAVE", [["STOP", "first"], ["SAVE", "press it"], ["SAVE lit", "unsaved changes"], null])}</div>
        ${notes(["Nothing saves by itself: the SAVE button stays lit while there are changes to keep.", "The FM-1 starts on the project you saved last."])}
      </div>`)}
      ${item("projects", "picker", `<div class="plate g-stack">
        <h2>Slots + picker</h2>
        <div class="g-anat">
          ${img("fw/project", "The project picker: slot 01 in use, 02-04 empty")}
          <div class="g-stack">
            <p>The FM-1 keeps 4 projects, one per slot. Hold ${fmt("{HOME}")} and press ${fmt("[SAVE]")} to open the project list. Press HOME or a page button to close it.</p>
            <div class="g-bks">${bank("PICK", [["KNOB1", "the slot, 01-04"], ["KNOB2", "LOAD, SAVE, NEW or CLEAR"], ["SAVE", "does it"], null])}</div>
            ${notes(["NEW starts an empty project in the chosen slot. The slot keeps its saved copy until you save.", "CLEAR empties the saved slot at once. It asks first: press SAVE again to confirm."])}
          </div>
        </div>
      </div>`)}
      ${item("projects", "kits", `<div class="plate g-stack">
        <h2>Kits</h2>
        <p>A kit is a KIT track's set of 11 (or 22) drum sounds. Kits are the only presets: every other sound is saved in its project.</p>
        <div class="g-bks">${bank("KIT", [["SEL + PRESETS", "load the next kit"], ["SEL + SAVE", "name and save"], ["10", "slots for yours"], null])}</div>
        <div class="chips">${KITS.map(k => `<span class="chip">${esc(k)}</span>`).join("")}</div>
      </div>`)}
      ${item("projects", "own", `<div class="plate g-stack">
        <h2>The FM-1's own</h2>
        <p>Three settings belong to the FM-1 itself, not to a project. They are kept for every project and when you switch off.</p>
        <div class="g-bks">${bank("GLO", [["CPU MODE", "CLICK bank, KNOB4"], ["CLK OFS", "MIDI bank, KNOB4"], ["PRG CHG", "REC bank, KNOB4"], null])}</div>
        ${notes(["CPU MODE: LOW LAT (the default) plays with no added delay. POWER moves the effects to the second core and plays 5.8 ms later; it is an experiment.", "CLK OFS moves MIDI sync earlier or later, -50 to +50 ms. When the FM-1 follows another clock, -15 lines it up.", "PRG CHG: IN lets a program change 0-63 pick patterns A1-D16; OUT sends one on channel 16 when the pattern changes; BOTH does both."])}
      </div>`)}
      ${item("projects", "backup", `<div class="plate g-stack">
        <h2>Backup + stems</h2>
        <p>The ${fmt("[PROJECTS]")} pad on this page copies a project off the FM-1 over USB and renders each pattern as audio files: the full mix and each track alone. ${fmt("[UPDATE]")} backs up your projects before it installs, when the FM-1 runs r10.groove 0.1.6 or newer.</p>
        ${notes(["A backup is a .r10g file on your computer.", "The audio is rendered with the firmware's own code, so it sounds as the FM-1 plays it."])}
      </div>`)}
    </section>

    <section class="g-sec" data-sec="combos" id="${sid("combos")}" aria-labelledby="${sid("h-combos")}">
      <div class="plate g-stack">
        <h2 id="${sid("h-combos")}">Every combo</h2>
        <div class="g-filter"><label class="g-pick"><span class="lab">Find</span><input class="g-q" type="search" placeholder="Try HOME, mute or lock" autocomplete="off" spellcheck="false"></label><span class="lcd g-qn" aria-live="polite"></span></div>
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
