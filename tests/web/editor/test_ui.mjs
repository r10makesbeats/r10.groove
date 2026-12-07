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
