// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor's frames (firmware 0.5.0: app/src/core/edit.h, docs/REMOTE.md § The editor) and the link that carries
// them: one frame at a time, 30 ms apart or more, each edit answered by an ACK (sent again with the same seq when the
// answer is lost: the FM-1 does it once). No DOM, no Web MIDI: tests/web/editor/test_editor.mjs runs it in Node.
//   F0 7D 52 47 08 00 F7                        HELLO -> 08 00 fingerprint
//   F0 7D 52 47 08 01 F7                        KEEP (the editor's lease: 5 s after the last frame)
//   F0 7D 52 47 08 02 r [off3 len3] F7          PULL a region (0 HEAD, 1 PAT, 2 BANK) or a range of it
//   F0 7D 52 47 08 03 seq fl gen pat r off3 packed F7     POKE      -> 08 0F seq code gen pat
//   F0 7D 52 47 08 04 seq fl gen pat n entries F7         LOCKS     -> ACK
//   F0 7D 52 47 08 05 seq fl gen pat verb args F7         VERB      -> ACK
//   F0 7D 52 47 08 06 F7                        CHECK -> 08 06 gen pat h5 h5 h5 used3
//   from the FM-1: 08 10 gen pat r off3 packed (DATA), 08 11 gen pat (SYNC), 08 12 gen pat used3 h5 (BANKEND)
// The bytes of POKE, LOCKS and VERB come from the copy of the machine (model.js); the link fills in seq, gen, pat.
import { RG, unpack7, appFrame, get35 } from "../projects/dump.js";

export const EDIT = 0x08, TELEMETRY = 0x01;
export const HELLO = 0, KEEP = 1, PULL = 2, POKE = 3, LOCKS = 4, VERB = 5, CHECK = 6, ACK = 0x0F, DATA = 0x10,
  SYNC = 0x11, BANKEND = 0x12;
export const R_HEAD = 0, R_PAT = 1, R_BANK = 2;
export const A = { OK: 0, CLAMPED: 1, STALE: 2, BAD: 3, DENIED: 4, LOCKS_FULL: 5, MEMORY_FULL: 6, KIT_FULL: 7, BUSY: 8,
  NOTHING: 9, UNKNOWN: 10 };
// what each answer means to the player (the FM-1's own words where it has them)
export const A_TEXT = ["", "Held to its range.", "The pattern or sound changed on the FM-1. Try again.", "The FM-1 did not take that.",
  "That is set on the FM-1 another way.", "LOCKS FULL: this pattern holds no more locks.", "MEMORY FULL: no room in the bank for that.",
  "KIT SLOTS FULL: two kits are in use.", "The FM-1 is busy (a bench runs).", "Nothing to undo.", "The FM-1's firmware does not know that."];
export const V = { ENGINE: 1, INSERT: 2, KITSIZE: 3, MODEL: 4, ROUTE: 5, SIG: 6, BPM: 7, MUTE: 8, MUTES: 9, PICK: 10, CHAIN: 11,
  UNDO: 12, PLAY: 13, SELECT: 14, PUNCH: 15 };
export const PUNCH_ARM = 127;                   // PUNCH's id for "the pads on show" (the capture's pre-roll)
export const FP_CMP = 38;                       // the fingerprint's bytes that must match (edit.h ED_FP_CMP)
export const GAP_MS = 30, ACK_MS = 400, TRIES = 4;

export const frame = (sub, body = []) => Uint8Array.of(0xF0, ...RG, EDIT, sub, ...Array.from(body, (b) => b & 0x7F), 0xF7);
export const u21 = (v) => [v & 127, (v >> 7) & 127, (v >> 14) & 127];
export const get21 = (b, o) => b[o] | (b[o + 1] << 7) | (b[o + 2] << 14);
export const hello = () => frame(HELLO);
export const keep = () => frame(KEEP);
export const check = () => frame(CHECK);
export const pull = (r, off, len) => frame(PULL, off === undefined ? [r] : [r, ...u21(off), ...u21(len || 0)]);
export const telemetry = (hz) => Uint8Array.of(0xF0, ...RG, TELEMETRY, hz & 0x7F, 0xF7);
const isEdit = (b) => b && b.length > 9 && b[4] === EDIT && (b[5] === POKE || b[5] === LOCKS || b[5] === VERB);

// one SysEx message from the FM-1 -> what it says, or null (not the editor's)
export function parse(msg) {
  const f = appFrame(msg);
  if (!f) return null;
  if (f.cmd === TELEMETRY) return parseTelemetry(f.body);
  if (f.cmd !== EDIT || !f.body.length) return null;
  const b = f.body, sub = b[0];
  if (sub === HELLO) return { kind: "hello", fp: Uint8Array.from(b.subarray(1)), text: String.fromCharCode(...b.subarray(1 + FP_CMP + 1)) };
  if (sub === ACK && b.length >= 5) return { kind: "ack", seq: b[1], code: b[2], gen: b[3], pat: b[4] };
  if (sub === SYNC && b.length >= 3) return { kind: "sync", gen: b[1], pat: b[2] };
  if (sub === DATA && b.length >= 7) {
    const bytes = unpack7(b.subarray(7));
    return bytes ? { kind: "data", gen: b[1], pat: b[2], r: b[3], off: get21(b, 4), bytes } : null;
  }
  if (sub === BANKEND && b.length >= 11) return { kind: "bankend", gen: b[1], pat: b[2], used: get21(b, 3), hash: get35(b, 6) >>> 0 };
  if (sub === CHECK && b.length >= 21)
    return { kind: "check", gen: b[1], pat: b[2], hash: [get35(b, 3) >>> 0, get35(b, 8) >>> 0, get35(b, 13) >>> 0], used: get21(b, 18) };
  return null;
}

// the telemetry's editor block (version 5, app/src/core/remote.h RG_TEL_ED_BYTES; core/edit.h ed_tel): what the FM-1
// shows and plays; with the meters a mixer wants (each track's peak, dB below full scale, 127 silent)
const u14 = (b, o) => b[o] | (b[o + 1] << 7);
export const TEL_V4 = 222, TEL_ED = 50;
export function parseTelemetry(b) {
  if (!b || b[0] < 5 || b.length < TEL_V4 + TEL_ED) return { kind: "telemetry", version: b ? b[0] : 0, ed: null };
  const e = b.subarray(TEL_V4), o = 8 + 36;
  const words = (at) => Array.from({ length: 6 }, (_, i) => u14(e, at + 2 * i));
  return {
    kind: "telemetry", version: b[0], playing: !!(b[o + 9] & 1), peaks: Array.from(b.subarray(32, 44)), out: b[44],
    voices: Array.from(b.subarray(8, 20)), cpu: b[1],
    ed: { track: e[1], sound: e[2], page: e[3], bank: e[4], pat: e[5], queued: e[6] === 127 ? -1 : e[6], picked: e[7], gen: e[8],
          on: !!(e[9] & 1), dirty: !!(e[9] & 2), rec: !!(e[9] & 4), stepMode: !!(e[9] & 8), countIn: !!(e[9] & 16), home: !!(e[9] & 32),
          stepPage: e[10], chainPos: e[11] === 127 ? -1 : e[11] === 126 ? -2 : e[11], pstep: u14(e, 12) === 16383 ? -1 : u14(e, 12),
          steps: Array.from(e.subarray(14, 26), (s) => (s === 127 ? -1 : s)),
          mutes: { view: words(26), waiting: words(38) } },
  };
}

// the link: frames out in order, paced; an edit waits for its ACK (sent again with its seq after ACK_MS, TRIES in
// all), the next one goes after it. timers: { now, set, clear } (tests run their own clock)
export function createLink({ send, timers = {}, state = () => ({ gen: 0, pat: 0 }) } = {}) {
  const now = timers.now || (() => performance.now());
  const setT = timers.set || ((f, ms) => setTimeout(f, ms)), clearT = timers.clear || ((t) => clearTimeout(t));
  const queue = [];
  let busyUntil = 0, pumpT = null, inflight = null, seq = 0, closed = false;
  const out = (b) => { try { send(b); return true; } catch (_) { return false; } };
  function pump() {
    if (closed || pumpT !== null || inflight || !queue.length) return;
    const wait = busyUntil - now();
    if (wait > 0) { pumpT = setT(() => { pumpT = null; pump(); }, wait); return; }
    const it = queue.shift();
    if (it.edit) {
      const s = it.at || state();     // (the generation and pattern the edit was made against: not the ones now)
      seq = (seq + 1) & 0x7F;
      it.bytes[6] = seq; it.bytes[8] = s.gen & 0x7F; it.bytes[9] = s.pat & 0x7F;
      inflight = { ...it, seq, tries: 1, timer: null };
      arm();
    }
    out(it.bytes);
    busyUntil = now() + GAP_MS;
    if (!inflight) it.resolve?.({ code: A.OK });
    pump();
  }
  function arm() {
    inflight.timer = setT(() => {
      if (!inflight) return;
      if (inflight.tries >= TRIES) { const f = inflight; inflight = null; f.resolve({ code: -1, timeout: true }); pump(); return; }
      inflight.tries++;
      out(inflight.bytes);
      busyUntil = now() + GAP_MS;
      arm();
    }, ACK_MS);
  }
  return {
    // a frame out; an edit's (POKE, LOCKS, VERB) promise is its ACK: { code, gen, pat } (code -1: no answer). at:
    // { gen, pat } the copy was at when the edit was made (else the link's state when it goes). front: ahead of the
    // frames waiting (a live punch-in: played now, not after a drag's edits)
    put(bytes, at = null, front = false) {
      return new Promise((resolve) => {
        if (closed) { resolve({ code: -1 }); return; }
        const it = { bytes: Uint8Array.from(bytes), edit: isEdit(bytes), resolve, at };
        if (front) { let i = 0; while (i < queue.length && queue[i].front) i++; it.front = true; queue.splice(i, 0, it); } else queue.push(it);
        pump();
      });
    },
    // an ACK from the FM-1: true when it was the one awaited
    ack(a) {
      if (!inflight || a.seq !== inflight.seq) return false;
      const f = inflight;
      inflight = null;
      clearT(f.timer);
      f.resolve({ code: a.code, gen: a.gen, pat: a.pat });
      busyUntil = Math.max(busyUntil, now());
      pump();
      return true;
    },
    get pending() { return queue.filter((q) => q.edit).length + (inflight ? 1 : 0); },
    close() { closed = true; if (pumpT !== null) clearT(pumpT); if (inflight) { clearT(inflight.timer); inflight.resolve({ code: -1 }); inflight = null; } for (const q of queue.splice(0)) q.resolve?.({ code: -1 }); },
  };
}
