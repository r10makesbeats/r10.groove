// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor's session (firmware 0.5.0): the link to an FM-1 and the copy of its machine kept the same, and the
// events a view subscribes to. What a part of the editor's UI calls:
//   const s = createSession({ device, model });     // device: the site's device.js (or a stand-in); model: model.js
//   await s.connect()                -> s.state: { status, reason }  (status: "off" "connecting" "syncing" "ready"
//                                       "readonly"; readonly: reason "update" (no editor in the FM-1's firmware, or
//                                       another firmware's layout: UPDATE to 1.0.0 for named projects) or "nomidi")
//   s.on("state" | "changed" | "follow" | "notice" | "synced", cb) -> off()
//       changed  { regions }  the copy changed (an edit here, or the FM-1's own: a view reads the model again)
//       follow   the FM-1's selection, pattern, transport, each track's step, mutes and meters (telemetry, 10 a second)
//       notice   { text, code } an edit the FM-1 refused or held into range, MEMORY FULL ahead, a re-sync
//   s.model.tracks() / grid() / pages(t, s, step) / mixer() / patterns() / song() / locks(t, s, step)   the views
//   s.toggle(t, s, step, { vel, mark }), s.set(kind, id, t, s, step, v, { mark }), s.param(t, s, pid, step, v),
//   s.step(t, s, step, field, v), s.note(t, step, k, note), s.unlock(t, s, step, pid), s.unlockRange(t, s, step, pid),
//   s.move(t, from, to), s.addNote(t, step, note), s.double(t),
//   s.sfxSet(from, to, id, len), s.sfxDel(step), s.sfxValue(step, k, raw), s.pinValue(id, k, raw), s.pinTarget(v),
//   s.punch(id, on) (a live punch-in: ahead of the edits waiting, any generation), s.punchArm(on),
//   s.verb(V.*, args), s.select(t, s), s.pick(p), s.play(on), s.bpm(v), s.mute(word, bit), s.undo()
//                                    -> Promise<{ code, text }> once the FM-1 answered (code A.*; -1 no answer)
//   s.close()
// An edit changes the copy at once (the view shows it), then goes as POKE / LOCKS / VERB frames; the FM-1's own
// bytes follow by its change scan. A POKE's bytes stay laid over what arrives until its ACK (no flicker back). A
// refusal, a stale generation or a CHECK that finds the copy apart from the FM-1: the regions are pulled again.
import * as P from "./protocol.js";

const KEEP_MS = 2000, HELLO_MS = 1500, CHECK_MS = 3000, TEL_HZ = 10;

export function createSession({ device, model, timers = {}, check = CHECK_MS, telemetryHz = TEL_HZ } = {}) {
  const now = timers.now || (() => performance.now());
  const setT = timers.set || ((f, ms) => setTimeout(f, ms)), clearT = timers.clear || ((t) => clearTimeout(t));
  const subs = new Map();
  const st = { status: "off", reason: "", gen: 0, pat: 0, fp: null, text: "", synced: false, bankOk: false, bankTries: 0,
               follow: null, lastBankGen: -1, pullsAt: 0 };
  const overlay = [];                 // POKEs sent, not yet answered: [{ r, off, bytes }]
  let off = null, offChange = null, keepT = null, checkT = null, helloT = null, changedT = null, link = null, helloWait = null;

  const emit = (type, v) => { for (const cb of [...(subs.get(type) || [])]) { try { cb(v); } catch (e) { console.error(e); } } };
  const setState = (status, reason = "") => { st.status = status; st.reason = reason; emit("state", { status, reason, text: st.text }); };
  const changed = (regions) => {          // (a burst of DATA: one event a few ms after)
    if (changedT !== null) return;
    changedT = setT(() => { changedT = null; emit("changed", { regions }); }, 15);
  };
  const send = (b) => (link ? link.put(b) : null);   // (closed meanwhile: an answer that came late sends nothing)

  function onData(d) {
    if (d.r > P.R_BANK) return;
    if (d.r !== P.R_BANK) st.awaitData = false;
    model.write(d.r, d.off, d.bytes);
    for (const o of overlay)          // (an edit on its way: the FM-1 has not got it yet)
      if (o.r === d.r && o.off < d.off + d.bytes.length && d.off < o.off + o.bytes.length) model.write(o.r, o.off, o.bytes);
    if (d.r !== P.R_BANK && d.pat !== st.pat) model.sync(d.pat);
    follow(d.gen, d.pat);
    if (st.synced) changed([d.r]);
  }
  function follow(gen, pat) {
    if (gen !== st.gen && st.synced) st.synced = false;   // (another pattern or its sounds: the copy catches up, SYNC
                                                           // says when; no edit is made on a copy half one, half other)
    st.gen = gen; st.pat = pat;
  }
  function pullAll() {
    st.synced = false;
    st.awaitData = true;              // (a SYNC from before the pull is not the pull's: its DATA comes first)
    if (st.status === "ready") setState("syncing");
    send(P.pull(P.R_HEAD)); send(P.pull(P.R_PAT));
    pullBank();
  }
  function pullBank() { st.bankOk = false; st.lastBankGen = st.gen; send(P.pull(P.R_BANK)); }

  function feed(msg) {
    const f = P.parse(msg);
    if (!f) return;
    if (f.kind === "hello" && helloWait) { helloWait(f); return; }
    if (f.kind === "telemetry") {
      if (!f.ed) return;
      st.follow = f;
      emit("follow", f);
      return;
    }
    if (st.status !== "syncing" && st.status !== "ready") return;
    if (f.kind === "data") onData(f);
    else if (f.kind === "ack") { follow(f.gen, f.pat); link.ack(f); }
    else if (f.kind === "sync") {
      follow(f.gen, f.pat);
      model.sync(f.pat);
      if (!overlay.length && !st.awaitData) {
        const first = !st.synced;
        st.synced = true;
        if (st.status === "syncing") setState("ready");
        if (first) emit("synced", { gen: f.gen, pat: f.pat });
        if (st.lastBankGen !== f.gen && st.bankOk) pullBank();   // (another pattern took over: the bank was written)
      }
      changed([P.R_HEAD, P.R_PAT]);
    } else if (f.kind === "bankend") {
      if (model.hash(P.R_BANK, f.used) === f.hash) { st.bankOk = true; st.bankTries = 0; st.lastBankGen = f.gen; changed([P.R_BANK]); }
      else if (++st.bankTries < 4) pullBank();   // (a commit came in the middle: again)
    } else if (f.kind === "check") onCheck(f);
  }
  function onCheck(c) {
    if (overlay.length || link.pending || !st.synced) return;
    if (model.hash(P.R_HEAD) !== c.hash[0] || model.hash(P.R_PAT) !== c.hash[1]) {
      emit("notice", { text: "The copy was out of step with the FM-1: reading it again.", code: -2 });
      pullAll();
    } else if (st.bankOk && (model.bankUsed() !== c.used || model.hash(P.R_BANK, c.used) !== c.hash[2])) {
      pullBank();
    }
  }
  function timersOn() {
    const tick = () => {
      keepT = setT(tick, KEEP_MS);
      send(P.keep());
      if (telemetryHz) send(P.telemetry(telemetryHz));
    };
    tick();
    const chk = () => { checkT = setT(chk, check); if (check && st.synced && !overlay.length && !link.pending) send(P.check()); };
    if (check) checkT = setT(chk, check);
  }
  function timersOff() {
    for (const t of [keepT, checkT, helloT, changedT]) if (t !== null) clearT(t);
    keepT = checkT = helloT = changedT = null;
  }

  async function hello() {
    for (let k = 0; k < 2; k++) {
      const got = await new Promise((resolve) => {
        helloWait = (f) => { clearT(helloT); helloWait = null; resolve(f); };
        helloT = setT(() => { helloWait = null; resolve(null); }, HELLO_MS);
        send(P.hello());
      });
      if (got) return got;
    }
    return null;
  }

  // an edit made on the copy ({ code, frames }) out to the FM-1: its answer
  // (make: the edit on the copy, called only when the copy is the FM-1's: never on one half one pattern, half another)
  async function go(make, label = "") {
    if (st.status !== "ready" || !st.synced) {
      const text = st.status === "ready" || st.status === "syncing" ? "The FM-1 changed; the editor is catching up. Try again in a moment."
        : "Not linked to an FM-1 that the editor can edit.";
      return { code: -1, text };
    }
    const at = { gen: st.gen, pat: st.pat }, res = make();
    if (res.code < 0) {
      const code = -res.code, text = P.A_TEXT[code] || "Not done.";
      emit("notice", { text, code, label });
      return { code, text };
    }
    changed([P.R_HEAD, P.R_PAT]);
    if (model.fits && res.frames.some((f) => f[5] !== P.VERB) && model.fits() === 0)
      emit("notice", { text: "MEMORY FULL ahead: this pattern no longer fits the bank. It plays on; the FM-1 says so when it saves or changes pattern.", code: P.A.MEMORY_FULL });
    let worst = { code: P.A.OK };
    for (const f of res.frames) {
      let ov = null;
      if (f[5] === P.POKE) {          // (laid over what arrives until the FM-1 has it)
        const b = f.subarray(10, f.length - 1), r = b[0], o = P.get21(b, 1), bytes = unpack(b.subarray(4));
        if (bytes) { ov = { r, off: o, bytes }; overlay.push(ov); }
      }
      const a = await link.put(f, at);
      if (ov) overlay.splice(overlay.indexOf(ov), 1);
      if (a.code !== P.A.OK) {
        worst = a;
        if (a.code === P.A.CLAMPED) continue;    // (done; the FM-1 sends what it wrote)
        if (ov && a.code !== -1) send(P.pull(ov.r, ov.off, ov.bytes.length));   // (its bytes back as the FM-1 has them)
        else pullAll();
        break;
      }
    }
    const text = worst.code === -1 ? "The FM-1 did not answer. Check the cable." : P.A_TEXT[worst.code] || "";
    if (worst.code !== P.A.OK) emit("notice", { text, code: worst.code, label });
    return { code: worst.code, text };
  }
  // a live frame (a punch-in pressed or let go): no copy to keep, any generation, ahead of the edits waiting
  async function live(args) {
    if (st.status !== "ready" && st.status !== "syncing") return { code: -1, text: "Not linked to an FM-1 that the editor can edit." };
    const res = model.verb(P.V.PUNCH, args);
    if (res.code < 0) return { code: -res.code, text: P.A_TEXT[-res.code] || "Not done." };
    let a = { code: P.A.OK };
    for (const f of res.frames) a = await link.put(f, null, true);
    return { code: a.code, text: a.code === -1 ? "The FM-1 did not answer. Check the cable." : P.A_TEXT[a.code] || "" };
  }
  const unpack = (b) => {
    const out = [];
    for (let i = 0; i < b.length;) {
      const top = b[i++], n = Math.min(7, b.length - i);
      if (!n) return null;
      for (let j = 0; j < n; j++) out.push((b[i + j] & 0x7F) | (((top >> j) & 1) << 7));
      i += n;
    }
    return Uint8Array.from(out);
  };

  const api = {
    model, P,
    get state() { return { status: st.status, reason: st.reason, text: st.text, gen: st.gen, pat: st.pat, synced: st.synced, bankOk: st.bankOk }; },
    get follow() { return st.follow; },
    get pending() { return link ? link.pending : 0; },
    on(type, cb) { if (!subs.has(type)) subs.set(type, new Set()); subs.get(type).add(cb); return () => subs.get(type).delete(cb); },
    feed,
    async connect() {
      if (!device || !device.connected) { setState("off", "nodevice"); return api.state; }
      api.close(true);
      link = P.createLink({ send: (b) => device.send(b), timers, state: () => ({ gen: st.gen, pat: st.pat }) });
      off = device.onSysex(feed);
      if (device.onChange)            // (the cable out, the FM-1 off: the session ends; connect() again when it is back)
        offChange = device.onChange(() => { if (!device.connected && st.status !== "off") api.close(); });
      setState("connecting");
      const h = await hello();
      if (!h) { st.text = ""; setState("readonly", "update"); return api.state; }
      st.fp = h.fp; st.text = h.text;
      const mine = model.fingerprint();
      if (h.fp.length < P.FP_CMP || mine.subarray(0, P.FP_CMP).some((b, i) => b !== h.fp[i])) { setState("readonly", "update"); return api.state; }
      setState("syncing");
      pullAll();
      timersOn();
      return api.state;
    },
    close(quiet) {
      timersOff();
      if (off) { off(); off = null; }
      if (offChange) { offChange(); offChange = null; }
      if (link) { link.close(); link = null; }
      overlay.length = 0;
      if (helloWait) { const w = helloWait; helloWait = null; w(null); }
      st.synced = false;
      if (!quiet) setState("off");
    },
    resync() { if (link) pullAll(); },
    // ---- edits
    toggle: (t, s, step, { vel = 100, mark = 1 } = {}) => go(() => model.toggle(t, s, step, vel, mark), "step"),
    set: (kind, id, t, s, step, v, { mark = 0 } = {}) => go(() => model.set(kind, id, t, s, step, v, mark), "value"),
    applySound: (t, engine, values) => go(() => model.applySound(t, engine, values), "sound"),
    param: (t, s, pid, step, v, { mark = 0 } = {}) => go(() => model.param(t, s, pid, step, v, mark), "value"),
    step: (t, s, step, field, v, { mark = 0 } = {}) => go(() => model.step(t, s, step, field, v, mark), "step"),
    note: (t, step, k, note, { mark = 0 } = {}) => go(() => model.note(t, step, k, note, mark), "note"),
    unlock: (t, s, step, pid, { mark = 1 } = {}) => go(() => model.unlock(t, s, step, pid, mark), "lock"),
    unlockRange: (t, s, step, pid, { mark = 1 } = {}) => go(() => model.unlockRange(t, s, step, pid, mark), "lock"),
    move: (t, from, to, { mark = 0 } = {}) => go(() => model.move(t, from, to, mark), "step"),
    addNote: (t, step, note, { mark = 0 } = {}) => go(() => model.addNote(t, step, note, mark), "note"),
    double: (t, { mark = 1 } = {}) => go(() => model.double(t, mark), "step"),
    verb: (v, args = []) => go(() => model.verb(v, args), "verb"),
    select: (t, s = 0) => go(() => model.verb(P.V.SELECT, [t, s]), "select"),
    pick: (p) => go(() => model.verb(P.V.PICK, [p]), "pattern"),
    play: (on) => go(() => model.verb(P.V.PLAY, [on ? 1 : 0]), "transport"),
    bpm: (v) => go(() => model.verb(P.V.BPM, [v & 127, v >> 7]), "tempo"),
    mute: (word, bit) => go(() => model.verb(P.V.MUTE, [word, bit]), "mute"),
    undo: () => go(() => model.verb(P.V.UNDO, []), "undo"),
    sfxSet: (from, to, id, len, { mark = 1 } = {}) => go(() => model.sfxSet(from, to, id, len, mark), "fx"),
    sfxDel: (step, { mark = 1 } = {}) => go(() => model.sfxDel(step, mark), "fx"),
    sfxValue: (step, k, raw, { mark = 0 } = {}) => go(() => model.sfxValue(step, k, raw, mark), "fx"),
    pinValue: (id, k, raw, { mark = 0 } = {}) => go(() => model.pinValue(id, k, raw, mark), "fx"),
    pinTarget: (v, { mark = 1 } = {}) => go(() => model.pinTarget(v, mark), "fx"),
    punch: (id, on) => (link ? live([id, on ? 1 : 0]) : Promise.resolve({ code: -1, text: "" })),
    punchArm: (on) => (link ? live([P.PUNCH_ARM, on ? 1 : 0]) : Promise.resolve({ code: -1, text: "" })),
  };
  return api;
}
