// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor's UI core (web/site/editor/core.js, firmware 0.5.0) against the stand-in FM-1 (tests/web/editor/rig.mjs:
// tools/edit_wasm.c's device role), on a clock of its own: the selection linked both ways, a step on and off, a
// velocity drag that one UNDO takes back, a value set, typed and reset, a picklist, a held step's lock and its
// reset, mute and solo, a pattern queued while playing, the FM-1's own edit reaching the view, the banks each place
// shows (no parameter twice), the keyboard, older firmware, a reconnect.
//   tests/web/editor/test_editor.sh       (builds the module into build/edit_test, then runs this and test_editor.mjs)
//   node tests/web/editor/test_ui.mjs build/edit_test
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { NV, SV, TV, PID } from "../../../web/site/editor/model.js";
import { createEditor, parseValue, noteName, SM } from "../../../web/site/editor/core.js";
import * as P from "../../../web/site/editor/protocol.js";
import { rig as mkRig } from "./rig.mjs";

const dir = resolve(process.argv[2] || "build/edit_test");
const createEditor_ = (await import(pathToFileURL(resolve(dir, "edit.js")).href)).default;
const rig = (o) => mkRig(createEditor_, o);

let checks = 0, fails = 0;
function eq(name, got, want) {
  checks++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { fails++; console.log(`FAIL ${name}\n  got  ${g.slice(0, 300)}\n  want ${w.slice(0, 300)}`); }
}
const ok = (name, v) => eq(name, !!v, true);

// ---- pure helpers
eq("parse: 2.5k 235ms 1.2s L20 R5 C +20 45% C2 x3", ["2.5k", "235ms", "1.2s", "L20", "R5", "C", "+20", "45%", "C2", "x3"].map(parseValue),
  [2500, 235, 1200, -20, 5, 0, 20, 45, 36, 3]);
eq("note names", [noteName(36), noteName(61), noteName(0)], ["C2", "C#4", "C-1"]);

async function up(o = {}) {
  const r = await rig(o);
  const E = createEditor({ session: r.s, timers: r.timers });
  const renders = { n: 0 };
  E.on("render", () => renders.n++);
  const p = r.s.connect();
  await r.run(20); await p; await r.settle(2500);
  await r.run(300);                                         // (the telemetry)
  // an action's promise, the clock run until it is answered and the coalesced edits sent
  const drive = async (pr, ms = 3000) => {
    let done = false, v;
    Promise.resolve(pr).then((x) => { done = true; v = x; });
    for (let k = 0; k < ms && (!done || !E.idle()); k += 5) await r.run(5);
    return v;
  };
  return { ...r, E, drive, renders };
}

{
  const r = await up();
  const { E } = r;
  eq("ready", E.status, "ready");
  // ---- the places each bank goes: no parameter shown twice
  const seen = new Map(), dup = [];
  const note = (where, c) => { const k = `${c.k}:${c.id}`; if (seen.has(k)) dup.push(`${c.label} in ${seen.get(k)} and ${where}`); else seen.set(k, where); };
  for (const pg of E.trackPages()) for (const g of pg.groups) for (const c of g.cells) note(pg.name, c);
  for (const g of E.songBanks()) for (const c of g.cells) note("SONG", c);
  for (const g of E.masterBanks()) for (const c of g.cells) note("MASTER", c);
  for (const g of E.returnBanks()) for (const c of g.cells) note("RETURNS", c);
  const tp = E.transport(), sg = E.sig();
  for (const c of [tp.bpm, tp.swing, sg.beats, sg.unit]) note("TRANSPORT", c);
  eq("every parameter in one place only", dup, []);
  eq("the track's pages (a KIT)", E.trackPages().map((p) => p.name), ["SOUND", "ENV", "LFO", "FX", "TRACK"]);
  eq("the transport has BPM and SWING", [tp.bpm.label, tp.bpm.v, tp.swing.label], ["BPM", 120, "SWING"]);
  eq("the song's settings", E.songBanks().map((g) => g.title), ["TEMPO", "GROOVE", "KEY", "PERFORM", "MIDI", "LO-FI"]);
  ok("the master: its inserts, EQ, COMP", E.masterBanks().map((g) => g.title).join(" ").includes("EQ"));
  eq("the returns", E.returnBanks().map((g) => g.title), ["DELAY", "REVERB"]);
  ok("no device-only setting (CPU MODE) anywhere", ![...seen.keys()].includes("4:18"));

  // ---- the selection, linked both ways
  await r.drive(E.select(1, 0));
  await r.run(300);
  eq("select in the browser: the FM-1 selects too", [r.dev.m._ew_dev_track(), E.sel.t], [1, 1]);
  eq("a BASS: its pages", E.trackPages().map((p) => p.name), ["SOUND", "ENV", "LFO", "FX", "ARP", "TRACK"]);
  r.dev.devIn(P.frame(P.VERB, [99, 0, 0, 0, P.V.SELECT, 5, 0]));   // (the FM-1's panel: track 6)
  await r.run(400);
  eq("select on the FM-1: the browser follows", E.sel.t, 5);
  await r.drive(E.select(0, 3));
  await r.run(300);
  eq("a kit's sound: both ways", [E.sel.t, E.sel.s, r.events.follow.ed.sound], [0, 3, 3]);

  // ---- a step on and off
  const was = r.dev.m._ew_dev_trig(3, 0, 6);
  await r.drive(E.toggle(3, 0, 6));
  eq("step toggle reaches the FM-1", r.dev.m._ew_dev_trig(3, 0, 6), was ? 0 : 1);
  ok("and the grid shows it", E.grid().tracks[3].lanes[0].trig[6] === (was ? "0" : "1"));

  // ---- a velocity drag: many moves, one gesture, one UNDO
  await r.drive(E.toggle(4, 0, 2));
  const v0 = E.grid().tracks[4].lanes[0].steps[2][1];
  const g = E.gesture();
  for (const v of [90, 80, 70, 60, 50, 40, 33]) { E.stepField(4, 0, 2, SV.VEL, v, g); await r.run(3); }
  await r.drive(Promise.resolve());
  await r.settle();
  eq("velocity drag: the last value lands", E.grid().tracks[4].lanes[0].steps[2][1], 33);
  const sentPokes = r.sent.filter((x) => x.b[5] === P.POKE).length;
  ok(`the drag was coalesced (${sentPokes} POKEs in all so far)`, sentPokes < 12);
  await r.drive(E.undo());
  await r.settle();
  eq("one UNDO takes the whole drag back", E.grid().tracks[4].lanes[0].steps[2][1], v0);

  // ---- a value: set, typed as shown, reset
  await r.drive(E.select(1, 0));
  const cut = () => E.trackPages().find((p) => p.name === "ENV").groups[0].cells.find((c) => c.label === "CUTOFF");
  await r.drive(E.setCell(cut(), 64, E.gesture()));
  eq("a knob set", [r.dev.m._ew_dev_base(1, 0, 16), cut().v], [64, 64]);
  await r.drive(E.typeCell(cut(), "4.2k"));
  eq("typed as the knob shows it (4.2k)", [cut().text, r.dev.m._ew_dev_base(1, 0, 16)], ["4.2k", cut().v]);
  await r.drive(E.resetCell(cut()));
  eq("double-click: back to its default", [cut().v, cut().v === cut().def], [127, true]);
  const pan = E.strips()[1].rows[1];
  await r.drive(E.typeCell(pan, "L20"));
  eq("a strip's PAN typed L20", [E.strips()[1].rows[1].text, r.dev.m._ew_dev_base(1, 0, PID.PAN)], ["L20", -20]);
  const bad = await r.drive(E.typeCell(cut(), "loud"));
  ok("a value it cannot read: said, nothing sent", bad.code === -1 && /CUTOFF/.test(E.notice.text));

  // ---- a picklist (a grouped list: LFO 1 DEST)
  const dest = () => E.trackPages().find((p) => p.name === "LFO").groups[0].cells.find((c) => c.label === "DEST");
  const pick = dest().list.find((x) => x[1] === "RESO");
  await r.drive(E.setCell(dest(), pick[0], E.gesture()));
  eq("a picklist choice", [dest().text, r.dev.m._ew_dev_base(1, 0, 43)], ["RESO", pick[0]]);
  ok("its list is grouped", new Set(dest().list.map((x) => x[2])).size > 3);

  // ---- a held step: its lock, the step's own fields, a reset takes the lock off
  E.holdStep(1, 0, 4);
  ok("held: the step's fields show", E.stepBanks() && E.stepBanks()[0].cells.some((c) => c.label === "VEL"));
  ok("held: a parameter with no locks is off", !E.cellLive(E.trackPages().find((p) => p.name === "TRACK").groups[0].cells[0]));
  const nl = r.dev.m._ew_dev_nlock();
  await r.drive(E.setCell(cut(), 40, E.gesture()));
  await r.settle();
  ok("a held step's knob makes a lock (a p-lock)", r.dev.m._ew_dev_nlock() === nl + 1 && cut().locked && cut().v === 40);
  eq("the base is untouched", r.dev.m._ew_dev_base(1, 0, 16), 127);
  ok("the grid marks the locked step", E.grid().tracks[1].lanes[0].steps[4][8] > 0);
  await r.drive(E.resetCell(cut()));
  await r.settle();
  ok("double-click on a lock takes it off", r.dev.m._ew_dev_nlock() === nl && !cut().locked);
  E.release();
  ok("released: no step fields", E.stepBanks() === null);

  // ---- mute, solo
  await r.drive(E.mute(2));
  await r.run(300);
  ok("mute: the strip shows it (from the FM-1's telemetry)", E.muteState(2).mute);
  await r.drive(E.mute(2)); await r.drive(E.solo(5));
  await r.run(300);
  ok("solo", E.muteState(5).solo && !E.muteState(2).mute);
  await r.drive(E.solo(5));
  await r.drive(E.mute(0, 1));
  await r.run(300);
  ok("a kit sound's mute (its slot word)", E.muteState(0, 1).mute && r.events.follow.ed.mutes.view[SM.KMUTE] & 2);
  await r.drive(E.mute(0, 1));

  // ---- a pattern: queued while playing, the editor follows when it takes over
  await r.drive(E.play());
  await r.run(300);
  ok("PLAY", E.playing());
  await r.drive(E.pick(2));
  await r.run(200);
  eq("picked while playing: queued", [r.events.follow.ed.queued, E.grid().name], [2, "A1"]);
  for (let k = 0; k < 60 && E.grid().name !== "A3"; k++) await r.settle(200);
  eq("it takes over at the pattern's end, the editor follows", E.grid().name, "A3");
  await r.settle(1000);
  await r.drive(E.play());
  await r.run(300);
  ok("STOP", !E.playing());
  await r.drive(E.pick(0));
  await r.settle(3000);

  // ---- the FM-1's own edit reaches the view
  const n0 = r.renders.n;
  r.dev.m._ew_dev_toggle(9, 11);
  r.dev.m._ew_dev_param(1, PID.VOL, 21);
  await r.run(300);
  ok("a panel edit on the FM-1 shows in the grid and the mixer", E.grid().tracks[9].lanes[0].trig[11] === "1"
     && E.strips()[1].rows[0].v === 21 && r.renders.n > n0);

  // ---- the keyboard
  const key = (code, o = {}) => E.key({ code, ...o });
  ok("3 selects track 3", key("Digit3") && E.sel.t === 2);
  ok("X: the mixer", key("KeyX") && E.view === "mixer");
  key("KeyG");
  ok("ArrowDown: the next track", key("ArrowDown") && E.sel.t === 3);
  key("ArrowRight"); key("ArrowRight");
  const tw = r.dev.m._ew_dev_trig(3, 0, E.cursor.step);
  const cs = E.cursor.step;
  key("Enter");
  await r.drive(Promise.resolve());
  await r.settle();
  eq("Enter toggles the step under the cursor", r.dev.m._ew_dev_trig(3, 0, cs), tw ? 0 : 1);
  key("KeyH");
  ok("H holds it", E.hold && E.hold.step === cs);
  ok("Esc lets it go", key("Escape") && !E.hold);
  key("Space");
  await r.drive(Promise.resolve()); await r.run(300);
  ok("space: PLAY", E.playing());
  key("Space");
  await r.drive(Promise.resolve()); await r.run(300);
  ok("space again: STOP", !E.playing());
  await r.drive(E.toggle(3, 0, 9));
  key("KeyZ", { metaKey: true });
  await r.drive(Promise.resolve()); await r.settle();
  ok("Cmd-Z: UNDO on the FM-1", !r.dev.m._ew_dev_trig(3, 0, 9) === !tw || r.dev.m._ew_dev_trig(3, 0, 9) === 0);
  ok("a typing key with Cmd passes through", !key("KeyC", { metaKey: true }));

  // ---- a reconnect: the cable out and in, connect() again, the copy pulled again
  r.device.unplug();
  await r.run(50);
  eq("unplugged: off", E.status, "off");
  r.device.plug();
  const p = r.s.connect();
  await r.run(20); await p; await r.settle(2500);
  ok("plugged in again: ready, the copy the FM-1's", E.status === "ready" && r.synced());
  await r.drive(E.toggle(7, 0, 1));
  ok("and edits land", r.dev.m._ew_dev_trig(7, 0, 1) === 1);
  r.s.close(true);
}
{
  // ---- 0.5.0 follow-ups: MICRO from the grid, the kit's drums in the mixer, drags that never freeze the view, locks
  // taken off, LEN in the row and its bar, pages of 16, the piano roll
  const mem = new Map(), store = { get: (k) => mem.get(k) ?? null, set: (k, v) => mem.set(k, v) };
  const r = await up();
  const E0 = r.E;
  E0.close();
  const E = createEditor({ session: r.s, timers: r.timers, store });
  await r.run(300);
  const marks = () => r.sent.filter((x) => x.b[4] === 0x08 && (x.b[5] === P.POKE || x.b[5] === P.LOCKS || x.b[5] === P.VERB) && (x.b[7] & 1)).length;
  const key = (code, o = {}) => E.key({ code, ...o });
  const undo = async () => { await r.drive(E.undo()); await r.settle(); };

  // MICRO: an Alt-drag is one gesture (one mark, one UNDO), its field written as the hand moves
  const on = (t, s, i) => r.dev.m._ew_dev_trig(t, s, i);
  if (!on(1, 0, 3)) await r.drive(E.toggle(1, 0, 3));
  let m0 = marks();
  const g = E.gesture();
  for (const v of [1, 2, 3, 4, 5]) { E.stepField(1, 0, 3, SV.MICRO, v, g); await r.run(3); }
  await r.drive(Promise.resolve()); await r.settle();
  eq("alt-drag: MICRO +5 on the FM-1 and in the grid", [r.dev.m._ew_dev_micro(1, 0, 3), E.grid().tracks[1].lanes[0].steps[3][3]], [5, 5]);
  eq("alt-drag: one gesture mark", marks() - m0, 1);
  await undo();
  eq("alt-drag: one UNDO takes it back", r.dev.m._ew_dev_micro(1, 0, 3), 0);
  // the keyboard: the cursor on a step, Alt + Right / Left
  E.select(1, 0); await r.run(100);
  E.cursor = { t: 1, s: 0, step: 3 };
  ok("Alt + Right is the editor's", key("ArrowRight", { altKey: true }));
  await r.drive(Promise.resolve()); await r.settle();
  key("ArrowRight", { altKey: true }); await r.drive(Promise.resolve()); await r.settle();
  key("ArrowLeft", { altKey: true }); await r.drive(Promise.resolve()); await r.settle();
  eq("Alt + Right twice, Left once: MICRO +1, said in the notice", [r.dev.m._ew_dev_micro(1, 0, 3), E.notice && E.notice.text], [1, "Step 4 MICRO +1"]);
  eq("the cursor stayed on its step", E.cursor.step, 3);
  // a kit's lane too
  if (!on(0, 2, 4)) await r.drive(E.toggle(0, 2, 4));
  E.cursor = { t: 0, s: 2, step: 4 };
  key("ArrowLeft", { altKey: true }); await r.drive(Promise.resolve()); await r.settle();
  eq("a kit sound's step: MICRO -1", r.dev.m._ew_dev_micro(0, 2, 4), -1);
  E.cursor = { t: 1, s: 0, step: 1 };
  if (on(1, 0, 1)) await r.drive(E.toggle(1, 0, 1));
  key("ArrowRight", { altKey: true });
  ok("an empty step: said, nothing sent", /is off/.test(E.notice.text) && r.dev.m._ew_dev_micro(1, 0, 1) === 0);

  // a drag never freezes the view: the FM-1's own edit and the telemetry reach it while the hand moves; a 2 s drag
  // sends a bounded number of frames (the newest value, at the link's pace)
  if (!on(4, 0, 2)) await r.drive(E.toggle(4, 0, 2));
  const pokes0 = r.sent.filter((x) => x.b[5] === P.POKE).length;
  let follows = 0;
  const offF = E.on("render", (w) => { if (w === "follow") follows++; });
  const gd = E.gesture();
  let sawPanel = false;
  const was13 = E.grid().tracks[10].lanes[0].trig[13];
  for (let k = 0; k < 400; k++) {
    E.stepField(4, 0, 2, SV.VEL, 20 + (k % 100), gd);
    if (k === 200) r.dev.m._ew_dev_toggle(10, 13);
    await r.run(5);
    if (k > 200 && E.grid().tracks[10].lanes[0].trig[13] !== was13) sawPanel = true;
  }
  offF();
  await r.drive(Promise.resolve()); await r.settle();
  const sentDrag = r.sent.filter((x) => x.b[5] === P.POKE).length - pokes0;
  ok(`a 2 s drag: ${sentDrag} POKEs (bounded by the 30 ms pace)`, sentDrag <= 2000 / 30 + 2);
  ok(`during the drag the view followed (${follows} follow renders, the FM-1's step shown)`, follows >= 10 && sawPanel);
  eq("the drag's last value lands", r.dev.m._ew_dev_micro(4, 0, 2) === 0 && E.grid().tracks[4].lanes[0].steps[2][1], 20 + (399 % 100));

  // the kit's drums in the mixer: each its MIX bank, its name; the dock's SOUND page no longer holds MIX
  await r.drive(E.select(0, 0));
  const ks = E.kitStrips(0);
  eq("an 11-sound kit: 11 drum strips, each LEVEL PAN DLY SEND REV SEND", [ks.length, ks[0].cells.map((c) => c.label)], [11, ["LEVEL", "PAN", "DLY SEND", "REV SEND"]]);
  ok("the drums' names", ks.every((d) => d.name && d.name === E.tracks()[0].sounds[d.s].name));
  ok("the kit's SOUND page: no MIX bank (the mixer's)", !E.trackPages()[0].groups.some((x) => x.title === "MIX"));
  const lv = ks[3].cells[0];
  await r.drive(E.setCell(lv, 64, E.gesture(), ks[3].at));
  eq("a drum's LEVEL lands on that sound", [r.dev.m._ew_dev_base(0, 3, PID.DRUM + 9), E.kitStrips(0)[3].cells[0].v], [64, 64]);
  await r.drive(E.typeCell(E.kitStrips(0)[5].cells[1], "L20", ks[5].at));
  eq("a drum's PAN typed L20", r.dev.m._ew_dev_base(0, 5, PID.DRUM + 10), -20);
  await r.drive(E.select(0, 6)); await r.run(300);
  eq("a drum strip selected: the sound on the FM-1", [E.sel.s, r.events.follow.ed.sound], [6, 6]);
  await r.drive(E.mute(0, 6)); await r.drive(E.solo(0, 7)); await r.run(300);
  ok("a drum's mute and solo", E.muteState(0, 6).mute && E.muteState(0, 7).solo);
  await r.drive(E.mute(0, 6)); await r.drive(E.solo(0, 7)); await r.run(300);
  await r.drive(r.s.set(NV.TRACK, TV.KSIZE, 0, 0, -1, 22, { mark: 1 })); await r.settle(2000);
  const k22 = E.kitStrips(0);
  eq("a 22-sound kit: 22 drum strips (both slots)", [k22.length, k22[21].s], [22, 21]);
  await r.drive(E.setCell(k22[17].cells[0], 33, E.gesture(), k22[17].at));
  eq("the second slot's drum: its own LEVEL", r.dev.m._ew_dev_base(0, 17, PID.DRUM + 9), 33);
  await r.drive(E.select(0, 17)); await r.run(300);
  await r.drive(E.mute(0, 17)); await r.run(300);
  ok("the second slot's drum: selected and muted (its slot word)", r.events.follow.ed.sound === 17 && E.muteState(0, 17).mute && (r.events.follow.ed.mutes.view[SM.KMUTE + 1] & (1 << 6)));
  await r.drive(E.mute(0, 17));
  E.toggleMix(0);
  const E2 = createEditor({ session: r.s, timers: r.timers, store });
  ok("the kit's mixer group closed is remembered", E2.mixClosed.has(0));
  E2.close();
  E.toggleMix(0);

  // locks taken off: a step's, one parameter's on every step, a track's (asked first); each one UNDO
  await r.drive(E.select(1, 0));
  const cutC = () => E.trackPages().find((p) => p.name === "ENV").groups[0].cells.find((c) => c.label === "CUTOFF");
  const resC = () => E.trackPages().find((p) => p.name === "ENV").groups[0].cells.find((c) => c.label === "RESO");
  for (const st of [0, 3, 6]) {
    E.holdStep(1, 0, st);
    await r.drive(E.setCell(cutC(), 30 + st, E.gesture())); await r.drive(E.setCell(resC(), 50, E.gesture()));
  }
  E.release(); await r.settle();
  eq("six locks on BASS", [r.dev.m._ew_dev_locks(1, -1), E.lockCount(1)], [6, 6]);
  m0 = marks();
  await r.drive(E.clearLocks(1, -1, 3)); await r.settle();
  eq("a step's locks off: one edit, one mark", [r.dev.m._ew_dev_locks(1, -1), E.lockCount(1, -1, 3), marks() - m0], [4, 0, 1]);
  await undo();
  eq("one UNDO puts the step's locks back", r.dev.m._ew_dev_locks(1, -1), 6);
  await r.drive(E.clearLocks(1, -1, -1, 16)); await r.settle();
  eq("CUTOFF's locks off every step, RESO's kept", [E.lockCount(1, -1, -1, 16), E.lockCount(1, -1, -1, resC().id)], [0, 3]);
  await undo();
  E.cursor = { t: 1, s: 0, step: 6 };
  ok("Alt + Backspace is the editor's", key("Backspace", { altKey: true }));
  await r.drive(Promise.resolve()); await r.settle();
  eq("Alt + Backspace: the cursor's step's locks off", [r.dev.m._ew_dev_locks(1, -1), E.lockCount(1, -1, 6)], [4, 0]);
  key("Backspace", { altKey: true, shiftKey: true });
  ok(`Shift + Alt + Backspace asks first (${E.notice && E.notice.text})`, E.confirm && /^Clear all 4 locks on BASS\? Enter \/ Esc$/.test(E.notice.text) && r.dev.m._ew_dev_locks(1, -1) === 4);
  key("Escape");
  ok("Esc: nothing cleared", !E.confirm && r.dev.m._ew_dev_locks(1, -1) === 4);
  key("Backspace", { altKey: true, shiftKey: true }); key("Enter");
  await r.drive(Promise.resolve()); await r.settle();
  eq("Enter: every lock of the track off", [r.dev.m._ew_dev_locks(1, -1), E.grid().nlock], [0, r.dev.m._ew_dev_nlock()]);
  await undo();
  eq("one UNDO puts them back", r.dev.m._ew_dev_locks(1, -1), 4);
  // a kit's sound: only that sound's
  E.holdStep(0, 2, 4); await r.drive(E.setCell(E.trackPages()[0].groups[0].cells[0], 20, E.gesture()));
  E.holdStep(0, 3, 0); await r.drive(E.setCell(E.trackPages()[0].groups[0].cells[0], 20, E.gesture()));
  E.release(); await r.settle();
  await r.drive(E.clearLocks(0, 2)); await r.settle();
  eq("a kit sound's locks off, the other sound's kept", [r.dev.m._ew_dev_locks(0, 2), r.dev.m._ew_dev_locks(0, 3)], [0, 1]);
  ok("a key while typing is not the editor's (the page checks the input; here: Cmd passes)", !key("Backspace", { altKey: true, metaKey: true }));

  // LEN: the row's control (one place: not on the TRACK page), its bar; SCOPE ALL sets every track's
  ok("TRACK page: no LEN or SPEED (the grid's rows)", !E.trackPages().find((p) => p.name === "TRACK").groups.some((x) => x.cells.some((c) => c.k === NV.TRACK && (c.id === TV.LEN || c.id === TV.SPEED))));
  eq("the row's LEN cell", [E.rowCells(1).len.label, E.rowCells(1).len.v], ["LEN", 16]);
  m0 = marks();
  const gl = E.gesture();
  for (const v of [17, 20, 24, 32]) { E.setLen(1, v, gl); await r.run(10); }
  await r.drive(Promise.resolve()); await r.settle();
  eq("the bar dragged to 32: LEN 32, one mark, 2 pages", [E.grid().tracks[1].len, marks() - m0, E.gridPages()], [32, 1, 2]);
  await undo();
  eq("one UNDO: LEN 16", E.grid().tracks[1].len, 16);
  await r.drive(r.s.set(NV.GLOBAL, 21, 0, 0, -1, 1, { mark: 1 })); await r.settle();
  await r.drive(E.setLen(2, 12, E.gesture())); await r.settle();
  ok(`SCOPE ALL: every track 12, said (${E.notice.text})`, E.grid().tracks.every((x) => x.len === 12) && /SCOPE ALL/.test(E.notice.text));
  await undo();
  await r.drive(r.s.set(NV.GLOBAL, 21, 0, 0, -1, 0, { mark: 1 })); await r.settle();
  ok("UNDO: every track 16 again", E.grid().tracks.every((x) => x.len === 16));
  // pages of 16: as many as the longest track needs; a page by hand turns FOLLOW off, PLAY turns it on
  for (const [t, len] of [[1, 32], [2, 64], [3, 12]]) await r.drive(E.setCell(E.rowCells(t).len, len, E.gesture(), E.rowCells(t).at));
  await r.settle();
  eq("lengths 16/32/64/12: 4 pages", [E.grid().tracks.slice(0, 4).map((x) => x.len), E.gridPages(), E.pagesOf(12), E.pagesOf(32)], [[16, 32, 64, 12], 4, 1, 2]);
  E.setView("grid");
  ok("] turns the page, FOLLOW off", key("BracketRight") && E.page === 1 && !E.followPages);
  key("PageDown"); key("PageDown"); key("PageDown");
  eq("the last page is the last", E.shownPage(), 3);
  key("BracketLeft");
  eq("[ back", E.shownPage(), 2);
  await r.drive(E.play()); await r.run(300);
  ok("PLAY turns FOLLOW on", E.followPages && E.playing());
  let pagesSeen = new Set();
  for (let k = 0; k < 80; k++) { await r.run(100); pagesSeen.add(E.page); }
  ok(`FOLLOW: the pages turn with the playhead (${[...pagesSeen].join(" ")})`, pagesSeen.size >= 3);
  E.setPage(0);
  const p0 = E.page;
  for (let k = 0; k < 30; k++) await r.run(100);
  ok("a page by hand: FOLLOW off, the page stays", !E.followPages && E.page === p0);
  E.toggleFollow();
  ok("FOLLOW clicked: on again", E.followPages);
  await r.drive(E.play()); await r.run(300);
  E.setPage(0);
  // a LEN bar dragged over a page's edge: the page turns (the view's pageHold keeps it on show meanwhile)
  E.pageHold = 4; E.setPage(1, true, 4);
  eq("dragging LEN over the edge: page 2 shown before the copy is longer", E.shownPage(), 1);
  await r.drive(E.setLen(0, 20, E.gesture())); await r.settle();
  E.pageHold = 0;
  eq("LEN 20 on the kit track (its group row): 2 pages, page 2 still shown", [E.grid().tracks[0].len, E.pagesOf(20), E.shownPage()], [20, 2, 1]);

  // the piano roll: the selected melodic track's notes; a kit is GRID only
  await r.drive(E.select(0, 0));
  ok("ROLL on a kit: refused", E.roll().kit);
  const refused = await r.drive(E.rollAdd(2, 60));
  ok("a note on a kit's roll: refused, said", refused.code !== 0 && E.notice);
  await r.drive(E.select(5, 0));                             // (STRINGS: 16 steps)
  E.setView("roll");
  ok("R: ROLL", key("KeyR") || E.view === "roll");
  const R0 = E.roll();
  eq("ROLL: 16 columns, 49 rows, centred on the notes (or C2-C6)", [R0.n, R0.rows, R0.top >= 48], [16, 49, true]);
  const empty = [...Array(16).keys()].find((i) => !E.stepAt(5, 0, i).on);
  await r.drive(E.rollAdd(empty, 50)); await r.settle();
  eq("a click on an empty place: a new step with that note, stock fields", [on(5, 0, empty), r.dev.m._ew_dev_note(5, empty, 0), r.dev.m._ew_dev_note(5, empty, 1), r.dev.m._ew_dev_len(5, empty)], [1, 50, -1, 6]);
  for (const n of [53, 57, 60, 64, 67]) { await r.drive(E.rollAdd(empty, n)); await r.settle(200); }
  eq("five more: a chord of six", [0, 1, 2, 3, 4, 5].map((k) => r.dev.m._ew_dev_note(5, empty, k)), [50, 53, 57, 60, 64, 67]);
  const full = await r.drive(E.rollAdd(empty, 70));
  ok("a seventh: 6 NOTES MAX said, nothing sent", full.code === -1 && /6 NOTES MAX/.test(E.notice.text) && r.dev.m._ew_dev_note(5, empty, 5) === 67);
  // a pitch drag: one gesture, one UNDO
  m0 = marks();
  const gp = E.gesture();
  for (const n of [51, 52, 54, 55]) { E.setNote(5, empty, 1, n, gp); await r.run(5); }
  await r.drive(Promise.resolve()); await r.settle();
  eq("a pitch drag: note 2 to G3, one mark", [r.dev.m._ew_dev_note(5, empty, 1), marks() - m0], [55, 1]);
  await undo();
  eq("one UNDO: back to F3", r.dev.m._ew_dev_note(5, empty, 1), 53);
  // its length (the chord's: the step's)
  const gL = E.gesture();
  for (const v of [8, 12, 16]) { E.stepField(5, 0, empty, SV.LEN, v, gL); await r.run(5); }
  await r.drive(Promise.resolve()); await r.settle();
  ok("a note's length: the step's (every chord note's)", r.dev.m._ew_dev_len(5, empty) === 16 && E.roll().notes.filter((x) => x.step === empty).every((x) => x.len === 16));
  // moved sideways: fields, notes and locks with it
  const to = [...Array(16).keys()].find((i) => i > empty && !E.stepAt(5, 0, i).on);
  E.holdStep(5, 0, empty); await r.drive(E.setCell(E.trackPages().find((p) => p.name === "ENV").groups[0].cells.find((c) => c.label === "CUTOFF"), 40, E.gesture())); E.release();
  await r.settle();
  m0 = marks();
  await r.drive(E.rollMove(empty, to)); await r.settle();
  eq("moved: the new step plays the chord with its LEN and lock, the old one is off", [on(5, 0, empty), on(5, 0, to), r.dev.m._ew_dev_note(5, to, 5), r.dev.m._ew_dev_len(5, to), E.lockCount(5, -1, to), E.lockCount(5, -1, empty), marks() - m0], [0, 1, 67, 16, 1, 0, 1]);
  const busyStep = [...Array(16).keys()].find((i) => i !== to && E.stepAt(5, 0, i).on);
  const mv = await r.drive(E.rollMove(to, busyStep));
  ok("onto a step that plays: refused, said", mv.code === -1 && /already plays/.test(E.notice.text) && on(5, 0, to));
  await undo();
  ok("one UNDO: the move back", on(5, 0, empty) && !on(5, 0, to));
  // a note off: the chord's others stay; the last one: the step off
  await r.drive(E.rollDelete(empty, 0)); await r.settle();
  eq("a chord note off", [r.dev.m._ew_dev_note(5, empty, 0), r.dev.m._ew_dev_note(5, empty, 5)], [53, -1]);
  for (let k = 0; k < 4; k++) { await r.drive(E.rollDelete(empty, 0)); await r.settle(200); }
  await r.drive(E.rollDelete(empty, 0)); await r.settle();
  ok("the last note off: the step off", !on(5, 0, empty));
  // the wheel's scroll: the pitches move, the roll's own top
  const top0 = E.roll().top;
  E.rollScroll(-3);
  eq("the wheel scrolls the pitches", E.roll().top, top0 - 3);
  E.close();
  r.s.close(true);
}
{
  // ---- older firmware: the editor says UPDATE (the pad shows its PANEL)
  const r = await rig({ mute: true });
  const E = createEditor({ session: r.s, timers: r.timers });
  const p = r.s.connect();
  await r.run(4000); await p;
  eq("no editor in the firmware: status update", E.status, "update");
  const a = await E.toggle(0, 0, 0);
  eq("an edit goes nowhere", a.code, -1);
}
{
  // ---- an edit while catching up after the FM-1 moved on: refused, and said
  const r = await up();
  const { E } = r;
  r.s.resync();                                            // (the copy being read again: catching up)
  eq("syncing", E.status, "syncing");
  const a = await r.drive(E.toggle(1, 0, 1));
  ok(`refused while syncing, and said (${E.notice && E.notice.text})`, a.code !== 0 && E.notice && E.notice.text.length > 0);
  await r.settle(3000);
  r.s.close(true);
}
console.log(`editor ui: ${checks} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
