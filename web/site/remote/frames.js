// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The remote's SysEx, as bytes: what goes to the FM-1 and how its answers read. No DOM and no Web MIDI here, so
// tests/web/test_frames.mjs runs it in Node against fm1-base's tools/fm1_remote.py (the same commands, the same bytes).
// One copy for both pages: the site's REMOTE pad (remote.js beside this file) and the local remote page
// (web/remote/, which tools/remote_web.sh builds with this file copied beside it).
//
// The frames are fm1-base's own (read there, never changed here):
//   F0 7D 4C 43 op ... F7   the remote (device/main_fm1.c remote_frame): 1 buttons, 2 keys, 3 a turn, 4 MASTER
//   F0 7D 4C 47 F7          the log (log_frame): one line a frame, then "end"
//   F0 7D 4C 48 F7          the crash history (device/crashlog.c), F0 7D 4C 53 F7 the debug stats (device/dbgstats.c)
//   F0 7D 53 52 cmd .. F7   the screen reader (device/announce.c): 1 HELLO, 2 BYE, 3 WHERE; 16 SAY flags text
//   F0 pack7(00 59 ..) F7   the screen mirror, only in a firmware built with mirror = true (device/mirror.c)
// and r10.groove's own (firmware 0.1.4 on, docs/REMOTE.md § The app's frames): F0 7D 52 47 ("RG") cmd ... F7.

export const BTN = ["FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"];
export const ENC = ["SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"];
export const NKEYS = 27;
export const LC = [0x7D, 0x4C, 0x43], LG = [0x7D, 0x4C, 0x47], LH = [0x7D, 0x4C, 0x48], LS = [0x7D, 0x4C, 0x53];
export const SR = [0x7D, 0x53, 0x52];
export const RG = [0x7D, 0x52, 0x47];      // r10.groove's own frames (core/remote.h, docs/REMOTE.md)
export const MASTER_POT = 4097;            // MASTER back to the pot's own

const sx = (...b) => [0xF0, ...b, 0xF7];
const head = (d, h) => d.length >= 4 && d[0] === 0xF0 && d[1] === h[0] && d[2] === h[1] && d[3] === h[2];

// ------------------------------------------------------------------------------------------------ to the FM-1
export const buttonsFrame = (mask) => sx(...LC, 1, mask & 0x7F, (mask >> 7) & 0x7F);
export const keysFrame = (k) => sx(...LC, 2, k & 0x7F, (k >> 7) & 0x7F, (k >> 14) & 0x7F, (k >> 21) & 0x7F);
// n detents on encoder e (an index into ENC): one frame per 63 detents at most, as fm1_remote.py splits them
export function turnFrames(e, n) {
  const out = [];
  n = Math.trunc(n);
  while (n) {
    const step = Math.max(-63, Math.min(63, n));
    out.push(sx(...LC, 3, e, 64 + step));
    n -= step;
  }
  return out;
}
// MASTER at v (0..4096, clamped as fm1_remote.py does); masterFrame("pot"): the pot's own again
export function masterFrame(v) {
  v = v === "pot" ? MASTER_POT : Math.max(0, Math.min(4096, Math.round(v)));
  return sx(...LC, 4, v & 0x7F, v >> 7);
}
export const logRequest = () => sx(...LG);
export const crashRequest = (clear = false) => sx(...LH, ...(clear ? [0x43, 0x4C, 0x52] : []));
export const statsRequest = (clear = false) => sx(...LS, ...(clear ? [0x43, 0x4C, 0x52] : []));
export const srHelloFrame = () => sx(...SR, 1, 1);
export const srByeFrame = () => sx(...SR, 2);
export const srWhereFrame = () => sx(...SR, 3);

// fm1_remote.py's commands (its docstring) -> steps: { frame, gap } (gap: ms to wait after it, as fm1_remote.py
// sleeps), { wait }, { ask: "screen" | "log" | "crashes" | "stats", clear }, { listen: true }. state { btn, keys } is
// read and updated (the page's held buttons and keys). Throws on a command it does not know.
export function compile(args, state = { btn: 0, keys: 0 }) {
  const steps = [];
  const f = (frame, gap) => steps.push({ frame, gap });
  const bit = (name) => {
    const i = BTN.indexOf(String(name).toUpperCase());
    if (i < 0) throw new Error(`no button ${name} (${BTN.join(" ")})`);
    return 1 << i;
  };
  const keyNo = (s) => {
    const k = Number(s);
    if (!Number.isInteger(k) || k < 0 || k >= NKEYS) throw new Error(`key ${s}: 0..26 (0 = F3)`);
    return k;
  };
  for (let i = 0; i < args.length;) {
    const [c, a = "", b = ""] = [args[i], args[i + 1], args[i + 2]];
    if (c === "press" || c === "release" || c === "tap") {
      const m = bit(a);
      if (c !== "release") { state.btn |= m; f(buttonsFrame(state.btn), c === "tap" ? 80 : 30); }
      if (c !== "press") { state.btn &= ~m; f(buttonsFrame(state.btn), 30); }
      i += 2;
    } else if (c === "key") {
      const m = 1 << keyNo(a);
      if (b !== "down" && b !== "up") throw new Error("key K down | key K up");
      state.keys = b === "down" ? state.keys | m : state.keys & ~m;
      f(keysFrame(state.keys), 30);
      i += 3;
    } else if (c === "tapkey") {
      const m = 1 << keyNo(a);
      state.keys |= m; f(keysFrame(state.keys), 100);
      state.keys &= ~m; f(keysFrame(state.keys), 30);
      i += 2;
    } else if (c === "turn") {
      const e = ENC.indexOf(String(a).toUpperCase()), n = Number(b);
      if (e < 0) throw new Error(`no encoder ${a} (${ENC.join(" ")})`);
      if (!Number.isInteger(n)) throw new Error("turn ENC N");
      const fr = turnFrames(e, n);
      fr.forEach((x, j) => f(x, j === fr.length - 1 ? 50 : 0));
      i += 3;
    } else if (c === "master") {
      const v = a === "pot" ? "pot" : Number(a);
      if (v !== "pot" && !Number.isFinite(v)) throw new Error("master 0..4096 | master pot");
      f(masterFrame(v), 50);
      i += 2;
    } else if (c === "wait") {
      steps.push({ wait: Math.max(0, Number(a) || 0) });
      i += 2;
    } else if (c === "listen") {
      f(srHelloFrame(), 0);
      steps.push({ listen: true });
      i += 1;
    } else if (c === "screen" || c === "log") {
      steps.push({ ask: c });
      i += 1;
    } else if (c === "crashes" || c === "stats") {
      const clear = a === "--clear";
      steps.push({ ask: c, clear });
      i += clear ? 2 : 1;
    } else if (c === "release-all") {
      state.btn = state.keys = 0;
      f(buttonsFrame(0), 30); f(keysFrame(0), 30); f(masterFrame("pot"), 30);
      i += 1;
    } else {
      throw new Error(`unknown command ${c}`);
    }
  }
  return steps;
}

// the frames a step sends (an ask's request: "screen" a HELLO, then WHERE, as fm1_remote.py does)
export function stepFrames(s) {
  if (s.frame) return [s.frame];
  if (s.ask === "screen") return [srHelloFrame(), srWhereFrame()];
  if (s.ask === "log") return [logRequest()];
  if (s.ask === "crashes") return [crashRequest(s.clear)];
  if (s.ask === "stats") return [statsRequest(s.clear)];
  return [];
}

// ------------------------------------------------------------------------------------------------ from the FM-1
const text = (d, from) => String.fromCharCode(...Array.from(d.slice(from, d.length - 1)).map((b) => b & 0x7F));

// a SysEx message from the FM-1 -> { kind, ... } or null (not one of these)
export function classify(d) {
  if (!d || d[0] !== 0xF0 || d[d.length - 1] !== 0xF7) return null;
  if (head(d, SR)) {
    if (d[4] === 1) {
      const [name = "", words = ""] = text(d, 6).split("\0");
      return name ? { kind: "hello", name, words } : { kind: "echo" };   // (a loopback's HELLO has no name)
    }
    if (d[4] === 16) return { kind: "say", flags: d[5] | 0, text: text(d, 6) };
    return { kind: "echo" };
  }
  if (head(d, LG)) return { kind: "log", text: text(d, 4) };
  if (head(d, LH)) return { kind: "crash", text: text(d, 4) };
  if (head(d, LS)) return { kind: "stat", text: text(d, 4) };
  if (head(d, LC)) return { kind: "ack", op: d.length > 5 ? d[4] : 0 };
  if (head(d, RG)) return { kind: "app", cmd: d[4], body: Array.from(d.slice(5, d.length - 1)) };
  if (d.length > 3 && d[1] === 0x00 && d[2] === 0x32) return { kind: "mirror" };   // pack7(00 59 ..) starts 00 32
  return null;
}

// the app's log lines (app/app.c app_log: "groove cores 2 at start 2 gave_up 0 bad 0", "groove cpu 41 xruns 0 est
// 38/35", "groove jobs N redo N", "groove c2 30 stk N voices N", "groove sheds N") -> an object of the numbers they
// carry, or null (another line: fm1-base's crash, supplies, radio)
export function grooveLine(t) {
  const w = String(t).trim().split(/\s+/);
  if (w[0] !== "groove" || w.length < 3) return null;
  const out = {};
  const name = { cores: "cores", at: "coresAtStart", gave_up: "gaveUp", bad: "bad", cpu: "cpu", xruns: "xruns",
                 est: "est", jobs: "jobs", redo: "redo", c2: "c2", stk: "stk", voices: "voices", sheds: "sheds" };
  for (let i = 1; i + 1 < w.length; i++) {
    let k = w[i], v = w[i + 1];
    if (k === "at" && v === "start") { v = w[i + 2]; i++; }
    if (!(k in name)) continue;
    if (k === "est") {
      const [a, b] = v.split("/").map(Number);
      if (Number.isFinite(a)) out.est0 = a;
      if (Number.isFinite(b)) out.est1 = b;
    } else if (/^-?\d+$/.test(v)) out[name[k]] = Number(v);
    i++;
  }
  return Object.keys(out).length ? out : null;
}

// the crash history's answer (each frame's text) -> { recs, end }, as fm1_remote.py parse_crash_frames
const CRASH_HEX = new Set(["vec", "pc", "rets", "sp", "emu", "dbg", "psr", "build"]);
const STAT_HEX = new Set(["build", "flags", "cpu2", "bt"]);
const idx = (s) => s.split("/").map(Number);
const pairsOf = (w) => { const kv = {}; for (let i = 2; i + 1 < w.length; i += 2) kv[w[i]] = w[i + 1]; return kv; };
export function parseCrashes(texts) {
  const recs = new Map();
  let end = null;
  for (const t of texts) {
    const w = t.trim().split(/\s+/);
    if (!w[0]) continue;
    if (w[0] === "end" && w.length === 2) end = Number(w[1]);
    else if ((w[0] === "crash" || w[0] === "regs") && w.length % 2 === 0) {
      const [i, n] = idx(w[1]), kv = pairsOf(w);
      const r = recs.get(i) || { i, n };
      recs.set(i, r);
      if (w[0] === "crash") {
        for (const [k, v] of Object.entries(kv)) r[k === "n" ? "count" : k] = CRASH_HEX.has(k) ? parseInt(v, 16) : Number(v);
      } else r.regs = Object.fromEntries(Object.entries(kv).map(([k, v]) => [k, parseInt(v, 16)]));
    } else if (w[0] === "stk" && w.length === 10) {
      const [i, n] = idx(w[1]);
      const r = recs.get(i) || { i, n };
      recs.set(i, r);
      r.stk = Object.fromEntries(Object.entries(pairsOf(w)).map(([k, v]) => [k, Number(v)]));
    }
  }
  return { recs: [...recs.keys()].sort((a, b) => a - b).map((k) => recs.get(k)), end };
}
const hx = (v) => (v >>> 0).toString(16).toUpperCase().padStart(8, "0");
export function formatCrash(r) {
  const lines = [`crash ${r.i}/${r.n}: n ${r.count} vec 0x${(r.vec >>> 0).toString(16)} pc ${hx(r.pc)} rets ${hx(r.rets)}`,
                 `  sp ${hx(r.sp)} at ${r.ms} ms, emu ${hx(r.emu)} dbg ${hx(r.dbg)} psr ${hx(r.psr)}, build ${hx(r.build)}, seq ${r.seq}`];
  if (r.regs) {
    const rs = Array.from({ length: 16 }, (_, k) => `r${k} ${hx(r.regs[`r${k}`])}`);
    lines.push("  " + rs.slice(0, 8).join(" "), "  " + rs.slice(8).join(" "), `  usp ${hx(r.regs.usp)} ssp ${hx(r.regs.ssp)}`);
  }
  if (r.stk) lines.push(`  stk main ${r.stk.main} irq ${r.stk.irq} c1 ${r.stk.c1} bytes left` +
                        (r.stk.guard ? ", a stack ran into its guard" : ""));
  return lines;
}
// the debug stats' answer -> { recs, end }, as fm1_remote.py parse_stats_frames
export function parseStats(texts) {
  const recs = new Map();
  let end = null;
  const rec = (s) => { const [i, n] = idx(s); if (!recs.has(i)) recs.set(i, { i, n }); return recs.get(i); };
  for (const t of texts) {
    const w = t.trim().split(/\s+/);
    if (!w[0]) continue;
    if (w[0] === "end" && w.length === 2) end = Number(w[1]);
    else if (w[0] === "stk" && w.length === 13 && w[6] === "ever") {
      const r = rec(w[1]);
      r.stk = { [w[2]]: Number(w[3]), [w[4]]: Number(w[5]) };
      r.ever = { [w[7]]: Number(w[8]), [w[9]]: Number(w[10]), [w[11]]: Number(w[12]) };
    } else if ((w[0] === "stat" || w[0] === "app") && w.length >= 2 && w.length % 2 === 0) {
      const r = rec(w[1]), kv = pairsOf(w);
      if (w[0] === "stat") for (const [k, v] of Object.entries(kv)) r[k] = STAT_HEX.has(k) ? parseInt(v, 16) : Number(v);
      else if (Object.keys(kv).length === 1 && "raw" in kv) r.app = { raw: kv.raw };
      else r.app = Object.fromEntries(Object.entries(kv).map(([k, v]) => [k, Number(v)]));
    }
  }
  return { recs: [...recs.keys()].sort((a, b) => a - b).map((k) => recs.get(k)), end };
}
export function formatStats(r) {
  const fl = [[1, "periodic"], [2, "crash"], [4, "playing"], [8, "on"]].filter(([b]) => (r.flags || 0) & b).map(([, n]) => n)
    .join(",") || "-";
  const up = Math.floor((r.up || 0) / 60), h = Math.floor(up / 60), m = up % 60;
  const app = r.app || {}, stk = r.stk || {}, ever = r.ever || {};
  const appS = "raw" in app ? app.raw : Object.entries(app).map(([k, v]) => `${k} ${v}`).join(" ");
  const h2 = (v) => (v || 0).toString(16).toUpperCase().padStart(2, "0");
  return `stat ${r.i}/${r.n} seq ${r.seq} up ${h}:${String(m).padStart(2, "0")} [${fl}] boots ${r.boots} crashes ${r.crashes} ` +
    `late ${r.late} maxus ${r.maxus} gap ${r.gap} lock ${r.lock} pass ${r.pass} prog ${r.prog} cpu2 ${h2(r.cpu2)} bt ${h2(r.bt)} ` +
    `wifi ${r.wifi} | stk main ${stk.main ?? -1} irq ${stk.irq ?? -1} ever main ${ever.main ?? -1} irq ${ever.irq ?? -1} ` +
    `c1 ${ever.c1 ?? -1} | ${appS}`;
}

// ------------------------------------------------------------------------------------------------ the screen mirror
// fm1-base device/mirror.c (a firmware built with mirror = true): F0 pack7(00 59 cmd len24 body ~sum8(body)) F7.
// Written from the protocol in mirror.c's header; tests/web/test_frames.mjs codes a rect and reads it back.
export const MR_REQ = 0x50, MR_RECT = 0x51, MR_FILL = 0x52, MR_INPUT = 0x53;
export function pack7(bytes) {
  const out = [];
  let acc = 0, nb = 0;
  for (const b of bytes) {
    acc |= (b & 0xFF) << nb; nb += 8;
    while (nb >= 7) { out.push(acc & 0x7F); acc >>>= 7; nb -= 7; }
  }
  if (nb) out.push(acc & 0x7F);
  return out;
}
export function unpack7(src) {
  const out = [];
  let acc = 0, nb = 0;
  for (const b of src) {
    acc |= (b & 0x7F) << nb; nb += 7;
    if (nb >= 8) { out.push(acc & 0xFF); acc >>>= 8; nb -= 8; }
  }
  return out;
}
export function mirrorFrame(cmd, body) {
  const sum = body.reduce((s, v) => s + v, 0);
  const n = body.length;
  return [0xF0, ...pack7([0x00, 0x59, cmd, n & 255, (n >> 8) & 255, (n >> 16) & 255, ...body, ~sum & 0xFF]), 0xF7];
}
export const mirrorRequest = (op) => mirrorFrame(MR_REQ, [op]);   // 0 off, 1 on (and the keep-alive), 2 refresh
const mrHash = (c) => (Math.imul(c, 40503) >>> 10) & 63;

// on: { rect(x, y, w, h), input(s), hello(h), gap() }; screen: 240 x 240 RGB565 the decoder keeps
export function createMirror(on = {}) {
  const screen = new Uint16Array(240 * 240);
  const stats = { frames: 0, bad: 0, gaps: 0 };
  let seq = -1;
  function rect(b) {
    const x = b[0], y = b[1], w = b[2], h = b[3], total = w * h, cache = new Uint16Array(64);
    let i = 5, p = 0, cur = 0;
    if (!w || !h || x + w > 240 || y + h > 240) return false;
    const put = (c, n) => {
      if (p + n > total) return false;
      for (let k = 0; k < n; k++, p++) screen[(y + Math.floor(p / w)) * 240 + x + (p % w)] = c;
      return true;
    };
    while (i < b.length) {
      const op = b[i++];
      if (op < 0x80) { if (!put(cur, op + 1)) return false; }
      else if (op < 0xC0) { cur = cache[op & 63]; if (!put(cur, 1)) return false; }
      else {
        if (i + 2 > b.length) return false;
        cur = (b[i] << 8) | b[i + 1]; i += 2;
        cache[mrHash(cur)] = cur;
        if (!put(cur, (op & 63) + 1)) return false;
      }
    }
    return p === total;
  }
  function feed(d) {                                   // one whole F0..F7 message
    if (d[0] !== 0xF0 || d[d.length - 1] !== 0xF7) return false;
    const m = unpack7(d.slice(1, -1));
    if (m.length < 7 || m[0] !== 0 || m[1] !== 0x59) return false;
    const n = m[3] | (m[4] << 8) | (m[5] << 16);
    let sum = 0;
    for (let i = 6; i < 6 + n; i++) sum += m[i];
    if (n + 7 !== m.length || (~sum & 0xFF) !== m[6 + n]) { stats.bad++; return true; }
    const cmd = m[2], b = m.slice(6, 6 + n);
    stats.frames++;
    if (cmd === MR_RECT || cmd === MR_FILL) {
      if (seq >= 0 && b[4] !== seq) { stats.gaps++; on.gap?.(); }
      seq = (b[4] + 1) & 255;
    }
    if (cmd === MR_RECT) {
      if (!rect(b)) { stats.bad++; on.gap?.(); }
      on.rect?.(b[0], b[1], b[2], b[3]);
    } else if (cmd === MR_FILL && n >= 7) {
      const c = (b[5] << 8) | b[6], x = b[0], y = b[1], w = b[2], h = b[3];
      for (let j = y; j < Math.min(240, y + h); j++) screen.fill(c, j * 240 + x, j * 240 + Math.min(240, x + w));
      on.rect?.(x, y, w, h);
    } else if (cmd === MR_INPUT && n >= 21) {
      const u32 = (o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
      const lit = b[15] | (b[16] << 8);
      on.input?.({ buttons: b[0] | (b[1] << 8), keys: u32(2), master: b[13] | (b[14] << 8), litButtons: lit & 0x7FFF,
                   playRed: !!(lit & 0x8000), litKeys: u32(17), dimButtons: n >= 27 ? b[21] | (b[22] << 8) : 0, dimKeys: n >= 27 ? u32(23) : 0 });
    } else if (cmd === MR_REQ && n >= 4) {
      on.hello?.({ version: b[0], on: !!b[1], w: b[2] + 1, h: b[3] + 1 });
    }
    return true;
  }
  return { feed, screen, stats, resync() { seq = -1; } };
}
export const rgb565 = (c) => [((c >> 11) & 31) * 255 / 31 | 0, ((c >> 5) & 63) * 255 / 63 | 0, (c & 31) * 255 / 31 | 0];

// ------------------------------------------------------------------------------------------------ r10.groove's own
// r10.groove's own frames (app/src/core/remote.h, docs/REMOTE.md § The app's frames), F0 7D 52 47 cmd ... F7, 7-bit
// bytes, firmware 0.1.4 on. An older firmware never answers; the page says so.
export const RG_TELEMETRY = 0x01, RG_STRIP = 0x02, RG_BENCH = 0x03, RG_TEXT = 0x10, RG_END = 0x11;
export const RG_F_PLAYING = 1, RG_F_BENCH = 2, RG_F_MIRROR = 4, RG_F_DEV = 16;   // DEV (0.4.3): a dev build, the bench in it
export const rgFrame = (cmd, ...body) => sx(...RG, cmd, ...body.map((b) => b & 0x7F));
export const telemetryOn = (hz) => rgFrame(RG_TELEMETRY, Math.max(0, Math.min(30, hz | 0)));   // 0 = off
// the bench request (docs/REMOTE.md § The bench): core2 opt-in; only (0.2.9): the kinds of rows to run, a comma list
// or an array of their first words -> a mask, 7 bits a byte, lowest first (none: every row, the old frame's bytes)
export const BENCH_KINDS = { pool: 0, c2: 1, eng: 2, post: 3, fx: 4, send: 5, master: 6, pin: 7, mix: 8, micro: 9,
                             stage: 10, mixst: 11, cont: 12, song: 13, mixq: 14, mixp: 15, mixn: 15, mixcp: 16,
                             cache: 17, live: 18, livex: 19, noteon: 20, span: 20 };
export function benchMask(only) {
  let m = 0;
  for (const k of Array.isArray(only) ? only : String(only ?? "").split(/[\s,]+/)) if (k in BENCH_KINDS) m |= 1 << BENCH_KINDS[k];
  return m;
}
// pattern (0.2.10): the pattern to pick first for the song and live rows, 1..64 (A1 .. D16; 0: as it is)
export function benchRequest(core2 = false, only = null, pattern = 0) {
  const m = benchMask(only), p = pattern >= 1 && pattern <= 64 ? pattern | 0 : 0;
  if (m || p) return rgFrame(RG_BENCH, core2 ? 1 : 0, m & 0x7F, (m >> 7) & 0x7F, (m >> 14) & 0x7F, ...(p ? [p] : []));
  return core2 ? rgFrame(RG_BENCH, 1) : rgFrame(RG_BENCH);
}
export const RG_LOAD = 0x06;                                        // 0.2.9: a saved slot (0..3) into the stopped FM-1
export const loadRequest = (slot) => rgFrame(RG_LOAD, slot & 3);
const u14 = (b, o) => (b[o] | (b[o + 1] << 7));
// a telemetry body (docs/REMOTE.md § Telemetry): version 5, 4 or 3 (0.2.7, 0.2.6: version 2's bytes, then the render's stage profile,
// which tools/device_remote.py --prof reads; not shown here), 2 (12 tracks, 55 bytes) or 1 (8 tracks, 43): cpu % core 1,
// core 2 (its job), est % core 1, core 2, xruns (u14: two 7-bit bytes, low first), cores running, voices per track,
// engine id per track, peak per track (dB below full scale 0..126, 127 silent), master out peak, send A and B input
// peaks (the same scale), sheds (u14), the governor's correction per core (u14 each, x 100), flags (1 playing, 2
// bench, 4 mirror built), the bench's progress % (127: none)
export function parseTelemetry(b) {
  const n = b[0] >= 2 ? 12 : b[0] === 1 ? 8 : 0;   // (5, 0.5.0: version 4's, then the editor's block: editor/protocol.js)
  if (!n || b.length < 8 + 3 * n + 11) return null;
  const tr = (o) => b.slice(o, o + n), o = 8 + 3 * n;
  return { cpu: [b[1], b[2]], est: [b[3], b[4]], xruns: u14(b, 5), cores: b[7], voices: tr(8), engines: tr(8 + n),
           peaks: tr(8 + 2 * n), out: b[o], sends: [b[o + 1], b[o + 2]], sheds: u14(b, o + 3),
           ratio: [u14(b, o + 5) / 100, u14(b, o + 7) / 100], flags: b[o + 9],
           playing: !!(b[o + 9] & RG_F_PLAYING), bench: b[o + 9] & RG_F_BENCH ? b[o + 10] : null,
           mirror: !!(b[o + 9] & RG_F_MIRROR) };
}
// a bench row (core/bench.h bench_row): "eng VA m0 r44 v1 pm 33.1 c2 40.2", "fx SAT typ mono pm 0.3", "c2 job off"
// -> { name, pm, c2 } (pm, c2 null when absent); the answer's own lines ("bench start ..", "bench: ..", "bench done"): null.
// The live rows (0.2.9) read the same way: "live LOWLAT c2 voices pm 570.2 max 1100.3" is the row "live LOWLAT c2
// voices" at 570.2; "live LOWLAT late 850 of 1723 xr 800" has no pm (its name is the whole line)
export function parseBenchRow(text) {
  const w = String(text).trim().split(/\s+/);
  if (!w[0] || w[0].startsWith("bench")) return null;
  const i = w.indexOf("pm");
  if (i < 0) return { name: w.join(" "), pm: null, c2: null };
  const rest = w.slice(i + 2), k = rest.indexOf("c2");
  return { name: w.slice(0, i).join(" "), pm: Number(w[i + 1]), c2: k >= 0 && k + 1 < rest.length ? Number(rest[k + 1]) : null };
}

// ------------------------------------------------------------------------------------------------ backup and restore
// DUMP and RESTORE (firmware 0.1.6 on: app/src/core/xfer.h, docs/REMOTE.md § Backup and restore). A project goes as the
// bytes a save writes, 7-bit packed in groups (a byte of the group's top bits, bit i byte i's, then up to 7 bytes'
// low 7 bits); offsets, lengths and CRC-32s as 5 bytes of 7 bits, lowest first. tools/export_project.py speaks the same.
export const RG_DUMP = 0x04, RG_RESTORE = 0x05;
export const XF_HEAD = 0, XF_DATA = 1, XF_END = 2, XF_ABORT = 3, XF_CURRENT = 0x7F, XF_RX_MAX = 448;
export const PROJECT_MAGIC = [0x31, 0x47, 0x52, 0x50];   // "1GRP": a project's first bytes
export function xfPack7(bytes) {
  const out = [];
  for (let i = 0; i < bytes.length; i += 7) {
    const g = Array.from(bytes.slice(i, i + 7));
    out.push(g.reduce((t, b, j) => t | (((b >> 7) & 1) << j), 0), ...g.map((b) => b & 0x7F));
  }
  return out;
}
export function xfUnpack7(src) {
  const out = [];
  for (let i = 0; i < src.length;) {
    const top = src[i++], g = src.slice(i, i + 7);
    if (!g.length) return null;
    g.forEach((b, j) => out.push((b & 0x7F) | (((top >> j) & 1) << 7)));
    i += g.length;
  }
  return out;
}
export const u35 = (v) => [0, 1, 2, 3, 4].map((i) => (v >>> (7 * i)) & 0x7F);
export const get35 = (b, o) => (b[o] | (b[o + 1] << 7) | (b[o + 2] << 14) | (b[o + 3] << 21) | ((b[o + 4] & 15) << 28)) >>> 0;
const CRC_T = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();
export function crc32(bytes) {        // the usual CRC-32 (the firmware's jstore_crc32)
  let c = 0xFFFFFFFF;
  for (const b of bytes) c = CRC_T[(c ^ b) & 255] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}
export const dumpRequest = (src) => rgFrame(RG_DUMP, src);   // 0..3 a saved slot, XF_CURRENT the project in RAM
// RESTORE's frames for bytes into slot (0-based): begin, the pieces, commit; each answered "restore: ..." (a text line)
export function restoreFrames(bytes, slot) {
  const b = Array.from(bytes), out = [sx(...RG, RG_RESTORE, XF_HEAD, slot & 0x7F, ...u35(b.length), ...u35(crc32(b)))];
  for (let off = 0; off < b.length; off += XF_RX_MAX)
    out.push(sx(...RG, RG_RESTORE, XF_DATA, ...u35(off), ...xfPack7(b.slice(off, off + XF_RX_MAX))));
  out.push(sx(...RG, RG_RESTORE, XF_END));
  return out;
}
// a dump's frames (classify()'s app bodies of cmd RG_DUMP, in order) gathered: feed() each; done / error / bytes
export function createDump() {
  const st = { len: -1, crc: 0, bytes: null, done: false, error: "" };
  st.feed = (body) => {
    if (body[0] === XF_HEAD && body.length >= 12) {
      st.len = get35(body, 2); st.crc = get35(body, 7); st.bytes = new Uint8Array(st.len);
    } else if (body[0] === XF_DATA && st.bytes) {
      const off = get35(body, 1), d = xfUnpack7(body.slice(6));
      if (!d || off + d.length > st.len) { st.error = "a bad piece"; return; }
      st.bytes.set(d, off);
    } else if (body[0] === XF_END && st.bytes) {
      st.done = true;
      if (get35(body, 1) !== st.crc || crc32(st.bytes) !== st.crc) st.error = "the CRC does not hold";
    }
  };
  return st;
}
