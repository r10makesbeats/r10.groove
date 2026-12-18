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
//   E.fxLane(), E.sfxPick(step), E.sfxAdd(a, b, id), E.sfxMove(step, to), E.sfxResize(step, start, steps),
//   E.sfxType(step, id), E.sfxDelete(step), E.sfxCells(step), E.targetCell()   the GRID's FX lane (the step-FX lane)
//   E.punch(id, on), E.punchPress(id), E.punchRelease(id), E.setLatch(on), E.punchStop(), E.pinCells(id)   PUNCH
import { sounds } from "./sounds.js";
import { NV, SV, TV, PID, PAGE } from "./model.js";

export const VIEWS = ["grid", "roll", "pages", "mixer", "patterns", "punch", "panel"];
export const VIEW_KEYS = { KeyG: "grid", KeyR: "roll", KeyP: "pages", KeyX: "mixer", KeyT: "patterns", KeyF: "punch", KeyD: "panel" };
// the scales (app/src/seq/project.c SCALE_MASK, in SCALE_NAMES' order): the notes in key from the root
export const SCALE_MASK = [0xFFF, 0xAB5, 0x5AD, 0x6AD, 0x5AB, 0x6B5, 0x9AD, 0x4A9, 0x295, 0x4E9];
export const inScale = (scale, root, n) => !!((SCALE_MASK[scale] || 0xFFF) >> ((n - (root % 12) + 120) % 12) & 1);
// a ROLL row with the pattern's SCALE on: "root", "in" (in key) or "out"; "" with SCALE OFF (the keys' shading only)
export const rowKind = (scale, root, n) => (!scale ? "" : (n - root + 120) % 12 === 0 ? "root" : inScale(scale, root, n) ? "in" : "out");
// a track's SPEED as the grid names it (seq/pattern.c SPD_NAMES): steps a 16th
const SPEED_OF = { "1/8x": 0.125, "1/4x": 0.25, "1/2x": 0.5, "3/4x": 0.75, "1x": 1, "3/2x": 1.5, "2x": 2 };
export const MICRO_MAX = 12, CHORD = 6, LEN_MAX = 64, PAGE_STEPS = 16;
export const microText = (v) => (v > 0 ? `+${v}` : `${v}`);
// the device's colours (app/src/ui/theme.h: CANDY-32 SMOKE): each page its own, each track one of the four voices
export const C = { GLOW: "#b8ff38", V2: "#7bd6ff", V3: "#b58cff", V4: "#4aa5a5", LEMON: "#ffde42", TAN: "#b58c52",
  SKY: "#94b5de", HOT: "#ff7030", TEXT: "#e8ecec", MUTED: "#a0a8ae", DIM: "#6e767c", LAMP: "#ff5070" };
export const PAGE_COLOUR = { SOUND: C.GLOW, ENV: C.V2, LFO: C.V3, FX: C.V4, GLOBAL: C.LEMON, EDIT: C.TAN, ARP: C.SKY,
  TRACK: C.LEMON, SONG: C.LEMON, MASTER: C.LEMON, MIX: C.LEMON };
export const trackColour = (t) => [C.GLOW, C.V2, C.V3, C.V4][t & 3];
// the punch-ins' families (what each does to the sound: docs/DESIGN.md § Punch-in and step FX), each a colour: TIME
// plays the sound again or slowed (repeats, stops, reverses, scratches), FILTER takes a band away or shapes it, PITCH
// moves or adds pitch, DIRT chops and crushes, SPACE throws into the DELAY / REVERB. In fx.h's id order
export const FAMILY = { time: { name: "TIME", colour: C.V2 }, filter: { name: "FILTER", colour: C.LEMON },
  pitch: { name: "PITCH", colour: C.V3 }, dirt: { name: "DIRT", colour: C.HOT }, space: { name: "SPACE", colour: C.V4 } };
export const FXP_FAMILY = ["time", "time", "filter", "filter", "dirt", "time", "dirt", "pitch", "time", "time", "filter",
  "dirt", "pitch", "pitch", "time", "time", "time", "time", "time", "space", "space", "space", "space", "filter",
  "filter", "filter", "pitch", "filter", "pitch", "time", "pitch", "time"];
export const SFX_UNIT = 4, SFX_SPAN_MAX = 63;          // (sfx_t.len: quarter steps, 255 at most: 63 whole steps)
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
    ghost: { on: true, t: -1 },       // ROLL's ghost notes: on, of every other melodic track (t -1) or of one
    picks: new Map(),                 // the steps picked (multi-select): "t:s:step" -> { t, s, step } (s: the lane, 0 melodic)
    sfxSel: null,                     // the FX lane's block selected (its step): the dock shows its values
    punchPage: 0, latch: false, pinSel: 0, held: new Set(),   // PUNCH: the pads' page, LATCH, the knobs' punch-in, held
    npicks: new Map(),                // ROLL's picked notes: "t:step:note" -> { t, step, note } (E.picks holds their steps)
  };
  // the kits closed in the GRID and the MIXER: kept by the page (store: { get(key), set(key, value) }, the browser's)
  const remember = (key, set) => { try { const v = store && store.get(key); if (v) for (const x of JSON.parse(v)) set.add(x); } catch (_) { /* */ } };
  const keep = (key, set) => { try { if (store) store.set(key, JSON.stringify([...set])); } catch (_) { /* */ } };
  remember("r10e.closed", E.closed); remember("r10e.mixClosed", E.mixClosed);
  // the FX lane opened into a row a punch-in (as a kit into its sounds): kept by the page; rows asked for by + ADD
  const fxOpenSet = new Set(); remember("r10e.fxOpen", fxOpenSet);
  E.fxOpen = fxOpenSet.has(1); E.fxAdded = new Set();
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
    session.on("synced", () => { fresh(); fitSel(); prunePicks(); pruneSfx(); emit("all"); }),
    session.on("changed", () => { fresh(); fitSel(); prunePicks(); pruneSfx(); emit("all"); }),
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
    if (E.hold && (E.hold.t !== E.sel.t || E.hold.s !== E.sel.s)) E.hold = null;   // (another track: the hold ends)
    E.cursor = { ...E.cursor, t: E.sel.t, s: E.sel.s };
    if (E.view === "roll" && tr && tr.kit) {               // (a KIT selected in ROLL, here or on the FM-1: GRID, said)
      E.view = "grid";
      say(`Track ${t + 1} is a KIT: back to GRID (ROLL is for melodic tracks).`, "cool");
    }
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
  E.sounds = () => {
    const tr = E.tracks()[E.sel.t];
    return tr.midi || tr.kit ? [] : sounds[tr.name] || [];
  };
  E.applySound = async (i) => {
    const patch = E.sounds()[i], t = E.sel.t, tr = E.tracks()[t];
    if (!patch || E.hold || E.status !== "ready") return;
    const r = await run(session.applySound(t, tr.engine, patch[1]));
    if (r && (r.code === 0 || r.code === 1)) say(`Track ${t + 1} · ${tr.name} · ${patch[0]}`, "cool");
    return r;
  };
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
  const GV = { BPM: 0, SWING: 1, SCALE: 2, ROOT: 3, BEND: 16, SCOPE: 21, BEATS: 22, UNIT: 23, CHAIN: 25, CHPAT: 28,
    SWTYPE: 29 };
  // the selected track's pages: SOUND ENV LFO FX (its inserts) ARP TRACK (LEN RESET SPEED, its swing, its SWING TYPE
  // and LOCK (FEEL), FOLLOW and FIT (the ARP page's FOLLOW bank, 0.5.5), ENGINE OUT CHAN, its LO-FI)
  E.trackPages = () => memo("tpages", () => {
    const out = [];
    for (const name of ["SOUND", "ENV", "LFO", "FX", "ARP"]) {
      const kit = (E.tracks()[E.sel.t] || {}).kit;
      const banks = name === "FX" ? page("FX").banks.filter((b) => /^INSERT/.test(b.title))
        : name === "SOUND" && kit ? page(name).banks.filter((b) => b.title !== "MIX")   // (the MIXER's drum strips')
        : name === "ARP" ? page(name).banks.filter((b) => b.title !== "FOLLOW")   // (FOLLOW: the TRACK page's)
        : page(name).banks;
      const g = groups(banks);
      if (g.length) out.push({ name, colour: PAGE_COLOUR[name], groups: g });
    }
    const glo = page("GLOBAL").banks;
    const tg = groups(glo.filter((b) => ["TRACK", "ENGINE", "LO-FI", "GROOVE", "FEEL"].includes(b.title)),
      (c) => (c.k === NV.TRACK || c.k === NV.PARAM) && !(c.k === NV.TRACK && (c.id === TV.LEN || c.id === TV.SPEED)));   // (LEN, SPEED: the grid's rows)
    for (const g of tg) if (g.title === "GROOVE") g.title = "SWING";
    const fol = groups(page("ARP").banks.filter((b) => b.title === "FOLLOW"));   // (a KIT: none)
    tg.push(...fol);
    if (tg.length) out.push({ name: "TRACK", colour: PAGE_COLOUR.TRACK, groups: tg });
    return out;
  });
  // a held step's own fields (EDIT): a melodic step's NOTE (its NOTE lock, as the FM-1's EDIT K1: the note it plays,
  // a chord moved whole), VEL LEN MICRO PROB COND RATCH RAMP, ACCENT SLIDE (0.5.6; a KIT's ACCENT, no NOTE, no
  // SLIDE); null with none held
  E.stepBanks = () => (E.hold ? memo("step", () => groups(page("EDIT").banks)) : null);
  // the project's settings (PATTERNS): TEMPO GROOVE COND (the pattern's conductor, 0.5.5) PERFORM MIDI and the global
  // LO-FI; BPM SWING KEY and SCALE are the transport's, BEATS and UNIT the grid's, the chain its own editor
  E.songBanks = () => memo("song.b", () => {
    const at = { TEMPO: "TEMPO", GROOVE: "GROOVE", FEEL: "GROOVE", "KEY+TIME": "KEY", COND: "COND", PERFORM: "PERFORM", TRACK: "PERFORM", MIDI: "MIDI",
      ENGINE: "MIDI", "LO-FI": "LO-FI" }, order = ["TEMPO", "GROOVE", "KEY", "COND", "PERFORM", "MIDI", "LO-FI"], by = {};
    for (const b of page("GLOBAL").banks) {
      const title = at[b.title];
      if (!title) continue;
      for (const c of b.cells)
        if (live(c) && c.k === NV.GLOBAL && ![GV.BPM, GV.SWING, GV.SCALE, GV.ROOT, GV.BEATS, GV.UNIT].includes(c.id)
          && !(c.id >= GV.CHAIN && c.id <= GV.CHPAT))   // (the chain: its own editor)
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
  E.transport = () => memo("transport", () => ({ bpm: gcell(GV.BPM), swing: gcell(GV.SWING), root: gcell(GV.ROOT), scale: gcell(GV.SCALE) }));
  E.sig = () => memo("sig", () => ({ beats: gcell(GV.BEATS), unit: gcell(GV.UNIT) }));
  E.chainCells = () => memo("chain", () => {
    const b = page("GLOBAL").banks.find((x) => x.title === "CHAIN");
    return b ? b.cells : [];
  });

  // ---------------------------------------------------------------- selection, views
  E.on = (type, cb) => { if (type === "render") { subs.add(cb); return () => subs.delete(cb); } return () => {}; };
  E.select = (t, s = 0) => {
    if (t !== E.sel.t) { E.npicks.clear(); if (E.view === "roll") E.picks.clear(); }   // (another track: its own picks)
    setSel(t, s);
    fresh();
    emit("all");
    return run(session.select(E.sel.t, E.sel.s));
  };
  E.setView = (v) => {                                     // (a hold ends; picked notes become picked steps)
    if (!VIEWS.includes(v) || v === E.view) return;
    if (v === "roll" && E.status === "ready" && (E.tracks()[E.sel.t] || {}).kit) { say(`ROLL is for melodic tracks: track ${E.sel.t + 1} is a KIT.`); return; }
    const was = E.view;
    E.view = v; E.hold = null; E.npicks.clear();
    if (v !== "grid") E.sfxSel = null;
    if (was === "punch") { E.punchStop(); run(session.punchArm(false)); }   // (the pads gone: nothing stays held)
    if (v === "punch" && E.status === "ready") run(session.punchArm(true));   // (SCRATCH, BACKSPIN: the pre-roll runs)
    fresh(); emit("all");
  };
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
  E.toggle = (t, s, step, vel = 100) => { E.lastClick = { t, s: Math.max(0, s), step }; return run(session.toggle(t, Math.max(0, s), step, { vel, mark: 1 })); };
  // Delete / Backspace (GRID and ROLL): the picked steps or notes; else what the pointer is over (E.hover, the view's:
  // { t, s, step } or a note's { t, s: 0, step, note }); else the step cursor's step; else the step clicked last, still
  // on. A step goes off as a click turns it off (its fields, notes and locks kept on the FM-1, as the panel's tap); a
  // note goes as ROLL's Delete (the chord's others stay; the last one: the step off). One UNDO a press
  E.hover = null; E.lastClick = null;
  const playing = (x) => !!(x && x.step >= 0 && E.stepAt(x.t, x.s, x.step)?.on);
  E.deleteKey = () => {
    if (E.view === "grid" && E.sfxPicks.size) return E.sfxDeletePicks();          // (the FX lane's picked blocks)
    if (E.view === "grid" && E.sfxSel !== null && entryAt(E.sfxSel)) return E.sfxDelete(E.sfxSel);
    if (E.view === "grid" && E.hover && E.hover.sfx !== undefined && entryAt(E.hover.sfx)) return E.sfxDelete(E.hover.sfx);
    if (E.view === "roll" && E.npicks.size) return E.npickDelete();
    if (E.picks.size) return E.pickDelete();
    const h = E.hover;
    if (h && h.note !== undefined && E.view === "roll") {
      const k = notesAt(h.t, h.step).indexOf(h.note);
      if (k >= 0) return E.rollDelete(h.step, k);
    }
    // (the cursor counts once the arrow keys have moved it: before that it is only where the editor started)
    const cur = !E.cursorUsed ? null : E.view === "roll" ? { ...E.cursor, s: 0, t: E.sel.t } : E.cursor;
    const x = [h && h.note === undefined ? h : null, cur, E.lastClick].find(playing);
    if (!x) { say("Nothing to delete: point at a step that plays, or pick some.", "cool"); return Promise.resolve({ code: 0 }); }
    if (E.hold && E.hold.t === x.t && E.hold.steps.includes(x.step)) E.hold = null;
    say(`Step ${x.step + 1} off.`, "cool");
    return E.toggle(x.t, x.s, x.step);
  };
  E.stepField = (t, s, step, field, v, g) => send(`step:${t}:${s}:${step}:${field}`, g,
    (mark) => session.step(t, Math.max(0, s), step, field, v, { mark }));
  // a step held: its knobs write its locks. Held only while the hand is down on it (sticky false: the hardware's
  // press-and-hold), or sticky (Shift-click, H) until Esc, a click elsewhere, another view or track; the dock says so
  // the whole time. steps: a multi-hold's steps (one track's lane), a knob sets its lock on each
  E.holdStep = (t, s, step, sticky = false, steps = null) => {
    E.hold = { t, s: Math.max(0, s), step, sticky, steps: steps || [step] };
    E.sfxSel = null;
    E.cursor = { t, s: Math.max(0, s), step };
    if (E.sel.t !== t || E.sel.s !== Math.max(0, s)) { E.sel = { t, s: Math.max(0, s) }; run(session.select(t, Math.max(0, s))); }
    fresh();
    emit("all");
  };
  E.release = () => { if (!E.hold) return false; E.hold = null; fresh(); emit("all"); return true; };

  // ---------------------------------------------------------------- picked steps (multi-select)
  // Cmd / Ctrl-click or a Cmd / Ctrl-drag rectangle picks steps (any tracks); then a drag or a key edits them all:
  // VEL / LEN / MICRO by the same amount (clamped), a move by whole steps, Delete, their locks off; Shift-click holds
  // them (one track's lane only) so a knob sets its lock on each. Every such edit is one UNDO
  const pk = (t, s, step) => `${t}:${Math.max(0, s)}:${step}`;
  E.isPicked = (t, s, step) => E.picks.has(pk(t, s, step));
  E.pickList = () => [...E.picks.values()].sort((a, b) => a.t - b.t || a.s - b.s || a.step - b.step);
  E.pickToggle = (t, s, step) => {
    const k = pk(t, s, step);
    if (E.picks.has(k)) E.picks.delete(k); else if (E.stepAt(t, s, step)?.on) E.picks.set(k, { t, s: Math.max(0, s), step });
    emit("all");
  };
  // list: [{ t, s, step }] (only steps that play are picked); add: keep the ones picked already
  E.pickSet = (list, add = false) => {
    if (!add) E.picks.clear();
    for (const x of list) if (E.stepAt(x.t, x.s, x.step)?.on) E.picks.set(pk(x.t, x.s, x.step), { t: x.t, s: Math.max(0, x.s), step: x.step });
    emit("all");
  };
  E.pickClear = () => { if (!E.picks.size && !E.npicks.size) return false; E.picks.clear(); E.npicks.clear(); emit("all"); return true; };
  // Cmd / Ctrl-A: the selected track's (sound's) steps that play on the page on show
  E.pickAll = () => {
    const first = E.shownPage() * PAGE_STEPS, out = [];
    for (let i = first; i < first + PAGE_STEPS; i++) out.push({ t: E.sel.t, s: E.sel.s, step: i });
    E.pickSet(out);
  };
  function prunePicks() {
    for (const [k, x] of E.npicks) if (!notesAt(x.t, x.step).includes(x.note)) E.npicks.delete(k);
    for (const [k, x] of E.picks) if (!E.stepAt(x.t, x.s, x.step)?.on) E.picks.delete(k);
  }
  const lanesOfPicks = () => new Set(E.pickList().map((x) => `${x.t}:${x.s}`));
  const marker = () => { let first = true; return () => { const m1 = first ? 1 : 0; first = false; return m1; }; };
  // one field on every picked step: base (the values when the drag began, by key) + d, clamped; g one gesture
  const FIELD_RANGE = { [SV.VEL]: [1, 127, 1], [SV.LEN]: [1, 128, 2], [SV.MICRO]: [-MICRO_MAX, MICRO_MAX, 3] };
  E.pickBases = (field) => new Map(E.pickList().map((x) => [pk(x.t, x.s, x.step), E.stepAt(x.t, x.s, x.step).st[FIELD_RANGE[field][2]]]));
  E.pickField = (field, bases, d, g) => {
    const [lo, hi] = FIELD_RANGE[field];
    fresh();                                                // (the copy as it is now: earlier moves of this drag included)
    return Promise.all(E.pickList().map((x) => {
      const b = bases.get(pk(x.t, x.s, x.step)), v = Math.max(lo, Math.min(hi, (b || 0) + d)), now = E.stepAt(x.t, x.s, x.step);
      // (a value that does not change sends nothing: the gesture's UNDO mark goes with the first real change)
      return b === undefined || (now && now.st[FIELD_RANGE[field][2]] === v) ? null : E.stepField(x.t, x.s, x.step, field, v, g);
    }));
  };
  // the picked steps off (their locks with them): one UNDO
  E.pickDelete = async () => {
    const list = E.pickList(), mk = marker();
    if (!list.length) return { code: 0 };
    if (E.hold && list.some((x) => x.t === E.hold.t && E.hold.steps.includes(x.step))) E.hold = null;
    const ps = [];
    for (const x of list) {
      if (E.stepAt(x.t, x.s, x.step)?.st[8]) ps.push(run(session.unlockRange(x.t, E.tracks()[x.t].kit ? x.s : -1, x.step, -1, { mark: mk() })));
      ps.push(run(session.toggle(x.t, x.s, x.step, { mark: mk() })));
    }
    E.picks.clear();
    fresh(); emit("all");
    const rs = await Promise.all(ps);
    say(`${list.length} step${list.length > 1 ? "s" : ""} deleted.`, "cool");
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  E.pickLockCount = () => E.pickList().reduce((n, x) => n + (E.stepAt(x.t, x.s, x.step)?.st[8] || 0), 0);
  E.pickClearLocks = async () => {
    const list = E.pickList().filter((x) => E.stepAt(x.t, x.s, x.step)?.st[8]), n = E.pickLockCount(), mk = marker();
    if (!n) { say("No locks on the picked steps.", "cool"); return { code: 0, n: 0 }; }
    const rs = await Promise.all(list.map((x) => run(session.unlockRange(x.t, E.tracks()[x.t].kit ? x.s : -1, x.step, -1, { mark: mk() }))));
    say(`${n} lock${n > 1 ? "s" : ""} cleared on ${E.picks.size} steps.`, "cool");
    return { ...(rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 }), n };
  };
  // Shift-click on a picked step: every picked step held (sticky), one track's lane only
  E.holdPicks = () => {
    const list = E.pickList();
    if (!list.length) return false;
    if (lanesOfPicks().size > 1) { say("Locks on several steps: pick steps of one track (or one drum) only."); return false; }
    E.holdStep(list[0].t, list[0].s, list[0].step, true, list.map((x) => x.step));
    return true;
  };
  // the move of every picked step by d whole steps, wrapping inside each track's LEN: null when it can be made, else
  // the reason (a target that plays and is not one of the steps moving)
  function movePlan(d) {
    const by = new Map();
    for (const x of E.pickList()) { const k = `${x.t}:${x.s}`; if (!by.has(k)) by.set(k, []); by.get(k).push(x); }
    const plans = [];
    for (const xs of by.values()) {
      const { t, s } = xs[0], len = E.grid().tracks[t].len, from = new Set(xs.map((x) => x.step));
      const moves = xs.map((x) => ({ from: x.step, to: (((x.step + d) % len) + len) % len }));
      for (const mv of moves) if (!from.has(mv.to) && E.stepAt(t, s, mv.to)?.on) return { why: `Step ${mv.to + 1} already plays: move onto empty steps.` };
      if (new Set(moves.map((x) => x.to)).size !== moves.length) return { why: "Two steps would land on one: move fewer steps." };
      // an order that never lands on a step still to move (a full turn of the lane is no move at all)
      const order = [], occ = new Set(from), left = moves.filter((x) => x.from !== x.to);
      while (left.length) {
        const i = left.findIndex((x) => !occ.has(x.to));
        if (i < 0) return { why: "Those steps fill the lane: there is nowhere to move them." };
        const [mv] = left.splice(i, 1);
        occ.delete(mv.from); occ.add(mv.to); order.push(mv);
      }
      plans.push({ t, s, kit: E.tracks()[t].kit, order });
    }
    return { plans };
  }
  E.pickMoveCheck = (d) => (d ? movePlan(d).why || null : null);
  // a kit's step has no move of its own on the FM-1: it is copied (fields, locks) onto the empty step, then cleared
  function kitMove(t, s, from, to, mk) {
    const st = E.stepAt(t, s, from).st, locks = st[8] ? m.locks(t, s, from) : [], ps = [];
    if (E.stepAt(t, s, to).st[8]) ps.push(run(session.unlockRange(t, s, to, -1, { mark: mk() })));   // (no frame without locks: no mark lost)
    ps.push(run(session.toggle(t, s, to, { vel: st[1], mark: mk() })));
    for (const [f, v] of [[SV.LEN, st[2]], [SV.MICRO, st[3]], [SV.PROB, st[4]], [SV.COND, st[5]], [SV.RAMP, st[6]],
      [SV.RATCH, ((st[0] >> 3) & 7) + 1], [SV.ACCENT, st[0] & 2 ? 1 : 0]]) ps.push(run(session.step(t, s, to, f, v, { mark: mk() })));
    for (const l of locks) ps.push(run(session.param(t, s, l.pid, to, l.v, { mark: mk() })));
    if (locks.length) ps.push(run(session.unlockRange(t, s, from, -1, { mark: mk() })));
    ps.push(run(session.toggle(t, s, from, { mark: mk() })));
    return ps;
  }
  E.pickMove = async (d) => {
    if (!d || !E.picks.size) return { code: 0 };
    const p = movePlan(d);
    if (p.why) { say(p.why); return { code: -1 }; }
    const mk = marker(), ps = [], moved = [];
    for (const pl of p.plans) {
      for (const mv of pl.order) {
        if (pl.kit) ps.push(...kitMove(pl.t, pl.s, mv.from, mv.to, mk));
        else ps.push(run(session.move(pl.t, mv.from, mv.to, { mark: mk() })));
        fresh();
      }
      const all = E.pickList().filter((x) => x.t === pl.t && x.s === pl.s);
      for (const x of all) { const mv = pl.order.find((y) => y.from === x.step); moved.push({ t: pl.t, s: pl.s, step: mv ? mv.to : x.step }); }
    }
    if (E.hold) E.hold = null;
    E.picks.clear();
    for (const x of moved) E.picks.set(pk(x.t, x.s, x.step), x);
    fresh(); emit("all");
    const rs = await Promise.all(ps);
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  // ROLL: every note of the picked steps (the selected track's) up / down by d semitones; refused past 0..127
  E.pickPitch = async (d) => {
    const t = E.sel.t, list = E.pickList().filter((x) => x.t === t);
    if (!d || !list.length || E.tracks()[t].kit) return { code: 0 };
    const notes = list.map((x) => E.stepAt(t, 0, x.step).st[9] || []);
    if (notes.some((ns) => ns.some((n) => n + d < 0 || n + d > 127))) { say("A note would leave the keyboard (C-1 .. G9)."); return { code: -1 }; }
    const mk = marker(), ps = [];
    list.forEach((x, i) => notes[i].forEach((n, k) => ps.push(run(session.note(t, x.step, k, n + d, { mark: mk() })))));
    fresh(); emit("all");
    const rs = await Promise.all(ps);
    say(`${list.length} step${list.length > 1 ? "s" : ""} ${d > 0 ? "up" : "down"} ${Math.abs(d)}`, "cool");
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  // ---------------------------------------------------------------- ROLL's picked notes
  // The FM-1 keeps each chord note's pitch on its own but one VEL / LEN / MICRO / locks a step: a note picked moves in
  // pitch, is deleted or moves sideways alone; VEL / LEN / MICRO and locks are its step's (the whole chord's).
  // A sideways move of part of a chord goes only onto an empty step (a new step copying the source's VEL LEN MICRO,
  // PROB COND RAMP RATCH ACCENT and locks; the notes left stay); onto a step that plays it is refused (it would change
  // that step's shared VEL and LEN under its own notes). (A step's ARP is not copied: the editor cannot set it.)
  const nk = (t, step, note) => `${t}:${step}:${note}`;
  function notesAt(t, step) { const x = E.stepAt(t, 0, step); return x && x.on ? x.st[9] || [] : []; }
  E.notesAt = notesAt;
  const syncSteps = () => { E.picks.clear(); for (const x of E.npicks.values()) E.picks.set(pk(x.t, 0, x.step), { t: x.t, s: 0, step: x.step }); };
  E.isNotePicked = (t, step, note) => E.npicks.has(nk(t, step, note));
  E.npickList = () => [...E.npicks.values()].sort((a, b) => a.step - b.step || a.note - b.note);
  // list: [{ t, step, note }] (notes that are there only); add: keep the ones picked already
  E.npickSet = (list, add = false) => {
    if (!add) E.npicks.clear();
    for (const x of list) if (notesAt(x.t, x.step).includes(x.note)) E.npicks.set(nk(x.t, x.step, x.note), { t: x.t, step: x.step, note: x.note });
    syncSteps(); emit("all");
  };
  E.npickToggle = (t, step, note) => {
    const k = nk(t, step, note);
    if (E.npicks.has(k)) E.npicks.delete(k); else if (notesAt(t, step).includes(note)) E.npicks.set(k, { t, step, note });
    syncSteps(); emit("all");
  };
  // how many notes share the step's fields with the picked notes' (the most of any picked step)
  E.chordOfPicks = () => Math.max(0, ...E.npickList().map((x) => notesAt(x.t, x.step).length));
  // the picked notes' steps, grouped: { step, picked: [notes], all: [notes] }
  const npGroups = () => {
    const by = new Map(), t = E.sel.t;
    for (const x of E.npickList()) if (x.t === t) { if (!by.has(x.step)) by.set(x.step, []); by.get(x.step).push(x.note); }
    return [...by].map(([step, picked]) => ({ step, picked, all: notesAt(t, step) }));
  };
  // pitch: the picked notes alone, up / down by d (a note onto another of its step's: refused)
  // null when the picked notes can go d semitones (a drag's preview asks on each row), else why not
  E.npickPitchCheck = (d) => {
    for (const g of npGroups()) {
      if (g.picked.some((n) => n + d < 0 || n + d > 127)) return "A note would leave the keyboard (C-1 .. G9).";
      if (g.picked.some((n) => g.all.includes(n + d) && !g.picked.includes(n + d))) return `Step ${g.step + 1} has ${noteName(g.picked.find((n) => g.all.includes(n + d) && !g.picked.includes(n + d)) + d)} already.`;
    }
    return null;
  };
  E.npickPitch = async (d) => {
    const t = E.sel.t, gs = npGroups();
    if (!d || !gs.length) return { code: 0 };
    const why = E.npickPitchCheck(d);
    if (why) { say(why); return { code: -1 }; }
    const mk = marker(), ps = [];
    for (const g of gs) {
      const order = [...g.picked].sort((a, b) => (d > 0 ? b - a : a - b));   // (no note passes through another's pitch)
      for (const n of order) ps.push(run(session.note(t, g.step, g.all.indexOf(n), n + d, { mark: mk() })));
    }
    const moved = E.npickList().map((x) => ({ ...x, note: x.t === t ? x.note + d : x.note }));
    E.npicks.clear(); for (const x of moved) E.npicks.set(nk(x.t, x.step, x.note), x);
    syncSteps(); fresh(); emit("all");
    const rs = await Promise.all(ps);
    say(`${moved.length} note${moved.length > 1 ? "s" : ""} ${d > 0 ? "up" : "down"} ${Math.abs(d)}`, "cool");
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  // Delete: the picked notes off; a step whose every note is picked goes off (its locks with it). One UNDO
  E.npickDelete = async () => {
    const t = E.sel.t, gs = npGroups(), mk = marker(), ps = [];
    if (!gs.length) return { code: 0 };
    let n = 0;
    for (const g of gs) {
      n += g.picked.length;
      if (g.picked.length >= g.all.length) {
        if (E.hold && E.hold.t === t && E.hold.steps.includes(g.step)) E.hold = null;
        if (E.stepAt(t, 0, g.step).st[8]) ps.push(run(session.unlockRange(t, -1, g.step, -1, { mark: mk() })));
        ps.push(run(session.toggle(t, 0, g.step, { mark: mk() })));
      } else for (const k of g.picked.map((x) => g.all.indexOf(x)).sort((a, b) => b - a)) ps.push(run(session.note(t, g.step, k, 255, { mark: mk() })));
    }
    E.npicks.clear(); E.picks.clear(); fresh(); emit("all");
    const rs = await Promise.all(ps);
    say(`${n} note${n > 1 ? "s" : ""} deleted.`, "cool");
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  // sideways by d steps (wrapping inside LEN): a whole step moves as a step; part of a chord only onto an empty step
  function nmovePlan(d) {
    const t = E.sel.t, len = E.grid().tracks[t].len, gs = npGroups(), to = (s0) => (((s0 + d) % len) + len) % len;
    const whole = gs.filter((g) => g.picked.length >= g.all.length), part = gs.filter((g) => g.picked.length < g.all.length);
    const moving = new Set(whole.map((g) => g.step)), targets = gs.map((g) => to(g.step));
    if (new Set(targets).size !== targets.length) return { why: "Two steps would land on one: move fewer notes." };
    for (const g of part) {
      const tg = to(g.step);
      if (E.stepAt(t, 0, tg)?.on || moving.has(tg) || gs.some((x) => x.step === tg))
        return { why: `Step ${tg + 1} plays: part of a chord moves only onto an empty step (the chord shares one VEL and LEN).` };
    }
    for (const g of whole) { const tg = to(g.step); if (!moving.has(tg) && E.stepAt(t, 0, tg)?.on) return { why: `Step ${tg + 1} already plays: move onto empty steps.` }; }
    const order = [], occ = new Set(moving), left = whole.map((g) => ({ from: g.step, to: to(g.step) })).filter((x) => x.from !== x.to);
    while (left.length) {
      const i = left.findIndex((x) => !occ.has(x.to));
      if (i < 0) return { why: "Those steps fill the lane: there is nowhere to move them." };
      const [mv] = left.splice(i, 1); occ.delete(mv.from); occ.add(mv.to); order.push(mv);
    }
    return { t, order, part: part.map((g) => ({ ...g, to: to(g.step) })) };
  }
  E.npickMoveCheck = (d) => (d ? nmovePlan(d).why || null : null);
  E.npickMove = async (d) => {
    if (!d || !E.npicks.size) return { code: 0 };
    const p = nmovePlan(d);
    if (p.why) { say(p.why); return { code: -1 }; }
    const { t } = p, mk = marker(), ps = [];
    for (const g of p.part) {                               // (first: their targets are empty and nothing else lands there)
      const st = E.stepAt(t, 0, g.step).st, locks = st[8] ? m.locks(t, 0, g.step) : [];
      ps.push(run(session.addNote(t, g.to, g.picked[0], { mark: mk() })));
      for (const n of g.picked.slice(1)) ps.push(run(session.addNote(t, g.to, n, { mark: mk() })));
      for (const [f, v] of [[SV.VEL, st[1]], [SV.LEN, st[2]], [SV.MICRO, st[3]], [SV.PROB, st[4]], [SV.COND, st[5]], [SV.RAMP, st[6]],
        [SV.RATCH, ((st[0] >> 3) & 7) + 1], [SV.ACCENT, st[0] & 2 ? 1 : 0], [SV.SLIDE, st[0] & 64 ? 1 : 0]]) ps.push(run(session.step(t, 0, g.to, f, v, { mark: mk() })));
      for (const l of locks) ps.push(run(session.param(t, 0, l.pid, g.to, l.v, { mark: mk() })));
      for (const k of g.picked.map((x) => g.all.indexOf(x)).sort((a, b) => b - a)) ps.push(run(session.note(t, g.step, k, 255, { mark: mk() })));
      fresh();
    }
    for (const mv of p.order) { ps.push(run(session.move(t, mv.from, mv.to, { mark: mk() }))); fresh(); }
    const len = E.grid().tracks[t].len, moved = E.npickList().map((x) => ({ ...x, step: x.t === t ? (((x.step + d) % len) + len) % len : x.step }));
    if (E.hold) E.hold = null;
    E.npicks.clear(); for (const x of moved) E.npicks.set(nk(x.t, x.step, x.note), x);
    syncSteps(); fresh(); emit("all");
    const rs = await Promise.all(ps);
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  // MICRO of every picked step one unit earlier / later: one UNDO a press
  E.pickNudge = (d) => { const g = E.gesture(); return E.pickField(SV.MICRO, E.pickBases(SV.MICRO), d, g); };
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
    if (c.k === -2) return fxSet(c, v, g);                 // (a punch-in's value, a lane entry's, the target)
    const { t, s, step } = at || target(c);
    v = Math.round(Math.max(c.lo, Math.min(c.hi, v)));
    if (c.k === NV.TRACK && (c.id === TV.LEN || c.id === TV.SPEED || c.id === TV.RESET) && E.scopeAll())
      say(`SCOPE ALL: ${c.label} changes on every track.`, "cool");
    if (c.mixer) return send(`mix:${t}:${c.pid}`, g, (mark) => session.param(t, 0, c.pid, -1, v, { mark }));
    if (!at && step >= 0) E.hold.edits = (E.hold.edits || 0) + 1;   // (a press-and-hold that edited: not a click)
    if (!at && step >= 0 && E.hold.steps.length > 1) {      // (a multi-hold: the lock or field on every held step, one UNDO)
      g = g || E.gesture();
      if (c.k === NV.PARAM && g.first) {                    // (LOCKS FULL: said once before anything is sent)
        const need = E.hold.steps.filter((st) => !m.locks(t, s, st).some((x) => x.pid === c.id)).length, gr = E.grid();
        if (gr.nlock + need > gr.locksMax) { say(`LOCKS FULL: ${need} more locks don't fit (${gr.nlock}/${gr.locksMax} used).`); return Promise.resolve({ code: -1 }); }
      }
      const all = E.hold.steps.map((st) => send(cellKey(c, t, s, st), g, (mark) => session.set(c.k, c.id, t, s, st, v, { mark })));
      return Promise.all(all).then((rs) => rs.find((r) => r && r.code !== 0 && r.code !== 1) || rs[0]);
    }
    return send(cellKey(c, t, s, step), g, (mark) => session.set(c.k, c.id, t, s, step, v, { mark }));
  };
  // reset (Alt-click, the menu): a held step's lock comes off; else back to the default (none: nothing happens)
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
    const textOf = c.fmt || ((v) => m.text(kind, id, t, s, v));
    if (!textOf(c.lo)) return Math.round(Math.max(c.lo, Math.min(c.hi, want)));
    let best = null, bd = Infinity;
    for (let v = c.lo; v <= c.hi; v++) {
      const n = parseValue(textOf(v));
      if (n === null) continue;
      const d = Math.abs(n - want);
      if (d < bd) { bd = d; best = v; }
    }
    return best;
  };
  E.typeCell = (c, text, at = null) => {
    const v = E.valueOf(c, text, at);
    if (v === null) { say(`${c.label}: type a value like ${c.text}.`); return Promise.resolve({ code: -1 }); }
    if (!c.list && (v === c.lo || v === c.hi)) {           // (past the range: held to its end, and said)
      const { t, s } = at || target(c), shown = (c.fmt ? c.fmt(v) : m.text(c.mixer ? NV.PARAM : c.k, c.mixer ? c.pid : c.id, t, s, v)) || String(v);
      if (parseValue(shown) !== parseValue(text)) say(`${c.label}: ${String(text).trim()} is out of range, set to ${shown}.`, "cool");
    }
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
  // DOUBLE (the panel's, run on the copy and sent as its bytes: one UNDO): track t, or every track with SCOPE ALL.
  // A track over 32 steps cannot (64 STEPS MAX); the locks it copies must fit the pool (LOCKS FULL): both said first
  // ½: the track's LEN halved (ceil, 1 at least) through LEN's own path (SCOPE ALL: every track to it, as LEN): the
  // steps past it are kept by the FM-1 (dim, back when LEN grows), said the first time
  E.halve = (t) => {
    const len = E.grid().tracks[t].len, to = Math.max(1, Math.ceil(len / 2));
    if (len <= 1) { say(`Track ${t + 1} is 1 step: nothing to halve.`); return Promise.resolve({ code: -1 }); }
    const r = E.setLen(t, to, E.gesture());
    say(`${E.scopeAll() ? "ALL " : ""}LEN ${to}${!E.halveTold ? ` · steps ${to + 1}-${len} kept (dim; they come back when LEN grows)` : ""}${E.scopeAll() ? " (SCOPE ALL: every track)" : ""}`, "cool");
    E.halveTold = true;
    return r;
  };
  E.double = (t) => {
    const all = E.scopeAll(), g = E.grid(), ts = all ? g.tracks.map((x) => x.t) : [t], can = ts.filter((k) => g.tracks[k].len <= 32);
    if (!can.length) { say(all ? "64 STEPS MAX: every track is over 32 steps, doubled it would pass 64." : `64 STEPS MAX: track ${t + 1} is ${g.tracks[t].len} steps, doubled it would pass 64.`); return Promise.resolve({ code: -1 }); }
    let need = 0;
    for (const k of can) {
      const len = g.tracks[k].len;
      for (const ln of g.tracks[k].lanes) for (let i = 0; i < 2 * len; i++) need += (i < len ? 1 : -1) * (ln.steps[i][8] || 0);
    }
    if (g.nlock + need > g.locksMax) { say(`LOCKS FULL: doubling needs ${need} more locks (${g.nlock}/${g.locksMax} used).`); return Promise.resolve({ code: -1 }); }
    const len0 = g.tracks[t].len;
    return run(session.double(all ? g.tracks.length : t, { mark: 1 })).then((r) => {
      if (r && (r.code === 0 || r.code === 1))
        say(all ? (can.length === ts.length ? "SCOPE ALL: doubled all tracks." : `SCOPE ALL: doubled ${can.length} tracks (the rest are over 32 steps).`) : `Track ${t + 1} doubled: ${len0} to ${len0 * 2} steps.`, "cool");
      return r;
    });
  };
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
  // ghost notes: the other melodic tracks' notes under the shown steps, placed by time. The shown steps are the edited
  // track's first pass (step i at i / SPEED 16ths from the pattern's start); a ghost track's step j sounds at j / its
  // SPEED, from the start again at each RESET (16ths), its LEN looping. A SPEED the list does not name is skipped;
  // SWING and the ghost's own MICRO beyond the step are not drawn (only placed by MICRO). Kits never ghost.
  E.setGhost = (o) => { Object.assign(E.ghost, o); fresh(); emit("all"); };
  E.ghostTracks = () => E.tracks().map((x, t) => ({ t, name: x.name, kit: x.kit })).filter((x) => !x.kit && x.t !== E.sel.t);
  E.rollGhosts = () => memo("ghosts", () => {
    const R = E.roll();
    if (R.kit || !E.ghost.on) return [];
    const g = E.grid(), trs = E.tracks(), se = SPEED_OF[g.tracks[R.t].speed] || 1;
    const T0 = R.first / se, T1 = (R.first + R.n) / se, out = [];
    for (const gt of g.tracks) {
      const info = trs[gt.t], sg = SPEED_OF[gt.speed];
      if (gt.t === R.t || info.kit || !sg || (E.ghost.t >= 0 && gt.t !== E.ghost.t)) continue;
      const ln = gt.lanes[0], len = gt.len || 16, r = gt.reset;
      for (let seg = r ? Math.floor(T0 / r) * r : 0; seg < T1; seg = r ? seg + r : T1) {
        const end = r ? seg + r : Infinity;
        for (let j = Math.max(0, Math.ceil((T0 - seg) * sg - 1e-9)); ; j++) {
          const tm = seg + j / sg;
          if (tm >= T1 || tm >= end) break;
          const i = j % len;
          if (ln.trig[i] !== "1") continue;
          const st = ln.steps[i], x = tm * se - R.first + ((st[3] / 24) * se) / sg, w = ((st[2] / 8) * se) / sg;
          for (const note of st[9] || []) out.push({ t: gt.t, name: info.name, note, x, w });
        }
      }
    }
    return out;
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
    if (E.hold && E.hold.t === t && E.hold.step === from) E.hold = { ...E.hold, step: to, steps: [to] };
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

  // ---------------------------------------------------------------- the FX lane (GRID): the playing pattern's step-FX lane
  // The FM-1's rules (core_sfx_put): one entry a step (another one there is replaced), 64 steps on the pattern's master
  // length (the longest track), an entry lasts len quarter steps (255 at most: 63 whole steps here), a later entry of
  // the same punch-in cuts an earlier one, and an entry put over its own punch-in's entries takes them in. The editor
  // runs those very calls on the copy and sends the entries as one POKE (one UNDO an action); a move or a resize that
  // would replace another entry or take one in is refused, said once, and snaps back
  E.punchTable = () => memo("ptable", () => m.punchTable());
  const pname = (id) => (E.punchTable().list[id] || { name: "?" }).name;
  E.punchName = pname;
  E.punchColour = (id) => FAMILY[FXP_FAMILY[id] || "time"].colour;
  E.pins = () => memo("pins", () => m.pins());
  E.fxLane = () => memo("fxlane", () => {
    const g = E.grid(), ml = g.plen, len = ml > 64 ? 64 : ml || 16, entries = [];
    g.sfx.forEach((e, step) => {
      if (!e[0] || e[0] > 32) return;
      const id = e[0] - 1, q = e[1] || SFX_UNIT;
      let end = step + q / SFX_UNIT;
      for (let t = step + 1; t < Math.min(Math.ceil(end), len); t++) if (g.sfx[t][0] === e[0]) { end = t; break; }   // (cut where its own next one engages)
      entries.push({ step, id, len: q, span: q / SFX_UNIT, steps: Math.max(1, Math.ceil(q / SFX_UNIT)), end, v: e.slice(2, 6),
        name: pname(id), family: FXP_FAMILY[id], colour: E.punchColour(id) });
    });
    return { len, entries };
  });
  const entryAt = (step) => E.fxLane().entries.find((x) => x.step === step) || null;
  // the FX lane open: a row for each punch-in with entries in this pattern (and each one + ADD asked for), in the
  // firmware's order (PAGE 1, then PAGE 2); closed: one row, every entry
  E.fxRows = () => [...new Set([...E.fxLane().entries.map((x) => x.id), ...E.fxAdded])].sort((a, b) => a - b);
  E.toggleFxOpen = () => { E.fxOpen = !E.fxOpen; if (E.fxOpen) fxOpenSet.add(1); else fxOpenSet.delete(1); keep("r10e.fxOpen", fxOpenSet); emit("all"); };
  E.fxAddRow = (id) => {
    if (id < 0 || id > 31) return;
    E.fxAdded.add(id);
    if (!E.fxOpen) E.toggleFxOpen(); else emit("all");
    say(`${pname(id)}: a row of its own. Click or drag across its steps to place it.`, "cool");
  };
  E.sfxEntry = entryAt;
  E.sfxPick = (step) => { E.sfxSel = step === null || entryAt(step) ? step : null; if (E.sfxSel !== null) { E.hold = null; E.picks.clear(); E.npicks.clear(); } emit("all"); };
  function pruneSfx() { if (E.sfxSel !== null && !entryAt(E.sfxSel)) E.sfxSel = null; for (const st of [...E.sfxPicks]) if (!entryAt(st)) E.sfxPicks.delete(st); }
  // the FM-1's rule: one entry a step (pattern_t.sfx[64]): one punch-in can start on a step, others may overlap after it
  const startsWhy = (step, there) => `Step ${step + 1} already starts ${there.name}: one punch-in can start on a step (they may overlap after it).`;
  const spanText = (a, n) => (n > 1 ? `steps ${a + 1}-${a + n}` : `step ${a + 1}`);
  // why an entry of id over [start, start + steps) cannot stand (null: it can); self: the entry being moved (its step)
  function sfxWhy(id, start, steps, self = -1) {
    const L = E.fxLane();
    if (start < 0 || start + steps > L.len) return `Past the FX lane's end: it is ${L.len} steps (the longest track).`;
    if (steps > SFX_SPAN_MAX) return `SPAN ${SFX_SPAN_MAX} MAX: an entry lasts ${SFX_SPAN_MAX} steps at most.`;
    const there = entryAt(start);
    if (there && there.step !== self) return startsWhy(start, there);
    const inside = L.entries.find((x) => x.step !== self && x.id === id && x.step > start && x.step < start + steps);
    if (inside) return `It would run over the ${inside.name} on step ${inside.step + 1}.`;
    return null;
  }
  E.sfxMoveCheck = (step, to) => { const e = entryAt(step); return !e || to === step ? null : sfxWhy(e.id, to, e.steps, step); };
  E.sfxSpanCheck = (step, start, steps) => { const e = entryAt(step); return !e ? null : steps < 1 ? "SPAN 1 at least." : sfxWhy(e.id, start, steps, step); };
  // a new entry over steps a..b (a click: a == b) of punch-in id (a step holding another one: replaced, as the panel)
  E.sfxAdd = async (a, b, id) => {
    fresh();                                                // (the copy as it is now: an edit just made included)
    const s0 = Math.min(a, b), n = Math.abs(b - a) + 1, L = E.fxLane();
    if (s0 + n > L.len) { say(`Past the FX lane's end: it is ${L.len} steps (the longest track).`); return { code: -1 }; }
    if (n > SFX_SPAN_MAX) { say(`SPAN ${SFX_SPAN_MAX} MAX: an entry lasts ${SFX_SPAN_MAX} steps at most.`); return { code: -1 }; }
    const was = entryAt(s0), took = L.entries.filter((x) => x.id === id && x.step > s0 && x.step < s0 + n);
    if (was && was.id !== id) { say(startsWhy(s0, was)); return { code: -1 }; }
    const r = await run(session.sfxSet(-1, s0, id, n * SFX_UNIT, { mark: 1 }));
    if (r && (r.code === 0 || r.code === 1)) {
      E.sfxSel = s0;
      say(`${pname(id)} on ${spanText(s0, n)}${took.length ? ` (taking in the ${pname(id)} on step ${took.map((x) => x.step + 1).join(", ")})` : ""}.`, "cool");
      emit("all");
    }
    return r;
  };
  E.sfxMove = (step, to) => {
    fresh();
    const e = entryAt(step), why = E.sfxMoveCheck(step, to);
    if (!e || to === step) return Promise.resolve({ code: 0 });
    if (why) { say(why); return Promise.resolve({ code: -1 }); }
    E.sfxSel = to;
    return run(session.sfxSet(step, to, e.id, e.len, { mark: 1 }));
  };
  // its first step and how many steps (a whole-step length: a recorded entry's quarter steps become whole ones)
  E.sfxResize = (step, start, steps) => {
    fresh();
    const e = entryAt(step), why = E.sfxSpanCheck(step, start, steps);
    if (!e || (start === step && steps * SFX_UNIT === e.len)) return Promise.resolve({ code: 0 });
    if (why) { say(why); return Promise.resolve({ code: -1 }); }
    E.sfxSel = start;
    return run(session.sfxSet(step, start, e.id, steps * SFX_UNIT, { mark: 1 }));
  };
  // another punch-in for the entry (its values the project's for that one, as the panel's tap places it)
  E.sfxType = (step, id) => {
    fresh();
    const e = entryAt(step);
    if (!e || e.id === id) return Promise.resolve({ code: 0 });
    const inside = E.fxLane().entries.find((x) => x.id === id && x.step > step && x.step < step + e.steps);
    if (inside) { say(`It would run over the ${inside.name} on step ${inside.step + 1}.`); return Promise.resolve({ code: -1 }); }
    say(`Step ${step + 1}: ${e.name} to ${pname(id)}.`, "cool");
    return run(session.sfxSet(step, step, id, e.len, { mark: 1 }));
  };
  // a click on a block (no drag): on its first step it goes (a toggle, as a GRID step); further in, it is selected
  E.sfxClick = (step, at) => (at === step ? E.sfxDelete(step) : (E.sfxPick(step), Promise.resolve({ code: 0 })));
  // picked blocks (Cmd / Ctrl-click, or the grid's Cmd-drag rectangle): Delete takes them all (one UNDO)
  E.sfxPicks = new Set();
  E.sfxPickToggle = (step) => { if (E.sfxPicks.has(step)) E.sfxPicks.delete(step); else if (entryAt(step)) E.sfxPicks.add(step); emit("all"); };
  E.sfxDeletePicks = async () => {
    fresh();
    const list = [...E.sfxPicks].filter((st) => entryAt(st)).sort((a, b) => a - b), mk = marker();
    E.sfxPicks.clear();
    if (!list.length) return { code: 0 };
    if (list.includes(E.sfxSel)) E.sfxSel = null;
    const names = list.map((st) => entryAt(st).name);
    const rs = await Promise.all(list.map((st) => run(session.sfxDel(st, { mark: mk() }))));
    say(`${list.length > 1 ? `${list.length} step FX` : names[0]} deleted.`, "cool");
    emit("all");
    return rs.find((r) => r && r.code !== 0 && r.code !== 1) || { code: 0 };
  };
  E.sfxDelete = (step) => {
    fresh();
    const e = entryAt(step);
    if (!e) return Promise.resolve({ code: 0 });
    if (E.sfxSel === step) E.sfxSel = null;
    say(`${e.name} on ${spanText(step, e.steps)} deleted.`, "cool");
    return run(session.sfxDel(step, { mark: 1 }));
  };
  // a punch-in's knobs as cells (closed up over an empty slot, as the panel's K1-K4): v the value now; sfx / pin says
  // what they edit (the lane entry's own values, or the project's); fmt: the value as its knob shows it
  function knobCells(id, vals, what) {
    const T = E.punchTable().list[id];
    if (!T) return [];
    return T.k.map((k, i) => ({ k: -2, id: k.slot, label: `K${i + 1} ${k.label}`, lo: k.lo, hi: k.hi, def: k.def, used: 1,
      v: vals[k.slot], text: m.pinText(id, k.slot, vals[k.slot]), list: k.list, fmt: (v) => m.pinText(id, k.slot, v), ...what }));
  }
  E.sfxCells = (step) => { const e = entryAt(step); return e ? knobCells(e.id, e.v.map((b, k) => b + ((E.punchTable().list[e.id].k.find((x) => x.slot === k) || { lo: 0 }).lo)), { sfx: { step, id: e.id } }) : []; };
  E.pinCells = (id) => knobCells(id, E.pins().pins[id] || [0, 0, 0, 0], { pin: { id } });
  // the punch-ins' target (the project's: MASTER or a track; ALGORITHM in the panel's layer): a grouped picklist
  E.targetCell = () => {
    const trs = E.tracks(), v = E.pins().target;
    const list = [[0, "MASTER", ""], ...trs.map((x) => [x.t + 1, `TRACK ${x.t + 1} ${x.short || x.name}`, "TRACKS"])];
    return { k: -2, id: 0, label: "TARGET", lo: 0, hi: 12, def: 0, used: 1, v, text: list[v] ? list[v][1] : "MASTER", list, target: true };
  };
  // a value the hand wants on a lane entry, a punch-in or the target (one UNDO a gesture; a knob turned while the FM-1
  // records a take marks nothing: the take is one UNDO)
  function fxSet(c, v, g) {
    v = Math.round(Math.max(c.lo, Math.min(c.hi, v)));
    if (c.target) return run(session.pinTarget(v, { mark: 1 }));
    if (c.sfx) return send(`sfxv:${c.sfx.step}:${c.id}`, g, (mark) => session.sfxValue(c.sfx.step, c.id, v, { mark }));
    const ed = E.follow && E.follow.ed, take = !!(ed && ed.rec && E.playing());
    return send(`pin:${c.pin.id}:${c.id}`, g, (mark) => session.pinValue(c.pin.id, c.id, v, { mark: take ? 0 : mark }));
  }
  E.fxSet = fxSet;

  // ---------------------------------------------------------------- PUNCH: the 32 punch-ins as pads, live
  // A pad held is a key of the FM-1's punch-in layer held (ED_V_PUNCH): it sounds while held, with the project's values
  // (K1-K4 below the pads, live), on the TARGET; REC on the FM-1 while it plays records it into the FX lane. LATCH: a
  // click holds a pad until it is clicked again. The FM-1's screen and pages stay as they are. Leaving PUNCH, closing
  // the page or pulling the cable lets everything go (the FM-1 lets go of what the editor held when its lease ends)
  E.punch = async (id, on) => {
    if (on) { E.held.add(id); E.pinSel = id; } else E.held.delete(id);
    emit("all");
    const r = await session.punch(id, on);
    if (r.code === session.P.A.UNKNOWN) { E.held.clear(); say("Live punch-ins need r10.groove 0.5.0 of 2026-12-07 or later on the FM-1: UPDATE it."); }
    else if (r.code !== 0 && r.code !== 1 && r.text) { if (on) E.held.delete(id); say(r.text); }
    emit("all");
    return r;
  };
  E.punchPress = (id) => (E.latch && E.held.has(id) ? E.punch(id, false) : E.punch(id, true));
  E.punchRelease = (id) => (!E.latch && E.held.has(id) ? E.punch(id, false) : Promise.resolve({ code: 0 }));
  E.punchStop = () => Promise.all([...E.held].map((id) => E.punch(id, false)));
  E.setLatch = (on) => { E.latch = !!on; if (!E.latch) E.punchStop(); emit("all"); };
  E.setPunchPage = (p) => { E.punchPage = p ? 1 : 0; emit("all"); };
  E.pinSelect = (id) => { E.pinSel = id; emit("all"); };

  // ---------------------------------------------------------------- the keyboard
  // space PLAY / STOP; 1-9 0 - = a track; up / down a track (a kit's sounds); left / right the step; Enter the step
  // on / off; H hold it (its locks on the panel, until H or Esc); M mute, S solo; G P X T D the views; Cmd / Ctrl-Z
  // UNDO; Cmd / Ctrl-A picks the page's steps, Cmd / Ctrl-D none; Esc lets a held step go, then the picked steps. ev: { code, key, shiftKey, metaKey, ctrlKey, altKey, repeat }
  E.key = (ev) => {
    const mod = ev.metaKey || ev.ctrlKey;
    if (E.confirm) {                                        // (a question standing: Enter yes, anything else no)
      if (ev.code === "Enter" || ev.code === "NumpadEnter") { const f = E.confirm; unask(); f(); return true; }
      unask();
      if (ev.code === "Escape") return true;
    }
    if (mod && ev.code === "KeyZ" && !ev.shiftKey) { if (ready()) E.undo(); return true; }
    if (mod && !ev.altKey && ev.code === "KeyA" && (E.view === "grid" || E.view === "roll") && E.status === "ready") {
      if (E.view === "roll" && !E.tracks()[E.sel.t].kit) {    // (ROLL: every note on the page)
        const f = E.shownPage() * PAGE_STEPS, out = [];
        for (let i = f; i < f + PAGE_STEPS; i++) for (const n of notesAt(E.sel.t, i)) out.push({ t: E.sel.t, step: i, note: n });
        E.npickSet(out);
      } else E.pickAll();
      return true;
    }
    if (mod && !ev.altKey && ev.code === "KeyD") { E.pickClear(); return true; }
    // ROLL: Cmd / Ctrl + Up / Down the previous / next melodic track (kits skipped: their drums are the GRID's)
    if (mod && !ev.altKey && E.view === "roll" && (ev.code === "ArrowUp" || ev.code === "ArrowDown") && E.status === "ready") {
      const mel = E.tracks().map((x, t) => (x.kit ? -1 : t)).filter((t) => t >= 0);
      const i = mel.indexOf(E.sel.t), n = mel[(Math.max(0, i) + (ev.code === "ArrowUp" ? -1 : 1) + mel.length) % mel.length];
      if (n !== undefined && n !== E.sel.t) E.select(n, 0);
      return true;
    }
    // picked steps: Shift + Left / Right moves them a step, Alt + Left / Right their MICRO, Delete / Backspace takes
    // them off; in ROLL Up / Down their notes a semitone (Shift: an octave)
    // the FX lane: Delete / Backspace its picked blocks, the selected one, or the one under the pointer; Esc lets go
    if (!mod && E.status === "ready" && E.view === "grid" && (E.sfxSel !== null || E.sfxPicks.size || (E.hover && E.hover.sfx !== undefined))) {
      if ((ev.code === "Backspace" || ev.code === "Delete") && !ev.altKey && !ev.shiftKey) { E.deleteKey(); return true; }
      if (ev.code === "Escape" && (E.sfxSel !== null || E.sfxPicks.size)) { E.sfxPicks.clear(); E.sfxPick(null); return true; }
    }
    if (E.npicks.size && !mod && E.status === "ready" && E.view === "roll") {   // (ROLL's picked notes)
      const lr = ev.code === "ArrowLeft" ? -1 : ev.code === "ArrowRight" ? 1 : 0, ud = ev.code === "ArrowUp" ? 1 : ev.code === "ArrowDown" ? -1 : 0;
      if (lr && ev.shiftKey && !ev.altKey) { E.npickMove(lr); return true; }
      if (lr && ev.altKey && !ev.shiftKey) { E.pickNudge(lr); return true; }
      if (ud && !ev.altKey) { E.npickPitch(ud * (ev.shiftKey ? 12 : 1)); return true; }
      if ((ev.code === "Backspace" || ev.code === "Delete") && !ev.altKey && !ev.shiftKey) { E.npickDelete(); return true; }
    }
    if (E.picks.size && !mod && E.status === "ready" && (E.view === "grid" || E.view === "roll")) {
      const lr = ev.code === "ArrowLeft" ? -1 : ev.code === "ArrowRight" ? 1 : 0, ud = ev.code === "ArrowUp" ? 1 : ev.code === "ArrowDown" ? -1 : 0;
      if (lr && ev.shiftKey && !ev.altKey) { E.pickMove(lr); return true; }
      if (lr && ev.altKey && !ev.shiftKey) { E.pickNudge(lr); return true; }
      if (ud && E.view === "roll" && !ev.altKey) { E.pickPitch(ud * (ev.shiftKey ? 12 : 1)); return true; }
      if ((ev.code === "Backspace" || ev.code === "Delete") && !ev.altKey && !ev.shiftKey) { E.pickDelete(); return true; }
    }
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
    if (ev.code === "Escape") return E.release() || E.pickClear();   // (a hold first, then the picked steps)
    if (ev.shiftKey && ev.code === "KeyD" && (E.view === "grid" || E.view === "roll")) { if (E.status === "ready" && !ev.repeat) E.double(E.sel.t); return true; }   // (Shift + D: DOUBLE)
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
      E.cursorUsed = true;
      const cp = Math.floor(E.cursor.step / PAGE_STEPS);   // (the cursor's page on show: by hand)
      if (cp !== E.shownPage()) { E.followPages = false; if (E.view === "roll") E.rollPage = cp; else E.page = cp; fresh(); }
      if (E.hold) E.holdStep(E.sel.t, E.sel.s, E.cursor.step, E.hold.sticky); else emit("all");
      return true;
    }
    if (ev.code === "BracketLeft" || ev.code === "BracketRight" || ev.code === "PageUp" || ev.code === "PageDown") {
      E.setPage(E.shownPage() + (ev.code === "BracketLeft" || ev.code === "PageUp" ? -1 : 1));
      return true;
    }
    if (ev.code === "Enter" && !ev.repeat) { E.toggle(E.sel.t, E.sel.s, E.cursor.step); return true; }
    if ((ev.code === "Backspace" || ev.code === "Delete") && !ev.shiftKey && (E.view === "grid" || E.view === "roll")) { E.deleteKey(); return true; }
    if (ev.code === "KeyH" && ev.shiftKey && !ev.repeat && (E.view === "grid" || E.view === "roll")) { E.halve(E.sel.t); return true; }   // (Shift + H: ½)
    if (ev.code === "KeyH" && !ev.repeat && (E.view === "grid" || E.view === "roll")) { if (E.hold) E.release(); else E.holdStep(E.sel.t, E.sel.s, E.cursor.step, true); return true; }
    if (ev.code === "KeyM" && !ev.repeat) { E.mute(E.sel.t, E.tracks()[E.sel.t].kit ? E.sel.s : -1); return true; }
    if (ev.code === "KeyS" && !ev.repeat) { E.solo(E.sel.t, E.tracks()[E.sel.t].kit ? E.sel.s : -1); return true; }
    return false;
  };

  E.close = () => { if (E.held.size) E.punchStop(); for (const o of offs) o(); if (noticeT !== null) clearT(noticeT); subs.clear(); };
  E.status = session.state.status === "readonly" ? "update" : session.state.status;
  return E;
}

export { NV, SV, TV, PID };
