// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The site's REMOTE pad without a browser or an FM-1 (web/site/remote/core.js on a clock of this file's own): mirror
// frames made here are fed in and the picture, the lights and the refresh after a lost frame checked; then the frames
// the pad sends for a press, a hold, a release, a knob turn, the window losing the focus and the pad being left,
// byte for byte and never closer than 30 ms.
//   node tests/web/test_remote_pad.mjs
import * as F from "../../web/site/remote/frames.js";
import { createRemote, KEYMAP, BTNMAP, KEEPALIVE_MS, GAP_MS, QUIET_MS } from "../../web/site/remote/core.js";

let checks = 0, fails = 0;
const hex = (b) => Array.from(b, (x) => x.toString(16).padStart(2, "0")).join(" ");
function eq(name, got, want) {
  checks++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { fails++; console.log(`FAIL ${name}\n  got  ${g}\n  want ${w}`); }
}
const ok = (name, v) => eq(name, !!v, true);

// a clock: timers run in order as the time is moved on
function rig() {
  let t = 0, id = 0;
  const timers = new Map(), sent = [], seen = { rects: [], inputs: [], hellos: 0, quiet: 0, held: null };
  const R = createRemote({
    send: (b) => { if (rig.down) throw new Error("not linked"); sent.push({ t, hex: hex(b) }); },
    on: { rect: (...a) => seen.rects.push(a), input: (s) => seen.inputs.push(s), hello: () => seen.hellos++, quiet: () => seen.quiet++,
          held: (h) => { seen.held = h; } },
    timers: { now: () => t, set: (f, ms) => { timers.set(++id, { at: t + Math.max(0, ms), f }); return id; }, clear: (i) => timers.delete(i) },
  });
  const run = (ms) => {
    const end = t + ms;
    for (;;) {
      let next = null;
      for (const [i, x] of timers) if (x.at <= end && (!next || x.at < next[1].at)) next = [i, x];
      if (!next) break;
      timers.delete(next[0]); t = next[1].at; next[1].f();
    }
    t = end;
  };
  const take = () => sent.splice(0).map((s) => s.hex);
  return { R, run, take, sent, seen, timers, get t() { return t; } };
}
const BTN = (n) => 1 << F.BTN.indexOf(n);
const bf = (m) => hex(F.buttonsFrame(m)), kf = (m) => hex(F.keysFrame(m)), mq = (op) => hex(F.mirrorRequest(op));

// ---- 1. the mirror: on with the whole screen asked for, kept alive every 2 s, its frames decoded
{
  const r = rig();
  r.R.start();
  eq("start asks for the whole screen", r.take(), [mq(2)]);
  ok("hello heard", r.R.feed(F.mirrorFrame(F.MR_REQ, [5, 1, 239, 239])) && r.seen.hellos === 1 && r.R.heard);
  r.run(KEEPALIVE_MS * 2 + 10);
  eq("a keep-alive every 2 s", r.take(), [mq(1), mq(1)]);
  r.run(QUIET_MS);
  eq("heard: never called quiet", r.seen.quiet, 0);
  r.take();
  // a fill, then a coded rect: 4 x 2 at (10, 20): three of red, one of white (a new colour), then red from the cache
  // (one pixel) and three more of it
  const red = 0xF800, white = 0xFFFF, hash = (c) => (Math.imul(c, 40503) >>> 10) & 63;
  r.R.feed(F.mirrorFrame(F.MR_FILL, [0, 0, 240, 240, 0, 0x08, 0x41]));
  r.R.feed(F.mirrorFrame(F.MR_RECT, [10, 20, 4, 2, 1, 0xC0 | 2, red >> 8, red & 255, 0xC0, white >> 8, white & 255, 0x80 | hash(red), 2]));
  const px = (x, y) => r.R.screen[y * 240 + x];
  eq("the picture", [px(0, 0), px(239, 239), px(10, 20), px(12, 20), px(13, 20), px(10, 21), px(13, 21), px(14, 21)],
     [0x0841, 0x0841, red, red, white, red, red, 0x0841]);
  eq("the rectangles to paint", r.seen.rects, [[0, 0, 240, 240], [10, 20, 4, 2]]);
  // the lights: SEQ and PLAY lit, PLAY red, keys 0 and 26, HOME dim
  const lit = BTN("SEQ") | BTN("PLAY") | 0x8000, lk = (1 | (1 << 26)) >>> 0;
  r.R.feed(F.mirrorFrame(F.MR_INPUT, [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, lit & 255, lit >> 8, lk & 255, 0, 0, lk >>> 24,
                                      BTN("HOME"), 0, 0, 0, 0, 0]));
  const s = r.seen.inputs[0];
  eq("the lights", [s.litButtons, s.playRed, s.litKeys, s.dimButtons, s.dimKeys, s.master], [BTN("SEQ") | BTN("PLAY"), true, lk, BTN("HOME"), 0, 4096]);
  // a frame lost (seq 2 never came): the whole screen asked for again, once for a burst of gaps
  r.run(600);
  r.take();
  r.R.feed(F.mirrorFrame(F.MR_FILL, [0, 0, 8, 8, 3, 0, 0]));
  r.R.feed(F.mirrorFrame(F.MR_FILL, [0, 0, 8, 8, 9, 0, 0]));
  r.run(100);
  eq("a lost frame: one refresh", r.take(), [mq(2)]);
  eq("other SysEx is not the mirror's", [r.R.feed([0xF0, 0x7D, 0x4C, 0x43, 1, 0xF7]), r.R.feed([0xF0, 0x7D, 0x52, 0x47, 0x10, 0x41, 0xF7])], [false, false]);
  ok("a frame with a bad sum is counted, not drawn", (() => { const f = F.mirrorFrame(F.MR_FILL, [0, 0, 240, 240, 10, 0xFF, 0xFF]); f[f.length - 2] ^= 1; r.R.feed(f); return r.R.stats.bad === 1 && px(0, 0) === 0; })());
}

// ---- 2. no mirror answers: said once
{
  const r = rig();
  r.R.start();
  r.run(QUIET_MS + 1);
  eq("no hello: quiet", r.seen.quiet, 1);
}

// ---- 3. press, release: the whole mask each time
{
  const r = rig();
  r.R.down("b", F.BTN.indexOf("PLAY"));
  r.run(10);
  r.R.up("b", F.BTN.indexOf("PLAY"));
  r.run(200);
  eq("a click of PLAY", r.sent.map((s) => s.hex), ["f0 7d 4c 43 01 00 08 f7", "f0 7d 4c 43 01 00 00 f7"]);
  ok("a press stands 60 ms", r.sent[1].t - r.sent[0].t >= 60);
  r.take();
  r.R.down("k", 0); r.run(100); r.R.down("k", 25); r.run(100); r.R.up("k", 0); r.run(100); r.R.up("k", 25);
  r.run(500);
  eq("two keys, overlapping", r.take(), [kf(1), kf(1 | (1 << 25)), kf(1 << 25), kf(0)]);
  r.R.down("k", 0); r.run(1); r.R.down("k", 4); r.R.down("k", 7); r.run(1); r.R.up("k", 0); r.R.up("k", 4); r.R.up("k", 7);
  r.run(500);
  eq("a chord: the keys that wait go down together, and up together", r.take(), [kf(1), kf(1 | 16 | 128), kf(0)]);
  r.R.down("k", 2); r.R.up("k", 2); r.R.down("k", 2); r.R.up("k", 2); r.run(500);
  eq("two fast taps stay two taps", r.take(), [kf(4), kf(0), kf(4), kf(0)]);
  eq("the last key is bit 26", (r.R.down("k", 26), r.run(100), r.take()), ["f0 7d 4c 43 02 00 00 00 20 f7"]);
  r.R.up("k", 26); r.run(100); r.take();
  r.R.down("k", 27); r.R.down("b", 14); r.R.down("b", -1); r.run(100);
  eq("no such key or button: nothing sent", r.take(), []);
}

// ---- 4. hold: HOME stays down while keys are clicked, by the pointer and by the computer's keyboard at once
{
  const r = rig(), HOME = F.BTN.indexOf("HOME");
  r.R.toggle("b", HOME);
  r.run(100);
  r.R.down("k", 25); r.run(100); r.R.up("k", 25); r.run(100);
  eq("HOME held, then a key", r.take(), [bf(0x40), kf(1 << 25), kf(0)]);
  eq("what is held", [r.R.held().buttons, r.R.held().heldButtons, r.seen.held.heldButtons], [0x40, 0x40, 0x40]);
  r.R.down("b", HOME, "ptr"); r.R.up("b", HOME, "ptr");            // a plain click of a held button changes nothing
  r.R.down("b", HOME, "kbd"); r.R.up("b", HOME, "kbd");
  r.run(100);
  eq("a held button stays down under a click", r.take(), []);
  r.R.down("k", 3, "ptr"); r.R.down("k", 3, "kbd"); r.R.up("k", 3, "ptr"); r.run(100);
  eq("a key held twice goes up with the last hand", r.take(), [kf(8)]);
  r.R.up("k", 3, "kbd"); r.run(100); r.take();
  r.R.toggle("b", HOME);
  r.run(100);
  eq("HOME let go", r.take(), [bf(0)]);
}

// ---- 5. knobs: detents add up into one frame; frames never closer than 30 ms
{
  const r = rig();
  r.R.turn(3, 1); r.R.turn(3, 1); r.R.turn(6, -2); r.R.turn(0, 0); r.R.turn(9, 1);
  r.run(200);
  eq("K1 +2, K4 -2", r.take(), ["f0 7d 4c 43 03 03 42 f7", "f0 7d 4c 43 03 06 3e f7"]);
  r.R.turn(0, 100); r.run(300);
  eq("a long turn splits at 63", r.take(), ["f0 7d 4c 43 03 00 7f f7", "f0 7d 4c 43 03 00 65 f7"]);
  r.R.start();
  for (let i = 0; i < 40; i++) { r.R.down("b", i % 14); r.R.turn(i % 7, 1); r.run(7); r.R.up("b", i % 14); r.R.down("k", i % 27); r.run(5); r.R.up("k", i % 27); }
  r.run(20000);
  const gaps = r.sent.slice(1).map((s, i) => s.t - r.sent[i].t);
  ok(`every frame 30 ms or more after the last (closest ${Math.min(...gaps)} ms of ${r.sent.length})`, Math.min(...gaps) >= GAP_MS);
  const last = (p) => r.sent.filter((s) => s.hex.startsWith(p)).pop().hex;
  eq("a storm ends with everything up", [last("f0 7d 4c 43 01"), last("f0 7d 4c 43 02")], [bf(0), kf(0)]);
}

// ---- 6. the window loses the focus: everything up, the held ones too; nothing down: nothing sent
{
  const r = rig();
  r.R.start(); r.run(50); r.take();
  r.R.releaseAll(false); r.run(100);
  eq("blur with nothing down", r.take(), []);
  r.R.toggle("b", F.BTN.indexOf("HOME")); r.R.toggle("k", 4); r.R.down("k", 9, "kbd"); r.R.down("b", F.BTN.indexOf("FX"));
  r.run(300); r.take();
  r.R.turn(2, 5);                                                    // (a turn not yet sent is dropped with them)
  r.R.releaseAll(false);
  r.run(300);
  eq("blur lets everything go", r.take(), [bf(0), kf(0)]);
  eq("nothing is held after", [r.R.held().buttons, r.R.held().keys, r.R.held().heldButtons, r.R.held().heldKeys], [0, 0, 0, 0]);
  r.R.down("k", 2); r.run(5); r.R.releaseAll(false); r.run(300);
  eq("blur with only a key down: the key goes up, queued presses are dropped or undone", r.take().slice(-2), [kf(0), bf(0)]);
  ok("the mirror stays on through a blur", r.R.running);
  r.R.releaseAll(true); r.run(100);
  eq("RELEASE ALL always says so", r.take(), [bf(0), kf(0)]);
}

// ---- 7. the pad is left: everything up, the mirror off, no more keep-alives
{
  const r = rig();
  r.R.start(); r.R.toggle("b", F.BTN.indexOf("FX")); r.run(100); r.take();
  r.R.stop(); r.run(10000);
  eq("leaving: up, up, mirror off, then silence", r.take(), [bf(0), kf(0), mq(0)]);
  ok("mirror frames are swallowed once stopped", r.R.feed(F.mirrorFrame(F.MR_FILL, [0, 0, 240, 240, 0, 0xFF, 0xFF])) && r.R.screen[0] === 0);
  // the tab hides: at once (its timers are slowed), then once more through the queue
  r.R.start(); r.R.down("k", 5); r.run(100); r.take();
  r.R.stop({ flush: true });
  eq("hiding: sent at once", r.sent.map((s) => [s.t, s.hex]), [[r.t, kf(0)], [r.t, bf(0)], [r.t, mq(0)]]);
  r.run(1000);
  eq("hiding: and again, 30 ms apart", r.take().slice(3), [kf(0), bf(0), mq(0)]);
  // the FM-1 unplugged: nothing is sent, nothing throws, the state is clean
  r.R.start(); r.R.toggle("b", 0); r.run(100); r.take();
  rig.down = true;
  r.R.stop({ silent: true }); r.R.down("b", 1); r.R.up("b", 1); r.run(3000);
  rig.down = false;
  eq("unplugged: silent, clean", [r.take(), r.R.held().buttons, r.R.running], [[], 0, false]);
  r.R.start(); r.run(10);
  eq("linked again: the screen asked for again", r.take(), [mq(2)]);
}

// ---- 8. the computer's keyboard: every FM-1 key has a letter, the buttons theirs, none shared
{
  eq("all 27 keys have a computer key", [...new Set(Object.values(KEYMAP))].sort((a, b) => a - b), Array.from({ length: 27 }, (_, i) => i));
  ok("the buttons' keys are FM-1 buttons", Object.values(BTNMAP).every((b) => F.BTN.includes(b)));
  ok("no computer key does two things", Object.keys(BTNMAP).every((c) => !(c in KEYMAP)));
  eq("one computer key a FM-1 key (27)", Object.keys(KEYMAP).length, 27);
  // a piano: white 1-8 on Q..I, 9-16 on Z..,; each black key's letter between the letters of the two whites it sits
  // between on the FM-1 (key ids from F3: the whites F G A B C D E F G A B C D E F G)
  const W = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26], by = Object.fromEntries(Object.entries(KEYMAP).map(([c, k]) => [k, c]));
  eq("white keys 1-16", W.map((k) => by[k]), ["KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyZ", "KeyX", "KeyC", "KeyV", "KeyB", "KeyN", "KeyM", "Comma"]);
  eq("black keys in the gaps they sit in", [1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25].map((k) => by[k]),
    ["Digit2", "Digit3", "Digit4", "Digit6", "Digit7", "Digit9", "KeyS", "KeyD", "KeyG", "KeyH", "KeyK"]);
}

console.log(`${checks - fails}/${checks} checks passed`);
process.exit(fails ? 1 : 0);
