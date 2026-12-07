// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor's UI core (firmware 0.5.0): what the REMOTE pad's editor shows and does, without the DOM. It sits on
// the session (session.js) and its copy of the machine (model.js), and gives the views their data already laid out:
// which bank goes where (the selected track's pages, the song's settings, the master and the two returns), the
// selection linked both ways with the FM-1, a held step and its locks, gestures (a drag is one UNDO), values typed
// as the knob shows them, the keyboard. editor.js draws it; tests/web/editor/test_ui.mjs drives it in Node.
//   const E = createEditor({ session });
//   E.on("render", (what) => ...)      what: "all" | "follow" | "notice" | "status"
//   E.view, E.sel {t, s}, E.hold {t, s, step} | null, E.cursor {t, s, step}, E.status, E.notice
//   E.grid() / tracks() / mixer() / patterns() / song() / trackPages() / stepBanks() / songBanks() / masterBanks()
//   / returnBanks() / transport() / sig()                                     the views' data
//   E.select(t, s), E.setView(v), E.toggle(t, s, step), E.gesture(), E.setCell(cell, v, g), E.resetCell(cell),
//   E.typeCell(cell, text), E.stepField(t, s, step, field, v, g), E.holdStep(t, s, step), E.release(),
//   E.mute(t, s), E.solo(t, s), E.pick(p), E.play(), E.undo(), E.setNote(t, step, k, note, g), E.chain(on, pats),
//   E.key(ev) -> true when the key was the editor's
import { NV, SV, TV, PID, PAGE } from "./model.js";

export const VIEWS = ["grid", "pages", "mixer", "patterns", "panel"];
export const VIEW_KEYS = { KeyG: "grid", KeyP: "pages", KeyX: "mixer", KeyT: "patterns", KeyD: "panel" };
// the device's colours (app/src/ui/theme.h: CANDY-32 SMOKE): each page its own, each track one of the four voices
export const C = { GLOW: "#b8ff38", V2: "#7bd6ff", V3: "#b58cff", V4: "#4aa5a5", LEMON: "#ffde42", TAN: "#b58c52",
  SKY: "#94b5de", HOT: "#ff7030", TEXT: "#e8ecec", MUTED: "#a0a8ae", DIM: "#6e767c", LAMP: "#ff5070" };
export const PAGE_COLOUR = { SOUND: C.GLOW, ENV: C.V2, LFO: C.V3, FX: C.V4, GLOBAL: C.LEMON, EDIT: C.TAN, ARP: C.SKY,
  TRACK: C.LEMON, SONG: C.LEMON, MASTER: C.LEMON, MIX: C.LEMON };
export const trackColour = (t) => [C.GLOW, C.V2, C.V3, C.V4][t & 3];
// the mutes' words (app/src/seq/seq.h SM_*): the tracks' mutes and solos, each kit slot's sounds' mutes and solos
export const SM = { MUTE: 0, SOLO: 1, KMUTE: 2, KSOLO: 4 };
const KIT_LANE0 = 12, KIT_SOUNDS = 11;

const NOTE_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
export const noteName = (n) => (n >= 0 && n <= 127 ? `${NOTE_NAMES[n % 12]}${Math.floor(n / 12) - 1}` : "--");
// a value as typed or shown -> a number: "2.5k" 2500, "235ms" 235, "1.2s" 1200, "L20" -20, "R5" 5, "C" (pan) 0,
// "+20" 20, "45%" 45, "C2" a note (36), "x3" 3; null when it is none of those
export function parseValue(text) {
  const t = String(text).trim().toUpperCase().replace(/\s+/g, "");
  if (!t) return null;
  if (t === "C") return 0;
  let m = /^([A-G])(#|B)?(-?\d)$/.exec(t);
  if (m && !/^\d/.test(t)) return (+m[3] + 1) * 12 + NOTE_NAMES.indexOf(m[1]) + (m[2] === "#" ? 1 : m[2] === "B" ? -1 : 0);
  m = /^([LR])(\d+(?:\.\d+)?)$/.exec(t);
  if (m) return (m[1] === "L" ? -1 : 1) * +m[2];
  m = /^X?([+-]?\d*\.?\d+)(MS|S|K|HZ|KHZ|%|ST|DB)?X?$/.exec(t);
  if (!m) return null;
  const v = +m[1];
  return m[2] === "S" ? v * 1000 : m[2] === "K" || m[2] === "KHZ" ? v * 1000 : v;
}
// a telemetry peak (dB below full scale, 127 silent) -> 0..1 on a 48 dB meter
export const meterOf = (db) => (db == null || db >= 127 ? 0 : Math.max(0, 1 - db / 48));

const cellKey = (c, t, s, step) => `${c.k}:${c.id}:${t}:${s}:${step}`;
const lockable = (c) => c.k === NV.PARAM && !c.nolock;

export function createEditor({ session, timers = {}, noticeMs = 4000 } = {}) {
  const setT = timers.set || ((f, ms) => setTimeout(f, ms)), clearT = timers.clear || ((t) => clearTimeout(t));
  const m = session.model;
  const subs = new Set();
  const E = {
    view: "grid", sel: { t: 0, s: 0 }, hold: null, cursor: { t: 0, s: 0, step: 0 }, status: "off", notice: null,
    dockPage: "SOUND", closed: new Set(), follow: null,
  };
  let cache = {}, noticeT = null, noticesSeen = 0, devSel = null, devPage = -1;
  const emit = (what) => { for (const cb of [...subs]) { try { cb(what); } catch (e) { console.error(e); } } };
  const ready = () => session.state.status === "ready" && session.state.synced;
  const memo = (k, f) => (k in cache ? cache[k] : (cache[k] = f()));
  const fresh = () => { cache = {}; };

  // ---------------------------------------------------------------- the session's events
  const offs = [
    session.on("state", (x) => {
      E.status = x.status === "readonly" ? "update" : x.status;
      fresh();
      emit("status");
    }),
    session.on("synced", () => { fresh(); fitSel(); emit("all"); }),
    session.on("changed", () => { fresh(); fitSel(); emit("all"); }),
    session.on("notice", (n) => { noticesSeen++; say(n.text); }),
    session.on("follow", (f) => onFollow(f)),
  ];
  function say(text) {
    if (!text) return;
    E.notice = { text };
    if (noticeT !== null) clearT(noticeT);
    noticeT = setT(() => { noticeT = null; E.notice = null; emit("notice"); }, noticeMs);
    emit("notice");
  }
  function onFollow(f) {
    E.follow = f;
    const ed = f.ed;
    if (ed) {
      // the FM-1's own selection moved (its panel): the editor follows; the editor's own SELECT comes back as the same
      const d = `${ed.track}:${ed.sound}`;
      if (d !== devSel && (ed.track !== E.sel.t || ed.sound !== E.sel.s)) {
        setSel(ed.track, ed.sound);
        devSel = d;
        fresh();
        emit("all");
        return;
      }
      devSel = d;
      if (ed.page !== devPage) {
        const was = devPage;
        devPage = ed.page;
        const name = { [PAGE.SOUND]: "SOUND", [PAGE.ENV]: "ENV", [PAGE.LFO]: "LFO", [PAGE.FX]: "FX", [PAGE.ARP]: "ARP",
          [PAGE.GLO]: "TRACK" }[ed.page];
        if (was >= 0 && name && name !== E.dockPage) { E.dockPage = name; emit("all"); return; }
      }
    }
    emit("follow");
  }
  function setSel(t, s) {
    const tr = (cache.tracks || m.tracks())[t];
    E.sel = { t, s: tr && tr.kit ? Math.min(s, tr.lanes - 1) : 0 };
    if (E.hold && (E.hold.t !== E.sel.t || E.hold.s !== E.sel.s)) E.hold = null;
    E.cursor = { ...E.cursor, t: E.sel.t, s: E.sel.s };
  }
  function fitSel() {                 // (a kit got smaller, an engine changed: the selection stays on something there)
    if (session.state.status !== "ready") return;
    const tr = E.tracks()[E.sel.t];
    if (tr && (tr.kit ? E.sel.s >= tr.lanes : E.sel.s)) setSel(E.sel.t, 0);
  }

  // every edit goes through here: a refusal is said (once), nothing is lost silently
  async function run(p) {
    const seen = noticesSeen, r = await p;
    if (r && r.code !== 0 && r.code !== 1 && noticesSeen === seen && r.text) say(r.text);
    return r;
  }

  // ---------------------------------------------------------------- gestures and coalescing
  // a gesture: the first edit it makes is marked (one UNDO takes the gesture back); edits on one value while the last
  // is on its way keep only the newest (a drag sends what the hand is at, not every pixel)
  const busy = new Map();             // key -> { pending: fn | null }
  E.gesture = () => ({ first: true });
  function send(key, g, make) {
    const mark = g ? (g.first ? 1 : 0) : 1;
    if (g) g.first = false;
    const b = busy.get(key);
    if (b) { b.pending = make; b.mark = b.mark || mark; return b.promise; }
    const slot = { pending: null, mark: 0 };
    const go = async (fn, mk) => {
      const r = await run(fn(mk));
      if (slot.pending) { const f = slot.pending, mk2 = slot.mark; slot.pending = null; slot.mark = 0; return go(f, mk2); }
      busy.delete(key);
      return r;
    };
    busy.set(key, slot);
    slot.promise = go(make, mark);
    return slot.promise;
  }
  E.idle = () => busy.size === 0;

  // ---------------------------------------------------------------- views
  E.tracks = () => memo("tracks", () => m.tracks());
  E.grid = () => memo("grid", () => m.grid());
  E.mixer = () => memo("mixer", () => m.mixer());
  E.patterns = () => memo("patterns", () => m.patterns());
  E.song = () => memo("song", () => m.song());
  E.locks = (t, s, step) => m.locks(t, s, step);
  E.allPages = () => memo("pages", () => m.pages(E.sel.t, E.sel.s, E.hold ? E.hold.step : -1));
  const page = (name) => E.allPages().pages.find((p) => p.name === name) || { banks: [] };
  const live = (c) => c.label && !c.ro && c.v !== undefined;
  // a page's banks as groups: banks of one title side by side are one group; empty cells and the device's own
  // settings left out; keep(c, bank) picks the cells a place shows
  function groups(banks, keep = () => true) {
    const out = [];
    for (const b of banks) {
      const cells = b.cells.filter((c) => live(c) && keep(c, b));
      if (!cells.length) continue;
      const last = out[out.length - 1];
      if (last && last.title === b.title) last.cells.push(...cells);
      else out.push({ title: b.title, cells });
    }
    return out;
  }
  const isG = (c, id) => c.k === NV.GLOBAL && c.id === id;
  const GV = { BPM: 0, SWING: 1, BEND: 16, SCOPE: 21, BEATS: 22, UNIT: 23, CHAIN: 25 };
  // the selected track's pages: SOUND ENV LFO FX (its inserts) ARP TRACK (LEN RESET SPEED, its swing, ENGINE OUT
  // CHAN, its LO-FI)
  E.trackPages = () => memo("tpages", () => {
    const out = [];
    for (const name of ["SOUND", "ENV", "LFO", "FX", "ARP"]) {
      const banks = name === "FX" ? page("FX").banks.filter((b) => /^INSERT/.test(b.title)) : page(name).banks;
      const g = groups(banks);
      if (g.length) out.push({ name, colour: PAGE_COLOUR[name], groups: g });
    }
    const glo = page("GLOBAL").banks;
    const tg = groups(glo.filter((b) => ["TRACK", "ENGINE", "LO-FI", "GROOVE"].includes(b.title)),
      (c) => c.k === NV.TRACK || c.k === NV.PARAM);
    for (const g of tg) if (g.title === "GROOVE") g.title = "SWING";
    if (tg.length) out.push({ name: "TRACK", colour: PAGE_COLOUR.TRACK, groups: tg });
    return out;
  });
  // a held step's own fields (EDIT): VEL LEN MICRO PROB COND RATCH RAMP (a KIT's ACCENT); null with none held
  // (a melodic step's NOTE lock is left out: its notes are edited as notes, one control for the step's pitch)
  E.stepBanks = () => (E.hold ? memo("step", () => groups(page("EDIT").banks, (c) => !(c.k === NV.PARAM && c.id === PID.NOTE))) : null);
  // the project's settings (PATTERNS): TEMPO GROOVE KEY PERFORM MIDI and the global LO-FI; BPM and SWING are the
  // transport's, BEATS and UNIT the grid's, the chain its own editor
  E.songBanks = () => memo("song.b", () => {
    const at = { TEMPO: "TEMPO", GROOVE: "GROOVE", "KEY+TIME": "KEY", PERFORM: "PERFORM", TRACK: "PERFORM", MIDI: "MIDI",
      ENGINE: "MIDI", "LO-FI": "LO-FI" }, order = ["TEMPO", "GROOVE", "KEY", "PERFORM", "MIDI", "LO-FI"], by = {};
    for (const b of page("GLOBAL").banks) {
      const title = at[b.title];
      if (!title) continue;
      for (const c of b.cells)
        if (live(c) && c.k === NV.GLOBAL && ![GV.BPM, GV.SWING, GV.BEATS, GV.UNIT].includes(c.id) && c.id < GV.CHAIN)
          (by[title] ||= []).push(c);
    }
    return order.filter((t) => by[t]).map((title) => ({ title, cells: by[title] }));
  });
  // the master (MIXER): its two inserts, EQ, COMP, the limiter
  E.masterBanks = () => memo("master", () => groups(page("GLOBAL").banks.filter((b) =>
    /^MASTER|^EQ$|^COMP/.test(b.title))));
  // the two returns (MIXER): DELAY and REVERB, every track's sends go there
  E.returnBanks = () => memo("returns", () => groups(page("FX").banks.filter((b) => b.title === "DELAY" || b.title === "REVERB")));
  const gcell = (id) => { for (const b of page("GLOBAL").banks) for (const c of b.cells) if (isG(c, id) && live(c)) return c; return null; };
  E.transport = () => memo("transport", () => ({ bpm: gcell(GV.BPM), swing: gcell(GV.SWING) }));
  E.sig = () => memo("sig", () => ({ beats: gcell(GV.BEATS), unit: gcell(GV.UNIT) }));
  E.chainCells = () => memo("chain", () => {
    const b = page("GLOBAL").banks.find((x) => x.title === "CHAIN");
    return b ? b.cells : [];
  });

  // ---------------------------------------------------------------- selection, views
  E.on = (type, cb) => { if (type === "render") { subs.add(cb); return () => subs.delete(cb); } return () => {}; };
  E.select = (t, s = 0) => {
    setSel(t, s);
    fresh();
    emit("all");
    return run(session.select(E.sel.t, E.sel.s));
  };
  E.setView = (v) => { if (VIEWS.includes(v) && v !== E.view) { E.view = v; emit("all"); } };
  E.setDock = (name) => { E.dockPage = name; emit("all"); };
  E.toggleOpen = (t) => { if (E.closed.has(t)) E.closed.delete(t); else E.closed.add(t); emit("all"); };
  // the lanes the grid shows, top to bottom: a kit open shows each sound, closed its first line only
  E.lanes = () => {
    const out = [], g = E.grid(), trs = E.tracks();
    for (const tr of g.tracks) {
      const info = trs[tr.t];
      if (info.kit && !E.closed.has(tr.t)) tr.lanes.forEach((ln, i) => out.push({ t: tr.t, s: i, ln, tr, info }));
      else out.push({ t: tr.t, s: info.kit ? -1 : 0, ln: tr.lanes[0], tr, info, summary: !!info.kit });
    }
    return out;
  };

  // ---------------------------------------------------------------- steps
  E.toggle = (t, s, step, vel = 100) => run(session.toggle(t, Math.max(0, s), step, { vel, mark: 1 }));
  E.stepField = (t, s, step, field, v, g) => send(`step:${t}:${s}:${step}:${field}`, g,
    (mark) => session.step(t, Math.max(0, s), step, field, v, { mark }));
  E.holdStep = (t, s, step) => {
    E.hold = { t, s: Math.max(0, s), step };
    E.cursor = { t, s: Math.max(0, s), step };
    if (E.sel.t !== t || E.sel.s !== Math.max(0, s)) { E.sel = { t, s: Math.max(0, s) }; run(session.select(t, Math.max(0, s))); }
    fresh();
    emit("all");
  };
  E.release = () => { if (!E.hold) return false; E.hold = null; fresh(); emit("all"); return true; };
  E.setNote = (t, step, k, note, g) => send(`note:${t}:${step}:${k}`, g, (mark) => session.note(t, step, k, note, { mark }));

  // ---------------------------------------------------------------- values
  // a cell's edit: where it lands (a held step: its lock; a step's field: that step; else the base)
  function target(c) {
    const step = E.hold && (c.k === NV.PARAM || c.k === NV.STEP) ? E.hold.step : -1;
    return { t: E.sel.t, s: E.sel.s, step };
  }
  // with a step held only what that step can hold is live: a parameter that takes a lock, and the step's own fields
  E.cellLive = (c) => !!c.used && (!E.hold || c.k === NV.STEP || lockable(c));
  E.setCell = (c, v, g, at = null) => {
    const { t, s, step } = at || target(c);
    v = Math.round(Math.max(c.lo, Math.min(c.hi, v)));
    if (c.mixer) return send(`mix:${t}:${c.pid}`, g, (mark) => session.param(t, 0, c.pid, -1, v, { mark }));
    return send(cellKey(c, t, s, step), g, (mark) => session.set(c.k, c.id, t, s, step, v, { mark }));
  };
  // double-click: a held step's lock comes off; else back to the default (none: nothing happens)
  E.resetCell = (c, at = null) => {
    const { t, s, step } = at || target(c);
    if (step >= 0 && c.k === NV.PARAM && c.locked) return run(session.unlock(t, s, step, c.id, { mark: 1 }));
    if (c.def === undefined) return Promise.resolve({ code: 0 });
    return E.setCell(c, c.def, E.gesture(), at);
  };
  // a value typed as the knob shows it ("2.5k", "120ms", "L20", "C3") or as the plain number when its kind has no
  // format: the value whose text is nearest
  E.valueOf = (c, text, at = null) => {
    const { t, s } = at || target(c);
    const want = parseValue(text);
    if (want === null) return null;
    if (c.list) {
      const hit = c.list.find((x) => x[1].toUpperCase() === String(text).trim().toUpperCase());
      return hit ? hit[0] : null;
    }
    const kind = c.mixer ? NV.PARAM : c.k, id = c.mixer ? c.pid : c.id;
    if (!m.text(kind, id, t, s, c.lo)) return Math.round(Math.max(c.lo, Math.min(c.hi, want)));
    let best = null, bd = Infinity;
    for (let v = c.lo; v <= c.hi; v++) {
      const n = parseValue(m.text(kind, id, t, s, v));
      if (n === null) continue;
      const d = Math.abs(n - want);
      if (d < bd) { bd = d; best = v; }
    }
    return best;
  };
  E.typeCell = (c, text, at = null) => {
    const v = E.valueOf(c, text, at);
    if (v === null) { say(`${c.label}: type a value like ${c.text}.`); return Promise.resolve({ code: -1 }); }
    return E.setCell(c, v, E.gesture(), at);
  };
  // the mixer's rows as cells (k PARAM, the strip's track)
  E.strips = () => memo("strips", () => E.mixer().map((st) => ({
    t: st.t, label: st.label, midi: !st.rows[0].used,
    rows: st.rows.map((r) => ({ ...r, k: NV.PARAM, id: r.pid, mixer: true })),
  })));

  // ---------------------------------------------------------------- mutes, patterns, transport
  // a track's mute / solo, or a kit sound's (the sound's slot word, its bit)
  function word(t, s, solo) {
    const tr = E.tracks()[t];
    if (s < 0 || !tr || !tr.kit) return [solo ? SM.SOLO : SM.MUTE, t];
    const lane = tr.sounds[s].lane - KIT_LANE0, slot = Math.floor(lane / KIT_SOUNDS);
    return [(solo ? SM.KSOLO : SM.KMUTE) + slot, lane % KIT_SOUNDS];
  }
  E.muteState = (t, s = -1) => {
    const ed = E.follow && E.follow.ed;
    if (!ed) return { mute: false, solo: false, wait: false };
    const [mw, b] = word(t, s, false), [sw] = word(t, s, true);
    const v = ed.mutes.view, w = ed.mutes.waiting;
    return { mute: !!(v[mw] & (1 << b)), solo: !!(v[sw] & (1 << b)), wait: !!((w[mw] | w[sw]) & (1 << b)) };
  };
  E.mute = (t, s = -1) => run(session.mute(...word(t, s, false)));
  E.solo = (t, s = -1) => run(session.mute(...word(t, s, true)));
  E.pick = (p) => run(session.pick(p));
  E.playing = () => !!(E.follow && E.follow.playing);
  E.play = () => run(session.play(!E.playing()));
  E.undo = () => { E.hold = null; return run(session.undo()); };
  E.chain = (on, pats) => run(session.verb(session.P.V.CHAIN, [on ? 1 : 0, pats.length, ...pats]));

  // ---------------------------------------------------------------- the keyboard
  // space PLAY / STOP; 1-9 0 - = a track; up / down a track (a kit's sounds); left / right the step; Enter the step
  // on / off; H hold it (its locks on the panel); M mute, S solo; G P X T D the views; Cmd / Ctrl-Z UNDO; Esc lets
  // a held step go. ev: { code, key, shiftKey, metaKey, ctrlKey, altKey, repeat }
  E.key = (ev) => {
    const mod = ev.metaKey || ev.ctrlKey;
    if (mod && ev.code === "KeyZ" && !ev.shiftKey) { if (ready()) E.undo(); return true; }
    if (mod || ev.altKey) return false;
    if (ev.code === "Escape") return E.release();
    if (VIEW_KEYS[ev.code]) { E.setView(VIEW_KEYS[ev.code]); return true; }
    if (E.status !== "ready") return false;
    if (ev.code === "Space") { if (!ev.repeat) E.play(); return true; }
    const num = { Digit1: 0, Digit2: 1, Digit3: 2, Digit4: 3, Digit5: 4, Digit6: 5, Digit7: 6, Digit8: 7, Digit9: 8,
      Digit0: 9, Minus: 10, Equal: 11 }[ev.code];
    if (num !== undefined) { E.select(num, 0); return true; }
    if (ev.code === "ArrowUp" || ev.code === "ArrowDown") {
      const lanes = E.lanes().map((l) => ({ t: l.t, s: Math.max(0, l.s) }));
      let i = lanes.findIndex((l) => l.t === E.sel.t && l.s === E.sel.s);
      if (i < 0) i = lanes.findIndex((l) => l.t === E.sel.t);
      const n = lanes[Math.max(0, Math.min(lanes.length - 1, i + (ev.code === "ArrowUp" ? -1 : 1)))];
      if (n) E.select(n.t, n.s);
      return true;
    }
    if (ev.code === "ArrowLeft" || ev.code === "ArrowRight") {
      const len = Math.max(...E.grid().tracks.map((x) => x.len));
      E.cursor = { t: E.sel.t, s: E.sel.s, step: (E.cursor.step + (ev.code === "ArrowLeft" ? -1 : 1) + len) % len };
      if (E.hold) E.holdStep(E.sel.t, E.sel.s, E.cursor.step); else emit("all");
      return true;
    }
    if (ev.code === "Enter" && !ev.repeat) { E.toggle(E.sel.t, E.sel.s, E.cursor.step); return true; }
    if (ev.code === "KeyH" && !ev.repeat) { if (E.hold) E.release(); else E.holdStep(E.sel.t, E.sel.s, E.cursor.step); return true; }
    if (ev.code === "KeyM" && !ev.repeat) { E.mute(E.sel.t, E.tracks()[E.sel.t].kit ? E.sel.s : -1); return true; }
    if (ev.code === "KeyS" && !ev.repeat) { E.solo(E.sel.t, E.tracks()[E.sel.t].kit ? E.sel.s : -1); return true; }
    return false;
  };

  E.close = () => { for (const o of offs) o(); if (noticeT !== null) clearT(noticeT); subs.clear(); };
  E.status = session.state.status === "readonly" ? "update" : session.state.status;
  return E;
}

export { NV, SV, TV, PID };
