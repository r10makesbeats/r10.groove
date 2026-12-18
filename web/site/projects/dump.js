// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// Pulling a project off the FM-1: r10.groove's DUMP (firmware 0.1.6 on; app/src/core/xfer.h, docs/REMOTE.md § Backup
// and restore), the same frames tools/export_project.py sends and reads. See restore.js for RESTORE.
//   F0 7D 52 47 04 src F7                    DUMP: src 0..3 a saved slot, 7F the project in RAM
//   F0 7D 52 47 04 00 src len5 crc5 F7       the head; then pieces  04 01 off5 packed  and the end  04 02 crc5
//   F0 7D 52 47 10 <ASCII> F7                a text line ("dump: empty slot 2" ...)
// Bytes 7-bit packed in groups of 7 (a byte of the group's top bits, then the 7 bytes' low 7 bits); numbers as 5 bytes
// of 7 bits, lowest first; the usual CRC-32. No DOM, no Web MIDI: tests/web/projects/test_dump.mjs runs it in Node.

export const RG = [0x7D, 0x52, 0x47];
export const DUMP = 0x04, TEXT = 0x10;
export const HEAD = 0, DATA = 1, FIN = 2;
export const CURRENT = 0x7F;
export const MAGIC = [0x31, 0x47, 0x52, 0x50];   // "1GRP": a project's first bytes (seq/project.h)

export const dumpRequest = (src) => Uint8Array.of(0xF0, ...RG, DUMP, src & 0x7F, 0xF7);
export const isProject = (b) => b && b.length >= 4 && MAGIC.every((m, i) => b[i] === m);

// Project v25 appends an eight-byte name to the old header. Never infer a name from an older pattern bank.
export function projectName(bytes) {
  if (!isProject(bytes) || bytes.length < 4004 || bytes[4] !== 25 || bytes[5]) return "";
  const name = String.fromCharCode(...bytes.slice(3996, 4004)).replace(/\0+$/, "").trim();
  return /^[A-Z0-9 -]+$/.test(name) ? name : "";
}

export function unpack7(src) {
  const out = [];
  for (let i = 0; i < src.length;) {
    const top = src[i++], n = Math.min(7, src.length - i);
    if (!n) return null;                       // (a lone top-bits byte)
    for (let j = 0; j < n; j++) out.push((src[i + j] & 0x7F) | (((top >> j) & 1) << 7));
    i += n;
  }
  return Uint8Array.from(out);
}
export function pack7(bytes) {                 // (the FM-1's side: the tests make dumps with it)
  const out = [];
  for (let i = 0; i < bytes.length; i += 7) {
    const g = bytes.slice(i, i + 7);
    let top = 0;
    g.forEach((b, j) => { top |= ((b >> 7) & 1) << j; });
    out.push(top, ...Array.from(g, (b) => b & 0x7F));
  }
  return out;
}
export const u35 = (v) => [0, 1, 2, 3, 4].map((i) => Math.floor(v / 2 ** (7 * i)) & 0x7F);
export const get35 = (b, o) => b[o] + b[o + 1] * 2 ** 7 + b[o + 2] * 2 ** 14 + b[o + 3] * 2 ** 21 + b[o + 4] * 2 ** 28;

const CRC_T = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();
export function crc32(bytes, c = 0xFFFFFFFF, last = true) {   // the usual CRC-32 (jstore_crc32); chunks: pass c on
  for (let i = 0; i < bytes.length; i++) c = CRC_T[(c ^ bytes[i]) & 255] ^ (c >>> 8);
  return last ? (c ^ 0xFFFFFFFF) >>> 0 : c >>> 0;
}

// one SysEx message (with or without its F0 / F7) -> { cmd, body } for r10.groove's own frames, else null
export function appFrame(msg) {
  let a = 0, e = msg.length;
  if (msg[a] === 0xF0) a++;
  if (e > a && msg[e - 1] === 0xF7) e--;
  if (e - a < 4 || msg[a] !== RG[0] || msg[a + 1] !== RG[1] || msg[a + 2] !== RG[2]) return null;
  return { cmd: msg[a + 3], body: msg.subarray ? msg.subarray(a + 4, e) : Uint8Array.from(msg.slice(a + 4, e)) };
}

// a dump's frames gathered: feed(msg) every SysEx message; then .done (bytes ready, CRC checked) or .error
export function createDump(source) {
  const st = { len: -1, crc: 0, bytes: null, got: 0, done: false, error: "" };
  st.feed = (msg) => {
    const f = appFrame(msg);
    if (!f || st.done || st.error) return false;
    if (f.cmd === TEXT) {
      const t = String.fromCharCode(...f.body);
      if (t.startsWith("dump:")) { st.error = t; return true; }
      return false;
    }
    if (f.cmd !== DUMP || !f.body.length) return false;
    const b = f.body, sub = b[0];
    if (sub === HEAD && b.length >= 12) {
      if (source != null && source !== b[1]) { st.error = "Unexpected slot in the reply"; return true; }
      if (get35(b, 2) > 65535) { st.error = "Project is too large"; return true; }
      st.len = get35(b, 2); st.crc = get35(b, 7); st.bytes = new Uint8Array(st.len); st.got = 0;
    } else if (sub === DATA && st.bytes && b.length >= 6) {
      const off = get35(b, 1), d = unpack7(b.subarray(6));
      if (!d || off + d.length > st.len) { st.error = "part of the project arrived damaged; try again"; return true; }
      st.bytes.set(d, off);
      st.got = Math.max(st.got, off + d.length);
    } else if (sub === FIN && st.bytes && b.length >= 6) {
      if (st.got !== st.len || get35(b, 1) !== st.crc || crc32(st.bytes) !== st.crc) st.error = "the project arrived damaged (its checksum does not match); try again";
      else if (!isProject(st.bytes)) st.error = "not an r10.groove project";
      else st.done = true;
    } else return false;
    return true;
  };
  return st;
}

// the FM-1's side of a dump, as frames (F0 .. F7): for the tests
export function dumpFrames(bytes, src, piece = 196) {
  const crc = crc32(bytes), out = [Uint8Array.of(0xF0, ...RG, DUMP, HEAD, src, ...u35(bytes.length), ...u35(crc), 0xF7)];
  for (let off = 0; off < bytes.length; off += piece)
    out.push(Uint8Array.of(0xF0, ...RG, DUMP, DATA, ...u35(off), ...pack7(bytes.subarray(off, off + piece)), 0xF7));
  out.push(Uint8Array.of(0xF0, ...RG, DUMP, FIN, ...u35(crc), 0xF7));
  return out;
}

// ask the FM-1 (device: the site's device.js) for a project and wait for the whole dump: the project's bytes.
// onProgress(got, len). Tries again (as export_project.py does) when a dump breaks off; a "dump: ..." refusal ends it.
export async function pullProject(device, src, { onProgress = () => {}, tries = 3, timeout = 15000 } = {}) {
  let last = "no answer";
  for (let k = 0; k < tries; k++) {
    const d = createDump(src);
    const r = await new Promise((resolve, reject) => {
      let t = 0;
      const arm = () => { clearTimeout(t); t = setTimeout(() => { off(); resolve(null); }, timeout); };
      const off = device.onSysex((msg) => {
        if (!d.feed(msg)) return;
        arm();
        if (d.bytes) onProgress(d.got, d.len);
        if (d.done || d.error) { clearTimeout(t); off(); resolve(d); }
      });
      arm();
      try { device.send(dumpRequest(src)); } catch (e) { clearTimeout(t); off(); reject(e); }
    });
    if (r && r.done) return r.bytes;
    if (r && r.error.startsWith("dump:")) throw new Error(r.error.replace(/^dump: /, ""));
    last = r ? r.error : "the FM-1 did not answer; check the USB cable and try again";
  }
  throw new Error(last);
}
