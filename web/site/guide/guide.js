// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
/* The r10.groove user guide (firmware 1.0.0): one long page in the site's GUIDE panel, with a table of contents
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
 * Captures: "fw/NAME" is tests/golden/NAME.png (the host's screens, as tools/test.sh checks them), copied by tools/make_pages.sh to
 * img/fw/NAME.png; "qs/NAME" is web/site/guide/shots/NAME.png (the quick start's, shot by tests/host/quickstart.txt),
 * copied to img/qs/NAME.png; "ed/NAME" is web/site/guide/shots/editor/NAME.png (the editor against page_check.mjs's
 * stand-in FM-1 at 1440 x 900, cut to the editor), copied to img/ed/NAME.png: write every capture as such a literal,
 * so the build finds it.
 * Sources: docs/FIRST-PLAY.md, docs/DESIGN.md and app/src (the control map ctl/nav.c, the engines' tables). */
import { fm1Panel, PANEL_BTN, PANEL_WHITE_K, PANEL_BLACK_K } from "../lib/fm1panel.js";

const esc = s => String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
/* escaped text with two marks: [X] a key you press or turn (glow), {X} a key you hold (sky) */
const fmt = s => esc(s).replace(/\[([^\]]+)\]/g, '<b class="g-k">$1</b>').replace(/\{([^}]+)\}/g, '<b class="g-h">$1</b>');
const IMG = n => `img/${n}.png`;
/* a wide capture of the editor ("ed/NAME", its size in pixels in ED_SIZE) */
const ED_SIZE = { grid: 900, roll: 900, fxlane_open: 538, pages: 900, mixer: 900, patterns: 798, punch: 700, panel: 900 };
const wimg = (n, alt, h = ED_SIZE[n.slice(3)] || 900) => `<img class="g-img g-wide" src="${IMG(n)}" alt="${esc(alt)}" width="1408" height="${h}" style="aspect-ratio: 1408 / ${h}" loading="lazy" decoding="async">`;
const img = (n, alt, cls = "g-img") => `<img class="${cls}" src="${IMG(n)}" alt="${esc(alt)}" width="240" height="240" loading="lazy" decoding="async">`;
const slug = s => String(s).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "");
let MOUNTS = 0;

/* ------------------------------------------------------------------ the sections */
const SECTIONS = [
  ["START", [["start", "Quick start"]]],
  ["LEARN", [["controls", "Controls"], ["screen", "The screen"]]],
  ["SOUND", [["engines", "Engines"], ["kit", "Drum kit"], ["fx", "FX"]]],
  ["MORE", [["projects", "Projects"], ["editor", "Edit in your browser"], ["combos", "Every combo"]]],
];
const SECTION_IDS = SECTIONS.flatMap(([, l]) => l.map(([id]) => id));
const SECTION_NAME = Object.fromEntries(SECTIONS.flatMap(([, l]) => l));

/* ------------------------------------------------------------------ START: one step a row
 * acts: [instruction, { p: controls outlined with this number, s: [x, y, w, h] a box on the screen (capture pixels,
 * 240 x 240), lit: controls lit only }, result: what you see or hear]. Controls: a button's label (SEQ, OCT+ ...),
 * MASTER SELECT PRESETS ALGORITHM, K1-K4, W1-W16 (white keys), B1-B11 (black keys).
 * tests/host/quickstart.txt does every step as written, in order, from a fresh start: change both together. */
const STEPS = [
  { t: "STEPS", sub: "Program a kick drum pattern.", go: [["Kit sounds", "kit"], ["All engines", "engines"]], shot: "qs/steps", alt: "Track 1, the drum kit: KICK selected, its drum and its curves, the kick on steps 1, 5, 9 and 13",
    acts: [["Check that the top-left corner of the screen says 1 KIT.", { p: ["ALGORITHM"], s: [1, 1, 48, 20] },
            "Track 1 is the drum kit, and a fresh start opens on it. If you see another track, turn the ALGORITHM knob (left of the screen, lower right) until it says 1 KIT."],
           ["Check that the [SEQ] button is lit (right-hand buttons, bottom row).", { p: ["SEQ"] },
            "While SEQ is lit, the 16 white keys are the 16 steps of the pattern. If it is dark, press it once."],
           ["Press black key 1, the first key of the upper row.", { p: ["B1"], s: [35, 30, 27, 16] },
            "You hear the kick, and the screen shows KICK. The white keys now set the kick's steps."],
           ["Tap white keys 1, 5, 9 and 13.", { p: ["W1"], lit: ["W5", "W9", "W13"], s: [2, 150, 236, 48] },
            "Each key lights up softly: the kick will play on those four steps, one on every beat."]] },
  { t: "PLAY", sub: "Play the pattern and add a snare.", shot: "qs/play", alt: "The kit playing: SNARE selected, the snare on steps 5 and 13, the play lamp on in the header",
    acts: [["Press [PLAY] (bottom row, fifth button).", { p: ["PLAY"], s: [117, 3, 12, 18] },
            "PLAY turns green and the pattern loops. A marker moves along the 16 steps at the bottom of the screen."],
           ["Turn the [MASTER] knob (top left) to set the volume.", { p: ["MASTER"] },
            "MASTER is the output level of the whole FM-1."],
           ["Press black key 2.", { p: ["B2"], s: [35, 30, 27, 16] },
            "You hear the snare, and the screen shows SNARE. The kick keeps its steps; the white keys now set the snare's."],
           ["Tap white keys 5 and 13.", { p: ["W5"], lit: ["W13"], s: [2, 150, 236, 48] },
            "The snare plays on beats 2 and 4, over the kick."]] },
  { t: "SOUND", sub: "Add a bass line and change its sound.", go: [["BASS in detail", "engines/bass"], ["All engines", "engines"]], shot: "qs/sound", alt: "Track 2, BASS: a picture of the bass guitar, its steps on the strip, STYLE OCT DECAY BRIGHT on the knobs",
    acts: [["Turn the [ALGORITHM] knob one click right.", { p: ["ALGORITHM"], s: [1, 1, 50, 20] },
            "The top-left corner says 2 BASS: track 2, a modelled electric bass. The screen shows its SOUND page, a picture of the bass."],
           ["Tap white keys 1, 4, 9 and 11.", { p: ["W1"], lit: ["W4", "W9", "W11"], s: [2, 150, 236, 48] },
            "The bass plays on those four steps, all on the same note."],
           ["Turn the four knobs [KNOB1]-[KNOB4] (top right, above the buttons).", { p: ["K1", "K2", "K3", "K4"], s: [1, 202, 238, 37] },
            "The bottom row of the screen names what each knob changes (STYLE, OCT, DECAY, BRIGHT) and shows its value. You hear each change."],
           ["Turn the [SELECT] knob (top left, next to MASTER) one click right.", { p: ["SELECT"], s: [196, 31, 38, 12] },
            "The four knobs now change the next four settings: PLUCK, PICKUP, TONE and MUTE. The dots at the top right of the page show which set you are on."]] },
  { t: "ENGINE", sub: "Swap the bass for another instrument.", go: [["All engines", "engines"]], shot: "qs/engine", alt: "The engine list on track 2: DRUMS, BASS and KEYS groups, SUB under the cursor, SEL/KEY = OK",
    acts: [["Hold the {SEL} button (top row, second button).", { p: ["SEL"] },
            "Keep holding it for the next action."],
           ["While holding SEL, turn the [PRESETS] knob (below MASTER) one click right.", { p: ["PRESETS"], s: [99, 70, 133, 18] },
            "A list of instruments (the engines) opens with SUB under the cursor. Nothing changes until you confirm."],
           ["Let go of SEL, then tap any white key.", { p: ["W1"], s: [155, 30, 78, 17] },
            "The screen says ENGINE SUB: track 2 now plays a sub bass, on the same steps. To close the list without a change, turn another knob instead."]] },
  { t: "RECORD", sub: "Record a keys part by playing it.", shot: "qs/record", alt: "Track 3, KEYS, recording: the record lamp red in the header, the notes played on the step strip",
    acts: [["Turn the [ALGORITHM] knob one more click right.", { p: ["ALGORITHM"] },
            "The top-left corner says 3 KEYS: track 3, an electric piano."],
           ["Press [REC] (bottom row, last button).", { p: ["REC"], s: [117, 3, 26, 18] },
            "REC lights up, PLAY turns red and SEQ goes dark. The screen says REC ON, PLAY KEYS: the keys now play notes instead of setting steps. The pattern is playing, so recording starts at once."],
           ["Play a few white keys in time with the beat.", { p: ["W1"], lit: ["W3", "W5"], s: [2, 150, 236, 48] },
            "Each note is recorded onto the nearest step and plays back the next time the pattern comes round."],
           ["Press [REC] again.", { p: ["REC"] },
            "The screen says REC OFF, STEP ENTRY. Recording stops, SEQ lights up again and the keys set steps as before. The pattern plays on with your notes. (From a stop, REC then PLAY first counts in one bar of clicks.)"]] },
  { t: "MUTE", sub: "Mute a track and change the tempo.", shot: "qs/mute", alt: "HOME held: tracks 1-12 on the white keys, the tools of the black keys listed below, BPM on the first knob",
    acts: [["Hold the {HOME} button (bottom row, first button).", { p: ["HOME"], s: [5, 30, 38, 17] },
            "While HOME is held, white keys 1-12 stand for tracks 1-12. A brightly lit key is a track you hear; a dim one is muted. The black keys light up too: they hold tools, used in step 8."],
           ["Still holding HOME, tap white key 1.", { p: ["W1"], s: [5, 58, 170, 18] },
            "Key 1 dims and the drums stop: track 1 is muted."],
           ["Tap white key 1 again.", { p: ["W1"] },
            "The key lights up brightly again and the drums come back."],
           ["Still holding HOME, turn [KNOB1].", { p: ["K1"], s: [1, 202, 58, 37] },
            "KNOB1 sets the tempo, shown as BPM on the bottom row. Let go of HOME when you are done. If you held HOME for over 2 s, the screen says LATCHED and the layer stays open: tap HOME once to close it."]] },
  { t: "PUNCH IN", sub: "Play effects over the beat.", shot: "qs/punch", alt: "The punch-in effects, latched: the 16 effects of the white keys by name, LOWPASS held, its values on the knobs",
    acts: [["Hold the {FX} button (top row, first button) for 2 seconds, then let go.", { p: ["FX"], s: [143, 30, 54, 17] },
            "The screen says PUNCH-IN LATCHED. The white keys are now 16 punch-ins: effects that play only while you hold their key."],
           ["Hold white key 3.", { p: ["W3"], s: [124, 61, 56, 13] },
            "3 LOWPASS, a low-pass filter: the beat sounds muffled while you hold the key, and opens up again when you let go."],
           ["Keep holding it and turn [KNOB1].", { p: ["K1"], s: [1, 202, 58, 37] },
            "KNOB1 is the filter's CUTOFF: turn it left for a darker sound. The knobs set the effect you are holding."],
           ["Let go of the key and tap [FX].", { p: ["FX"] },
            "The screen says PUNCH-IN CLOSED, and the keys set steps again."]] },
  { t: "PATTERN", sub: "Copy the beat to a second pattern, without the keys part.", shot: "qs/pattern", alt: "HOME held on pattern A2: the tools of the black keys listed, 3 CP PAT (copy pattern), 4 PASTE, 7 CLEAR",
    acts: [["Press [PLAY] to stop.", { p: ["PLAY"], s: [80, 3, 16, 16] },
            "The pattern stops. The top of the screen shows A1: the pattern you have built so far."],
           ["Hold {HOME} and press black key 3.", { p: ["HOME", "B3"], s: [116, 84, 50, 12] },
            "The screen says COPY PATTERN: every track of A1 is copied. While HOME is held, the screen lists the tool on each black key."],
           ["Turn the [PRESETS] knob (below MASTER) one click right.", { p: ["PRESETS"] },
            "The top of the screen shows A2: a second pattern, still empty."],
           ["Hold {HOME} and press black key 4.", { p: ["HOME", "B4"], s: [172, 84, 46, 12] },
            "The screen says PASTE: A2 now holds the same beat as A1."],
           ["Hold {HOME} and press black key 7.", { p: ["HOME", "B7"], s: [116, 96, 46, 12] },
            "The screen says CLEAR TRACK: the track you are on, 3 KEYS, is cleared in A2 only. A1 keeps its keys part."]] },
  { t: "SONG", sub: "Play A1 and A2 one after the other.", shot: "qs/song", alt: "GLO's CHAIN page playing: CHAIN ON, the chain A1 then A2, A1 highlighted as it plays",
    acts: [["Press [GLO] (top row, last button).", { p: ["GLO"], s: [5, 30, 30, 17] },
            "The GLO page opens on TRACK, the first of its sections: settings for the tracks, the song, the master effects and the chain."],
           ["Press [GLO] three more times, until the page says CHAIN.", { p: ["GLO"], s: [37, 30, 48, 17] },
            "Each press goes to GLO's next section: TEMPO, MASTER 1, then CHAIN. The chain is the list of patterns your song plays, in order. It is empty for now."],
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
            "The FM-1 saves while it is stopped. The SAVE button is lit: there are changes to keep."],
           ["Press [SAVE] (bottom row, second button).", { p: ["SAVE"] },
            "The screen says SAVED PROJECT 01 and the SAVE light goes out. The next time you switch on, this project loads."],
           ["Hold {HOME} and press [SAVE].", { p: ["HOME", "SAVE"], s: [8, 48, 56, 38] },
            "The project list marks your slot NOW. Leave SLOT on that number and DO on SAVE."],
           ["Turn [KNOB4] one click right for A. Turn [KNOB3] one click right, then [KNOB4] two clicks right for B. Press [SAVE].", { p: ["K4", "K3", "SAVE"] },
            "The name AB is saved in the selected slot. To leave without renaming, use HOME instead."]] },
];
/* the screen's anatomy on fw/step: [name, text, box] */
const ANAT = [["HEADER", "The selected track's number and engine, the pattern, the tempo, the play and record lamps, the CPU load, and after the thin line the battery with its charge in %.", [0, 0, 240, 22]],
  ["PAGE", "The page you are on. It is drawn live and moves with the sound.", [2, 26, 236, 120]],
  ["STEPS", "The 16 steps on the white keys. The step that is playing lights up.", [2, 150, 236, 48]],
  ["KNOBS", "What KNOB1-KNOB4 change, left to right, with their values. A locked value glows. An empty place has no knob; a dim value is switched off by a setting beside it.", [0, 200, 240, 40]]];

/* ------------------------------------------------------------------ CONTROLS: the panel's layers */
const KIT = ["KICK", "SNARE", "CLAP", "C HAT", "O HAT", "LO TOM", "MD TOM", "HI TOM", "RIM", "COWBEL", "SHAKER"];
const WN = ["F3", "G3", "A3", "B3", "C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5", "D5", "E5", "F5", "G5"];
const BN = ["F#3", "G#3", "A#3", "C#4", "D#4", "F#4", "G#4", "A#4", "C#5", "D#5", "F#5"];
/* the punch-ins' names as the FM-1 spells them everywhere (app/src/fx/fx.h FXP_NAMES) */
const PUNCH1 = ["STUTTER", "TAPSTOP", "LOWPASS", "HIPASS", "CRUSH", "BRAKE", "CHOP", "DROP", "FREEZE", "REVERSE", "RADIO", "PUMP", "OCT DN", "WOBBLE", "HALF", "ROLL"];
const PUNCH2 = ["SCRATCH", "BK SPIN", "SPIN-UP", "THROW", "WASH", "ECH OUT", "RISER", "KILL L", "KILL M", "KILL H", "JET", "VOWEL", "RING", "GRAIN", "OCT UP", "DOUBLE"];
const nums = (n, f) => Array.from({ length: n }, (_, i) => f(i));
/* a layer: hold = controls held first; b = buttons {NAME: text}; k = knobs {NAME: [label, text]};
 * w / bl = white / black keys [label, text] (null: unused); quiet = legend only for keys with a text */
const LAYERS = [
  { id: "panel", grp: "KEYS", tab: "The panel", how: "Nothing held", shot: "fw/step",
    intro: "The four knobs on the left choose what you work on. The four knobs KNOB1-KNOB4 change the values on the screen. The keys enter steps or play notes.",
    notes: ["A page's banks stand in sections. [SELECT] walks every bank; the page's button, pressed again, jumps to the next section and comes round to the first. The dots beside the page's name show the banks, grouped by section.",
            "An empty place at the bottom of the screen has no knob. A value shown dim is switched off by a setting beside it: its knob does nothing until that setting changes."],
    k: { MASTER: ["VOLUME", "Sets the output volume."], SELECT: ["BANK", "Steps through every bank of the page (its sets of four values)."],
         PRESETS: ["PATTERN", "Picks the pattern, A1 to D16. While playing, the new pattern starts when the current one ends. Every pattern has its own sounds, tempo and key: an empty pattern starts from the defaults."],
         ALGORITHM: ["TRACK", "Picks the track, 1 to 12."], KNOB1: ["VALUE", "Change the four values shown at the bottom of the screen."],
         KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    b: { FX: "Tap to open the FX page. Hold for the punch-ins: effects that play while you hold a white key.",
         SEL: "Opens the SEL page, the track's sound. Hold it and turn PRESETS to change the kit or the engine.",
         ENV: "Opens the ENV page: the filter, and the envelopes that shape the filter and the volume of each note.",
         LFO: "Opens the LFO page: three LFOs, slow waves that move a value up and down.",
         EDIT: "Opens the EDIT page: the step's own note, velocity, length, timing, chance, ratchets, accent and slide, then the generators.",
         GLO: "Opens the GLO page: the track's settings, the song's (tempo, groove, swing feel, key, chords, MIDI), the master effects and the song chain. Press again for its next section.",
         HOME: "Tap it for the MIXER. Hold it for mutes, pattern banks, copy and paste, undo and tempo. Hold it over 2 s and that layer stays open.",
         SAVE: "Lit means unsaved changes. Tap to save, or to queue a save while playing. A fast blink means a GEN preview is waiting for you to commit it.",
         ARP: "Opens the ARP page: a chord or an arpeggio from one key when you play notes.",
         SEQ: "Switches the white keys between step entry (SEQ lights up) and playing notes.",
         PLAY: "Starts and stops the pattern.", REC: "Arms live recording and makes the keys play notes. REC lights up while it is armed.",
         "OCT-": "In step entry, shows the previous 16 steps. When playing notes, moves the keys down an octave.",
         "OCT+": "In step entry, shows the next 16 steps. When playing notes, moves the keys up an octave." } },
  { id: "step", grp: "KEYS", tab: "Step entry", how: "SEQ lights up (how the FM-1 starts)", shot: "fw/kit",
    intro: "The 16 white keys are steps 1-16 of the selected track. Tap a key to put a trig (a hit) on that step, or to take it off.",
    b: { SEQ: "While it lights up, the white keys are steps.", "OCT-": "Shows the previous 16 steps.",
         "OCT+": "Shows the next 16 steps, up to the track's length (at most 64)." },
    k: { ALGORITHM: ["TRACK", "Picks the track whose steps the keys show."] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap to switch the step on or off, at full velocity. Hold it and turn a knob to lock a value on it. Hold it longer than a third of a second and let go: nothing changes." : ""]),
    bl: KIT.map((s, i) => [s, i === 0 ? "On a KIT track, picks the sound whose steps the keys show, and plays it so you hear it. It is never recorded." : ""]),
    notes: ["A 22-sound kit: press [OCT-] and [OCT+] together to switch the black keys between sounds 1-11 and 12-22.",
            "For a softer hit, hold the step and lower VEL on the [EDIT] page.",
            "Only a quick tap switches a step. Hold a step for more than a third of a second and let it go without turning a knob: the step stays as it was, on or off. Hold a step to read its values on the [EDIT] page; its note stays."] },
  { id: "play", grp: "KEYS", tab: "Play keys", how: "SEQ off (pressing REC does it for you)", shot: "fw/sound",
    intro: "The 27 keys play notes from F3 upward, one semitone a key, like a small keyboard. With REC on while the pattern plays, what you play is recorded.",
    b: { SEQ: "While it is off, the keys play notes.", "OCT-": "Moves the keys down an octave. The screen says the octave: OCTAVE -1.", "OCT+": "Moves the keys up an octave.",
         REC: "Arms recording, and turns SEQ off for you: notes you play while the pattern runs go onto the steps. REC off puts the keys back as they were.",
         ARP: "Opens the ARP page: a chord or an arpeggio from one key.",
         GLO: "On the PERFORM bank, KNOB4 KEYS switches the white keys between PIANO and SCALE. KNOB3 KEY VEL: PLAYED, or one fixed velocity for every key." },
    k: { ALGORITHM: ["TRACK", "Picks the track you play."] },
    w: WN.map((n, i) => [n, i === 0 ? "Notes from F3 upward, white and black keys like a keyboard." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["On a KIT track the black keys and white keys 1-11 play the kit's sounds. On a 22-sound kit [OCT-] and [OCT+] switch between sounds 1-11 and 12-22.",
            "With a SCALE set on GLO's KEY+TIME bank, a key outside the scale plays the nearest note in it.",
            "KEY VEL (GLO's PERFORM bank, KNOB3) on PLAYED plays as hard as you hit. Turned right, 1 to 127, every key plays at that velocity.",
            "To enter steps while REC is on, press [SEQ]: the keys then stay as you set them when REC goes off.",
            "Notes coming in over MIDI, on any channel, play and record on the selected track the same way."] },
  { id: "scale", grp: "KEYS", tab: "Scale keys", how: "GLO's PERFORM bank, KNOB4 KEYS set to SCALE", shot: "fw/glo_perform",
    intro: "On a melodic track the 16 white keys play the project's scale in order, starting from its root. Every key is in the scale. The black keys are silent.",
    b: { GLO: "Press GLO until the title says TEMPO, then turn SELECT right: the KEY+TIME bank sets SCALE and ROOT, and the PERFORM bank's KNOB4 KEYS turns this mode on.", SEQ: "Must be off, so the keys play notes.",
         "OCT-": "Moves the scale down an octave.", "OCT+": "Moves the scale up an octave." },
    k: { SELECT: ["BANK", "From TEMPO, three clicks right is KEY+TIME and five is PERFORM."],
         KNOB4: ["KEYS", "On the PERFORM bank: PIANO plays every semitone, SCALE plays only the scale's notes."] },
    w: nums(16, i => ["NOTE " + (i + 1), i === 0 ? "The scale's notes in order, the root first, from octave 3." : ""]),
    notes: ["With SCALE OFF on the KEY+TIME bank, the keys play a major scale on the root.", "Chords, the arpeggio and recording follow the note you hear."] },
  { id: "lock", grp: "EDIT", tab: "P-locks", how: "Hold steps, then turn a knob", hold: ["W0", "W4"], shot: "fw/edit",
    intro: "A p-lock is a value locked to one step. Hold one or more steps and turn KNOB1-KNOB4: the new value plays on those steps only.",
    b: { SAVE: "Hold SAVE and turn a knob to clear that knob's locks: on the held steps, or on every step when none are held.",
         EDIT: "With steps held, the EDIT page sets their own note, velocity, length, timing, chance, condition, ratchets and ramp.",
         SEL: "The last bank, TUNE, has PITCH and FINE to lock on a step.",
         GLO: "The LO-FI bank's RATE can lower the sample rate of one step's note." },
    k: { KNOB1: ["LOCK", "Turn while steps are held to lock the value on them. A step with no trig gets one."], KNOB2: ["LOCK", ""], KNOB3: ["LOCK", ""], KNOB4: ["LOCK", ""] },
    w: nums(16, i => (i === 0 || i === 4) ? ["HELD", i === 0 ? "The held steps take the lock." : ""] : null),
    notes: ["NOTE (the EDIT page, KNOB1) gives the step its own note. Stopped, you hear it as you turn. With no step held it sets the last step you touched, and the next step you tap takes that note. On a KIT track KNOB1 is ACCENT instead.",
            "The MIXER's values lock too: hold steps and turn the selected track's knob.",
            "A locked value glows in the knob strip, and the step gets a violet dot under it.", "A few values cannot be locked: the screen says NO LOCK.",
            "COND (the EDIT page's second bank, KNOB2) plays a step only on some passes: 1:2 to 8:8, FILL and !FILL, 1ST and !1ST, PRE and !PRE, then LAST and !LAST.",
            "Give a step LAST and pick another pattern while it plays: the step plays on the pattern's last pass only, as a fill into the next. With nothing queued and no chain moving on, LAST never plays and !LAST always does."] },
  { id: "accent", grp: "EDIT", tab: "Accent + slide", how: "Hold steps, then EDIT until the title says ACCENT+SLIDE", hold: ["W1"], shot: "fw/edit_slide",
    intro: "On a melodic or MIDI track each step can have an ACCENT (it plays harder) and a SLIDE (its note holds into the next one).",
    b: { EDIT: "Opens the EDIT page. Press it again until the title says ACCENT+SLIDE, the third section." },
    k: { ALGORITHM: ["TRACK", "Picks the track. On a KIT this bank is skipped. A drum's ACCENT is KNOB1 of EDIT's first bank."],
         KNOB1: ["ACCENT", "Turn to ON: the held steps play harder. With no step held it sets the last step you touched."],
         KNOB2: ["SLIDE", "Turn to ON: the step's note holds into the next trig and glides there."] },
    w: nums(16, i => i === 1 ? ["HELD", "The held steps take ACCENT and SLIDE."] : null),
    notes: ["Try it on ACID: turn ACCENT ON on a few steps and SLIDE ON on one. The accented notes sweep brighter and louder, accents in a row climb higher, and the slide glides into the next note with no new attack.",
            "Engines with an accent of their own keep it. ORGAN, FLUTE, CHOIR, TEXTURE and HORN play an accent 20 velocity louder. A MIDI track sends +20.",
            "A gliding voice slides: ACID, SUB and FLUTE on MODE LEGATO, BASS and VA with GLIDE above 0. Every other engine plays the two notes legato, with no gap.",
            "A slide onto the same note ties the two into one long note. When the next step does not play, the note holds one step longer.",
            "The EDIT picture draws a slide as a rising tail after the note and says SLIDE in its corner."] },
  { id: "gen", grp: "EDIT", tab: "Generators", how: "EDIT until the title says GEN 1 RHYTHM", shot: "fw/gen_rhythm",
    intro: "The GEN banks write a whole lane for you: a rhythm, a move or new notes. Every turn plays at once as a preview. SAVE keeps it.",
    b: { EDIT: "Opens the EDIT page. Press it again until the title says GEN 1 RHYTHM.",
         SAVE: "Keeps the preview: the screen says COMMITTED. The project itself is not saved.",
         HOME: "HOME + black 5 (UNDO) takes back the last commit." },
    k: { ALGORITHM: ["TRACK", "Picks the track whose lane GEN writes."],
         SELECT: ["BANK", "GEN 1 RHYTHM, then GEN 2 MOVE, then GEN 3 HATS on a KIT or GEN 3 NOTES on a melodic track."],
         KNOB1: ["TYPE", "GEN 1: EUCLID, EVERY, RANDOM, MAP or BREAK. GEN 3 plays STRONG on a KIT. On a melodic track it picks RANDOM, LOOP or LEARN."],
         KNOB2: ["VALUE", "GEN 3 HATS sets SOFT here."], KNOB3: ["VALUE", "GEN 3 HATS sets GHOST here."], KNOB4: ["VALUE", "GEN 3 HATS sets ACCENT here."] },
    bl: KIT.map((s, i) => [s, i === 0 ? "On a KIT track, picks the sound whose lane GEN writes." : ""]),
    notes: ["On a KIT the generator banks follow PROB directly. MAP and BREAK show kick, snare and hats together. A save queued during playback cancels an uncommitted preview when you stop.",
            "Turn KNOB1 on GEN 1 RHYTHM. The title says PREVIEW: SAVE = COMMIT, SAVE blinks quickly, and the lane plays the new fill at once.",
            "Tap [SAVE]. The screen says COMMITTED and the lane is yours. Leave the GEN banks without SAVE (another page, track, sound or pattern) and the screen says NOT COMMITTED: the lane is back as it was.",
            "EUCLID: KNOB2 HITS spread as evenly as they go, KNOB3 ROTATE. EVERY: a trig every 2, 3, 4, 6, 8 or 16 steps, KNOB3 ROTATE (EVERY 8 with ROTATE 4 is the backbeat). RANDOM: KNOB2 DENSITY, KNOB3 ROTATE, KNOB4 SEED (a new roll).",
            "MAP: KNOB2 X and KNOB3 Y walk a map of drum grooves. KNOB4 DENSITY is how many of the selected sound's part's hits play. On a KIT it writes the kick, the snare and the hats at once, with accents and pushed 32nds: select a sound to point its part at that sound.",
            "BREAK: KNOB2 STYLE (BOOM, LAZY, HALF, BREAK, SHUFFLE) writes a hip-hop break on the kick, the snare and the hats. KNOB3 BUSY adds kicks and hats, KNOB4 GHOST adds ghost snares.",
            "MAP and BREAK have no SEED: turn MUTATE on GEN 2 MOVE for a variation. On a melodic track they write the kick's part.",
            "GEN 2 MOVE: KNOB1 SHIFT moves the lane a step later or earlier, KNOB2 REVERSE mirrors it, KNOB3 INVERT swaps trigs and rests, KNOB4 MUTATE changes it a little with each click.",
            "GEN 3 HATS on a KIT writes just the selected sound. Try black key 4 on a fresh kit, the closed hat. From GEN 1 RHYTHM turn [SELECT] two clicks right, then set KNOB3 GHOST to 35 and press [PLAY].",
            "KNOB1 STRONG and KNOB2 SOFT alternate on steps 1, 3, 5, 7 and so on (100 and 70 at first). KNOB3 GHOST sets the velocity between them, or OFF for rests. Each bar shows the hit's velocity. KNOB4 ACCENT marks every Nth hit independently.",
            "GEN 3 NOTES (a melodic track): RANDOM gives new notes in the project's key and scale (KNOB2 RANDOM the roll, KNOB3 RANGE 1-4 octaves, KNOB4 ACCENT every Nth note). LOOP plays a short line, KNOB2 LENGTH steps long, that drifts by KNOB3 CHANGE each time round; KNOB4 SEED picks another. RANDOM and LOOP keep your rhythm. LEARN uses the notes and moves already in the lane and can change where the rests fall. Turn KNOB2 SEED to try another line.",
            "LOOP uses the RANGE set on RANDOM. LEARN needs 3 notes in the lane: with fewer the screen says UNDER 3 NOTES, LOOP INSTEAD.",
            "A step a tool turns off keeps its notes and locks: INVERT or REVERSE twice gives the lane back."] },
  { id: "rec", grp: "EDIT", tab: "Record", how: "Stopped: REC, then PLAY", shot: "fw/glo_tempo",
    intro: "REC, then PLAY: a one-bar count-in (by default), then the pattern records what you play from step 1. REC while the pattern plays starts recording at once.",
    b: { REC: "Arms or disarms live recording. Armed, it turns SEQ off: the keys play notes (REC ON, PLAY KEYS). Disarmed, the keys are steps again (REC OFF, STEP ENTRY).",
         PLAY: "With REC armed and the pattern stopped, plays the count-in, then records.",
         SEQ: "Goes dark when you press REC. Press it while REC is on to enter steps instead.",
         GLO: "The TEMPO bank (shown here) sets BPM, the CLICK, its LEVEL and COUNT-IN. The next bank, GROOVE, sets QUANT and STRENGTH.",
         HOME: "Hold HOME for UNDO (black 5) and QUANT (black 10)." },
    k: { ALGORITHM: ["TRACK", "Picks the track you record onto."],
         KNOB2: ["CLICK", "On the TEMPO bank: OFF, REC ONLY or ALWAYS."], KNOB3: ["LEVEL", "The click's level. Dim while CLICK is OFF."],
         KNOB4: ["COUNT-IN", "OFF, 1 BAR or 2 BARS of clicks before recording starts."] },
    bl: [null, null, null, null, ["UNDO", "With HOME held, takes back the whole take you just recorded, or the last edit."], null, null, null, null,
         ["QUANT", "With HOME held, moves the track's notes toward the QUANT grid."], null],
    notes: ["A hit in the last half step before the count-in ends lands on step 1.",
            "Following MIDI clock in (CLOCK EXT) there is no count-in: the clock starts the pattern.",
            "QUANT (GLO's GROOVE bank, KNOB3) is the grid your notes snap to: OFF, 1/16, 1/8 or 1/4. STRENGTH (KNOB4) is how far they move to it.",
            "Record a knob: while recording, turn a knob of the sound, an envelope, an LFO, an insert or the MIXER. The screen says REC LOCK and the knob's name, and the move is written as locks on the steps it passes.",
            "Only steps that have a note take a lock, and the turn never adds notes. On a track with no notes the screen says NO NOTES, NOTHING TO LOCK.",
            "Hold HOME and press black 5 (UNDO) after a take: everything you recorded since REC went on is gone, notes and knob moves together. A take ends when you switch REC off or stop."] },
  { id: "live", grp: "EDIT", tab: "Live chord", how: "SEQ off, then ARP", shot: "fw/arp_live_chord", quiet: true,
    intro: "On a melodic track one key plays a whole chord, up to six notes. Each track keeps its own chord.",
    b: { ARP: "Opens the ARP page on its first bank, LIVE CHORD. Press again for STRUM, LIVE ARP, GATE+TAPER, then FOLLOW.", SEQ: "Must be off, so the keys play notes.",
         REC: "Records what you hear: the chord lands on its step with every one of its notes." },
    k: { ALGORITHM: ["TRACK", "Picks the track. Each track keeps its own chord."],
         KNOB1: ["CHORD", "Turn to pick the chord. A list opens: OFF, the chords IN KEY (they follow the project's scale), then TRIADS, 6 + 7, 9THS and 11 + 13."],
         KNOB2: ["NOTES", "How many of the chord's notes play, 1 to 6, counted from the root up. At 1 a key plays the root alone."],
         KNOB3: ["VOICING", "CLOSE (as stacked), SPREAD (every second note an octave up) or DROP (the second note from the top an octave down)."],
         KNOB4: ["INVERT", "-3 to +3. Each step up moves the lowest note up an octave. Each step down moves the highest note down."] },
    w: WN.map((n, i) => [n, i === 0 ? "One key plays its chord. The screen shows the notes on a keyboard, with their names." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["NOTES, VOICING and INVERT are dimmed while CHORD is OFF.",
            "The big chords are voiced the way they are usually played. IN KEY's 11TH leaves out the third where the two would clash, and 13TH leaves out the 11th. DOM11 has no third. MAJ13, DOM13 and MIN13 have no 11th.",
            "Every engine plays six notes at once, except STRINGS (4) and BASS (2). There the chord's last notes take over from its first. Turn NOTES down to keep the low ones.",
            "A KIT track ignores the chord. A MIDI track sends it out as MIDI notes."] },
  { id: "strum", grp: "EDIT", tab: "Strum", how: "ARP, then ARP again: the title says STRUM", shot: "fw/arp_strum", quiet: true,
    intro: "STRUM plays a chord's notes one after another, like a hand across strings. It belongs to the track: it works on every engine and on a MIDI track, on the chords you play and on the chords in your steps.",
    b: { ARP: "Press until the title says STRUM. Two presses more and the title says GATE+TAPER: TAPER is there, on KNOB2.",
         REC: "While recording, a turn of a STRUM knob is written to the steps it passes, like any sound knob." },
    k: { ALGORITHM: ["TRACK", "Picks the track. Each track keeps its own strum."],
         KNOB1: ["TIME", "How long the whole strum takes, 0 to 250 ms. At 0 the notes start together."],
         KNOB2: ["MODE", "UP (low note first), DOWN (high note first), ALT (up, then down, one chord each) or RANDOM (a new order every chord)."],
         KNOB3: ["SHAPE", "At 0 the notes are evenly spaced. Turn right and the gaps close up toward the end. Turn left and they open out."],
         KNOB4: ["HUMAN", "Small random differences in timing and loudness from note to note, 0 to 100 %."] },
    w: WN.map(n => [n, ""]), bl: BN.map(n => [n, ""]),
    notes: ["TAPER (the GATE+TAPER bank, KNOB2): turn left and each later note is softer. Turn right and the first notes are the soft ones.",
            "Hold a step and turn a STRUM knob: that step's chord gets its own strum.",
            "With TIME above 0, it also strums several keys pressed together and a chord coming in over MIDI. The first note sounds at once.",
            "A ratchet strums every hit. With MODE on ALT its hits go up, down, up, down.",
            "An arpeggio is not strummed: it already plays one note at a time.",
            "SHAPE is dimmed until TIME is above 0. MODE is dimmed until TIME or TAPER is set.",
            "Before 0.4.2 only STRINGS had a STRUM, among its own knobs. A project that used it keeps its strum: you now find it here."] },
  { id: "arp", grp: "EDIT", tab: "Live arp", how: "SEQ off, then ARP three times: the title says LIVE ARP", shot: "fw/arp_live", quiet: true,
    intro: "The arpeggio plays the notes you hold one after another, in time. With a CHORD set, one key is enough. Each track keeps its own arp.",
    b: { ARP: "Press until the title says LIVE ARP. One press more and the title says GATE+TAPER: GATE is there, on KNOB1.", SEQ: "Must be off, so the keys play notes.",
         REC: "Records the arpeggio note by note, as you hear it.",
         PLAY: "While the pattern plays, the arpeggio follows its timing and swing. Stopped, it runs at the tempo on its own." },
    k: { ALGORITHM: ["TRACK", "Picks the track. Each track keeps its own arp."],
         KNOB1: ["ARP", "OFF, ON (it plays while you hold keys) or LATCH (it keeps playing after you let go)."],
         KNOB2: ["MODE", "The order of the notes: UP, DOWN, UPDN, RAND, ORDER (as played), CONV (outside in), DIVG (middle out), PINKY (the top note between the others), THUMB (the bottom note between the others) or WALK (one note up or down at a time)."],
         KNOB3: ["RATE", "How fast it plays, 1/4 to 1/32, with triplets."],
         KNOB4: ["OCTAVES", "How many octaves it climbs, 1 to 4."] },
    w: WN.map((n, i) => [n, i === 0 ? "Hold keys: the arpeggio plays their notes. The screen shows the notes in the order they play." : ""]), bl: BN.map(n => [n, ""]),
    notes: ["GATE (the GATE+TAPER bank, KNOB1) is how long each note sounds, 5 % (short) to 100 % (legato).",
            "LATCH keeps the arpeggio running after you let go. The next keys you play replace its notes.",
            "MODE, RATE, OCTAVES and GATE are dimmed while ARP is OFF.",
            "A KIT track ignores the arp. A MIDI track sends it out as MIDI notes."] },
  { id: "mixer", grp: "MIX", tab: "Mixer", how: "Tap HOME (press and let go, touching nothing else)", shot: "fw/mixer",
    intro: "The MIXER shows all 12 tracks side by side, each with a level meter. It is the one place for a track's level, pan and sends. It opens from any page.",
    b: { HOME: "Tap it to open the MIXER; HOME lights up. Tap it again to go back to the page you came from. Any page's button leaves the MIXER too.",
         SAVE: "Hold SAVE and turn the selected track's knob to clear its locks.",
         REC: "With REC on while playing, a knob you turn is recorded as locks on its own track's notes." },
    k: { SELECT: ["ROW", "Picks the row the knobs set: LEVEL, PAN, DLY SEND (into the delay) or REV SEND (into the reverb). The FM-1 remembers the row."],
         ALGORITHM: ["TRACK", "Picks the track. The four knobs follow it: tracks 1-4, 5-8 or 9-12."],
         KNOB1: ["TRACK", "KNOB1-KNOB4 set the row's value for four tracks at once. The bottom of the screen names each knob's track: 1 KIT, 2 BAS, 3 KEY, 4 VA."],
         KNOB2: ["TRACK", ""], KNOB3: ["TRACK", ""], KNOB4: ["TRACK", ""] },
    notes: ["Each strip has the track's number in its colour: red while soloed, hollow while muted. K1 to K4 mark the four strips on the knobs; the selected track's is framed in white.",
            "To lock a value on steps, hold the steps and turn the selected track's knob. The other three knobs say LOCK, TRACK 2 ONLY: the steps on the keys belong to the selected track.",
            "A track that plays over MIDI has no strip, and its knob says MIDI.",
            "A kit's single sounds have their own LEVEL, PAN, DLY SEND and REV SEND on the SEL page's MIX bank.",
            "Before 0.3.11 these were VOL, PAN, SEND A and SEND B, on GLO's MIX bank and FX's SENDS bank. Both banks are gone."] },
  { id: "home", grp: "HOLD", tab: "Hold HOME", how: "Hold HOME, then press a key or turn a knob (hold HOME over 2 s to latch)", hold: ["HOME"], shot: "fw/home",
    intro: "While HOME is held, white keys 1-12 mute tracks 1-12, white keys 13-16 pick the pattern's bank, and the black keys are tools.",
    b: { HOME: "Hold it to open this layer. (A tap opens the MIXER instead.) Held over 2 s it latches open (LATCHED). A tap of HOME then closes it.", SAVE: "Opens the project picker.",
         "OCT-": "Opens the SOLO page: white keys 1-12 solo tracks 1-12. OCT+ goes back.",
         "OCT+": "Opens the kit's SOUNDS page, to mute and solo drum sounds.",
         SEQ: "Hold SEQ as well while you tap a mute: that tap uses the opposite MUTE AT timing." },
    k: { KNOB1: ["BPM", "Sets the tempo, 30 to 300 BPM."], KNOB2: ["SWING", "Sets the project's swing, 50 to 75."],
         KNOB3: ["LEN", "Sets the selected track's length, 1 to 64 steps. With SCOPE ALL, every track's."],
         KNOB4: ["RESET", "Sets when the selected track starts over at step 1: OFF, or every 1 to 128 steps. With SCOPE ALL, every track's."],
         PRESETS: ["PATTERN", "Picks the pattern, as always."] },
    w: nums(16, i => i < 12 ? ["MUTE " + (i + 1), i === 0 ? "A key that lights up is a track playing, a dim one is muted. A blinking key is a change waiting to land." : ""]
      : ["BANK " + "ABCD"[i - 12], i === 12 ? "White keys 13-16 pick the pattern's bank, A to D. The number stays: A5 becomes C5. While playing, the new pattern starts when the current one ends." : ""]),
    bl: [["TAP", "TAP sets the tempo as you tap it in time."], ["COPY", "COPY copies the held step, or else the 16 steps on show."],
         ["CP PAT", "CP PAT copies the whole pattern. Press it again straight away to duplicate: the copy goes into the next empty pattern, and that pattern is picked."],
         ["PASTE", "PASTE puts back what you copied: a step onto the held step, a page onto the page on show, a pattern over this one."],
         ["UNDO", "UNDO takes back the last edit, or the whole take you just recorded."], ["DOUBLE", "DOUBLE doubles the selected track, if it has 32 steps or fewer: twice the length, its steps repeated. With SCOPE ALL, every such track; the screen says how many."],
         ["CLEAR", "CLEAR clears the selected track's steps."], ["FILL", "FILL switches fill on or off, for steps with the FILL or !FILL condition."],
         ["CLR PAT", "CLR PAT clears every track's steps in this pattern; the sounds and the mix stay."],
         ["QUANT", "QUANT moves the selected track's notes toward the QUANT grid."],
         ["RESET", "RESET ALL: a clean start. Stop first. It asks RESET ALL?; press black 11 again to do it."]],
    notes: ["RESET ALL (black 11): stop first. While the pattern plays, the screen says STOP FIRST, TO RESET ALL and nothing changes. Stopped, it asks RESET ALL? BLACK 11 = YES. Press black 11 again to do it; press anything else, or let go of HOME, to take the question back.",
            "RESET ALL resets the pattern you are on, every mute and solo, and every track's engine, sound, MIXER strip, inserts and LFOs, with the delay, the reverb and the master effects. The tempo, the swing and the key are the pattern's too, so they go back to 120, 50 % and SCALE OFF. The other patterns keep their own steps and sounds, and the chain stays. UNDO does not bring the sounds back; nothing is saved until you press SAVE.",
            "The screen shows this layer a fifth of a second after HOME goes down, so a tap for the MIXER does not flash it. The keys and knobs are the layer's at once.",
            "Latch the layer: hold HOME for over 2 s, then let go. The screen says HOME, LATCHED, the title row shows LATCHED and HOME lights up at half brightness: the layer stays open with both hands free. It latches even if you pressed keys or turned knobs meanwhile.",
            "While latched, everything works as with HOME held: the keys, KNOB1 to KNOB4, OCT-, OCT+, SEQ and SAVE.",
            "Close the latch: tap HOME. The screen says HOME, CLOSED and the page you were on is back; that tap does not open the MIXER. Pressing SEL, ENV, LFO, EDIT, GLO, ARP or FX closes it as well, and the button then does its own job.",
            "TAP says the tempo your taps made. PASTE says what it put back: STEP, PAGE or PATTERN.",
            "Duplicate a pattern: hold HOME and press black 3 twice in a row. The first press says COPY PATTERN. The second puts the copy into the next empty pattern and picks it: the screen says A2 = COPY OF A1. While playing, the copy starts when the current pattern ends. Touch anything else between the two presses and the second press only copies again. With no empty pattern left the screen says NO EMPTY PATTERN and nothing changes.",
            "Turn PRESETS to an empty pattern and the screen says so: PATTERN A2, EMPTY.",
            "An empty pattern starts from the factory defaults, or from your own if you set them with the DEFAULTS pad on this page (see Your defaults).",
            "Every pattern has its own sounds: each track's engine and every one of its values, both kits, the MIXER, the inserts, the delay, the reverb, the master effects and the punch-in settings, with the tempo, the swing and the key. Turn PRESETS to an empty pattern: every track shows its default engine and the tempo reads 120. Turn PRESETS back: your sounds and your tempo are there again.",
            "Carry your sounds to a new pattern: hold HOME and press black 3 twice. The screen says A2 = COPY OF A1: the new pattern has the steps and the sounds of the one you came from. To keep only the sounds, hold HOME and press black 9 (CLR PAT): the steps go, the sounds stay.",
            "Copy a pattern over another: hold HOME and press black 3 (COPY PATTERN), turn PRESETS to the other pattern, hold HOME and press black 4 (PASTE). The screen says PASTE PATTERN: its steps and sounds are replaced. HOME and black 5 (UNDO) straight after brings back both.",
            "Change a sound in one pattern and the others keep theirs. Hold HOME and turn KNOB1 in A2 to change its tempo: A2 plays at the new tempo, A1 still at its own. While playing, a pattern you picked brings its sounds and its tempo on its first step, not before.",
            "OUT and CHAN (GLO's ENGINE bank) belong to the project, not to a pattern. One thing follows the pattern: a track that is a MIDI engine in one pattern and an instrument in another sends MIDI in the first and sounds in the second.",
            "A project saved by older firmware had one set of sounds. After it loads, every pattern that holds notes has that set, so the song plays as it did; its empty patterns start from the defaults. From then on each pattern's sounds are its own.",
            "MUTE AT (GLO's PERFORM bank, KNOB1) sets when a mute or solo lands: NOW, NEXT BAR or PATTERN. While stopped, every change is at once.",
            "Tap a blinking key again to cancel its change.",
            "MUTES (GLO's PERFORM bank, KNOB2) set to PATTERN gives each pattern its own mutes. The title then names the pattern playing: A1 MUTE 1-12. See Mutes per pattern.",
            "LEN, RESET and DOUBLE act on the selected track (its number is top left). GLO's SCOPE set to ALL makes them act on every track; the knobs then read ALL LEN and ALL RST."] },
  { id: "sounds", grp: "HOLD", tab: "Kit sounds", how: "Hold HOME, press OCT+", hold: ["HOME"], shot: "fw/sounds", quiet: true,
    intro: "Mute and solo the kit's drum sounds. OCT-, or letting go of HOME, goes back to the tracks.",
    b: { HOME: "Keep it held, or latched.", "OCT+": "Opens this page. On a 22-sound kit, press again for sounds 12-22.", "OCT-": "Goes back: to sounds 1-11, then to the tracks." },
    w: nums(16, i => i < 11 ? [KIT[i], i === 0 ? "White keys 1-11 solo a sound. Tap again to clear the solo." : ""] : null),
    bl: KIT.map((s, i) => [s, i === 0 ? "Black keys 1-11 mute a sound. A key that lights up is a sound playing, a dim one is muted." : ""]),
    notes: ["It shows the selected track's kit, or else the first KIT track's.", "A muted sound still plays from its key, so you can still edit and record it.",
            "With MUTES set to PATTERN (GLO's PERFORM bank), the sound mutes belong to the pattern that is playing, and the title names it: A1 TRACK 1. The solos belong to the project."] },
  { id: "sel", grp: "HOLD", tab: "Hold SEL", how: "Hold SEL, then turn PRESETS or press a white key", hold: ["SEL"], shot: "fw/browse",
    intro: "Hold SEL and press white key 1-12 to jump to that track. Hold SEL and turn PRESETS to browse: the kits on a KIT track, the engine list on other tracks, where turning only moves the cursor until you confirm.",
    b: { SEL: "Hold it to browse. With the engine list open, press SEL again to confirm.", SAVE: "On a KIT track, hold SEL and tap SAVE to name and save the kit.",
         "OCT+": "ROLL. On a KIT track with a sound effect selected (the FX models), hold SEL and press OCT+: the sound gets new random settings, and the screen says ROLL and its name.",
         "OCT-": "ROLL BACK. Hold SEL and press OCT-: the sound you had before the last ROLL is back. Press it again for the rolled one." },
    k: { PRESETS: ["BROWSE", "On a KIT track, each turn loads the next kit. Before the first kit is EDITED, your kit as it was when you started turning; before that, ENGINE..., the engine list. On other tracks, it moves the engine list's cursor."],
         KNOB1: ["PLACE", "When naming a kit: which letter to change."], KNOB2: ["LETTER", "When naming a kit: the letter (A-Z, 0-9, - or a space)."],
         KNOB3: ["SLOT", "When naming a kit: the user slot, 01 to 10. Tap SAVE to store it."] },
    w: nums(16, i => i < 12 ? ["TRACK " + (i + 1), i === 0 ? "With SEL held, white keys 1-12 pick tracks 1-12 and open the track's sound; the screen says TRACK 6, STRINGS. No step is set and no note plays. While the engine list is open, any white key confirms it instead." : ""] : null),
    notes: ["Turning another knob, pressing another button or waiting 8 s cancels the engine list. Nothing changes.", "The 9 factory kits come first, then your own.",
            "EDITED keeps your kit safe while you browse: turn back to it and the kit is as you left it. It is there for that browse only.",
            "Hold SEL for half a second without touching anything else: the screen lists what PRESETS, the white keys, SAVE and (on a sound effect) OCT+ and OCT- do while SEL is held, for the track you are on. Let go, or use one of them, and the list is gone.",
            "ROLL changes only the selected sound's own knobs. Its MODEL, LEVEL, PAN and sends stay. While the FM-1 is stopped you hear the new sound at once."] },
  { id: "fx", grp: "HOLD", tab: "Hold FX: page 1", how: "Hold FX, then hold white keys (hold FX over 2 s to latch)", hold: ["FX"], shot: "fw/punch_latched",
    intro: "Punch-ins are effects that play only while you hold their key. Holding FX turns the white keys into 16 of them. Hold FX for over 2 s and the layer stays open after you let go.",
    b: { FX: "Hold it for this layer. Held over 2 s it latches open (LATCHED). A tap of FX then closes it.", "OCT+": "Switches the keys to page 2.",
         HOME: "Closes a latched layer. HOME then works as always: tap it for the MIXER, hold it for its own layer.",
         SEL: "While latched: closes the layer and opens the SEL page. ENV, LFO, EDIT, GLO and ARP do the same for their pages.",
         REC: "With REC on while playing, the punch-ins you play are recorded into the pattern's step-FX lane (punch-ins placed on steps).",
         SEQ: "Touch a punch-in's key, then press SEQ to place it on steps." },
    k: { ALGORITHM: ["TARGET", "Where the punch-ins play, shown in large type: MASTER or one of tracks 1-12. From MASTER, the first click right is the track you are on."],
         KNOB1: ["CUTOFF", "The knobs set the values of the punch-in held or touched last. Here they are LOWPASS's three; a punch-in with fewer than four values leaves the last places empty."], KNOB2: ["RESO", ""], KNOB3: ["MIX", ""] },
    w: PUNCH1.map((p, i) => [p, i === 0 ? "Hold a key: its effect plays until you let go." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clears the pattern's step-FX lane."], null, null, null, null] },
  { id: "fx2", grp: "HOLD", tab: "Hold FX: page 2", how: "Hold FX, press OCT+", hold: ["FX"], shot: "fw/punch_page2", quiet: true,
    intro: "Sixteen more punch-ins: turntable moves, throws into the delay and reverb, a riser and kills. OCT- goes back to page 1.",
    b: { FX: "Hold it, or latch it.", "OCT-": "Goes back to page 1.", "OCT+": "Opens this page.", REC: "With REC on while playing, the punch-ins you play are recorded into the step-FX lane." },
    k: { ALGORITHM: ["TARGET", "Where the punch-ins play: MASTER or one of tracks 1-12."],
         KNOB1: ["RATE", "KNOB1-KNOB4 set the values of the punch-in held or touched last. Here they are SCRATCH's."], KNOB2: ["DEPTH", ""], KNOB3: ["STYLE", ""], KNOB4: ["MIX", ""] },
    w: PUNCH2.map((p, i) => [p, i === 0 ? "SCRATCH and BK SPIN (a backspin) work on what just played, so open the layer a moment before." : ""]),
    bl: [null, null, null, null, null, null, ["CLR SFX", "Clears the pattern's step-FX lane."], null, null, null, null] },
  { id: "lane", grp: "HOLD", tab: "Step FX", how: "FX held, touch a punch-in, then SEQ", hold: ["FX"], shot: "fw/punch",
    intro: "Place a punch-in on steps. The white keys become the steps of the step-FX lane for the punch-in you touched last.",
    b: { FX: "Keep it held, or latched.", SEQ: "Opens the lane, and SEQ lights up. Press again to go back to the punch-in keys.",
         "OCT-": "Shows the previous 16 steps.", "OCT+": "Shows the next 16 steps, up to 64.",
         HOME: "Once the layer is closed, HOME + black 5 (UNDO) takes the last lane edit back." },
    k: { KNOB1: ["VALUE", "Hold steps and turn to give those entries their own values."], KNOB2: ["VALUE", ""], KNOB3: ["VALUE", ""], KNOB4: ["VALUE", ""] },
    w: nums(16, i => ["STEP " + (i + 1), i === 0 ? "Tap to place the punch-in on a step, or to take it off." : i === 1 ? "Hold a step and tap a later one for one long entry over both." : ""]) },
  { id: "length", grp: "SONG", tab: "Length, reset + speed", how: "GLO: its first bank, TRACK (or hold HOME: KNOB3, KNOB4)", shot: "fw/glo_track",
    intro: "Each track has a LEN, a RESET and a SPEED. LEN is how many steps it plays before it goes round. RESET is when it starts over at step 1, counted in the pattern's steps from the start, whatever its length. SPEED is how fast its steps go by.",
    b: { GLO: "Opens the GLO page. TRACK is its first bank: if the title says something else, press GLO until it says TRACK.", HOME: "Hold it for the same LEN and RESET on KNOB3 and KNOB4." },
    k: { ALGORITHM: ["TRACK", "Picks the track to set."],
         KNOB1: ["LEN", "The track's length, 1 to 64 steps. The screen draws it as a bar."],
         KNOB2: ["RESET", "OFF, or 1 to 128: the track goes back to step 1 every that many steps. The screen draws it as a line across the bar."],
         KNOB3: ["SPEED", "Picks the track's speed from a list: 1/8x, 1/4x, 1/2x, 3/4x, 1x, 3/2x or 2x. At 2x its steps go by twice as fast. The screen shows it under the bar."],
         KNOB4: ["SCOPE", "TRACK: LEN, RESET, SPEED and DOUBLE act on the selected track. ALL: on every track at once."] },
    notes: ["RESET OFF: a 3-step track against a 16-step beat drifts. Its step 1 lands somewhere new every bar, and comes back in line after 3 bars.",
            "LEN 3, RESET 16: the track plays 1 2 3 1 2 3 1 2 3 1 2 3 1 2 3 1, then starts at 1 again with the next bar. The same figure, in line with every bar.",
            "LEN 16, RESET 6: only steps 1 to 6 play, over and over.",
            "RESET can be longer than LEN (up to 128 since 0.3.13): LEN 48, RESET 80 plays steps 1 to 48, then 1 to 32, then starts over. A phrase that comes round every 5 bars.",
            "Conditions count every start at step 1 as a new pass, a reset's too. FIRST plays on the pattern's first pass only.",
            "A new track plays at 1x: one step is a 16th note. At 2x a step is a 32nd note, at 1/2x an 8th note, at 3/2x a 16th-note triplet, at 3/4x a dotted 16th note.",
            "A step's length, its nudge (MICRO), its ratchets and its arp all go with the track's speed. Swing delays every second step of the track.",
            "The pattern ends when its longest track has played through. A 16-step track at 1/2x takes as long as 32 steps at 1x.",
            "The track's own swing is TRK SWING on GLO's GROOVE bank (KNOB2); GLB follows the project's.",
            "SCOPE is saved with the project. A new project starts on TRACK."] },
  { id: "feel", grp: "SONG", tab: "Swing feel + LOCK", how: "GLO until the title says TEMPO, then SELECT two clicks right: FEEL", shot: "fw/glo_feel",
    intro: "SWING sets how far the steps move; FEEL's TYPE sets the shape they move in. LOCK makes a track's chance play the same way every loop.",
    b: { GLO: "Opens the GLO page. Press it again until the title says TEMPO (the SONG section). FEEL is two clicks of SELECT right of it.",
         HOME: "Hold it and turn KNOB2 for the project's SWING: how much of the shape you hear." },
    k: { SELECT: ["BANK", "From TEMPO, two clicks right: FEEL. One click is GROOVE, with SWING and TRK SWING."],
         ALGORITHM: ["TRACK", "Picks the track whose TRK TYPE and LOCK the knobs set."],
         KNOB1: ["TYPE", "The project's swing shape: STRAIGHT, 16 SHUF, 8 SHUF, TRIPLET, LAZY or DRUNK."],
         KNOB2: ["TRK TYPE", "The track's own shape. GLB follows TYPE."],
         KNOB3: ["LOCK", "ON: the track's dice repeat every loop. OFF: they roll fresh."] },
    notes: ["Hold HOME and turn KNOB2 to SWING 62, then turn KNOB1 on FEEL. The same amount now swings in the new shape. At SWING 50 no shape moves anything.",
            "STRAIGHT delays every second 16th, as the swing always did. 16 SHUF rolls the 16ths, 8 SHUF swings the 8ths, TRIPLET pulls toward triplets, LAZY drags the snare and pushes the hats, DRUNK nudges every step a little, the same way every loop.",
            "The picture shows the selected track's steps where its shape puts them, and a lamp for each track with LOCK on.",
            "Turn KNOB3 LOCK to ON when a loop with PROB steps, a RAND or WALK arp or a HUMAN strum comes out right. That loop plays again every time round. OFF rolls fresh at once.",
            "With other tracks rolling dice too, a locked track repeats one fixed loop, which may differ from the one you heard.",
            "TYPE is dimmed while no track would hear it, TRK TYPE while the track's swing is 50.",
            "The shapes and LOCK are saved with each pattern's sounds. RESET ALL turns LOCK off.",
            "The live arp follows the shape. GATE's SWING and the QUANT grid of live record stay STRAIGHT."] },
  { id: "time", grp: "SONG", tab: "Key + time signature", how: "GLO until the title says TEMPO, then SELECT three clicks right: KEY+TIME", shot: "fw/glo_time_78",
    intro: "Each pattern has a time signature: how many beats make a bar. It sits beside the project's scale and root, on GLO's KEY+TIME bank.",
    b: { GLO: "Opens the GLO page. Press it again until the title says TEMPO (the SONG section).", HOME: "HOME + black 5 (UNDO) takes a change of BEATS or UNIT back, with the lengths it changed." },
    k: { SELECT: ["BANK", "From TEMPO, three clicks right: KEY+TIME."],
         KNOB1: ["SCALE", "The project's scale, or OFF."], KNOB2: ["ROOT", "The scale's root note."],
         KNOB3: ["BEATS", "Sets the beats in a bar, 1 to 16."],
         KNOB4: ["UNIT", "Sets the note that counts as one beat: 4, 8 or 16."] },
    notes: ["A pattern starts in 4/4: 4 beats of 4 steps, a bar of 16 steps. In 3/4 a bar is 12 steps. In 7/8 it is 14 steps, with a beat every 2 steps.",
            "When you change BEATS or UNIT, a track whose LEN was a whole number of bars keeps that many bars: from 4/4 to 3/4, LEN 16 becomes 12 and LEN 32 becomes 24. Any other LEN stays. Steps past the new length keep what you put on them.",
            "The click, the count-in and MUTE AT NEXT BAR follow the bar. So do the rates named in bars: an LFO's 1 BAR, the delay's 1 BAR, a punch-in's 1 BAR.",
            "The step strip marks every beat with a brighter line, and the start of a bar with a taller one. A page still shows 16 steps.",
            "An empty pattern takes the time signature of the pattern you came from. It is saved with the pattern once the pattern has steps."] },
  { id: "mutes", grp: "SONG", tab: "Mutes per pattern", how: "GLO until the title says TEMPO, then SELECT five clicks right: PERFORM", shot: "fw/glo_mute_pat",
    intro: "MUTES sets whose the mutes are. PROJECT keeps one set of mutes for the whole project. PATTERN gives each pattern its own.",
    b: { GLO: "Opens the GLO page. Press it again until the title says TEMPO (the SONG section). PERFORM is five clicks of SELECT right of it.",
         HOME: "Hold it and tap white keys 1-12 to mute tracks, as always. With MUTES on PATTERN the title names the pattern playing: A1 MUTE 1-12." },
    k: { KNOB1: ["MUTE AT", "Sets when a mute or solo lands: NOW, NEXT BAR or PATTERN."],
         KNOB2: ["MUTES", "PROJECT: one set of mutes for every pattern. PATTERN: each pattern has its own."],
         SELECT: ["BANK", "From TEMPO, five clicks right: PERFORM."],
         PRESETS: ["PATTERN", "Picks the pattern. On PATTERN, its own mutes come with it."] },
    notes: ["On PATTERN, each pattern remembers which tracks are muted and which sounds of a kit are muted. Solos always belong to the project.",
            "Mute as usual. A tap changes the pattern that is playing, and only that one.",
            "When another pattern takes over, its mutes start with its first step. A chain does the same at each entry.",
            "A mute still waiting for NEXT BAR or PATTERN when the next pattern takes over lands on that pattern, and stays with it.",
            "An empty pattern starts with nothing muted. A pattern with no steps does not keep its mutes when you leave it.",
            "CP PAT and PASTE copy a pattern with its mutes. CLR PAT clears them. UNDO right after brings them back.",
            "Turn MUTES to PATTERN and the mutes that are on become the playing pattern's. Turn it back to PROJECT and the mutes that are on stay, for every pattern. Each pattern's own mutes are kept for the next time you choose PATTERN.",
            "The screen shows MUTE AT and MUTES as boxes, the choice in use filled.",
            "MUTES is saved with the project. A new project, and every project from before 0.3.9, starts on PROJECT."] },
  { id: "follow", grp: "SONG", tab: "Chord follow", how: "GLO until the title says TEMPO, then SELECT four clicks right: COND. The track's FOLLOW is on ARP's fifth bank", shot: "fw/glo_cond",
    intro: "A melodic track can play in another track's chords, or in the pattern's own chord progression, COND. Its notes stay as you wrote them; they move as they play.",
    b: { GLO: "Opens the GLO page. Press it again until the title says TEMPO (the SONG section). COND is four clicks of SELECT right of it.",
         ARP: "Press until the title says FOLLOW (the fifth bank): FOLLOW on KNOB1, FIT on KNOB2, for the track on show.",
         HOME: "HOME + black 5 (UNDO) takes back the COND changes since your last button press." },
    k: { SELECT: ["BANK", "From TEMPO, four clicks right: COND."],
         KNOB1: ["CHORD", "Picks which chord of the progression the other knobs set. One past the last is NEW: a free place."],
         KNOB2: ["ROOT", "The chord's root, C to B. On NEW, turn right to add a chord. Turn left past C to remove the chord."],
         KNOB3: ["TYPE", "The chord's type, from the same list as the live chord. IN KEY types follow the project's scale."],
         KNOB4: ["LEN", "How long the chord lasts: 4 to 64 steps, in fours. A new chord lasts 16."] },
    notes: ["On the ARP page's FOLLOW bank, FOLLOW picks what the track follows: OFF, one of tracks 1-12, or COND. It skips the track itself and KIT tracks.",
            "The follower moves its notes so that the root of its first step moves with the leader's chord root, the shortest way. With FIT on TONES, each note then goes to the nearest note of that chord.",
            "A leading track leads with the notes of the last step it played, and keeps that chord while it rests.",
            "The progression loops on its own length, from the pattern's first step. It can be longer or shorter than the pattern. With no chords, COND is off.",
            "Turn FOLLOW to OFF and the track plays its notes as written again.",
            "What you hear is what goes out: MIDI tracks send the moved notes, and the export's stems and MIDI file have them too."] },
  { id: "chain", grp: "SONG", tab: "Chain", how: "Press GLO until the title says CHAIN", shot: "fw/chain",
    intro: "A chain plays patterns in a row, to make a song. It holds up to 16 entries and is saved with the project.",
    b: { GLO: "Opens the GLO page. Press it again until the title says CHAIN: each press goes to GLO's next section (TRACK, TEMPO, MASTER 1, CHAIN, DEVICE).", PLAY: "With CHAIN ON, starts the chain at its first entry. It repeats from the top." },
    k: { PRESETS: ["PATTERN", "Picks a pattern. Turn KNOB2 right to add it to the end."], KNOB1: ["CHAIN", "ON: PLAY runs the chain. OFF: PLAY plays the pattern on PRESETS."],
         KNOB2: ["LENGTH", "One click right adds the pattern on PRESETS. One click left removes the last entry."],
         KNOB3: ["ENTRY", "Picks an entry to change. Dim while the chain is empty."], KNOB4: ["PATTERN", "Changes the selected entry's pattern."] },
    notes: ["While the chain plays, PRESETS picks the next pattern and the chain carries on from it.",
            "A pattern that is not in the chain stops it moving on, and the screen says CHAIN PAUSED. Pick one that is in it to carry on."] },
  { id: "save", grp: "SONG", tab: "Save", how: "Tap SAVE. Nothing saves by itself.", shot: "fw/project",
    intro: "SAVE lights up for unsaved changes. A slow blink means SAVES AT STOP. A fast blink means SAVE will commit a generator preview. Look for SAVED PROJECT and your slot number before switching off.",
    b: { SAVE: "Tap to save the project to its slot. Tap again during a slow blink to cancel the queued save. In the picker, tap to carry out the action.", HOME: "Hold HOME and tap SAVE to open the project picker, with SAVE chosen.",
         PLAY: "Stop to run a queued save. Check for REPLACE SLOT? before switching off." },
    k: { PRESETS: ["SLOT", "Also picks the slot."], KNOB1: ["SLOT", "Picks the slot, 01 to 04."], KNOB2: ["DO", "Picks the action: LOAD, SAVE, NEW or CLEAR."], KNOB3: ["MOVE", "On SAVE, pick a character position."], KNOB4: ["LETTER", "Change the character."] },
    notes: ["REPLACE SLOT? means the contents of the selected slot are protected. Check the number. Tap [SAVE] again to replace them or [HOME] to cancel.",
            "CLEAR asks first. Confirming with [SAVE] erases that slot. On NOW it also clears the project you are playing.",
            "LOAD and NEW ask first when you have unsaved changes: the screen says UNSAVED, and the list says UNSAVED CHANGES WILL BE LOST. Tap [SAVE] again to go on, anything else to take the question back.",
            "In the picker while playing, the screen says STOP FIRST and the list stays open: stop, then tap [SAVE] again.",
            "NEW starts an empty project. The slot's saved copy stays until you SAVE.", "A page button or HOME leaves the picker. The keys do nothing while it is open.",
            "Hold SAVE for half a second without touching anything else: the screen lists what a knob does while SAVE is held (it clears a lock) and what letting go does (it saves the project). Turn a knob and nothing is saved when you let go.",
            "Naming a kit while the pattern plays: tap [SAVE] and the screen says STOP FIRST, TO SAVE. The name stays on the screen: stop, then tap [SAVE] again."] },
];

/* ------------------------------------------------------------------ SCREEN: the pages */
const PAGECARDS = [
  ["fw/sound", "SEL: SOUND", "The track's sound. Engines with a picture show their instrument, moving as it plays.", "BANKS 1-4 · TUNE",
   "The SEL page on the BASS track: a bass guitar, with STYLE, OCT, DECAY and BRIGHT on the knobs"],
  ["fw/kit", "SEL ON A KIT", "The 11 sound pads, the selected drum, and the curves its knobs make. The bank's name stands beside the dots.", "DRUM 1-4 · DRUM 5-8 | MIX | KIT",
   "The SEL page on a KIT track: a row of 11 pads, the kick drum, and its decay and pitch curves"],
  ["fw/kit_drum912", "SEL ON A KIT: DRUM 9-12", "Select a sound effect (the FX models) and turn SELECT to the third bank. The title says DRUM 9-12 and a fifth dot appears: four more knobs for that sound. Other drums have no such bank.", "DRUM 1-4 · DRUM 5-8 · DRUM 9-12 | MIX | KIT",
   "The SEL page on a KIT track with an ARCADE selected, on its DRUM 9-12 bank: JUMP, J TIME, SWEEP and CRUSH on the knobs"],
  ["fw/env_amp", "ENV", "The filter's curve, then the two envelopes. The dot shows where the last note is. AMP ENV's REL is the release on every engine: how long a note rings after you let go. On the struck and plucked ones (BASS, KEYS, PIANO, MALLETS and plucked STRINGS) REL is the damper, and SUS is dimmed: their notes fade by themselves. A track that plays over MIDI has only FILTER's and AMP ENV's first banks: their CUTOFF, RESO, ATK, DEC and REL locks go out as CC.", "FILTER | F ENV | AMP ENV | PITCH ENV",
   "The ENV page on BASS, its AMP ENV bank: the amp envelope under the filter's, ATK DEC SUS REL on the knobs, SUS dimmed"],
  ["fw/env_pitch", "ENV: PITCH ENV", "Press ENV until the title says PITCH ENV. Turn KNOB1 (AMOUNT) to +12 and play a key: the note starts an octave up and falls onto its pitch. KNOB3 (DECAY) sets how long the fall takes, KNOB4 (CURVE) how it bends, KNOB2 (ATTACK) makes the pitch travel to AMOUNT first. At AMOUNT 0 it is off. Melodic tracks only: a KIT and a track that plays over MIDI have no such bank.", "AMOUNT · ATTACK · DECAY · CURVE",
   "The ENV page on its PITCH ENV bank: a line for the note's pitch, a curve rising above it and falling back, AMOUNT ATTACK DECAY CURVE on the knobs"],
  ["fw/lfo", "LFO", "The LFO's shape at its depth, and what it moves. The dot shows where it is now.", "LFO 1 | LFO 2 | LFO 3",
   "The LFO page: LFO 1, a sine wave moving CUTOFF"],
  ["fw/fx", "FX", "The track's two insert effects, then the shared delay and reverb.", "INSERT 1 | INSERT 2 | DELAY | REVERB",
   "The FX page: two empty insert slots, the delay and the reverb"],
  ["fw/mixer", "MIXER", "Tap HOME. All 12 tracks with their meters; SELECT picks the row, the four knobs set it for four tracks.", "LEVEL · PAN · DLY SEND · REV SEND",
   "The MIXER on its LEVEL row: twelve strips with meters, tracks 1-4 on the knobs, track 2 selected"],
  ["fw/glo_tempo", "GLO", "Settings in five sections; every bank draws its own values. Press GLO again for the next section.",
   "TRACK · ENGINE · LO-FI | TEMPO · GROOVE · FEEL · KEY+TIME · COND · PERFORM · MIDI | MASTER 1 · MASTER 2 · EQ · COMP · COMP + LIMIT | CHAIN | DEVICE",
   "GLO's TEMPO bank: the bar's four beats as the click plays them, CLICK REC ONLY, BPM 120, COUNT-IN 1 BAR"],
  ["fw/edit_ratchet", "EDIT", "The selected step on a time line: its note, its hits, its length and its nudge.", "NOTE VEL NOTE LEN MICRO · PROB COND RATCH RAMP · ACCENT SLIDE · GEN 1 RHYTHM · GEN 2 MOVE · GEN 3 NOTES or HATS",
   "The EDIT page: step 01, the note C2, with three ratchets, each quieter than the last"],
  ["fw/arp_live_arp", "ARP", "The live chord on a keyboard, and the arpeggio's notes in the order they play.", "LIVE CHORD · STRUM · LIVE ARP · GATE+TAPER · FOLLOW",
   "The ARP page on LIVE ARP: a keyboard waiting for a key, ARP MODE RATE OCTAVES on the knobs"],
  ["fw/glo_track", "GLO: TRACK BANK", "Each track's LEN as a bar, its RESET as a line across it, its SPEED under it.", "LEN · RESET · SPEED · SCOPE",
   "GLO's TRACK bank: track 3 at LEN 3 with RESET 16, track 5 at LEN 32 with RESET 12, the others at 16, every track at 1x"],
  ["fw/glo_engine", "GLO: ENGINE BANK", "Each track's engine and where it plays: inside (INT) or over MIDI, with its channel.", "ENGINE · OUT · CHAN · BEND RNG",
   "GLO's ENGINE bank: tracks 5-12 with their engines, tracks 8 and 12 on MIDI channels 8 and 12, CHAN and BEND RNG dim on a track that plays inside"],
  ["fw/glo_groove", "GLO: GROOVE BANK", "The swing, and the grid live recording snaps to.", "SWING · TRK SWING · QUANT · STRENGTH",
   "GLO's GROOVE bank: 16 steps, GRID 1/16, SWING 50, the track's swing on GLB"],
  ["fw/glo_feel", "GLO: FEEL BANK", "The selected track's steps where its swing shape puts them, and each track's LOCK lamp.", "TYPE · TRK TYPE · LOCK",
   "GLO's FEEL bank: TYPE LAZY, the track's own 8 SHUF, LOCK on, the steps pushed off their grid, tracks 2 and 4 with their LOCK lamps lit"],
  ["fw/glo_time_78", "GLO: KEY+TIME BANK", "The scale on an octave of keys, the beats of a bar, and the bar's length in steps.", "SCALE · ROOT · BEATS · UNIT",
   "GLO's KEY+TIME bank: the root C, the pattern in 7/8, a bar of 14 steps"],
  ["fw/glo_cond", "GLO: COND BANK", "The pattern's chord progression in 16 places, the chord on the knobs framed, and how long the progression loops.", "CHORD · ROOT · TYPE · LEN",
   "GLO's COND bank: three chords C, F and G, the second framed, F MAJ7 for 16 steps, a loop of 40 steps"],
  ["fw/glo_perform", "GLO: PERFORM BANK", "When a mute lands, whose the mutes are, and how the keys play.", "MUTE AT · MUTES · KEY VEL · KEYS",
   "GLO's PERFORM bank: MUTE AT NEXT BAR, MUTES PROJECT, KEY VEL 73, KEYS PIANO"],
  ["fw/glo_midi", "GLO: MIDI BANK", "The clock in and out, the sync trim, and program change.", "CLOCK · CLK OUT · CLK OFS · PRG CHG",
   "GLO's MIDI bank: CLOCK INT, CLK OUT ON, CLK OFS 0 ms, PRG CHG BOTH"],
  ["fw/chain", "GLO: CHAIN BANK", "The song's chain of patterns. While it plays, the playing entry lights up.", "CHAIN · LENGTH · ENTRY · PATTERN",
   "GLO's CHAIN bank: CHAIN ON, entries A1 A2 A2 A4, entry 3 selected"],
  ["fw/glo_device", "GLO: DEVICE BANK", "The CPU setting and device diagnostics apply across projects.", "CPU MODE",
   "GLO's DEVICE bank: CPU MODE LOW LAT, the sound leaves at once"],
  ["fw/home", "HOME", "Shown while HOME is held: the mute keys, the pattern's bank A to D, and the names of the tools.", "BPM · SWING · LEN · RESET",
   "HOME held: mute keys 1-12, bank keys A to D, and the black keys' tool names"],
  ["fw/punch_page2", "PUNCH-IN", "Shown while FX is held: the 16 punch-in effects of the white keys by name, on two pages, and where they play.", "KNOB1-KNOB4: THE PUNCH-IN'S VALUES",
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
            [["LEVEL", "the sound's level"], ["PAN", "left to right"], ["DLY SEND", "to the delay"], ["REV SEND", "to the reverb"]],
            [["MODEL", "71 drum models"], ["PITCH", "the whole kit"], ["FINE", "the whole kit"], ["SIZE", "11 or 22 sounds"]]],
    bn: ["DRUM 1-4", "DRUM 5-8", "MIX", "KIT"],
    tips: ["The first two banks hold the eight knobs of the selected sound's model; KICK's are shown here. Nearly every model starts with TUNE and DECAY.",
           "A sound effect (the FX models) has up to twelve knobs: turn SELECT one bank further and the title says DRUM 9-12.",
           "Press SEL again to jump from the DRUM banks to MIX, then to KIT. The bank's name stands beside the dots.",
           "MODEL is chosen by ear: turn it and a list opens; the drum under the cursor is the one you hear. Press SEL or a white key to keep it. Anything else, or 8 s, puts the old drum back with its knobs as they were.",
           "SIZE 22 gives the kit 22 sounds and takes both kit slots, so no other KIT track fits.",
           "A closed hi-hat cuts off a ringing open hi-hat in the same kit.",
           "A project holds at most two KIT tracks."] },
  { id: "bass", nm: "BASS", grp: "BASS", voices: "2", cpu: "5.7", img: ["fw/sound", "The SOUND page on BASS: the bass guitar, plucked where PLUCK says"],
    what: "A modelled electric bass, played with the fingers or a pick, or slapped.",
    banks: [[["STYLE", "FINGER PICK SLAP"], ["OCT", "-2 to +2 octaves"], ["DECAY", "0.3 to 12 s"], ["BRIGHT", "dark to bright"]],
            [["PLUCK", "bridge to mid-string"], ["PICKUP", "neck to bridge"], ["TONE", "pickup tone"], ["MUTE", "palm mute"]],
            [["NOISE", "fret noise"], ["GLIDE", "slide, 0-250 ms"], ["BODY", "hollow wooden body"], ["VELO", "harder is brighter"]]],
    tips: ["With GLIDE above 0, a note played while another is held slides to its pitch.",
           "MUTE up gives short, thumpy notes.",
           "How long a note rings after you let go is REL on the ENV page."] },
  { id: "sub", nm: "SUB", grp: "BASS", voices: "1 (POLY 6)", cpu: "4.2", img: ["fw/sel_sub", "The SEL page on SUB: its picture and its first four values"],
    what: "A clean, tuned sub bass with a pitch drop, an attack click and glide.",
    banks: [[["MODE", "LEGATO RETRIG POLY"], ["OCT", "-2 to +2 octaves"], ["WAVE", "sine to square"], ["HARM", "2nd, 3rd harmonics"]],
            [["DROP", "0-24 semitones"], ["D TIME", "drop time"], ["GLIDE", "0-500 ms"], ["CLICK", "attack click"]],
            [["C TONE", "click pitch"], ["DRIVE", "clean at 0"], ["TONE", "low-pass"], ["VELO", "velocity to click"]]],
    tips: ["LEGATO plays one note at a time: hold a note into the next and it slides over GLIDE.",
           "RETRIG strikes every note again, gliding from the last pitch.",
           "POLY plays chords of up to 6 notes.",
           "HARM adds harmonics so the bass is heard on small speakers."] },
  { id: "acid", nm: "ACID", grp: "BASS", voices: "1 (POLY 6)", cpu: "~13", img: ["fw/pic_acid", "The SEL page on ACID: the wave on the left, the filter's curve on the right, lit by the notes"],
    what: "A squelchy mono bass synth: a saw or square into a resonant filter that an envelope sweeps open.",
    banks: [[["WAVE", "SAW SQR"], ["CUTOFF", "60 Hz-6 kHz"], ["RES", "squelch; sings at the top"], ["ENVMOD", "sweep depth"]],
            [["DECAY", "sweep length"], ["ACCENT", "what an accent does"], ["DRIVE", "clean at 0"], ["GLIDE", "0-500 ms"]],
            [["MODE", "LEGATO RETRIG POLY"]]],
    tips: ["Give steps ACCENT and SLIDE on the EDIT page's ACCENT+SLIDE bank. Accents in a row sweep higher each time.",
           "A SLIDE step glides into the next note without a new attack.",
           "DECAY sets the filter sweep only. The note's release is the AMP ENV REL."] },
  { id: "piano", nm: "PIANO", grp: "KEYS", voices: "6", cpu: "~5.7", img: ["fw/pic_piano", "The SEL page on PIANO: its picture and its first four values"],
    what: "A modelled upright piano with felt over the hammers: soft and close, for lo-fi chords.",
    banks: [[["FELT", "darker, rounder"], ["TONE", "dark to open"], ["DECAY", "ring length"], ["STRIKE", "hammer: bright to hollow"]],
            [["AGE", "detune, beating"], ["HAMMER", "action knock"], ["PEDAL", "damper thud"], ["VEL", "velocity to tone"]],
            [["OCT", "-2 to +2 octaves"]]],
    tips: ["HAMMER and PEDAL are silent at 0.",
           "The top keys have no dampers, so they ring on after you let go.",
           "How long a note rings after you let go is REL on the ENV page. A track switched to PIANO starts at 517 ms, so the damper and PEDAL can be heard."] },
  { id: "keys", nm: "KEYS", grp: "KEYS", voices: "6", cpu: "4.6",
    what: "Four modelled keyboards: a tine electric piano, a reed electric piano, a clav and toy metal bars.",
    banks: [[["MODEL", "TINE REED CLAV TOY"], ["TONE", "mellow to bright"], ["BARK", "growl"], ["HAMMER", "strike hardness"]],
            [["BELL", "bell ping"], ["DECAY", "ring length"], ["RING", "bell ring length"], ["TREM", "tremolo depth"]],
            [["T RATE", "tremolo speed"], ["KEYTRK", "brightness by key"], ["VEL", "velocity to tone"], ["OCT", "-2 to +2 octaves"]]],
    tips: ["BARK is the growl a hard hit adds.",
           "On CLAV, TONE blends its two pickups and BELL sets the snap.",
           "How long a note rings after you let go is REL on the ENV page."] },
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
            [["SPREAD", "overtones in or out"], ["RESON", "resonator"], ["TREM", "motor tremolo"], ["T RATE", "tremolo speed"]],
            [["VEL", "velocity to hardness"], ["OCT", "-2 to +2 octaves"]]],
    tips: ["On CHIMES and BELL, RESON sets the low hum and HARD the brightness of the strike.",
           "How long a note rings after you let go is REL on the ENV page.",
           "With ENSEMBLE, the lightest engine on the CPU."] },
  { id: "va", nm: "VA", grp: "SYNTH", voices: "6", cpu: "7.2",
    what: "A two-oscillator analog-style synth for leads, basses and stabs.",
    banks: [[["WAVE 1", "SAW PULSE TRI SINE"], ["WAVE 2", "SAW PULSE TRI SINE"], ["MIX", "osc 1 to osc 2"], ["DETUNE", "osc 2 detune"]],
            [["OCT 2", "osc 2, -2 to +2"], ["SEMI 2", "osc 2, -12 to +12"], ["SHAPE", "reshapes the waves"], ["SUB", "sub level"]],
            [["NOISE", "noise level"], ["SYNC", "OFF ON"], ["SUB OC", "-1 OCT or -2 OCT"], ["OCT", "-3 to +3 octaves"]],
            [["FINE", "-1 to +1 semitone"], ["GLIDE", "0 to 1 s"], ["G MODE", "LEGATO RETRIG"]]],
    tips: ["At GLIDE 0 it plays chords of up to 6 notes. Above 0 it plays one note at a time and slides to each new one.",
           "G MODE LEGATO slides only when you hold one note into the next; RETRIG slides every note and restarts its envelope.",
           "For a sync lead, turn SYNC on and raise SEMI 2."] },
  { id: "fm2", nm: "FM2", grp: "SYNTH", voices: "6", cpu: "3.7",
    what: "A two-operator FM synth for bells, plucks and glassy keys.",
    banks: [[["C RAT", "carrier, 0.5-12"], ["M RAT", "modulator, 0.25-16"], ["M FINE", "detunes the ratio"], ["INDEX", "FM amount"]],
            [["ENV", "envelope to index"], ["E ATK", "index attack"], ["E DEC", "index decay"], ["E SUS", "index sustain"]],
            [["FEEDBK", "modulator feedback"], ["M WAVE", "SINE HALF ABS"], ["OCT", "-3 to +3 octaves"], ["FINE", "-1 to +1 semitone"]],
            [["VEL", "velocity to index"], ["KEY", "index across keys"]]],
    tips: ["Move M FINE off 0 for bells and metal.",
           "For a pluck, keep E DEC short and raise ENV."] },
  { id: "horn", nm: "HORN", grp: "SYNTH", voices: "6", cpu: "~11", img: ["fw/pic_horn", "The SEL page on HORN: three horns, one for each reed, their mouths lit by the notes held"],
    what: "A horn section as a synth: one to three reedy voices through a horn's body, for stabs, chords and leads.",
    banks: [[["SPREAD", "unison to a chord"], ["BRIGHT", "dark to bright"], ["REED", "smooth to nasal"], ["VOICES", "1 to 3 reeds"]],
            [["BLOOM", "swells up to pitch"], ["DROOP", "sags at key up"], ["BODY", "the horn's honk"], ["DETUNE", "beating"]]],
    tips: ["Turn SPREAD up and each key plays a chord: a second reed up to a fifth above the note and a third up to a fourth below.",
           "Turn DROOP up and lengthen REL on the ENV page: the note sags in pitch and darkens as it fades.",
           "Three reeds is the most CPU; set VOICES to 1 for a single thin voice.",
           "For a real air horn blast, use the AIRHORN drum model on a KIT track instead."] },
  { id: "strings", nm: "STRINGS", grp: "ORCH", voices: "4", cpu: "9.0", img: ["fw/pic_bowed", "The SEL page on STRINGS: its picture and its first four values"],
    what: "Modelled strings, bowed or plucked: a bowed section, pizzicato, nylon and steel guitars, a clean electric guitar, harp and koto.",
    banks: [[["MODE", "7 instruments"], ["OCT", "-2 to +2 octaves"], ["SIZE", "body size"], ["ONSET", "bow or pluck attack"]],
            [["BRIGHT", "bow pressure"], ["POS", "where it is played"], ["VIB", "vibrato depth"], ["V RATE", "vibrato speed"]],
            [["V DLY", "vibrato delay"], ["ENSEM", "solo to section"], ["NOISE", "bow or finger noise"], ["DECAY", "ring length"]]],
    tips: ["To strum a chord, press ARP twice: STRUM is the track's own setting there, for every engine.",
           "STRINGS plays four notes at once. On a bigger chord, turn NOTES down (ARP, KNOB2) to pick the four.",
           "HARP rings on after you let go. On every plucked MODE, REL on the ENV page sets how long."] },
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
  { id: "flute", nm: "FLUTE", grp: "ORCH", voices: "1 (POLY 6)", cpu: "4.6", img: ["fw/sel_flute", "The SEL page on FLUTE: its picture and its first four values"],
    what: "A modelled flute family: flute, alto flute, pan pipe, recorder and whistle.",
    banks: [[["MODEL", "5 instruments"], ["OCT", "-2 to +2 octaves"], ["MODE", "LEGATO POLY"], ["BREATH", "air in the tone"]],
            [["TONE", "dark to bright"], ["OVERBL", "toward the octave"], ["CHIFF", "attack spit"], ["VIB", "vibrato depth"]],
            [["V RATE", "vibrato speed"], ["V DLY", "vibrato delay"], ["SLUR", "slur time"]]],
    tips: ["In LEGATO it plays one note at a time: hold a note into the next and it slurs over SLUR.",
           "POLY plays up to 6 notes."] },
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
           "On the TUNE bank, PITCH transposes in whole semitones; the rest goes out as pitch bend over BEND RNG (GLO's ENGINE bank, KNOB4).",
           "In a new project, tracks 8 and 12 are MIDI tracks."] },
];
const EGROUPS = ["DRUMS", "BASS", "KEYS", "SYNTH", "ORCH", "OTHER"];
const DEFAULT_TRACKS = ["KIT", "BASS", "KEYS", "VA", "FM2", "STRINGS", "BRASS", "MIDI", "ORGAN", "MALLETS", "TEXTURE", "MIDI"];

/* ------------------------------------------------------------------ DRUM KIT, by component
 * KIT_KEYS: a new kit's sound on each black key (engines/engine.c KIT_DEFAULT_MODELS). DMODELS: the 71 drum models in
 * the MODEL picker's order (by family), each on its own: name, family, a picture (its kind's capture, or its family's),
 * what it is, and its knobs (eight; an FX model's ten to twelve) [name as on the screen, what it does on this model, range as the screen shows it
 * (plain-number knobs with their real range after)]: generated from the parameter tables (engines/kit_tables.c,
 * kit_analog.c, kit_fm.c, kit_modal.c, kit_fx.c, through params_format) and their comments.
 * FKITS: the factory kits (store/factory.c), in the order PRESETS browses them. */
const KIT_KEYS = ["KICK", "SNARE", "CLAP", "C HAT", "O HAT", "LO TOM", "MD TOM", "HI TOM", "RIM", "COWBEL", "SHAKER"];
const DMODELS = [
  { n: "KICK", fam: "CLASSIC", pic: ["fw/pic_kit_kick", "The KIT page with a kick selected: its instrument struck, and its curves"],
    what: "A kick drum: a sine that sweeps down in pitch, with a beater click.",
    knobs: [
      ["TUNE", "The kick's pitch.", "28 Hz to 120 Hz"],
      ["DECAY", "How long the kick rings.", "40 ms to 4 s"],
      ["PITCH", "How far above TUNE the hit starts; it sweeps down to TUNE.", "0 to +48 semitones"],
      ["PTIME", "How fast that sweep falls.", "2 ms to 300 ms"],
      ["CLICK", "The level of the beater's click at the start.", "0-100 %"],
      ["TONE", "The click's brightness (a low-pass, 500 Hz to 14 kHz).", "0-100 %"],
      ["PUNCH", "Holds the kick at full level for up to 150 ms before it decays.", "0-100 %"],
      ["KNOCK", "A second harmonic that rides the sweep: the knock in the mids.", "0-100 %"]] },
  { n: "SNARE", fam: "CLASSIC", pic: ["fw/pic_kit_snare", "The KIT page with a snare selected: its instrument struck, and its curves"],
    what: "A snare drum: a tuned shell under noisy wires.",
    knobs: [
      ["TUNE", "The snare's pitch.", "110 Hz to 420 Hz"],
      ["DECAY", "How long the wires ring.", "50 ms to 1.5 s"],
      ["BODY", "The shell against the wires: up for more drum, down for more rattle.", "0-100 %"],
      ["SNAP", "The wires' high-pass (300 Hz to 5 kHz): up for a thinner, snappier rattle.", "0-100 %"],
      ["TONE", "The wires' low-pass (1.5 to 14 kHz): up for brighter wires.", "0-100 %"],
      ["BDECAY", "How long the shell (body) rings.", "30 ms to 900 ms"],
      ["PITCH", "How far the shell's pitch drops at the hit.", "0-100 % (0 to +24 semitones)"],
      ["CRACK", "Boosts the attack: a harder crack.", "0-100 %"]] },
  { n: "CLAP", fam: "CLASSIC", pic: ["fw/pic_kit_clap", "The KIT page with a clap selected: its instrument struck, and its curves"],
    what: "A hand clap: a few quick bursts of noise and a short tail.",
    knobs: [
      ["TUNE", "The centre of the clap's band: lower is fuller, higher is thinner.", "500 Hz to 3.5 kHz"],
      ["DECAY", "How long the clap's tail lasts.", "40 ms to 2 s"],
      ["SPREAD", "The gap between the bursts.", "3 ms to 30 ms"],
      ["COUNT", "How many bursts: 1 is a single slap, 6 a loose group.", "1 to 6"],
      ["RES", "How narrow the band is: higher is more pitched.", "0-100 %"],
      ["TAIL", "The level of the tail after the bursts.", "0-100 %"],
      ["SNAP", "Unfiltered top end in the bursts.", "0-100 %"],
      ["BURST", "Each burst's length.", "0-100 % (1 ms to 12 ms)"]] },
  { n: "C HAT", fam: "CLASSIC", pic: ["fw/pic_kit_chat", "The KIT page with a closed hat selected: its instrument struck, and its curves"],
    what: "A closed hi-hat: metallic tones over noise.",
    knobs: [
      ["TUNE", "The pitch of the metal.", "-100 to +100 (-12 to +12 semitones)"],
      ["DECAY", "How long the closed hat rings.", "15 ms to 700 ms"],
      ["METAL", "Metal tones against noise.", "0-100 %"],
      ["COLOR", "The band the sound sits in: higher is brighter.", "3 kHz to 15 kHz"],
      ["RES", "How narrow that band is.", "0-100 %"],
      ["TICK", "The stick's tick at the start.", "0-100 %"],
      ["SPREAD", "How out of tune the metal's tones are with each other: more is clangier.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "O HAT", fam: "CLASSIC", pic: ["fw/pic_kit_ohat", "The KIT page with a open hat selected: its instrument struck, and its curves"],
    what: "An open hi-hat: the closed hat's sound, ringing longer.",
    knobs: [
      ["TUNE", "The pitch of the metal.", "-100 to +100 (-12 to +12 semitones)"],
      ["DECAY", "How long the open hat rings.", "100 ms to 5 s"],
      ["METAL", "Metal tones against noise.", "0-100 %"],
      ["COLOR", "The band the sound sits in: higher is brighter.", "3 kHz to 15 kHz"],
      ["RES", "How narrow that band is.", "0-100 %"],
      ["TICK", "The stick's tick at the start.", "0-100 %"],
      ["SPREAD", "How out of tune the metal's tones are with each other: more is clangier.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "SHAKER", fam: "CLASSIC", pic: ["fw/pic_kit_shaker", "The KIT page with a shaker selected: its instrument struck, and its curves"],
    what: "A shaker: a short burst of noise beads.",
    knobs: [
      ["TUNE", "The centre of the noise band.", "2 kHz to 14 kHz"],
      ["DECAY", "How long the shaker's sound lasts.", "30 ms to 900 ms"],
      ["RES", "How narrow the band is: higher is more pitched.", "0-100 %"],
      ["ATTACK", "A swell at the start: higher fades in more slowly.", "0-100 % (0.5 ms to 80 ms)"],
      ["GRAIN", "How much the noise comes as separate beads or ticks.", "0-100 %"],
      ["RATE", "At 0 the beads come at random; above 0 they are an even train of ticks (6 to 160 a second), as on a guiro.", "0-100 %"],
      ["TONE", "Unfiltered air mixed in.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "LO TOM", fam: "CLASSIC", pic: ["fw/pic_kit_tom", "The KIT page with a low tom selected: its instrument struck, and its curves"],
    what: "A low tom: a struck drum head that drops in pitch.",
    knobs: [
      ["TUNE", "The low tom's pitch (its lowest tone).", "50 Hz to 250 Hz"],
      ["DECAY", "How long the low tom rings.", "80 ms to 3 s"],
      ["PITCH", "How far the low tom's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the low tom's upper tones: up for a brighter low tom.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller low tom.", "0-100 %"],
      ["SHAPE", "Moves the low tom's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "MD TOM", fam: "CLASSIC", pic: ["fw/pic_kit_tom", "The KIT page with the low tom (the picture every tom shares) selected: its instrument struck, and its curves"],
    what: "A mid tom: a struck drum head that drops in pitch.",
    knobs: [
      ["TUNE", "The mid tom's pitch (its lowest tone).", "70 Hz to 350 Hz"],
      ["DECAY", "How long the mid tom rings.", "80 ms to 2.5 s"],
      ["PITCH", "How far the mid tom's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the mid tom's upper tones: up for a brighter mid tom.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller mid tom.", "0-100 %"],
      ["SHAPE", "Moves the mid tom's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "HI TOM", fam: "CLASSIC", pic: ["fw/pic_kit_tom", "The KIT page with the low tom (the picture every tom shares) selected: its instrument struck, and its curves"],
    what: "A high tom: a struck drum head that drops in pitch.",
    knobs: [
      ["TUNE", "The high tom's pitch (its lowest tone).", "90 Hz to 450 Hz"],
      ["DECAY", "How long the high tom rings.", "60 ms to 2 s"],
      ["PITCH", "How far the high tom's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the high tom's upper tones: up for a brighter high tom.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller high tom.", "0-100 %"],
      ["SHAPE", "Moves the high tom's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "CONGA", fam: "CLASSIC", pic: ["fw/pic_kit_conga", "The KIT page with a conga selected: its instrument struck, and its curves"],
    what: "A conga: a tall hand drum.",
    knobs: [
      ["TUNE", "The conga's pitch (its lowest tone).", "150 Hz to 600 Hz"],
      ["DECAY", "How long the conga rings.", "50 ms to 1.5 s"],
      ["PITCH", "How far the conga's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The hand's slap at the hit.", "0-100 %"],
      ["TONE", "The level of the conga's upper tones: up for a brighter conga.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller conga.", "0-100 %"],
      ["SHAPE", "Moves the conga's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "BONGO", fam: "CLASSIC", pic: ["fw/pic_kit_bongo", "The KIT page with a bongo selected: its instrument struck, and its curves"],
    what: "A bongo: a small, high hand drum.",
    knobs: [
      ["TUNE", "The bongo's pitch (its lowest tone).", "250 Hz to 900 Hz"],
      ["DECAY", "How long the bongo rings.", "40 ms to 1 s"],
      ["PITCH", "How far the bongo's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The hand's slap at the hit.", "0-100 %"],
      ["TONE", "The level of the bongo's upper tones: up for a brighter bongo.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller bongo.", "0-100 %"],
      ["SHAPE", "Moves the bongo's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "COWBEL", fam: "CLASSIC", pic: ["fw/pic_kit_cowbell", "The KIT page with a cowbell selected: its instrument struck, and its curves"],
    what: "A cowbell: a short metallic clank.",
    knobs: [
      ["TUNE", "The cowbell's pitch (its lowest tone).", "300 Hz to 1.2 kHz"],
      ["DECAY", "How long the cowbell rings.", "50 ms to 2 s"],
      ["PITCH", "How far the cowbell's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the cowbell's upper tones: up for a brighter cowbell.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller cowbell.", "0-100 %"],
      ["SHAPE", "Moves the cowbell's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "CLAVE", fam: "CLASSIC", pic: ["fw/pic_kit_clave", "The KIT page with a clave selected: its instrument struck, and its curves"],
    what: "A clave: two hard wooden sticks struck together.",
    knobs: [
      ["TUNE", "The clave's pitch (its lowest tone).", "1.2 kHz to 4 kHz"],
      ["DECAY", "How long the clave rings.", "15 ms to 500 ms"],
      ["PITCH", "How far the clave's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the clave's upper tones: up for a brighter clave.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller clave.", "0-100 %"],
      ["SHAPE", "Moves the clave's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "RIM", fam: "CLASSIC", pic: ["fw/pic_kit_rim", "The KIT page with a rim shot selected: its instrument struck, and its curves"],
    what: "A rim shot: the stick on the rim of a drum.",
    knobs: [
      ["TUNE", "The rim shot's pitch (its lowest tone).", "300 Hz to 2 kHz"],
      ["DECAY", "How long the rim shot rings.", "10 ms to 400 ms"],
      ["PITCH", "How far the rim shot's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the rim shot's upper tones: up for a brighter rim shot.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller rim shot.", "0-100 %"],
      ["SHAPE", "Moves the rim shot's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "TAMB", fam: "CLASSIC", pic: ["fw/pic_kit_tamb", "The KIT page with a tambourine selected: its instrument struck, and its curves"],
    what: "A tambourine: bright, jingling noise.",
    knobs: [
      ["TUNE", "The centre of the noise band.", "3 kHz to 15 kHz"],
      ["DECAY", "How long the tambourine's sound lasts.", "60 ms to 2 s"],
      ["RES", "How narrow the band is: higher is more pitched.", "0-100 %"],
      ["ATTACK", "A swell at the start: higher fades in more slowly.", "0-100 % (0.3 ms to 40 ms)"],
      ["GRAIN", "How much the noise comes as separate beads or ticks.", "0-100 %"],
      ["RATE", "At 0 the beads come at random; above 0 they are an even train of ticks (6 to 160 a second), as on a guiro.", "0-100 %"],
      ["TONE", "Unfiltered air mixed in.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "TIMBAL", fam: "CLASSIC", pic: ["fw/pic_kit_timbale", "The KIT page with a timbale selected: its instrument struck, and its curves"],
    what: "A timbale: a bright, metal-shelled drum.",
    knobs: [
      ["TUNE", "The timbale's pitch (its lowest tone).", "200 Hz to 900 Hz"],
      ["DECAY", "How long the timbale rings.", "80 ms to 2.5 s"],
      ["PITCH", "How far the timbale's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the timbale's upper tones: up for a brighter timbale.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller timbale.", "0-100 %"],
      ["SHAPE", "Moves the timbale's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "GUIRO", fam: "CLASSIC", pic: ["fw/pic_kit_guiro", "The KIT page with a guiro selected: its instrument struck, and its curves"],
    what: "A guiro: a ridged scrape made of fast ticks.",
    knobs: [
      ["TUNE", "The centre of the noise band.", "1 kHz to 9 kHz"],
      ["DECAY", "How long the scrape lasts.", "80 ms to 1.5 s"],
      ["RES", "How narrow the band is: higher is more pitched.", "0-100 %"],
      ["ATTACK", "A swell at the start: higher fades in more slowly.", "0-100 % (2 ms to 200 ms)"],
      ["GRAIN", "How much the noise comes as separate beads or ticks.", "0-100 %"],
      ["RATE", "At 0 the beads come at random; above 0 they are an even train of ticks (6 to 160 a second), as on a guiro.", "0-100 %"],
      ["TONE", "Unfiltered air mixed in.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "CABASA", fam: "CLASSIC", pic: ["fw/pic_kit_cabasa", "The KIT page with a cabasa selected: its instrument struck, and its curves"],
    what: "A cabasa: crisp beads of noise.",
    knobs: [
      ["TUNE", "The centre of the noise band.", "3 kHz to 15 kHz"],
      ["DECAY", "How long the cabasa's sound lasts.", "30 ms to 900 ms"],
      ["RES", "How narrow the band is: higher is more pitched.", "0-100 %"],
      ["ATTACK", "A swell at the start: higher fades in more slowly.", "0-100 % (0.5 ms to 60 ms)"],
      ["GRAIN", "How much the noise comes as separate beads or ticks.", "0-100 %"],
      ["RATE", "At 0 the beads come at random; above 0 they are an even train of ticks (6 to 160 a second), as on a guiro.", "0-100 %"],
      ["TONE", "Unfiltered air mixed in.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "TRIANG", fam: "CLASSIC", pic: ["fw/pic_kit_triangle", "The KIT page with a triangle selected: its instrument struck, and its curves"],
    what: "A triangle: a long, ringing metal ting.",
    knobs: [
      ["TUNE", "The triangle's pitch (its lowest tone).", "600 Hz to 3.5 kHz"],
      ["DECAY", "How long the triangle rings: it can ring for seconds.", "200 ms to 6 s"],
      ["PITCH", "How far the triangle's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the triangle's upper tones: up for a brighter triangle.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller triangle.", "0-100 %"],
      ["SHAPE", "Moves the triangle's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "WOODBL", fam: "CLASSIC", pic: ["fw/pic_kit_block", "The KIT page with a woodblock selected: its instrument struck, and its curves"],
    what: "A woodblock: a hollow wooden knock.",
    knobs: [
      ["TUNE", "The woodblock's pitch (its lowest tone).", "400 Hz to 2.5 kHz"],
      ["DECAY", "How long the woodblock rings.", "15 ms to 500 ms"],
      ["PITCH", "How far the woodblock's pitch drops right after the hit.", "0 to +24 semitones"],
      ["CLICK", "The stick's click at the hit.", "0-100 %"],
      ["TONE", "The level of the woodblock's upper tones: up for a brighter woodblock.", "0-100 %"],
      ["DAMP", "How much sooner those upper tones die: up for a duller woodblock.", "0-100 %"],
      ["SHAPE", "Moves the woodblock's tones between two tunings: changes its character.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "SNAP", fam: "CLASSIC", pic: ["fw/pic_kit_snap", "The KIT page with a snap selected: its instrument struck, and its curves"],
    what: "A finger snap: a short, sharp crack.",
    knobs: [
      ["TUNE", "The centre of the noise band.", "800 Hz to 5 kHz"],
      ["DECAY", "How long the snap's sound lasts.", "20 ms to 600 ms"],
      ["RES", "How narrow the band is: higher is more pitched.", "0-100 %"],
      ["ATTACK", "A swell at the start: higher fades in more slowly.", "0-100 % (0.2 ms to 20 ms)"],
      ["GRAIN", "How much the noise comes as separate beads or ticks.", "0-100 %"],
      ["RATE", "At 0 the beads come at random; above 0 they are an even train of ticks (6 to 160 a second), as on a guiro.", "0-100 %"],
      ["TONE", "Unfiltered air mixed in.", "0-100 %"],
      ["VARY", "Small random changes on every hit (level, tune, length), so repeats sound played.", "0-100 %"]] },
  { n: "THUMP", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A circuit-style kick: a sine body with a pitch sweep from above (RAMP) and a beater click.",
    knobs: [
      ["TUNE", "The kick's pitch.", "30 Hz to 120 Hz"],
      ["DECAY", "How long the kick rings.", "40 ms to 6 s"],
      ["RAMP", "A sweep down from above at the hit: how far above TUNE it starts.", "0-100 %"],
      ["RTIME", "How fast the RAMP sweep falls.", "4 ms to 1.4 s"],
      ["CLICK", "The beater's click.", "0-100 %"],
      ["NOISE", "A burst of noise at the hit.", "0-100 %"],
      ["HARM", "Adds the second harmonic, for a fuller body.", "0-100 %"],
      ["CLIP", "Hard clipping, mixed in. Clean at 0.", "0-100 %"]] },
  { n: "BOOM", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A long, booming kick that swells in (HOLD) before it decays.",
    knobs: [
      ["TUNE", "The kick's pitch.", "20 Hz to 110 Hz"],
      ["DECAY", "How long the kick rings.", "55 ms to 7 s"],
      ["RAMP", "A sweep down from above at the hit: how far above TUNE it starts.", "0-100 %"],
      ["HOLD", "How long the kick swells in and holds before DECAY starts.", "1 ms to 2 s"],
      ["TICK", "A short spike at the very start.", "0-100 %"],
      ["NOISE", "A burst of noise above 1 kHz at the hit.", "0-100 %"],
      ["DIRT", "Coarser, stepped sound (fewer levels), mixed in.", "0-100 %"],
      ["DRIVE", "Hard clipping, mixed in. Clean at 0.", "0-100 %"]] },
  { n: "KNOCK", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A tighter kick: a downward click, then a sweeping sine.",
    knobs: [
      ["TUNE", "The kick's pitch.", "35 Hz to 140 Hz"],
      ["DECAY", "How long the kick rings.", "75 ms to 3 s"],
      ["RAMP", "A sweep down from above at the hit: how far above TUNE it starts.", "0-100 %"],
      ["RTIME", "How fast the RAMP sweep falls.", "23 ms to 600 ms"],
      ["DAMP", "Trades body for click.", "0-100 %"],
      ["CLICK", "The downward click at the start.", "0-100 %"],
      ["DRIVE", "Hard clipping, mixed in. Clean at 0.", "0-100 %"],
      ["HPF", "A high-pass filter after it: thins out the low end.", "20 Hz to 400 Hz"]] },
  { n: "SMACK", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A circuit-style snare: a sine body under ring-modulated noise wires.",
    knobs: [
      ["TUNE", "The snare's pitch.", "0-100 % (150 Hz to 500 Hz)"],
      ["DECAY", "How long the wires ring.", "40 ms to 1.5 s"],
      ["BDECAY", "How long the shell (body) rings.", "20 ms to 800 ms"],
      ["BUMP", "A pitch bend at the strike.", "0-100 % (0 to +24 semitones)"],
      ["SNAP", "A held burst of noise (2 to 7 kHz) at the hit.", "0-100 %"],
      ["WIRES", "The level of the ring-modulated noise that plays the wires.", "0-100 %"],
      ["RING", "The pitch of the wires' ring modulation.", "0-100 % (3 kHz to 10 kHz)"],
      ["CLIP", "Hard clipping, mixed in. Clean at 0.", "0-100 %"]] },
  { n: "HANDS", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A hand clap of up to 8 hands, with a short room after it.",
    knobs: [
      ["TUNE", "The centre of the clap's band: lower is fuller, higher is thinner.", "550 Hz to 3 kHz"],
      ["DECAY", "How long the clap's room tail lasts.", "40 ms to 2.5 s"],
      ["COUNT", "How many hands clap: 1 to 8.", "1 to 8"],
      ["RATE", "The gap between the hands.", "3 ms to 40 ms"],
      ["HARD", "The hands' brightness.", "0-100 %"],
      ["RICH", "Each hand's length.", "1 ms to 20 ms"],
      ["ROOM", "The level of the short room after the clap.", "0-100 %"],
      ["RES", "How narrow the room's band is.", "0-100 %"]] },
  { n: "TOCK", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A rim shot: a short burst over a pitched tone.",
    knobs: [
      ["TUNE", "The pitch of the tone (its level follows it).", "150 Hz to 1.5 kHz"],
      ["DECAY", "How long the rim shot rings.", "40 ms to 3.8 s"],
      ["RIM", "The level of a short buzzing burst at the hit.", "0-100 %"],
      ["RTUNE", "The burst's pitch.", "200 Hz to 2 kHz"],
      ["RLEN", "How long the burst lasts.", "1 ms to 30 ms"],
      ["TONE", "The burst's brightness (a low-pass).", "0-100 %"],
      ["BODY", "The level of the tone.", "0-100 %"],
      ["DRIVE", "Odd harmonics, mixed in. Clean at 0.", "0-100 %"]] },
  { n: "THUD", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A circuit-style tom, built like KNOCK and tuned higher.",
    knobs: [
      ["TUNE", "The tom's pitch.", "60 Hz to 400 Hz"],
      ["DECAY", "How long the tom rings.", "75 ms to 5 s"],
      ["RAMP", "A sweep down from above at the hit: how far above TUNE it starts.", "0-100 %"],
      ["RTIME", "How fast the RAMP sweep falls.", "23 ms to 600 ms"],
      ["DAMP", "Trades body for click.", "0-100 %"],
      ["CLICK", "The downward click at the start.", "0-100 %"],
      ["DRIVE", "Hard clipping, mixed in. Clean at 0.", "0-100 %"],
      ["HPF", "A high-pass filter after it: thins out the low end.", "20 Hz to 400 Hz"]] },
  { n: "CLANG", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A cowbell: a pulse wave beating against a sine.",
    knobs: [
      ["TUNE", "The pitch, shown -12 to +12 semitones.", "-12 to +12 semitones"],
      ["DECAY", "How long the cowbell rings.", "9 ms to 3.1 s"],
      ["TONE", "The pulse wave's brightness.", "0-100 %"],
      ["BODY", "The level of the second voice.", "0-100 %"],
      ["DAMP", "How much sooner the second voice and the line die.", "0-100 %"],
      ["BUMP", "A pitch bend at the strike.", "0-100 %"],
      ["BEAT", "Detunes the second voice: the bell's beating.", "0-100 %"],
      ["LINE", "The level of a third, plain tone.", "0-100 %"]] },
  { n: "CLACK", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A clave-like wooden click; DUAL adds a quieter strike just before it.",
    knobs: [
      ["TUNE", "The pitch of the tone.", "800 Hz to 4 kHz"],
      ["DECAY", "How long the clave rings.", "30 ms to 2.3 s"],
      ["DUAL", "A quieter first strike up to 15 ms before the main one. 0: a single strike.", "0-100 %"],
      ["HARD", "A harder, brighter strike.", "0-100 %"],
      ["SECOND", "The level of a second tone in opposite phase.", "0-100 %"],
      ["RATIO", "The second tone's interval.", "0-100 %"],
      ["CLICK", "One millisecond of noise at the hit.", "0-100 %"],
      ["BEND", "A pitch drop at the hit, 0 to 12 semitones.", "0 to +12 semitones"]] },
  { n: "RATTLE", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "Maracas: a shake of noise grains; RETURN adds a second shake.",
    knobs: [
      ["TUNE", "The centre of the noise band.", "3 kHz to 15 kHz"],
      ["DECAY", "How long the shake holds.", "10 ms to 400 ms"],
      ["ATTACK", "How the shake rises at the start.", "0.5 ms to 220 ms"],
      ["RETURN", "A second shake after the first.", "0-100 %"],
      ["GRAIN", "How much of the sound is separate grains.", "0-100 %"],
      ["GLEN", "How long each grain (or seed) rings.", "0-100 % (0.2 ms to 6 ms)"],
      ["DAMP", "A low-pass filter: higher is darker.", "0-100 %"],
      ["RES", "How narrow the noise band is.", "0-100 %"]] },
  { n: "TIGHT", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "A closed hi-hat: six square waves over noise.",
    knobs: [
      ["TUNE", "The pitch of the metal.", "-100 to +100 (-12 to +12 semitones)"],
      ["DECAY", "How long it holds before it falls.", "1 ms to 300 ms"],
      ["GAP", "How long it takes to fall after the hold.", "10 ms to 800 ms"],
      ["HPF", "A high-pass filter: higher is thinner.", "1.5 kHz to 9 kHz"],
      ["LPF", "A low-pass filter: lower is darker.", "0-100 % (3 kHz to 18 kHz)"],
      ["METAL", "The square waves against noise.", "0-100 %"],
      ["TICK", "The stick's tick at the start.", "0-100 %"],
      ["RING", "A ringing band at the very top.", "0-100 %"]] },
  { n: "LOOSE", fam: "ANALOG", pic: ["fw/sel_kit_analog", "The family's picture: BOOM, an ANALOG model, on the SEL page"],
    what: "An open hi-hat: TIGHT held about three times as long.",
    knobs: [
      ["TUNE", "The pitch of the metal.", "-100 to +100 (-12 to +12 semitones)"],
      ["DECAY", "How long it holds before it falls.", "10 ms to 2 s"],
      ["GAP", "How long it takes to fall after the hold.", "30 ms to 3 s"],
      ["HPF", "A high-pass filter: higher is thinner.", "1.5 kHz to 9 kHz"],
      ["LPF", "A low-pass filter: lower is darker.", "0-100 % (3 kHz to 18 kHz)"],
      ["METAL", "The square waves against noise.", "0-100 %"],
      ["TICK", "The stick's tick at the start.", "0-100 %"],
      ["RING", "A ringing band at the very top.", "0-100 %"]] },
  { n: "WASH", fam: "ANALOG", pic: ["fw/pic_kit_cymbal", "The KIT page with a cymbal selected: its instrument struck, and its curves"],
    what: "A cymbal: six square waves with a bright top band.",
    knobs: [
      ["TUNE", "The pitch of the square waves.", "-12 to +12 semitones"],
      ["DECAY", "How long the cymbal rings.", "600 ms to 8 s"],
      ["TOP", "The level of the band above 5 kHz.", "0-100 %"],
      ["TTUNE", "The centre of that top band.", "0-100 % (5 kHz to 14 kHz)"],
      ["SIZE", "The body's high-pass: how big the cymbal sounds.", "0-100 % (380 Hz to 1.4 kHz)"],
      ["RICH", "The lower square waves' level.", "0-100 %"],
      ["PEAK", "How narrow the top band is.", "0-100 %"],
      ["TDEC", "How much sooner the top dies than the rest.", "0-100 %"]] },
  { n: "ZAP", fam: "FM DRUM", pic: ["fw/sel_kit_fm", "The family's picture: ZAP, an FM DRUM model, on the SEL page"],
    what: "An FM kick: a sine modulated by a sine, with a fast pitch drop.",
    knobs: [
      ["TUNE", "The kick's pitch.", "30 Hz to 200 Hz"],
      ["DECAY", "How long the kick rings.", "30 ms to 3 s"],
      ["PITCH", "The pitch drop at the hit: how far above TUNE it starts. The FM depth follows it.", "0 to +60 semitones"],
      ["PTIME", "How fast the pitch drop falls.", "2 ms to 400 ms"],
      ["FM", "How much a second sine modulates the tone: more is brighter and grittier.", "0-100 %"],
      ["RATIO", "The modulating sine's interval above or below the tone.", "-24 to +36 semitones"],
      ["CLICK", "A pitched snap and a tick of noise at the hit.", "0-100 %"],
      ["DRIVE", "A waveshaper for grit. Clean at 0.", "0-100 %"]] },
  { n: "BEND", fam: "FM DRUM", pic: ["fw/sel_kit_fm", "The family's picture: ZAP, an FM DRUM model, on the SEL page"],
    what: "An FM tom: ZAP's sound through a low-pass filter.",
    knobs: [
      ["TUNE", "The tom's pitch.", "60 Hz to 500 Hz"],
      ["DECAY", "How long the tom rings.", "30 ms to 4 s"],
      ["PITCH", "The pitch drop at the hit: how far above TUNE it starts. The FM depth follows it.", "0 to +36 semitones"],
      ["PTIME", "How fast the pitch drop falls.", "5 ms to 800 ms"],
      ["FM", "How much a second sine modulates the tone: more is brighter and grittier.", "0-100 %"],
      ["RATIO", "The modulating sine's interval above or below the tone.", "-24 to +36 semitones"],
      ["CLICK", "A pitched snap and a tick of noise at the hit.", "0-100 %"],
      ["FILTER", "A low-pass filter: lower is darker.", "0-100 % (200 Hz to 16 kHz)"]] },
  { n: "SPARK", fam: "FM DRUM", pic: ["fw/sel_kit_fm", "The family's picture: ZAP, an FM DRUM model, on the SEL page"],
    what: "An FM snare: a falling tone over noise, through a resonant filter.",
    knobs: [
      ["TUNE", "The snare's pitch.", "100 Hz to 600 Hz"],
      ["DECAY", "How long the snare rings.", "30 ms to 2 s"],
      ["PITCH", "How far the tone drops in pitch at the hit.", "0-100 % (0 to +36 semitones)"],
      ["PTIME", "How fast that drop falls.", "0-100 % (2 ms to 300 ms)"],
      ["NOISE", "Noise against tone.", "0-100 %"],
      ["FILTER", "The band-pass filter's centre: where the snare sits.", "500 Hz to 16 kHz"],
      ["RES", "The filter's resonance: a sharper, ringing edge.", "0-100 %"],
      ["CLICK", "A click at the hit.", "0-100 %"]] },
  { n: "CHIP", fam: "FM DRUM", pic: ["fw/sel_kit_fm", "The family's picture: ZAP, an FM DRUM model, on the SEL page"],
    what: "An FM closed hi-hat: a tone modulated by a sine and by noise, through a high-pass filter.",
    knobs: [
      ["TUNE", "The pitch of the tone the modulation works on.", "200 Hz to 3 kHz"],
      ["DECAY", "How long the closed hat rings.", "10 ms to 600 ms"],
      ["FM", "How much a sine modulates the tone: more is more metallic.", "0-100 %"],
      ["RATIO", "The modulating sine's interval above or below the tone.", "-12 to +36 semitones"],
      ["NOISE", "How much noise modulates the tone.", "0-100 %"],
      ["FILTER", "The high-pass filter: higher is thinner.", "1 kHz to 14 kHz"],
      ["RES", "The filter's resonance: a sharper, ringing edge.", "0-100 %"],
      ["CLICK", "A click at the hit.", "0-100 %"]] },
  { n: "GLASS", fam: "FM DRUM", pic: ["fw/sel_kit_fm", "The family's picture: ZAP, an FM DRUM model, on the SEL page"],
    what: "An FM open hi-hat: CHIP held longer.",
    knobs: [
      ["TUNE", "The pitch of the tone the modulation works on.", "200 Hz to 3 kHz"],
      ["DECAY", "How long the open hat rings.", "80 ms to 4 s"],
      ["FM", "How much a sine modulates the tone: more is more metallic.", "0-100 %"],
      ["RATIO", "The modulating sine's interval above or below the tone.", "-12 to +36 semitones"],
      ["NOISE", "How much noise modulates the tone.", "0-100 %"],
      ["FILTER", "The high-pass filter: higher is thinner.", "1 kHz to 14 kHz"],
      ["RES", "The filter's resonance: a sharper, ringing edge.", "0-100 %"],
      ["CLICK", "A click at the hit.", "0-100 %"]] },
  { n: "SHEEN", fam: "FM DRUM", pic: ["fw/sel_kit_fm", "The family's picture: ZAP, an FM DRUM model, on the SEL page"],
    what: "An FM cymbal: a tone modulated by two sines, with noise mixed in.",
    knobs: [
      ["TUNE", "The pitch of the tone the modulation works on.", "150 Hz to 2 kHz"],
      ["DECAY", "How long the cymbal rings.", "200 ms to 8 s"],
      ["FM1", "How much the first sine modulates the tone.", "0-100 %"],
      ["RATIO1", "The first sine's interval.", "-12 to +36 semitones"],
      ["FM2", "How much the second sine modulates the tone.", "0-100 %"],
      ["RATIO2", "The second sine's interval.", "-12 to +36 semitones"],
      ["FILTER", "The high-pass filter: higher is thinner.", "500 Hz to 12 kHz"],
      ["NOISE", "A layer of noise under the tones.", "0-100 %"]] },
  { n: "SKIN", fam: "MODAL", pic: ["fw/sel_kit_modal", "The family's picture: SKIN, a MODAL model, on the SEL page"],
    what: "A modelled kick drum: two head tones that stretch at the hit (TENS) and relax.",
    knobs: [
      ["TUNE", "The kick's pitch.", "29 Hz to 160 Hz"],
      ["DECAY", "How long the kick rings.", "60 ms to 4 s"],
      ["TENS", "Stretches the pitch at the hit (up to 2.7 times on SKIN), as a tight head does.", "0-100 %"],
      ["TTIME", "How fast the stretch relaxes.", "5 ms to 200 ms"],
      ["HAMMER", "Softens the strike: lowers its burst.", "0-100 %"],
      ["STRIKE", "The level of the strike's burst.", "0-100 %"],
      ["MODE2", "The level of the upper head tone.", "0-100 %"],
      ["DAMP", "Makes the upper tone die sooner.", "0-100 %"]] },
  { n: "SHELL", fam: "MODAL", pic: ["fw/sel_kit_modal", "The family's picture: SKIN, a MODAL model, on the SEL page"],
    what: "A modelled tom: the head's tones over the shell's own ring.",
    knobs: [
      ["TUNE", "The tom's pitch.", "60 Hz to 400 Hz"],
      ["DECAY", "How long the tom rings.", "80 ms to 4 s"],
      ["RATIO", "The pitch of one extra head tone (1.01 to 2.09 times TUNE).", "0-100 %"],
      ["POS", "That extra tone's level.", "0-100 %"],
      ["SIZE", "The size of the shell under the head.", "0-100 %"],
      ["SHELL", "The level of the shell's ring.", "0-100 %"],
      ["DAMP", "How soon the shell's ring dies.", "0-100 %"],
      ["HARD", "How hard the stick strikes: a brighter attack.", "0-100 %"]] },
  { n: "TAUT", fam: "MODAL", pic: ["fw/sel_kit_modal", "The family's picture: SKIN, a MODAL model, on the SEL page"],
    what: "A modelled snare: the head's tones with WIRES under them.",
    knobs: [
      ["TUNE", "The snare's pitch.", "86 Hz to 340 Hz"],
      ["DECAY", "How long the snare rings.", "20 ms to 600 ms"],
      ["TENS", "A pitch bend at the strike, as a tight head does.", "0-100 %"],
      ["RING", "A higher head tone that rings longer.", "0-100 %"],
      ["WIRES", "The level of the snare wires.", "0-100 %"],
      ["WDECAY", "How long the wires rattle.", "20 ms to 700 ms"],
      ["HARD", "How hard the stick strikes: a brighter attack.", "0-100 %"],
      ["TONE", "The wires' brightness (a low-pass).", "0-100 %"]] },
  { n: "SEEDS", fam: "MODAL", pic: ["fw/sel_kit_modal", "The family's picture: SKIN, a MODAL model, on the SEL page"],
    what: "A modelled shaker: seeds striking at random inside a shell.",
    knobs: [
      ["TUNE", "The shell's band, where the seeds ring.", "2 kHz to 9 kHz"],
      ["DECAY", "How long the shake lasts.", "30 ms to 1.5 s"],
      ["GRAINS", "How many seeds strike.", "0-100 %"],
      ["GLEN", "How long each grain (or seed) rings.", "0-100 %"],
      ["HARD", "Higher makes the seeds darker.", "0-100 %"],
      ["ATTACK", "How the shake rises at the start.", "0.5 ms to 100 ms"],
      ["HISS", "Plain noise under the seeds.", "0-100 %"],
      ["VARY", "Small random changes on every hit, so repeats sound played.", "0-100 %"]] },
  { n: "EDGE", fam: "MODAL", pic: ["fw/sel_kit_modal", "The family's picture: SKIN, a MODAL model, on the SEL page"],
    what: "A modelled rim shot: ringing rim tones over the head, with a crack of noise.",
    knobs: [
      ["TUNE", "The pitch of the lowest rim tone.", "144 Hz to 700 Hz"],
      ["DECAY", "How long the rim shot rings.", "200 ms to 1.7 s"],
      ["CRACK", "The level of a burst of noise at the hit.", "0-100 %"],
      ["CTONE", "The pitch of that noise burst.", "600 Hz to 5 kHz"],
      ["RIM", "The level of the rim tones.", "0-100 %"],
      ["HEAD", "The level of the drum head under the rim.", "0-100 %"],
      ["SPREAD", "How far apart the rim tones' pitches are.", "0-100 %"],
      ["DAMP", "How much sooner the two upper rim tones die.", "0-100 %"]] },
  { n: "BRONZE", fam: "MODAL", pic: ["fw/sel_kit_modal", "The family's picture: SKIN, a MODAL model, on the SEL page"],
    what: "A modelled cymbal: ten ringing partials over noise; GRAB chokes it by hand.",
    knobs: [
      ["TUNE", "The pitch of the lowest partial.", "200 Hz to 900 Hz"],
      ["DECAY", "How long the cymbal rings.", "400 ms to 8 s"],
      ["BRIGHT", "The level of the upper partials.", "0-100 %"],
      ["RING", "How long the partials ring.", "0-100 %"],
      ["SPREAD", "How far apart the partials' pitches are.", "0-100 %"],
      ["NOISE", "A layer of noise under the tones.", "0-100 %"],
      ["GRAB", "A hand grabbing the cymbal 40 to 300 ms after the hit: cuts it short. 0: it rings out.", "0-100 %"],
      ["STRIKE", "The stick's attack.", "0-100 %"]] },
  { n: "LASER", fam: "FX", pic: ["fw/pic_kit_ray", "The KIT page with a LASER selected: its emitter, the beam lit by the hit, and its curves"],
    what: "A laser zap: a tone whose pitch jumps away from TUNE and comes back, from a short pew to a long sweep. Twelve knobs.",
    knobs: [
      ["TUNE", "The pitch the zap ends on.", "60 Hz to 2.4 kHz"],
      ["DECAY", "How long the zap lasts.", "30 ms to 3 s"],
      ["DIVE", "How far from TUNE the pitch goes: above 0 it starts high and falls, under 0 it starts low and rises.", "-48 to +48 semitones"],
      ["P DEC", "How long the pitch takes to come back to TUNE.", "5 ms to 2 s"],
      ["P ATK", "How long the pitch takes to go out to DIVE first. At its lowest the zap starts at DIVE.", "1 ms to 500 ms"],
      ["CURVE", "The fall's shape: 50 % is a straight fall, lower holds then plunges, higher falls fast first.", "0-100 %"],
      ["WIDTH", "The wave: a sine at 0, a square from 15 %, then a thinner and buzzier pulse.", "0-100 %"],
      ["SWEEP", "Moves the pulse's width while the pitch falls. Heard with WIDTH above 15 %.", "-100 to +100"],
      ["REPEAT", "Restarts the pitch's fall again and again while the zap fades: a stutter, faster as it goes up. 0: off.", "0-100 %"],
      ["FLUTTR", "A fast wobble of the pitch: deeper and faster as it goes up.", "0-100 %"],
      ["TICK", "A tick of noise at the start.", "0-100 %"],
      ["CRUSH", "Lowers the sample rate: gritty and digital. 0: clean.", "0-100 %"]] },
  { n: "SIREN", fam: "FX", pic: ["fw/pic_kit_horn", "The FX family's horn picture, here with an AIRHORN selected: SIREN shows the same horn, a size smaller"],
    what: "A dub siren: a tone swept up and down by its own slow wave. It sounds for as long as you hold its key, or for the step's NOTE LEN. Twelve knobs.",
    knobs: [
      ["TUNE", "The pitch the sweep moves around.", "100 Hz to 2 kHz"],
      ["RATE", "How fast the sweep repeats.", "0.1 Hz to 40 Hz"],
      ["DEPTH", "How far the sweep moves the pitch. 0 is a steady tone.", "0 to +48 semitones"],
      ["SHAPE", "The sweep's shape: RISE climbs and jumps back, FALL drops, TRI goes up and down, 2TONE switches between two notes, RANDOM picks a new pitch each time.", "RISE, FALL, TRI, 2TONE, RANDOM"],
      ["SKEW", "Bends the sweep: RISE and FALL curve, TRI leans, and 2TONE and RANDOM glide between their notes. At 0 they jump (a yelp); at 100 they slide slowly (a wail).", "0-100 %"],
      ["WAVE", "The wave: a sine at 0, a square from 15 %, then a thinner and buzzier pulse.", "0-100 %"],
      ["ATTACK", "How long the siren takes to fade in.", "1 ms to 2 s"],
      ["RELEASE", "How long it rings after the key or the step lets go.", "10 ms to 4 s"],
      ["SLIDE", "Speeds the sweep up (above 0) or slows it down (under 0) for as long as the siren is held.", "-100 to +100"],
      ["DRIFT", "Moves the whole siren up or down every second it is held.", "-24 to +24 semitones"],
      ["CRUSH", "Lowers the sample rate: gritty and digital. 0: clean.", "0-100 %"],
      ["NOISE", "Mixes in a pitched, rough noise.", "0-100 %"]] },
  { n: "AIRHORN", fam: "FX", pic: ["fw/pic_kit_horn", "The KIT page with an AIRHORN selected: its tube and bell mouth, the mouth lit by the hit, and its curves"],
    what: "A hand-held air horn. It blasts for as long as you hold its key, or for the step's NOTE LEN, and its pitch sags as it stops. Eleven knobs.",
    knobs: [
      ["TUNE", "The horn's pitch.", "150 Hz to 900 Hz"],
      ["CHORD", "The horns that sound: UNISON is two close together, ROUGH two about a semitone apart, THIRD a truck's pair, FIFTH a pair with a third horn above, CHIME three horns.", "UNISON, ROUGH, THIRD, FIFTH, CHIME"],
      ["DETUNE", "How far apart the horns are tuned: more is a rougher beat.", "0-100 %"],
      ["BLAT", "How hard the horn overblows: from clean reeds to a harsh blast.", "0-100 %"],
      ["SCOOP", "How flat the horn starts before it comes up to pitch.", "0 to +7 semitones"],
      ["DROOP", "How far the pitch sags as the horn stops.", "0 to +12 semitones"],
      ["BRIGHT", "The tone of the horn's bell.", "700 Hz to 3.2 kHz"],
      ["AIR", "Breath noise, strongest at the start and the end.", "0-100 %"],
      ["RELEASE", "How long the horn takes to stop after the key or the step lets go.", "30 ms to 1.5 s"],
      ["WOBBLE", "An unsteady pitch, like a hand on the can.", "0-100 %"],
      ["REED", "From a smooth buzz to a thin, nasal honk.", "0-100 %"]] },
  { n: "RISER", fam: "FX", pic: ["fw/pic_kit_ray", "The FX family's ray picture, here with a LASER selected: RISER shows the same emitter, a size smaller"],
    what: "A build-up: noise and a tone sweep up to TUNE and arrive exactly at the end of DECAY's beats. Ten knobs.",
    knobs: [
      ["TUNE", "The pitch the sweep arrives at.", "300 Hz to 8 kHz"],
      ["DECAY", "How long the rise takes, in beats at the tempo. Put its step that long before a downbeat and the top lands on it.", "1/16, 1/8, 1/4, 3/8, 1/2, 3/4, 1 BAR, 2 BAR"],
      ["RANGE", "How far below TUNE the sweep starts. Under 0 it starts above and falls.", "-48 to +48 semitones"],
      ["RES", "How narrow and whistling the band of noise is.", "0-100 %"],
      ["NOISE", "The balance: 100 is all noise, 0 all tone.", "0-100 %"],
      ["TREM", "A stutter in the level that gets faster toward the end.", "0-100 %"],
      ["TRATE", "The stutter's speed at the end. It starts at an eighth of this.", "1 Hz to 48 Hz"],
      ["SWELL", "How much the level grows to the end. 0 is the same level all along.", "0-100 %"],
      ["REPEAT", "Cuts the rise into that many short sweeps, each starting a step higher. OFF: one smooth rise.", "OFF, 1 to 16"],
      ["CRUSH", "Lowers the sample rate: gritty and digital. 0: clean.", "0-100 %"]] },
  { n: "ARCADE", fam: "FX", pic: ["fw/pic_kit_blip", "The KIT page with an ARCADE selected: a game screen, its blocks lit by the hit, and its curves"],
    what: "Game blips: a short run of pulse-wave notes, from a coin to a power-up. Twelve knobs.",
    knobs: [
      ["TUNE", "The pitch of the first note.", "100 Hz to 2 kHz"],
      ["DECAY", "How long the run lasts.", "40 ms to 3 s"],
      ["PATTRN", "The run: COIN plays two notes, JUMP slides up, POWER climbs in arpeggios, FALL steps down, RANDOM picks notes by chance.", "COIN, JUMP, POWER, FALL, RANDOM"],
      ["SPEED", "How many notes a second.", "2 Hz to 60 Hz"],
      ["WIDTH", "The wave: a sine at 0, a square from 15 %, then a thinner and buzzier pulse.", "0-100 %"],
      ["STEP", "How far apart the notes are.", "+1 to +12 semitones"],
      ["VIB", "A vibrato: deeper and faster as it goes up.", "0-100 %"],
      ["BLIP", "Makes each note die away inside its own slot: short blips.", "0-100 %"],
      ["JUMP", "Moves the whole run up or down once, after J TIME. 0: no jump.", "-24 to +24 semitones"],
      ["J TIME", "When the JUMP comes.", "10 ms to 1 s"],
      ["SWEEP", "Moves the pulse's width while the run fades. Heard with WIDTH above 15 %.", "-100 to +100"],
      ["CRUSH", "Lowers the sample rate: gritty and digital. 0: clean.", "0-100 %"]] },
  { n: "ALARM", fam: "FX", pic: ["fw/pic_kit_horn", "The FX family's horn picture, here with an AIRHORN selected: ALARM shows the same horn, two sizes smaller"],
    what: "An alarm or a ring: two tones taking turns, for as many beats as DECAY says. Ten knobs.",
    knobs: [
      ["TUNE", "The pitch of the first tone.", "200 Hz to 3 kHz"],
      ["DECAY", "How long the alarm sounds, in beats at the tempo.", "1/16, 1/8, 1/4, 3/8, 1/2, 3/4, 1 BAR, 2 BAR"],
      ["INTERV", "How far the second tone is from the first. 0 repeats one tone.", "-12 to +12 semitones"],
      ["RATE", "How many turns a second.", "1 Hz to 40 Hz"],
      ["WAVE", "The wave: a sine at 0, a square from 15 %, then a thinner and buzzier pulse.", "0-100 %"],
      ["BUZZ", "Mixes in a rough, metallic buzz.", "0-100 %"],
      ["DUTY", "How much of each turn sounds. 100 is no gap, lower leaves short beeps.", "0-100 %"],
      ["CHIRP", "Slides each turn up or down.", "-12 to +12 semitones"],
      ["SWEEP", "Moves the pulse's width across each turn. Heard with WAVE above 15 %.", "-100 to +100"],
      ["CRUSH", "Lowers the sample rate: gritty and digital. 0: clean.", "0-100 %"]] },
  { n: "IMPACT", fam: "FX", pic: ["fw/pic_kit_kick", "The KIT page with a kick selected: IMPACT shows the same big drum"],
    what: "A cinematic hit: a deep thud under a burst of noise with a long tail. Ten knobs.",
    knobs: [
      ["TUNE", "The pitch of the thud.", "22 Hz to 220 Hz"],
      ["DECAY", "How long the tail rings.", "200 ms to 6 s"],
      ["DROP", "How far above TUNE the thud starts; it falls to TUNE, and the noise darkens with it.", "0 to +60 semitones"],
      ["COLOR", "The noise's brightness.", "150 Hz to 12 kHz"],
      ["NOISE", "The balance between the thud and the noise.", "0-100 %"],
      ["SLAM", "A bright crack at the hit.", "0-100 %"],
      ["RUMBLE", "The tail gets darker and shakes as it dies.", "0-100 %"],
      ["SWELL", "Noise rises before the hit, which then comes up to 0.6 s after its step. 0: the hit is on its step.", "0-100 %"],
      ["PUNCH", "Holds the hit at full level for up to 0.3 s before it fades.", "0-100 %"],
      ["CRUSH", "Lowers the sample rate: gritty and digital. 0: clean.", "0-100 %"]] },
  { n: "PUNCH", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit kick: a rounded triangle that sweeps down onto its pitch, held at full level, then a long decay; a beater click on top.",
    knobs: [
      ["TUNE", "The pitch the sweep settles on.", "30 Hz to 120 Hz"],
      ["DECAY", "How long the kick rings after HOLD.", "100 ms to 5 s"],
      ["PTIME", "How fast the sweep falls: longer is a slower, boomier drop.", "4 ms to 60 ms"],
      ["PITCH", "How far above TUNE the sweep starts.", "0-100 %"],
      ["CLICK", "The beater's click.", "0-100 %"],
      ["SUB", "A second oscillator an octave under, mixed in.", "0-100 %"],
      ["HOLD", "How long the kick stays at full level before DECAY starts.", "2 ms to 300 ms"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "BITE", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit snare: two tuned shells that drop in pitch at the hit, with a burst of filtered noise (SNAPPY).",
    knobs: [
      ["TUNE", "The lower shell's pitch; the upper one follows.", "120 Hz to 420 Hz"],
      ["DECAY", "How long the shells ring.", "60 ms to 1.5 s"],
      ["SNAPPY", "The level of the noise.", "0-100 %"],
      ["TONE", "How long the noise lasts.", "200 ms to 4 s"],
      ["HPF", "The noise's high-pass: higher is thinner.", "200 Hz to 6 kHz"],
      ["BEND", "How far the shells fall in pitch at the hit.", "0-100 %"],
      ["UPPER", "The upper shell's level.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "SLAP", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit clap: band-passed noise in quick bursts (the hands), then a room tail.",
    knobs: [
      ["TUNE", "The band the noise is in.", "400 Hz to 3 kHz"],
      ["DECAY", "How long the room tail rings.", "80 ms to 2.5 s"],
      ["SPREAD", "The time between the bursts.", "2 ms to 40 ms"],
      ["COUNT", "How many bursts.", "1 to 8"],
      ["RES", "The band's narrowness: higher rings.", "0-100 %"],
      ["TAIL", "The room tail's level.", "0-100 %"],
      ["BURST", "How long each burst lasts.", "3 ms to 150 ms"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "SWOOP", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit tom: three tones that sweep down together, with a stick on the head.",
    knobs: [
      ["TUNE", "The tom's pitch.", "50 Hz to 300 Hz"],
      ["DECAY", "How long the tom rings.", "80 ms to 4 s"],
      ["PITCH", "How far above TUNE the sweep starts.", "0-100 %"],
      ["PTIME", "How long the sweep takes.", "5 ms to 600 ms"],
      ["STICK", "The stick's noise at the hit: louder and longer as it rises.", "0-100 %"],
      ["RING", "The two upper tones' level: a hollower, more metallic attack.", "0-100 %"],
      ["SUB", "A second oscillator an octave under, mixed in.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "STICK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit rim shot: two resonances struck by a pulse, a low tock and a high tick.",
    knobs: [
      ["TUNE", "The low resonance's pitch.", "100 Hz to 600 Hz"],
      ["DECAY", "How long both resonances ring.", "30 ms to 1 s"],
      ["RATIO", "The high resonance's pitch, from 1.5 to 4.5 times TUNE.", "0-100 %"],
      ["LOW", "The low resonance's level.", "0-100 %"],
      ["HIGH", "The high resonance's level.", "0-100 %"],
      ["NOISE", "Noise in the strike: a crack.", "0-100 %"],
      ["HPF", "A high-pass on the output: higher is thinner.", "30 Hz to 1 kHz"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "PUCK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A small, tight circuit kick: a sine that drops onto its pitch, with a click and a punch at the hit.",
    knobs: [
      ["TUNE", "The pitch the drop settles on.", "25 Hz to 120 Hz"],
      ["DECAY", "How long the kick rings.", "60 ms to 4 s"],
      ["PITCH", "How far above TUNE the drop starts.", "0 to +36 semitones"],
      ["PTIME", "How fast the drop falls.", "2 ms to 120 ms"],
      ["ATTACK", "The punch at the hit. Under 60 % the hit also fades in, softer.", "0-100 %"],
      ["CLICK", "The noise click at the hit.", "0-100 %"],
      ["TONE", "The body's low-pass: lower is rounder and softer.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "SNIP", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A small, crisp circuit snare: a short shell tone with snappy wires, folded down to its length.",
    knobs: [
      ["TUNE", "The shell's pitch.", "100 Hz to 420 Hz"],
      ["DECAY", "The whole drum's length.", "15 ms to 600 ms"],
      ["SNAPPY", "The wires' level.", "0-100 %"],
      ["TONE", "The wires' colour: higher is brighter.", "1.2 kHz to 6 kHz"],
      ["BEND", "How far the shell falls at the hit.", "0-100 %"],
      ["BODY", "The shell's tone.", "0-100 %"],
      ["SNAP", "The shell's sharp transient.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "BONK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A small circuit tom: a tone that glides down onto its note, a strike and a burst of noise.",
    knobs: [
      ["TUNE", "The note the tom settles on.", "60 Hz to 400 Hz"],
      ["DECAY", "How long the tom rings.", "30 ms to 1.5 s"],
      ["GLIDE", "How far above TUNE the tom starts.", "0-100 %"],
      ["GTIME", "How fast it glides down.", "5 ms to 300 ms"],
      ["STRIKE", "The strike's tone at the hit.", "0-100 %"],
      ["SNAP", "The burst of noise at the hit.", "0-100 %"],
      ["TONE", "The noise's colour: higher is brighter.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "BLOOM", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A deep circuit kick: a resonator whose own feedback makes the long boom. Six knobs.",
    knobs: [
      ["TUNE", "The kick's pitch.", "30 Hz to 120 Hz"],
      ["DECAY", "How long it booms (the feedback's strength).", "0-100 %"],
      ["TONE", "The output's low-pass: higher is brighter.", "0-100 %"],
      ["ATTACK", "The punch at the hit, with a click.", "0-100 %"],
      ["BEND", "How much the pitch sags while it rings loud.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "SHOT", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit snare: two tuned shells with snappy noise. Seven knobs.",
    knobs: [
      ["TUNE", "The lower shell's pitch; the upper follows.", "90 Hz to 350 Hz"],
      ["DECAY", "How long the shells and the noise ring.", "0-100 %"],
      ["SNAPPY", "The noise's level.", "0-100 %"],
      ["TONE", "The balance of the lower and the upper shell.", "0-100 %"],
      ["HPF", "The noise's high-pass: higher is thinner.", "500 Hz to 6 kHz"],
      ["BODY", "The shells' level.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "CROWD", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit clap: quick hands, then the main clap and a room.",
    knobs: [
      ["TUNE", "The band the noise is in.", "400 Hz to 2.5 kHz"],
      ["DECAY", "How long the main clap and the room last.", "100 ms to 1.5 s"],
      ["SPREAD", "The time between the hands.", "3 ms to 30 ms"],
      ["COUNT", "How many quick hands before the main clap.", "1 to 6"],
      ["RES", "The band's narrowness.", "0-100 %"],
      ["TAIL", "The room's level.", "0-100 %"],
      ["HPF", "A high-pass on the output: higher is thinner.", "200 Hz to 3 kHz"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "DONK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit cowbell: two square tones through a band.",
    knobs: [
      ["TUNE", "The upper tone's pitch; the lower follows.", "400 Hz to 1.6 kHz"],
      ["DECAY", "How long the body rings.", "30 ms to 1 s"],
      ["CLANK", "The bright strike at the hit.", "0-100 %"],
      ["TONE", "The band's centre.", "400 Hz to 2 kHz"],
      ["RES", "The band's narrowness.", "0-100 %"],
      ["EDGE", "The square tones' sharp edges, mixed in.", "0-100 %"],
      ["DETUNE", "Moves the lower tone.", "-12 to +12 semitones"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "PLUNK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit tom: a struck resonator with the head's noise. Seven knobs.",
    knobs: [
      ["TUNE", "The tom's pitch.", "50 Hz to 400 Hz"],
      ["DECAY", "How long the tom rings.", "40 ms to 2 s"],
      ["PITCH", "How much the pitch bends up at the hit.", "0-100 %"],
      ["SKIN", "The head's noise at the hit.", "0-100 %"],
      ["STRIKE", "How hard the strike is.", "0-100 %"],
      ["TONE", "The strike's brightness.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "PALM", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit conga: the tom's circuit tuned higher, with a brighter strike and no head noise unless SKIN adds it. Seven knobs.",
    knobs: [
      ["TUNE", "The conga's pitch.", "120 Hz to 700 Hz"],
      ["DECAY", "How long the conga rings.", "40 ms to 2 s"],
      ["PITCH", "How much the pitch bends up at the hit.", "0-100 %"],
      ["SKIN", "Adds the head's noise at the hit.", "0-100 %"],
      ["STRIKE", "How hard the strike is.", "0-100 %"],
      ["TONE", "The strike's brightness.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "SNICK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A closed hi-hat: a recorded hit from the first kit, played short. Six knobs. It and the open hats cut each other as one hi-hat.",
    knobs: [
      ["TUNE", "The recording's pitch (and its speed).", "-24 to +24 semitones"],
      ["DECAY", "How long it rings before it is gone.", "10 ms to 500 ms"],
      ["TONE", "Under 50 %: darker. Over 50 %: thinner, the lows taken out.", "0-100 %"],
      ["START", "Starts the hit later in the recording: a softer edge.", "0-100 %"],
      ["HOLD", "Holds full level for up to 0.25 s before DECAY.", "0-100 %"],
      ["DRIVE", "Saturation. Clean at 0.", "0-100 %"]] },
  { n: "FIZZ", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "An open hi-hat: the same recording as SNICK, let ring. Six knobs.",
    knobs: [
      ["TUNE", "The recording's pitch (and its speed).", "-24 to +24 semitones"],
      ["DECAY", "How long it rings before it is gone.", "20 ms to 2 s"],
      ["TONE", "Under 50 %: darker. Over 50 %: thinner, the lows taken out.", "0-100 %"],
      ["START", "Starts the hit later in the recording: a softer edge.", "0-100 %"],
      ["HOLD", "Holds full level for up to 0.25 s before DECAY.", "0-100 %"],
      ["DRIVE", "Saturation. Clean at 0.", "0-100 %"]] },
  { n: "CHICK", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit closed hi-hat from the third kit: six square tones through the circuit's filters, gated by its envelope.",
    knobs: [
      ["TUNE", "The pitch of the six tones.", "-24 to +24 semitones"],
      ["DECAY", "How long the hat rings.", "30 ms to 500 ms"],
      ["TONE", "The top's brightness.", "0-100 %"],
      ["HPF", "The high-pass under the hat: higher is thinner.", "0-100 %"],
      ["RES", "The ring at that high-pass's corner.", "0-100 %"],
      ["ATTACK", "How fast the hat rises: up for a softer start.", "0.1 ms to 20 ms"],
      ["BODY", "Lets lower metal through: a fuller hat.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
  { n: "SWISH", fam: "CIRCUIT", pic: ["fw/sel_kit_circuit", "The family's picture: PUNCH, a CIRCUIT model, on the SEL page"],
    what: "A circuit open hi-hat: CHICK's tones, held, then let go in a straight fade.",
    knobs: [
      ["TUNE", "The pitch of the six tones.", "-24 to +24 semitones"],
      ["DECAY", "How long the hat rings.", "80 ms to 1.5 s"],
      ["TONE", "The top's brightness.", "0-100 %"],
      ["HPF", "The high-pass under the hat: higher is thinner.", "0-100 %"],
      ["RES", "The ring at that high-pass's corner.", "0-100 %"],
      ["HOLD", "How much of DECAY it stays at full level before the fade.", "0-100 %"],
      ["BODY", "Lets lower metal through: a fuller hat.", "0-100 %"],
      ["DRIVE", "The circuit's own saturation. Clean at 0.", "0-100 %"]] },
];
const DFAMS = ["CLASSIC", "ANALOG", "FM DRUM", "MODAL", "FX", "CIRCUIT"];

const FKITS = [["BOOM", "A long, deep kick with a slow sweep, a fat snare and a wide clap."],
  ["DUSTY", "Dark and short: a knocking kick, a muffled snare, a snap and soft hats."],
  ["CRISP", "Tight and bright: a clicky kick, a cracking snare and sharp hats."],
  ["LATIN", "Hand percussion spread across the stereo field, over a soft kick."],
  ["CIRCUIT", "ANALOG models: a long thumping kick with a little clip, a ringing snare, toms and a boom under it."],
  ["FM BITS", "FM DRUM models: a zapping kick, a bright snare, glassy hats, toms and a ringing cymbal."],
  ["MODAL", "MODAL models: a two-tone kick, a wired snare, shell toms, a rim, seeds and a bronze cymbal."],
  ["MIXTAPE", "The families mixed: an ANALOG kick and open hat, a MODAL snare and an FM DRUM closed hat, which choke each other as one hi-hat."],
  ["SFX", "The seven FX models (a laser, a siren, an air horn, a riser, game blips, an alarm and an impact) over a kick, a snare, a hat and a clap."]];
const KITS = FKITS.map(([n]) => n);

/* ------------------------------------------------------------------ FX (app/src/fx) */
const INSERTS = [
  ["DRIVE", [["SAT", "Soft saturation that warms and thickens the sound. MODE picks TAPE or TUBE; DRIVE goes up to 30 dB.", "DRIVE TONE BIAS MODE MIX LEVEL"],
             ["CLIP", "A clipper that flattens the peaks at CEIL. MODE SMOOTH keeps it clean, GRIT keeps the aliasing.", "DRIVE CEIL KNEE MODE MIX"],
             ["CRUSH", "Lowers the bit depth and the sample rate for an aliased crunch. RATE goes down to 300 Hz.", "BITS RATE MIX"],
             ["FUZZ", "A fuzz, an octave-up rectifier or a wavefolder, picked with MODE. GATE makes dying notes sputter.", "MODE DRIVE SHAPE TONE GATE MIX LEVEL"]]],
  ["DYNAMICS", [["COMP", "A compressor that evens out the level. MODE picks PEAK, RMS or PUNCH; MIX under 100 blends in the dry sound.", "THRESH RATIO ATTACK RELEASE MAKEUP MIX MODE"],
                ["DUCK", "Lowers the track when another track or a kit sound plays. SOURCE picks what it listens to; it starts on kit 1's kick.", "SOURCE DEPTH ATTACK HOLD RELEASE CURVE MODE"],
                ["TRANSIENT", "Makes hits snappier or softer and tails longer or shorter. ATTACK and SUSTN boost above 0 and cut below.", "ATTACK SUSTN SPEED CLIP MIX OUT"]]],
  ["TONE", [["EQ3", "A three-band EQ: a low shelf, a mid peak and a high shelf, each up to 15 dB up or down.", "LOW LFREQ MID MFREQ MID Q HIGH HFREQ"],
            ["DJ FILTER", "A one-knob DJ filter. FILTER left of centre is a low-pass, right of centre a high-pass; the centre leaves the sound as it is.", "FILTER RESO"]]],
  ["MOTION", [["CHORUS", "A chorus that thickens and widens the sound. FDBK pushes it toward a flanger.", "RATE DEPTH WIDTH VOICES FDBK MIX"],
              ["PHASER", "A phaser that sweeps notches through the sound. RATE follows the song (4 BAR to 1/32) or runs free in Hz; STAGES sets 4 to 12.", "RATE DEPTH CENTER FDBK STAGES STEREO MIX"],
              ["GATE", "Chops the volume in time with the song. MODE GATE plays a 16-step pattern, TREM pulses the level, PAN moves it from side to side.", "MODE RATE PATTRN SHAPE DEPTH SWING SMOOTH"],
              ["RING", "A ring modulator for metallic, bell-like tones; MODE AM keeps the original under it. At a low FREQ it becomes a tremolo.", "FREQ FINE KEY MODE SHAPE SWEEP MIX"]]],
  ["LO-FI", [["TAPE", "Tape character: wow, flutter, saturation and hiss. AGE darkens the sound and thins the lows.", "WOW FLUTTR SAT HISS AGE MIX"],
             ["VINYL", "Record noise: crackle, pops and rumble. WEAR narrows and dulls the sound.", "CRACKL POPS WEAR RUMBLE HISS"],
             ["SAMPLER", "The colour of an old sampler: fewer bits and a lower rate, filtered dark rather than aliased. SPEED darkens it further and keeps the pitch.", "BITS RATE SPEED DRIVE NOISE MIX"],
             ["CODEC", "After SAMPLER in LO-FI. Try a kit or a held chord. Set KNOB2 AMOUNT to 60 %, KNOB3 GLITCH to 0 % and KNOB4 MIX to 100 %. Listen for the shimmer. Push AMOUNT to 80 %, then 100 %, for more grain on the hats. Raise GLITCH for short dropouts. Lower MIX for cleaner attacks or turn it to 0 % to compare with the dry sound.", "AMOUNT GLITCH MIX"]]],
];
/* the names as the FM-1 spells them (fx.h FXP_NAMES); the values in the order the knobs show them (closed up: a
 * punch-in with three values has them on KNOB1-KNOB3) */
const PINS = [
  ["PAGE 1", [["STUTTER", "Repeats a short slice of the sound in time. RATE sets the slice length; PITCH shifts each repeat.", "RATE DECAY PITCH MIX"],
    ["TAPSTOP", "A tape stop: slows the sound to a stop like a tape machine losing power. TIME sets how long it takes.", "TIME CURVE DARK MIX"],
    ["LOWPASS", "A DJ low-pass filter that glides in to CUTOFF when you press it. Turn CUTOFF while holding to sweep.", "CUTOFF RESO MIX"],
    ["HIPASS", "A DJ high-pass filter that glides in to CUTOFF when you press it. Turn CUTOFF while holding to sweep.", "CUTOFF RESO MIX"],
    ["CRUSH", "A bitcrusher: lowers the bit depth and the sample rate for a crunchy, aliased sound. JITTER makes the rate unsteady.", "BITS RATE JITTER MIX"],
    ["BRAKE", "Slows the sound to a stop like a turntable's platter. WOW makes the platter wobble as it slows.", "TIME DARK WOW MIX"],
    ["CHOP", "A gate: chops the sound on and off in time. RATE sets the speed, DUTY how long each chop stays open.", "RATE DUTY EDGE DEPTH"],
    ["DROP", "Dives the pitch down. DROP sets how far, 1 to 24 semitones.", "TIME DROP CURVE MIX"],
    ["FREEZE", "An echo that holds: catches a slice of the sound and loops it while you hold. DARKEN makes each pass duller.", "SIZE LEVEL DARKEN DRY"],
    ["REVERSE", "Plays the sound backwards, one slice at a time. SWELL makes each slice rise in.", "SIZE SWELL TONE MIX"],
    ["RADIO", "Squeezes the sound into a small, distorted radio band. BAND moves the band; NOISE adds static.", "BAND NOISE MIX"],
    ["PUMP", "Dips the volume in time, like a kick pushing a compressor. OFFSET moves the dip within the beat.", "RATE SHAPE OFFSET DEPTH"],
    ["OCT DN", "Adds a copy one or two octaves below. LEVEL sets the copy, DRY the original.", "LEVEL TONE OCT DRY"],
    ["WOBBLE", "Bends the pitch up and down in time, like a warped record. SHAPE picks SINE, TRI or RANDOM.", "RATE DEPTH SHAPE MIX"],
    ["HALF", "Half time: slows the sound down an 8th note at a time, starting on each beat. SPEED picks 1/2, 1/3 or 1/4 of the speed.", "SPEED TONE MIX"],
    ["ROLL", "Repeats the sound as a drum roll that can speed up. PATTRN picks the roll; RISE pitches it up over a bar.", "PATTRN START RISE FADE"]]],
  ["PAGE 2", [["SCRATCH", "Scratches what just played back and forth, in time. STYLE picks BABY, CHIRP or TRANS.", "RATE DEPTH STYLE MIX"],
    ["BK SPIN", "A backspin: spins what just played backwards to a stop, like a record pulled back. SPEED sets how fast.", "TIME SPEED CURVE MIX"],
    ["SPIN-UP", "Brings the sound up from a stop to full speed. MODE RELEASE holds it stopped until you let go.", "TIME MODE DARK MIX"],
    ["THROW", "Throws the sound into the delay with its feedback up; the echoes ring on after you let go.", "SEND FDBK TONE TIME"],
    ["WASH", "Throws the sound into the reverb with a longer decay; the tail rings on after you let go.", "SEND DECAY DAMP DRY"],
    ["ECH OUT", "An echo out: throws the moment into the echoes and cuts the dry sound, so only the tails go on. SPACE picks delay or reverb.", "TAIL THROW SPACE CUT"],
    ["RISER", "A build-up: a rising noise band while the sound pitches up and thins out. TIME sets its length.", "TIME NOISE PITCH FILTER"],
    ["KILL L", "Cuts the lows below FREQ, like a DJ mixer's isolator.", "FREQ DEPTH RESO"],
    ["KILL M", "Cuts the mids between LOW and HIGH, like a DJ mixer's isolator.", "LOW HIGH DEPTH"],
    ["KILL H", "Cuts the highs above FREQ, like a DJ mixer's isolator.", "FREQ DEPTH RESO"],
    ["JET", "A flanger: a sweeping, jet-like whoosh in time with the song.", "RATE DEPTH FDBK MIX"],
    ["VOWEL", "Shapes the sound into a vowel, A E I O U, by hand. SHIFT changes the size of the throat.", "VOWEL RESO SHIFT MIX"],
    ["RING", "Ring modulation for metallic tones. SWEEP moves the frequency over a bar.", "FREQ SWEEP SHAPE MIX"],
    ["GRAIN", "Breaks the sound into small grains and smears them. PITCH jitters each grain's pitch.", "SIZE SPREAD PITCH MIX"],
    ["OCT UP", "Adds a copy one or two octaves above. LEVEL sets the copy, DRY the original.", "LEVEL TONE OCT DRY"],
    ["DOUBLE", "Double time: plays each 8th note twice at double speed, an octave up, in time with the song.", "TONE MIX"]]],
];

/* ------------------------------------------------------------------ COMBOS */
const COMBOS = [
  ["MOVE AROUND", [["[ALGORITHM]", "Picks the track, 1 to 12."], ["[PRESETS]", "Picks the pattern, A1 to D16. While playing, it starts when the current pattern ends."],
    ["[SELECT]", "Steps through every bank of the page, four values a bank."], ["[KNOB1-KNOB4]", "Change the four values shown at the bottom of the screen."],
    ["[SEL] [ENV] [LFO] [GLO] [EDIT] [ARP]", "Opens that page. Pressed again on its own page, jumps to its next section's first bank, and comes round to the first."],
    ["[FX] (tap)", "Opens the FX page. Tapped again there, jumps to its next section: INSERT 1, INSERT 2, DELAY, REVERB."],
    ["[HOME] (tap)", "Opens the MIXER from any page. Tapped again, goes back to the page you came from."],
    ["{SEL} + [white 1-12]", "Goes to that track, on its SEL page. No step is set and no note plays."],
    ["{HOME} + [white 13-16]", "Picks the pattern's bank, A to D. The number stays: A5 becomes C5."],
    ["[MASTER]", "Sets the output volume."]]],
  ["MIXER", [["[HOME] (tap)", "Opens the MIXER: all 12 tracks with their meters."], ["[SELECT] (MIXER)", "Picks the row: LEVEL, PAN, DLY SEND or REV SEND."],
    ["[KNOB1-KNOB4] (MIXER)", "Set the row's value for four tracks: 1-4, 5-8 or 9-12, the four that hold the selected track."],
    ["[ALGORITHM] (MIXER)", "Picks the track, and with it the four tracks on the knobs."],
    ["{Step} + [knob] (MIXER)", "Locks the value on the held steps, with the selected track's knob. The other three say LOCK, TRACK 2 ONLY."]]],
  ["PLAY", [["[PLAY]", "Starts and stops the pattern. Following MIDI clock in, the clock starts it instead."], ["[REC]", "Arms live recording, and makes the keys play notes (REC ON, PLAY KEYS). Pressed again, the keys are steps again."],
    ["[SEQ]", "Switches the white keys between step entry and playing notes."],
    ["[SEQ] with [REC] on", "Back to step entry while REC stays on. The keys then stay as you set them."],
    ["[OCT-] / [OCT+]", "In step entry, the previous or next 16 steps. When playing notes, an octave down or up; the screen says the octave."],
    ["[OCT-] / [OCT+] (22-sound kit, playing notes)", "Switches the keys between sounds 1-11 and 12-22."]]],
  ["STEPS + LOCKS", [["[White key] (step entry)", "A tap switches the step on or off, at full velocity."], ["[Black key] (KIT)", "Picks the sound to edit and plays it."],
    ["[OCT-] + [OCT+] (22-sound kit, step entry)", "Switches the black keys between sounds 1-11 and 12-22."],
    ["{Step} + [KNOB1-KNOB4]", "Locks the value on the held steps (a p-lock). A step with no trig gets one."],
    ["{SAVE} + [knob]", "Clears that knob's locks: on the held steps, or on every step when none are held."],
    ["{Step} + [NOTE]", "On the EDIT page (KNOB1): gives the held steps their own note. Stopped, you hear it. On a KIT track KNOB1 is ACCENT."],
    ["[NOTE], no step held", "On the EDIT page (KNOB1): sets the note of the last step you touched, and of the next step you tap."],
    ["{Step} + [RATE]", "On GLO's LO-FI bank (KNOB1): plays that one note at 22 or 11 kHz."],
    ["[EDIT] + [KNOB1-KNOB4]", "Sets the held steps', or else the last touched step's, NOTE VEL NOTE LEN MICRO, then PROB COND RATCH RAMP, then ACCENT and SLIDE (a melodic track: SLIDE holds the note into the next one). The GEN banks preview a new lane at once: TYPE (EUCLID, EVERY, RANDOM, MAP or BREAK) with its knobs (MAP: X, Y and DENSITY write the kit's kick, snare and hats; BREAK: STYLE, BUSY and GHOST), SHIFT REVERSE INVERT MUTATE, then HATS on a KIT (STRONG SOFT GHOST ACCENT) or a notes TYPE (RANDOM, LOOP or LEARN) with its knobs. Tap SAVE to commit the preview; leave the GEN banks to undo it."],
    ["[REC] on, playing + [knob]", "Records the knob's move as locks on the steps that have a note (REC LOCK). It never adds notes: with none, NO NOTES."]]],
  ["SOUND", [["{SEL} + [PRESETS]", "On a KIT track, loads the kits one by one; before the first is EDITED (your kit as it was), then the engine list. On other tracks, opens the engine list."],
    ["[SEL], the page's button or a [white key]", "Confirms the engine, the insert type or the drum model under the cursor."],
    ["Another knob or button, or 8 s", "Cancels the engine, insert type or drum model list. Nothing changes: the old drum model is back with its knobs as they were."],
    ["[GLO] ENGINE bank, [KNOB1]", "Opens the engine list for the selected track."],
    ["{SEL} + [SAVE] (KIT)", "Names the kit and saves it in one of 10 user slots."],
    ["{SEL} + [OCT+] (KIT, an FX sound)", "ROLL: gives the selected sound effect new random settings. The screen says ROLL and the sound's name."],
    ["{SEL} + [OCT-] (KIT, an FX sound)", "ROLL BACK: brings back the sound from before the last ROLL. Again: the rolled one."],
    ["[SEL] again", "Jumps to TUNE, the last bank: PITCH (-24 to +24 semitones) and FINE (-100 to +100 cents). On a KIT: DRUM, MIX, then KIT."],
    ["[SELECT] to DRUM 9-12 (KIT, an FX sound)", "Four more knobs of a sound effect, on a third DRUM bank. Other drums do not have it."],
    ["[SEL] KIT bank (KIT)", "The selected sound's MODEL (a list, chosen by ear), the whole kit's PITCH and FINE, and its SIZE (11 or 22 sounds)."],
    ["[SEL] MIX bank (KIT)", "The selected sound's LEVEL, PAN, DLY SEND (delay) and REV SEND (reverb)."],
    ["[FX] INSERT 1 or INSERT 2, [KNOB1]", "Browses TYPE. HEAR previews the insert. Press SEL to keep it."]]],
  ["RECORD", [["[REC], then [PLAY] (stopped)", "Plays the count-in, then records from step 1."], ["[REC] (playing)", "Starts recording at once, with no count-in."],
    ["[GLO] TEMPO bank", "BPM, the CLICK, its LEVEL and COUNT-IN."], ["[GLO] GROOVE bank", "SWING, the track's TRK SWING, QUANT and STRENGTH."],
    ["{HOME} + [black 10]", "Moves the selected track's notes toward the QUANT grid."]]],
  ["LIVE CHORD + STRUM + ARP", [["[ARP]", "The LIVE CHORD bank: CHORD, NOTES, VOICING and INVERT."],
    ["[ARP] again", "The STRUM bank: TIME, MODE, SHAPE and HUMAN."],
    ["[ARP] a third time", "The LIVE ARP bank: ARP (OFF, ON or LATCH), MODE (UP, DOWN, UPDN, RAND, ORDER, CONV, DIVG, PINKY, THUMB, WALK), RATE and OCTAVES."],
    ["[ARP] a fourth time", "The GATE+TAPER bank: the arp's GATE and the strum's TAPER."],
    ["[ARP] a fifth time", "The FOLLOW bank: FOLLOW (OFF, a track, or COND) and FIT (ROOT or TONES)."]]],
  ["HOLD HOME", [["{HOME} + [white 1-12]", "Mutes or unmutes tracks 1-12."], ["{HOME} + [OCT-]", "The SOLO page: white keys 1-12 solo the tracks."],
    ["{HOME} + [OCT+]", "The kit's SOUNDS page: black keys 1-11 mute its sounds, white keys 1-11 solo them."],
    ["{HOME} + [white 13-16]", "The pattern's bank, A to D, its number kept. While playing, it starts when the current pattern ends."],
    ["{HOME} + [black 1]", "Tap tempo. The screen says the tempo your taps made."], ["{HOME} + [black 2]", "Copies the held step, or else the 16 steps on show."],
    ["{HOME} + [black 3]", "Copies the whole pattern."], ["{HOME} + [black 4]", "Pastes what you copied."], ["{HOME} + [black 5]", "Takes back the last edit."],
    ["{HOME} + [black 6]", "Doubles the selected track (SCOPE ALL: every track) of 32 steps or fewer: twice the length, its steps repeated."],
    ["{HOME} + [black 7]", "Clears the selected track's steps."], ["{HOME} + [black 8]", "Switches fill on or off."],
    ["{HOME} + [black 9]", "Clears every track's steps in the pattern. The sounds and the mix stay."],
    ["{HOME} + [black 10]", "Quantises the selected track, or only its held steps."],
    ["{HOME} + [black 11]", "RESET ALL. Stop first. It asks once: black 11 again resets the pattern you are on and every track's sound, mixer and FX."],
    ["{HOME} + [KNOB1-KNOB4]", "BPM, SWING, and the selected track's LEN and RESET (SCOPE ALL: every track's)."],
    ["{HOME} + {SEQ} + a mute", "Uses the opposite MUTE AT timing for that tap."], ["{HOME} + [SAVE]", "Opens the project picker."]]],
  ["PUNCH-INS", [["{FX} + {white 1-16}", "Plays that effect while the key is held."], ["{FX} over 2 s", "Latches the layer open. A tap of [FX] closes it."],
    ["{FX} + [OCT+] / [OCT-]", "Page 2 or page 1 of the punch-ins."], ["{FX} + [ALGORITHM]", "Where the punch-ins play: MASTER or one of tracks 1-12. From MASTER, the first click right is the track you are on."],
    ["{FX} + [KNOB1-KNOB4]", "The values of the punch-in held or touched last."],
    ["{FX} with [REC] on, playing", "Records the punch-ins you play into the pattern's step-FX lane."],
    ["{FX} + [black 7]", "Clears the step-FX lane."], ["{FX}, a punch-in, then [SEQ]", "Shows its step-FX lane on the white keys. [SEQ] again goes back."]]],
  ["SONG", [["[GLO] until the title says CHAIN", "The CHAIN bank: CHAIN, LENGTH, ENTRY and PATTERN."],
    ["[PRESETS], then [KNOB2] right", "Adds the pattern on PRESETS to the end of the chain."], ["[KNOB2] left", "Removes the chain's last entry."],
    ["[KNOB1] ON, then [PLAY]", "Plays the chain from its first entry, round and round."]]],
  ["PROJECTS", [["[SAVE] (stopped)", "Saves the project to its slot."],
    ["[SAVE] (playing)", "SAVES AT STOP queues the save. Tap [SAVE] during the slow blink to cancel. Check for REPLACE SLOT? at the stop."],
    ["{HOME} + [SAVE]", "Opens the project picker, with SAVE chosen."],
    ["[PRESETS] or [KNOB1] (picker)", "Picks the slot, 01 to 04."], ["[KNOB2] (picker)", "Picks LOAD, SAVE, NEW or CLEAR."],
    ["[SAVE] (picker)", "Runs the selected action. If asked, check the slot and action. Tap [SAVE] again to confirm or [HOME] to cancel."]]],
  ["GLO", [["[GLO] again", "The next section's first bank: TRACK, TEMPO, MASTER 1, CHAIN, DEVICE, then TRACK again. [SELECT] walks every bank."],
    ["[GLO] TRACK bank", "The track's LEN, RESET and SPEED, then SCOPE: TRACK or ALL."],
    ["[GLO] ENGINE bank", "The track's ENGINE and OUT (INT or MIDI), a MIDI track's CHAN, and BEND RNG."],
    ["[GLO] LO-FI bank", "The track's RATE and GRIT, then the project's GLB RATE and GLB GRIT."],
    ["[GLO] TEMPO bank", "BPM, CLICK, the click's LEVEL and COUNT-IN."],
    ["[GLO] GROOVE bank", "SWING, TRK SWING (the track's own), QUANT and STRENGTH."],
    ["[GLO] FEEL bank", "TYPE (the swing's shape: STRAIGHT, 16 SHUF, 8 SHUF, TRIPLET, LAZY, DRUNK), TRK TYPE (the track's own; GLB follows TYPE) and LOCK (the track's dice repeat every loop)."],
    ["[GLO] KEY+TIME bank", "SCALE and ROOT, then the pattern's BEATS and UNIT (its time signature)."],
    ["[GLO] COND bank", "The pattern's chord progression: CHORD (which one), ROOT, TYPE and LEN."],
    ["[GLO] PERFORM bank", "MUTE AT (when a mute lands), MUTES (PROJECT, or PATTERN for mutes of its own in every pattern), KEY VEL (PLAYED, or 1-127 for every key) and KEYS."],
    ["[GLO] MIDI bank", "CLOCK, CLK OUT, CLK OFS and PRG CHG."],
    ["[GLO] MASTER 1 to COMP + LIMIT", "The master's two inserts, its EQ, its compressor and its limiter: seven banks."],
    ["[GLO] CHAIN bank", "CHAIN, LENGTH, ENTRY and PATTERN: the song's chain."],
    ["[GLO] DEVICE bank", "CPU MODE plus XRUN, STEAL, CORES and the most recent warning."]]],
];

/* ------------------------------------------------------------------ EDIT IN YOUR BROWSER (the REMOTE pad, web/site/editor)
 * ED_OPEN: how to open it; ED_VIEWS: one entry a view, [view, its tab's letter, what it shows, a capture "ed/NAME"
 * or null, its alt, steps [what you do, what happens]]; ED_KEYS: the keyboard. Words as editor.js prints them. */
const ED_OPEN = [
  ["Plug the FM-1 into the computer with a USB data cable and switch it on.", "It plays as always: the editor never stops it."],
  ["Press [LINK] at the top of this page.", "The line beside it says The FM-1 is linked and runs r10.groove 1.0.0."],
  ["Press the [REMOTE] pad.", "The editor opens on GRID. The top bar says LINKED once it has read the FM-1."],
  ["Press [SAVE] on the FM-1 when you want to keep your edits.", "The editor changes the FM-1's project as its own keys do; saving stays on the FM-1."],
];
const ED_VIEWS = [
  ["ANY VIEW", "", "The top bar (PLAY, the pattern, BPM, SWING, KEY, SCALE, UNDO), the row of track chips under the view tabs and every knob work the same in each view.", null, "",
    [["Click [PLAY], or press the space bar.", "The FM-1 plays or stops. In GRID and ROLL the step playing lights up in each row."],
     ["Click a track chip (1 to 12) under the view tabs.", "The FM-1 selects that track too, and the pages below show its sound."],
     ["Drag a knob up or down, or click its − or +.", "The value changes on the FM-1 as you move. Hold Shift while dragging for fine steps."],
     ["Double-click a value, type a new one (2.5k, 120ms, C3, 45%), then press Enter.", "The value is set as typed. Esc leaves it as it was."],
     ["Alt-click a knob or its name (Alt is Option on some keyboards), or right-click it and choose Reset to default.", "It goes back to its default."],
     ["Pick KEY and SCALE in the top bar.", "The pattern's key and scale change on the FM-1, as on GLO's KEY+TIME bank."],
     ["Click [UNDO], or press Cmd + Z (Ctrl + Z).", "The FM-1 takes back the last pattern edit, such as a note move. Undo does not restore a sound or tempo change."]]],
  ["GRID", "G", "Every track of the pattern the FM-1 plays, one row each, 16 steps a page. The selected track's pages sit below.", "ed/grid", "GRID: the twelve tracks as rows of steps, LEN and SPEED in each row, the STEP FX row last; BASS's step 1 held: the LOCKING STEP bar, and the strip below with its NOTE, VEL, NOTE LEN, MICRO and the rest",
    [["Click a step.", "It turns on or off, on the FM-1 too."],
     ["Drag a step that plays up or down.", "Its velocity follows: the readout says VEL and the number."],
     ["Drag a step that plays sideways.", "Its note gets longer or shorter: the readout says LEN."],
     ["Alt-drag a step sideways.", "It moves off the beat: the readout says MICRO, and its bar shifts in its cell."],
     ["Press and hold a step, and turn a knob below while you hold it.", "The knob sets a lock on that step only. Let go and the hold ends."],
     ["Shift-click a step.", "It stays held: a bar says LOCKING STEP, and the strip above the knobs shows the step's own values: NOTE, VEL, NOTE LEN, MICRO, PROB, COND, RATCH and RAMP. Esc, or a click on the grid away from it, lets it go."],
     ["While a step is held, turn knobs, type values, pick from lists or switch the page tabs below.", "The step stays held and each change is a lock on that step only."],
     ["Double-click NOTE in the strip of a held step, type a note such as D#3, then press Enter.", "The step plays that note (a NOTE lock; a chord moves as a whole), and its name in the grid gets a tan frame."],
     ["Cmd-drag across steps (Ctrl-drag), or Cmd-click them one by one.", "They are picked: drag one to move them all, up or down for their VEL, Delete takes them off."],
     ["Point at a step and press Delete (Backspace).", "The step turns off."],
     ["Click − or + beside a track's LEN, or drag the bar after its last step.", "The track gets shorter or longer. Past 16 steps, the PAGE buttons 1 to 4 show the rest; FOLLOW turns them with the playhead."],
     ["Click ½ or ×2 beside LEN.", "½ plays half the steps (the rest are kept for later); ×2 plays the steps twice, up to 64."],
     ["Pick a SPEED in a track's row.", "The track's steps go by faster or slower, 1/8x to 2x."],
     ["Click the triangle beside a kit's name.", "Its sounds fold into one row, or open into a row each."],
     ["Right-click a step or a track's name.", "A menu clears its locks, turns the step off, or halves or doubles the track."]]],
  ["STEP FX", "G", "The last row of GRID: the pattern's step-FX lane, punch-ins placed on steps. Each one is a block, coloured by its family.", "ed/fxlane_open", "GRID's STEP FX lane opened: a row for each punch-in in the pattern, their blocks over the steps, + ADD under them",
    [["Drag across steps in the STEP FX row, then pick a punch-in from the list.", "A block with its name sits over those steps: it plays there, on the FM-1 too."],
     ["Click inside a block, past its first step.", "It is selected: its K1 to K4 and the TARGET show above the knobs."],
     ["Drag a selected block, or one of its edges.", "It moves, or gets longer or shorter. Red means the FM-1 cannot take it there."],
     ["Click a block on its first step, or point at it and press Delete.", "The block is gone."],
     ["Right-click a block and choose Change punch-in.", "The block plays the one you pick instead."],
     ["Click the triangle beside STEP FX.", "Each punch-in gets a row of its own; drag across a row to place that one. + ADD gives another punch-in a row."]]],
  ["ROLL", "R", "The selected track's notes as a piano roll: a row a pitch, a column a step. A KIT track has no roll: its drums are edited in GRID.", "ed/roll", "ROLL: a keys track's notes as bars on a piano roll, the rows in key lighter, the VEL lane under it",
    [["Click [ROLL], or double-click a track's name in GRID.", "The selected track's notes show as bars, as long as they play."],
     ["Click an empty place.", "A note goes there, on that step and pitch."],
     ["Drag a note up or down, or sideways.", "It changes pitch (the readout names the note) or moves to another step. A chord's notes move one by one."],
     ["Drag a note's right end, the white mark.", "The note gets longer or shorter. A chord's notes share one length."],
     ["Double-click a note.", "The note is gone."],
     ["Scroll down to the VEL lane under the notes, and drag a bar up or down.", "That step's notes play softer or harder."],
     ["Click [GHOSTS].", "The other tracks' notes show faintly behind. Click a ghost note to edit its track."],
     ["Click another track chip, or press Cmd + Up or Down (Ctrl).", "The roll shows that track's notes."],
     ["Turn the mouse wheel over the roll.", "It scrolls through the pitches. Shift + wheel scrolls through the steps."]]],
  ["PAGES", "P", "Every page of the selected track at once: SOUND, ENV, LFO, FX and ARP, with the same knobs as on the FM-1.", "ed/pages", "PAGES: the selected track's SOUND, ENV, LFO, FX and ARP pages side by side",
    [["Click [PAGES].", "Every page of the selected track shows, one after another."],
     ["Click a page's name at the top.", "The view scrolls to that page."],
     ["Select a BASS track, release any held step, then click Felt pick or Wire under BASS sounds.", "The engine settings change immediately. Notes, locks, filters and effects stay in place. Save a copy before trying sounds if you want to keep the old one. KIT and MIDI tracks have no sound buttons."],
     ["Turn any knob.", "The FM-1 changes that value, whatever page it shows."]]],
  ["MIXER", "X", "Twelve strips side by side, then the delay and reverb returns and the master.", "ed/mixer", "MIXER: twelve strips with faders, PAN, DLY and REV knobs, M and S, the returns and the master beside them",
    [["Click [MIXER].", "Each track has a LEVEL fader with its meter, PAN, DLY and REV sends, and M and S."],
     ["Drag a fader or a knob.", "The track's level, pan or send changes on the FM-1."],
     ["Click M or S.", "The track mutes or solos, on the FM-1 too."],
     ["Click the triangle beside a kit's name.", "Each drum gets a narrow strip of its own: level, pan, sends, M and S."],
     ["Turn the knobs under Returns and Master.", "The delay, the reverb and the master chain change, as on the FM-1's FX and GLO pages."]]],
  ["PATTERNS", "T", "The 64 patterns, the chain and the song's settings.", "ed/patterns", "PATTERNS: the 64 patterns A1 to D16, the used ones lit, the chain and the song's settings",
    [["Click [PATTERNS], then a pattern.", "The FM-1 changes to it. While it plays, the new one comes next and starts when the current one ends."],
     ["Click the + button under Chain (it names the pattern you are on), then ON.", "The pattern is added to the chain, and PLAY plays the chain from its first entry."],
     ["Pick another pattern in a chain entry, or click its ×.", "The entry changes, or is removed."],
     ["Turn the knobs under Song.", "The click, the groove, the keys' play settings, MIDI and lo-fi change, as on GLO."]]],
  ["PUNCH", "F", "The 32 punch-ins as pads, on two pages, coloured by family: TIME, FILTER, PITCH, DIRT and SPACE.", "ed/punch", "PUNCH: sixteen punch-in pads with their keys, PAGE 1 and PAGE 2, LATCH, TARGET, and the knobs of the pad played last",
    [["Click [PUNCH], then hold a pad down.", "Its punch-in plays on the FM-1 until you let go."],
     ["Hold a pad's key instead: Q to I and Z to the comma, with Shift for page 2.", "The same punch-in plays while the key is down."],
     ["Turn K1 to K4 under the pads while one plays.", "The punch-in's values change as you hear it."],
     ["Pick a TARGET.", "The punch-ins play on the master, or on one track."],
     ["Click [LATCH], then click a pad.", "It keeps playing until you click it again."],
     ["Press REC on the FM-1 while it plays, then hold pads.", "The punch-ins are recorded into the STEP FX row."]]],
  ["PANEL", "D", "The FM-1's screen, live, in a drawing of its panel, to press its buttons and keys by hand.", "ed/panel", "PANEL: the FM-1's screen live inside a drawing of its panel, the computer keyboard's keys under it",
    [["Click [PANEL], then click a button or key on the drawing.", "The FM-1 does what you click, as if you pressed it."],
     ["Drag a knob on the drawing up or down, or scroll on it.", "The knob turns. MASTER stays on the FM-1 itself."],
     ["Shift-click a button, or switch [HOLD] on and click it.", "It stays held until you click it again: HOME and a key with one mouse."],
     ["Play the keys on the computer keyboard.", "Q to I are white keys 1 to 8 and Z to the comma white keys 9 to 16, with the black keys on the row above each. Space is PLAY, Enter REC, 1 HOME, ` FX, 0 SEQ, - and = OCT- and OCT+."],
     ["Press Esc, or click [RELEASE ALL].", "Everything held is let go."]]],
];
const ED_KEYS = [["Space", "Play or stop"], ["G R P X T F D", "GRID, ROLL, PAGES, MIXER, PATTERNS, PUNCH, PANEL (in PUNCH and PANEL: Alt + the letter)"],
  ["1-9, 0, -, =", "Tracks 1 to 12"], ["Up / Down", "The track, or a kit's sound, above or below"], ["Left / Right", "The step under the cursor"],
  ["Enter", "The cursor's step on or off"], ["H", "Hold the cursor's step for locks (H or Esc lets go)"], ["[ and ]", "The page of steps before or after"],
  ["Delete (Backspace)", "Turn off the picked steps or notes, or the one under the pointer"], ["Alt + Left / Right", "The cursor's step earlier or later (MICRO)"],
  ["Alt + Delete", "The cursor's step loses its locks (Shift + Alt + Delete: the whole track's, asked first)"],
  ["Shift + D / Shift + H", "Double / halve the selected track"], ["M / S", "Mute / solo the selected track or kit sound"],
  ["Cmd + Z (Ctrl + Z)", "UNDO on the FM-1"], ["Cmd + A / Cmd + D (Ctrl)", "Pick every step on the page / pick none"],
  ["Shift + Left / Right", "Move the picked steps a step; in ROLL, Up / Down move picked notes a semitone (Shift: an octave)"],
  ["Esc", "Let go of a held step, then of the picked steps; close a menu"]];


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
  /* "Go deeper": small text links to other parts of the guide (#guide/...: main.js scrolls there, the contents follow) */
  const go = l => `<p class="g-go"><span class="lab">Go deeper</span>${l.map(([t, h]) => `<a href="#guide/${h}" data-go="${esc(h)}">${esc(t)}</a>`).join("")}</p>`;
  const acts = list => `<ol class="g-acts">${list.map(([n, html]) => `<li>${num(n)}<span>${html}</span></li>`).join("")}</ol>`;
  const item = (sec, id, html, cls = "") => `<div class="g-item ${cls}" id="${sid(sec + "-" + id)}" data-sec="${sec}" data-item="${esc(id)}">${html}</div>`;

  /* ---- the sub-entries of the contents: [section, id, name] */
  const SUBS = {
    start: STEPS.map((s, i) => [String(i + 1), s.t, i + 1]),
    controls: LAYERS.map(l => [l.id, l.tab]),
    screen: [["anatomy", "Anatomy"], ["pages", "The pages"]],
    engines: [...ENGINES.map(e => [e.id, e.nm]), ["tune", "Tune + lo-fi"]],
    kit: [["layout", "The kit"], ["kits", "Kits"], ...DFAMS.flatMap(f => [[null, f], ...DMODELS.filter(m => m.fam === f).map(m => [slug(m.n), m.n])])],
    fx: [["chain", "The chain"], ["inserts", "Inserts"], ["sends", "Sends + master"], ["punch", "Punch-ins"]],
    projects: [["saving", "Saving"], ["picker", "Slots + picker"], ["fits", "How much fits"], ["kits", "Kits"], ["own", "The FM-1's own"], ["defaults", "Your defaults"], ["backup", "Back up"], ["update", "Install + update"], ["restore", "Restore a slot"], ["compat", "Older projects"], ["export", "Examples + stems"]],
    editor: [["need", "What you need"], ["open", "Open it"], ...ED_VIEWS.map(([v]) => [slug(v), v]), ["keys", "Keyboard"]],
    combos: COMBOS.map(([g]) => [slug(g), g]),
  };
  const toc = SECTIONS.map(([g, l]) => `<li class="g-tocg"><span class="lab">${esc(g)}</span><ul>${l.map(([id, n]) => `<li class="g-tocs" data-sec="${id}">
      <div class="g-tocrow"><a class="g-tl" href="#guide/${id}" data-sec="${id}">${esc(n)}</a><button type="button" class="g-fold" aria-expanded="false" aria-controls="${sid("sub-" + id)}" aria-label="${esc(n)}: show its parts"><span aria-hidden="true">+</span></button></div>
      <ol class="g-tocsub" id="${sid("sub-" + id)}" hidden>${SUBS[id].map(([sub, name, k]) => sub === null ? `<li class="g-tsh"><span class="lab">${esc(name)}</span></li>` : `<li><a class="g-tl g-ts" href="#guide/${id}/${encodeURIComponent(sub)}" data-sec="${id}" data-item="${esc(sub)}">${k ? num(k, "g-n-s") : ""}${esc(name)}</a></li>`).join("")}</ol>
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
      ${e.id === "kit" ? go([["Every drum model and its knobs", "kit"], ["Kits", "kit/kits"]]) : ""}
      <div class="g-ecols">
        <div class="g-stack">
          ${e.banks.length ? `<span class="lab">SEL banks · K1-K4</span>` : `<span class="lab">SEL · TUNE only</span>`}
          <div class="g-bks">${e.banks.map((b, i) => bank(e.bn ? e.bn[i] : "B" + (i + 1), b)).join("")}${e.id === "kit" ? "" : bank("TUNE", [["PITCH", "±24 st"], ["FINE", "±100 ct"], null, null], "g-tune")}</div>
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
      <div class="lcd g-fw">FW 1.0.0</div>
    </div>

    <section class="g-sec" data-sec="start" id="${sid("start")}" aria-labelledby="${sid("h-start")}">
      <div class="plate g-hero">
        <div class="g-stack">
          <h2 id="${sid("h-start")}">Quick start</h2>
          <p>Make a beat, add bass and keys, then chain two patterns and save your song. Start with ${fmt("[MASTER]")} low. Count both rows of keys from the left.</p>
          <p>The pictures start with factory defaults and an empty project in slot 01. Already making music? Back up your work first, then choose NEW in an empty slot. Use your slot number in step 10.</p>
          ${go([["Install + update", "projects/update"], ["Back up", "projects/backup"], ["Start a new project", "projects/picker"], ["Hear an example", "projects/export"]])}
        </div>
        <div class="chips">${["12 TRACKS", "18 ENGINES", "64 PATTERNS", "4 PROJECTS"].map(c => `<span class="chip">${c}</span>`).join("")}</div>
      </div>
      ${STEPS.map((s, i) => item("start", String(i + 1), `<article class="plate g-step" data-step="${i + 1}" aria-labelledby="${sid("st" + (i + 1))}">
        <header class="g-stephead">${num(i + 1, "g-n-big")}<div><h3 id="${sid("st" + (i + 1))}">${esc(s.t)}</h3><p class="g-sub">${esc(s.sub)}</p></div></header>
        ${fig(() => device(s.shot, `The FM-1 for step ${i + 1}, ${s.t}: ${s.alt}; the controls and the screen's parts this step uses outlined and numbered`, stepItems(s), s.acts.flatMap(([, a]) => a.lit || [])), "g-stepfig")}
        ${acts(s.acts.map(([t, , r], k) => [k + 1, `<span class="g-do">${fmt(t)}</span>${r ? `<span class="g-res">${fmt(r)}</span>` : ""}`]))}
        ${s.go ? go(s.go) : ""}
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
          ${fact("Colours", "Each page has its own colour, on the line under the header: SEL green, ENV sky blue, LFO violet, FX teal, GLO and the MIXER lemon, EDIT tan, ARP slate blue.")}
          ${fact("CPU %", "The figure after CPU: the load of the busier of the two processor cores. It turns orange once the audio has run late since power-on, and flashes while the FM-1 makes room by ending the oldest notes.")}
          ${fact("Battery", "The cell at the top right, after the thin line, and the % beside it are the battery's charge, in steps of 5. On the battery the number only goes down. At 15% and under it turns orange, and at 10% the message LOW BATTERY appears once while the music plays on. Plugged into a computer, a small plug appears left of the cell: the number then reads high while the battery charges, and shows 100% on a full one. Unplug and the battery's own number is back in two seconds. A wall charger or a power bank shows no plug, and the number reads high there too while it charges: unplug, then switch the FM-1 off and on for a fresh number. The number is an estimate.")}
          ${fact("Messages", "Messages appear for a moment over the page; a warning has an orange frame. SAFE START at power-on means the last start failed: an empty project plays, and your saved project is untouched.")}
        </div>
      </div>`)}
      ${item("screen", "pages", `<div class="plate g-stack">
        <h2>The pages</h2>
        <p>Each button in the top row, plus ARP, opens a page; a tap of HOME opens the MIXER. A page holds its settings in banks of four, and its banks stand in sections. Turn SELECT to walk every bank; press the page's button again to jump to the next section. The dots beside the page's name show the banks, grouped by section. The four knobs KNOB1-KNOB4 change the four values shown at the bottom of the screen. Under each card: the page's banks, with a bar between sections.</p>
        <div class="g-cards">${PAGECARDS.map(([im, nm, line, banks, alt]) => `<div class="g-card">${img(im, alt)}<span class="g-cn">${esc(nm)}</span><span>${esc(line)}</span><span class="g-cb">${esc(banks)}</span></div>`).join("")}</div>
      </div>`)}
    </section>

    <section class="g-sec" data-sec="engines" id="${sid("engines")}" aria-labelledby="${sid("h-engines")}">
      <div class="plate g-stack">
        <h2 id="${sid("h-engines")}">Engines</h2>
        <p>An engine is the instrument a track plays. To change it, hold ${fmt("{SEL}")} and turn ${fmt("[PRESETS]")}: a list opens. Confirm with ${fmt("[SEL]")} or any white key; turn another knob to cancel. GLO's ENGINE bank has the same choice on KNOB1 (ENGINE). A new project starts with these twelve tracks:</p>
        <div class="lcd g-tracks" aria-label="A new project's tracks">${DEFAULT_TRACKS.map((t, i) => `<span><span class="g-dim">${i + 1}</span> ${t}</span>`).join("")}</div>
      </div>
      ${EGROUPS.map(g => `<h3 class="g-grp">${esc(g)}</h3>${ENGINES.filter(e => e.grp === g).map(engineHtml).join("")}`).join("")}
      ${item("engines", "tune", `<div class="g-two">
        <div class="plate g-stack">
          <h2>Tune</h2>
          <p>The SEL page's last bank tunes the whole track. Press ${fmt("[SEL]")} again to jump to it.</p>
          <div class="g-bks">${bank("TUNE", [["PITCH", "-24 to +24 semitones"], ["FINE", "-100 to +100 cents"], null, null])}</div>
          ${notes(["On a KIT track the same two knobs are KNOB2 and KNOB3 of the SEL page's KIT bank: they move every drum together.", "A step's own note is NOTE on the EDIT page (KNOB1).", "For a vibrato, set an LFO on the LFO page to DEST FINE, DEPTH about 10 and RATE about 5 Hz."])}
        </div>
        <div class="plate g-stack">
          <h2>Lo-fi rate</h2>
          <p>GLO's LO-FI bank plays a track at a lower sample rate, for an older, grainier sound. It is the third bank of GLO's first section: from TRACK, two clicks of SELECT right.</p>
          <div class="g-bks">${bank("LO-FI", [["RATE", "GLB, 44K, 22K or 11K"], ["GRIT", "GLB, CLEAN or GRIT"], ["GLB RATE", "limit for all tracks"], ["GLB GRIT", "for all tracks"]])}</div>
          ${notes(["GLB follows the project setting on KNOB3 and KNOB4. CLEAN only sounds darker; GRIT keeps the aliased crunch of an old sampler.", "A lower rate also uses less CPU: about two thirds at 22K, half at 11K."])}
        </div>
      </div>`)}
    </section>

    <section class="g-sec" data-sec="kit" id="${sid("kit")}" aria-labelledby="${sid("h-kit")}">
      ${item("kit", "layout", `<div class="plate g-stack">
        <h2 id="${sid("h-kit")}">Drum kit</h2>
        <p>A KIT track plays a drum kit: 11 sounds, one on each black key. Press a black key to hear its sound and select it: the white keys then set that sound's steps, and the SEL page shows its knobs. Each sound can play any of the 71 drum models below, listed by family in the order the MODEL list shows them, each with its own knobs.</p>
        ${go([["All engines", "engines"], ["The KIT engine", "engines/kit"]])}
        <div class="g-anat">
          ${img("fw/kit", "The KIT page: the 11 sounds as pads, the kick selected, its drum and its curves")}
          <div class="g-stack">
            <span class="lab">A new kit · black keys 1-11</span>
            <div class="g-tablebox"><table class="g-ktab"><thead><tr><th>Key</th><th>Sound</th></tr></thead><tbody>${KIT_KEYS.map((k, i) => `<tr><td>Black ${i + 1}</td><td>${esc(k)}</td></tr>`).join("")}</tbody></table></div>
          </div>
        </div>
        <div class="g-bks">${bank("DRUM", [["8-12 KNOBS", "the model's own, on two or three banks"], null, null, null])}${bank("MIX", [["LEVEL", "the sound's level"], ["PAN", "left to right"], ["DLY SEND", "to the delay"], ["REV SEND", "to the reverb"]])}${bank("KIT", [["MODEL", "71 models"], ["PITCH", "the whole kit"], ["FINE", "the whole kit"], ["SIZE", "11 or 22 sounds"]])}</div>
        ${notes(["The SEL page of a KIT has four banks in three sections: DRUM 1-4 and DRUM 5-8, MIX, and KIT. The bank's name stands beside the dots. Turn [SELECT] to walk them, or press [SEL] again to jump to the next section.",
          "A sound effect (the FX models: LASER, SIREN, AIRHORN, RISER, ARCADE, ALARM, IMPACT) has up to twelve knobs. Select it and turn [SELECT] to the third bank: the title says DRUM 9-12 and a fifth dot appears. Select another drum and the bank is gone.",
          "To roll a new sound effect, select it, hold {SEL} and press [OCT+]: the screen says ROLL and its name, and every knob of that sound has a new setting. Do it again for another one. Hold {SEL} and press [OCT-] and the sound from before the last roll is back.",
          "To change the selected sound's model, open the KIT bank and turn [KNOB1] (MODEL): a list grouped by family opens. You choose by ear: the drum under the cursor is the one that plays, on its key and in the pattern. Press [SEL] or a white key to keep it. Turn another knob, press another button or wait 8 s, and the old drum is back with its knobs exactly as they were.",
          "The models come in six families, and any kit can mix them: CLASSIC (the first 21), ANALOG (circuit-style), FM DRUM (built with frequency modulation), MODAL (physical drums, modelled as ringing tones), FX (sound effects) and CIRCUIT (drum circuits modelled part by part).",
          "A drum plays out its own length: a step's length changes nothing. RISER and ALARM set their length with DECAY, in beats: 1/16 to 2 BAR at the project's tempo and the pattern's time signature.",
          "SIREN and AIRHORN are different: they sound for as long as they are held. Switch to play keys with [SEQ] and hold the sound's black key: it sounds until you let go. In a pattern, hold the step, press [EDIT] and turn [KNOB3] (NOTE LEN): the sound lasts that long, then fades over its RELEASE. A new step is short (three quarters of a step): for two short blasts and a long one, lengthen only the last step.",
          "SIZE 22 doubles the kit: sounds 12-22 sit on the same black keys as a second section, and start as the same eleven. In play mode OCT- and OCT+ switch sections; in step entry press OCT- and OCT+ together. A 22-sound kit takes both kit slots, so the project can have no other KIT track.",
          "To mute single drums, hold HOME and press OCT+: the black keys mute the kit's sounds and white keys 1-11 solo them."])}
      </div>`)}
      ${item("kit", "kits", `<div class="plate g-stack">
        <h2>Kits</h2>
        <p>A kit is the whole set of a KIT track's sounds: each sound's model and its knobs, level, pan and sends. Kits are the presets on the device. In the editor, PAGES has synth sounds too. On the FM-1, every other sound lives in its project. Loading a kit changes the sounds, never the steps.</p>
        ${notes(["Browse: on a KIT track, hold [SEL] and turn [PRESETS]. Each click loads the next kit at once: the 9 factory kits, then your own.",
          "EDITED: your kit as it was when you started turning is kept as the entry before the first kit, unless it is a kit exactly as loaded. Turn back to it and the screen says KIT EDITED: nothing is lost by browsing. Before EDITED is ENGINE..., the engine list.",
          "Save your own: on a KIT track, hold [SEL] and press [SAVE]. Name it (8 characters): [KNOB1] picks the letter's place, [KNOB2] the letter (A-Z, 0-9, - or a space), [KNOB3] or [PRESETS] the slot, 01 to 10. Press [SAVE] to store it; HOME or a page button cancels.",
          "On any other track, SEL + SAVE says NO PRESETS, KITS ONLY."])}
        <span class="lab">The 9 factory kits</span>
        <div class="g-tablebox"><table class="g-ktab"><tbody>${FKITS.map(([n, w]) => `<tr><td class="g-c">${esc(n)}</td><td>${esc(w)}</td></tr>`).join("")}</tbody></table></div>
      </div>`)}
      ${DFAMS.map(f => `<h3 class="g-grp">${esc(f)}</h3>${DMODELS.filter(m => m.fam === f).map(m => item("kit", slug(m.n), `<article class="plate g-drum">
        <header class="g-dhead"><h3>${esc(m.n)}</h3><span class="lab">${esc(m.fam)}</span></header>
        <div class="g-dbody">
          <figure class="g-dfig">${img(m.pic[0], m.pic[1], "g-img g-dimg")}${m.pic[1].startsWith("The family's picture") ? `<figcaption class="g-dim2">The ${esc(m.fam)} family's picture: ${esc(m.pic[1].replace(/^The family's picture: (\w+).*$/, "$1"))} shown.</figcaption>` : ""}</figure>
          <div class="g-stack"><p>${esc(m.what)}</p>
          <div class="g-tablebox"><table class="g-ktab g-dk"><thead><tr><th>Knob</th><th>What it does</th><th>Range</th></tr></thead><tbody>${m.knobs.map(([n, w, r]) => `<tr><td class="g-c">${esc(n)}</td><td>${esc(w)}</td><td class="g-kv" data-l="Range">${esc(r)}</td></tr>`).join("")}</tbody></table></div></div>
        </div>
      </article>`)).join("")}`).join("")}
    </section>
    <section class="g-sec" data-sec="fx" id="${sid("fx")}" aria-labelledby="${sid("h-fx")}">
      ${item("fx", "chain", `<div class="plate g-stack">
        <h2 id="${sid("h-fx")}">FX</h2>
        <p>Each track runs through two insert effects, then its level and pan, then into the master. Two sends feed a shared delay and reverb. The master has two inserts of its own, an EQ, a compressor and a limiter.</p>
        <div class="lcd g-chain">TRACK › INSERT 1 › INSERT 2 › LEVEL PAN › MASTER<br><span class="g-dim">DLY SEND › DELAY · REV SEND › REVERB</span><br>MASTER › INS 1 › INS 2 › EQ › COMP › LIMITER</div>
      </div>`)}
      ${item("fx", "inserts", `<div class="plate g-stack">
        <h2>Inserts</h2>
        <div class="g-anat">
          ${img("fw/insert_preview", "The TYPE list on BASS with DUCK highlighted and HEAR SEL=OK above the list")}
          <div class="g-stack">
            <p>Play a beat. Press ${fmt("[FX]")} for INSERT 1 on the selected track, then again for INSERT 2. For the whole mix, press ${fmt("[GLO]")} until MASTER 1 appears. Turn ${fmt("[KNOB1]")} to browse TYPE.</p>
            ${notes(["HEAR SEL=OK means you are listening to the highlighted effect with its starting settings. CPU HIGH skips the preview and leaves the previous sound playing.",
                     "To keep the effect, press [SEL], a white key or the page button ([FX] on a track, [GLO] on the master). Adjust the other knobs and turn [SELECT] for the next bank.",
                     "To cancel, turn a different knob, stop playback or wait eight seconds. Switching effects cuts the previous tail. Saving during a preview keeps the last confirmed settings."])}
          </div>
        </div>
        ${INSERTS.map(([g, l]) => `<h3 class="g-grp">${esc(g)}</h3><div class="g-mgrid">${l.map(([n, w, v]) => card("fx", "ins-" + slug(n), n, "", w, v.split(" ").reduce((a, x) => { if (x === "Q" && a.length) a[a.length - 1] += " Q"; else a.push(x); return a; }, []))).join("")}</div>`).join("")}
      </div>`)}
      ${item("fx", "sends", `<div class="plate g-stack">
        <h2>Sends + master</h2>
        <div class="g-bks">
          ${bank("DLY 1", ["TIME", "MS", ["FDBK", "to 95 %"], "HP"])}${bank("DLY 2", ["LP", ["MODE", "MONO PING WIDE"], "MOD", ["LOFI", "gritty repeats"]])}
          ${bank("REV 1", ["SIZE", "DECAY", "PRE", "DAMP"])}${bank("REV 2", ["WIDTH", ["TYPE", "ROOM PLATE HALL"], "LOCUT", null])}
          ${bank("EQ", ["LOW", "MID", "MFREQ", "HIGH"])}${bank("COMP", ["THRESH", "RATIO", "ATTACK", "RELEASE"])}${bank("LIMIT", ["MAKEUP", ["GLUE", "comp mix"], ["CEIL", "the limit"], "LIM REL"])}
        </div>
        ${notes(["Each track's DLY SEND feeds the delay and its REV SEND the reverb: both are rows of the MIXER (tap HOME). The delay's and the reverb's own settings are on the FX page, after the inserts: press FX until the title says DELAY or REVERB. The master's inserts, EQ, COMP and limiter are GLO's MASTER section: press GLO until the title says MASTER 1.", "The delay's FDBK stops at 95 %, so the repeats never run away. The limiter is last: the output never goes above CEIL."])}
      </div>`)}
      ${item("fx", "punch", `<div class="plate g-stack">
        <h2>Punch-ins</h2>
        <p>A punch-in is an effect that plays only while you hold its key. Hold ${fmt("{FX}")} and the 16 white keys become punch-ins; ${fmt("[OCT+]")} switches to 16 more, ${fmt("[OCT-]")} back. Hold FX for more than 2 seconds and the keys stay as punch-ins after you let go (LATCHED); tap FX to close. The four knobs set the values of the punch-in you hold or touched last. FX with ${fmt("[ALGORITHM]")} picks what they play on, shown in large type as the TARGET: the master or one track. Each punch-in has one name everywhere on the FM-1, the one written here.</p>
        <div class="g-pair">${img("fw/punch_latched", "The punch-in layer, latched, page 1: LOWPASS touched, its values on the knobs")}${img("fw/punch_page2", "The punch-in layer, page 2: SCRATCH touched, its values on the knobs")}</div>
        ${PINS.map(([pg, l]) => `<h3 class="g-grp">${esc(pg)}</h3><div class="g-mgrid">${l.map(([n, w, v], i) => card("fx", "pin-" + slug(n), n, "W" + (i + 1), w, v.split(" "))).join("")}</div>`).join("")}
        ${notes(["With REC on while playing, the punch-ins you play are recorded into the pattern, with their values.", "To place one on steps instead: touch its key, then press [SEQ]. The white keys become the steps of that punch-in; tap a step to put it there. SEQ again goes back.",
                 "On page 2, hold white key 4 (THROW) for delay or 5 (WASH) for reverb. Turn [KNOB1] to raise SEND. The dry sound dips, then comes back when you let go. Listen for the tail in the gaps.",
                 "On a track, LEVEL also controls what goes into the send. At zero, no new sound goes in. On MASTER, the FM-1 counts the returns when matching the effect to the original level. STUTTER follows the average level. Filters, KILLs and stops can make the sound quieter.",
                 "A punch-in with fewer than four values shows them side by side from KNOB1; the places after them are empty. LOWPASS, HIPASS and RADIO had a DRIVE knob before 0.3.8. No punch-in has a DRIVE or a volume boost.",
                 "From MASTER, the first click of ALGORITHM right picks the track you are on; further clicks go on by one, and left goes down to track 1, then MASTER."])}
      </div>`)}
    </section>

    <section class="g-sec" data-sec="projects" id="${sid("projects")}" aria-labelledby="${sid("h-projects")}">
      ${item("projects", "saving", `<div class="plate g-stack">
        <h2 id="${sid("h-projects")}">Projects</h2>
        <p>A project holds up to 64 patterns with their sounds, mixes and song chain. The FM-1 keeps four saved projects. When you switch on, it tries to load the saved copy in the last slot you used.</p>
        <div class="g-bks">${bank("SAVE", [["Lit", "unsaved changes"], ["Slow blink", "save queued"], ["Fast blink", "GEN preview"], ["SAVED PROJECT", "check the slot number"]])}</div>
        ${notes(["Stopped, tap [SAVE] to write the current slot. Wait for SAVED PROJECT and the slot number. Project edits stay in memory until you save.",
                 "Playing, tap [SAVE] to queue a save. The screen says SAVES AT STOP. Tap again during the slow blink to cancel. When you stop, check for a confirmation prompt.",
                 "During a GEN preview, [SAVE] keeps the new lane in the playing project. COMMITTED means the lane is yours. If no save is queued, tap [SAVE] again to store the project. Leave the GEN banks without committing to drop the preview.",
                 "If you see NOT SAVED / CHECK SLOT, close the picker and check the destination with {HOME} + [SAVE] before trying again."])}
        ${go([["Back up", "projects/backup"], ["Restore a slot", "projects/restore"], ["Older projects", "projects/compat"]])}
      </div>`)}
      ${item("projects", "picker", `<div class="plate g-stack">
        <h2>Slots + picker</h2>
        <div class="g-anat">
          ${img("fw/project_named", "The project picker with LOOP in slot 01, three patterns, PLAY A1 and the first letter selected")}
          <div class="g-stack">
            <p>Stop playback. Hold ${fmt("{HOME}")} and tap ${fmt("[SAVE]")}. NOW marks your current slot. Turn ${fmt("[PRESETS]")} or ${fmt("[KNOB1]")} to inspect a slot. A used slot shows its saved name, tempo, starting pattern, pattern count and free bytes.</p>
            <div class="g-bks">${bank("PICK", [["KNOB1", "SLOT · 01 to 04"], ["KNOB2", "DO · LOAD, SAVE, NEW or CLEAR"], ["KNOB3", "MOVE · name position"], ["KNOB4", "LETTER · character"]])}</div>
            <p>Choose an action with ${fmt("[KNOB2]")}. Tap ${fmt("[SAVE]")} to run it or ${fmt("[HOME]")} to leave. If the screen says STOP FIRST, stop playback and try again.</p>
          </div>
        </div>
        ${notes(["SAVE writes your current project to the selected slot. To keep a second copy, pick an EMPTY slot. You can edit the NAME line before saving, up to eight letters A–Z, digits, spaces or hyphens. The saved name above stays put until you save.",
                 "NEW starts an empty project. The saved copy in that slot stays available until you save over it. LOAD brings back the saved copy. If either action says UNSAVED, a second [SAVE] discards your current edits.",
                 "REPLACE SLOT? appears when saving over another used slot, or when the current slot holds a different copy, for example after NEW or a restore. Check the number and saved name. Tap [SAVE] again to replace that copy or [HOME] to cancel.",
                 "CLEAR always asks. Confirming erases the saved slot. If it says NOW, you also lose the project you are playing."])}
      </div>`)}
      ${item("projects", "fits", `<div class="plate g-stack">
        <h2>How much fits</h2>
        <p>A project's 64 patterns share 40,000 bytes. A pattern takes room only for what you put in it: an empty pattern takes none, a plain hit about 1 byte, a note about 2, a p-lock about 2.</p>
        ${notes(["A 4-bar pattern of 108 notes played by hand takes about 310 bytes. A busy programmed pattern (an 11-sound beat and 5 melodic tracks of 16 steps, 50 p-locks) takes about 490. All 64 patterns of a project can be that busy, with room to spare.",
                 "A very dense pattern (64 steps, 300 p-locks) takes about 1,400 bytes: 28 of those fit in one project.",
                 "DOUBLE: 2 played bars doubled to 4 take about half as much again, not twice as much. P-locks count twice.",
                 "MEMORY FULL: the patterns no longer fit in the 40,000 bytes. The FM-1 says it when you leave the pattern that grew, and stays on that pattern with everything you put in, stopped or playing. SAVE does not save. A new ENGINE or insert TYPE on a track with p-locks can say it too, and then nothing changes. Clear steps, p-locks or a pattern you no longer need, then try again.",
                 "LOCKS FULL: the pattern already holds 384 p-locks, the most one pattern can hold. The new lock is not added."])}
      </div>`)}
      ${item("projects", "kits", `<div class="plate g-stack">
        <h2>Kits</h2>
        <p>The FM-1 has 9 factory kits and 10 slots for your own. Every other sound is saved in its project. Browsing, saving and the factory kits are in the Drum kit section.</p>
        ${go([["Kits", "kit/kits"], ["Drum kit", "kit"]])}
      </div>`)}
      ${item("projects", "own", `<div class="plate g-stack">
        <h2>The FM-1's own</h2>
        <p>Hold EDIT, GLO, ARP, SEL or SAVE for half a second to see the shortcuts. Hold FX to see the latch shortcut. GLO → DEVICE shows XRUN, STEAL, CORES and the last warning with a suggested action.</p>
        <p>Three settings belong to the FM-1 itself, not to a project. They are kept for every project and when you switch off.</p>
        <div class="g-bks">${bank("GLO", [["CPU MODE", "DEVICE bank, KNOB1"], ["CLK OFS", "MIDI bank, KNOB3"], ["PRG CHG", "MIDI bank, KNOB4"], null])}</div>
        ${notes(["CPU MODE: LOW LAT (the default) plays with no added delay. POWER moves the effects to the second core and plays 5.8 ms later; it is an experiment.", "CLK OFS moves MIDI sync earlier or later, -50 to +50 ms. When the FM-1 follows another clock, listen against its beat. Move the offset earlier if the FM-1 is late, later if it is early.", "PRG CHG: IN lets a program change 0-63 pick patterns A1-D16; OUT sends one on channel 16 when the pattern changes; BOTH does both."])}
      </div>`)}
      ${item("projects", "defaults", `<div class="plate g-stack">
        <h2>Your defaults</h2>
        <p>Plug the FM-1 in by USB, press ${fmt("[LINK]")}, then press the ${fmt("[DEFAULTS]")} pad on this page. Wait for the page to read your defaults. If the read fails, reconnect and try again. Choose how a new project should start, then press ${fmt("[SEND]")}. The FM-1's screen says DEFAULTS, SAVED.</p>
        ${notes(["From then on NEW, CLEAR, RESET ALL and every empty pattern start from your values instead of the factory ones. The project you are playing does not change.",
                 "You can set: KEY VEL and its LEVEL, KEYS, the tempo, the swing, the scale and its root, a pattern's LEN and time signature, GLB RATE and GLB GRIT, COUNT-IN, CLICK and its level, QUANT and its strength, MUTE AT, MUTES, and the engine on each of the 12 tracks (two kits at most).",
                 "The FM-1 must be stopped. While it plays, the pad says to press PLAY first.",
                 "Your defaults belong to the FM-1, not to a project. They stay when you switch off and when you update.",
                 "A project made with your defaults holds its real values. It plays the same on an FM-1 that has other defaults, or none.",
                 "Go back to the factory defaults: press FACTORY on the pad twice. The FM-1's screen says DEFAULTS, FACTORY.",
                 "DEFAULTS needs r10.groove 0.4.1 or newer. The engine list follows your firmware. WAVETABLE is available through 0.5.1 and ACID from 0.5.6."])}
      </div>`)}
      ${item("projects", "backup", `<div class="plate g-stack">
        <h2>Back up</h2>
        <p>Use a USB data cable straight into a computer. Open this page in desktop Chrome or Edge, press ${fmt("[LINK]")} and allow MIDI access including system exclusive messages (SysEx). Open ${fmt("[PROJECTS]")}.</p>
        ${notes(["Choose Current, then Save .r10g. This copies the project you are playing, including unsaved edits. If the FM-1 is busy, finish any GEN preview and close the kit MODEL list first.",
                 "Choose each used Slot in turn and press Save .r10g each time. Even the slot marked NOW can hold a different version from Current. Keep the files separately and check your downloads before replacing anything.",
                 "A .r10g includes the sounds used in that project. The separate kit library, device settings and your defaults stay on the FM-1. Save .r10g writes a computer file. Only the FM-1's [SAVE] stores your edits in its slot."])}
        ${go([["Install + update", "projects/update"], ["Restore a slot", "projects/restore"], ["Examples + stems", "projects/export"]])}
      </div>`)}
      ${item("projects", "update", `<div class="plate g-stack">
        <h2>Install + update</h2>
        <p>Start with the FM-1 switched on normally. Stop playback, turn MASTER down and keep the unit powered. Use a direct USB data cable, desktop Chrome or Edge and ${fmt("[LINK]")}. Allow MIDI and SysEx.</p>
        ${notes(["Coming from stock? Keep a copy of the stock firmware package first. USB cannot read it back. Make a note of any sounds you want to recreate, as installing can erase them.",
                 "Already on r10.groove? Back up Current and each used slot before changing versions. Keep the originals. Firmware before 1.0 cannot read a project saved by 1.0.",
                 "Open [UPDATE], select 1.0.0 and press [INSTALL]. If you have a test build with the same version, choose [REINSTALL]. Check the version and press again to start. On r10.groove 0.1.6 and later the installer also tries to download a ZIP of Current and the saved projects. Keep that ZIP.",
                 "INSTALL ANYWAY skips backup. Stock firmware and update mode cannot send projects. If you expected r10.groove to answer, reconnect and back up before retrying.",
                 "Leave the cable connected and power on through the restart. Wait for OK and check that the version is r10.groove 1.0.0 without an RC suffix.",
                 "If the write finished but the restart check failed, power the FM-1 off and on and check [LINK]. If it will not start, hold {REC} while switching it on to enter update mode, then choose [RETRY]."])}
        ${go([["Back up", "projects/backup"], ["Older projects", "projects/compat"], ["First beat", "start/1"]])}
      </div>`)}
      ${item("projects", "restore", `<div class="plate g-stack">
        <h2>Restore a slot</h2>
        <p>Restore writes one saved slot. Your current project stays in memory until you load the restored copy. Back up Current first so you can get your edits back.</p>
        ${notes(["Stop playback and [LINK] an FM-1 running r10.groove 1.0.0. Unzip an UPDATE backup first. Open [PROJECTS], choose File and pick one .r10g, or select an example.",
                 "Choose Check slot for the destination. Prefer an empty slot. If it is occupied, use Download previous and check the file before replacing it. Cancel leaves the slot alone.",
                 "Check the number and choose Write slot or Replace slot. Wait for verification, for example Slot 2 verified. If the transfer is interrupted, read the slot and check which copy is there before trying again.",
                 "To play the restored project, hold {HOME} and tap [SAVE]. Select that slot with [KNOB1] and LOAD with [KNOB2], then press [SAVE]. If you see UNSAVED, confirm only when you can discard the edits in memory. Choosing SAVE instead of LOAD could overwrite the restored copy."])}
        ${go([["Slots + picker", "projects/picker"], ["Back up", "projects/backup"]])}
      </div>`)}
      ${item("projects", "compat", `<div class="plate g-stack">
        <h2>Older projects</h2>
        <p>Version 1.0.0 reads project formats 2 through 25. Older projects appear as UNTITLED. Every new save uses format 25, even with a blank name. Earlier firmware cannot read it.</p>
        ${notes(["Going back to an older version? Keep the original .r10g files from before the upgrade. Restore a compatible original to a spare slot while still on 1.0. Leave it there without saving over it, then roll back and load that slot.",
                 "Version 0.5.2 retired WAVETABLE. Older WAVETABLE tracks open on VA. Their steps, mix, effects and envelopes carry over. Check the engine controls and locks by ear.",
                 "Firmware before 0.5.9 lacks the CIRCUIT hats SNICK, FIZZ, CHICK and SWISH. If you turned down CHICK or SWISH on 0.5.9, recheck their levels. Version 1.0 keeps more treble at 22K and 11K.",
                 "CODEC needs 0.5.11 or later. The original sound runs through 60 % AMOUNT. Settings saved in 0.5.12 or 0.5.13 can sound rougher now. Lower AMOUNT or MIX to soften them."])}
        ${go([["Restore a slot", "projects/restore"], ["CODEC", "fx/ins-codec"]])}
      </div>`)}
      ${item("projects", "export", `<div class="plate g-stack">
        <h2>Examples + stems</h2>
        <p>Try ${fmt("[PROJECTS]")} without an FM-1. Open a .r10g with File or choose NIGHTBUS (88 BPM swing), RIPPLE (124 BPM four on the floor) or EMBER (142 BPM half time). Turn down the computer volume and press Preview.</p>
        ${notes(["Preview loops one pattern at a time. To hear the NIGHTBUS chain, restore it to an empty slot and load it on the FM-1. A1 plays three times, then A2 plays a fill.",
                 "Choose a pattern for Export P01, P02 and so on. For several patterns, use All or None, toggle the ones you want and press Export. Set Loops (four by default) and 44.1 or 48 kHz.",
                 "The ZIP includes the project and README. Each pattern gets a MIDI file, a stereo master.wav and 24-bit stems for tracks and individual kit sounds with their sends.",
                 "Master FX on stems starts Off. Turn it on to process each stem separately. The full mix always uses the master effects. The computer renders the audio without the FM-1's MASTER volume setting. On a busy song the FM-1 may cut notes short to keep up."])}
        ${go([["Restore a slot", "projects/restore"], ["Song chain", "controls/chain"]])}
      </div>`)}
    </section>

    <section class="g-sec" data-sec="editor" id="${sid("editor")}" aria-labelledby="${sid("h-editor")}">
      ${item("editor", "need", `<div class="plate g-stack">
        <h2 id="${sid("h-editor")}">Edit in your browser</h2>
        <p>The ${fmt("[REMOTE]")} pad on this page is an editor for the pattern the FM-1 plays: every track's steps, the notes on a piano roll, every knob, the mixer, the patterns and the punch-ins. A change in the editor happens on the FM-1 at once, and a change on the FM-1 shows in the editor.</p>
        <div class="g-facts">
          ${fact("You need", "A computer with a browser that has Web MIDI, a USB data cable, and r10.groove 1.0.0 or newer on the FM-1.")}
          ${fact("Sounds", "Select an instrument in PAGES. The two sounds replace the engine controls immediately and keep your notes, locks, filter, mixer and effects. Save a copy first to preserve the original sound.")}
          ${fact("Older firmware", "The pad says This editor needs r10.groove 1.0.0 and shows only the PANEL. Press UPDATE on this page first.")}
        </div>
      </div>`)}
      ${item("editor", "open", `<article class="plate g-stack g-ed">
        <h3>Open it</h3>
        ${acts(ED_OPEN.map(([t, r], k) => [k + 1, `<span class="g-do">${fmt(t)}</span><span class="g-res">${fmt(r)}</span>`]))}
      </article>`)}
      ${ED_VIEWS.map(([v, key, what, shot, alt, steps]) => item("editor", slug(v), `<article class="plate g-stack g-ed">
        <header class="g-dhead"><h3>${esc(v)}</h3>${key ? `<span class="lab">KEY ${esc(key)}</span>` : ""}</header>
        <p>${esc(what)}</p>
        ${shot ? wimg(shot, alt) : ""}
        ${acts(steps.map(([t, r], k) => [k + 1, `<span class="g-do">${fmt(t)}</span><span class="g-res">${fmt(r)}</span>`]))}
      </article>`)).join("")}
      ${item("editor", "keys", `<div class="plate g-stack g-cgrp">
        <h3>Keyboard</h3>
        <p>Outside a value you are typing. Cmd is Ctrl, and Alt is Option, on some keyboards.</p>
        <div class="g-tablebox"><table><tbody>${ED_KEYS.map(([k, w]) => `<tr><td class="g-c"><b class="g-k">${esc(k)}</b></td><td>${esc(w)}</td></tr>`).join("")}</tbody></table></div>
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
    const [p, ...rest] = String(s).split("/");
    let sub = decodeURIComponent(rest.join("/"));
    let id = SECTION_IDS.includes(p) ? p : p === "screens" ? "screen" : p === "remote" ? "editor" : "start";
    if (id === "projects" && (sub === "editor" || sub === "remote")) { id = "editor"; sub = ""; }   /* (the editor moved to a section of its own in 0.5.0) */
    let target = $(`#${CSS.escape(sid(id))}`);
    if (sub) {
      const t = [sub, slug(sub), "drum-" + slug(sub), "ins-" + slug(sub), "pin-" + slug(sub)].map(x => $(`#${CSS.escape(sid(id + "-" + x))}`)).find(Boolean);
      if (t) target = t;
      else if (id === "engines") {    /* (the drum models moved to the Drum kit section: #guide/engines/thump, /drums) */
        const k = sub === "drums" ? $(`#${CSS.escape(sid("kit"))}`) : $(`#${CSS.escape(sid("kit-" + slug(sub)))}`);
        if (k) { target = k; id = "kit"; }
      }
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
