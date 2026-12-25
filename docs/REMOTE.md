<!-- SPDX-License-Identifier: GPL-3.0-only
     Copyright (C) 2026 r10makesbeats -->
# The remote page

A page on this computer that plays a connected FM-1 running r10.groove over USB (Web MIDI, SysEx) and shows what it
answers: the panel under the mouse and the computer keyboard, the screen in words, the log, the crash history and the
debug stats, with a live CPU readout. From firmware 0.1.4: device telemetry, the screen mirrored and an on-device bench
(§ The app's frames); from 0.1.6 BACKUP and RESTORE of a project (§ Backup and restore).

    tools/remote_web.sh            # serves it on 127.0.0.1:8770 (or the next free port), opens Chrome (else Edge)
    NO_OPEN=1 tools/remote_web.sh  # serve only; PORT=NNNN picks the port; Ctrl-C stops it

Plug the FM-1 in by USB (a data cable, no hub), switch it on, press **CONNECT** and allow MIDI with SysEx when Chrome
asks (once: after that the page connects by itself). Nothing leaves the computer. The script copies `web/remote/`,
`web/site/remote/frames.js` (the frame code, one copy shared with the site's REMOTE pad) and fm1-base's
`web/fm1panel.js` (the panel drawing) and `web/fm1ports.js` (the port search) into `build/remote_web/`.

The local remote uses the PROJECTS restore code and the firmware renderer to check backups. With
`emcc` on PATH, the launcher builds this validator. Otherwise BACKUP and the controls stay available
and RESTORE links to the site's PROJECTS panel. Restores require a matching 1.0 device.

## Using it

- **Finding the FM-1.** The page sends the screen reader's HELLO to every MIDI port three times (fm1-base's own way,
  `fm1ports.js`: other gear ignores it) and takes the port that answers with r10.groove's name; the header shows the
  name and version it gave. A port named like an FM-1 that does not answer is taken too, with a warning (the stock
  firmware, or update mode). Unplug and plug in again: the page finds it again by itself. The **Port** list picks one by
  hand (kept for next time).
- **Buttons and keys.** Pointer down presses, up releases (a drag off the button still releases it). **Shift-click**,
  or any click with **LATCH** on, holds a button or key until clicked again (an outline shows it): latch HOME, then
  click keys, for HOME + key; latch FX for the punch-ins (or hold FX over 2 s: the FM-1's own latch, a click of FX
  closes it). **RELEASE ALL** (or Esc) lets everything go and gives MASTER
  back to the pot.
- **Knobs.** Mouse wheel or drag up / down on SELECT, PRESETS, ALGORITHM, KNOB 1-4: a detent a wheel notch or 6 px of
  drag (up and wheel up turn clockwise). **MASTER** is the slider (or the MASTER knob); **POT** gives it back to the
  FM-1's own pot.
- **Computer keyboard** (ignored while typing in the script box; Cmd / Ctrl shortcuts pass through). Two piano rows, the steps in order: each black key's letter sits between the letters of the two white keys it sits
  between on the FM-1.

  | Keys | FM-1 |
  | --- | --- |
  | `Q W E R T Y U I` | white keys 1-8 (steps 1-8; F3 .. F4) |
  | `2 3 4 6 7 9` | black keys between whites 1-2, 2-3, 3-4, 5-6, 6-7, 8-9 (F#3 G#3 A#3 C#4 D#4 F#4) |
  | `Z X C V B N M ,` | white keys 9-16 (steps 9-16; G4 .. G5) |
  | `S D G H K` | black keys between whites 9-10, 10-11, 12-13, 13-14, 15-16 (G#4 A#4 C#5 D#5 F#5) |
  | `Space` / `Enter` / `1` / `` ` `` / `0` | PLAY / REC / HOME / FX / SEQ, held while the key is held |
  | `-` / `=` | OCT- / OCT+ |
  | `Esc` | release all |

- **Script.** One line of `fm1_remote.py`'s commands (`press`, `release`, `tap`, `key K down|up`, `tapkey`, `turn ENC
  N`, `master N|pot`, `wait MS`, `listen`, `screen`, `log`, `crashes [--clear]`, `stats [--clear]`, `release-all`),
  run with the same bytes and the same pauses: `press HOME tapkey 6 tapkey 7 release HOME wait 500 screen`.
- **SCREEN pane.** LISTEN (on from the start) keeps the screen reader's channel open (a HELLO every 2 s): everything the
  FM-1 says is printed, and the last message shows in the drawn screen. **SCREEN** asks for the whole screen in words.
- **LOG pane.** **LOG** prints the log (fm1-base's crash, registers, supplies, then r10.groove's `groove ...` lines),
  **CRASHES** the crash history (function names need the ELF: `fm1_remote.py crashes --elf app/build/r10.groove.elf`),
  **STATS** the debug stats. The readout reads the app's lines as `tools/device_smoke.sh` does: CPU (`groove cpu`,
  core 1 measured), C2 JOB (`groove c2`, the second core's job as % of a block), EST (`est a/b`, the estimate per core),
  XRUNS (with the growth since the last ask), CORES (`gave_up` when 1: docs/FLASHING.md § 3), VOICES, REDO, SHEDS.
  0.2.9's log adds `groove gov A B C trim T` (the governor's three ratios x 100: the first core's parallel part, the
  job, its serial part; and the split's trim, per mille: docs/DESIGN.md § Render), printed with the rest. 0.2.13's
  adds `groove valve debt D mute M` (the debt valve since boot: its highest debt, per mille of a block, and its
  mutes) and `groove steal admit A fast F deep E` (voices stolen at admission and by the valve's two steps:
  docs/DESIGN.md § CPU budget "0.2.13"). 0.3.8's adds the battery's two lines (§ The app's frames, The battery's
  reading).
  **POLL** asks every 2 s and draws the last 3 minutes (the dotted line is 75 %, the smoke test's limit).
- **TELEMETRY / BENCH / MIRROR pane** (0.1.4). **TELEMETRY** asks for 10 frames a second (renewed every 2 s): the
  readout above, and per track the engine, voices and peak; STATE, the governor's CORRECTION per core (measured /
  estimate, docs/DESIGN.md § CPU budget), SHEDS, the bench's progress. **BENCH** (stopped only: the page holds it back
  while the telemetry says playing, and the FM-1 refuses anyway) fills the table row by row (**ONLY**, 0.2.9: some kinds of rows, e.g. `live,livex`: § The bench); **COPY** puts the rows on
  the clipboard as text. **MIRROR** shows the FM-1's own screen. **BACKUP** (0.1.6) downloads the project (CURRENT,
  the one playing, or a saved slot) as a `.r10g`; **RESTORE** writes a picked `.r10g` into the slot chosen beside it
  (stopped only). The stems and MIDI come from `tools/export_project.sh --file BACKUP.r10g`.

## The site's REMOTE pad

Since 0.5.0 the **REMOTE** pad is the editor (§ The editor UI); what follows is its **PANEL** view, the pad as it was
(and what shows with firmware older than 0.5.0, or with no FM-1 linked).

The public site (`web/site/`, docs/RELEASING.md) has the same thing for players, without the developer panes: the
**PANEL** shows the FM-1's screen live inside a drawing of its panel and plays its 14 buttons, 27 keys and 7
encoders. It needs an FM-1 running r10.groove, linked with the site's LINK (`web/site/device.js`), in a browser with
Web MIDI; without one the pad says in one line what is missing. The FM-1 does all the work: the page draws what the
mirror sends and sends what is pressed.

- **Files.** `web/site/remote/remote.js` (`mountPanel`: the drawing, the pointer and keyboard), `core.js` (what is held, the frames
  and their timing; no DOM), `frames.js` (the bytes: this is the one copy, `tools/remote_web.sh` copies it for the
  local page), `remote.css`. The panel is fm1-base's `lib/fm1panel.js`, as in the guide.
- **Mirror.** Opening the pad sends the mirror's refresh (on, the whole screen), then a keep-alive every 2 s. A gap
  in the frames' count asks for a refresh (once per 500 ms at most). No hello within 2.5 s: the pad says the FM-1 did
  not send its screen (input still goes). The input reports' lit and dim buttons and keys show on the drawing; PLAY
  lit red shows red.
- **Input** goes as fm1-base's remote frames (`F0 7D 4C 43`: 1 the buttons' mask, 2 the keys' mask, 3 a turn), which
  reach the app as the panel does. The mirror's own remote (cmd `54`) is not used. Frames leave 30 ms apart or more,
  a press stands 60 ms; presses made while a frame waits go out in one frame (a chord), a press and its release
  always stay two frames. A drag's or wheel's detents add up for 25 ms into one turn frame.
- **Holding.** Shift-click, or a click with **HOLD** on, keeps a button or key down until it is clicked again (drawn
  blue with a white edge, and named in the pad's LCD): hold HOME, then click a key. **RELEASE ALL** (or Esc) lets
  everything go.
- **Letting go.** These frames are not tied to the mirror: nothing on the FM-1 lets a held button go by itself. The
  pad sends both masks as zero when the window loses the focus (only if something was down), when the tab hides or
  the page closes (at once, and once more through the queue; then the mirror off), and when the pad is left. A
  browser that dies with a button held leaves it held until the FM-1 is switched off and on, or a page sends zero.
- **Keyboard.** The keys as in the table above; `Space` PLAY, `Enter` REC, `1` HOME (not Tab: the site keeps Tab for
  moving between controls), `` ` `` FX, `0` SEQ, `-` / `=` OCT- / OCT+. A focused drawn button takes Enter or the
  space bar as a tap (with Shift: held), a focused knob the arrow keys.
- **MASTER** is not played from the site (the frame `04` would leave the volume off the pot if the page died): it is
  drawn dimmed.

## The site's DEFAULTS pad

The **DEFAULTS** pad (firmware 0.4.1 on) sets what a new project and a pattern never used start from on the player's
own FM-1 (docs/DESIGN.md § Player defaults). The shell (`web/site/main.js` `LAZY`) loads `defaults/defaults.js` when
the pad is opened and calls its `mountDefaults(host, { device, support })`.

- **Files.** `web/site/defaults/codec.js` (the record, its field table and the frames; no DOM),
  `defaults.js` (the form), `defaults.css`. The frames' packing and CRC are `projects/dump.js`'s.
- **The form.** KEY VEL (PLAYED / FIXED) and its LEVEL, KEYS; BPM, SWING, SCALE, ROOT; a pattern's LEN, BEATS and
  UNIT; GLB RATE and GLB GRIT; COUNT-IN, CLICK and its level, QUANT and its STRENGTH; MUTE AT, MUTES; the engine on
  each of the 12 tracks (the firmware's ENGINE list and groups; with two kits chosen no third track can pick KIT).
  A linked unit running 0.4.1 through 0.5.1 keeps WAVETABLE (id 14). From 0.5.2 that id maps to VA.
  ACID (id 18) is available from 0.5.6. SEND stays off until the defaults have been read successfully.
  More than three choices: a picklist; fewer: a row of pads; a number: - / +, a value to type into or drag.
- **Reading.** When the pad opens with an FM-1 linked, and when one is linked later, it sends the read (`07 01`) and
  fills the form from the answer: the player's own defaults, or the factory ones when none are stored. No answer in
  2 s, or a version under 0.4.1: one line says to update. No Web MIDI or no FM-1: one line says what is missing, and
  SEND and FACTORY are off.
- **SEND** sends the write (`07 00`) and shows the FM-1's answer in words ("stop first": press PLAY on the FM-1 to
  stop, then SEND again). **FACTORY** asks for a second press, then sends the clear (`07 02`) and shows the factory
  values. Nothing is sent by itself after the read.

## The editor UI

The REMOTE pad (`web/site/editor/editor.js`, `mountEditor`; `main.js` loads it when the pad opens) edits the pattern
the FM-1 plays, over the editor's frames (§ The editor, firmware 0.5.0). Desktop first; on a phone every part stacks
and the grid scrolls sideways.

- **Files.** `editor.js` (the DOM: drawing, pointer, keyboard), `core.js` (what the views show and every action, no
  DOM: which bank goes where, the selection, a held step, gestures, the type-in, the keys), `editor.css`; under them
  `session.js`, `protocol.js`, `model.js` and the WebAssembly copy `edit.js` + `edit.wasm`.
- **Linking.** No FM-1: the line says to LINK, the PANEL shows. A linked FM-1 whose firmware does not answer HELLO
  with this editor's fingerprint (0.5.5 changed the pattern layout, 0.5.9 the drum models and 0.5.11 the insert
  types, 1.0.0 adds the project name) shows the line "This editor needs r10.groove 1.0.0 —
  UPDATE" (a link to the UPDATE pad) and the PANEL; GRID, PAGES, MIXER and PATTERNS are off. Unplugged and back: the
  pad connects again by itself. While the copy catches up after the FM-1 moves on (another pattern, a load) the bar says
  SYNCING and the last copy stays on screen; an edit refused meanwhile, or by the FM-1 (LOCKS FULL, MEMORY FULL, STALE),
  shows as one short line for 4 s. The first copy of a link scrolls the editor to the top of the window, once; every
  redraw after keeps the window's place, each scroll box's (`data-keep`: the grid, the roll, the strips) and the focus.
- **Top bar.** PLAY / STOP (the telemetry's transport), the pattern playing (and `> A3` when one is queued), BPM and
  SWING, the pattern's KEY (C..B) and SCALE (picklists: their one place; the FM-1's UNDO does not take them back, as
  BPM), UNDO (the FM-1's), the link's state (LINKED, SYNCING, UPDATE) and CPU (telemetry).
- **Views** (tabs, keys G R P X T F D): **GRID** each track a row, a KIT open into its 11 or 22 sounds (the triangle closes
  it to one summary row; kept in the browser, `localStorage` `r10e.closed`); a row's LEN (− value +, drag, a double-click types,
  Alt-click resets), ×2 (DOUBLE, as the panel's: `ew_double` runs `core_double` on the copy and sends its bytes, one
  UNDO; SCOPE ALL every track; a track over 32 steps or a copy past the lock pool is refused first: 64 STEPS MAX,
  LOCKS FULL; also Shift + D, the track name's right-click menu and the ROLL header) and SPEED (picklist) beside its name, its page dots, M and S (a kit sound: its slot's mute and
  solo words; a KIT's LEN and SPEED on its group row: the firmware has no length per sound; the header's columns are
  fixed, so every row is one height and its controls line up whatever its LEN, pages or name); the pattern's BEATS and
  UNIT, the page bar and its locks over the grid. The grid shows one page of 16 steps: the page bar has as many pages
  as the longest track needs (1-4), the playhead's page marked; [ and ] (or Page Up / Down) step through; FOLLOW (on
  with every PLAY) turns the pages with the longest track's playhead, a page picked by hand turns it off. A track
  shorter than the page shown draws what it plays there, its own steps again, hatched and dim (a click goes to that
  step's page). A step on is filled in its track's colour to its velocity, a melodic step names its first note (`+n`
  more in a chord), a bar under it shows its length, a tan corner its locks, a white top an accent; a step with a MICRO
  is drawn off the line inside its cell (late: a gap before its bar, early: after, up to half the cell at ±12); steps
  past a track's LEN are dim and still editable (the FM-1 keeps them). A bar after a track's last step (on the page it
  is on) is LEN's handle: dragged sideways it snaps to steps (1-64, one UNDO, `LEN 12` while it moves); over the page's
  edge the page turns. The playheads come from the telemetry. The grid's last row is the **FX lane** (below). Under the grid the selected track's pages are docked, one
  at a time (SOUND ENV LFO FX ARP TRACK; the FM-1 showing another page switches the dock to it). **ROLL** the selected
  melodic track as a piano roll (the header's track list switches it: kits listed, off; Cmd / Ctrl + Up / Down the
  previous / next melodic track; a click on a ghost note edits that track; the page stays, picks and a hold end) (a KIT: one line pointing to GRID): rows are 49 pitches (four octaves, centred on its
  notes or C2-C6; the wheel scrolls them, Shift + wheel the steps), the keys at the left, rows in the song's KEY tinted
  when a SCALE is set (in key a lighter band, the root lighter still and named with the key marked, out of key darker;
  SCALE OFF: the keys' shading only; the note bars keep 3:1 against every band, so a bar's brightness follows VEL only
  from 85 %); the other melodic tracks' notes drawn faintly behind as ghost notes (GHOSTS on / off, ALL or one track;
  placed by time with each track's LEN, SPEED and RESET; not clickable; the pointer over one names it); columns the page's 16 steps (the same page bar, its own pages). A note is a bar from its step for
  the step's LEN, off the line by its MICRO, as bright as its VEL; the FM-1 stores the notes per step
  (`pattern_t.note[track][step][6]`) with one VEL, LEN and MICRO a step, so a chord's notes share them (a white edge
  marks a chord; a length dragged on one note is the step's, every chord note's). A click on an empty place adds that
  note (a new step with the stock fields, or one more chord note; a seventh: `6 NOTES MAX`). A click on a note picks
  that note alone (a chord's other notes get a dashed mark: they share its step's fields); Cmd / Ctrl-click and a Cmd /
  Ctrl-drag rectangle pick notes by pitch and time. Picked notes: dragged up / down (Up / Down, Shift an octave) their
  pitch, alone, sliding with the hand a row at a time (the keys lit where they land, the readout the note's name, red
  where they may not go and back on release; one commit at the release); sideways (Shift + Left / Right) a move (the bars jump step by step, the readout
  the step they land on): a whole step as a step (`ew_move`), part of a chord only onto an
  empty step (a new step copying the source's VEL LEN MICRO PROB COND RAMP RATCH ACCENT and locks; onto a step that
  plays it is refused: it would change that step's shared fields); the right edge their step's LEN, Alt-drag its MICRO
  (said once: "applies to the whole chord"); Delete / Backspace takes them off (a step's last: the step off); one UNDO
  each. Shift-click holds the note's step (its locks: the whole chord's). The velocity lane under the roll is VEL's handle,
  one bar a step. A double-click on a melodic track's name in the GRID opens its ROLL. **PAGES** every page at once.
  **MIXER** 12 strips (a fader with the track's meter, PAN, DLY and REV sends, M, S; a MIDI track only its channel and
  M S); a KIT's strip has an arrow that opens its drums under the strips (kept in the browser, `r10e.mixClosed`): one
  narrow strip a sound (11, or 22 with KIT SIZE 22: both slots), its name (a click selects the sound here and on the
  FM-1), its MIX bank (the SEL page's third: LEVEL as a fader, PAN, DLY SEND, REV SEND as small knobs; nothing else),
  its M and S (the kit-sound mute words); no meter of their own (the telemetry has the kit track's only, on its strip).
  Two kits open: two rows. The DELAY and REVERB returns and the master (its two inserts, EQ, COMP, the limiter, the
  output meter). **PATTERNS** the 64 patterns (used, empty,
  playing, queued; a click picks one, queued while playing), the chain (ON / OFF, its entries as picklists, `+` adds the
  pattern playing) and the song's settings. **PUNCH** the 32 punch-ins as pads, played live (below). **PANEL** the
  mirror (§ The site's REMOTE pad), mounted only while shown.
- **The FX lane** (GRID's last row, kept in view at the grid box's bottom; the playing pattern's step-FX lane,
  `pattern_t.sfx`, docs/DESIGN.md § Punch-in and step FX). It follows the grid's page of 16; its steps are the
  pattern's 16ths on its master length (the longest track, 64 at most: the steps past it hatched and closed; the
  playhead from the telemetry's pattern step). An entry is a block from its step for its length (a recorded one's
  quarter steps as they are, cut where its own punch-in's next entry engages), named with the firmware's spelling
  (`FXP_NAMES`) and coloured by its family (TIME voice 2, FILTER lemon, PITCH voice 3, DIRT hot, SPACE voice 4: `core.js`
  `FXP_FAMILY`; black names). A drag across empty steps (`STEPS 3-6` as it goes), or a click on one, then the punch-ins'
  picklist (PAGE 1 and PAGE 2, four by four as the keys; arrows and Enter, Esc closes): an entry over those steps with the
  project's values for it (a step holding another punch-in: replaced, as the panel's tap; its own punch-in's entries
  inside: taken in, both said). A click on a block selects it: the dock shows a bar (STEP FX · STUTTER · STEPS 3-6, a
  click or Esc lets go) and the entry's own K1-K4 (the knobs closed up over an empty slot as the panel's, labelled with
  the firmware's names; a list of four or more as a picklist) and TARGET (MASTER or TRACK 1-12, a grouped picklist: the
  project's, as ALGORITHM sets it in the punch-in layer, the one value not of the entry). The block dragged moves it
  (`STEP 7`), its edges its span (`SPAN 4`; the left edge `STEP 5 · SPAN 4`), sliding with the hand in whole steps and
  committed at the release; red where the FM-1's rules say no, and back on release with one line: onto a step that
  holds another punch-in (one entry a step), past the lane's end, over its own punch-in's next entry (the FM-1 would
  take it in), a span over 63 steps (`len` is 255 quarter steps at most). Delete / Backspace takes the selected block
  off; the right-click menu: Change punch-in... (the picklist; the new one's values the project's) and Delete. Each
  action is one UNDO. The edits are the panel's own calls run on the copy (`ew_sfx_set` / `ew_sfx_del` /
  `ew_sfx_value`: `core_sfx_put`, `core_sfx_del`, `core_sfx_value`), sent as one POKE of the entries from the first that
  changed to the last: the FM-1 checks each entry (an id past the table refused, a length of 0 made one step, each
  value held into its range) and writes them all with the render held off (`ed_poke`, as `core_sfx_put` holds it), so a
  move never plays half made. **Open** (the triangle beside STEP FX, as a kit's; kept in the browser, `r10e.fxOpen`):
  a row a punch-in that has entries in the pattern, in the firmware's order (PAGE 1 then PAGE 2; its chip names the page
  and key), and **+ ADD** (the picklist: a row for another punch-in). A drag or a click in a punch-in's row places that
  one (no picklist); its blocks move and stretch in their row. Closed: one row, a thin band a punch-in where several
  play. The FM-1's rule (`pattern_t.sfx[64]`, one entry a step): one punch-in can start on a step, others may overlap
  after it; a start on a step another one starts on is refused, said so. Opening or closing keeps the grid box's height
  (its rows scroll inside): nothing below moves. There is no mute of the lane or of a punch-in in it (the firmware has
  none).
- **One frame for every view** (the UI audit, 2026-12-07): no side list; every view starts with the track band
  (twelve chips, the selected one lit; in ROLL a KIT dimmed), the GRID and ROLL boxes are one height (52 % of the
  window) and the dock under them one fixed height (640 px: the header, the step strip, the page's banks scrolling
  inside), so switching views, tabs or tracks moves nothing. The **step strip**: a held step's fields (VEL NOTE LEN
  MICRO PROB COND RATCH RAMP, a KIT's ACCENT, the notes) or the FX lane's block, in a place of their own above the
  banks; empty, it says how to fill it. Header fields keep their places: the page bar's four places (a page the
  pattern lacks: empty), ROLL's ghost readout a fixed field, the pattern box 230 px, a value 60 px (its type-in as
  wide). Steps past LEN and a shorter track's repeats are dimmed by colour (a dashed cap-grey outline, the fill at 80 %
  of the track colour), not opacity (WCAG AA). Space is PLAY / STOP whatever has the focus (outside a text field); a
  focused control takes Enter; a picklist lets the focus go after a choice; a knob clicked takes the focus. Menus close
  with Esc (one of only disabled items too), a scroll, a view switch; a picklist's right-click or Alt-click is Reset to
  default. A double-click on a GRID step is one click (one toggle); in ROLL a double-click deletes the note. The
  notice line shows its whole text on hover.
- **The dock's header** (and PAGES'): the track (chip, number, name: a fixed 300 px block, cut short) and the six
  page tabs SOUND ENV LFO FX ARP TRACK in fixed places, a page the track lacks (ARP on a KIT) keeping its place
  empty; the dock grows to its tallest and keeps it, its rows packed to the top, so switching tracks or tabs never
  moves the header, a tab or the first bank (page_check: a synth, the kit with a sound, a MIDI track, every tab). In
  PAGES the tabs scroll to that page.
- **ROLL and kits.** With a KIT selected the ROLL tab is off (its tip: ROLL is for melodic tracks) and R says so; a
  KIT selected while in ROLL (here or on the FM-1) goes to GRID with one line; back to ROLL is by hand. ROLL's header
  has a track switcher: twelve chips in one row (the one shown lit, KITs dimmed, GRID on hover).
- **½ and ×2** (a narrow pair beside LEN in each track row, the kit's group row and the ROLL header; the track name's
  right-click menu; Shift + H for ½): ½ sets LEN to half (rounded up, 1 at least) through LEN's own path (SCOPE ALL:
  every track to it, as LEN); the steps after it stay in the pattern (dim, back when LEN grows), said the first time
  (`LEN 16 · steps 17-32 kept`); off at 1 step; one UNDO. LEN is typed (a double-click) wherever it shows: a track
  row, the kit's group row, a track's LEN bar, the ROLL header (LEN's control there); BEATS too. A click on a number
  does not redraw, so a double-click always lands on the same element.
- **A note's length in ROLL**: its right end (6 px or a quarter of the bar, the larger: a resize cursor, a white mark
  when pointed at or picked) dragged stretches it live in eighths of a step (`LEN 1.50`; 16 steps the most, `LEN 16.00
  MAX` and a hot right edge); the picked notes and their chord mates stretch together (the FM-1 keeps one LEN a step,
  said once); one UNDO. The left end and the body move the note, never its length. In GRID a step that plays shows the
  same white mark at its right end when pointed at (a sideways drag is its LEN).
- **Keys for the views**: G R P X T F D in the editor's views; Alt + the same letter everywhere, PANEL and PUNCH
  included (their plain letters are the keys': the PANEL's piano, PUNCH's pads).
- **PUNCH** (tab, key F; its pads on the keys: Q W E R T Y U I pads 1-8, Z X C V B N M , pads 9-16, Shift for page 2,
  printed on each pad, held while the key is): the 32 punch-ins as pads, PAGE 1 / PAGE 2 in the FM-1's order and names, each its family's
  colour. A pad held with the mouse (or focused and Space / Enter held) plays its punch-in until the hand lets go, as a
  key held in the FM-1's punch-in layer; several at once. LATCH on: a click keeps a pad playing until it is clicked
  again (off: what it kept lets go). K1-K4 under the pads are the values of the pad played last (the project's, saved
  with it, live while it sounds: a POKE into the head that the FM-1 hands to `core_pin_value`); TARGET as in the FX
  lane's dock. REC is the FM-1's (shown: REC OFF, REC · PLAY TO RECORD, REC · INTO THE LANE): with REC on and playing a
  pad held is recorded into the lane as a key's press is (at the nearest step, its length when let go, the values it
  ended on; one UNDO a take). The FM-1's screen, page and punch-in layer stay as they are. Leaving PUNCH, the window
  losing focus (latched pads stay), closing the page or pulling the cable lets go: the FM-1 lets go of whatever the
  editor held when its lease ends (5 s). While the pads show, SCRATCH and BACKSPIN have their pre-roll (the editor's
  wish, bit 1 of `fxp_t.arm`). A pad's frame goes ahead of the edits waiting (`protocol.js` `put(..., front)`) and is
  taken whatever the generation; on the host simulator a press sounds 4 ms after its frame arrives (the next block).
  Firmware without the verb (0.5.0 before 2026-12-07) answers "does not know": one line says to UPDATE.
- **Where each value lives.** Every cell comes from the firmware's own page layout (`model.pages`), placed once:
  the track's pages hold its SOUND (a KIT's without MIX: the mixer's drum strips), ENV, LFO, its inserts, ARP and the
  track's own GLO cells (RESET, ENGINE OUT CHAN, LO-FI RATE GRIT, TRK SWING); LEN and SPEED are the grid's rows (SCOPE
  ALL sets every track's, as the panel does, and says so); BPM, SWING, KEY and SCALE are the top bar's; BEATS and UNIT the grid's; the rest of GLO
  (TEMPO, GROOVE, PERFORM, MIDI, the global LO-FI) is PATTERNS' SONG; CHAIN its editor; MASTER, EQ, COMP the
  mixer's master; DELAY and REVERB the mixer's returns. The device's own settings (CPU MODE, CLK OFS, PRG CHG) are not
  shown. `tests/web/editor/test_ui.mjs` fails a value shown in two places.
- **Controls.** A number: a knob (drag up / down, Shift finer; − and +; the arrow keys and Page Up / Down when
  focused; Delete or Backspace resets). A double-click on any number (its value, its knob or fader, its name: knobs,
  LEN, BPM, SWING, BEATS, a held step's fields and notes, the mixer's) opens it for typing, pre-filled and selected (as
  the knob shows it: `2.5k`, `120ms`, `L20`, `C3`, `-3`; the value whose text is nearest, through `model.text`; past
  its range held to the end and said); Enter or leaving the field sets it, Esc leaves it. A single click types nothing.
  An Alt-click on it, or the right-click menu's Reset to default, puts the default back (`def` in the view); on a held
  step's lock the menu says Remove lock. Picklists (SPEED, KEY, SCALE, the chain's entries) are chosen, not typed. Three choices or fewer: a row of pads; more: a grouped picklist. A
  value its mode ignores (the firmware's `used` 0) is dimmed and takes nothing.
- **Steps.** A click turns a step on or off. A drag on a step that is on: up / down its velocity, sideways its length
  (in eighths of a step). A press held still 500 ms holds the step only while the button stays down (the FM-1's
  press-and-hold; a press that only lingered, under 0.9 s with nothing edited, is still a click; a press that moves is
  a drag, never a hold). A Shift-click (or H) holds it until Esc, a click on the dock's bar, a click anywhere but the
  dock's controls (empty grid space, another step: it is clicked as ever), another view or another track; every dock
  control keeps it (its tabs, knobs, values typed, picklists, the step strip, their menus). A hold of either kind puts a bar
  across the dock (LOCKING STEP 5 · BASS); no hold is ever on without it. Held (a tan frame): the dock shows the
  step's own fields (a melodic step's NOTE first: its NOTE lock as the FM-1's EDIT K1, the note it plays, a chord moved
  whole, typed as a name like `D#3`, Remove lock on the right-click; then VEL, NOTE LEN, MICRO, PROB, COND, RATCH,
  RAMP; a KIT's ACCENT, no NOTE) and, for a chord, its notes (− / + / typed, × removes one, `+ NOTE` adds one); a
  NOTE lock shows in the grid as the step's note name in a tan frame; every knob then reads and sets that step's lock (marked L), an
  Alt-click or the menu's Remove lock takes a lock off, a parameter that takes no lock and the project's settings are off.
- **Delete / Backspace** (GRID and ROLL; never while typing; Alt + Backspace stays the locks'): the picked steps (or
  ROLL's picked notes); else the step or note under the pointer (outlined on hover); else the step cursor's step, once
  the arrow keys have moved it; else the step clicked last if it still plays. A step goes off as a click turns it off
  (its fields and locks stay in the pattern, as the panel's tap); a note as ROLL's Delete. One UNDO a press.
- **No jumps.** A redraw keeps the window's place, each scroll box's and the focus (`keepPlace`, `overflow-anchor:
  none`); the notice line keeps its 40 px when empty and never wraps, the hold's bar lies over the dock's header right of its tabs (a tab keeps the hold), and
  the dock never shrinks under the hand (its tallest height so far as its minimum). page_check clicks 40 times around
  a playing editor and wants the window and every scroll box exactly put and no layout shift.
- **Picked steps.** A Cmd / Ctrl-drag rectangle picks the steps that play under it (any tracks), a Cmd / Ctrl-click
  one; Cmd / Ctrl-A the selected track's on the page, Cmd / Ctrl-D, Esc or a plain click elsewhere none. A drag on a
  picked step edits them all by the same amount (clamped): sideways a move by whole steps (onto empty steps only,
  wrapping inside each track's LEN, the page turning past the grid's edge; a kit's step, which the FM-1 cannot move, is
  copied with its fields and locks and cleared), up / down their VEL, from the right edge (a white strip) their LEN,
  Alt their MICRO. Shift + Left / Right moves them, Alt + Left / Right their MICRO, Delete / Backspace takes them off,
  the right-click menu clears their locks or deletes them. A Shift-click on a picked step holds them all (one track's
  lane only): a knob sets its lock on each, LOCKS FULL said once before anything is sent. Every action is one UNDO.
- **MICRO.** An Alt-drag (Option on a Mac) on a step that plays moves it sideways off the grid: its MICRO (the step
  field `SV.MICRO`, −12..+12 in 24ths of a step, the EDIT page's range), at least 4 px a unit, `MICRO +5` on the step
  while it moves, one UNDO. With the step cursor on a step, Alt + Left / Right nudges it one unit (said in the notice
  line). The held step's MICRO cell stays its one control; the offset is its display handle.
- **Locks off.** A right-click (a menu of the editor's own, arrows and Enter, Esc closes; the browser's menu stays
  everywhere else): on a locked knob while a step is held, Remove lock; on a step (GRID) or a note (ROLL), Clear locks
  on this step and Delete step; on a track's name or row, Clear all locks on this track (a kit's sound row: that sound;
  the kit's group row: every sound); on a knob with no step held, Reset to default and Clear this parameter's locks on all
  steps (only when a step locks it); on any other number, Reset to default. Keys: Alt + Backspace (Option + Delete) the held step's or the cursor's step's locks; Shift + Alt +
  Backspace the selected track's (or kit sound's), after a question in the notice line (`Clear all 23 locks on BASS?
  Enter / Esc`). Each is one edit on the copy (`ew_unlock_range`), one UNDO, its LOCKS frames of 96 entries at most;
  the LOCKS count follows, a refusal is one notice.
- **Gestures.** A drag is one gesture: its first edit carries the UNDO mark, so one UNDO takes it back whole. While
  an edit of a value is on its way the newer ones wait, only the latest is sent (`core.js` `send`), at the link's pace
  (30 ms a frame at least): a 2 s drag sends tens of frames, never a backlog. A drag never stops the view: the grid
  keeps redrawing under the hand (the FM-1's own edits, the playheads; the moves are the window's, and the drag puts its
  preview back on the new elements), only a value being typed holds redraws until it is done.
- **Selection.** A track or sound clicked here is SELECTed on the FM-1; the FM-1's selection (its telemetry) is
  followed here when it changes there.
- **Keyboard** (never while typing in a field, never in PANEL: the panel's own keys apply there): space PLAY / STOP;
  1 to 9, 0, -, = tracks 1 to 12; up / down the track (a kit's sounds); left / right the step cursor (its page shown);
  Alt + left / right its MICRO; [ ] or Page Up / Down the page; Enter the step on / off; H hold it; M mute, S solo the
  selected track or sound; Shift + H ½ (Shift + D ×2); Alt + Backspace its step's locks, Shift + Alt + Backspace the track's (asked); G R P X T F D
  the views; Cmd / Ctrl-Z UNDO; Esc lets a held step go (or answers no), then the FX lane's block; Delete the FX lane's
  block selected; in PUNCH a focused pad plays while Space or Enter is held.
- **Look.** The FM-1's CANDY-32 tokens (`app/src/ui/theme.h`): the menu box `#0a0e0c` with its bevels, each page its
  colour (SOUND glow, ENV voice 2, LFO voice 3, FX voice 4, the project's lemon, EDIT tan, ARP sky) as title chips with
  black text and the knobs' arcs, each track one of the four voice colours, Press Start 2P for labels and VT323 for
  values. The pairs and their contrast are listed at the top of `editor.css` (WCAG AA on the box's top band).
- **No mirror in the editor.** The screen mirror costs the USB time the sync needs: the editor never runs it; the PANEL
  view does, only while shown.

## The frames it uses

All fm1-base's (read there, never changed here); `web/site/remote/frames.js` builds and reads them, and
`tests/web/test_frames.mjs` checks its bytes against `fm1-base/tools/fm1_remote.py` command by command.

| Frame | What |
| --- | --- |
| `F0 7D 4C 43 01 b0 b1 F7` | the buttons held (bit = FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+), 7 bits a byte |
| `F0 7D 4C 43 02 k0 k1 k2 k3 F7` | the keys held (bit k = key k, F3 = 0 .. G5 = 26) |
| `F0 7D 4C 43 03 enc 64+n F7` | encoder (SELECT ALGO PRESET K1..K4 = 0..6) turned n detents, -63..63 a frame |
| `F0 7D 4C 43 04 lo hi F7` | MASTER 0..4096; 4097 the pot's own again. Each `4C 43` is answered `F0 7D 4C 43 op F7` |
| `F0 7D 4C 47 F7` | the log: one line a frame `F0 7D 4C 47 <ASCII> F7`, then `end` (device/main_fm1.c log_frame; app_log) |
| `F0 7D 4C 48 F7` / `.. 43 4C 52 F7` | the crash history / erase it (device/crashlog.c) |
| `F0 7D 4C 53 F7` / `.. 43 4C 52 F7` | the debug stats / erase them (device/dbgstats.c) |
| `F0 7D 53 52 01 01 F7` | the screen reader's HELLO (device/announce.c): answered `01 01 name 00 words-link`; again every 2 s |
| `F0 7D 53 52 03 F7` | WHERE: everything on the screen, as SAY frames `F0 7D 53 52 10 flags text F7` |
| `F0 7D 53 52 02 F7` | BYE: stop (sent when LISTEN is switched off and when the page closes) |

The page sends one frame at a time, 30 ms apart (60 ms after a press, so a click is held long enough to be scanned):
back to back the FM-1 may drop one, as `fm1_remote.py release-all` notes. Turns are summed for 25 ms into one frame.

## The app's frames (firmware 0.1.4)

Built in 0.1.4 (`app/src/core/remote.c`, `dev/bench.c` (`core/bench.c` until 0.4.3), `core/govern.c`, the glue in `app/app.c`). The page reads them
(`frames.js` `parseTelemetry`, `parseBenchRow`) and says "r10.groove 0.1.4 adds it" when nothing answers. From a
terminal: `tools/device_telemetry.sh` and `tools/device_bench.sh` (`tools/device_remote.py`, below).

### The battery's reading (0.3.8: in the log, no frame of its own)

The header's battery % (docs/DESIGN.md § UI, The battery) stands on one constant, `BATT_RAW_FULL` in
`app/src/core/batt.h`: the converter's counts for a full cell. The log has what it takes to measure it, in two lines
after the app's others. This is the measurement the constant's 630 comes from (one FM-1, 2026-12-03, a full cell, the
cable in for minutes, on the first 0.3.8 build, whose constant was 655: with 630 the same reading prints `mv 4177`
and `pct 100`):

```
~/fm1-venv/bin/python fm1-base/tools/fm1_remote.py log | grep "groove batt"
log: groove batt raw 629 avg10 6295 mv 4017
log: groove batt pct 87 shown -2 usb 1 supply 0
```

`raw` is the converter's reading now (10 bits; 0: not read yet), `avg10` the app's average of it x 10 (16 s; it
starts over when USB power comes or goes, and the header's number is back 2 s after),
`mv` that average as the cell's volts by the constant; `pct` the curve's % before the steps of 5 and the latch,
`shown` the number the header shows (-1: none, the cell alone; the first 0.3.8 builds printed -2 for their USB
mark, as below), `usb` whether a USB host has configured the port (the header's plug mark),
`supply` fm1-base's `plat_battery_charging` (by its registers: 0 no 5 V, 1 or 2 5 V in, -1 not read).

**`supply` is not a sign of USB power on an FM-1.** The measurement above has `usb 1 supply 0`: the cable in, the
port configured, the FM-1 running from it, and the chip's register says no 5 V. The header's plug mark therefore
comes from the port alone (`usb 1`: plugged into a computer that is awake); a wall charger or a power bank shows no
mark, and its number is not the charge while it charges either (docs/DESIGN.md § UI, The battery).

The log is read over USB, so always with the plug mark up (`usb 1`): the reading, and the number the header shows
with it, are then the cell on its charger: 100 on a full cell, high while the cell charges. The
constant is measured on one unit, and units spread a few % (10 counts are about 10 to 16 points of %). To measure
another FM-1: charge it fully, leave the cable in 20 s or more after a start or a re-plug, ask for the log and put
`avg10` / 10 (rounded) in `BATT_RAW_FULL`: with the charger done the cell stands at its full voltage, taken as
4.18 V. Then the check, which needs no computer: pulled off the cable, a full FM-1 shows 100% two seconds later.

### How app SysEx gets in and out (what fm1-base has, checked against it)

- **In:** `#define APP_SYSEX` in `app/app.h` and `int app_sysex(const uint8_t *p, uint32_t n)` in `app/app.c`. The
  main loop (device/main_fm1.c, after `app_loop`) offers each SysEx from USB to the platform's own readers first (the
  screen reader, log, crash history, stats, remote, then WiFi / Bluetooth ones when built), then to `app_sysex`; `p` is
  the bytes between F0 and F7, at most 640 (`OTA_FRAME_MAX`, felucca-bsp `chip/ota.c`); return 1 when the frame is the
  app's. Longer frames would need `APP_SYSEX_BYTE` (every byte, in the USB interrupt). Main loop only, never the
  render. The host simulator routes a script's `sysex HEX` the same way (`expect_sysex`, `sysex_out`: plat_host.c).
- **Out:** `plat_sysex_send(frame, n)` puts a whole F0..F7 frame in the SysEx send ring: 128 USB-MIDI packets of 3
  bytes (`SXQ`, device/unity.c; felucca-bsp's own default is 64), about 384 bytes, sent before notes. It returns -1 with
  no computer, and it can wait up to 200 ms when the computer stops reading, so a sender checks `plat_sysex_room()`
  first (a frame of n bytes takes ceil(n / 3) packets: `app.c grv_room`) and skips or waits a pass rather than block.
  `plat_sysex_begin / put / end` stream one long frame (a put gives up after 30 ms without a packet read; an open stream
  is cut after 250 ms). `plat_usb_session()` changes on every new connection: the telemetry lease is dropped then.
  `plat_sysex_room`, `plat_sysex_queued`, `plat_usb_session` and the stream calls are built only with `APP_SYSEX`
  (`plat_sysex_send` always exists; with `APP_SYSEX` it also returns -1 before a computer has set the FM-1 up).
- **The id:** under `F0 7D` (non-commercial) fm1-base uses `4C 41`, `4C 43`, `4C 44`, `4C 47`, `4C 48`, `4C 53`, `4C 57`
  ("L" + a letter) and `53 52` ("SR"); the update framing (backup, mirror, installs) starts `F0 00 ..`. r10.groove's is
  **`F0 7D 52 47` ("RG") cmd ...**, 7-bit bytes; `52 47` appears nowhere in fm1-base's device code. If fm1-base takes
  it later, the app moves (the page has the id in one place, `frames.js` `RG`; the firmware in `core/remote.h`).

| cmd | Direction | Frame |
| --- | --- | --- |
| `01` | host -> FM-1 | telemetry on at `hz` (1..30, more is 30), `00` off: `F0 7D 52 47 01 hz F7`; a lease, off 5 s after the last one, and at a new USB connection |
| `01` | FM-1 -> host | a telemetry frame (below), `hz` times a second while on (one skipped when the ring has no room) |
| `03` | host -> FM-1 | the bench: `F0 7D 52 47 03 F7`, or `03 01 F7` to time the engines on the second core too (opt-in); 0.2.9: `03 f m0 m1 m2 F7` for some kinds of rows only (f the flags byte, then a mask of kinds, 7 bits a byte, lowest first: § The bench; no mask, or 0: everything); 0.2.10: `03 f m0 m1 m2 pat F7` picks pattern pat (1..64: A1 .. D16) first, as the panel does while stopped, for the song and live rows (it stays picked; the pattern that played is packed back into the bank first, "bench: no room" if it does not fit); refused while playing: "bench: stop first"; while one runs: "bench: busy"; 0.4.3: a release build has no bench and answers every `03` with "bench: not in this build (a release build)", doing nothing else: § The bench) |
| `04` | host -> FM-1 | DUMP (0.1.6): `F0 7D 52 47 04 src F7`, src 0..3 a saved slot, 7F the project in RAM; answered with the dump's frames (below) or one line ("dump: empty slot N", "dump: busy" ...) |
| `04` | FM-1 -> host | the dump: `04 00 src len5 crc5`, then `04 01 off5 packed` pieces, then `04 02 crc5` (§ Backup and restore) |
| `05` | host -> FM-1 | RESTORE (0.1.6): `05 00 slot len5 crc5` begin, `05 01 off5 packed` pieces, `05 02` commit, `05 03` abandon; each answered with one line "restore: ..." and its end |
| `06` | host -> FM-1 | LOAD (0.2.9): `F0 7D 52 47 06 slot F7`, slot 0..3: that saved slot into the machine, exactly as the panel's LOAD (the project in RAM is replaced, unsaved changes and all; the slot becomes the one SAVE writes and the FM-1 starts with); stopped only. Answered with one line and its end: "load: done slot N", "load: stop first", "load: busy" (a bench, a dump or a restore under way), "load: no slot N", "load: empty slot N", "load: other version in slot N" (nothing changed), "load: bad project in slot N" (the factory project plays, as the panel's) |
| `07` | host -> FM-1 | DEFAULTS (0.4.1): `07 00 packed` write, `07 01` read, `07 02` clear (§ Defaults); a write and a clear answered with one line "defaults: ..." and its end |
| `07` | FM-1 -> host | the read's answer: `F0 7D 52 47 07 01 on packed F7` |
| `08` | both ways | the editor (0.5.0): HELLO, KEEP, PULL, POKE, LOCKS, VERB, CHECK in; the fingerprint, DATA, SYNC, BANKEND, ACK out (§ The editor) |
| `10` | FM-1 -> host | a text line: `F0 7D 52 47 10 <ASCII> F7` (the bench's rows, its refusals), 60 characters at most |
| `11` | FM-1 -> host | the end of an answer: `F0 7D 52 47 11 n F7` (n lines sent, 7 bits of the count) |

Other commands with the id are taken (`app_sysex` returns 1) and ignored. `02` stays reserved (r10.groove's own screen
strips: not needed, fm1-base's mirror fits).

### Telemetry (`01`)

A 272-byte body (version 5, 0.5.0: version 4's 222 bytes, then the editor's block of 50, below; version 4, 0.2.7: version 3's 137 bytes, then each track's voice time; version 3, 0.2.6: version 2's
55 bytes and the render's stage profile; version 2, 2026-12-01 to 0.2.5: 55 bytes, 12 tracks; version 1, firmware
0.1.4 to 0.2.x, 43 bytes with 8: the page and `tools/device_remote.py` read all five), every value 7-bit, made in the
main loop from what the app keeps; 278 bytes on the wire (93 USB-MIDI packets), 2.8 KB/s at 10 a second:

| Byte | Value | From |
| --- | --- | --- |
| 0 | version 3 | |
| 1, 2 | CPU % core 1, core 2's job % of a block | `plat_cpu_pct()` (core 1's whole time in the render, its wait for core 2 in it), `core.job_ticks` (as `groove c2`) |
| 3, 4 | the estimate % per core (raw: before the correction) | `core.mix.core_pm[0..1] / 10` |
| 5, 6 | underruns, low 7 bits then the next 7 | `plat_xruns()` |
| 7 | cores running (1, 2) | `plat_cpu2_on()` |
| 8-19 | voices sounding per track (12) | the pool's voices, counted by track (main loop, 24 reads) |
| 20-31 | engine id per track (`engines/engine.h`) | the project |
| 32-43 | each track's peak since the last frame, dB below full scale 0..126, 127 silent | `core.mix.trk_peak[]`, then `mix_meter_reset` (nothing else reads the meters on the device: the host scenarios' `expect meterreset` only) |
| 44 | the master's peak (after the limiter), same scale | `core.mix.out_peak` (one value: the mix keeps no L / R) |
| 45, 46 | send A and B input peaks | `core.mix.send_in[0..1]` |
| 47, 48 | voices the governor shed, 14 bits | `core.vp.sheds` |
| 49-52 | the governor's correction per core x 100, 14 bits each | `core.gov.ratio[0..1]` (docs/DESIGN.md § CPU budget) |
| 53 | flags: 1 playing, 2 the bench runs, 4 the mirror is built in, 8 CPU MODE LOW LAT (clear: POWER; 0.2.5), 16 a dev build: the bench is built in (0.4.3; clear on a release, and on 0.4.2 and older, which have it in every build) | `core.cpu_mode`, `bench_dev_built` |
| 54 | the bench's progress %, 127 none | |
| 55 | the stage profile's window number (7 bits: a new one each quarter second; frames between repeat it) | app.c `grv_prof_take` |
| 56, 57 | the window's blocks, 14 bits | `core.prof` (core.h `core_prof_t`) |
| 58, 59 | underruns in the window, 14 bits | `plat_xruns()` at the window's ends |
| 60 | the stage count S (19) | `CP_N` |
| 61 .. 136 | per stage, 4 bytes: its average over the window's blocks, then its worst block, per mille of a block (5.8 ms), 14 bits each | the render's clock reads (below) |
| 137 | the track count T (12; version 4) | |
| 138 .. | per track, 7 bytes: its voices' time on average and in the worst block (per mille, 14 bits each), the voices sounding on average x 10 (14 bits), the most at once (7 bits) | `vpool_t.trk_tk` (a clock read after each voice rendered a chunk, on the core that renders it), the pool's voices counted a block |

| 222 .. 271 | version 5 (0.5.0): the editor's block (`core/edit.h` `ed_tel`): 222 its length after it (49); 223 the track on show (0-11), 224 its sound (a KIT's, else 0), 225 the page (`ctl/nav.h` `PAGE_*`), 226 its bank as shown, 227 the pattern playing (0-63), 228 the one queued (127 none), 229 the one PRESETS stands on, 230 the editor's generation, 231 flags (1 an editor holds the lease, 2 unsaved changes (SAVE lit), 4 REC armed, 8 step entry, 16 a count-in runs, 32 HOME's layer open), 232 the step page, 233 the chain's place (127 none, 126 paused), 234-235 the pattern's 16th sounding (14 bits; 16383 stopped), 236-247 each track's step sounding (127 stopped), 248-259 the six mute and solo words as they play (`seq/seq.h` `SM_*`, 14 bits each), 260-271 the same words' changes waiting for their boundary | `nav_t`, `core_t`, `core_mute_view`, `core_mute_waiting` |

Version 1's bytes 32-42 are version 2's 44-54 (the per-track runs 8 long).

The stages (0.2.6, `core.h` `CP_*`; on `plat_ticks24` through `core_hooks_t.ticks`, read by both cores, about 30-60
reads a block: the bench's `micro TICK` row prices one): the first core's **begin** (the output's clear and
`mix_begin`), **seq** (`seq_block`), **split** (`mix_keys`, `core_split`, the job's hand-over call), **disp** (the
events' dispatch: the voice loop's time less its voices), **voices** (its group's, or all on one core, or a refused /
dropped job's group 1), **tracks** (`mix_tracks`: post hooks, inserts; likewise), **wait** (for the second core),
**faders** (`mix_sum`: the faders, the sends' inputs, punch-ins on a track), **sends** (the tail's send buses with the
MASTER's send punch-ins and the slots' values), **pins** (the MASTER's punch-ins), **master** (its slots, EQ, COMP,
LIMITER, meter), **click**, **tail1** (a stashed POWER tail no job ran) and **total** (the whole `core_render`; total
less the others: the merge, the bends, the estimate); then the second core's job: **hand** (from the first core's
`plat_cpu2_run` call to the job's first instruction), **voices**, **tracks**, **tail** (POWER's stashed tail) and
**total**. A block with no job has the job's stages 0 (so their averages are over every block).
Since 0.2.12 (LOW LAT: the faders in the legs, the sends a block behind in the job; docs/DESIGN.md § Render) the
same stages hold: **faders** is the first core's group's faders in its leg plus what is left after the join (the
second group's partial sum added, the punch-ins' target track); the job's **tracks** has its group's faders too; the
job's **tail** is the DELAY and REVERB on the last block's send buses (POWER: its stashed tail, as before); the
first core's **sends** is what is left of them after the join: the two groups' send sets joined, the master's send
punch-ins, the returns added (and the FX themselves when no job ran them: one core, a refused or dropped job).
`tools/device_telemetry.sh --prof` prints them each second (the windows heard: averages weighted by blocks, the worst
block of any, the underruns) in place of the per-track line, then (version 4) a line a track: its engine, voices on
average (the most), its voices' time avg/worst. A voice's time is its engine, chain and gains into the track (a
lowered rate's set too); the control tick (envelopes, LFOs, targets) stays in the voices stage, not the track's.

### The screen mirror

Built in (`mirror = true` in `app/fm1.toml`, `APP_REDRAW` sets `ui.redraw_all`). The screen has no framebuffer in RAM:
the app draws 240 x <= 144 px canvas strips and blits them; fm1-base's device/mirror.c hooks `lcd_blit` / `lcd_fill`
and sends each rectangle as it is pushed, run-length coded on RGB565 with a 64-colour cache, in the update framing
(`F0 pack7(00 59 cmd len24 body ~sum8) F7`), in its own 4 KB ring after the notes. A rect that does not fit is dropped
and its rows marked dirty; `app_redraw` then draws the whole screen again, and a hash per 30 px row segment skips what
the viewer already has. Input reports (buttons, keys, the lights) come 50 a second at most. A host keeps it on with a
request every 2 s (off after 6 s). The page decodes it (`frames.js` `createMirror`): **MIRROR** draws the screen over
the drawn panel and lights its buttons and keys from the input reports.

Its cost, measured by `./build.sh` (0.1.4): about 9.8 KB of the pool (the row hashes `mr_seg` 240 x 8 x 4 = 7,680 B,
the frame buffers `mr_msg` and `mr_wire` about 2.1 KB) and about 5 KB of .bss (the ring `mr_q` 4 KB in felucca-bsp's
usb.c, the frame's hashes 1 KB); the events mode's 6 KB state is not built (no `APP_MIRROR_STATE`). The pool keeps
13,376 B free (fm1-base's default 8 KB spare holds). `MR_SEGW` 60 in app.h would give 3.75 KB back if the pool is
needed later (coarser skips). The main loop's time to code a blit is bounded by the ring's room (never in the audio
interrupt).

### The bench (`03`)

**A dev build's only (0.4.3).** Public releases leave the bench out: 29.3 KB of the app slot and 2 KB of RAM
(docs/DESIGN.md § RAM and flash). A release answers `03` with "bench: not in this build (a release build)" and
touches nothing; its telemetry's flags have no DEV bit (16). To bench a version, build its dev twin and flash that:

    ./build.sh --dev --release X.Y.Z      # app/build/r10.groove-X.Y.Z-dev.fwsc: the release's version and identity

In 1.0 choose one bench per target build. `--dev` includes the calibration rows, noteon and span.
`--dev-live` selects song, live and livex. `--dev-lab` selects micro, cache and cont with prerequisites.
The host keeps all rows. A request outside the selected build reports which flags to use.

`--dev` sets `GROOVE_DEV=1`, which `tools/gen_dev.py` (app/fm1.toml `gen`) writes into the build's `grv_dev.h`; only
`app/src/dev/` reads it (`bench.c`: the bench, or with 0 a stub). The dev units are the last ones linked (fm1.toml
`o2`, `src/dev/*.c` last) and the flash pass (`tools/size_pass.py`, `DEV`) puts their code and constants after
every other unit's constants and ignores what they reach elsewhere, so the two builds of one tree have every other
function and every constant in the flash at the same address (checked on 0.4.3: 1,289 functions and 567
constants, none moved). That matters because a single engine's row moves by ~14 % with its code's place alone: the
dev build times the layout that ships. Not the same: RAM objects after the bench's 2 KB of `.bss` (the pool among
them) sit 2,052 B higher in the dev build (RAM: the flash cache does not see them); the version string is the release's, so the crash
records' build id (`FM1B_BUILD`) is too. The four functions in other units that only the bench calls (`fxi_set`,
`core_block_events` with `voice_event`, `rg_cat_dec1`: 328 B) stay in a release (the stub's `KEEP`), or everything
after them would move. A dev build of a release's version replaces that release's package in `app/build/` (dist/
keeps it). The LOAD frame (`06`, the bench's `--load`) stays in releases: it is `app.c`'s glue on the panel's own load
(about 300 B, nothing a pure dev unit could hold) and the site's frames speak it. The host's builds (the simulator,
the unit tests: `-DGROOVE_DEV=1`) always have the bench; the export's renderer and the host tools never call it.

`dev/bench.h` has the design. In short: only while stopped (it refuses while playing and says why); it runs in the
render, one timed bench block (256 frames) an audio block, in place of the machine, the output silent, MIDI in
dropped, the panel ignored (app.c) and the screen showing BENCH (SILENT) with its progress. Timed with
`plat_ticks24` (24 ticks a microsecond, TIMER4: a resolution of 15 CPU cycles), median of 64 timed blocks an item
after 4 warm-up blocks, so the main loop runs between two timed blocks as it does in play (the flash cache is not
flattered by back-to-back runs). About 950 items (0.2.20: PIANO's six engine rows and its note-on rows; 0.4.0: HORN's), about 7 minutes (0.2.10: the note-on rows, 25 s) (0.2.6: the 6 contention items and the clock read; 0.2.7: the song, the "mix 8va" diagnostics, the cache rows; 0.2.9: the live rows, 25 s), or a part of them (0.2.9: `--only`, below). At the end the project's head (everything but the
bank: 2,692 B, kept in the preset save's idle bank copy) is put back, the voices and FX start from scratch.

Rows (`bench_row`), per mille of one core (a 5.8 ms block = 1000; the numbers here are examples, not readings):

    bench start items 421 blocks 64 c2 on fw 0.1.5          (the answer's head)
    pool r44 pm 4.1                                         (the pool's block with no voice: taken off every eng row)
    c2 job pm 1.2                                           (a do-nothing job handed to core 2 and waited for; "c2 job off": one core)
    eng VA m0 r44 v1 pm 33.1 c2 40.2                        (a voice: engine + chain; m the variant, r the rate, v voices held)
    post ORGAN typ pm 17.0                                  (an engine's post hook, a track)
    fx SAT typ mono pm 4.0                                  (an insert, a block: typ / max, mono / st)
    send DELAY max pm 30.0                                  (DELAY / REVERB, typ / max)
    master typ pm 22.0                                      (the master's EQ, glue COMP, LIMITER; max: EQ and COMP on)
    pin STUTTER pm 50.0                                     (a punch-in while it sounds; "pin NAME max": every value at its top)
    mix empty pm 31.0                                       (core_render with nothing sounding; mix 8va: a VA voice on each of tracks 1-8, one core)
    micro FDIV pm 2.1 cyc 17.1                              (a primitive 256 times: cyc, its CPU cycles a pass)
    stage VA m0 v4 eng pm 25.0                              (a stage of a voice: zero eng svf add ctl tick)
    mixst 8va master pm 30.0                                (a stage of the mix: clear begin seq voices tracks sends master tail)
    cont 4va c1 pm 120.3 busy 168.2 x1.40                   (the cores' contention: alone, beside the other core's hog, the factor)
    song pm 812.0 max 990.1                                 (0.2.7: the project in RAM played 2 s on one core: mean, worst block)
    song T3 KEYS pm 120.4 max 180.2 v2.0                    (.. track 3's voices: mean, worst block, voices sounding on average)
    live LOWLAT pm 1050.3 p50 1010 p90 1300 p99 1580 max 1620   (0.2.9: the project as it plays, 10 s: a block's whole first-core time)
    live LOWLAT late 850 of 1723 xr 800                     (.. blocks over a whole block, of the blocks timed; the platform's underruns meanwhile)
    live LOWLAT gov 126 105 197 shed 12 steal 3             (.. the governor's three ratios x 100 after it; voices it shed, voices stolen)
    live LOWLAT valve debt 540 admit 12 fast 3 deep 0 mute 0    (0.2.13: the debt valve: its highest debt, voices stolen at admission, by FAST, by DEEP, its mutes)
    live LOWLAT c2 voices pm 570.2 max 1100.3               (.. a stage of the render's own profile: mean, worst block; 19 rows)
    livex LOWLAT pm 1100.0 p50 1050 p90 1350 p99 1600 max 1650   (.. the same with nothing shed: the project as written; the same 23 rows)
    livex LOWLAT abort blk 37 debt 2045                     (0.2.13: as written it is over the machine: the valve muted at timed block 37 and the item ended there)
    live LOWLAT worst blk 812 pm 1362 on 5/3 off 2/1        (0.2.10: the worst block: its place in the run, its time, note-ons core 1/core 2, note-offs)
    live LOWLAT worst spans 3/2 voices 14>19 steal 1 shed 0 (.. the spans each core rendered in it, voices sounding before>after, stolen, shed in it)
    live LOWLAT worst begin 12 seq 9 split 14 disp 359      (.. that one block's stages, 6 rows: .. voices tracks wait / faders sends pins / master click tail1 / total c2hand c2tail / c2voices c2tracks c2total)
    live LOWLAT lmean n 15 on 2.1/1.4 off 1.0/0.5           (0.2.10: the late blocks' means: how many, note-ons and note-offs a block on each core)
    live LOWLAT lmean spans 2.3/2.1 noteon 14 none 1        (.. spans a block on each core; late blocks with a note-on, and with none)
    live LOWLAT lmean begin 12 seq 9 split 14 disp 180      (.. their mean stages, the same 6 rows; with no late block only the "lmean n 0" row)
    noteon KEYS pm 31.2 warm 12.1 cyc 65180                 (0.2.10: one note-on, cold and warm; cyc: the cold one in CPU cycles)
    noteon KEYS x4 pm 60.3 cyc 125980                       (.. a chord of 4 at one frame, cold: its total)
    noteon KEYS part lane pm 9.4 cyc 19640                  (.. a part of the cold note-on: scan zero cost lfo eng lane ctl)
    span mixed8 pm 467.0 s2 520.1 s4 640.2                  (0.2.10: 8 voices of 8 engines as one span, two, four)
    mixq 8va pm 350.1 p90 380.2 max 512.0                   ("mix 8va"'s blocks: p50, p90, the worst)
    mixp 8va pm 352.0                                       (.. its total with the bench's stage profile on, as mixst runs)
    mixn 8va pm 350.0                                       (.. its total with the render's own clock reads off)
    mixcp 8va voices pm 250.3                               (.. one of the render's own stages, CP_*, its clock, no bench profile)
    cache mixed8 pm 300.1 sum 220.0 x1.36                   (the code cache: a block of 8 voices against the sum of their eng rows)
    cache sends pm 120.3 sum 80.1 x1.50                     (0.2.12: the mix's DELAY + REVERB right after 8 engines' voices; sum: with none before)
    cache master SAMPLER pm 118.0 sum 100.2 x1.18           (.. the master chain with a SAMPLER slot, likewise)
    bench done

The finer items (0.1.8, docs/DESIGN.md § CPU budget): `micro` times one primitive in a loop of 256 (LOOP an int
load, add and store; FADD a float add chain; FMUL independent multiplies with a load and store; FMAC a multiply-add
chain; FDIV a divide; F2I, I2F the conversions; LD16, ST16 a 16-bit line's read and write; STLD a load right after a
store to the same word; POOL, BSS, FLASH16 loads from the pool, .bss and the flash; DENORM FMUL on denormals; BRANCH a
choice on noise; CALL a call; EXP2, SINT, OSCSIN `fm_exp2f`, `fm_sin_turns`, the sine table; CONV24 the 24-bit
output; TICK, 0.2.6, a read of the clock through the hook, the stage profile's unit of cost), `cyc` its cycles a pass
at 360 MHz (the loop's own included: LOOP's). `stage` runs an engine item (r44, its
v4 count) with the render's stage profile on (`vpool_prof`) and gives one stage a voice: zero (the buffer's clear),
eng, svf, add (the gains into the track), ctl (the control tick of a voice) and tick (the whole tick, the LFOs and the
walk too); for VA m0 and m1, FM2 m1, STRINGS m0, BRASS m0, CHOIR m1, ORGAN m1, KIT m0 and m6, BASS m0,
KEYS m1, MALLETS m0, ENSEMBLE m0. 0.4.4: one VA m0 voice at each rate too, `stage VA m0 v1 r44|r22|r11 STAGE`, and at
22 and 11 kHz three more stages, the lowered set's: set (render_set's own work before its voices: the two scans,
the histories' starts, the channels' clear), loadd (the voice's gains into the set's channels) and up (the
interpolators, their history copies, the sum into the track): what a 22 kHz track costs over a 44 kHz one (docs/
CPU-STATUS.md § 0.4.4). The noteon rows strike every engine since 0.4.4 (BRASS, ORGAN, ENSEMBLE added). `mixst` gives one stage of "mix empty" / "mix 8va" a block: clear, begin, seq,
voices, tracks, sends, master, tail. A profiled interval's own ticks (two readings back to back) are taken off each.
The mix items start the master from scratch (0.1.8).

The live rows (0.2.9, `live` and `livex`, right after `song` while the project is still the one in RAM): the
measuring stick for "does this song play". The bench runs `core_render` every audio block exactly as the audio
callback does: the split, the second core's job, the mix, the governor (the main loop feeds its correction from the
measured load meanwhile, as in play), in the device's CPU MODE (the rows say `LOWLAT` or `POWER`), then the 24-bit
conversion (its words silence: MASTER at 0), from the pattern's start for 1,723 blocks (10 s) after 4 untimed ones;
then stopped again. With the render-ahead trial (0.2.12, `audio_ahead`: docs/DESIGN.md § Render) a block over 1000
no longer drops out by itself: `late` then counts the blocks over one block's time (absorbed while the render
catches up within two halves), and `xr` is the count of real dropouts. (A project that does not start, an empty one
or one waiting for a clock: one row, `live LOWLAT none`.) `live` lets the governor shed as it does in play; `livex` sheds nothing (`mix_t.noshed`): the raw
cost of the project as written. 0.2.13: both play with the debt valve as the device has it (docs/DESIGN.md § CPU
budget "0.2.13"; `live`: all of it, and the admission; `livex`: its mute alone), and each has a valve row: the
highest debt (per mille of a block the renders fell behind), the voices stolen at admission and by the valve's FAST
and DEEP steps, its mutes. A `livex` the valve mutes ends at that block: its valve row reads `livex LOWLAT abort blk
N debt D` (N: the timed blocks played; before the first timed block: that row alone), the other rows are the blocks
up to there. That is the bench's answer to a project far over the machine (0.2.12 reset there: every block ran
late, so the main loop and its watchdog feed got no time). Every other bench item runs with the valve off (their
loads are the measurement) and the bench rests 8 blocks after 64 late ones in a row, so no item can hold the main
loop off for long. Each gives 23 rows: the spread of a block's whole first-core time, the render and the
conversion (what decides an underrun: `pm` the mean, `p50` / `p90` / `p99` from a histogram of 25 per mille bins, a
straight line within a bin, `max` the worst block); `late` the blocks over 1000 of the blocks timed, and `xr` the
platform's own underrun count over the item; `gov` the governor's three ratios x 100 after it (the first core's
parallel part, the job, the first core's serial part: docs/DESIGN.md § CPU budget), `shed` the voices it shed in the
item, `steal` the voices stolen; then every stage of the render's profile (§ Telemetry's stages: `begin` .. `total`,
then the job's as `c2 hand` .. `c2 total`), mean and worst block. What they cannot reproduce: MIDI out is off (no
note, CC or clock leaves, and none comes in), so what a MIDI track's sending costs is not in them; the main loop
draws the BENCH screen and builds no telemetry, so the cache it leaves between blocks is not a playing screen's; the
first blocks start from an empty voice pool (as a start from stopped does). The bench's own measuring adds two clock
reads inside the timed span (under 0.1 per mille) and about 2 per mille a block outside it (the sums, the histogram,
a buffer's clear), so `late` and `xr` read at most a hair high. The governor's ratios move during the rows as they do in play
(4 s to settle) and stay as the rows left them.

The late blocks' anatomy (0.2.10, in the live rows). The stage rows' `max` are each stage's worst over all blocks,
which come from different blocks; `worst` is one block, the one with the longest first-core time: its place in the
run (`blk`, 0-based among the timed blocks: x 5.8 ms from the 4th block), its time, its note-ons on the first core's
group / the second's and its note-offs likewise (`core_block_events`: the render's events after the split), the
spans each core rendered in it (`vc_grp_t.spans`: a span is the frames between two of a group's events, and every
engine's voices run once a span, so 1 is a block with no event mid-block), the voices sounding before and after it,
the voices stolen and shed in it, then all 19 of its stages in six rows of `key value` pairs (per mille, whole; the
job's as `c2hand c2voices c2tracks c2tail c2total`). `lmean` is the same as means over the late blocks (over 1000):
`n` how many, the events and spans a block, `noteon N none M` how many of them had a note-on and how many had none
(late with no note-on is steady load; late with one is the note-on's work or its extra span), then their mean stages.
The bench counts the voices before and after each block and reads the block's events outside the timed span.

A pattern first (0.2.10: `tools/device_bench.sh --pattern P`): the request's sixth byte after the mask, 1..64 (A1 =
1 .. A16 = 16, B1 = 17 .. D16 = 64; the tool also takes the screen's name, `--pattern A2`). The FM-1 picks it as the
panel does while stopped (the pattern that played goes back into the bank), then runs the bench; the song and live
rows play it. It stays picked afterwards (nothing is put back), and the answer's head ends in ` pat N`.

The note-on rows (0.2.10, kind `noteon`, after the cache rows; `--only noteon`, about 25 s). What one
`vpool_note_on` costs, for KIT, BASS, KEYS, SUB, FM2, STRINGS, FLUTE, CHOIR, MALLETS, TEXTURE and VA (WAVETABLE until 0.5.2): the
engine on track 1 at its defaults, with the cache rows' eight engines holding a voice each on tracks 2-9 (the one
under test's place taken by VA). Each timed block first renders 224 frames of all of them (the caches as a song
leaves them, and the note then lands mid-tick: a note-on on a tick's first frame ticks its whole group inside
`vpool_note_on`, which is the tick's cost moved, not the note's), then: `pm` one note-on, cold; `warm` another right
after it (a different note: a note struck again while its last voice rings takes that voice over, another path);
`x4` a chord's notes one after another at that frame, cold, their total (the engine's cap when under 4: `x2`, `x1`),
to hold against `pm` + 3 x `warm`; `part` the cold note-on's parts by the profile's clock (`voice/pool.h` `PF_NO_*`,
two clock reads a part taken off): `scan` (legato, restrike or choke, the track's count and cap, a victim or a free
voice, held), `zero` (the voice's clear), `cost` (its RATE and GRIT, the tables' figure for it), `lfo` (the LFOs'
retrig), `eng` (the envelopes' start and the engine's own `note_on`), `lane` (the lane's chain values read again and
mapped: `lane_values`), `ctl` (the rest of the first control: the filter's coefficients, the gains, the engine's
hook). Medians of 32 blocks; `cyc` is the row's first figure in CPU cycles (1 per mille = 2,089). The notes move
from block to block; once the track's cap is reached each note takes the oldest released voice, as a chord change
does. `span mixed8` (with `noteon`): the cache rows' 8 voices of 8 engines rendered as one span, as two (cut at frame
100) and as four (cut at 40, 100 and 190): what events on different frames cost, the empty pool not taken off.

Some kinds only (0.2.9: `tools/device_bench.sh --only KINDS`, the page's ONLY box): the request carries a mask after
its flags byte, `03 f m0 m1 m2`, 7 bits a byte, lowest first, a bit a kind of row by its first word: 0 `pool`, 1 `c2`
(the job row), 2 `eng`, 3 `post`, 4 `fx`, 5 `send`, 6 `master`, 7 `pin`, 8 `mix`, 9 `micro`, 10 `stage`, 11 `mixst`,
12 `cont`, 13 `song`, 14 `mixq`, 15 `mixp` (and `mixn`), 16 `mixcp`, 17 `cache`, 18 `live`, 19 `livex`, 20
`noteon` (0.2.10: the note-on rows and the span row) (`dev/bench.h` `BK_*`, `BENCH_ONLY_LIVEX`). The bench then runs those items, in the usual order, and what they stand
on: the empty pool for `eng` and `cache` (their rows take it off), the job's hand-over for `eng`, and for `cache` the
17 single rows it sums (`eng ... r44 v1` of its 9 engines, `fx ... typ mono` of its 8 inserts). The answer's head ends
in ` only` (and counts the items it will run), so the computer knows the mask was read: a firmware before 0.2.9
ignores it and runs everything, and `device_bench.sh` says so. `--only live,livex` takes about 25 s,
`--only live,livex,song,cache,mix` under a minute.

The contention items (0.2.6, `cont`): does a core slow down while the other runs? 4 VA voices (`4va`), the master
chain with a SAMPLER slot (`master SAMPLER`) and the REVERB send (`REVERB`), each timed on core 1 (`c1`: the hog is
the job) and on core 2 (`c2`: the work is the job, timed inside it), alternate blocks alone and beside a hog on the
other core (a TAPE insert at its dearest on track 12's buffers and a stream over 8 KB of the pool, 7 ms on core 1, 4
ms on core 2, by the clock and never more passes than core 1's pace allows), 32 blocks each way: `pm` alone, `busy`
beside it, `x` the factor. They run whenever the second core does (the work and the hog are the render's own paths in
play, the jobs' stack as in play), without `--core2`; one core: `cont ... none`.

The diagnostic items (0.2.7). `song` runs first, while the project is still the one in RAM: its playing pattern from
the start for 344 blocks (2 s of the song), on one core, every other audio block (an over-full song leaves the main
loop its time), silent, no MIDI out, the governor shedding nothing (`mix_t.noshed`); then stopped again. One row for
the whole render (mean, worst block) and one a track (its voices' time from `vpool_t.trk_tk`, mean and worst, the
voices sounding on average): what a song costs beside what its single-engine rows add up to, with its locks, LFOs and
envelopes. `mixq`, `mixp`, `mixn`, `mixcp` repeat "mix 8va" (0.2.6 read it 496 against 0.2.4's 348 while its `mixst`
stages summed 366): the spread of its blocks, its total with the bench's profile on, its total with the render's own
clock reads off, and each of the render's own stages without the bench's profile; together they say whether the
extra time is in a stage, between stages, a few slow blocks, or tied to the profiles. (They found it, 0.2.8: a silent
track's fader is skipped, so its send levels stayed where the last music left them; "mix 8va"'s first block ramped
them to 0 and woke the DELAY and REVERB for the whole item. The mix items now start the faders from rest, and "mix
8va" reads what `mixq` does.) `cache` (last, after the rows
it sums): 8 voices on 8 tracks of one engine (VA m1; KEYS m0), of 8 engines (KEYS STRINGS CHOIR TEXTURE FLUTE BASS SUB
MALLETS, each m0, 44 kHz), and those 8 with an insert each (TAPE SAT COMP CHORUS EQ3 DJFILT CRUSH PHASER, typical,
mono): a block of `vpool_render` (and the inserts) less the empty pool, against the sum of the same run's `eng ...
r44 v1` rows (and `fx ... typ mono` rows), and the factor. One engine near x1 and eight engines far over it is the
code cache: the I-cache both cores share is filled by one engine's code but not by eight. `cache sends` and `cache
master SAMPLER` (0.2.12) ask the same of the mix after the voices: live, the send stage read 135 per mille against the
`send DELAY typ` + `send REVERB typ` rows' 77, the master with a SAMPLER slot 119-123 against `cont master SAMPLER`'s
100. Each runs its work on a block of noise (the send FX exactly as the mix runs them: `mix_sends_job`, their values
and meters with them; the master chain with a SAMPLER slot), on alternate blocks right after a block of the eight
engines' voices (`pm`) and with no voices rendered before it (`sum`); `x` is what the voices before it cost it.

Variants (`m`): KIT the drum model id (0..20, `engines/engine.h`); BASS the style (finger, pick, slap); VA 0 default,
1 worst (pulse + sync + sub + noise, the filter), 2 the default with the filter, its envelope and an LFO; FM2 0
default, 1 worst (feedback, half-sine, the filter); STRINGS 0 bowed, 1 plucked; BRASS the instrument (trumpet, horn,
trombone, tuba, sax); KEYS the model (tine, reed, clav, toy); SUB 0 POLY, 1 RETRIG with everything on (one voice);
ORGAN 0 default, 1 full (every drawbar, percussion, leakage, click, scanner C3); MALLETS the model (marimba, vibes,
kalimba, steel pan, glock, xylo); ENSEMBLE 0 (DEPTH 100); FLUTE 0 (POLY); CHOIR 0 one singer, 1 four (the
retired id 14, WAVETABLE until 0.5.2, has none); TEXTURE the bed (vinyl, tape, rain, room, radio, fire) at
DENSITY 100. Rates 44 / 22 / 11 kHz CLEAN; voices 1 and 4 (the engine's cap where lower: BASS 2, SUB RETRIG 1,
TEXTURE 1). One-shots (KIT, BASS, KEYS, MALLETS, STRINGS plucked, SUB RETRIG) are struck
again every 32 blocks; a block's time is divided by the voices sounding in it.

The second core (opt-in: `03 01`, `tools/device_bench.sh --core2`, the page's CORE 2 box; the default times core 1
only, because the job runs on core 2's 2,816 B stack and its exact depth through `vpool_render` was not measured with
the IR: the loose bound is 3,008 B, the same callees as the render's own job): at 44 kHz a third of an engine item's
timed blocks are handed to core 2 as a job (core 1 waits; the
hand-over, `c2 job`, taken off), when it runs and the item's dearest block on core 1 is under 2.6 ms, so a job never
nears fm1-base's 8 ms limit (a late job would give the second core up until power-off). Only the engines are timed
there (the FX and the mix run on core 1 in play).

`tools/device_bench.sh` asks one telemetry frame first and refuses unless the FM-1 says it is stopped and a dev build
(0.4.3: the DEV flag; it then says how to build one, and sends nothing; `--old` for firmware 0.4.2 or older) (it never
stops it: ask the person at the FM-1); with `--load N` (0.2.9; N 1..4) it then sends LOAD for saved slot N (`06`,
above) and goes on only after "load: done slot N" (the project in RAM is replaced: the song rows and the live rows
time slot N's); then it runs the bench (`--only KINDS`: those rows), saves `build/device_bench.txt` (the rows, then the table) and
prints each row beside the governor's figure (`voice/pool.c` `VPOOL_COST_PM`, `KEYS_PM`, `STR_PM`, `VPOOL_RATE_PCT`,
`VPOOL_FILTER_PM`; `fx_insert.c`, `fx_send.c`, `fx_master.c`, `fx_punch.c` cost tables; the post hooks' `pm`) and the
ratio, with the median ratio per kind (`--core2`: the c2 column too). `tools/device_telemetry.sh [SECONDS]` prints a line a second
(`--prof`: the stage profile, above). Both scripts take `PY=/path/to/python` (one with mido and python-rtmidi) and
default to `~/fm1-venv/bin/python` when it exists (0.2.9), else `python3`.

### Backup and restore (`04`, `05`, firmware 0.1.6)

In PROJECTS, use Current or a saved slot and Save .r10g. File and the three examples also work without
MIDI. For an occupied destination, download the old copy before Replace. PROJECTS checks the destination
again before writing. Both browser and CLI validate every pattern and sound-set reference with the renderer,
require each exact acknowledgement, then read the slot back and compare the full file. A lost commit reply
means the result is unknown. Read the slot before trying again. Neither client automatically loads it.
The CLI uses `r10.groove_render --validate FILE`, so rebuild with `./build.sh --host` after upgrading.
The hardware validates the header and CRC before commit. Direct protocol clients must also check the bank.

In REMOTE → PAGES, the two sounds per melodic engine change its base engine controls with one acknowledged
POKE. If the engine changed or the track switched to MIDI in transit, the FM-1 rejects the sound
as stale and leaves UNDO intact. Filter, envelopes, notes, locks, mix and FX are kept. Save a copy before changing a sound.

`app/src/core/xfer.h` has the design, `tools/export_project.py` and `web/site/remote/frames.js` speak it (the export:
docs/DESIGN.md § Export). A project travels as the bytes a save writes (`.r10g`). Its bytes are 7-bit packed in groups
of 7: a byte of the group's top bits (bit i: byte i's), then the 7 bytes' low 7 bits (n bytes take n + ceil(n / 7)).
Numbers (offsets, lengths, CRC-32s: the usual CRC-32, `jstore_crc32`) go as 5 bytes of 7 bits, lowest first.

- **DUMP** (`04 src`): the FM-1 answers with a head `04 00 src len5 crc5`, pieces `04 01 off5 packed` of 196 bytes (a
  236-byte frame, 79 USB-MIDI packets: one at a time as the SysEx ring has room, from `app_loop`; nothing waits for
  the computer) and an end `04 02 crc5`. src 7F, the project in RAM: the playing pattern is packed back into the bank
  and the mutes stored first, as SAVE does, and no flash is touched, so it works while playing; the CRC is taken at
  the start (an edit during the dump fails the computer's check: ask again). src 0..3: that slot's saved copy, read
  from the flash a piece at a time (1.0.0: a project up to 44,004 bytes, 225 pieces; a save past 28,640 bytes lies in
  two parts of the flash). Refused: "dump: no slot N", "dump: empty slot N", "dump: memory full" (the playing pattern
  does not pack back), "dump: unreadable slot N" (an occupied slot failed its read or checksum) or
  "dump: busy" (a dump, a restore or the bench under way). A save, load or clear from the panel
  stops a slot's dump (the computer sees no end and asks again).
- **RESTORE** (`05`) requires a stopped transport. A pending start or playback drops the transfer
  and answers "restore: stop first". Changing USB sessions or leaving 30 seconds between frames
  also abandons an unfinished transfer. Read the slot again before retrying.
  `05 00 slot len5 crc5` takes a free region of the project store and erases what len needs ("restore: ready len";
  "restore: no slot N", "restore: not a project", "restore: no room", "restore: flash failed"); each `05 01 off5
  packed` (at most 448 bytes, a 523-byte frame, under the 640 a frame may be) is written straight into it in order
  ("restore: got N", the bytes so far; "restore: out of order", "restore: too long"); `05 02` reads the region back
  against the CRC and checks it as a project this firmware loads, then writes its head ("restore: done slot N";
  "restore: short", "restore: bad crc", "restore: other version", "restore: not a project": nothing committed).
  Until the head is written the slot's old copy stays current: a restore cut off anywhere (the cable, the power, a
  save from the panel, `05 03`) leaves the slot as it was. The computer sends a frame and waits for its answer before
  the next. After a restore into the slot the FM-1 is playing from, SAVE lights (what plays is not that slot's now);
  LOAD plays the restored one. No RAM buffer: a piece is unpacked into 448 bytes and written.

### Defaults (`07`, firmware 0.4.1)

The player's own defaults (docs/DESIGN.md § Player defaults; `app/src/seq/udefs.h`, `core/xfer.h`): a record of 36
bytes kept with the FM-1's settings, outside any project.

- **Write** `F0 7D 52 47 07 00 packed F7`: packed is the record and then its CRC-32 (4 bytes, low first), 7-bit
  packed as a dump's piece (46 bytes: a 53-byte frame). Stopped only (it writes the settings to the flash). The
  answers, one line and its end: "defaults: saved" (with " clamped N" when N fields were out of range and held to
  their nearest end), "defaults: stop first", "defaults: busy" (a bench, a dump or a restore under way),
  "defaults: bad frame" (not 46 packed bytes), "defaults: bad crc", "defaults: unknown version N" (the record's
  first byte is not this firmware's: nothing stored), "defaults: flash failed". The FM-1's screen says DEFAULTS /
  SAVED. The project in RAM is not changed.
- **Read** `F0 7D 52 47 07 01 F7`, also while playing: answered `F0 7D 52 47 07 01 on packed F7` with the record in
  use and its CRC-32. on 1: the player's own are stored; on 0: none are, and the record is the stock defaults.
  ("defaults: busy" when the SysEx ring has no room.)
- **Clear** `F0 7D 52 47 07 02 F7`: the stock defaults again. Stopped only. "defaults: cleared"; the screen says
  DEFAULTS / FACTORY.

The record, version 1 (a byte a field, the tempo two; `UDEFS_FIELDS` in `app/src/seq/udefs.c` is the table the
firmware clamps by and `web/site/defaults/codec.js` mirrors):

| Byte | Field | Range | Stock |
| --- | --- | --- | --- |
| 0 | version | 1 | |
| 1 | KEY VEL | 0 PLAYED, 1 FIXED | 0 |
| 2 | its LEVEL | 1..127 | 127 |
| 3 | GLB RATE | 0 44 kHz, 1 22, 2 11 | 0 |
| 4 | GLB GRIT | 0 CLEAN, 1 GRIT | 0 |
| 5, 6 | BPM (low, high) | 30..300 | 120 |
| 7 | SWING | 50..75 | 50 |
| 8 | SCALE | 0 OFF .. 9 BLUES | 0 |
| 9 | ROOT | 0 C .. 11 B | 0 |
| 10 | a pattern's LEN (every track) | 1..64 | 16 |
| 11 | BEATS | 1..16 | 4 |
| 12 | UNIT | 0 a 4th, 1 an 8th, 2 a 16th | 0 |
| 13 | COUNT-IN | 0 OFF, 1 a bar, 2 two | 1 |
| 14 | CLICK | 0 OFF, 1 REC, 2 ALWAYS | 1 |
| 15 | CLICK LEVEL | 0..100 | 60 |
| 16 | MUTE AT | 0 NOW, 1 NEXT BAR, 2 PATTERN | 0 |
| 17 | QUANT | 0 OFF, 1 1/16, 2 1/8, 3 1/4 | 1 |
| 18 | its STRENGTH | 0..100 | 100 |
| 19 | MUTES | 0 PROJECT, 1 PATTERN | 0 |
| 20 | KEYS | 0 PIANO, 1 SCALE | 0 |
| 21..32 | tracks 1-12: the engine id | 0..18 (14 retired), two KITs (0) at most: a third becomes the track's stock engine | KIT BASS KEYS VA FM2 STRINGS BRASS MIDI ORGAN MALLETS TEXTURE MIDI |
| 33..35 | spare | 0 | |

### The editor (`08`, firmware 0.5.0)

A DAW-style editor in a browser (docs/DESIGN.md § The editor) keeps a copy of the machine and edits the pattern the
FM-1 is on. `app/src/core/edit.h` has the design; `web/site/editor/protocol.js` speaks it; `tools/edit_wasm.c` makes
the frames an edit needs from the firmware's own C. Every byte is 7-bit; numbers of up to 21 bits go as three bytes
of 7, lowest first (`off3`, `len3`, `used3`), hashes and sizes as five (`h5`, `u35`).

| Frame | What |
| --- | --- |
| `08 00` | HELLO: begins the editor's lease (5 s after the last `08` frame, and over at a new USB connection) and asks for the fingerprint |
| `08 00 fp` (out) | the fingerprint: `ED_PROTO` (1), `PROJECT_VERSION`, `PATTERN_VERSION`, then u35 each: sizeof `project_t`, sizeof `pattern_t`, the head's bytes, `SSET_HEAD`, `SSET_DEFAULT_CHECK`, the parameter registry's and FX tables' hash, the layout's hash (these 38 bytes must match the browser's copy); a flags byte (1: a dev build) and the version text |
| `08 01` | KEEP: the lease again (the browser sends one every 2 s) |
| `08 02 r [off3 len3]` | PULL region r (0 HEAD, 1 PAT, 2 BANK) or a range of it. HEAD and PAT: every chunk in it is sent again by the change scan, then SYNC. BANK: its used bytes in pieces, then BANKEND. Nothing is sent under a lease before the first pull |
| `08 03 seq fl gen pat r off3 packed` | POKE bytes into HEAD or PAT (at most 554 unpacked bytes: a frame under 640) |
| `08 04 seq fl gen pat n {e}*n` | LOCKS: n entries (96 at most) of 5 bytes: lane (bit 6: clear), step, parameter id, the value's 14 bits (low 7, high 7, signed) |
| `08 05 seq fl gen pat verb args` | VERB (below) |
| `08 06` | CHECK: asks for each region's hash |
| `08 06 gen pat h5 h5 h5 used3` (out) | CHECK's answer: `ed_hash` of HEAD, PAT and the bank's used bytes, and how many those are |
| `08 0F seq code gen pat` (out) | the ACK of a POKE, LOCKS or VERB; a frame with the same seq again gets the same ACK and is not done twice |
| `08 10 gen pat r off3 packed` (out) | DATA: a 128-byte chunk of HEAD or PAT the scan found changed (or a pull asked for), or a 196-byte piece of the bank |
| `08 11 gen pat` (out) | SYNC: a whole sweep found nothing more to send, after a pull or a change |
| `08 12 gen pat used3 h5` (out) | BANKEND: a bank stream's end, the bank's hash taken then (a commit meanwhile shows as a mismatch: ask again) |

`seq` is the browser's (7 bits); `fl` bit 0 marks a gesture's first frame (`core_undo_mark` first: one UNDO takes
the gesture back); `gen` and `pat` are the generation and the pattern the edit was made against. The generation (7
bits, also in each DATA, SYNC, ACK and the telemetry) moves when the regions change what they mean: another pattern
plays (the slot the render plays flips, `core_t.pat_cur` follows), another pattern's sounds took over
(`core_t.set_gen`), a project was loaded, begun or cleared.

A sound-library POKE sets bits 1–6 of `fl` to the expected engine id plus one. Zero leaves the
ordinary POKE unchanged. A sound starts at the selected track's first engine parameter in HEAD.
The device checks the address, engine and internal routing before taking the undo snapshot.

The ACK's code: 0 done, 1 done with a value held into its range (the scan then sends what was written), 2 STALE (the
generation, pattern or target engine changed), 3 a bad frame, 4 DENIED (a byte a verb owns changed, a value no
load would take, a lock on a parameter that takes none), 5 LOCKS FULL, 6 MEMORY FULL, 7 KIT SLOTS FULL, 8 busy (the
bench runs), 9 nothing to UNDO, 10 a verb this firmware does not know.

The verbs (their arguments 7-bit bytes; t a track 0-11): 1 ENGINE t e; 2 INSERT t slot type (t 12: the master's
slot); 3 KITSIZE t 11|22; 4 MODEL t sound model (the model's values, its LEVEL, PAN and sends kept); 5 ROUTE t
0|1 (OUT INT / MIDI: the notes sounding end first); 6 SIG beats unit (an UNDO mark first, whole bars of LEN and
RESET follow); 7 BPM lo hi; 8 MUTE word bit (a tap as HOME's, at MUTE AT: `seq/seq.h` `SM_*`); 9 MUTES 0|1; 10
PICK pattern (as PRESETS: at once while stopped, queued while playing); 11 CHAIN on n pattern*n; 12 UNDO; 13 PLAY
0|1 (stop, play; nothing when it already is; refused with the clock EXT); 14 SELECT t sound (the FM-1 shows that
track and sound: the selection is linked both ways); 15 PUNCH id 0|1 (a punch-in engaged or let go as a key held in
the punch-in layer is: `core_punch` with the project's values, REC on and playing records it into the step-FX lane
with one UNDO mark a take; the FM-1's screen and pages untouched, no SAVE lit; what the editor holds is let go when
its lease ends; id 127: the editor's pads on show, 1 / 0, the capture's pre-roll for SCRATCH and BACKSPIN). BPM, MUTE,
MUTES, PICK, CHAIN, PLAY, SELECT and PUNCH are taken whatever the generation (a tempo or a pick is not of one
pattern's bytes).

What the FM-1 does with a POKE: HEAD's bytes are checked as a load checks a project (`project_valid`: refused
whole when they make one it would not load) and held into range as a load holds it (`project_clamp`), the render
held off meanwhile and the sounds' hand-over too (`core_t.set_hold`); the bytes a verb or the machine owns (the
file's own fields, the pattern playing, the mutes and solos and MUTES, the seed, a track's engine, OUT, kit slot and
SIZE, an insert's and the master slots' TYPE, a kit sound's MODEL byte, the kit sounds' mutes, the bank's lengths,
the chain) may come along unchanged, never changed. PAT: whole fields only (a track's 4 bytes, a step's 8, a note,
a step-FX entry's 6), each held into range; a step's SF_LOCKS stays as the lock pool has it; the header and the pool
are refused. A POKE that lands as sent leaves the chunks it is in as the browser has them (no echo). A POKE of
the punch-ins' values in HEAD (`project_t.pin`) is also set live (`core_pin_value`: a punch-in sounding follows, as a
knob turned in the layer).

Pacing and cost: the FM-1 takes one frame a main-loop pass and answers only into the room its ring has (an ACK, the
fingerprint, CHECK's answer first, then the bank's pieces, then the scan's chunks: a sweep at most every 20 ms, 8
chunks hashed a pass, and only while the lease holds). The browser sends a frame at a time 30 ms apart or more and
waits for an edit's ACK before the next (again after 400 ms, four tries). On the host simulator's USB (48 B a ms) a
full pull of HEAD and PAT (220 chunks, about 35 KB on the wire) takes about 0.75 s, an edit's ACK one main-loop pass.
A DUMP under way while the editor writes fails its CRC, as with a panel edit: the computer asks again.

## Tests

    node tests/web/defaults/test_defaults.mjs   # the DEFAULTS pad's record and frames against the firmware's table
    tests/web/test_page.sh        # both below; writes only build/remote_web/
    node tests/web/test_frames.mjs
    node tests/web/test_remote_pad.mjs   # the site's REMOTE pad (core.js) on a clock of its own

`test_frames.mjs` compares `frames.js` with `fm1_remote.py` (35 command lines, byte for byte: python's `FM1` class run
with a stand-in port, `tests/web/remote_frames.py`), then the parsers (the log lines, telemetry, the bench's rows) and
the mirror decoder on frames made there.
`test_page.sh` then loads the page in headless Chrome with a stand-in Web MIDI and FM-1 (`tests/web/page_harness.html`):
it must find the FM-1 by its HELLO answer, send the right frames for a click, a key, a latch, a wheel turn, LOG,
SCREEN, RELEASE ALL and a script, fill the readout from the log lines, fill the telemetry pane from a telemetry
frame, run BENCH (its rows in the table, COPY), and hold BENCH back while the telemetry says playing; BACKUP must
download the stand-in's project whole and RESTORE send begin, pieces and commit, each after its answer, and be held
back while playing. `test_frames.mjs` also checks the restore's frames byte for byte against
`tools/export_project.py`. Neither needs a
device. `test_remote_pad.mjs` feeds mirror frames made there to the site pad's `core.js` (the picture, the lights, a
refresh after a lost frame) and checks the frames it sends for a press, a chord, a hold, a turn, a blur and leaving,
byte for byte and never closer than 30 ms; `web/site/tests/page_check.mjs` plays the built pad in headless Chrome
against a stand-in FM-1 that answers the mirror (`web/site/tests/fake_midi.js`). The firmware side: `tests/unit/test_remote.c`, `test_bench.c` (0.2.9: the live rows' fields, a masked run),
`test_store.c` (the packing, a dump read back, restores cut off and whole on a RAM flash) and the host scenarios
`tests/host/remote.txt` (0.2.9: a bench of the mix rows only, of the live rows only, then whole), `backup.txt`,
`save_load.txt` (0.2.9: the LOAD frame);
`tests/export/test_export.sh` dumps the host's project, renders it and restores it into the host.
The editor (0.5.0): `tests/unit/test_edit.c` (the fields a POKE writes and how each is held, the generation and the
pattern, the LOCKS frame all or nothing, the verbs, the link: HELLO, a pull rebuilding the regions byte for byte, a
panel edit sent as its one chunk, no echo, an ACK once, the lease, the bank, no room), `tests/host/editor.txt` (a
SELECT, a step, a value, a repeated frame, a pick stopped and one queued while playing, a stale edit refused, a lock
while playing, a panel edit reaching the computer, the lease's end), `tests/web/editor/test_editor.sh` (the site's
session, protocol and copy against a stand-in FM-1 built from the same WebAssembly: connect and pull, each kind of
edit landing once, the device's own edits arriving, a lost ACK, a stale edit, a copy out of step pulled again,
older firmware and another layout read-only, the telemetry followed, the pacing, LOCKS FULL told before sending), and
`tests/web/editor/test_ui.mjs` (the editor UI's core against the same stand-in: each value in one place, the selection
both ways, a step, a velocity drag that one UNDO takes back, a value set / typed / reset, a picklist, a held step's lock
and its reset, mute and solo of a track and a kit sound, a pattern queued while playing, the FM-1's own edit, the
keyboard, a refusal while syncing said, older firmware, a reconnect; MICRO dragged and nudged, a 2 s drag's frames
bounded while the view follows, a kit's drum strips at 11 and 22 sounds, locks off by step / parameter / sound / track
with their keys and one UNDO each, LEN in the row and SCOPE ALL, the pages and FOLLOW, the roll's add / chord limit /
pitch / length / move / delete and a kit refused); `page_check.mjs` plays the built editor against `fake_midi.js`'s
stand-in (the same WebAssembly in its device role, answering `08` and the telemetry from 0.5.0), including a drag the
FM-1 edits under, the scroll kept through an edit, the right-click menu, the pages, the LEN bar, the ROLL and a
22-drum mixer at 1440 px.
The defaults: `tests/unit/test_udefs.c` (the table, the clamps, the frames, the layer in the core and the format
untouched), `tests/host/defaults.txt` (the frames answered by the simulator, NEW, an empty pattern, RESET ALL, a
restart, a clear), `tests/web/defaults/test_defaults.mjs` (the site's table read against `udefs.c`, its names against
the firmware's lists, its frames against that scenario's) and `page_check.mjs` (the pad against the stand-in FM-1:
the read, SEND, the refusal while playing, FACTORY, older firmware).
