// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The site's REMOTE pad: the FM-1's screen mirrored live inside a drawing of its panel (fm1-base's lib/fm1panel.js,
// MPL-2.0), played from the pointer and the computer's keyboard. The FM-1 does all the work: this page draws what it
// sends and sends what is pressed (core.js: the frames and their timing; docs/REMOTE.md § The site's REMOTE pad).
//   import { mountPanel } from "./remote/remote.js";
//   const panel = mountPanel(el, { device });      // device: the site's device.js; panel.unmount() lets everything go
// (0.5.0: the REMOTE pad is the editor, editor/editor.js; this is its PANEL view, and works with any version)
// The mirror runs only while the pad is open and the tab shows; every held control is let go when the window loses
// the focus, the tab hides, the page closes or the pad is left.
import { fm1Panel } from "../lib/fm1panel.js";
import { BTN, rgb565 } from "./frames.js";
import { createRemote, KEYMAP, BTNMAP, capOf } from "./core.js";

const SCREEN = [304, 48, 228, 228];                    // the screen inside the panel's bezel (the drawing's units)
const VB = [1000, 640];

export function mountPanel(el, { device } = {}) {
  const root = document.createElement("div");
  root.className = "r10r";
  root.innerHTML = `
    <div class="plate r10r-top">
      <div class="lcd r10r-lcd">
        <span class="r10r-msg" role="status" aria-live="polite"></span>
        <span class="r10r-held" aria-live="polite"></span>
      </div>
      <div class="ledpad"><span class="led" data-r="hold"></span><button type="button" class="pad" data-act="hold" aria-pressed="false" data-tip="On: a click holds a button or key down until you click it again. Shift-click does the same.">Hold</button></div>
      <div class="ledpad"><span class="led"></span><button type="button" class="pad" data-act="release" data-tip="Let go of every button and key (Esc does the same).">Release all</button></div>
    </div>
    <div class="plate r10r-dev">
      <div class="r10r-stage">
        <svg viewBox="0 0 ${VB[0]} ${VB[1]}" role="group" aria-label="The FM-1's panel"></svg>
        <canvas width="240" height="240" aria-label="The FM-1's screen, live" role="img"></canvas>
      </div>
    </div>
    <div class="plate r10r-keys" aria-label="Computer keyboard">
      <span class="lab">Computer keyboard</span>
      <div class="r10r-caps"></div>
    </div>`;
  el.append(root);
  const $ = (s) => root.querySelector(s);
  const svg = $("svg"), canvas = $("canvas"), stage = $(".r10r-stage"), msg = $(".r10r-msg"), heldLine = $(".r10r-held");
  const holdBtn = $("[data-act=hold]"), holdLed = $("[data-r=hold]");
  const ctx = canvas.getContext("2d");
  const P = fm1Panel(svg);

  // the screen sits over the bezel: the same box at any size
  Object.assign(canvas.style, { left: `${SCREEN[0] / VB[0] * 100}%`, top: `${SCREEN[1] / VB[1] * 100}%`,
                                width: `${SCREEN[2] / VB[0] * 100}%`, height: `${SCREEN[3] / VB[1] * 100}%` });

  // ---------------------------------------------------------------- the link's state, in one line
  let quiet = false, holdMode = false;
  const isGroove = () => /^r10\.groove\b/i.test(device?.name || "");
  const usable = () => !!device && device.connected && !device.hold && isGroove();
  function say() {
    let t, cls = "";
    if (!device || !device.connected) { t = "Plug the FM-1 in by USB and press LINK. REMOTE then shows its screen here."; cls = "hot"; }
    else if (!isGroove()) { t = "REMOTE needs r10.groove on the FM-1. Install it with UPDATE."; cls = "hot"; }
    else if (quiet) { t = "The FM-1 did not send its screen. Install the newest r10.groove with UPDATE, then open REMOTE again."; cls = "hot"; }
    else if (!R.heard) t = "Asking the FM-1 for its screen...";
    else t = "Click a button or key to press it. Drag or scroll a knob to turn it.";
    msg.textContent = t;
    msg.className = "r10r-msg" + (cls ? " " + cls : "");
    root.classList.toggle("r10r-off", !usable());
  }

  // ---------------------------------------------------------------- the screen
  const blank = () => { ctx.fillStyle = "#000"; ctx.fillRect(0, 0, 240, 240); };
  let dirty = null, raf = 0;
  function paint() {
    raf = 0;
    if (!dirty) return;
    const [x0, y0, x1, y1] = dirty, w = x1 - x0, h = y1 - y0;
    dirty = null;
    const img = ctx.createImageData(w, h), px = img.data, scr = R.screen;
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      const [r, g, b] = rgb565(scr[(y0 + y) * 240 + x0 + x]), o = (y * w + x) * 4;
      px[o] = r; px[o + 1] = g; px[o + 2] = b; px[o + 3] = 255;
    }
    ctx.putImageData(img, x0, y0);
  }
  function rect(x, y, w, h) {
    const x1 = Math.min(240, x + w), y1 = Math.min(240, y + h);
    if (x >= x1 || y >= y1) return;
    dirty = dirty ? [Math.min(dirty[0], x), Math.min(dirty[1], y), Math.max(dirty[2], x1), Math.max(dirty[3], y1)] : [x, y, x1, y1];
    if (!raf) raf = requestAnimationFrame(paint);
  }

  // ---------------------------------------------------------------- the frames
  const R = createRemote({
    send: (bytes) => device.send(bytes),
    on: {
      rect,
      hello: () => { quiet = false; say(); },
      quiet: () => { quiet = true; say(); },
      input: (s) => {                                          // the FM-1's own lights, on the drawn buttons and keys
        P.lights(s.litButtons, s.litKeys, s.dimButtons, s.dimKeys);
        P.buttonsByLabel.PLAY.g.classList.toggle("red", !!s.playRed);
      },
      held: showHeld,
    },
  });
  function showHeld(h) {
    P.buttons.forEach((b) => b && b.g.classList.toggle("held", !!(h.buttons & (1 << b.bit))));
    P.keys.forEach((k, i) => k.g.classList.toggle("held", !!(h.keys & (1 << i))));
    const names = [...BTN.filter((_, i) => h.heldButtons & (1 << i)),
                   ...P.keys.map((k, i) => (h.heldKeys & (1 << i) ? k.name.toLowerCase() : "")).filter(Boolean)];
    heldLine.textContent = names.length ? `Held down: ${names.join(" + ")}. Click one again to let it go.` : "";
  }
  function setHold(on) {
    holdMode = on;
    holdBtn.classList.toggle("on", on); holdBtn.setAttribute("aria-pressed", String(on)); holdLed.classList.toggle("on", on);
  }
  function run() {
    const want = usable() && !document.hidden;
    if (want && !R.running) { quiet = false; blank(); R.start(); }
    else if (!want && R.running) {
      R.stop(device && device.connected ? { flush: document.hidden } : { silent: true });
      P.lights(0, 0); P.buttonsByLabel.PLAY.g.classList.remove("red"); blank();
    }
    say();
  }

  // ---------------------------------------------------------------- buttons and keys: the pointer
  const caps = {};                                             // the computer keys of each FM-1 key
  for (const [code, k] of Object.entries(KEYMAP)) (caps[k] ||= []).push(capOf(code));
  function holdable(g, kind, i, name) {
    g.setAttribute("role", "button");
    g.setAttribute("aria-label", name);
    g.addEventListener("pointerdown", (e) => {
      if (e.button) return;
      e.preventDefault();
      if (!usable()) return;
      if (e.shiftKey || holdMode) { R.toggle(kind, i); return; }
      try { g.setPointerCapture(e.pointerId); } catch (_) { /* a pointer the page did not see go down */ }
      R.down(kind, i);
    });
    const up = () => R.up(kind, i);
    for (const ev of ["pointerup", "pointercancel", "lostpointercapture"]) g.addEventListener(ev, up);
  }
  P.buttons.forEach((b) => {
    if (!b) return;
    holdable(b.g, "b", b.bit, b.label);
    b.g.setAttribute("tabindex", "0");                         // Enter or the space bar taps it, with Shift it stays held
    b.g.addEventListener("keydown", (e) => {
      if (e.code !== "Enter" && e.code !== "Space") return;
      e.preventDefault(); e.stopPropagation();
      if (e.repeat || !usable()) return;
      if (e.shiftKey || holdMode) R.toggle("b", b.bit); else R.down("b", b.bit, "kbd");
    });
    b.g.addEventListener("keyup", (e) => {
      if (e.code !== "Enter" && e.code !== "Space") return;
      e.preventDefault(); e.stopPropagation();
      R.up("b", b.bit, "kbd");
    });
    b.g.addEventListener("focusout", () => R.up("b", b.bit, "kbd"));   // (its key-up would go elsewhere)
  });
  P.keys.forEach((k, i) => {
    holdable(k.g, "k", i, k.name);
    const face = k.g.querySelector("rect"), x = +face.getAttribute("x") + +face.getAttribute("width") / 2,
          y = +face.getAttribute("y") + +face.getAttribute("height") - 14;
    if (caps[i]) { const t = P.text(k.g, x, y, caps[i].join(" "), 15, "#101214"); t.setAttribute("class", "r10r-cap"); t.setAttribute("aria-hidden", "true"); }
  });

  // ---------------------------------------------------------------- knobs: a detent a wheel notch, or 6 px of drag
  for (const k of Object.values(P.knobs)) {
    if (typeof k.role !== "number") { k.g.classList.add("r10r-pot"); k.g.setAttribute("aria-hidden", "true"); continue; }   // MASTER: the FM-1's own
    let acc = 0, dragY = null;
    const step = (n) => {
      if (!n || !usable()) return;
      R.turn(k.role, n);
      k.angle = (k.angle + n * 15) % 360;
      k.ind.setAttribute("transform", `rotate(${k.angle} ${k.x} ${k.y})`);
    };
    k.g.setAttribute("role", "slider");
    k.g.setAttribute("aria-label", `${k.label}: drag, scroll or use the arrow keys to turn it`);
    k.g.setAttribute("aria-valuetext", "endless");
    k.g.setAttribute("tabindex", "0");
    k.g.addEventListener("wheel", (e) => {
      e.preventDefault();
      const dy = -(e.deltaY || e.deltaX);
      if (e.deltaMode === 1 || Math.abs(dy) >= 50) { step(Math.sign(dy) * (e.deltaMode === 1 ? Math.max(1, Math.round(Math.abs(dy) / 3)) : 1)); acc = 0; return; }
      acc += dy;                                               // (a trackpad's pixels add up)
      while (Math.abs(acc) >= 30) { step(Math.sign(acc)); acc -= Math.sign(acc) * 30; }
    }, { passive: false });
    k.g.addEventListener("pointerdown", (e) => {
      if (e.button) return;
      e.preventDefault();
      try { k.g.setPointerCapture(e.pointerId); } catch (_) { /* a pointer the page did not see go down */ }
      dragY = e.clientY;
    });
    k.g.addEventListener("pointermove", (e) => {
      if (dragY === null) return;
      const n = Math.trunc((dragY - e.clientY) / 6);
      if (n) { step(n); dragY -= n * 6; }
    });
    for (const ev of ["pointerup", "pointercancel", "lostpointercapture"]) k.g.addEventListener(ev, () => { dragY = null; });
    k.g.addEventListener("keydown", (e) => {
      const n = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[e.code];
      if (!n) return;
      e.preventDefault(); e.stopPropagation();
      step(n);
    });
  }
  stage.addEventListener("contextmenu", (e) => e.preventDefault());

  // ---------------------------------------------------------------- the computer's keyboard
  const count = new Map();                                     // two computer keys can hold the same FM-1 key
  const typing = (t) => !!t && (/^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName) || t.isContentEditable);
  const clicks = (t, code) => (code === "Space" || code === "Enter") && !!t?.closest?.("button, a, [role=button]");
  function key(e, isDown) {
    if (typing(e.target) || e.metaKey || e.ctrlKey || e.altKey) return;
    if (isDown && e.code === "Escape") { R.releaseAll(usable()); setHold(false); return; }
    const k = KEYMAP[e.code], b = BTNMAP[e.code];
    if (k === undefined && !b) return;
    if (clicks(e.target, e.code)) return;                      // (the focused pad or link takes its own Enter / space)
    if (!usable()) return;
    e.preventDefault();
    if (e.repeat) return;
    if (b) { const bit = BTN.indexOf(b); if (isDown) R.down("b", bit, "kbd"); else R.up("b", bit, "kbd"); return; }
    const id = e.code, was = count.get(k) || new Set();
    if (isDown) was.add(id); else was.delete(id);
    count.set(k, was);
    if (was.size) R.down("k", k, "kbd"); else R.up("k", k, "kbd");
  }
  const onDown = (e) => key(e, true), onUp = (e) => key(e, false);
  // the window loses the focus: no key-up will come, so nothing stays down on the FM-1
  const onBlur = () => { count.clear(); R.releaseAll(false); };
  const onHide = () => { count.clear(); run(); };
  const onLeave = () => { if (R.running) R.stop({ flush: true }); };
  addEventListener("keydown", onDown); addEventListener("keyup", onUp); addEventListener("blur", onBlur);
  document.addEventListener("visibilitychange", onHide); addEventListener("pagehide", onLeave);

  holdBtn.addEventListener("click", () => setHold(!holdMode));
  $("[data-act=release]").addEventListener("click", () => { R.releaseAll(usable()); setHold(false); });
  // (the pads keep no focus after a click: the space bar stays PLAY)
  root.querySelectorAll(".r10r-top .pad").forEach((p) => p.addEventListener("pointerup", () => setTimeout(() => p.blur(), 0)));

  // the legend: the buttons' keys (the FM-1's keys carry theirs in the drawing)
  $(".r10r-caps").innerHTML = [...Object.entries(BTNMAP).map(([code, b]) => [capOf(code), b === "PLAY" ? "PLAY STOP" : b]),
                               ["ESC", "let go of everything"], ["SHIFT + click", "hold down"]]
    .map(([c, t]) => `<span class="r10r-capline"><kbd class="chip">${c}</kbd> ${t}</span>`).join("");

  const offSysex = device?.onSysex?.((d) => { R.feed(d); }) || (() => {});
  const offChange = device?.onChange?.(() => run()) || (() => {});
  blank();
  run();

  return {
    unmount() {
      removeEventListener("keydown", onDown); removeEventListener("keyup", onUp); removeEventListener("blur", onBlur);
      document.removeEventListener("visibilitychange", onHide); removeEventListener("pagehide", onLeave);
      if (R.running) R.stop(device && device.connected ? {} : { silent: true });
      offSysex(); offChange();
      if (raf) cancelAnimationFrame(raf);
      root.remove();
    },
  };
}
export { mountPanel as mountRemote };
