// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The site's DEFAULTS pad: the player's own defaults, kept on the FM-1 (firmware 0.4.1 on; codec.js has the record
// and its frames, docs/REMOTE.md § Defaults). The form shows what the FM-1 holds when the pad opens or the FM-1 is
// linked; SEND stores the form there; FACTORY removes it (the stock defaults again). From then on NEW, CLEAR,
// RESET ALL and every pattern never used start from them. Nothing in the project that plays is changed.
//   import { mountDefaults } from "./defaults/defaults.js";
//   const panel = mountDefaults(el, { device, support });   // device: the site's device.js; panel.unmount()
// Lists of more than three choices are picklists, shorter ones a row of pads, numbers - / + with a value to type
// into or drag.
import * as C from "./codec.js";

const css = new URL("./defaults.css", import.meta.url).href;
function style() {                             // (the shell links no sheet for this pad: its own, once)
  if (typeof document === "undefined" || document.querySelector(`link[data-r10d]`)) return;
  const l = document.createElement("link");
  l.rel = "stylesheet"; l.href = css; l.dataset.r10d = "1";
  document.head.append(l);
}

const NUM = (id, label, unit = "") => ({ id, label, unit, kind: "num" });
const SEG = (id, label) => ({ id, label, kind: "seg" });
const LIST = (id, label) => ({ id, label, kind: "list" });
const GROUPS = [
  ["Keys", [SEG("key_vel", "Key vel"), NUM("key_lvl", "Level"), SEG("keys", "Keys")]],
  ["Tempo + key", [NUM("bpm", "BPM"), NUM("swing", "Swing", "%"), LIST("scale", "Scale"), LIST("root", "Root")]],
  ["Pattern", [NUM("len", "Len", "steps"), NUM("beats", "Beats"), SEG("unit", "Unit")]],
  ["Lo-fi", [SEG("rate", "Glb rate"), SEG("grit", "Glb grit")]],
  ["Record", [SEG("count_in", "Count-in"), SEG("click", "Click"), NUM("click_lvl", "Click level", "%"), LIST("quant", "Quant"), NUM("quant_str", "Strength", "%")]],
  ["Mutes", [SEG("mute_at", "Mute at"), SEG("mutes", "Mutes")]],
];
const ANSWERS = {
  "saved": ["Saved on the FM-1. NEW, CLEAR, RESET ALL and every empty pattern now start from these.", ""],
  "cleared": ["Removed. The FM-1 starts from its factory defaults again.", ""],
  "stop first": ["The FM-1 is playing. Press PLAY on it to stop, then press SEND again.", "hot"],
  "busy": ["The FM-1 is busy. Wait a moment, then press SEND again.", "hot"],
  "bad crc": ["The FM-1 did not get that whole. Press SEND again.", "hot"],
  "bad frame": ["The FM-1 did not get that whole. Press SEND again.", "hot"],
  "flash failed": ["The FM-1 could not store it. Press SEND again.", "hot"],
};

export function mountDefaults(el, { device, support } = {}) {
  style();
  const root = document.createElement("div");
  root.className = "r10d";
  const engOpts = () => {
    let h = "", g = "";
    C.enginesFor(device?.version).forEach(({ id, name, group }) => {
      if (group !== g) { h += (g ? "</optgroup>" : "") + `<optgroup label="${group}">`; g = group; }
      h += `<option value="${id}">${name}</option>`;
    });
    return h + "</optgroup>";
  };
  const ctl = (f) => {
    const fd = C.field(f.id), name = f.label.toUpperCase();
    if (f.kind === "num") return `<div class="r10d-num"><button type="button" class="pad" data-step="-1" data-for="${f.id}" aria-label="${name} down">&minus;</button><input class="lcd" type="text" inputmode="numeric" autocomplete="off" spellcheck="false" data-f="${f.id}" aria-label="${name}, ${fd.min} to ${fd.max}${f.unit ? " " + f.unit : ""}" size="4"><button type="button" class="pad" data-step="1" data-for="${f.id}" aria-label="${name} up">+</button></div>`;
    if (f.kind === "seg") return `<div class="r10d-seg" role="radiogroup" aria-label="${name}" data-f="${f.id}">${C.CHOICES[f.id].map((c, i) => `<button type="button" class="pad" role="radio" data-v="${i}">${c}</button>`).join("")}</div>`;
    return `<div class="pick"><select data-f="${f.id}" aria-label="${name}">${C.CHOICES[f.id].map((c, i) => `<option value="${i}">${c}</option>`).join("")}</select></div>`;
  };
  root.innerHTML = `
    <div class="plate r10d-top">
      <div class="lcd r10d-lcd"><span class="r10d-msg" role="status" aria-live="polite"></span></div>
      <div class="ledpad"><span class="led" data-d="send"></span><button type="button" class="pad" data-act="send" data-tip="Store these defaults on the FM-1.">Send</button></div>
      <div class="ledpad"><span class="led" data-d="factory"></span><button type="button" class="pad" data-act="factory" data-tip="Remove your defaults from the FM-1. Press twice.">Factory</button></div>
    </div>
    <div class="r10d-grid">
      ${GROUPS.map(([title, fs]) => `<fieldset class="plate r10d-group"><legend class="lab">${title}</legend>${fs.map((f) => `<div class="r10d-row" data-row="${f.id}"><span class="lab">${f.label}</span>${ctl(f)}</div>`).join("")}</fieldset>`).join("")}
    </div>
    <fieldset class="plate r10d-group r10d-tracks"><legend class="lab">Tracks: the engine on each, two kits at most</legend>
      <div class="r10d-trk">${Array.from({ length: C.TRACKS }, (_, t) => `<label class="pick"><span class="lab">Track ${t + 1}</span><select data-f="engine_${t + 1}" aria-label="TRACK ${t + 1} ENGINE">${engOpts()}</select></label>`).join("")}</div>
    </fieldset>`;
  el.append(root);
  const $ = (s) => root.querySelector(s), $$ = (s) => [...root.querySelectorAll(s)];
  const msg = $(".r10d-msg"), sendBtn = $("[data-act=send]"), facBtn = $("[data-act=factory]");
  const sendLed = $("[data-d=send]"), facLed = $("[data-d=factory]");

  // ---------------------------------------------------------------- the form
  let v = C.stock(), dirty = false, stored = false, heard = false, old = false, waiting = "", timer = 0, sure = 0;
  function show() {
    v = C.fix(v, device?.version);
    for (const i of $$("input[data-f]")) if (document.activeElement !== i) i.value = String(v[i.dataset.f]);
    for (const s of $$("select[data-f]")) s.value = String(v[s.dataset.f]);
    for (const g of $$(".r10d-seg")) for (const b of g.children) {
      const on = +b.dataset.v === v[g.dataset.f];
      b.classList.toggle("on", on); b.setAttribute("aria-checked", String(on)); b.tabIndex = on ? 0 : -1;
    }
    // KEY VEL PLAYED: every key plays as hard as it is hit, so LEVEL has nothing to set
    const fixed = v.key_vel === 1, lvl = $("[data-row=key_lvl]");
    lvl.classList.toggle("off", !fixed);
    for (const c of lvl.querySelectorAll("input, button")) c.disabled = !fixed;
    // two kits at most: a third track cannot pick KIT
    const kits = Array.from({ length: C.TRACKS }, (_, t) => v[`engine_${t + 1}`]).filter((e) => e === C.KIT).length;
    for (const s of $$(".r10d-trk select")) s.querySelector(`option[value="${C.KIT}"]`).disabled = kits >= C.KITS_MAX && +s.value !== C.KIT;
  }
  function set(id, val) { v[id] = val; dirty = true; unsure(); show(); say(); }

  // ---------------------------------------------------------------- the link's state, in one line
  const isGroove = () => /^r10\.groove\b/i.test(device?.name || "");
  const usable = () => !!device && device.connected && !device.hold && isGroove() && !old;
  let note = null;                                         // the last answer: [text, class]
  function say() {
    let t, cls = "";
    if (support === "none") { t = "This browser has no Web MIDI, so it can't reach the FM-1. Open this page on a computer, in a browser that supports Web MIDI."; cls = "hot"; }
    else if (!device || !device.connected) { t = "Plug the FM-1 in by USB and press LINK. DEFAULTS then shows what it starts from."; cls = "hot"; }
    else if (!isGroove()) { t = "DEFAULTS needs r10.groove on the FM-1. Install it with UPDATE."; cls = "hot"; }
    else if (old) { t = `DEFAULTS needs r10.groove ${C.MIN_FW} or newer on the FM-1. Install it with UPDATE.`; cls = "hot"; }
    else if (waiting) t = waiting === "read" ? "Reading the FM-1's defaults..." : "Sending...";
    else if (sure) { t = "Press FACTORY again to remove your defaults from the FM-1."; cls = "hot"; }
    else if (note) [t, cls] = note;
    else if (dirty) t = "Changed here. Press SEND to store these on the FM-1.";
    else if (heard) t = stored ? "These are your defaults on the FM-1." : "These are the factory defaults. Change what you like, then press SEND.";
    else t = "Reading the FM-1's defaults...";
    msg.textContent = t;
    msg.className = "r10d-msg" + (cls ? " " + cls : "");
    const can = usable() && heard && !waiting;
    sendBtn.disabled = !can; facBtn.disabled = !can;
    sendBtn.classList.toggle("on", can && dirty); sendLed.classList.toggle("on", can && dirty);
    facBtn.classList.toggle("warn", !!sure); facLed.classList.toggle("hot", !!sure);
    root.classList.toggle("r10d-off", !usable());
  }
  function unsure() { clearTimeout(sure); sure = 0; }
  function wait(what, ms, onNone) {
    waiting = what;
    clearTimeout(timer);
    timer = setTimeout(() => { waiting = ""; onNone(); say(); }, ms);
  }
  function done() { waiting = ""; clearTimeout(timer); }

  // ---------------------------------------------------------------- the FM-1
  function read() {
    if (!device || !device.connected || device.hold || !isGroove()) { say(); return; }
    old = !C.knows(device.version);
    if (old) { say(); return; }
    heard = false;
    note = null;
    const options = engOpts();
    for (const s of $$(".r10d-trk select")) s.innerHTML = options;
    wait("read", 2000, () => { old = true; });             // (no answer: a firmware from before the frames)
    try { device.send(C.readFrame()); }
    catch (_) { done(); note = ["Could not read the defaults. Check the cable and reopen DEFAULTS.", "hot"]; }
    say();
  }
  function send(frame, what) {
    note = null; unsure();
    wait(what, 3000, () => { note = ["The FM-1 did not answer. Check the cable, then try again.", "hot"]; });
    try { device.send(frame); } catch (_) { done(); note = ["The FM-1 is not linked. Press LINK.", "hot"]; }
    say();
  }
  const offSysex = device?.onSysex?.((d) => {
    const m = C.parse(d, device.version);
    if (!m) return;
    if (m.kind === "record") {
      if (waiting !== "read") return;
      done();
      if (!m.values) { note = ["The FM-1's defaults did not read. Open DEFAULTS again.", "hot"]; say(); return; }
      heard = true; stored = m.on; dirty = false; v = m.values;
      show(); say();
      return;
    }
    if (waiting !== "send" && waiting !== "clear") return;
    const was = waiting, key = m.text.replace(/ clamped \d+$/, "");
    done();
    note = ANSWERS[key] || [m.text.startsWith("unknown version") ? "This page is newer than the FM-1's firmware. Install the newest r10.groove with UPDATE." : `The FM-1 said: ${m.text}.`, "hot"];
    if (key === "saved") { stored = true; dirty = false; }
    if (key === "cleared") { stored = false; dirty = false; v = C.stock(); show(); }
    if ((key === "saved" || key === "cleared") && was) heard = true;
    say();
  }) || (() => {});
  let linked = false;
  const offChange = device?.onChange?.(() => {
    const now = !!device.connected && !device.hold;
    if (!now) { done(); unsure(); heard = false; }
    if (now && !linked) { heard = false; old = false; read(); }
    linked = now;
    say();
  }) || (() => {});

  // ---------------------------------------------------------------- the controls
  root.addEventListener("click", (e) => {
    const b = e.target.closest("button");
    if (!b || b.disabled) return;
    if (b.dataset.step) { const f = C.field(b.dataset.for); set(f.id, Math.min(f.max, Math.max(f.min, v[f.id] + +b.dataset.step))); return; }
    if (b.dataset.v !== undefined) { set(b.parentElement.dataset.f, +b.dataset.v); return; }
    if (b.dataset.act === "send") { send(C.writeFrame(v, device.version), "send"); return; }
    if (b.dataset.act === "factory") {
      if (!sure) { note = null; sure = setTimeout(() => { sure = 0; say(); }, 4000); say(); return; }
      send(C.clearFrame(), "clear");
    }
  });
  root.addEventListener("change", (e) => {
    const t = e.target;
    if (!t.dataset.f) return;
    if (t.tagName === "SELECT") { set(t.dataset.f, +t.value); return; }
    const f = C.field(t.dataset.f), n = parseInt(t.value, 10);
    set(f.id, Number.isFinite(n) ? n : v[f.id]);
    t.value = String(v[f.id]);
  });
  root.addEventListener("keydown", (e) => {
    const t = e.target;
    if (t.tagName === "INPUT" && t.dataset.f) {
      const d = { ArrowUp: 1, ArrowDown: -1 }[e.code];
      if (e.code === "Enter") { t.blur(); return; }
      if (!d) return;
      e.preventDefault();
      const f = C.field(t.dataset.f);
      set(f.id, v[f.id] + d); t.value = String(v[f.id]);
      return;
    }
    const g = t.closest(".r10d-seg");                       // a row of pads is one radio group: the arrows move it
    const d = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.code];
    if (!g || !d) return;
    e.preventDefault();
    const n = g.children.length, to = (v[g.dataset.f] + d + n) % n;
    set(g.dataset.f, to);
    g.children[to].focus();
  });
  // a value dragged up or down changes it (a step every 6 px); a plain click types into it
  for (const i of $$("input[data-f]")) {
    let y0 = null, moved = false;
    i.addEventListener("pointerdown", (e) => { if (!e.button && !i.disabled) { y0 = e.clientY; moved = false; } });
    i.addEventListener("pointermove", (e) => {
      if (y0 === null) return;
      const n = Math.trunc((y0 - e.clientY) / 6);
      if (!n) return;
      if (!moved) { moved = true; i.blur(); try { i.setPointerCapture(e.pointerId); } catch (_) { /* no capture: the drag ends at the edge */ } }
      e.preventDefault();
      y0 -= n * 6;
      set(i.dataset.f, v[i.dataset.f] + n);
    });
    for (const ev of ["pointerup", "pointercancel"]) i.addEventListener(ev, () => { y0 = null; });
    i.addEventListener("focus", () => i.select());
  }

  show();
  linked = !!device && device.connected && !device.hold;
  if (linked) read(); else say();

  return {
    unmount() {
      clearTimeout(timer); unsure();
      offSysex(); offChange();
      root.remove();
    },
  };
}
export default mountDefaults;
