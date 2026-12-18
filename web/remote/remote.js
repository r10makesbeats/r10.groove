// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The remote page (docs/REMOTE.md): finds the FM-1 on Web MIDI, plays its panel from the mouse and the computer's
// keyboard, and prints what it answers. The bytes are frames.js's (web/site/remote/frames.js, shared with the site's
// REMOTE pad); the panel drawing and the port search are fm1-base's web/fm1panel.js and web/fm1ports.js.
// tools/remote_web.sh copies all three beside this file.
import { canValidate } from "./validator.js";
import { inspectSlot, restoreProject } from "./projects/restore.js";
import { openRenderer } from "./projects/render_core.js";
import * as F from "./frames.js";
import { fm1Panel } from "./fm1panel.js";
import { pairs, usualName, askAll, PORT_NAMES } from "./fm1ports.js";

const $ = (id) => document.getElementById(id);
const NAMES = [...PORT_NAMES, "r10.groove", "groove"];
const ENGINES = ["KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI", "SUB", "ORGAN", "MALLETS", "ENSEMBLE",
                 "FLUTE", "CHOIR", "-", "TEXTURE", "PIANO", "HORN", "ACID"];   // (14: WAVETABLE until 0.5.2)
const store = { get(k) { try { return localStorage.getItem(k); } catch { return null; } },
                set(k, v) { try { localStorage.setItem(k, v); } catch { /* private window: not kept */ } } };

// ------------------------------------------------------------------------------------------------ output
const stamp = () => new Date().toTimeString().slice(0, 8);
function print(box, text, cls = "") {
  const el = $(box), atEnd = el.scrollTop + el.clientHeight >= el.scrollHeight - 8;
  const line = document.createElement("div");
  const t = document.createElement("span");
  t.className = "t"; t.textContent = stamp() + " ";
  const s = document.createElement("span");
  s.className = cls; s.textContent = text;
  line.append(t, s);
  el.append(line);
  while (el.childElementCount > 1500) el.firstElementChild.remove();
  if (atEnd) el.scrollTop = el.scrollHeight;
}
const logp = (t, cls) => print("logOut", t, cls);
const sayp = (t, cls) => print("sayOut", t, cls);
function setStatus(text, lamp) {
  $("status").textContent = text;
  $("lamp").className = "lamp " + (lamp || "");
}

// ------------------------------------------------------------------------------------------------ the link
let access = null, port = null;          // port: { name, input, output }
let firmware = "", acks = 0, searching = false;
const queue = [];                        // frames to the FM-1, one at a time: back to back it may drop one
let busyUntil = 0, pumpTimer = 0, drainWaiters = [];

function send(bytes, gap = 30) {
  if (!port) return false;
  queue.push({ bytes, gap });
  pump();
  return true;
}
function pump() {
  if (pumpTimer) return;
  if (!queue.length) { drainWaiters.splice(0).forEach((r) => r()); return; }
  pumpTimer = setTimeout(() => {
    pumpTimer = 0;
    const it = queue.shift();
    try { port?.output.send(it.bytes); } catch (e) { logp(`not sent: ${e.message || e}`, "warn"); }
    busyUntil = performance.now() + it.gap;
    pump();
  }, Math.max(0, busyUntil - performance.now()));
}
const drained = () => new Promise((r) => { if (!queue.length && !pumpTimer) r(); else drainWaiters.push(r); });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function connect() {
  if (!navigator.requestMIDIAccess) {
    setStatus("No Web MIDI in this browser: open the page in Chrome or Edge", "bad");
    return;
  }
  try {
    access = await navigator.requestMIDIAccess({ sysex: true });
  } catch (e) {
    setStatus("MIDI with SysEx was not allowed: allow it for this page (the icon left of the address) and press CONNECT", "bad");
    return;
  }
  access.onstatechange = () => { clearTimeout(connect.t); connect.t = setTimeout(plugged, 400); };
  $("connect").textContent = "CONNECTED";
  await search();
}

// a port came or went
function plugged() {
  if (port && (port.input.state === "disconnected" || port.output.state === "disconnected")) {
    detach("Unplugged: waiting for the FM-1");
  }
  fillPorts();
  if (!port) search();
}

function fillPorts(pick) {
  const sel = $("port"), ps = access ? pairs(access) : [];
  sel.replaceChildren(...[{ name: "" }, ...ps].map((p) => {
    const o = document.createElement("option");
    o.value = p.name;
    o.textContent = p.name || (ps.length ? "(pick a port)" : "(no MIDI ports)");
    return o;
  }));
  sel.value = pick ?? port?.name ?? "";
}

async function search() {
  if (!access || searching) return;
  searching = true;
  setStatus("Looking for the FM-1...", "wait");
  try {
    fillPorts();
    const found = await askAll(access);       // the screen reader's HELLO: every fm1-base firmware answers it
    const saved = store.get("remote.port");
    const best = found.find((f) => f.name === saved) || found.find((f) => /r10\.groove/i.test(f.firmware)) || found[0];
    if (best) {
      attach({ name: best.name, input: best.input, output: best.output }, best.firmware);
    } else {
      const named = pairs(access).find((p) => usualName(p.name, NAMES) && !/ota/i.test(p.name));
      if (named) {
        attach(named, "");
        setStatus(`${named.name}: found by its name, but no fm1-base firmware answered (the stock firmware, or update mode?)`, "bad");
      } else {
        setStatus("No FM-1 found: plug it in by USB and switch it on (it is found by itself)", "bad");
      }
    }
  } finally {
    searching = false;
  }
}

function attach(p, fw) {
  if (port) detach();
  port = p;
  firmware = fw || "";
  try { p.input.open?.(); } catch { /* opened by the browser at the first listener */ }
  p.input.onmidimessage = onMessage;
  fillPorts(p.name);
  $("fw").textContent = firmware;
  setStatus(`Connected: ${p.name}`, firmware ? "on" : "wait");
  logp(`connected to ${p.name}${firmware ? `, ${firmware}` : ""}`, "me");
  if (listening()) send(F.srHelloFrame());
}

function detach(why) {
  if (!port) return;
  try { port.input.onmidimessage = null; } catch { /* gone */ }
  logp(why || `let go of ${port.name}`, "me");
  port = null;
  queue.length = 0;
  held.ptrB = held.latB = held.kbdB = held.scrB = 0;
  held.ptrK = held.latK = held.kbdK = held.scrK = 0;
  kbdCount.clear();
  paintHeld();
  if (mirrorOn) setMirror(false, true);
  setStatus(why || "Not connected", "bad");
}

// ------------------------------------------------------------------------------------------------ answers
const pending = {};                      // one request of each kind in flight: { lines, manual, done, timer }
function request(kind, frame, { manual = true, ms = 2500, until } = {}) {
  if (!port) { logp("not connected", "warn"); return null; }
  if (pending[kind]) return pending[kind].promise;
  const p = { lines: [], manual, until };
  p.promise = new Promise((resolve) => {
    p.done = (timedOut) => { clearTimeout(p.timer); delete pending[kind]; resolve({ lines: p.lines, timedOut }); };
  });
  p.timer = setTimeout(() => p.done(true), ms);
  pending[kind] = p;
  send(frame);
  return p.promise;
}
function collect(kind, text) {
  const p = pending[kind];
  if (!p) return false;
  p.lines.push(text);
  if (p.until(text)) p.done(false);
  return true;
}

let whereUntil = 0;
function onMessage(e) {
  const d = e.data, c = F.classify(d);
  xfReply?.(d);
  if (!c) return;
  switch (c.kind) {
    case "hello":
      if (c.name !== firmware) {
        firmware = c.name;
        $("fw").textContent = firmware;
        setStatus(`Connected: ${port?.name}`, "on");
        sayp(`listening to ${firmware}`, "me");
      }
      break;
    case "say": {
      const where = performance.now() < whereUntil;
      sayp((where ? "screen: " : "") + c.text, where ? "where" : c.flags & 2 ? "warn" : "say");
      bezel(c.text);
      break;
    }
    case "log":
      if (!collect("log", c.text)) logp(`log: ${c.text}`);
      break;
    case "crash":
      if (!collect("crashes", c.text)) logp(`crashes: ${c.text}`);
      break;
    case "stat":
      if (!collect("stats", c.text)) logp(`stats: ${c.text}`);
      break;
    case "ack":
      acks++;
      $("acks").textContent = `${acks} frames taken`;
      break;
    case "mirror":
      mirror.feed(Array.from(d));
      break;
    case "app":
      appFrame(c);
      break;
  }
}

// ------------------------------------------------------------------------------------------------ the log + readout
const hist = { cpu: [], c2: [], est1: [] };
let lastXruns = null;
function readout(lines) {
  const v = {};
  for (const l of lines) Object.assign(v, F.grooveLine(l) || {});
  if (!Object.keys(v).length) return false;
  const set = (id, text, cls) => { const el = $(id); el.textContent = text; if (cls !== undefined) el.className = "v " + cls; };
  if (v.cpu !== undefined) set("r-cpu", `${v.cpu}%`, v.cpu >= 75 ? "hot" : "lime");
  if (v.c2 !== undefined) set("r-c2", `${v.c2}%`, v.c2 >= 75 ? "hot" : "sky");
  if (v.est0 !== undefined) set("r-est", `${v.est0}/${v.est1 ?? "-"}`);
  if (v.xruns !== undefined) {
    const grew = lastXruns !== null && v.xruns > lastXruns;
    set("r-xruns", grew ? `${v.xruns} +${v.xruns - lastXruns}` : String(v.xruns), v.xruns ? "hot" : "");
    lastXruns = v.xruns;
  }
  if (v.cores !== undefined) set("r-cores", v.cores === 2 ? "2" : `1 (gave_up ${v.gaveUp ?? "?"})`, v.cores === 2 ? "" : "hot");
  if (v.voices !== undefined) set("r-voices", String(v.voices));
  if (v.redo !== undefined) set("r-redo", String(v.redo), v.redo ? "hot" : "");
  if (v.sheds !== undefined) set("r-sheds", String(v.sheds));
  for (const [k, src] of [["cpu", v.cpu], ["c2", v.c2], ["est1", v.est1]]) {
    if (src === undefined) continue;
    hist[k].push(src);
    if (hist[k].length > 90) hist[k].shift();         // 3 minutes at a poll every 2 s
  }
  spark();
  return true;
}
function spark() {
  const svg = $("spark"), NS = "http://www.w3.org/2000/svg";
  const y = (p) => 68 - Math.max(0, Math.min(100, p)) * 0.66;
  const line = (pts, colour, dash) => {
    if (pts.length < 2) return null;
    const e = document.createElementNS(NS, "polyline");
    const step = 300 / 89, x0 = 300 - (pts.length - 1) * step;
    e.setAttribute("points", pts.map((p, i) => `${(x0 + i * step).toFixed(1)},${y(p).toFixed(1)}`).join(" "));
    e.setAttribute("fill", "none"); e.setAttribute("stroke", colour); e.setAttribute("stroke-width", "2");
    e.setAttribute("vector-effect", "non-scaling-stroke");
    if (dash) e.setAttribute("stroke-dasharray", "4 3");
    return e;
  };
  const g = document.createElementNS(NS, "line");
  g.setAttribute("x1", 0); g.setAttribute("x2", 300); g.setAttribute("y1", y(75)); g.setAttribute("y2", y(75));
  g.setAttribute("stroke", "#687078"); g.setAttribute("stroke-dasharray", "2 4"); g.setAttribute("vector-effect", "non-scaling-stroke");
  svg.replaceChildren(g, ...[line(hist.est1, "#B58CFF", true), line(hist.c2, "#7BD6FF"), line(hist.cpu, "#B8FF38")].filter(Boolean));
}

async function askLog(manual = true) {
  const r = await request("log", F.logRequest(), { manual, until: (t) => t === "end" });
  if (!r) return;
  const lines = r.lines.filter((l) => l !== "end");
  if (manual) {
    lines.forEach((l) => logp(`log: ${l}`, /^groove /.test(l) ? "" : "t"));
    if (r.timedOut) logp(lines.length ? "log: the end never came (an answer lost)" : "log: no answer", "warn");
  }
  readout(lines);
}
async function askCrashes(clear = false) {
  const done = clear ? (t) => t === "cleared" || t === "clear failed" : (t) => t.startsWith("end ");
  const r = await request("crashes", F.crashRequest(clear), { ms: 3000, until: done });
  if (!r) return;
  if (clear) { logp(`crashes: ${r.lines.at(-1) || "no answer (an older firmware?)"}`, r.lines.length ? "" : "warn"); return; }
  const { recs, end } = F.parseCrashes(r.lines);
  if (end === null) logp("crashes: no answer (an older firmware, or the answer lost)", "warn");
  else if (!recs.length) logp("crashes: none saved");
  for (const rec of recs) F.formatCrash(rec).forEach((l) => logp(l, "warn"));
  if (end !== null && end !== recs.length) logp(`crashes: ${end} sent, ${recs.length} read: some frames lost`, "warn");
  if (recs.length) logp("for function names: fm1_remote.py crashes --elf app/build/r10.groove.elf", "t");
}
async function askStats(clear = false) {
  const done = clear ? (t) => t === "cleared" || t === "clear failed" : (t) => t.startsWith("end ");
  const r = await request("stats", F.statsRequest(clear), { ms: 10000, until: done });
  if (!r) return;
  if (clear) { logp(`stats: ${r.lines.at(-1) || "no answer (an older firmware?)"}`); return; }
  const { recs, end } = F.parseStats(r.lines);
  if (end === null) logp("stats: no answer (an older firmware, or the answer lost)", "warn");
  else if (!recs.length) logp("stats: none saved");
  recs.forEach((rec) => logp(F.formatStats(rec)));
  if (end !== null && end !== recs.length) logp(`stats: ${end} sent, ${recs.length} read: some frames lost`, "warn");
}
function askWhere() {
  if (!port) { sayp("not connected", "warn"); return; }
  send(F.srHelloFrame());
  send(F.srWhereFrame());
  whereUntil = performance.now() + 1200;
}

// ------------------------------------------------------------------------------------------------ the panel
const P = fm1Panel($("panel"));
const held = { ptrB: 0, latB: 0, kbdB: 0, scrB: 0, ptrK: 0, latK: 0, kbdK: 0, scrK: 0 };
const kbdCount = new Map();              // a computer key per FM-1 key: two can hold the same one (the overlap)
let sentB = 0, sentK = 0;
const allB = () => held.ptrB | held.latB | held.kbdB | held.scrB;
const allK = () => (held.ptrK | held.latK | held.kbdK | held.scrK) >>> 0;
function update() {
  const b = allB(), k = allK();
  if (b !== sentB) { send(F.buttonsFrame(b), b & ~sentB ? 60 : 30); sentB = b; }   // (a press held 60 ms at least)
  if (k !== sentK) { send(F.keysFrame(k), k & ~sentK ? 60 : 30); sentK = k; }
  paintHeld();
}
function paintHeld() {
  const b = allB(), k = allK();
  P.buttons.forEach((x) => { if (!x) return; x.g.classList.toggle("held", !!(b & (1 << x.bit)));
                             x.g.classList.toggle("latched", !!(held.latB & (1 << x.bit))); });
  P.keys.forEach((x, i) => { x.g.classList.toggle("held", !!(k & (1 << i)));
                             x.g.classList.toggle("latched", !!(held.latK & (1 << i))); });
}
const latchMode = () => $("latch").getAttribute("aria-pressed") === "true";

function holdable(g, bit, isKey) {
  const [ptr, lat] = isKey ? ["ptrK", "latK"] : ["ptrB", "latB"];
  g.setAttribute("role", "button");
  g.addEventListener("pointerdown", (e) => {
    e.preventDefault();
    if (e.shiftKey || latchMode()) { held[lat] ^= bit; update(); return; }
    try { g.setPointerCapture(e.pointerId); } catch { /* (a pointer the page did not see go down) */ }
    held[ptr] |= bit;
    update();
  });
  const up = () => { if (held[ptr] & bit) { held[ptr] &= ~bit; update(); } };
  g.addEventListener("pointerup", up);
  g.addEventListener("pointercancel", up);
  g.addEventListener("lostpointercapture", up);
}
P.buttons.forEach((x) => x && holdable(x.g, 1 << x.bit, false));
P.keys.forEach((x, i) => holdable(x.g, 1 << i, true));

// encoders: a detent a wheel notch (a trackpad's pixels add up), or 6 px of drag
const turnsDue = new Array(7).fill(0);
let turnTimer = 0;
function turn(e, n) {
  if (!n) return;
  turnsDue[e] += n;
  const k = P.byRole[e];
  if (k) { k.angle = (k.angle + n * 15) % 360; k.ind.setAttribute("transform", `rotate(${k.angle} ${k.x} ${k.y})`); }
  if (!turnTimer) turnTimer = setTimeout(flushTurns, 25);
}
function flushTurns() {
  turnTimer = 0;
  turnsDue.forEach((n, e) => {
    if (!n) return;
    const fr = F.turnFrames(e, n);
    fr.forEach((f) => send(f, 20));
    turnsDue[e] = 0;
  });
}
let masterValue = "pot", masterTimer = 0;
function setMaster(v) {
  masterValue = v;
  const m = P.knobs.MASTER, a = v === "pot" ? 135 : -135 + (v / 4096) * 270;
  m.ind.setAttribute("transform", `rotate(${a} ${m.x} ${m.y})`);
  $("masterVal").textContent = v === "pot" ? "pot" : String(v);
  if (v !== "pot") $("master").value = v;
  if (!masterTimer) masterTimer = setTimeout(() => { masterTimer = 0; send(F.masterFrame(masterValue)); }, 40);
}
for (const k of Object.values(P.knobs)) {
  const isMaster = k.role === "master";
  let acc = 0, dragY = null;
  k.g.setAttribute("role", "slider");
  k.g.setAttribute("aria-label", k.name);
  const step = (n) => {
    if (isMaster) setMaster(Math.max(0, Math.min(4096, (masterValue === "pot" ? 4096 : masterValue) + n * 128)));
    else turn(k.role, n);
  };
  k.g.addEventListener("wheel", (e) => {
    e.preventDefault();
    const dy = -(e.deltaY || e.deltaX);
    if (e.deltaMode === 1 || Math.abs(dy) >= 50) { step(Math.sign(dy) * Math.max(1, e.deltaMode === 1 ? Math.round(Math.abs(dy) / 3) : 1)); acc = 0; return; }
    acc += dy;
    while (Math.abs(acc) >= 30) { step(Math.sign(acc)); acc -= Math.sign(acc) * 30; }
  }, { passive: false });
  k.g.addEventListener("pointerdown", (e) => { e.preventDefault(); try { k.g.setPointerCapture(e.pointerId); } catch { /* (a pointer the page did not see go down) */ }
    dragY = e.clientY; });
  k.g.addEventListener("pointermove", (e) => {
    if (dragY === null) return;
    const n = Math.trunc((dragY - e.clientY) / 6);
    if (n) { step(n); dragY -= n * 6; }
  });
  const end = () => { dragY = null; };
  k.g.addEventListener("pointerup", end);
  k.g.addEventListener("pointercancel", end);
}

// the screen's bezel: the last thing the FM-1 said, while there is no mirror
const bezelG = P.el("g", {});
function bezel(text) {
  if (mirrorOn) return;
  bezelG.replaceChildren();
  const words = String(text).split(/\s+/), lines = [];
  for (const w of words) {
    if (lines.length && (lines.at(-1) + " " + w).length <= 14) lines[lines.length - 1] += " " + w;
    else lines.push(w);
  }
  lines.slice(0, 7).forEach((l, i) => {
    const t = P.el("text", { x: 418, y: 90 + i * 26, "text-anchor": "middle", "font-size": 16, class: "bezel-text" }, bezelG);
    t.textContent = l;
  });
}
(function bezelIdle() {
  ["what it says", "shows here"].forEach((s, i) => {
    const t = P.el("text", { x: 418, y: 156 + i * 22, "text-anchor": "middle", "font-size": 14, class: "bezel-dim" }, bezelG);
    t.textContent = s;
  });
})();
// the mirror's picture over the bezel (a firmware with mirror = true)
const NS = "http://www.w3.org/2000/svg";
const mirrorImg = document.createElementNS(NS, "image");
mirrorImg.setAttribute("x", 304); mirrorImg.setAttribute("y", 48); mirrorImg.setAttribute("width", 228); mirrorImg.setAttribute("height", 228);
mirrorImg.setAttribute("style", "image-rendering: pixelated; display: none");
mirrorImg.setAttribute("pointer-events", "none");
$("panel").append(mirrorImg);

// ------------------------------------------------------------------------------------------------ the keyboard
const KEYMAP = {
  KeyZ: 0, KeyS: 1, KeyX: 2, KeyD: 3, KeyC: 4, KeyF: 5, KeyV: 6, KeyB: 7, KeyH: 8, KeyN: 9, KeyJ: 10, KeyM: 11,
  Comma: 12, KeyL: 13, Period: 14, Semicolon: 15, Slash: 16,
  KeyQ: 12, Digit2: 13, KeyW: 14, Digit3: 15, KeyE: 16, Digit4: 17, KeyR: 18, KeyT: 19, Digit6: 20, KeyY: 21, Digit7: 22,
  KeyU: 23, KeyI: 24, Digit9: 25, KeyO: 26,
};
const BTNMAP = { Space: "PLAY", Enter: "REC", Tab: "HOME", Backquote: "FX", Minus: "OCT-", Equal: "OCT+" };
const typing = (t) => t && (t.tagName === "INPUT" && t.type !== "range" || t.tagName === "TEXTAREA" || t.tagName === "SELECT");
function keyEvent(e, down) {
  if (typing(e.target) || e.metaKey || e.ctrlKey || e.altKey) return;
  if (down && e.code === "Escape") { releaseAll(); e.preventDefault(); return; }
  const k = KEYMAP[e.code], b = BTNMAP[e.code];
  if (k === undefined && !b) return;
  e.preventDefault();
  if (e.repeat) return;
  if (b) {
    const bit = 1 << F.BTN.indexOf(b);
    held.kbdB = down ? held.kbdB | bit : held.kbdB & ~bit;
  } else {
    const n = Math.max(0, (kbdCount.get(k) || 0) + (down ? 1 : -1));
    kbdCount.set(k, n);
    held.kbdK = n ? (held.kbdK | (1 << k)) >>> 0 : (held.kbdK & ~(1 << k)) >>> 0;
  }
  update();
}
window.addEventListener("keydown", (e) => keyEvent(e, true));
window.addEventListener("keyup", (e) => keyEvent(e, false));
window.addEventListener("blur", () => { held.kbdB = held.kbdK = 0; kbdCount.clear(); update(); });   // (no key stuck down)

function releaseAll() {
  for (const k of Object.keys(held)) held[k] = 0;
  kbdCount.clear();
  sentB = sentK = 0;
  masterValue = "pot";
  $("masterVal").textContent = "pot";
  paintHeld();
  if (!port) return;
  F.compile(["release-all"]).forEach((s) => send(s.frame, s.gap));
  logp("release all", "me");
}

// ------------------------------------------------------------------------------------------------ the script box
async function runScript() {
  const line = $("script").value.trim();
  if (!line) return;
  if (!port) { logp("not connected", "warn"); return; }
  const state = { btn: allB(), keys: allK() };
  let steps;
  try { steps = F.compile(line.split(/\s+/), state); } catch (e) { logp(`script: ${e.message}`, "warn"); return; }
  logp(`> ${line}`, "me");
  for (const s of steps) {
    if (s.frame) send(s.frame, s.gap);
    else if (s.wait !== undefined) { await drained(); await sleep(s.wait); }
    else if (s.listen) setListen(true);
    else {
      await drained();
      if (s.ask === "screen") { askWhere(); await sleep(1000); }
      else if (s.ask === "log") await askLog(true);
      else if (s.ask === "crashes") await askCrashes(s.clear);
      else if (s.ask === "stats") await askStats(s.clear);
    }
  }
  await drained();
  held.scrB = state.btn & ~(held.ptrB | held.latB | held.kbdB);   // what the script left held stays held
  held.scrK = (state.keys & ~(held.ptrK | held.latK | held.kbdK)) >>> 0;
  sentB = state.btn; sentK = state.keys;
  paintHeld();
}

// ------------------------------------------------------------------------------------------------ listening, polling
let pollTimer = 0;
const listening = () => $("listen").getAttribute("aria-pressed") === "true";
function setListen(on) {
  $("listen").setAttribute("aria-pressed", String(on));
  send(on ? F.srHelloFrame() : F.srByeFrame());
}
function setPoll(on) {
  $("poll").setAttribute("aria-pressed", String(on));
  clearInterval(pollTimer);
  if (on) { askLog(false); pollTimer = setInterval(() => port && askLog(false), 2000); }
}

// ------------------------------------------------------------------------------------------------ firmware 0.1.4: mirror, telemetry, bench
// the screen mirror: fm1-base's own (device/mirror.c), in a firmware built with mirror = true
const mctx = $("mirror").getContext("2d"), mimg = mctx.createImageData(240, 240);
let mirrorOn = false, mirrorTimer = 0, mirrorHeard = false, mirrorPaint = 0;
const mirror = F.createMirror({
  hello(h) {
    if (!mirrorHeard) laterSay(`mirror: version ${h.version}, ${h.w} x ${h.h}`);
    mirrorHeard = true;
  },
  rect() { if (!mirrorPaint) mirrorPaint = requestAnimationFrame(paintMirror); },
  gap() { if (mirrorOn) send(F.mirrorRequest(2)); },
  input(s) { P.lights(s.litButtons, s.litKeys, s.dimButtons, s.dimKeys); },
});
function paintMirror() {
  mirrorPaint = 0;
  const px = mimg.data;
  for (let i = 0; i < 240 * 240; i++) {
    const [r, g, b] = F.rgb565(mirror.screen[i]);
    px[i * 4] = r; px[i * 4 + 1] = g; px[i * 4 + 2] = b; px[i * 4 + 3] = 255;
  }
  mctx.putImageData(mimg, 0, 0);
  mirrorImg.setAttribute("href", $("mirror").toDataURL());
}
function setMirror(on, quiet) {
  mirrorOn = on;
  $("mirrorBtn").setAttribute("aria-pressed", String(on));
  clearInterval(mirrorTimer);
  mirrorImg.style.display = on ? "" : "none";
  bezelG.style.display = on ? "none" : "";
  if (!on) { if (!quiet) send(F.mirrorRequest(0)); P.lights(0, 0); return; }
  if (!port) { laterSay("not connected"); setMirror(false, true); return; }
  mirrorHeard = false;
  mirror.resync();
  send(F.mirrorRequest(2));                                      // on, and the whole screen
  mirrorTimer = setInterval(() => send(F.mirrorRequest(1)), 2000);   // the keep-alive (off after 6 s without)
  setTimeout(() => {
    if (mirrorOn && !mirrorHeard) {
      laterSay("no mirror in this firmware: it needs mirror = true in app/fm1.toml (docs/REMOTE.md § Proposed)");
      setMirror(false, true);
    }
  }, 1500);
}
const laterSay = (t) => { $("laterSay").textContent = t; logp(t, "app"); };

// telemetry and the bench: r10.groove's own frames (F0 7D 52 47: app/src/core/remote.h, docs/REMOTE.md)
let telOn = false, telHeard = 0, telTimer = 0, lastTel = null, benchRows = [], benchText = [], benchOn = false;
function setTelemetry(on) {
  telOn = on;
  $("telBtn").setAttribute("aria-pressed", String(on));
  clearInterval(telTimer);
  if (!port) { if (on) { laterSay("not connected"); setTelemetry(false); } return; }
  send(F.telemetryOn(on ? 10 : 0));
  if (on) {
    const asked = performance.now();
    telTimer = setInterval(() => port && send(F.telemetryOn(10)), 2000);   // the lease: off 5 s after the last ask
    setTimeout(() => {
      if (telOn && telHeard < asked) { laterSay("no telemetry from this firmware: r10.groove 0.1.4 adds it"); setTelemetry(false); }
    }, 1500);
  }
}
function bench() {
  if (!port) { laterSay("not connected"); return; }
  if (lastTel && performance.now() - telHeard < 3000 && lastTel.playing) {
    laterSay("the FM-1 is playing: stop it (PLAY) first, then BENCH");   // (it would refuse anyway)
    return;
  }
  benchRows = [];
  benchText = [];
  benchOn = true;
  $("benchTable").tBodies[0].replaceChildren();
  send(F.benchRequest($("benchC2").checked, $("benchOnly").value));   // (ONLY: some kinds of rows, 0.2.9)
  laterSay("bench asked (the FM-1 must be stopped)...");
  clearTimeout(bench.t);
  bench.t = setTimeout(() => { if (!benchText.length) { benchOn = false; laterSay("no bench in this firmware: r10.groove 0.1.4 adds it"); } }, 3000);
}
async function copyBench() {
  const text = benchText.join("\n");
  if (!text) { laterSay("no bench rows yet"); return; }
  try { await navigator.clipboard.writeText(text + "\n"); laterSay(`bench: ${benchRows.length} rows copied`); }
  catch { laterSay("the clipboard is not allowed here: the rows are in the LOG pane"); logp(text, "app"); }
}
function telemetryFrame(t) {
  telHeard = performance.now();
  lastTel = t;
  const tb = $("telTable").tBodies[0];
  tb.replaceChildren(...t.voices.map((v, i) => {
    const tr = document.createElement("tr");
    const db = t.peaks[i] >= 127 ? null : t.peaks[i];     // dB below full scale; 127 silent
    for (const s of [String(i + 1), ENGINES[t.engines[i]] || `#${t.engines[i]}`, String(v)]) {
      const td = document.createElement("td"); td.textContent = s; tr.append(td);
    }
    const td = document.createElement("td"), bar = document.createElement("span");
    bar.className = "bar";
    bar.style.width = `${db === null ? 0 : Math.max(0, 120 - db * 2)}px`;   // 0 dB: 120 px, -60 dB: none
    td.append(bar, ` ${db === null ? "-" : "-" + db} dB`);
    tr.append(td);
    return tr;
  }));
  const set = (id, text, cls) => { const el = $(id); el.textContent = text; if (cls !== undefined) el.className = "v " + cls; };
  set("t-state", t.playing ? "PLAYING" : "STOPPED", t.playing ? "lime" : "");
  set("t-corr", `x${t.ratio[0].toFixed(2)} / x${t.ratio[1].toFixed(2)}`);   // the governor's measured / estimate
  set("t-sheds", String(t.sheds));
  set("t-bench", t.bench === null ? "-" : `${t.bench}%`, t.bench === null ? "" : "sky");
  readout([`groove cpu ${t.cpu[0]} xruns ${t.xruns} est ${t.est[0]}/${t.est[1]}`, `groove c2 ${t.cpu[1]}`,
           `groove cores ${t.cores}`, `groove sheds ${t.sheds}`]);
}
function benchLine(text) {
  const r = F.parseBenchRow(text);
  benchText.push(text);
  if (!r) {                                               // the answer's own lines
    if (text.startsWith("bench: ")) { benchOn = false; laterSay(text); }
    else laterSay(text);
    return;
  }
  benchRows.push(r);
  const tr = document.createElement("tr");
  for (const s of [r.name, r.pm ?? "-", r.c2 ?? "-"]) { const td = document.createElement("td"); td.textContent = String(s); tr.append(td); }
  $("benchTable").tBodies[0].append(tr);
  if (benchRows.length % 20 === 0) laterSay(`bench: ${benchRows.length} rows...`);
}
// backup and restore (firmware 0.1.6 on: docs/REMOTE.md § Backup and restore): BACKUP downloads the project (the one
// in RAM, or a saved slot) as a .r10g; RESTORE writes a .r10g into a slot, a piece at a time, each answered (stopped
// only: the page holds it back while the telemetry says playing, and the FM-1 refuses anyway). Rendering the stems
// stays on the command line: tools/export_project.sh --file BACKUP.r10g
let xfDump = null, xfReply = null, xfBusy = false;
function xfText(text) {
  if (xfDump && text.startsWith("dump:")) { xfDump = null; laterSay(`backup: the FM-1 says ${text}`); return true; }
  return false;
}
function backup() {
  if (xfBusy) return;
  if (!port) { laterSay("connect the FM-1 first"); return; }
  const src = Number($("xfSrc").value);
  xfDump = F.createDump();
  xfDump.src = src;
  send(F.dumpRequest(src));
  laterSay("backup asked...");
  clearTimeout(backup.t);
  backup.t = setTimeout(() => { if (xfDump) { xfDump = null; laterSay("backup: no answer (r10.groove 0.1.6 adds it)"); } }, 15000);
}
function dumpFrame(body) {
  const d = xfDump;
  if (!d) return;
  d.feed(body);
  if (d.error) { xfDump = null; laterSay(`backup: ${d.error}: try again`); return; }
  if (!d.done) return;
  xfDump = null;
  clearTimeout(backup.t);
  const name = d.src === F.XF_CURRENT ? "current" : `project ${String(d.src + 1).padStart(2, "0")}`;
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([d.bytes], { type: "application/octet-stream" }));
  a.download = `${name}.r10g`;
  document.body.append(a);
  a.click();
  a.remove();
  laterSay(`backup: ${name}.r10g, ${d.bytes.length} bytes, CRC ok (render it: tools/export_project.sh --file)`);
}
async function restore() {
  const file = $("restoreFile").files?.[0], slot = Number($("xfSlot").value);
  if (!port) { laterSay("connect the FM-1 first"); return; }
  if (!file) { laterSay("restore: pick a .r10g backup first"); return; }
  if (!canValidate || xfBusy || xfDump) return;
  if (lastTel?.playing) { laterSay("restore: the FM-1 is playing: stop it first"); return; }
  const link = port;
  const device = {
    get name() { return firmware; },
    get connected() { return port === link; },
    onSysex(f) { xfReply = f; return () => { xfReply = null; }; },
    send(frame) { if (port !== link || !send(frame)) throw new Error("Disconnected"); },
  };
  xfBusy = true;
  try {
    if (file.size > 44004) throw new Error("Project too large");
    const bytes = new Uint8Array(await file.arrayBuffer());
    const renderer = await openRenderer((await import("./projects/render.js")).default);
    const validate = data => renderer.setup(data, { loops: 1 });
    validate(bytes);
    const previous = await inspectSlot(device, slot);
    const action = previous ? "Replace the saved project? Back it up first. This cannot be undone." : "Write to this empty slot?";
    if (!confirm(`Slot ${slot + 1} · ${file.name}\n${action}`)) return laterSay("restore: cancelled");
    await restoreProject(device, slot, bytes, previous, validate, f => laterSay(`restore: ${Math.round(100*f)}%`));
    laterSay(`restore: done slot ${slot + 1}, verified. HOME + SAVE, slot ${slot + 1}, LOAD plays it`);
  } catch (e) { laterSay("restore: " + e.message); }
  finally { xfBusy = false; }
}

function appFrame(c) {
  if (c.cmd === F.RG_DUMP) {
    dumpFrame(c.body);
  } else if (c.cmd === F.RG_TELEMETRY) {
    const t = F.parseTelemetry(c.body);
    if (t) telemetryFrame(t);
  } else if (c.cmd === F.RG_TEXT) {
    const text = String.fromCharCode(...c.body);
    if (xfText(text)) return;
    if (benchOn || text.startsWith("bench")) benchLine(text);
    else logp(`app: ${text}`, "app");
  } else if (c.cmd === F.RG_END) {
    if (benchOn) laterSay(`bench: ${benchRows.length} rows (COPY puts them on the clipboard)`);
    benchOn = false;
  }
}

// ------------------------------------------------------------------------------------------------ wiring
$("connect").onclick = () => (access ? search() : connect());
$("rescan").onclick = () => { if (!access) return connect(); detach(); search(); };
$("port").onchange = (e) => {
  const p = access && pairs(access).find((x) => x.name === e.target.value);
  if (!p) return;
  store.set("remote.port", p.name);
  attach(p, "");
};
$("latch").onclick = (e) => {
  const on = e.currentTarget.getAttribute("aria-pressed") !== "true";
  e.currentTarget.setAttribute("aria-pressed", String(on));
  if (!on && (held.latB || held.latK)) { held.latB = held.latK = 0; update(); }
};
$("releaseAll").onclick = releaseAll;
$("master").oninput = (e) => setMaster(Number(e.target.value));
$("pot").onclick = () => setMaster("pot");
$("run").onclick = runScript;
$("script").onkeydown = (e) => { if (e.key === "Enter") runScript(); };
$("listen").onclick = (e) => setListen(e.currentTarget.getAttribute("aria-pressed") !== "true");
$("where").onclick = askWhere;
$("clearSay").onclick = () => $("sayOut").replaceChildren();
$("log").onclick = () => askLog(true);
$("crashes").onclick = () => askCrashes(false);
$("stats").onclick = () => askStats(false);
$("poll").onclick = (e) => setPoll(e.currentTarget.getAttribute("aria-pressed") !== "true");
$("clearLog").onclick = () => $("logOut").replaceChildren();
$("mirrorBtn").onclick = (e) => setMirror(e.currentTarget.getAttribute("aria-pressed") !== "true");
$("telBtn").onclick = (e) => setTelemetry(e.currentTarget.getAttribute("aria-pressed") !== "true");
$("benchBtn").onclick = bench;
$("benchCopy").onclick = copyBench;
$("backupBtn").onclick = backup;
$("restoreBtn").disabled = !canValidate;
$("restoreHint").hidden = canValidate;
$("restoreBtn").onclick = restore;
window.addEventListener("pagehide", () => { if (port) { try { port.output.send(F.srByeFrame()); } catch { /* gone */ } } });

setInterval(() => port && listening() && send(F.srHelloFrame()), 2000);   // a reader not heard for 5 s is let go
spark();
// Web MIDI asks once; a page the user already allowed connects at once (Chrome remembers the grant for 127.0.0.1)
navigator.permissions?.query({ name: "midi", sysex: true }).then((s) => { if (s.state === "granted") connect(); }).catch(() => {});
document.documentElement.dataset.remote = "ready";   // (tests/web: the module ran to the end)
