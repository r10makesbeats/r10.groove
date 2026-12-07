// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor (0.5.0) end to end without a browser or an FM-1: the site's session (web/site/editor/session.js,
// protocol.js, model.js) against a stand-in FM-1 built from the same WebAssembly (tools/edit_wasm.c's device role: the
// firmware's core/edit.c on a machine that plays), over a link of this file's own with its own clock. Connect, pull,
// edits of each kind landing on the device, the device's own edits arriving, a lost ACK, a stale edit, a copy out of
// step found by CHECK and pulled again, older firmware and another layout read-only, the telemetry followed, the
// pacing; and the screen's bank titles (app/src/ui/screen.c) against the editor's copy of them.
//   tests/web/editor/test_editor.sh       (builds the module into build/edit_test, then runs this)
//   node tests/web/editor/test_editor.mjs build/edit_test
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { Model, NV, SV, TV, PID } from "../../../web/site/editor/model.js";
import { createSession } from "../../../web/site/editor/session.js";
import * as P from "../../../web/site/editor/protocol.js";

const dir = resolve(process.argv[2] || "build/edit_test");
const createEditor = (await import(pathToFileURL(resolve(dir, "edit.js")).href)).default;

let checks = 0, fails = 0;
function eq(name, got, want) {
  checks++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { fails++; console.log(`FAIL ${name}\n  got  ${g.slice(0, 300)}\n  want ${w.slice(0, 300)}`); }
}
const ok = (name, v) => eq(name, !!v, true);
const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

// ---- a stand-in FM-1 and a clock: timers run in order as the time is moved on; the FM-1 runs a millisecond at a time
async function rig({ tamper = null, mute = false, dropAck = 0, demo = true } = {}) {
  let t = 0, id = 0;
  const timers = new Map(), sent = [], toHost = [];
  const dev = new Model(await createEditor(), 1);
  if (demo) dev.m._ew_dev_demo();
  let telHz = 0, telAt = 0, drops = dropAck;
  const cbs = new Set();
  const device = {
    connected: true,
    send(b) {
      sent.push({ t, b: Uint8Array.from(b) });
      if (b[4] === 0x01) { telHz = b[5]; telAt = t; return; }   // (telemetry: the stand-in answers it below)
      if (!mute) dev.devIn(Uint8Array.from(b));
    },
    onSysex(cb) { cbs.add(cb); return () => cbs.delete(cb); },
  };
  const timersApi = { now: () => t, set: (f, ms) => { timers.set(++id, { at: t + Math.max(0, ms), f }); return id; }, clear: (i) => timers.delete(i) };
  const model = new Model(await createEditor(), 0);
  const s = createSession({ device, model, timers: timersApi });
  const events = { changed: 0, notice: [], follow: null, state: [] };
  s.on("changed", () => events.changed++);
  s.on("notice", (n) => events.notice.push(n));
  s.on("follow", (f) => { events.follow = f; });
  s.on("state", (x) => events.state.push(x.status));
  const deliver = (f) => {
    if (f[4] === 0x08 && f[5] === P.ACK && drops > 0) { drops--; return; }   // (an ACK lost on the way)
    if (f[4] === 0x08 && f[5] === P.HELLO && tamper) f = tamper(f);
    toHost.push(f);
    for (const cb of [...cbs]) cb(f);
  };
  const run = async (ms) => {
    for (let k = 0; k < ms; k++) {
      for (;;) {
        let next = null;
        for (const [i, x] of timers) if (x.at <= t && (!next || x.at < next[1].at)) next = [i, x];
        if (!next) break;
        timers.delete(next[0]); next[1].f();
        await null;
      }
      for (const f of dev.devRun(1)) deliver(f);
      if (telHz && t - telAt < 5000 && t % Math.round(1000 / telHz) === 0) deliver(dev.devTel());
      t++;
      await new Promise((r) => setImmediate(r));
    }
  };
  const settle = async (ms = 1500) => {
    for (let k = 0; k < ms / 50; k++) { await run(50); if (s.state.synced && !s.pending) { await run(60); if (!s.pending) break; } }
  };
  const synced = () => same(model.read(0), dev.read(0)) && same(model.read(1), dev.read(1));
  // an edit's promise, the clock run until it is answered
  const drive = async (p, ms = 3000) => {
    let done = false, v;
    p.then((x) => { done = true; v = x; });
    for (let k = 0; k < ms && !done; k += 5) await run(5);
    return done ? v : { code: "pending" };
  };
  return { s, dev, model, run, settle, drive, sent, toHost, events, synced, get t() { return t; } };
}

// ---- 1. connect: the fingerprint matches, both regions and the bank pulled, the copy the device's byte for byte
{
  const r = await rig();
  const p = r.s.connect();
  await r.run(20);
  await p;
  let tReady = -1, tBank = -1;
  for (let k = 0; k < 3000 && (tReady < 0 || tBank < 0); k += 5) {
    await r.run(5);
    if (tReady < 0 && r.s.state.synced) tReady = r.t;
    if (tBank < 0 && r.s.state.bankOk) tBank = r.t;
  }
  await r.settle(2500);
  eq("connected: ready", r.s.state.status, "ready");
  console.log(`  editor: connect to a copy of HEAD + PAT ${tReady} ms, the bank (${r.dev.bankUsed()} B) ${tBank} ms, on a link of 48 B a ms`);
  ok("the copy is the device's (HEAD, PAT)", r.synced());
  ok("the bank too", r.s.state.bankOk && same(r.model.read(2, 0, r.dev.bankUsed()), r.dev.read(2, 0, r.dev.bankUsed())));
  const t = r.model.tracks(), g = r.model.grid();
  eq("12 tracks, track 1 a KIT of 11", [t.length, t[0].name, t[0].sounds.length], [12, "KIT", 11]);
  eq("the demo's kick on the grid", g.tracks[0].lanes[0].trig.slice(0, 16), "1000000010100000".replace(/./g, (c, i) => (r.dev.m._ew_dev_trig(0, 0, i) ? "1" : "0")));
  const pg = r.model.pages(1, 0, -1);
  eq("a BASS track's pages", pg.pages.map((x) => x.name), ["SOUND", "ENV", "LFO", "FX", "ARP", "EDIT", "GLOBAL"]);
  ok("its first knob is STYLE, a list", pg.pages[0].banks[0].cells[0].label === "STYLE" && pg.pages[0].banks[0].cells[0].list.length === 3);
  const kp = r.model.pages(0, 0, -1);
  eq("a KIT's SOUND banks", kp.pages[0].banks.map((b) => b.title), ["DRUM 1-4", "DRUM 5-8", "MIX", "KIT"]);
  const model = kp.pages[0].banks[3].cells[0];
  ok("MODEL lists every drum model, grouped", model.label === "MODEL" && model.list.length > 50 && model.list[0][2] === "CLASSIC");
  const sent0 = r.sent.length;

  // ---- 2. edits: a step, a value, a lock, an engine; each lands on the device once, and the copy stays the device's
  const t0 = r.t;
  let a = await r.drive(r.s.toggle(3, 0, 5, { vel: 110 }));
  console.log(`  editor: an edit's round trip (POKE to ACK) ${r.t - t0} ms (the clock in steps of 5)`);
  eq("a step: OK", a.code, P.A.OK);
  ok("on the device", r.dev.m._ew_dev_trig(3, 0, 5));
  a = await r.drive(r.s.param(1, 0, PID.VOL, -1, 64));
  eq("a base value", [a.code, r.dev.m._ew_dev_base(1, 0, PID.VOL)], [P.A.OK, 64]);
  const nl = r.dev.m._ew_dev_nlock();
  a = await r.drive(r.s.param(1, 0, PID.VOL, 6, 33, { mark: 1 }));
  eq("a lock on a step without a trig: the lock and the trig", [a.code, r.dev.m._ew_dev_nlock(), r.dev.m._ew_dev_trig(1, 0, 6)], [P.A.OK, nl + 1, 1]);
  a = await r.drive(r.s.set(NV.TRACK, TV.ENGINE, 3, 0, -1, 16));
  eq("an engine (a verb): PIANO", [a.code, r.dev.m._ew_dev_engine(3)], [P.A.OK, 16]);
  a = await r.drive(r.s.set(NV.STEP, SV.PROB, 3, 0, 5, 40));
  eq("a step's PROB", a.code, P.A.OK);
  a = await r.drive(r.s.note(3, 5, 1, 64));
  eq("a second note on it", a.code, P.A.OK);
  await r.settle();
  ok("after the edits the copy is the device's", r.synced());
  const echo = r.toHost.filter((f) => f[5] === P.DATA).length;
  a = await r.drive(r.s.toggle(4, 0, 9));
  await r.run(300);
  eq("no echo of a POKE back to the one who made it", r.toHost.filter((f) => f[5] === P.DATA).length - echo, 0);
  ok("frames never closer than 30 ms", r.sent.slice(sent0).every((x, i, all) => !i || x.t - all[i - 1].t >= P.GAP_MS));

  // ---- 3. the device's own edit arrives (a step on the panel, a knob)
  const ch = r.events.changed;
  r.dev.m._ew_dev_toggle(2, 7);
  r.dev.m._ew_dev_param(5, PID.VOL, 20);
  await r.run(200);
  ok("the panel's step and knob reach the copy", r.model.grid().tracks[2].lanes[0].trig[7] === "1"
     && r.model.mixer()[5].rows[0].v === 20 && r.events.changed > ch && r.synced());

  // ---- 4. the selection, linked: SELECT moves the FM-1's; its telemetry brings it back
  a = await r.drive(r.s.select(4, 0));
  await r.run(300);
  eq("SELECT, followed by telemetry", [a.code, r.dev.m._ew_dev_track(), r.events.follow?.ed?.track], [P.A.OK, 4, 4]);
  ok("the telemetry: version 5, its block", r.events.follow.version === 5 && r.events.follow.ed.steps.length === 12);

  // ---- 5. a lost ACK: the frame again with its seq, done once
  r.s.close(true);
}
{
  const r = await rig({ dropAck: 1 });
  const p = r.s.connect();
  await r.run(20); await p; await r.settle(2500);
  const was = r.dev.m._ew_dev_trig(6, 0, 3);
  const a = await r.drive(r.s.toggle(6, 0, 3));
  eq("a lost ACK: answered on the second try, toggled once", [a.code, r.dev.m._ew_dev_trig(6, 0, 3)], [P.A.OK, was ? 0 : 1]);
  // ---- 6. a stale edit: the device moved to another pattern meanwhile
  r.dev.devIn(P.frame(P.VERB, [99, 0, 0, 0, P.V.PICK, 3]));   // (as the panel's PRESETS: verbs need no gen)
  const b = await r.drive(r.s.toggle(6, 0, 4));
  eq("an edit against the pattern that was: STALE", b.code, P.A.STALE);
  ok("said", r.events.notice.some((n) => n.code === P.A.STALE));
  await r.settle(3000);
  ok("and the copy follows the device to A4", r.model.grid().name === "A4" && r.synced());
  // ---- 7. a copy out of step: CHECK finds it, the regions are pulled again
  r.model.write(1, 4000, Uint8Array.of(9, 9, 9, 9));
  await r.run(3500);
  await r.settle(3000);
  ok("a CHECK found the difference and the copy is the device's again", r.synced() && r.events.notice.some((n) => n.code === -2));
  // ---- 8. a project loaded on the device: a new generation, the copy follows
  r.dev.m._ew_dev_load();
  await r.settle(3000);
  ok("a load on the device: followed", r.synced() && r.model.grid().tracks[0].lanes[0].trig.indexOf("1") < 0);
  r.s.close(true);
}
{
  // ---- 9. firmware without the editor (nothing answers 08): read-only, UPDATE
  const r = await rig({ mute: true });
  const p = r.s.connect();
  await r.run(4000);
  eq("older firmware: read-only", [(await p).status, r.s.state.reason], ["readonly", "update"]);
  const a = await r.drive(r.s.toggle(0, 0, 0));
  eq("no edit goes out", a.code, -1);
}
{
  // ---- 10. another layout (a fingerprint byte apart): read-only, nothing pulled
  const r = await rig({ tamper: (f) => { const g = Uint8Array.from(f); g[6 + 3] ^= 1; return g; } });
  const p = r.s.connect();
  await r.run(200);
  eq("another firmware's layout: read-only", [(await p).status, r.s.state.reason], ["readonly", "update"]);
  ok("and nothing was pulled", !r.sent.some((x) => x.b[5] === P.PULL));
}
{
  // ---- 11. a refusal predicted on the copy: LOCKS FULL never leaves the browser
  const r = await rig();
  const p = r.s.connect();
  await r.run(20); await p; await r.settle(2500);
  let a;
  const pids = [PID.VOL, PID.PAN, PID.SEND_A, PID.SEND_B, 16, 17, 18];
  for (let k = 0; k < 64 * pids.length && (!a || a.code === P.A.OK); k++)
    a = await r.drive(r.s.param(1, 0, pids[k >> 6], k & 63, 10));
  eq("the pool fills: LOCKS FULL at 384", [a.code, r.model.nlock()], [P.A.LOCKS_FULL, 384]);
  await r.settle();
  const sent1 = r.sent.filter((x) => x.b[4] === 0x08 && x.b[5] !== P.KEEP && x.b[5] !== P.CHECK).length;
  a = await r.drive(r.s.param(2, 0, PID.VOL, 0, 10));
  eq("one more: LOCKS FULL, refused here, nothing sent", [a.code, r.model.nlock(),
     r.sent.filter((x) => x.b[4] === 0x08 && x.b[5] !== P.KEEP && x.b[5] !== P.CHECK).length - sent1], [P.A.LOCKS_FULL, 384, 0]);
  await r.settle();
  eq("the device holds the 384", r.dev.m._ew_dev_nlock(), 384);
  r.s.close(true);
}

// ---- 12. the bank titles: the editor's copy of the screen's (app/src/ui/screen.c GRV_BANKS, GRV_KIT_BANKS)
{
  const scr = readFileSync(new URL("../../../app/src/ui/screen.c", import.meta.url), "utf8");
  const ed = readFileSync(new URL("../../../tools/edit_wasm.c", import.meta.url), "utf8");
  const grab = (src, name) => { const m = new RegExp(name + "\\[[^\\]]*\\](?:\\[[^\\]]*\\])? = \\{([\\s\\S]*?)\\};").exec(src); return m ? m[1].match(/"[^"]*"/g) : null; };
  eq("bank titles as the screen's", grab(ed, "BANKS"), grab(scr, "GRV_BANKS"));
  eq("a KIT's bank titles as the screen's", grab(ed, "KIT_BANKS"), grab(scr, "GRV_KIT_BANKS"));
}

console.log(`editor: ${checks} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
