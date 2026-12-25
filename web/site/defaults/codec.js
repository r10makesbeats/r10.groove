// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The DEFAULTS pad's record and frames: the player's own defaults as the FM-1 keeps them (firmware 0.4.1 on;
// app/src/seq/udefs.h, docs/REMOTE.md § Defaults). A record of 36 bytes, a byte a field (the tempo two, low first);
// FIELDS is the firmware's table (UDEFS_FIELDS in app/src/seq/udefs.c): tests/web/defaults/test_defaults.mjs reads
// the C and fails when the two differ. The FM-1 clamps what it is sent all the same.
//   F0 7D 52 47 07 00 packed F7        write: the record, then its CRC-32 (4 bytes, low first), 7-bit packed
//   F0 7D 52 47 07 01 F7               read  -> F0 7D 52 47 07 01 on packed F7 (on 0: none stored, the stock record)
//   F0 7D 52 47 07 02 F7               clear: the stock defaults again
//   F0 7D 52 47 10 <ASCII> F7          the answer to a write or a clear: "defaults: saved", "defaults: stop first" ...
// No DOM, no Web MIDI: Node runs it.
import { cmpVersion } from "../releases.js";
import { RG, TEXT, pack7, unpack7, crc32, appFrame } from "../projects/dump.js";

export const DEFAULTS = 0x07, WRITE = 0, READ = 1, CLEAR = 2;
export const VERSION = 1, BYTES = 36;
export const MIN_FW = "0.4.1";

// id, offset, size, min, max, the stock default
const F = (id, off, size, min, max, def) => ({ id, off, size, min, max, def });
export const FIELDS = [
  F("key_vel", 1, 1, 0, 1, 0), F("key_lvl", 2, 1, 1, 127, 127), F("rate", 3, 1, 0, 2, 0), F("grit", 4, 1, 0, 1, 0),
  F("bpm", 5, 2, 30, 300, 120), F("swing", 7, 1, 50, 75, 50), F("scale", 8, 1, 0, 9, 0), F("root", 9, 1, 0, 11, 0),
  F("len", 10, 1, 1, 64, 16), F("beats", 11, 1, 1, 16, 4), F("unit", 12, 1, 0, 2, 0),
  F("count_in", 13, 1, 0, 2, 1), F("click", 14, 1, 0, 2, 1), F("click_lvl", 15, 1, 0, 100, 60),
  F("mute_at", 16, 1, 0, 2, 0), F("quant", 17, 1, 0, 3, 1), F("quant_str", 18, 1, 0, 100, 100),
  F("mutes", 19, 1, 0, 1, 0), F("keys", 20, 1, 0, 1, 0),
  ...[0, 1, 6, 2, 3, 4, 5, 7, 9, 10, 15, 7].map((e, t) => F(`engine_${t + 1}`, 21 + t, 1, 0, 18, e)),
];
export const TRACKS = 12, KIT = 0, KITS_MAX = 2;

// the firmware's lists (engines/engine.h ENGINE_NAMES by id; ctl/nav.c ENG_ORDER + ENG_GROUPS: the ENGINE picklist)
export const ENGINES = ["KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI", "SUB", "ORGAN", "MALLETS",
                        "ENSEMBLE", "FLUTE", "CHOIR", "-", "TEXTURE", "PIANO", "HORN", "ACID"];   // (14: retired, 0.5.2)
export const RETIRED = 14, VA = 2;   // (WAVETABLE's id until 0.5.2: a record that holds it means VA, as udefs_fix)
export const ENGINE_ORDER = [0, 1, 8, 18, 16, 6, 9, 10, 2, 3, 17, 4, 11, 5, 12, 13, 15, 7];
export const ENGINE_GROUPS = ["DRUMS", "BASS", "BASS", "BASS", "KEYS", "KEYS", "KEYS", "KEYS", "SYNTH", "SYNTH", "SYNTH",
                              "ORCH", "ORCH", "ORCH", "ORCH", "ORCH", "OTHER", "OTHER"];
// The wire record stayed at v1 across two changes to the engine list.
const hasWavetable = version => !!version && cmpVersion(version, "0.5.2") < 0;
export function enginesFor(version) {
  const engines = [];
  ENGINE_ORDER.forEach((id, i) => {
    if (id === 18 && version && cmpVersion(version, "0.5.6") < 0) return;
    if (id === 17 && hasWavetable(version))
      engines.push({ id: RETIRED, name: "WAVETABLE", group: "SYNTH" });
    engines.push({ id, name: ENGINES[id], group: ENGINE_GROUPS[i] });
  });
  return engines;
}
export const SCALES = ["OFF", "MAJOR", "MINOR", "DORIAN", "PHRYG", "MIXO", "HMINOR", "MPENTA", "PENTA", "BLUES"];
export const ROOTS = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
// the choices of the fields that are lists, as the FM-1's screen names them
export const CHOICES = {
  key_vel: ["PLAYED", "FIXED"], rate: ["44 KHZ", "22 KHZ", "11 KHZ"], grit: ["CLEAN", "GRIT"], scale: SCALES, root: ROOTS,
  unit: ["4", "8", "16"], count_in: ["OFF", "1 BAR", "2 BARS"], click: ["OFF", "REC", "ALWAYS"],
  mute_at: ["NOW", "NEXT BAR", "PATTERN"], quant: ["OFF", "1/16", "1/8", "1/4"], mutes: ["PROJECT", "PATTERN"],
  keys: ["PIANO", "SCALE"],
};

const clamp = (f, v) => { v = Math.round(Number(v)); return Number.isFinite(v) ? Math.min(f.max, Math.max(f.min, v)) : f.def; };
export const field = (id) => FIELDS.find((f) => f.id === id);
export const stock = () => Object.fromEntries(FIELDS.map((f) => [f.id, f.def]));

// the values held to what the FM-1 would keep: each in its range, two KITs at most (a third: the track's stock
// engine, or VA where that is the KIT), as udefs_fix
export function fix(values, version) {
  const v = Object.fromEntries(FIELDS.map((f) => [f.id, clamp(f, values[f.id] ?? f.def)]));
  let kits = 0;
  for (let t = 1; t <= TRACKS; t++) {
    const id = `engine_${t}`;
    if (v[id] === RETIRED && !hasWavetable(version)) v[id] = VA;
    if (v[id] !== KIT || kits++ < KITS_MAX) continue;
    v[id] = field(id).def !== KIT ? field(id).def : 2;
  }
  return v;
}
export function encode(values, version) {
  const v = fix(values, version), r = new Uint8Array(BYTES);
  r[0] = VERSION;
  for (const f of FIELDS) { r[f.off] = v[f.id] & 255; if (f.size === 2) r[f.off + 1] = (v[f.id] >> 8) & 255; }
  return r;
}
export function decode(rec, version) {                  // null: not a record of this version
  if (!rec || rec.length < BYTES || rec[0] !== VERSION) return null;
  return fix(Object.fromEntries(FIELDS.map((f) => [f.id, f.size === 2 ? rec[f.off] | (rec[f.off + 1] << 8) : rec[f.off]])), version);
}

const withCrc = (rec) => { const c = crc32(rec); return [...rec, c & 255, (c >>> 8) & 255, (c >>> 16) & 255, (c >>> 24) & 255]; };
export const writeFrame = (values, version) => Uint8Array.of(0xF0, ...RG, DEFAULTS, WRITE, ...pack7(withCrc(encode(values, version))), 0xF7);
export const readFrame = () => Uint8Array.of(0xF0, ...RG, DEFAULTS, READ, 0xF7);
export const clearFrame = () => Uint8Array.of(0xF0, ...RG, DEFAULTS, CLEAR, 0xF7);

// one SysEx message from the FM-1: { kind: "record", on, values } (the read's answer; values null: a version this
// page does not know, or a broken frame), { kind: "text", text } (a "defaults: ..." line), or null (something else)
export function parse(msg, version) {
  const f = appFrame(msg);
  if (!f) return null;
  if (f.cmd === TEXT) {
    const text = String.fromCharCode(...f.body);
    return text.startsWith("defaults:") ? { kind: "text", text: text.slice(9).trim() } : null;
  }
  if (f.cmd !== DEFAULTS || f.body.length < 3 || f.body[0] !== READ) return null;
  const b = unpack7(f.body.subarray(2));
  if (!b || b.length < 5) return { kind: "record", on: !!f.body[1], values: null };
  const rec = b.subarray(0, b.length - 4), c = b.subarray(b.length - 4);
  const crc = (c[0] | (c[1] << 8) | (c[2] << 16) | (c[3] << 24)) >>> 0;
  return { kind: "record", on: !!f.body[1], values: crc32(rec) === crc ? decode(rec, version) : null };
}

// "0.4.1" against MIN_FW: the firmware knows the DEFAULTS frames
export function knows(version) {
  const n = (v) => String(v || "").split(".").map((x) => parseInt(x, 10) || 0);
  const a = n(version), b = n(MIN_FW);
  for (let i = 0; i < 3; i++) if ((a[i] || 0) !== b[i]) return (a[i] || 0) > b[i];
  return true;
}
