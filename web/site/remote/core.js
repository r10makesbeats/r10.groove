// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The REMOTE pad without its drawing: what is held, the frames that go to the FM-1 and when, the mirror's keep-alive.
// No DOM and no Web MIDI here (tests/web/test_remote_pad.mjs runs it in Node with its own clock).
//
//   const R = createRemote({ send(bytes), on: { rect, input, hello, held, quiet }, timers: { now, set, clear } });
//   R.start()                 the mirror on, the whole screen asked for, a keep-alive every 2 s
//   R.stop({ flush })         every control let go, the mirror off; flush: sent at once too (the tab hides or closes)
//   R.feed(bytes)             a SysEx message from the FM-1: true when it was the mirror's
//   R.down(kind, i, src) / R.up(kind, i, src)     kind "b" a button (bit of frames.js BTN), "k" a key (0..26);
//                             src "ptr" (the pointer) or "kbd" (the computer's keyboard): each holds on its own
//   R.toggle(kind, i)         held until toggled again (shift-click, HOLD)
//   R.turn(enc, n)            n detents on an encoder (index into frames.js ENC)
//   R.releaseAll()            everything up, the held ones too
//   R.held()                  { buttons, keys, heldButtons, heldKeys }: all that is down, and the part kept held
//
// Input goes as fm1-base's remote frames (F0 7D 4C 43: the whole mask of buttons or keys each time), which reach the
// app the way the panel does. They are not tied to the mirror: nothing on the FM-1 lets them go by itself, so stop()
// and releaseAll() always send both masks as zero. Frames leave 30 ms apart or more (back to back the FM-1 may drop
// one), a press stands 60 ms before the next frame; presses made while a frame waits go out together.
import * as F from "./frames.js";

export const KEEPALIVE_MS = 2000, GAP_MS = 30, PRESS_MS = 60, TURN_MS = 25, QUIET_MS = 2500;

export function createRemote({ send, on = {}, timers = {} } = {}) {
  const now = timers.now || (() => performance.now());
  const setT = timers.set || ((f, ms) => setTimeout(f, ms)), clearT = timers.clear || ((t) => clearTimeout(t));
  const st = { ptrB: 0, kbdB: 0, latB: 0, ptrK: 0, kbdK: 0, latK: 0 };
  const due = new Array(F.ENC.length).fill(0);
  const queue = [];
  let sentB = 0, sentK = 0, busyUntil = 0, pumpT = null, turnT = null, aliveT = null, quietT = null, running = false,
      heard = false, lastRefresh = -1e9;

  const allB = () => st.ptrB | st.kbdB | st.latB;
  const allK = () => (st.ptrK | st.kbdK | st.latK) >>> 0;
  const held = () => ({ buttons: allB(), keys: allK(), heldButtons: st.latB, heldKeys: st.latK >>> 0 });

  function out(bytes) { try { send(bytes); return true; } catch (_) { return false; } }
  function pump() {
    if (pumpT !== null || !queue.length) return;
    const go = () => {
      pumpT = null;
      const it = queue.shift();
      if (!it) return;
      out(it.bytes);
      busyUntil = now() + it.gap;
      pump();
    };
    const wait = busyUntil - now();
    if (wait <= 0) go(); else pumpT = setT(go, wait);
  }
  function put(bytes, gap = GAP_MS, input = false) { queue.push({ bytes, gap, input }); pump(); }
  // the masks as they stand now, if they changed since the last frame. A frame still waiting takes the newer mask
  // when both only press or both only let go (a chord is one frame); a press and its release stay two, so no tap is lost
  function mask(kind, m, was) {
    const frame = kind === "k" ? F.keysFrame : F.buttonsFrame, t = queue[queue.length - 1];
    const dir = (a, b) => (b & ~a ? 1 : 0) | (a & ~b ? 2 : 0);         // 1 presses, 2 lets go, 3 both
    if (t && t.kind === kind && dir(t.was, t.mask) === dir(t.mask, m) && dir(t.mask, m) !== 3) {
      t.mask = m; t.bytes = frame(m);
      return;
    }
    queue.push({ bytes: frame(m), gap: m & ~was ? PRESS_MS : GAP_MS, input: true, kind, was, mask: m });
    pump();
  }
  function sync() {
    const b = allB(), k = allK();
    if (b !== sentB) { mask("b", b, sentB); sentB = b; }
    if (k !== sentK) { mask("k", k, sentK); sentK = k; }
    on.held?.(held());
  }
  const field = (kind, src) => (src === "kbd" ? "kbd" : src === "lat" ? "lat" : "ptr") + (kind === "k" ? "K" : "B");
  const bitOf = (kind, i) => {
    const n = kind === "k" ? F.NKEYS : F.BTN.length;
    return Number.isInteger(i) && i >= 0 && i < n ? (1 << i) >>> 0 : 0;
  };
  function down(kind, i, src = "ptr") { const f = field(kind, src); st[f] = (st[f] | bitOf(kind, i)) >>> 0; sync(); }
  function up(kind, i, src = "ptr") { const f = field(kind, src); st[f] = (st[f] & ~bitOf(kind, i)) >>> 0; sync(); }
  function toggle(kind, i) { const f = field(kind, "lat"); st[f] = (st[f] ^ bitOf(kind, i)) >>> 0; sync(); }

  function turn(enc, n) {
    n = Math.trunc(n);
    if (!n || !(enc >= 0 && enc < due.length)) return;
    due[enc] += n;
    if (turnT === null) turnT = setT(flushTurns, TURN_MS);     // (a drag's detents add up into one frame)
  }
  function flushTurns() {
    if (turnT !== null) { clearT(turnT); turnT = null; }
    due.forEach((n, e) => { if (n) { F.turnFrames(e, n).forEach((f) => put(f, GAP_MS, true)); due[e] = 0; } });
  }

  // everything up. always: both masks go as zero even when this page thinks nothing is down
  function letGo() {
    for (const k of Object.keys(st)) st[k] = 0;
    if (turnT !== null) { clearT(turnT); turnT = null; }
    due.fill(0);
    for (let i = queue.length - 1; i >= 0; i--) if (queue[i].input) queue.splice(i, 1);
    const keysFirst = sentK && !sentB;                         // (what is down goes up first)
    sentB = sentK = 0;
    return keysFirst ? [F.keysFrame(0), F.buttonsFrame(0)] : [F.buttonsFrame(0), F.keysFrame(0)];
  }
  function releaseAll(always = true) {
    const was = sentB || sentK || allB() || allK();
    const frames = letGo();
    if (always || was) frames.forEach((f) => put(f));
    on.held?.(held());
  }

  const mirror = F.createMirror({
    rect: (x, y, w, h) => on.rect?.(x, y, w, h),
    input: (s) => on.input?.(s),
    hello: (h) => { heard = true; if (quietT !== null) { clearT(quietT); quietT = null; } on.hello?.(h); },
    gap: () => {                                               // a frame went missing: the whole screen again
      if (!running || now() - lastRefresh < 500) return;
      lastRefresh = now();
      put(F.mirrorRequest(2));
    },
  });
  function alive() {
    aliveT = setT(() => { if (running) { put(F.mirrorRequest(1)); alive(); } }, KEEPALIVE_MS);
  }
  function start() {
    if (running) return;
    running = true; heard = false;
    mirror.resync();
    lastRefresh = now();
    put(F.mirrorRequest(2));
    alive();
    quietT = setT(() => { quietT = null; if (running && !heard) on.quiet?.(); }, QUIET_MS);
  }
  function stop({ flush = false, silent = false } = {}) {
    const was = running;
    running = false;
    if (aliveT !== null) { clearT(aliveT); aliveT = null; }
    if (quietT !== null) { clearT(quietT); quietT = null; }
    const frames = letGo();
    queue.length = 0;
    if (pumpT !== null) { clearT(pumpT); pumpT = null; }
    on.held?.(held());
    if (silent) return;                                        // (the FM-1 is gone: nothing to tell)
    if (was) frames.push(F.mirrorRequest(0));
    // flush: at once (a hidden tab's timers are slowed to a second, a closing page has none), then once more through
    // the queue in case the FM-1 dropped one of the frames sent back to back
    if (flush) { frames.forEach(out); busyUntil = now() + GAP_MS; }
    frames.forEach((f) => put(f));
  }
  function feed(d) {
    if (!d || d.length < 4 || d[0] !== 0xF0 || d[1] !== 0x00 || d[2] !== 0x32) return false;   // pack7(00 59 ..)
    if (!running) return true;
    return mirror.feed(Array.from(d));
  }

  return { start, stop, feed, down, up, toggle, turn, releaseAll, held, screen: mirror.screen, stats: mirror.stats,
           get running() { return running; }, get heard() { return heard; } };
}

// the computer's keyboard: the FM-1's 16 white keys (the steps) as two piano rows, Q to I white 1-8 and Z to , white
// 9-16, each black key on the row above between the two white letters it sits between on the FM-1 (black keys in the
// gaps 1-2 2-3 3-4 5-6 6-7 8-9 | 9-10 10-11 12-13 13-14 15-16: 2 3 4 6 7 9 and S D G H K). Key ids: 0 = F3 .. 26 = G5
export const KEYMAP = {
  KeyQ: 0, Digit2: 1, KeyW: 2, Digit3: 3, KeyE: 4, Digit4: 5, KeyR: 6, KeyT: 7, Digit6: 8, KeyY: 9, Digit7: 10, KeyU: 11,
  KeyI: 12, Digit9: 13,
  KeyZ: 14, KeyS: 15, KeyX: 16, KeyD: 17, KeyC: 18, KeyV: 19, KeyG: 20, KeyB: 21, KeyH: 22, KeyN: 23, KeyM: 24, KeyK: 25,
  Comma: 26,
};
export const BTNMAP = { Space: "PLAY", Enter: "REC", Digit1: "HOME", Backquote: "FX", Digit0: "SEQ", Minus: "OCT-", Equal: "OCT+" };
// what is printed on each computer key (for the drawing)
export const KEYCAP = { Comma: ",", Period: ".", Semicolon: ";", Slash: "/", Space: "SPACE", Enter: "ENTER", Backquote: "`",
                        Minus: "-", Equal: "=" };
export const capOf = (code) => KEYCAP[code] || code.replace(/^Key|^Digit/, "");
