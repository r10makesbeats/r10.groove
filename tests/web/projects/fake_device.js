// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// A stand-in for the site's device.js (connect, connected, send, onSysex, onChange) for trying the PROJECTS panel
// without an FM-1: DUMP requests are answered with a .r10g's bytes in the FM-1's frames (196-byte pieces, a little
// latency), an empty slot with the FM-1's refusal. Nothing else is answered.
import { dumpFrames } from "../projects/dump.js"   // (the served layout: harness.html);

export function fakeDevice(slots) {      // slots: { 127: Uint8Array (current), 0..3: Uint8Array | null }
  const subs = new Set(), changes = new Set();
  const dev = {
    connected: false,
    async connect() { await new Promise((r) => setTimeout(r, 150)); dev.connected = true; changes.forEach((c) => c()); return { name: "r10.groove", version: "0.2.24" }; },
    onSysex(cb) { subs.add(cb); return () => subs.delete(cb); },
    onChange(cb) { changes.add(cb); return () => changes.delete(cb); },
    send(msg) {
      if (msg[0] !== 0xF0 || msg[1] !== 0x7D || msg[2] !== 0x52 || msg[3] !== 0x47 || msg[4] !== 0x04) return;
      const src = msg[5], bytes = slots[src];
      const out = bytes ? dumpFrames(bytes, src)
        : [Uint8Array.of(0xF0, 0x7D, 0x52, 0x47, 0x10, ...new TextEncoder().encode(`dump: empty slot ${src + 1}`), 0xF7)];
      out.forEach((f, i) => setTimeout(() => subs.forEach((cb) => cb(f)), 5 + i * 3));
    },
  };
  return dev;
}
