// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The deck: the device LCD and LINK, the five pads (UPDATE / PROJECTS / REMOTE / DEFAULTS / GUIDE) each opening its
// panel in #view, the MOTION pad, the hover / tap hints on the LCD's second line. The panel is in the address
// (#update, #projects, #remote, #defaults, #guide, #guide/engines) so a link or reload opens it again.
import { device } from "./device.js";
import { startScreensaver } from "./screensaver.js";
import { mountUpdate } from "./update.js";
import { midiSupport } from "./releases.js";

const $ = (s, r = document) => r.querySelector(s), $$ = (s, r = document) => [...r.querySelectorAll(s)];
const MODES = ["update", "projects", "remote", "defaults", "guide"];
// the pads whose panel is a module of its own, loaded when first opened: [file, its mount function, needs Web MIDI].
// Each mounts into a host element with { device } and returns { unmount() } (or nothing).
const LAZY = { projects: ["./projects/projects.js", "mountProjects", false], remote: ["./editor/editor.js", "mountEditor", true],
               defaults: ["./defaults/defaults.js", "mountDefaults", false] };
const support = midiSupport(navigator);
const view = $("#view");

// ---------------------------------------------------------------- the ground
const reduce = matchMedia("(prefers-reduced-motion: reduce)");
let stored = null;
try { stored = localStorage.getItem("r10g.motion"); } catch (_) { /* none */ }
const saver = startScreensaver($("#bg"), { motion: stored ? stored === "1" : !reduce.matches });
function showMotion() {
  const on = saver.motion;
  $("#mot").classList.toggle("on", on); $("#mot").setAttribute("aria-pressed", String(on)); $("#motLed").classList.toggle("on", on);
}
$("#mot").addEventListener("click", () => {
  saver.setMotion(!saver.motion); showMotion();
  try { localStorage.setItem("r10g.motion", saver.motion ? "1" : "0"); } catch (_) { /* this visit only */ }
});
reduce.addEventListener?.("change", () => { if (!stored) { saver.setMotion(!reduce.matches); showMotion(); } });
showMotion();

// ---------------------------------------------------------------- hints: hover or focus shows a pad's line, a tap too
const tip = $("#tip");
let tipT = 0;
function hint(t) { clearTimeout(tipT); tip.textContent = t || " "; }
function unhint() { clearTimeout(tipT); tipT = setTimeout(() => hint(""), 1800); }
for (const ev of ["pointerover", "focusin"]) document.addEventListener(ev, (e) => { const t = e.target.closest?.("[data-tip]"); if (t) hint(t.dataset.tip); });
for (const ev of ["pointerout", "focusout"]) document.addEventListener(ev, (e) => { if (e.target.closest?.("[data-tip]")) unhint(); });

// pads press with a short flash
document.addEventListener("pointerdown", (e) => {
  const p = e.target.closest?.(".pad"); if (!p || p.disabled) return;
  p.classList.add("flash"); setTimeout(() => p.classList.remove("flash"), 90);
});

// ---------------------------------------------------------------- the device LCD
function showDevice(state) {
  const led = $("#devLed"), txt = $("#devTxt");
  let cls = "", t = "No FM-1 linked. Plug it in by USB and press LINK.";
  if (support === "none") { cls = "hot"; t = "This browser has no Web MIDI, so it can't reach the FM-1. Open this page on a computer, in a browser that supports Web MIDI."; }
  else if (device.connected) { cls = "on"; t = `The FM-1 is linked${device.name ? ` and runs ${device.name}` : ""}.`; }
  else if (state === "busy") t = "Looking for the FM-1...";
  else if (state === "denied") { cls = "hot"; t = "The browser did not allow MIDI for this page. Allow MIDI for this site in the site settings, then press LINK."; }
  else if (state === "notfound") t = "No FM-1 answered. Switch it on, plug it in with a USB data cable (no hub), then press LINK.";
  else if (state === "nomidi") { cls = "hot"; t = "This browser has no Web MIDI, so it can't reach the FM-1. Open this page on a computer, in a browser that supports Web MIDI."; }
  led.className = "led" + (cls ? " " + cls : "");
  txt.textContent = t;
  $("#linkLed").classList.toggle("on", device.connected);
  $("#link").textContent = device.connected ? "Linked" : "Link";
  $("#link").disabled = support === "none";
}
async function link() {
  if (device.hold) return;
  showDevice("busy");
  try { await device.connect(); showDevice(); } catch (e) { showDevice(e.code || "notfound"); }
}
$("#link").addEventListener("click", link);
device.onChange(() => showDevice());
showDevice();
// a permission given before: link without a click
if (support !== "none") device.granted().then((g) => { if (g) link(); });

// ---------------------------------------------------------------- the panels
let mode = null, panel = null, guide = null;
const line = (text) => `<div class="plate"><div class="lcd one"><span class="hot">${text}</span></div></div>`;

async function open(m, sub = "", focus = false) {
  if (!MODES.includes(m)) m = "update";
  if (panel?.busy) { setHash(mode); return; }          // stay on the panel during a transfer
  $$("[data-m]").forEach((b) => { const on = b.dataset.m === m; b.classList.toggle("on", on); b.setAttribute("aria-pressed", String(on)); });
  $$("[data-led]").forEach((l) => l.classList.toggle("on", l.dataset.led === m));
  if (m === "guide" && mode === "guide" && guide) { if (sub) guide.show(sub); return; }
  if (panel) (panel.destroy || panel.unmount || (() => {})).call(panel);   // (PROJECTS: unmount)
  panel = null; guide = null; mode = m;
  view.className = "view mode-" + m;
  document.body.dataset.mode = m;                          // (the guide widens the deck: site.css)
  view.setAttribute("aria-label", m);
  view.innerHTML = "";
  view.classList.remove("inserting"); void view.offsetWidth; view.classList.add("inserting");
  if (m === "update") panel = mountUpdate(view);
  else if (LAZY[m]) {
    const [file, fn, needsMidi] = LAZY[m], NAME = m.toUpperCase();
    if (needsMidi && support === "none") { view.innerHTML = line("This browser has no Web MIDI, so it can't reach the FM-1. Open this page on a computer, in a browser that supports Web MIDI."); }
    else {
      const host = document.createElement("div");
      view.append(host);
      if (needsMidi && support === "firefox") host.insertAdjacentHTML("beforebegin", `<div class="plate note"><div class="lcd one">This browser asks you to add a site-permission add-on before it allows MIDI. Allow it when it asks.</div></div>`);
      try {
        const mod = await import(file);
        if (mode !== m || !host.isConnected) return;       // (another pad since, or this one opened again)
        const mount = mod[fn] || mod.mount || mod.default;
        if (typeof mount !== "function") throw new Error(`${file} has no ${fn}`);
        panel = mount(host, { device, support }) || null;
      } catch (e) {
        console.warn(`${m} panel:`, e);
        if (mode === m) host.innerHTML = `<div class="plate"><div class="lcd one"><span class="dim">The ${NAME} panel didn't load. Reload the page to try again.</span></div></div>`;
      }
    }
  } else {
    const host = document.createElement("div");
    view.append(host);
    try {
      const mod = await import("./guide/guide.js");
      if (mode !== "guide") return;
      guide = mod.mountGuide(host, { section: sub });   // (none: the top, no scroll)
      panel = guide;
      host.addEventListener("guide:section", (e) => setHash(`guide/${e.detail.section}`));
    } catch (e) {
      console.error(e);
      host.innerHTML = line("The guide didn't load. Reload the page to try again.");
    }
  }
  if (focus) view.focus({ preventScroll: true });
}

function setHash(h) { if (location.hash.slice(1) !== h) history.replaceState(null, "", "#" + h); }
function fromHash() {
  const [m, ...rest] = decodeURIComponent(location.hash.slice(1)).split("/");
  open(MODES.includes(m) ? m : "update", rest.join("/"));
}
$$("[data-m]").forEach((b) => b.addEventListener("click", () => { setHash(b.dataset.m); open(b.dataset.m, "", true); }));
addEventListener("hashchange", fromHash);
fromHash();
