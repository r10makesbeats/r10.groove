// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor tests' stand-in FM-1 (tools/edit_wasm.c's device role) and the clock they share: tests/web/editor/
// test_editor.mjs (the session) and test_ui.mjs (the editor's UI core).
//   const r = await rig(createEditor, { tamper, mute, dropAck, demo, ui })
import { Model } from "../../../web/site/editor/model.js";
import { createSession } from "../../../web/site/editor/session.js";
import * as P from "../../../web/site/editor/protocol.js";

const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);
// ---- a stand-in FM-1 and a clock: timers run in order as the time is moved on; the FM-1 runs a millisecond at a time
export async function rig(createEditor, { tamper = null, mute = false, dropAck = 0, demo = true } = {}) {
  let t = 0, id = 0;
  const timers = new Map(), sent = [], toHost = [];
  const dev = new Model(await createEditor(), 1);
  if (demo) dev.m._ew_dev_demo();
  let telHz = 0, telAt = 0, drops = dropAck;
  const cbs = new Set(), chg = new Set();
  let sess = 1;
  const device = {
    connected: true,
    send(b) {
      sent.push({ t, b: Uint8Array.from(b) });
      if (b[4] === 0x01) { telHz = b[5]; telAt = t; return; }   // (telemetry: the stand-in answers it below)
      if (!mute) dev.devIn(Uint8Array.from(b));
    },
    onSysex(cb) { cbs.add(cb); return () => cbs.delete(cb); },
    onChange(cb) { chg.add(cb); return () => chg.delete(cb); },
    // (the cable out and in again: a reconnect)
    unplug() { this.connected = false; for (const cb of [...chg]) cb(this); },
    plug() { this.connected = true; dev.m._ew_dev_session(++sess); for (const cb of [...chg]) cb(this); },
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
  return { s, dev, model, device, timers: timersApi, run, settle, drive, sent, toHost, events, synced, get t() { return t; } };
}

