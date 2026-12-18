// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The copy of the machine (firmware 0.5.0): the firmware's own C in WebAssembly (tools/edit_wasm.c, built by
// tools/build_wasm.sh --edit into edit.js + edit.wasm beside this file). It holds what the FM-1 sends (its regions),
// answers what a view shows, and turns an edit into the frames that make it on the FM-1.
//   const m = await loadModel();                    // (or loadModel({ factory, role: 1 }): the tests' stand-in FM-1)
//   m.write(region, off, bytes); m.sync(pattern)    // what the FM-1 sent
//   m.tracks(), m.grid(), m.pages(t, s, step), m.mixer(), m.patterns(), m.song(), m.locks(t, s, step)
//   m.text(kind, id, t, s, v)                       // a value as its knob shows it (the type-in's search)
//   m.toggle(t, s, step, vel, mark) ...             // -> { code, frames }: code < 0 refused (-A.*), else the frames
// No DOM, no Web MIDI.

export const J = { TRACKS: 0, GRID: 1, PAGES: 2, MIXER: 3, PATTERNS: 4, SONG: 5, LOCKS: 6, PAGE: 7, PUNCH: 8, PINS: 9 };
// the kinds of value a knob shows (ctl/nav.h NV_*) and their ids the views name
export const NV = { NONE: 0, PARAM: 1, STEP: 2, TRACK: 3, GLOBAL: 4, HOME: 5, FXG: 6, LIVE: 7, MIX: 8 };
export const SV = { VEL: 0, LEN: 1, MICRO: 2, PROB: 3, COND: 4, RATCH: 5, RAMP: 6, ACCENT: 7, SLIDE: 8 };
export const TV = { LEN: 0, SWING: 1, ENGINE: 2, ROUTE: 3, CHAN: 4, KSIZE: 5, RESET: 6, SPEED: 7 };
export const PID = { VOL: 80, PAN: 81, SEND_A: 82, SEND_B: 83, NOTE: 92, DRUM: 112, MODEL: 130 };
export const PAGE = { SOUND: 0, ENV: 1, LFO: 2, FX: 3, GLO: 4, EDIT: 5, ARP: 6, MIX: 7 };
// the step's fields as the grid's JSON gives them: [flags, vel, len, micro, prob, cond, ramp, arp, locks, notes?]
export const SF = { TRIG: 1, ACCENT: 2, LOCKS: 4, SLIDE: 64 };

const here = typeof import.meta !== "undefined" ? import.meta.url : "";

export async function loadModel({ factory, url, role = 0, wasmBinary } = {}) {
  const create = factory || (await import(url || new URL("./edit.js", here).href)).default;
  const mod = await create(wasmBinary ? { wasmBinary } : {});
  return new Model(mod, role);
}

export class Model {
  constructor(mod, role = 0) {
    this.m = mod;
    this.role = role;
    mod._ew_init(role);
    this.len = [0, 1, 2].map((r) => mod._ew_region_len(r));
  }
  variation() { return !this.m._ew_variation(); }
  home() { return !this.m._ew_home(); }
  pack(name) {
    if (!/^[A-Z0-9 -]{1,8}$/.test(name)) throw new Error("Invalid example name");
    const n = this.m._ew_pack(), start = this.m._ew_region(0);
    if (!n) throw new Error("Example exceeds project memory");
    const bytes = this.heap().slice(start, start + n);
    bytes.set(new TextEncoder().encode(name), this.len[0] - 8);
    return bytes;
  }
  applySound(t, engine, values) {
    new Int16Array(this.heap().buffer, this.m._ew_program(), 16).set(values);
    return this.done(this.m._ew_apply(t, engine, values.length));
  }
  heap() { return this.m.HEAPU8; }
  // ---- the regions (core/edit.h ED_R_*: the head, the playing pattern, the bank)
  write(r, off, bytes) {
    if (off < 0 || off + bytes.length > this.len[r]) return false;
    this.heap().set(bytes, this.m._ew_region(r) + off);
    return true;
  }
  read(r, off = 0, len = this.len[r]) { const p = this.m._ew_region(r) + off; return this.heap().slice(p, p + len); }
  hash(r, n = 0) { return this.m._ew_hash(r, n) >>> 0; }
  bankUsed() { return this.m._ew_bank_used(); }
  sync(pat) { this.m._ew_sync(pat); }
  get pattern() { return this.m._ew_pat(); }
  fingerprint() { const n = this.m._ew_fp_len(), p = this.m._ew_fp(); return this.heap().slice(p, p + n); }
  // ---- views
  json(kind, a = 0, b = 0, c = -1) { return JSON.parse(this.m.UTF8ToString(this.m._ew_json(kind, a, b, c))); }
  tracks() { return this.json(J.TRACKS); }
  grid() { return this.json(J.GRID); }
  pages(t, s = 0, step = -1) { return this.json(J.PAGES, t, s, step); }
  page(p, t, step = -1, s = 0) { return this.json(J.PAGE, p | (s << 8), t, step); }   // (s: a kit's sound)
  mixer() { return this.json(J.MIXER); }
  patterns() { return this.json(J.PATTERNS); }
  song() { return this.json(J.SONG); }
  locks(t, s, step) { return this.json(J.LOCKS, t, s, step); }
  // the 32 punch-ins (names, their knobs: stored slot, label, range, default, a list's names) and the project's values
  punchTable() { return this.json(J.PUNCH); }
  pins() { return this.json(J.PINS); }
  pinText(id, k, raw) { return this.m.UTF8ToString(this.m._ew_pin_text(id, k, raw)); }
  // a parameter's value v as its knob would show it ("" when its kind has no format: the value as a number)
  text(kind, id, t, s, v) { return this.m.UTF8ToString(this.m._ew_text(kind, id, t, s, v)); }
  fits() { return this.m._ew_fits(); }
  nlock() { return this.m._ew_nlock(); }
  // ---- edits on the copy: { code, frames } (code < 0: refused, -A.*: nothing changed)
  frames() {
    const out = [], n = this.m._ew_frames();
    for (let i = 0; i < n; i++) { const p = this.m._ew_frame(i), l = this.m._ew_frame_len(i); out.push(this.heap().slice(p, p + l)); }
    this.m._ew_frames_clear();
    return out;
  }
  done(code) { return { code, frames: code >= 0 ? this.frames() : (this.m._ew_frames_clear(), []) }; }
  set(kind, id, t, s, step, v, mark = 0) { return this.done(this.m._ew_set(kind, id, t, s, step, v, mark ? 1 : 0)); }
  param(t, s, pid, step, v, mark = 0) { return this.done(this.m._ew_param(t, s, pid, step, v, mark ? 1 : 0)); }
  step(t, s, step, field, v, mark = 0) { return this.done(this.m._ew_step(t, s, step, field, v, mark ? 1 : 0)); }
  toggle(t, s, step, vel = 100, mark = 1) { return this.done(this.m._ew_toggle(t, s, step, vel, mark ? 1 : 0)); }
  note(t, step, k, note, mark = 0) { return this.done(this.m._ew_note(t, step, k, note, mark ? 1 : 0)); }
  unlock(t, s, step, pid, mark = 0) { return this.done(this.m._ew_unlock(t, s, step, pid, mark ? 1 : 0)); }
  // locks cleared as one edit: s -1 every sound of the track, step -1 every step, pid -1 every parameter
  unlockRange(t, s, step, pid, mark = 0) { return this.done(this.m._ew_unlock_range(t, s, step, pid, mark ? 1 : 0)); }
  // a melodic step moved to an empty step (fields, notes, locks); a note added at a step (a new step, or a chord's)
  move(t, from, to, mark = 0) { return this.done(this.m._ew_move(t, from, to, mark ? 1 : 0)); }
  addNote(t, step, note, mark = 0) { return this.done(this.m._ew_add_note(t, step, note, mark ? 1 : 0)); }
  // DOUBLE: track t (12: every track, SCOPE ALL), as the panel's: its steps again after its LEN, LEN x 2
  double(t, mark = 0) { return this.done(this.m._ew_double(t, mark ? 1 : 0)); }
  // the step-FX lane (the panel's core_sfx_put / del / value on the copy, sent as one POKE): an entry of id, len quarter
  // steps at step `to` (from >= 0: the entry there moved, resized or changed); one out; one value (its stored slot)
  sfxSet(from, to, id, len, mark = 0) { return this.done(this.m._ew_sfx_set(from, to, id, len, mark ? 1 : 0)); }
  sfxDel(step, mark = 0) { return this.done(this.m._ew_sfx_del(step, mark ? 1 : 0)); }
  sfxValue(step, k, raw, mark = 0) { return this.done(this.m._ew_sfx_value(step, k, raw, mark ? 1 : 0)); }
  // a punch-in's value (the project's, live on the FM-1); the punch-ins' target (0 MASTER, 1..12 a track)
  pinValue(id, k, raw, mark = 0) { return this.done(this.m._ew_pin_value(id, k, raw, mark ? 1 : 0)); }
  pinTarget(v, mark = 0) { return this.done(this.m._ew_pin_target(v, mark ? 1 : 0)); }
  verb(v, args = []) {
    this.heap().set(Uint8Array.from(args, (x) => x & 0x7F), this.m._ew_vargs());
    return this.done(this.m._ew_verb(v, args.length));
  }
  // ---- the stand-in FM-1 (role 1: the tests')
  devIn(bytes) { this.heap().set(bytes, this.m._ew_dev_inbuf()); this.m._ew_dev_in(bytes.length); }
  devRun(ms) { this.m._ew_dev_run(ms); return this.frames(); }
  devTel() { const p = this.m._ew_dev_tel(); return this.heap().slice(p, p + this.m._ew_dev_tel_len()); }
}
