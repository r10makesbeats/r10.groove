// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// A stand-in Web MIDI with one fake FM-1 on it, for page_check.mjs (injected before the page's scripts). It answers
// the screen reader's HELLO ("r10.groove FROM"), the update protocol's identity queries, r10.groove's DUMP (a made-up
// project in RAM and slot 1, the other slots empty), and plays a short install: a few read requests from the running
// firmware, the update loader ("ota-..."), a few more reads, then it comes back as "r10.groove TO". Nothing is real:
// the bytes it asks for are only checked to be inside the image.
(() => {
  const FROM = window.__fakeFrom || "0.2.20", TO = window.__fakeTo || "0.2.24";
  const pid = (v) => { const n = v.split(".").map(Number); return (n[0] * 10000 + n[1] * 100 + n[2] > 309 ? "FM-1_4770" : "FM-1_47") + n.map((x) => String(x).padStart(2, "0")).join(""); };   // releases.js productFor
  const pack7 = (data) => { const out = []; let acc = 0, nb = 0; for (const b of data) { acc |= b << nb; nb += 8; while (nb >= 7) { out.push(acc & 0x7F); acc >>>= 7; nb -= 7; } } if (nb) out.push(acc & 0x7F); return out; };
  const unpack7 = (s) => { const out = []; let acc = 0, nb = 0; for (const b of s) { acc |= (b & 0x7F) << nb; nb += 7; while (nb >= 8) { out.push(acc & 0xFF); acc >>>= 8; nb -= 8; } } return out; };
  const CRC = (() => { const t = new Uint32Array(256); for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; } return t; })();
  const crc32 = (b) => { let c = 0xFFFFFFFF; for (const x of b) c = CRC[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
  const u35 = (v) => [0, 1, 2, 3, 4].map((i) => Math.floor(v / 2 ** (7 * i)) & 0x7F);
  const xp7 = (b) => { const out = []; for (let i = 0; i < b.length; i += 7) { const g = b.slice(i, i + 7); out.push(g.reduce((t, x, j) => t | (((x >> 7) & 1) << j), 0), ...g.map((x) => x & 0x7F)); } return out; };
  const project = window.__fakeProject ? Uint8Array.from(atob(window.__fakeProject), (c) => c.charCodeAt(0)) : (() => { const b = new Uint8Array(3000); b.set([0x31, 0x47, 0x52, 0x50]); for (let i = 4; i < b.length; i++) b[i] = (i * 37) & 255; return b; })();

  const st = { mode: "app", ver: FROM, reads: null, log: [] };
  window.__fake = st;
  const listeners = new Set();
  const input = { id: "in1", name: "FM-1", manufacturer: "", state: "connected", connection: "open", type: "input", onmidimessage: null,
    open: async () => input, close: async () => input,
    addEventListener: (t, f) => { if (t === "midimessage") listeners.add(f); }, removeEventListener: (t, f) => listeners.delete(f) };
  const say = (bytes, ms = 4) => setTimeout(() => {
    const ev = { data: Uint8Array.from(bytes) };
    listeners.forEach((f) => f(ev));
    if (input.onmidimessage) input.onmidimessage(ev);
  }, ms);
  const identity = (text) => { const d = new Array(34).fill(0); d[1] = 0x59; d[2] = 0x11; [...text].forEach((c, i) => { d[6 + i] = c.charCodeAt(0); }); return [0xF0, ...pack7(d), 0xF7]; };
  const request = (addr, len) => {
    const u = [0x00, 0x59, 0x30, 8, 0, 0, 0, addr & 255, (addr >>> 8) & 255, (addr >>> 16) & 255, (addr >>> 24) & 255, len & 255, len >> 8, 0];
    let s = 0; for (let i = 6; i < 14; i++) s += u[i];
    u.push(~s & 0xFF);
    return [0xF0, ...pack7(u), 0xF7];
  };
  function nextRead() {
    if (!st.reads || !st.reads.length) return;
    const [a, n] = st.reads.shift();
    say(request(a, n), 6);
  }
  const output = { id: "out1", name: "FM-1", manufacturer: "", state: "connected", connection: "open", type: "output",
    open: async () => output, close: async () => output,
    send(data) {
      const d = Array.from(data), hex = d.map((x) => x.toString(16).padStart(2, "0")).join(" ");
      st.log.push(hex.slice(0, 40));
      if (hex === "f0 7d 53 52 01 01 f7") { if (st.mode === "app") say([0xF0, 0x7D, 0x53, 0x52, 0x01, 0x01, ...[...`r10.groove ${st.ver}`].map((c) => c.charCodeAt(0)), 0, 0xF7]); return; }
      if (hex === "f0 00 32 45 00 00 00 40 7f f7") { if (st.mode !== "gone") say(identity((st.mode === "app" ? "" : "ota-") + pid(st.ver).slice(0, 8))); return; }
      if (hex === "f0 00 32 45 08 00 00 40 00 7e 01 f7") { if (st.mode === "app") say(identity(pid(st.ver))); return; }
      if (hex === "f0 22 24 35 7f f7") {                        // UPGRADE
        if (st.mode === "app") {
          st.reads = [[0, 512], [0x400, 512], [0x800, 256], [0xE0000000, 8]];
          setTimeout(nextRead, 300);
        } else if (st.mode === "ota") {
          st.reads = Array.from({ length: 12 }, (_, i) => [i * 4096, 512]).concat([[0xF0000000, 8]]);
          setTimeout(nextRead, 300);
        }
        return;
      }
      if (d[0] === 0xF0 && d[1] === 0x7D && d[2] === 0x52 && d[3] === 0x47 && d[4] === 0x04) {   // DUMP
        const src = d[5];
        if (src !== 0x7F && src !== 0) { say([0xF0, 0x7D, 0x52, 0x47, 0x10, ...[...`dump: empty slot ${src + 1}`].map((c) => c.charCodeAt(0)), 0xF7]); return; }
        const c = crc32(project);
        const frames = [[0xF0, 0x7D, 0x52, 0x47, 0x04, 0, src, ...u35(project.length), ...u35(c), 0xF7]];
        for (let off = 0; off < project.length; off += 196) frames.push([0xF0, 0x7D, 0x52, 0x47, 0x04, 1, ...u35(off), ...xp7(Array.from(project.subarray(off, off + 196))), 0xF7]);
        frames.push([0xF0, 0x7D, 0x52, 0x47, 0x04, 2, ...u35(c), 0xF7]);
        frames.forEach((f, i) => say(f, 5 + i * 3));
        return;
      }
      // an answer to a read request (cmd 0x30): the next request, or the end of a stage
      const u = d[0] === 0xF0 ? unpack7(d.slice(1, -1)) : [];
      if (u[0] === 0 && u[1] === 0x59 && u[2] === 0x30) {
        const addr = (u[7] | (u[8] << 8) | (u[9] << 16) | (u[10] << 24)) >>> 0;
        if (addr === 0xE0000000) { st.mode = "gone"; setTimeout(() => { st.mode = "ota"; }, 1500); return; }
        if (addr === 0xF0000000) { st.mode = "gone"; setTimeout(() => { st.mode = "app"; st.ver = TO; }, 1500); return; }
        nextRead();
      }
    } };
  const access = { inputs: new Map([["in1", input]]), outputs: new Map([["out1", output]]), sysexEnabled: true, onstatechange: null,
    addEventListener() {}, removeEventListener() {} };
  if (window.__fakeNoMidi) { try { delete Navigator.prototype.requestMIDIAccess; } catch (_) { /* */ } navigator.requestMIDIAccess = undefined; return; }
  navigator.requestMIDIAccess = async () => access;
  if (navigator.permissions) { const q = navigator.permissions.query.bind(navigator.permissions); navigator.permissions.query = (d) => (d && d.name === "midi" ? Promise.resolve({ state: "prompt" }) : q(d)); }
})();
