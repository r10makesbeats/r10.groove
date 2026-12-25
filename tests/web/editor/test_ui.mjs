// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor's UI core (web/site/editor/core.js, firmware 0.5.0) against the stand-in FM-1 (tests/web/editor/rig.mjs:
// tools/edit_wasm.c's device role), on a clock of its own: the selection linked both ways, a step on and off, a
// velocity drag that one UNDO takes back, a value set, typed and reset, a picklist, a held step's lock and its
// reset, mute and solo, a pattern queued while playing, the FM-1's own edit reaching the view, the banks each place
// shows (no parameter twice), the keyboard, older firmware, a reconnect; the FX lane (add, span, move, type, values,
// target, refusals, one UNDO each) and PUNCH's live pads (press, release, LATCH, knobs, REC into the lane, the lease).
//   tests/web/editor/test_editor.sh       (builds the module into build/edit_test, then runs this and test_editor.mjs)
//   node tests/web/editor/test_ui.mjs build/edit_test
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { NV, SV, TV, PID } from "../../../web/site/editor/model.js";
import { createEditor, parseValue, noteName, SM, inScale, rowKind } from "../../../web/site/editor/core.js";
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
  eq("KIT has no synth programs", E.sounds(), []);
  await r.drive(E.select(1, 0));
  eq("BASS offers its own pair", E.sounds().map(s => s[0]), ["Felt pick", "Wire"]);
  const before = r.dev.m._ew_dev_base(1, 0, 16);
  const ack = await r.drive(E.applySound(1));
  eq("linked sound ACK", ack.code, 0);
  eq("the whole sound on the device", E.sounds()[1][1].map((v, i) => r.dev.m._ew_dev_base(1, 0, i)), E.sounds()[1][1]);
  eq("filter kept", r.dev.m._ew_dev_base(1, 0, 16), before);
}
// The panel can change a track between the last scan and a sound arriving.
// Neither an engine change nor OUT changes the pattern generation.
for (const [field, value, label] of [[TV.ENGINE, 2, "VA"], [TV.ROUTE, 1, "MIDI out"]]) {
  const r = await up(), { E } = r;
  await r.drive(E.select(1, 0));
  const trig = () => r.dev.m._ew_dev_trig(1, 0, 12);
  const was = trig();
  await r.drive(E.toggle(1, 0, 12));
  ok(label + " step changed before applying sound", trig() !== was);
  const changed = r.dev.set(NV.TRACK, field, 1, 0, -1, value);
  ok(label + " selected on the device", changed.code > 0);
  const values = () => Array.from({ length: 16 }, (_, i) => r.dev.m._ew_dev_base(1, 0, i));
  const before = values();
  const ack = await r.drive(E.applySound(1));
  eq(label + " declines a stale BASS sound", ack.code, P.A.STALE);
  eq(label + " keeps all its controls", values(), before);
  await r.settle();
  eq(label + " editor caught up", r.synced(), true);
  await r.drive(E.undo());
  eq(label + " previous step still undoable", trig(), was);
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
  for (const c of [tp.bpm, tp.swing, tp.root, tp.scale, sg.beats, sg.unit]) note("TRANSPORT", c);
  eq("every parameter in one place only", dup, []);
  eq("the track's pages (a KIT)", E.trackPages().map((p) => p.name), ["SOUND", "ENV", "LFO", "FX", "TRACK"]);
  eq("the transport has BPM and SWING", [tp.bpm.label, tp.bpm.v, tp.swing.label], ["BPM", 120, "SWING"]);
  eq("the transport has KEY and SCALE (picklists: C..B, the scales)", [tp.root.label, tp.root.list.length, tp.root.list[0][1], tp.scale.label, tp.scale.list.length, tp.scale.list[1][1]], ["ROOT", 12, "C", "SCALE", 10, "MAJOR"]);
  eq("the song's settings (KEY and SCALE are the transport's)", E.songBanks().map((g) => g.title), ["TEMPO", "GROOVE", "COND", "PERFORM", "MIDI", "LO-FI"]);
  ok("the master: its inserts, EQ, COMP", E.masterBanks().map((g) => g.title).join(" ").includes("EQ"));
  eq("the returns", E.returnBanks().map((g) => g.title), ["DELAY", "REVERB"]);
  ok("no device-only setting (CPU MODE) anywhere", ![...seen.keys()].includes("4:18"));

  // ---- the selection, linked both ways
  await r.drive(E.select(1, 0));
  await r.run(300);
  eq("select in the browser: the FM-1 selects too", [r.dev.m._ew_dev_track(), E.sel.t], [1, 1]);
  eq("a BASS: its pages", E.trackPages().map((p) => p.name), ["SOUND", "ENV", "LFO", "FX", "ARP", "TRACK"]);
  {   // (0.5.0) the amp SUS dimmed on a struck engine, as the FM-1's panel shows it; ATK DEC REL live
    const env = E.trackPages().find((p) => p.name === "ENV"), amp = env.groups.find((g) => g.title === "AMP ENV");
    const by = (n) => amp.cells.find((c) => c.label === n);
    eq("a BASS: AMP ENV's SUS dimmed, REL live", [!!by("SUS").used, !!by("REL").used, !!by("ATK").used], [false, true, true]);
    ok("a BASS: BODY where RELEASE was", env && E.trackPages()[0].groups.some((g) => g.cells.some((c) => c.label === "BODY")));
  }
  await r.drive(E.select(7, 0));      // (0.5.0) a MIDI track's ENV: the two banks whose locks send a CC
  await r.run(300);
  eq("a MIDI track: ENV has FILTER and AMP ENV", (E.trackPages().find((p) => p.name === "ENV") || { groups: [] }).groups.map((g) => g.title),
    ["FILTER", "AMP ENV"]);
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

  // ---- the pattern's KEY and SCALE, from the transport bar: ROLL's in-key rows follow; set back by hand
  await r.drive(E.select(1, 0));
  const k0 = [E.roll().root, E.roll().scale];
  const kg = E.gesture();
  await r.drive(E.setCell(E.transport().root, 2, kg));
  await r.drive(E.setCell(E.transport().scale, 2, kg));
  await r.settle();
  eq("KEY D, SCALE MINOR: the transport and ROLL", [E.transport().root.text, E.transport().scale.text, E.roll().root, E.roll().scale], ["D", "MINOR", 2, 2]);
  ok("ROLL's in-key rows: D minor (F in, F# out)", inScale(E.roll().scale, E.roll().root, 65) && !inScale(E.roll().scale, E.roll().root, 66));
  // (the FM-1's UNDO is the pattern's steps only, as for BPM: KEY and SCALE are set back by hand)
  await r.drive(E.setCell(E.transport().root, k0[0], E.gesture()));
  await r.drive(E.setCell(E.transport().scale, k0[1], E.gesture()));
  await r.settle();
  eq("KEY and SCALE set back: ROLL follows", [E.roll().root, E.roll().scale], k0);

  // ---- (0.5.5) COND in PATTERNS (the pattern's conductor), FOLLOW and FIT in the TRACK dock
  const cc = (l) => E.songBanks().find((g) => g.title === "COND").cells.find((c) => c.label === l);
  eq("COND's knobs", E.songBanks().find((g) => g.title === "COND").cells.map((c) => c.label), ["CHORD", "ROOT", "TYPE", "LEN"]);
  await r.drive(E.setCell(cc("ROOT"), 2, E.gesture()));
  await r.settle();
  eq("COND: a ROOT on the free place adds a chord on the FM-1", [r.dev.m._ew_dev_cnd(-1), r.dev.m._ew_dev_cnd(0) & 15, r.dev.m._ew_dev_cnd(0) >> 12], [1, 2, 16]);
  await r.drive(E.setCell(cc("LEN"), 32, E.gesture()));
  await r.settle();
  eq("COND: its LEN", [r.dev.m._ew_dev_cnd(0) >> 12, cc("LEN").v], [32, 32]);
  await r.drive(E.setCell(cc("ROOT"), -1, E.gesture()));
  await r.settle();
  eq("COND: ROOT OFF takes the chord out", r.dev.m._ew_dev_cnd(-1), 0);
  await r.drive(E.select(1, 0));
  const fol = () => E.trackPages().find((p) => p.name === "TRACK").groups.find((g) => g.title === "FOLLOW").cells;
  eq("FOLLOW and FIT in the TRACK dock (not ARP's)", [fol().map((c) => c.label), E.trackPages().find((p) => p.name === "ARP").groups.some((g) => g.title === "FOLLOW")], [["FOLLOW", "FIT"], false]);
  await r.drive(E.setCell(fol()[0], 13, E.gesture()));
  await r.settle();
  eq("FOLLOW COND on the FM-1, FIT live", [r.dev.m._ew_dev_base(1, 0, 102), fol()[0].text, fol()[1].used], [13, "COND", 1]);
  await r.drive(E.setCell(fol()[0], 0, E.gesture()));
  await r.settle();
  eq("FOLLOW OFF again, FIT dimmed", [r.dev.m._ew_dev_base(1, 0, 102), fol()[1].used], [0, 0]);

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
  // typed past its range: held to the end, said
  const bpmC = () => E.transport().bpm;
  await r.drive(E.typeCell(bpmC(), "999")); await r.settle();
  ok(`BPM typed 999: held to ${bpmC().hi}, said`, bpmC().v === bpmC().hi && /out of range/.test(E.notice.text));
  await r.drive(E.typeCell(bpmC(), "120")); await r.settle();
  eq("BPM typed 120", bpmC().v, 120);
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
  // ---- CODEC on a track and the master. Each slot has its own controls and must match the device.
  const r = await up(), { E } = r;
  const track = () => E.trackPages().find((p) => p.name === "FX").groups.find((g) => g.title === "INSERT 1").cells;
  const master = () => E.masterBanks().find((g) => g.title === "MASTER 2").cells;
  for (const [where, cells, values] of [["track", track, [33, 10, 80]], ["master", master, [70, 25, 50]]]) {
    const type = cells()[0];
    eq(`${where} CODEC at the end of LO-FI`, type.list.at(-1), [17, "CODEC", "LO-FI"]);
    await r.drive(E.setCell(type, 17, E.gesture()));
    await r.settle();
    eq(`${where} CODEC controls and defaults`, cells().map((c) => [c.label, c.v]),
      [["TYPE", 17], ["AMOUNT", 60], ["GLITCH", 0], ["MIX", 100]]);
    for (const [i, v] of values.entries()) await r.drive(E.setCell(cells()[i + 1], v, E.gesture()));
    await r.settle();
    eq(`${where} CODEC values`, cells().map((c) => c.v), [17, ...values]);
    ok(`${where} CODEC on the FM-1 and in the editor`, r.synced());
  }
  eq("master changes leave the track alone", track().map((c) => c.v), [17, 33, 10, 80]);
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
  // ---- the hold (2026-12: held only while pressed, or sticky with the dock's bar) and picked steps (multi-select)
  const r = await up();
  const { E } = r, D = r.dev.m;
  const key = (code, o = {}) => E.key({ code, key: code, shiftKey: false, metaKey: false, ctrlKey: false, altKey: false, repeat: false, ...o });
  const T = 6, on = (t, s, i) => D._ew_dev_trig(t, s, i) === 1, onSteps = (t, s = 0) => [...Array(16).keys()].filter((i) => on(t, s, i));
  const vels = (xs) => xs.map((i) => E.grid().tracks[T].lanes[0].steps[i][1]);
  for (const i of onSteps(T)) await r.drive(E.toggle(T, 0, i));
  for (const i of [0, 2, 4, 6]) await r.drive(E.toggle(T, 0, i, 80));
  await r.drive(E.select(T, 0)); await r.settle();
  eq("a melodic track set up: steps 1 3 5 7", onSteps(T), [0, 2, 4, 6]);
  const cutOf = () => { for (const pg of E.trackPages()) for (const g of pg.groups) for (const c of g.cells) if (c.label === "CUTOFF") return c; return null; };
  // a press-and-hold is not sticky; a sticky hold ends with Esc, another view, another track
  E.holdStep(T, 0, 2, false);
  ok("press-and-hold: held, not sticky", E.hold && !E.hold.sticky && E.hold.steps.join() === "2");
  E.release();
  E.holdStep(T, 0, 2, true); key("Escape");
  ok("sticky hold: Esc ends it", !E.hold);
  E.holdStep(T, 0, 2, true); E.setView("pages");
  ok("sticky hold: another view ends it", !E.hold);
  E.setView("grid");
  E.holdStep(T, 0, 2, true); await r.drive(E.select(1, 0));
  ok("sticky hold: another track ends it", !E.hold);
  await r.drive(E.select(T, 0));
  // no lock is written once the hold has ended: the knob is the sound's again
  const nl0 = D._ew_dev_nlock();
  E.holdStep(T, 0, 2, true); E.release();
  await r.drive(E.setCell(cutOf(), 50, E.gesture())); await r.settle();
  ok("after the hold ended a knob sets the sound, no lock", D._ew_dev_nlock() === nl0 && D._ew_dev_base(T, 0, cutOf().id) === 50);
  // picked steps: only steps that play; a rectangle's list adds
  E.pickSet([0, 2, 1].map((i) => ({ t: T, s: 0, step: i })));
  E.pickSet([4, 6].map((i) => ({ t: T, s: 0, step: i })), true);
  eq("picked: steps that play only, a second rectangle adds", E.pickList().map((x) => x.step), [0, 2, 4, 6]);
  // VEL by the same amount on all of them (clamped), one UNDO
  await r.drive(E.stepField(T, 0, 2, 0, 100, E.gesture())); await r.settle();
  const g1 = E.gesture(), b1 = E.pickBases(0);
  await r.drive(E.pickField(0, b1, 20, g1)); await r.drive(E.pickField(0, b1, 40, g1)); await r.settle();
  eq("a VEL drag on picked steps: +40 each, clamped at 127", vels([0, 2, 4, 6]), [120, 127, 120, 120]);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO takes the whole drag back", vels([0, 2, 4, 6]), [80, 100, 80, 80]);
  // a multi-hold: a knob sets its lock on every picked step, one UNDO
  ok("Shift-click on a picked step holds them all", E.holdPicks() && E.hold.sticky && E.hold.steps.join() === "0,2,4,6");
  await r.drive(E.setCell(cutOf(), 30, E.gesture())); await r.settle();
  eq("one knob turn: a lock on each of the 4 steps", D._ew_dev_locks(T, -1), 4);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO takes the 4 locks back", D._ew_dev_locks(T, -1), 0);
  E.release();
  E.pickSet([{ t: 1, s: 0, step: onSteps(1)[0] }], true);
  ok("a multi-hold over two tracks: refused, said", !E.holdPicks() && !E.hold && /one track/.test(E.notice.text));
  E.pickSet([0, 2, 4, 6].map((i) => ({ t: T, s: 0, step: i })));
  // moved by whole steps (with their fields), one UNDO; refused onto a step that plays
  await r.drive(E.pickMove(1)); await r.settle();
  eq("moved +1: steps 2 4 6 8, the picks with them, VEL with them", [onSteps(T), E.pickList().map((x) => x.step), vels([1, 3, 5, 7])], [[1, 3, 5, 7], [1, 3, 5, 7], [80, 100, 80, 80]]);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO: back", onSteps(T), [0, 2, 4, 6]);
  E.pickSet([0, 2, 4, 6].map((i) => ({ t: T, s: 0, step: i })));
  await r.drive(E.toggle(T, 0, 9)); await r.settle();
  const bad = await r.drive(E.pickMove(3));
  ok("a move onto a step that plays: refused, said once, nothing moved", bad.code === -1 && /Step 10 already plays/.test(E.notice.text) && onSteps(T).join() === "0,2,4,6,9");
  await r.drive(E.toggle(T, 0, 15)); await r.settle();
  E.pickSet([{ t: T, s: 0, step: 15 }]);
  await r.drive(E.pickMove(2)); await r.settle();
  ok("a move past LEN wraps inside it (16 -> 2)", on(T, 0, 1) && !on(T, 0, 15));
  await r.drive(E.undo()); await r.settle();
  // the keyboard: Cmd-A the page's steps, Shift + Right a step on, Delete them all (one UNDO), Cmd-D none
  key("KeyA", { metaKey: true });
  eq("Cmd-A: every step that plays on the page", E.pickList().map((x) => x.step), [0, 2, 4, 6, 9, 15]);
  key("KeyD", { metaKey: true });
  ok("Cmd-D: none", E.picks.size === 0);
  E.pickSet([{ t: T, s: 0, step: 4 }]);
  key("ArrowRight", { shiftKey: true }); await r.settle();
  ok("Shift + Right: the picked step one on", on(T, 0, 5) && !on(T, 0, 4) && E.isPicked(T, 0, 5));
  await r.drive(E.undo()); await r.settle();
  E.pickSet([0, 2, 4, 6].map((i) => ({ t: T, s: 0, step: i })));
  key("Delete"); await r.settle();
  eq("Delete: the picked steps off", onSteps(T), [9, 15]);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO brings all four back", onSteps(T), [0, 2, 4, 6, 9, 15]);
  // ROLL: the picked steps' notes up an octave (Shift + Up), one UNDO
  E.setView("roll");
  const n0 = [0, 2].map((i) => D._ew_dev_note(T, i, 0));
  E.pickSet([0, 2].map((i) => ({ t: T, s: 0, step: i })));
  key("ArrowUp", { shiftKey: true }); await r.settle();
  eq("ROLL: Shift + Up, the picked notes an octave up", [0, 2].map((i) => D._ew_dev_note(T, i, 0)), n0.map((n) => n + 12));
  key("ArrowDown"); await r.settle();
  eq("ROLL: Down, a semitone down", [0, 2].map((i) => D._ew_dev_note(T, i, 0)), n0.map((n) => n + 11));
  await r.drive(E.undo()); await r.settle();
  eq("ROLL: one UNDO takes the last move back", [0, 2].map((i) => D._ew_dev_note(T, i, 0)), n0.map((n) => n + 12));
  // ROLL's picked notes: a chord's note alone (pitch, delete, a move onto an empty step); its VEL / LEN / MICRO the step's
  const ns = (i) => [0, 1, 2, 3, 4, 5].map((k) => D._ew_dev_note(T, i, k)).filter((n) => n >= 0);
  E.pickClear();
  const c0 = ns(0)[0];
  await r.drive(E.rollAdd(0, c0 + 4)); await r.drive(E.rollAdd(0, c0 + 7)); await r.settle();
  eq("a chord of three on step 1", ns(0), [c0, c0 + 4, c0 + 7]);
  E.npickSet([{ t: T, step: 0, note: c0 + 4 }]);
  ok("one note of the chord picked (its step marked, the others not picked)", E.npicks.size === 1 && E.isPicked(T, 0, 0) && !E.isNotePicked(T, 0, c0) && E.chordOfPicks() === 3);
  // a pitch drag previews row by row (nothing sent), refused onto a note of its step, then one commit
  const sent0 = r.sent.length;
  eq("the preview's answer per row: +1 +2 fine, +3 onto the chord's top note refused", [1, 2, 3].map((d) => E.npickPitchCheck(d)), [null, null, `Step 1 has ${noteName(c0 + 7)} already.`]);
  eq("a preview sends nothing", r.sent.length, sent0);
  await r.drive(E.npickPitch(2)); await r.settle();
  eq("released on +2: one commit, that note alone", ns(0), [c0, c0 + 6, c0 + 7]);
  await r.drive(E.undo()); await r.settle();
  E.npickSet([{ t: T, step: 0, note: c0 + 4 }]);
  const back = await r.drive(E.npickPitch(3)); await r.settle();
  ok("released on a refused row: nothing changes, said", back.code === -1 && ns(0).join() === [c0, c0 + 4, c0 + 7].join());
  E.npickSet([{ t: T, step: 0, note: c0 + 4 }]);
  key("ArrowUp"); await r.settle();
  eq("Up: that note alone a semitone up", ns(0), [c0, c0 + 5, c0 + 7]);
  await r.drive(E.undo()); await r.settle();
  E.npickSet([{ t: T, step: 0, note: c0 + 4 }]);
  const clash = await r.drive(E.npickPitch(3));
  ok("onto another note of its step: refused, said", clash.code === -1 && /has/.test(E.notice.text) && ns(0).join() === [c0, c0 + 4, c0 + 7].join());
  key("Delete"); await r.settle();
  eq("Delete: that note off, the chord's others stay", ns(0), [c0, c0 + 7]);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO: the note back", ns(0), [c0, c0 + 4, c0 + 7]);
  await r.drive(E.stepField(T, 0, 0, 0, 70, E.gesture())); await r.settle();
  E.npickSet([{ t: T, step: 0, note: c0 + 7 }]);
  const busy = await r.drive(E.npickMove(2));
  ok("part of a chord onto a step that plays: refused, said", busy.code === -1 && /empty step/.test(E.notice.text));
  key("ArrowRight", { shiftKey: true }); await r.settle();
  eq("Shift + Right: that note to the empty step 2, a new step with the chord's VEL; the others stay", [ns(0), ns(1), E.grid().tracks[T].lanes[0].steps[1][1], E.isNotePicked(T, 1, c0 + 7)], [[c0, c0 + 4], [c0 + 7], 70, true]);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO: the chord whole again, step 2 empty", [ns(0), on(T, 0, 1)], [[c0, c0 + 4, c0 + 7], false]);
  E.npickSet([c0, c0 + 4, c0 + 7].map((n) => ({ t: T, step: 0, note: n })));
  await r.drive(E.npickMove(1)); await r.settle();
  eq("every note of the step picked: the step moves whole", [ns(1), on(T, 0, 0)], [[c0, c0 + 4, c0 + 7], false]);
  await r.drive(E.undo()); await r.settle();
  E.npickSet([c0, c0 + 4, c0 + 7].map((n) => ({ t: T, step: 0, note: n })));
  key("Delete"); await r.settle();
  ok("every note of a step deleted: the step off", !on(T, 0, 0));
  await r.drive(E.undo()); await r.settle();
  E.pickClear();
  // ROLL's track switcher: Cmd + Down the next melodic track (kits skipped), the FM-1 selects it too, picks end
  E.npickSet([{ t: T, step: 0, note: ns(0)[0] }]);
  key("ArrowDown", { metaKey: true }); await r.run(300);
  const nxt = E.tracks().findIndex((x, k) => k > T && !x.kit);
  ok(`Cmd + Down: the next melodic track (${nxt + 1}), selected on the FM-1, the picked notes let go`, E.sel.t === nxt && D._ew_dev_track() === nxt && E.npicks.size === 0);
  key("ArrowUp", { metaKey: true }); await r.run(300);
  eq("Cmd + Up: back", E.sel.t, T);
  await r.drive(E.select(1, 0));
  key("ArrowUp", { metaKey: true }); await r.run(300);
  eq("Cmd + Up from track 2 skips the KIT on track 1 (round to the last melodic track)", E.sel.t, E.tracks().map((x, k) => (x.kit ? -1 : k)).filter((k) => k >= 0).pop());
  await r.drive(E.select(T, 0));
  // ghost notes: the other melodic tracks' (never a kit's, never its own), by time, page by page; off: none
  E.pickClear();
  const gh = () => E.rollGhosts().filter((x) => x.t === 1).map((x) => `${x.note}@${x.x.toFixed(2)}`).sort().join();
  const g0 = E.rollGhosts();
  ok(`ghosts: other melodic tracks only (${g0.length})`, g0.length > 0 && g0.every((x) => x.t !== T && !E.tracks()[x.t].kit && x.x >= 0 && x.x < 16));
  const bassP1 = gh();
  ok("ghosts: the BASS's notes are there", bassP1.length > 0);
  await r.drive(E.setLen(T, 32, E.gesture())); await r.settle();
  E.setPage(1);
  eq("ghosts follow the page: page 2 shows the 16-step BASS again", [E.roll().page, gh()], [1, bassP1]);
  E.setGhost({ t: 1 });
  ok("ghosts of one track only", E.rollGhosts().every((x) => x.t === 1));
  E.setGhost({ on: false });
  eq("ghosts off: none", E.rollGhosts().length, 0);
  E.setGhost({ on: true, t: -1 }); E.setPage(0);
  await r.drive(E.undo()); await r.settle();
  // the rows with SCALE on: D MINOR: D the root, F in key, F# out; SCALE OFF: no band
  eq("rows: root / in / out for D minor, none with SCALE OFF", [62, 65, 66, 74].map((n) => rowKind(2, 2, n)).concat(rowKind(0, 2, 62)), ["root", "in", "out", "root", ""]);
  E.setView("grid");
  // Delete / Backspace: the picked steps, else the step under the pointer, else the cursor's, else the last clicked
  E.pickClear(); E.hover = null; E.lastClick = null; E.cursorUsed = false;
  eq("Delete: steps 1 3 5 7 10 16 to start", onSteps(T), [0, 2, 4, 6, 9, 15]);
  E.pickSet([{ t: T, s: 0, step: 0 }, { t: T, s: 0, step: 2 }]); E.hover = { t: T, s: 0, step: 4 };
  key("Delete"); await r.settle();
  eq("Delete: the picked steps first (not the hovered one)", onSteps(T), [4, 6, 9, 15]);
  await r.drive(E.undo()); await r.settle();
  E.hover = { t: T, s: 0, step: 4 }; E.cursorUsed = true; E.cursor = { t: T, s: 0, step: 6 };
  key("Backspace"); await r.settle();
  eq("Backspace: the step under the pointer (before the cursor's)", onSteps(T), [0, 2, 6, 9, 15]);
  await r.drive(E.undo()); await r.settle();
  eq("one UNDO a press", onSteps(T), [0, 2, 4, 6, 9, 15]);
  E.hover = null;
  key("Delete"); await r.settle();
  eq("Delete: nothing under the pointer: the cursor's step", onSteps(T), [0, 2, 4, 9, 15]);
  await r.drive(E.undo()); await r.settle();
  E.cursorUsed = false; E.lastClick = { t: T, s: 0, step: 9 };
  key("Delete"); await r.settle();
  eq("Delete: no cursor: the step clicked last, still on", onSteps(T), [0, 2, 4, 6, 15]);
  await r.drive(E.undo()); await r.settle();
  E.lastClick = { t: T, s: 0, step: 1 };
  key("Delete"); await r.settle();
  ok("Delete with nothing that plays to hit: nothing off, said", onSteps(T).join() === "0,2,4,6,9,15" && /Nothing to delete/.test(E.notice.text));
  ok("Alt + Backspace stays the locks' (no step off)", key("Backspace", { altKey: true }) && onSteps(T).join() === "0,2,4,6,9,15");
  await r.settle();
  // ROLL: the note under the pointer, alone (a chord keeps its others)
  E.setView("roll");
  const before = ns(0), cn = before[0];
  await r.drive(E.rollAdd(0, cn + 3)); await r.settle();
  E.hover = { t: T, s: 0, step: 0, note: cn + 3 };
  key("Delete"); await r.settle();
  eq("ROLL Delete: the hovered note alone, the chord's others stay", ns(0), before);
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO: the note back", ns(0).includes(cn + 3));
  await r.drive(E.undo()); await r.settle();
  E.hover = null; E.setView("grid");
  // a kit's step moved: its fields and locks with it (the FM-1 has no move for a drum: copied, then cleared), one UNDO
  await r.drive(E.select(0, 2));
  for (const i of onSteps(0, 2)) await r.drive(E.toggle(0, 2, i));
  await r.drive(E.toggle(0, 2, 4, 90)); await r.settle();
  E.holdStep(0, 2, 4, true);
  const lk = E.trackPages()[0].groups[0].cells.find((c) => c.k === 1 && !c.nolock);
  await r.drive(E.setCell(lk, lk.lo + 1, E.gesture())); E.release(); await r.settle();
  E.pickSet([{ t: 0, s: 2, step: 4 }]);
  await r.drive(E.pickMove(2)); await r.settle();
  const st6 = E.grid().tracks[0].lanes[2].steps[6];
  ok("a drum's step moved: on at 7, off at 5, its VEL and its lock with it", on(0, 2, 6) && !on(0, 2, 4) && st6[1] === 90 && st6[8] === 1 && D._ew_dev_locks(0, 2) === 1);
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO: the drum's step back at 5", on(0, 2, 4) && !on(0, 2, 6) && E.grid().tracks[0].lanes[2].steps[4][8] === 1);
  E.close();
  r.s.close(true);
}
{
  // ---- DOUBLE (the panel's, run on the copy, sent as its bytes): a track, a kit, 64 STEPS MAX, LOCKS, SCOPE ALL, UNDO
  const r = await up();
  const { E } = r, D = r.dev.m;
  const lenOf = (t) => E.grid().tracks[t].len;
  await r.drive(E.select(1, 0));
  const st = [...Array(16).keys()].find((i) => D._ew_dev_trig(1, 0, i));
  E.holdStep(1, 0, st, true);
  const cut = E.trackPages().find((p) => p.name === "ENV").groups[0].cells.find((c) => c.label === "CUTOFF");
  await r.drive(E.setCell(cut, 40, E.gesture())); E.release(); await r.settle();
  const locks0 = D._ew_dev_locks(1, -1), nl0 = D._ew_dev_nlock();
  await r.drive(E.double(1)); await r.settle();
  ok(`DOUBLE: track 2 16 -> 32, its notes and locks again after step 16 (${E.notice && E.notice.text})`, lenOf(1) === 32 && D._ew_dev_trig(1, 0, st + 16) === 1
    && D._ew_dev_note(1, st + 16, 0) === D._ew_dev_note(1, st, 0) && D._ew_dev_locks(1, -1) === 2 * locks0 && /16 to 32/.test(E.notice.text));
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO: back to 16 steps, the copies' locks gone", lenOf(1) === 16 && D._ew_dev_nlock() === nl0);
  await r.drive(E.setLen(2, 64, E.gesture())); await r.settle();
  const big = await r.drive(E.double(2));
  ok("a 64-step track: refused before anything is sent, said 64 STEPS MAX", big.code === -1 && /64 STEPS MAX/.test(E.notice.text) && lenOf(2) === 64);
  const kitOn = [...Array(16).keys()].map((i) => D._ew_dev_trig(0, 3, i));
  await r.drive(E.double(0)); await r.settle();
  eq("a KIT: every sound's steps again after 16", [lenOf(0), [...Array(16).keys()].map((i) => D._ew_dev_trig(0, 3, i + 16))], [32, kitOn]);
  await r.drive(E.undo()); await r.settle();
  await r.drive(r.s.set(4, 21, 0, 0, -1, 1, { mark: 1 })); await r.settle();
  ok("SCOPE ALL on", E.scopeAll());
  await r.drive(E.double(1)); await r.settle();
  ok(`SCOPE ALL: every track of 32 or fewer doubled, the 64-step one not, said (${E.notice.text})`, lenOf(1) === 32 && lenOf(0) === 32 && lenOf(2) === 64 && /SCOPE ALL/.test(E.notice.text));
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO takes all of it back", lenOf(1) === 16 && lenOf(0) === 16);
  E.close();
  r.s.close(true);
}
{
  // ---- the FX lane (GRID): the step-FX lane's entries put, spanned, moved, changed, valued, deleted on the copy with
  // the panel's own calls and sent as one POKE each (one UNDO an action); the FM-1's rules refused before anything goes
  const r = await up();
  const { E } = r, D = r.dev.m;
  const T = E.punchTable();
  const pokes = (from) => r.sent.slice(from).filter((x) => x.b[4] === 8 && x.b[5] === P.POKE).length;
  eq("32 punch-ins, the firmware's names, page 1 then page 2", [T.list.length, T.list[0].name, T.list[15].name, T.list[16].name, T.page], [32, "STUTTER", "ROLL", "SCRATCH", 16]);
  eq("LOWPASS's knobs closed up over the empty slot (CUTOFF RESO MIX: slots 0 1 3)", T.list[2].k.map((k) => `${k.label}:${k.slot}`), ["CUTOFF:0", "RESO:1", "MIX:3"]);
  eq("the lane: the pattern's 16 steps, empty", [E.fxLane().len, E.fxLane().entries.length], [16, 0]);
  let n0 = r.sent.length;
  await r.drive(E.sfxAdd(5, 2, 0)); await r.settle();
  ok(`add: STUTTER over steps 3-6 on the FM-1 (len 16 quarter steps), one POKE (${E.notice && E.notice.text})`, D._ew_dev_sfx(2, 0) === 1 && D._ew_dev_sfx(2, 1) === 16 && pokes(n0) === 1 && /STUTTER on steps 3-6/.test(E.notice.text));
  eq("the copy's lane: the block, selected", [E.fxLane().entries.map((x) => [x.step, x.name, x.steps, x.family]), E.sfxSel], [[[2, "STUTTER", 4, "time"]], 2]);
  eq("its values: the project's for STUTTER", E.sfxCells(2).map((c) => c.v), E.pinCells(0).map((c) => c.v));
  ok("its K1 reads as the FM-1 shows it (RATE)", E.sfxCells(2)[0].label === "K1 RATE" && /^1\/\d+T?$/.test(E.sfxCells(2)[0].text));
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO takes the add back", D._ew_dev_sfx(2, 0) === 0 && !E.fxLane().entries.length && E.sfxSel === null);
  await r.drive(E.sfxAdd(2, 5, 0)); await r.drive(E.sfxAdd(9, 9, 20)); await r.settle();
  eq("two blocks: STUTTER 3-6, WASH 10", E.fxLane().entries.map((x) => [x.step, x.name, x.steps, x.family]), [[2, "STUTTER", 4, "time"], [9, "WASH", 1, "space"]]);
  n0 = r.sent.length;
  await r.drive(E.sfxResize(2, 2, 6)); await r.settle();
  ok("its right edge: SPAN 6 (24 quarter steps), one POKE", D._ew_dev_sfx(2, 1) === 24 && pokes(n0) === 1);
  n0 = r.sent.length;
  await r.drive(E.sfxResize(2, 4, 4)); await r.settle();
  ok("its left edge: from step 5 for 4 steps, step 3 empty, one POKE (the take-out and the put in one frame)", D._ew_dev_sfx(2, 0) === 0 && D._ew_dev_sfx(4, 0) === 1 && D._ew_dev_sfx(4, 1) === 16 && pokes(n0) === 1);
  const v4 = [2, 3, 4, 5].map((k) => D._ew_dev_sfx(4, k));
  await r.drive(E.sfxMove(4, 11)); await r.settle();
  ok("moved to step 12: its values with it", D._ew_dev_sfx(4, 0) === 0 && D._ew_dev_sfx(11, 0) === 1 && D._ew_dev_sfx(11, 1) === 16 && [2, 3, 4, 5].every((k, i) => D._ew_dev_sfx(11, k) === v4[i]) && E.sfxSel === 11);
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO moves it back", D._ew_dev_sfx(4, 0) === 1 && D._ew_dev_sfx(11, 0) === 0);
  // refusals: said once, nothing sent
  n0 = r.sent.length;
  let a = await r.drive(E.sfxMove(4, 9));
  ok(`onto WASH: refused (${E.notice && E.notice.text})`, a.code === -1 && /Step 10 already starts WASH: one punch-in can start on a step/.test(E.notice.text) && pokes(n0) === 0 && D._ew_dev_sfx(4, 0) === 1);
  ok("the drag's check says it before the drop", /WASH/.test(E.sfxMoveCheck(4, 9) || "") && E.sfxMoveCheck(4, 6) === null);
  a = await r.drive(E.sfxMove(4, 14));
  ok(`past the lane's end: refused (${E.notice.text})`, a.code === -1 && /Past the FX lane's end: it is 16 steps/.test(E.notice.text) && pokes(n0) === 0);
  a = await r.drive(E.sfxAdd(10, 17, 3));
  ok("a span past the end: refused", a.code === -1 && /Past the FX lane's end/.test(E.notice.text) && pokes(n0) === 0);
  await r.drive(E.sfxAdd(0, 0, 0)); await r.settle();
  n0 = r.sent.length;
  a = await r.drive(E.sfxResize(0, 0, 6));
  ok(`a span over its own punch-in's next entry: refused (${E.notice.text})`, a.code === -1 && /run over the STUTTER on step 5/.test(E.notice.text) && pokes(n0) === 0);
  a = await r.drive(E.sfxResize(4, 4, 0));
  ok("a span of none: refused", a.code === -1 && pokes(n0) === 0);
  // its type: another punch-in (the project's values for it), one UNDO
  const crush = E.pinCells(4).map((c) => c.v);
  await r.drive(E.sfxType(4, 4)); await r.settle();
  ok(`type: STUTTER to CRUSH, CRUSH's values (${E.notice.text})`, D._ew_dev_sfx(4, 0) === 5 && D._ew_dev_sfx(4, 1) === 16 && E.sfxCells(4).map((c) => c.v).join() === crush.join());
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO: STUTTER again", D._ew_dev_sfx(4, 0) === 1);
  // K values: the entry's own (a drag of three moves: one UNDO), the target (the project's)
  const k1 = E.sfxCells(4)[1], b0 = D._ew_dev_sfx(4, 2 + k1.id), g = E.gesture();
  for (const v of [k1.v + 1, k1.v + 2, k1.hi]) E.setCell(k1, v, g);
  await r.drive(E.setCell(k1, k1.hi, g)); await r.settle();
  ok(`K2 ${k1.label}: the entry's own value to its top on the FM-1`, D._ew_dev_sfx(4, 2 + k1.id) === k1.hi - k1.lo && E.sfxCells(4)[1].v === k1.hi);
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO takes the drag back", D._ew_dev_sfx(4, 2 + k1.id) === b0);
  const tc = E.targetCell();
  eq("TARGET: MASTER, then the 12 tracks grouped", [tc.v, tc.list.length, tc.list[0][1], tc.list[1][2]], [0, 13, "MASTER", "TRACKS"]);
  await r.drive(E.setCell(tc, 3, E.gesture())); await r.settle();
  ok("TARGET track 3 on the FM-1", D._ew_dev_target() === 3 && E.targetCell().v === 3);
  await r.drive(E.setCell(tc, 0, E.gesture())); await r.settle();
  // Delete: the selected block; the menu's delete; Esc lets go
  E.sfxPick(9);
  ok("a block selected: the dock's values", E.sfxSel === 9 && E.sfxCells(9).length === 4);
  E.key({ code: "Delete" }); await r.settle();
  ok("Delete takes the selected block off", D._ew_dev_sfx(9, 0) === 0 && E.sfxSel === null);
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO puts it back", D._ew_dev_sfx(9, 0) === 21);
  E.sfxPick(4); E.key({ code: "Escape" });
  ok("Esc lets the block go", E.sfxSel === null);
  await r.drive(E.sfxDelete(4)); await r.settle();
  ok("delete (the menu's)", D._ew_dev_sfx(4, 0) === 0);
  // taking entries off the way a hand does, each read back from the stand-in FM-1's own bytes: a click on a block's
  // first step (a toggle, as a GRID step); a click further in selects it, then Delete; Backspace over a block with
  // none selected; the menu's Delete; picked blocks together (one UNDO)
  const off = (st) => D._ew_dev_sfx(st, 0) === 0;
  await r.drive(E.sfxAdd(12, 13, 0)); await r.settle();
  ok("added: the FM-1 has STUTTER at 13", D._ew_dev_sfx(12, 0) === 1 && D._ew_dev_sfx(12, 1) === 8);
  await r.drive(E.sfxClick(12, 12)); await r.settle();
  ok("a click on its first step: gone on the FM-1 (id 0)", off(12) && !E.sfxEntry(12));
  await r.drive(E.sfxAdd(12, 13, 0)); await r.settle();
  await r.drive(E.sfxClick(12, 13)); await r.settle();
  ok("a click further in: selected, kept", E.sfxSel === 12 && D._ew_dev_sfx(12, 0) === 1);
  E.key({ code: "Delete" }); await r.settle();
  ok("Delete: gone on the FM-1", off(12));
  await r.drive(E.sfxAdd(12, 13, 0)); await r.settle();
  E.sfxPick(null); E.hover = { sfx: 12 };
  E.key({ code: "Backspace" }); await r.settle();
  ok("Backspace over it (none selected): gone on the FM-1", off(12));
  E.hover = null;
  await r.drive(E.sfxAdd(12, 13, 0)); await r.settle();
  await r.drive(E.sfxDelete(12)); await r.settle();
  ok("the menu's Delete: gone on the FM-1", off(12));
  await r.drive(E.sfxAdd(12, 12, 0)); await r.drive(E.sfxAdd(14, 14, 3)); await r.settle();
  E.sfxPickToggle(12); E.sfxPickToggle(14);
  E.key({ code: "Delete" }); await r.settle();
  ok("picked blocks: both gone on the FM-1", off(12) && off(14) && !E.sfxPicks.size);
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO: both back", D._ew_dev_sfx(12, 0) === 1 && D._ew_dev_sfx(14, 0) === 4);
  await r.drive(E.sfxDelete(12)); await r.drive(E.sfxDelete(14)); await r.settle();
  // a held melodic step's NOTE (its NOTE lock, EDIT's K1): in the step's fields, set, read back on the FM-1; a KIT's
  // step has none
  {
    await r.drive(E.select(1, 0));
    const hs = [...Array(16).keys()].find((i) => D._ew_dev_trig(1, 0, i));
    E.holdStep(1, 0, hs, true);
    const nc = E.stepBanks().flatMap((g) => g.cells).find((c) => c.id === PID.NOTE);
    ok(`a held synth step shows NOTE (${nc && nc.text})`, !!nc && /^[A-G]#?-?\d$/.test(nc.text));
    const l0 = D._ew_dev_locks(1, -1);
    await r.drive(E.setCell(nc, nc.v + 2, E.gesture())); await r.settle();
    ok("NOTE + 2: a NOTE lock on that step on the FM-1, the grid's label its note", D._ew_dev_locks(1, -1) === l0 + 1 && E.grid().tracks[1].lanes[0].steps[hs][10] === nc.v + 2);
    await r.drive(E.resetCell(E.stepBanks().flatMap((g) => g.cells).find((c) => c.id === PID.NOTE))); await r.settle();
    ok("its Remove lock: the lock off", D._ew_dev_locks(1, -1) === l0 && E.grid().tracks[1].lanes[0].steps[hs][10] === -1);
    E.release();
    const ks = [...Array(16).keys()].find((i) => D._ew_dev_trig(0, 0, i));
    E.holdStep(0, 0, ks, true);
    ok("a held drum step: no NOTE", !E.stepBanks().flatMap((g) => g.cells).some((c) => c.id === PID.NOTE));
    E.release();
  }
  // open: a row a punch-in with entries (firmware order), + ADD's rows; one start a step (the FM-1's rule) said
  await r.drive(E.sfxAdd(4, 7, 4)); await r.settle();
  eq("the open lane's rows: STUTTER, CRUSH, WASH (in the firmware's order)", E.fxRows(), [0, 4, 20]);
  n0 = r.sent.length;
  a = await r.drive(E.sfxAdd(9, 11, 4));
  ok(`a CRUSH where WASH starts: refused, the rule said (${E.notice.text})`, a.code === -1 && /Step 10 already starts WASH: one punch-in can start on a step \(they may overlap after it\)/.test(E.notice.text) && pokes(n0) === 0);
  await r.drive(E.sfxAdd(10, 11, 4)); await r.settle();
  ok("CRUSH from step 11 while WASH plays: they overlap", D._ew_dev_sfx(10, 0) === 5 && D._ew_dev_sfx(9, 0) === 21);
  const wasOpen = E.fxOpen;
  E.fxAddRow(27);
  eq("+ ADD: VOWEL gets a row (no entry yet), the lane opens", [E.fxRows(), E.fxOpen], [[0, 4, 20, 27], true]);
  if (E.fxOpen !== wasOpen) E.toggleFxOpen();
  ok("the triangle closes it again", E.fxOpen === wasOpen);
  // ½: LEN halved through LEN's path (steps past it kept), said the first time; one UNDO; 1 step: refused
  await r.drive(E.setLen(3, 32, E.gesture())); await r.settle();
  const on20 = r.dev.m._ew_dev_trig(3, 0, 20);
  await r.drive(E.halve(3)); await r.settle();
  ok(`½: track 4 32 -> 16, said with the steps kept (${E.notice.text})`, E.grid().tracks[3].len === 16 && /LEN 16 · steps 17-32 kept/.test(E.notice.text) && r.dev.m._ew_dev_trig(3, 0, 20) === on20);
  await r.drive(E.halve(3)); await r.settle();
  ok("½ again: 8, said shorter", E.grid().tracks[3].len === 8 && !/kept/.test(E.notice.text));
  await r.drive(E.undo()); await r.settle();
  ok("one UNDO: 16 again", E.grid().tracks[3].len === 16);
  await r.drive(E.setLen(3, 1, E.gesture())); await r.settle();
  a = await r.drive(E.halve(3));
  ok("½ at 1 step: refused", a.code === -1 && E.grid().tracks[3].len === 1);
  E.key({ code: "KeyH", shiftKey: true });
  ok("Shift + H is ½ (not a hold)", !E.hold);
  // ROLL is for melodic tracks: refused with a KIT selected; a KIT selected in ROLL: GRID, said
  await r.drive(E.select(0, 2));
  E.setView("roll");
  ok(`ROLL with a KIT selected: refused, said (${E.notice.text})`, E.view !== "roll" && /ROLL is for melodic tracks/.test(E.notice.text));
  await r.drive(E.select(1, 0)); E.setView("roll");
  ok("ROLL on a melodic track", E.view === "roll");
  await r.drive(E.select(0, 0));
  ok(`in ROLL, a KIT selected: back to GRID, said (${E.notice.text})`, E.view === "grid" && /is a KIT: back to GRID/.test(E.notice.text));
  // the FM-1's own lane edit reaches the view
  E.close();
  r.s.close(true);
}
{
  // ---- PUNCH: the pads live (ED_V_PUNCH), LATCH, the knobs while held, REC into the lane, let go when leaving
  const r = await up();
  const { E } = r, D = r.dev.m;
  E.setView("punch"); await r.run(300);
  ok("the pads on show: the pre-roll's wish on the FM-1", (D._ew_dev_arm() & 2) === 2);
  const t0 = r.t;
  await r.drive(E.punchPress(4));
  ok(`a pad held: CRUSH sounds on the FM-1 (answered in ${r.t - t0} ms of the stand-in's clock)`, D._ew_dev_keyon() === 1 << 4 && E.held.has(4) && E.pinSel === 4);
  await r.drive(E.punchRelease(4));
  ok("let go: off", D._ew_dev_keyon() === 0 && !E.held.size);
  await r.drive(E.punchPress(2));
  const c = E.pinCells(2)[0], g = E.gesture();
  E.setCell(c, c.lo + 5, g);
  await r.drive(E.setCell(c, c.lo + 10, g)); await r.settle();
  ok(`K1 ${c.label} turned while held: the project's value on the FM-1 (live there)`, D._ew_dev_pin(2, 0) === c.lo + 10 && E.pinCells(2)[0].v === c.lo + 10);
  await r.drive(E.punchRelease(2));
  E.setLatch(true);
  await r.drive(E.punchPress(11)); await r.drive(E.punchRelease(11));
  ok("LATCH: a click keeps PUMP on", D._ew_dev_keyon() === 1 << 11);
  await r.drive(E.punchPress(0));
  ok("LATCH: two at once", D._ew_dev_keyon() === ((1 << 11) | 1));
  await r.drive(E.punchPress(11));
  ok("LATCH: a click again lets it go", D._ew_dev_keyon() === 1);
  E.setLatch(false); await r.run(300);
  ok("LATCH off: what it kept on lets go", D._ew_dev_keyon() === 0 && !E.held.size);
  E.setLatch(true); await r.drive(E.punchPress(3));
  E.setView("grid"); await r.run(300);
  ok("leaving PUNCH lets everything go, the pre-roll's wish too", D._ew_dev_keyon() === 0 && (D._ew_dev_arm() & 2) === 0 && !E.held.size);
  E.setLatch(false);
  // REC on the FM-1 while it plays: a pad held is recorded into the lane, as a key held in the punch-in layer
  E.setView("punch");
  await r.drive(E.play()); await r.run(600);
  D._ew_dev_rec(1); await r.run(50);
  await r.drive(E.punchPress(6)); await r.run(400); await r.drive(E.punchRelease(6));
  await r.run(200); await r.settle();
  ok(`REC: CHOP held while playing went into the lane (${JSON.stringify(E.fxLane().entries.map((x) => [x.step, x.name, x.len]))})`, E.fxLane().entries.some((x) => x.id === 6 && x.len > 4));
  D._ew_dev_rec(0); await r.drive(E.play()); await r.settle();
  // the page gone (no KEEP for 5 s): the FM-1 lets go of what the editor held
  await r.drive(E.punchPress(1));
  ok("held", D._ew_dev_keyon() === 2);
  r.s.close(true);
  await r.run(5600);
  ok("the lease over: the FM-1 let go", D._ew_dev_keyon() === 0 && (D._ew_dev_arm() & 2) === 0);
  E.close();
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
