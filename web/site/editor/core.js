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
//   E.kitStrips(t), E.toggleMix(t)                    a KIT's drums in the MIXER (their MIX bank), open or closed
//   E.nudgeMicro(t, s, step, d), E.microText(v)       a step's MICRO (Alt-drag in the grid, Alt + Left / Right)
//   E.lockCount(t, s, step, pid), E.clearLocks(t, s, step, pid), E.ask(text, fn)    p-locks taken off as one UNDO
//   E.setLen(t, len, g)                               LEN from the row-end bar (SCOPE ALL: every track)
//   E.roll(), E.rollAdd(step, note), E.rollMove(from, to), E.rollDelete(step, k)    the piano roll (ROLL)
import { NV, SV, TV, PID, PAGE } from "./model.js";

export const VIEWS = ["grid", "roll", "pages", "mixer", "patterns", "panel"];
export const VIEW_KEYS = { KeyG: "grid", KeyR: "roll", KeyP: "pages", KeyX: "mixer", KeyT: "patterns", KeyD: "panel" };
// the scales (app/src/seq/project.c SCALE_MASK, in SCALE_NAMES' order): the notes in key from the root
export const SCALE_MASK = [0xFFF, 0xAB5, 0x5AD, 0x6AD, 0x5AB, 0x6B5, 0x9AD, 0x4A9, 0x295, 0x4E9];
export const inScale = (scale, root, n) => !!((SCALE_MASK[scale] || 0xFFF) >> ((n - (root % 12) + 120) % 12) & 1);
export const MICRO_MAX = 12, CHORD = 6, LEN_MAX = 64, PAGE_STEPS = 16;
export const microText = (v) => (v > 0 ? `+${v}` : `${v}`);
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

export function createEditor({ session, timers = {}, noticeMs = 4000, store = null } = {}) {
  const setT = timers.set || ((f, ms) => setTimeout(f, ms)), clearT = timers.clear || ((t) => clearTimeout(t));
  const m = session.model;
  const subs = new Set();
  const E = {
    view: "grid", sel: { t: 0, s: 0 }, hold: null, cursor: { t: 0, s: 0, step: 0 }, status: "off", notice: null,
    dockPage: "SOUND", closed: new Set(), mixClosed: new Set(), follow: null, confirm: null, focusCell: null,
    rollTop: null, page: 0, rollPage: 0, followPages: true,
  };
  // the kits closed in the GRID and the MIXER: kept by the page (store: { get(key), set(key, value) }, the browser's)
  const remember = (key, set) => { try { const v = store && store.get(key); if (v) for (const x of JSON.parse(v)) set.add(x); } catch (_) { /* */ } };
  const keep = (key, set) => { try { if (store) store.set(key, JSON.stringify([...set])); } catch (_) { /* */ } };
  remember("r10e.closed", E.closed); remember("r10e.mixClosed", E.mixClosed);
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
  // a line in the notice bar: cls "hot" (a refusal, a warning) or "cool" (a value while it moves, a done)
  function say(text, cls = "hot") {
    if (!text) return;
    E.confirm = null;
    E.notice = { text, cls };
    if (noticeT !== null) clearT(noticeT);
    noticeT = setT(() => { noticeT = null; E.notice = null; emit("notice"); }, noticeMs);
    emit("notice");
  }
  E.say = say;
  // a question in the notice bar ("Clear all 23 locks on BASS? Enter / Esc"): Enter runs fn, Esc (or any other key)
  // lets it go
  E.ask = (text, fn) => {
    if (noticeT !== null) { clearT(noticeT); noticeT = null; }
    E.confirm = fn;
    E.notice = { text, cls: "ask" };
    emit("notice");
  };
  const unask = () => { if (!E.confirm) return; E.confirm = null; E.notice = null; emit("notice"); };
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
    if ((E.view === "grid" || E.view === "roll") && followPage()) { emit("all"); return; }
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
      const kit = (E.tracks()[E.sel.t] || {}).kit;
      const banks = name === "FX" ? page("FX").banks.filter((b) => /^INSERT/.test(b.title))
        : name === "SOUND" && kit ? page(name).banks.filter((b) => b.title !== "MIX")   // (the MIXER's drum strips')
        : page(name).banks;
      const g = groups(banks);
      if (g.length) out.push({ name, colour: PAGE_COLOUR[name], groups: g });
    }
    const glo = page("GLOBAL").banks;
    const tg = groups(glo.filter((b) => ["TRACK", "ENGINE", "LO-FI", "GROOVE"].includes(b.title)),
      (c) => (c.k === NV.TRACK || c.k === NV.PARAM) && !(c.k === NV.TRACK && (c.id === TV.LEN || c.id === TV.SPEED)));   // (LEN, SPEED: the grid's rows)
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
  E.toggleOpen = (t) => { if (E.closed.has(t)) E.closed.delete(t); else E.closed.add(t); keep("r10e.closed", E.closed); emit("all"); };
  E.toggleMix = (t) => { if (E.mixClosed.has(t)) E.mixClosed.delete(t); else E.mixClosed.add(t); keep("r10e.mixClosed", E.mixClosed); emit("all"); };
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
    if (c.k === NV.TRACK && (c.id === TV.LEN || c.id === TV.SPEED || c.id === TV.RESET) && E.scopeAll())
      say(`SCOPE ALL: ${c.label} changes on every track.`, "cool");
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

  // a KIT's drums as mixer strips: each sound's MIX bank (SEL's third: LEVEL PAN DLY SEND REV SEND, ksound_t's own),
  // its name; the cells edit that sound's base (at)
  E.kitStrips = (t) => memo(`kit:${t}`, () => {
    const tr = E.tracks()[t];
    if (!tr || !tr.kit) return [];
    return tr.sounds.map((snd) => {
      const pg = m.page(PAGE.SOUND, t, -1, snd.s), b = pg.banks.find((x) => x.title === "MIX");
      return { t, s: snd.s, name: snd.name, cells: b ? b.cells.filter(live) : [], at: { t, s: snd.s, step: -1 } };
    });
  });
  E.scopeAll = () => { const c = gcell(GV.SCOPE); return !!(c && c.v); };

  // ---------------------------------------------------------------- pages of 16 steps (GRID and ROLL)
  // the GRID shows one page of 16 steps; as many pages as the longest track needs; FOLLOW turns them with the playhead
  // (a page picked by hand turns FOLLOW off until PLAY or FOLLOW)
  const pagesOf = (len) => Math.max(1, Math.ceil(len / PAGE_STEPS));
  E.pagesOf = pagesOf;
  E.gridPages = () => pagesOf(Math.max(...E.grid().tracks.map((x) => x.len)));
  E.rollPages = () => { const R = E.roll(); return R.kit ? 1 : R.pages; };
  // (pageHold: pages kept on show while a LEN is dragged over a page's edge, before the copy has the longer LEN)
  E.pageHold = 0;
  E.shownPage = () => Math.max(0, E.view === "roll" ? Math.min(E.rollPage, Math.max(E.pageHold, E.rollPages()) - 1)
    : Math.min(E.page, Math.max(E.pageHold, E.gridPages()) - 1));
  // a page by hand (manual: FOLLOW off); max: past the pages there are (a LEN dragged over the edge)
  E.setPage = (p, manual = true, max = 0) => {
    const n = Math.max(max, E.view === "roll" ? E.rollPages() : E.gridPages());
    p = Math.max(0, Math.min(n - 1, p));
    if (manual) E.followPages = false;
    if (E.view === "roll") E.rollPage = p; else E.page = p;
    fresh(); emit("all");
  };
  E.toggleFollow = () => { E.followPages = !E.followPages; followPage(); emit("all"); };
  // the playhead's page: the longest track's step (the roll: its track's)
  E.playPage = () => {
    const ed = E.follow && E.follow.ed;
    if (!ed || !E.playing()) return -1;
    if (E.view === "roll") { const s = ed.steps[E.sel.t]; return s >= 0 ? Math.floor(s / PAGE_STEPS) : -1; }
    const g = E.grid().tracks;
    let t = 0;
    g.forEach((x, k) => { if (x.len > g[t].len) t = k; });
    return ed.steps[t] >= 0 ? Math.floor(ed.steps[t] / PAGE_STEPS) : -1;
  };
  function followPage() {                                  // -> true when the page turned
    if (!E.followPages || !ready()) return false;
    const p = E.playPage();
    if (p < 0) return false;
    if (E.view === "roll") { if (p === E.rollPage) return false; E.rollPage = p; }
    else { if (p === E.page) return false; E.page = p; }
    fresh();
    return true;
  }
  E.followPage = followPage;

  // ---------------------------------------------------------------- MICRO, LEN, locks
  E.microText = microText;
  const laneOf = (t, s) => { const g = E.grid().tracks[t], tr = E.tracks()[t]; return g && g.lanes[tr && tr.kit ? Math.max(0, s) : 0]; };
  E.stepAt = (t, s, step) => { const ln = laneOf(t, s); return ln ? { on: ln.trig[step] === "1", st: ln.steps[step] } : null; };
  // MICRO one unit (1/24 of a step) earlier or later: one UNDO a press
  E.nudgeMicro = (t, s, step, d) => {
    const x = E.stepAt(t, s, step);
    if (!x) return Promise.resolve({ code: -1 });
    if (!x.on) { say(`Step ${step + 1} is off: MICRO moves a step that plays.`); return Promise.resolve({ code: -1 }); }
    const v = Math.max(-MICRO_MAX, Math.min(MICRO_MAX, x.st[3] + d));
    say(`Step ${step + 1} MICRO ${microText(v)}`, "cool");
    if (v === x.st[3]) return Promise.resolve({ code: 0 });
    return E.stepField(t, s, step, SV.MICRO, v, E.gesture());
  };
  // LEN from the row-end bar (one representation: the TRACK page's LEN cell is the control, the bar its handle); the
  // firmware's SCOPE ALL sets every track's
  // a track's LEN and SPEED cells: the controls in its grid row (one place: the TRACK page no longer shows them)
  E.rowCells = (t) => memo(`row:${t}`, () => {
    const pg = m.page(PAGE.GLO, t, -1), out = { len: null, speed: null, at: { t, s: 0, step: -1 } };
    for (const b of pg.banks) for (const c of b.cells)
      if (c.k === NV.TRACK && live(c)) { if (c.id === TV.LEN) out.len = c; else if (c.id === TV.SPEED) out.speed = c; }
    return out;
  });
  E.lenCell = (t) => E.rowCells(t).len;
  E.setLen = (t, len, g) => {
    const c = E.lenCell(t);
    if (!c) return Promise.resolve({ code: -1 });
    len = Math.max(1, Math.min(LEN_MAX, Math.round(len)));
    say(`${E.scopeAll() ? "ALL LEN" : `LEN`} ${len}${E.scopeAll() ? " (SCOPE ALL: every track)" : ""}`, "cool");
    return send(`len:${t}`, g, (mark) => session.set(NV.TRACK, TV.LEN, t, 0, -1, len, { mark }));
  };
  // how many locks: a step's (step >= 0), a sound's or a track's (s -1: every sound), one parameter's (pid >= 0)
  E.lockCount = (t, s = -1, step = -1, pid = -1) => {
    const g = E.grid().tracks[t], tr = E.tracks()[t];
    if (!g) return 0;
    let n = 0;
    g.lanes.forEach((ln, k) => {
      if (tr.kit && s >= 0 && k !== s) return;
      for (let i = 0; i < ln.steps.length; i++) {
        if ((step >= 0 && i !== step) || !ln.steps[i][8]) continue;
        n += pid < 0 ? ln.steps[i][8] : m.locks(t, tr.kit ? k : 0, i).filter((x) => x.pid === pid).length;
      }
    });
    return n;
  };
  // the locks taken off as one edit (one UNDO; LOCKS frames of 96 entries): a step's, a sound's, a track's, one
  // parameter's on every step; said once
  E.clearLocks = async (t, s = -1, step = -1, pid = -1) => {
    const n = E.lockCount(t, s, step, pid), tr = E.tracks()[t];
    const where = step >= 0 ? `step ${step + 1}` : s >= 0 && tr.kit ? tr.sounds[s].name : `${tr.name}`;
    if (!n) { say(`No locks on ${where}.`, "cool"); return { code: 0, n: 0 }; }
    const r = await run(session.unlockRange(t, tr.kit ? s : -1, step, pid, { mark: 1 }));
    if (r && r.code === 0) say(`${n} lock${n > 1 ? "s" : ""} cleared on ${where}.`, "cool");
    return { ...r, n };
  };

  // ---------------------------------------------------------------- the piano roll (ROLL): the selected melodic track
  // notes are a step's (pattern_t.note[track][step][6]): one VEL, LEN and MICRO a step, its chord's notes share them
  const ROWS = 49;                                          // (four octaves on show)
  E.roll = () => memo("roll", () => {
    const t = E.sel.t, tr = E.tracks()[t], g = E.grid(), gt = g.tracks[t], song = E.song();
    if (!tr || tr.kit) return { t, kit: true, name: tr ? tr.name : "" };
    const ln = gt.lanes[0], notes = [];
    for (let i = 0; i < ln.steps.length; i++) {
      if (ln.trig[i] !== "1") continue;
      const st = ln.steps[i], ns = st[9] || [];
      ns.forEach((note, k) => notes.push({ step: i, k, note, vel: st[1], len: st[2], micro: st[3], chord: ns.length, locks: st[8] }));
    }
    let top = E.rollTop && E.rollTop.t === t ? E.rollTop.top : null;
    if (top === null) {
      if (notes.length) { const lo = Math.min(...notes.map((x) => x.note)), hi = Math.max(...notes.map((x) => x.note)); top = Math.round((lo + hi) / 2) + (ROWS >> 1); }
      else top = 84;                                        // (C2 .. C6)
      top = Math.max(ROWS - 1, Math.min(127, top));
      E.rollTop = { t, top };
    }
    const pages = Math.max(1, Math.ceil(gt.len / PAGE_STEPS)), page = Math.min(E.rollPage, pages - 1);
    return { t, kit: false, name: tr.name, len: gt.len, speed: gt.speed, n: PAGE_STEPS, page, first: page * PAGE_STEPS, pages, bar: g.bar,
      beat: Math.max(1, Math.round(g.bar / Math.max(1, g.beats))), notes, top, rows: ROWS, scale: song.scale, root: song.root };
  });
  E.rollScroll = (d) => {
    const r = E.roll();
    if (r.kit) return;
    E.rollTop = { t: r.t, top: Math.max(ROWS - 1, Math.min(127, r.top + d)) };
    fresh(); emit("all");
  };
  const rollNotes = (step) => { const x = E.stepAt(E.sel.t, 0, step); return x && x.on ? x.st[9] || [] : []; };
  E.rollAdd = (step, note) => {
    const t = E.sel.t, ns = rollNotes(step);
    if (ns.length >= CHORD) { say("6 NOTES MAX: a step holds a chord of six."); return Promise.resolve({ code: -1 }); }
    if (ns.includes(note)) return Promise.resolve({ code: 0 });
    return run(session.addNote(t, step, note, { mark: 1 }));
  };
  // a step moved sideways (its fields, notes, locks with it) onto an empty step
  E.rollMove = (from, to) => {
    const t = E.sel.t, x = E.stepAt(t, 0, to);
    if (from === to) return Promise.resolve({ code: 0 });
    if (x && x.on) { say(`Step ${to + 1} already plays: move onto an empty step.`); return Promise.resolve({ code: -1 }); }
    if (E.hold && E.hold.t === t && E.hold.step === from) E.hold = { ...E.hold, step: to };
    return run(session.move(t, from, to, { mark: 1 }));
  };
  // a note off: the chord's other notes stay; the last one: the step off
  E.rollDelete = (step, k) => {
    const t = E.sel.t, ns = rollNotes(step);
    if (!ns.length) return Promise.resolve({ code: 0 });
    if (ns.length > 1) return run(session.note(t, step, k, 255, { mark: 1 }));
    if (E.hold && E.hold.t === t && E.hold.step === step) E.hold = null;
    return run(session.toggle(t, 0, step, { mark: 1 }));
  };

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
  E.play = () => { if (!E.playing()) E.followPages = true; return run(session.play(!E.playing())); };
  E.undo = () => { E.hold = null; return run(session.undo()); };
  E.chain = (on, pats) => run(session.verb(session.P.V.CHAIN, [on ? 1 : 0, pats.length, ...pats]));

  // ---------------------------------------------------------------- the keyboard
  // space PLAY / STOP; 1-9 0 - = a track; up / down a track (a kit's sounds); left / right the step; Enter the step
  // on / off; H hold it (its locks on the panel); M mute, S solo; G P X T D the views; Cmd / Ctrl-Z UNDO; Esc lets
  // a held step go. ev: { code, key, shiftKey, metaKey, ctrlKey, altKey, repeat }
  E.key = (ev) => {
    const mod = ev.metaKey || ev.ctrlKey;
    if (E.confirm) {                                        // (a question standing: Enter yes, anything else no)
      if (ev.code === "Enter" || ev.code === "NumpadEnter") { const f = E.confirm; unask(); f(); return true; }
      unask();
      if (ev.code === "Escape") return true;
    }
    if (mod && ev.code === "KeyZ" && !ev.shiftKey) { if (ready()) E.undo(); return true; }
    if (ev.altKey && !mod && E.status === "ready") {
      // Alt + Left / Right: the step under the cursor one MICRO unit earlier / later; Alt + Backspace: its locks off;
      // Shift + Alt + Backspace: every lock of the track (or the kit's sound), asked first
      const at = E.hold || E.cursor, s = E.tracks()[at.t].kit ? at.s : -1;
      if (ev.code === "ArrowLeft" || ev.code === "ArrowRight") { E.nudgeMicro(at.t, at.s, at.step, ev.code === "ArrowLeft" ? -1 : 1); return true; }
      if (ev.code === "Backspace" || ev.code === "Delete") {
        if (!ev.shiftKey) { E.clearLocks(at.t, s, at.step); return true; }
        const tr = E.tracks()[at.t], n = E.lockCount(at.t, s), name = s >= 0 ? tr.sounds[s].name : tr.name;
        if (!n) say(`No locks on ${name}.`, "cool");
        else E.ask(`Clear all ${n} lock${n > 1 ? "s" : ""} on ${name}? Enter / Esc`, () => E.clearLocks(at.t, s));
        return true;
      }
    }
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
      const cp = Math.floor(E.cursor.step / PAGE_STEPS);   // (the cursor's page on show: by hand)
      if (cp !== E.shownPage()) { E.followPages = false; if (E.view === "roll") E.rollPage = cp; else E.page = cp; fresh(); }
      if (E.hold) E.holdStep(E.sel.t, E.sel.s, E.cursor.step); else emit("all");
      return true;
    }
    if (ev.code === "BracketLeft" || ev.code === "BracketRight" || ev.code === "PageUp" || ev.code === "PageDown") {
      E.setPage(E.shownPage() + (ev.code === "BracketLeft" || ev.code === "PageUp" ? -1 : 1));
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
