// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The REMOTE pad (firmware 0.5.0): a DAW-style editor of the pattern the FM-1 plays, drawn in the firmware's own
// CANDY-32 look, and the FM-1's panel (remote/remote.js, the screen mirror) as its PANEL view. What it does is
// core.js's; this file draws it and turns the pointer and the keyboard into its calls (docs/REMOTE.md § The editor
// UI).
//   import { mountEditor } from "./editor/editor.js";
//   const pad = mountEditor(el, { device });       // pad.unmount()
// Views: GRID (every track's steps, the selected track's pages docked below), ROLL (the selected melodic track's notes
// as a piano roll, its pages docked below), PAGES (the track's pages at once), MIXER (12 strips, a KIT's drums, the two
// returns, the master), PATTERNS (the 64 patterns, the chain, the song's settings), PUNCH (the 32 punch-ins as pads, live),
// PANEL. GRID ends with the FX lane (the pattern's step-FX lane: blocks of punch-ins on its steps). A redraw keeps the window's
// and every scroll box's place and the focus; a drag goes on through redraws (the grid keeps following the FM-1).
// Firmware without the editor (older than 0.5.0, or another layout): one line says to UPDATE, the PANEL shows.
import { loadModel, NV, SV } from "./model.js";
import { createSession } from "./session.js";
import { createEditor, C, PAGE_COLOUR, trackColour, noteName, meterOf, VIEWS, inScale, rowKind, microText, MICRO_MAX, LEN_MAX, FAMILY, FXP_FAMILY, SFX_SPAN_MAX } from "./core.js";

const VIEW_KEYS_ALT = { KeyG: "grid", KeyR: "roll", KeyP: "pages", KeyX: "mixer", KeyT: "patterns", KeyF: "punch", KeyD: "panel" };
const VIEW_NAMES = { grid: ["Grid", "G"], roll: ["Roll", "R"], pages: ["Pages", "P"], mixer: ["Mixer", "X"], patterns: ["Patterns", "T"], punch: ["Punch", "F"], panel: ["Panel", "D"] };
const VIEW_TIPS = { grid: "Every track's steps, the selected track's sound below.", roll: "The selected track's notes as a piano roll.",
  pages: "Every page of the selected track at once.", mixer: "Levels, pans, sends, mutes and solos; a kit's drums; the returns and the master.",
  patterns: "The 64 patterns, the chain and the song's settings.", punch: "The 32 punch-in FX as pads: hold one to play it live.",
  panel: "The FM-1's own screen and panel, to play by hand." };
const store = { get: (k) => { try { return localStorage.getItem(k); } catch (_) { return null; } }, set: (k, v) => { try { localStorage.setItem(k, v); } catch (_) { /* this visit only */ } } };
// the attributes that name a control again after a redraw (the focus goes back to it)
const FOCUS_ATTRS = ["data-sound", "data-rolltrack", "data-ci", "data-sel", "data-ms", "data-kind", "data-view", "data-dock", "data-open", "data-mixopen", "data-act", "data-lenjump", "data-p", "data-pin", "data-ppage", "data-latch", "data-sfx"];
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
const typing = (t) => !!t && (/^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName) || t.isContentEditable);
const BANKS = ["A", "B", "C", "D"];

export function mountEditor(el, { device } = {}) {
  const root = document.createElement("div");
  root.className = "r10e";
  root.innerHTML = `
    <div class="plate r10e-bar" role="toolbar" aria-label="Transport">
      <div class="ledpad"><span class="led" data-r="playled"></span><button type="button" class="pad r10e-play" data-act="play" aria-pressed="false" data-tip="Start or stop the FM-1 (space bar).">Play</button></div>
      <div class="lcd r10e-pat" aria-live="polite"><span class="lab">Pattern</span><b data-r="pat">--</b><i data-r="queued"></i></div>
      <div class="r10e-tr" data-r="bpm"></div>
      <div class="r10e-tr" data-r="swing"></div>
      <div class="r10e-tr r10e-kscale" data-r="key"></div>
      <div class="ledpad"><span class="led"></span><button type="button" class="pad" data-act="undo" data-tip="Take back the last edit on the FM-1 (Cmd or Ctrl + Z).">Undo</button></div>
      <div class="lcd r10e-stat"><span data-r="sync" class="r10e-sync"></span><span data-r="cpu" class="r10e-cpu"></span></div>
    </div>
    <div class="lcd one r10e-msg" role="status" aria-live="polite"><span data-r="msg"></span></div>
    <nav class="r10e-tabs" aria-label="Editor views">${VIEWS.map((v) => `<button type="button" class="pad" data-view="${v}" aria-pressed="false" data-tip="${VIEW_TIPS[v]} (${VIEW_NAMES[v][1]}, or Alt + ${VIEW_NAMES[v][1]} anywhere)">${VIEW_NAMES[v][0]} <kbd>${VIEW_NAMES[v][1]}</kbd></button>`).join("")}</nav>
    <div class="r10e-body">
      <aside class="plate r10e-list" aria-label="Tracks"></aside>
      <div class="r10e-main"></div>
    </div>`;
  el.append(root);
  const $ = (s) => root.querySelector(s);
  const main = $(".r10e-main"), list = $(".r10e-list"), msg = $("[data-r=msg]");

  let model = null, session = null, E = null, panel = null, failed = false, linking = null;
  let typingOn = 0, deferred = false;                      // (no redraw under a value being typed: the input would go)
  const cells = [];                                         // the cells drawn: data-ci -> { c, at }

  // ---------------------------------------------------------------- the link
  const isGroove = () => /^r10\.groove\b/i.test(device?.name || "");
  async function link() {
    if (linking) return linking;
    linking = (async () => {
      if (!device || !device.connected || device.hold) { draw(); return; }
      try { model = model || await loadModel(); } catch (e) { console.warn("editor:", e); failed = true; draw(); return; }
      if (!session) {
        session = createSession({ device, model });
        E = createEditor({ session, store });
        E.on("render", (what) => (what === "follow" ? drawFollow() : what === "notice" ? say() : draw()));
      }
      if (!isGroove()) { draw(); return; }
      draw();
      scrolled = false;                                     // (a new link: the editor comes into view once)
      await session.connect();
      if (E.status === "update" && E.view !== "panel") E.setView("panel");
      draw();
    })().finally(() => { linking = null; });
    return linking;
  }
  const offChange = device?.onChange?.(() => {
    if (device.connected && !device.hold && (!session || session.state.status === "off")) link();
    else draw();
  }) || (() => {});

  // ---------------------------------------------------------------- the line
  function line() {
    if (failed) return ["The editor didn't load. Reload the page to try again.", "hot"];
    if (!device || !device.connected) return ["Plug the FM-1 in by USB and press LINK. The editor then shows the pattern it plays.", "hot"];
    if (!isGroove() || (E && E.status === "update")) return [null, "hot"];
    if (!E || E.status === "connecting" || E.status === "off") return ["Linking to the FM-1...", ""];
    if (E.notice) return [E.notice.text, E.notice.cls || "hot"];
    if (E.status === "syncing") return ["Reading the FM-1...", ""];
    if (E.view === "grid" && E.sfxPicks.size) return [`${E.sfxPicks.size} step FX picked: Delete takes them off. Esc lets go.`, "cool"];
    if (E.view === "grid" && E.sfxSel !== null && E.sfxEntry(E.sfxSel)) { const x = E.sfxEntry(E.sfxSel); return [`${x.name} on ${x.steps > 1 ? `steps ${x.step + 1}-${x.step + x.steps}` : `step ${x.step + 1}`}: drag to move, edges for span; Delete or a click on its first step removes it.`, "cool"]; }
    if (E.view === "punch") return [E.held.size ? `${[...E.held].map(E.punchName).join(" + ")} sounding${E.latch ? ": click again to stop" : ""}.` : "Hold a pad (or its key) to play it. LATCH keeps it on.", "cool"];
    if (E.hold) return [`${E.hold.steps.length > 1 ? `${E.hold.steps.length} steps` : `Step ${E.hold.step + 1}`} held: a knob now sets ${E.hold.steps.length > 1 ? "their locks" : "this step's lock"}. Alt-click a lock (or right-click it) to take it off.${E.hold.sticky ? " Esc lets go." : ""}`, "cool"];
    if (E.npicks.size) return [`${E.npicks.size} note${E.npicks.size > 1 ? "s" : ""} picked: drag up / down or Up / Down for pitch, sideways or Shift + Left / Right to move; Delete takes them off. VEL, LEN, MICRO and locks are the whole step's (its chord). Esc lets go.`, "cool"];
    if (E.picks.size) return [`${E.picks.size} step${E.picks.size > 1 ? "s" : ""} picked: drag one to move them, up / down for VEL, its right edge for LEN; Delete takes them off; Shift-click holds them for locks. Esc lets go.`, "cool"];
    return ["", ""];
  }
  function say() {
    const [t, cls] = line();
    const box = msg.parentElement;
    if (t === null) msg.innerHTML = `This editor needs r10.groove 1.0.0 — <a href="#update" class="r10e-upd">UPDATE</a>`;
    else { msg.textContent = t || " "; msg.title = t || ""; }   // (cut short on a narrow window: the whole line on hover)
    box.className = "lcd one r10e-msg" + (cls ? " " + cls : "") + (t === "" ? " quiet" : "");
  }

  // ---------------------------------------------------------------- drawing
  let copyOk = false, scrolled = false;                                       // (a copy of the FM-1 to show: kept while it catches up)
  // the window's place, every scroll box's (data-keep) and the focused control: taken before a redraw, put back after
  function keepPlace() {
    const sx = scrollX, sy = scrollY;
    const boxes = [...root.querySelectorAll("[data-keep]")].map((b) => [b.dataset.keep, b.scrollLeft, b.scrollTop]);
    const a = document.activeElement;
    let sel = null;
    if (a && a !== document.body && root.contains(a)) {
      const at = FOCUS_ATTRS.filter((n) => a.hasAttribute(n)).map((n) => `[${n}="${CSS.escape(a.getAttribute(n))}"]`).join("");
      if (at) sel = a.tagName.toLowerCase() + at;
    }
    return () => {
      for (const [k, l, t] of boxes) { const b = root.querySelector(`[data-keep="${k}"]`); if (b) { b.scrollLeft = l; b.scrollTop = t; } }
      if (sel && document.activeElement !== root.querySelector(sel)) { const f = root.querySelector(sel); if (f) f.focus({ preventScroll: true }); }
      if (scrollX !== sx || scrollY !== sy) scrollTo(sx, sy);
    };
  }
  function draw() {
    if (typingOn) { deferred = true; return; }
    deferred = false;
    const back = keepPlace();
    say();
    const view = E ? E.view : "grid";
    root.dataset.shown = view;
    if (E && E.status === "ready") copyOk = true;
    else if (!E || E.status !== "syncing") copyOk = false;
    const kitSel = !!(E && copyOk && (E.tracks()[E.sel.t] || {}).kit);
    root.querySelectorAll(".r10e-tabs [data-view]").forEach((b) => {
      const on = b.dataset.view === view, off = (b.dataset.view !== "panel" && !(E && (E.status === "ready" || copyOk))) || (b.dataset.view === "roll" && kitSel);
      b.classList.toggle("on", on); b.setAttribute("aria-pressed", String(on)); b.disabled = off;
      if (b.dataset.view === "roll") b.dataset.tip = kitSel ? "ROLL is for melodic tracks: the selected track is a KIT." : VIEW_TIPS.roll;
    });
    // the PANEL: mounted while shown (its mirror costs the USB time the editor's sync needs)
    if (view === "panel" || !E || E.status === "update" || !isGroove()) mountPanelView();
    else unmountPanel();
    const live = E && copyOk && view !== "panel";
    root.classList.toggle("r10e-off", !!E && E.status !== "ready");
    if (!live) {
      list.hidden = true;
      if (!panel) main.innerHTML = "";
      drawBar();
      return;
    }
    cells.length = 0;
    if (!scrolled) {                                        // (the first copy: the editor fills the window)
      scrolled = true;
      requestAnimationFrame(() => { if (root.getBoundingClientRect().top > 8) root.scrollIntoView({ block: "start" }); });
    }
    // every view the same frame: no side list, the track band on top (one height), then the view (the dock: a fixed
    // height of its own, its banks scroll inside), so the main area's edge, the header and the dock never move
    list.hidden = true;
    if (root.dataset.was !== view) { closeMenu(); root.dataset.was = view; }
    main.innerHTML = trackBand() + (view === "grid" ? gridView() : view === "roll" ? rollView() : view === "pages" ? pagesView() : view === "mixer" ? mixerView() : view === "punch" ? punchView() : patternsView());
    drawBar();
    back();
    const gb = main.querySelector(".r10e-gridbox");
    if (gb && gridPin) gb.style.height = `${gridPin}px`;      // (the FX lane opened or closed: the box keeps its height)
    focusAsked();
    if (drag && drag.paint) drag.paint();                   // (a hand still moving something: its preview again)
    drawFollow();
  }
  // the grid box's height held from the FX lane's first open / close on (its rows scroll inside: nothing below moves)
  let gridPin = 0;
  function pinGrid() { const gb = main.querySelector(".r10e-gridbox"); if (gb && !gridPin) gridPin = gb.offsetHeight; }
  // a control asked for (the grid's LEN handle opens TRACK with LEN focused)
  function focusAsked() {
    const f = E && E.focusCell;
    if (!f) return;
    E.focusCell = null;
    const i = cells.findIndex((x) => !x.at && x.c.k === f.k && x.c.id === f.id);
    const el = i >= 0 && main.querySelector(`.r10e-knob[data-ci="${i}"], select[data-ci="${i}"]`);
    if (el) { el.focus({ preventScroll: true }); el.scrollIntoView({ block: "nearest" }); el.closest(".r10e-cell")?.classList.add("ask"); }
  }
  async function mountPanelView() {
    if (panel) return;
    main.innerHTML = "";
    list.hidden = true;
    const host = document.createElement("div");
    host.className = "r10e-panel";
    main.append(host);
    panel = { host, p: null };
    try {
      const mod = await import("../remote/remote.js");
      if (!panel || panel.host !== host) return;
      panel.p = mod.mountPanel(host, { device });
    } catch (e) { console.warn("panel:", e); host.innerHTML = `<div class="lcd one hot">The panel didn't load. Reload the page to try again.</div>`; }
  }
  function unmountPanel() {
    if (!panel) return;
    if (panel.p) panel.p.unmount();
    panel.host.remove();
    panel = null;
  }

  // ---- the transport bar
  function drawBar() {
    const tp = E && copyOk ? E.transport() : {};
    numberInto($("[data-r=bpm]"), tp.bpm, "BPM");
    numberInto($("[data-r=swing]"), tp.swing, "SWING");
    pickInto($("[data-r=key]"), [[tp.root, "Key"], [tp.scale, "Scale"]]);
    $("[data-act=play]").disabled = !(E && E.status === "ready");
    $("[data-act=undo]").disabled = !(E && E.status === "ready");
    const st = E ? E.status : "off";
    const sync = $("[data-r=sync]");
    sync.textContent = !E || st === "off" ? "NOT LINKED" : st === "ready" ? "LINKED" : st === "update" ? "UPDATE" : "SYNCING";
    sync.className = "r10e-sync " + (st === "ready" ? "ok" : st === "update" ? "hot" : st === "off" ? "" : "wait");
  }
  // a number in the transport: label, − value +, drag, type
  function numberInto(box, c, label) {
    if (!c) { box.innerHTML = ""; return; }
    box.innerHTML = `<span class="lab">${label}</span>${numCtl(c, null)}`;
  }
  // the pattern's KEY and SCALE: picklists side by side (one wraps as a pair on a phone); ROLL's in-key rows follow
  function pickInto(box, list) {
    box.innerHTML = list.filter(([c]) => c && c.list).map(([c, label]) => { const i = addCell(c, null);
      return `<span class="lab">${label}</span><label class="pick"><select data-ci="${i}" aria-label="Pattern ${label.toUpperCase()}"${E.cellLive(c) ? "" : " disabled"}>${options(c)}</select></label>`; }).join("");
  }

  // ---- what moves with the sound: playheads, meters, the pattern, the transport's lamps, the mutes
  function drawFollow() {
    if (!E) return;
    const f = E.follow, ed = f && f.ed;
    const playing = E.playing();
    const pb = $("[data-act=play]");
    pb.classList.toggle("on", playing); pb.setAttribute("aria-pressed", String(playing));
    pb.textContent = playing ? "Stop" : "Play";
    $("[data-r=playled]").classList.toggle("on", playing);
    const pats = copyOk ? E.patterns().list : null;
    $("[data-r=pat]").textContent = ed && pats ? pats[ed.pat].name : copyOk ? E.grid().name : "--";
    $("[data-r=queued]").textContent = ed && pats && ed.queued >= 0 && ed.queued !== ed.pat ? `> ${pats[ed.queued].name}` : "";
    $("[data-r=cpu]").textContent = f && f.cpu !== undefined ? `CPU ${f.cpu}%` : "";
    if (!copyOk) return;
    // the playheads (the grid's steps, the roll's columns)
    for (const x of main.querySelectorAll(".ph")) x.classList.remove("ph");
    if (ed && playing) ed.steps.forEach((s, t) => { if (s >= 0) for (const x of main.querySelectorAll(`.r10e-lane[data-t="${t}"] .st[data-i="${s}"], .r10e-steps .sn[data-t="${t}"][data-i="${s}"], .r10e-roll[data-t="${t}"] .rc[data-i="${s}"]`)) x.classList.add("ph"); });
    if (ed && playing && ed.pstep >= 0) {                   // (the FX lane's step: the pattern's 16th on its master length)
      const ml = E.grid().plen || 16;
      for (const q of main.querySelectorAll(`.r10e-fxrow .sx[data-i="${(ed.pstep % ml) % 64}"]`)) q.classList.add("ph");
    }
    // the mutes and solos
    for (const b of root.querySelectorAll("[data-ms]")) {
      const [t, s] = b.dataset.ms.split(":").map(Number), st = E.muteState(t, s), solo = b.dataset.kind === "solo";
      const on = solo ? st.solo : st.mute;
      b.classList.toggle("on", on); b.classList.toggle("wait", st.wait); b.setAttribute("aria-pressed", String(on));
    }
    // the meters
    if (f && f.peaks) {
      for (const mtr of main.querySelectorAll(".r10e-meter[data-t]")) {
        const v = mtr.dataset.t === "out" ? meterOf(f.out) : meterOf(f.peaks[+mtr.dataset.t]);
        mtr.firstElementChild.style[mtr.classList.contains("wide") ? "width" : "height"] = `${Math.round(v * 100)}%`;
        mtr.classList.toggle("hot", v > 0.97);
      }
    }
    // the patterns
    for (const p of main.querySelectorAll(".r10e-pp[data-p]")) {
      const i = +p.dataset.p;
      p.classList.toggle("play", !!ed && ed.pat === i);
      p.classList.toggle("queued", !!ed && ed.queued === i && ed.queued !== ed.pat);
    }
    for (const c of main.querySelectorAll(".r10e-chain [data-ce]")) c.classList.toggle("now", !!ed && ed.chainPos === +c.dataset.ce);
  }

  // ---------------------------------------------------------------- controls
  // one control per value: a knob (drag, − / +, a double-click types it, Alt-click or the right-click menu resets), a row of pads
  // (3 choices or fewer), a picklist (more, grouped)
  function addCell(c, at) { cells.push({ c, at }); return cells.length - 1; }
  function cellHtml(c, colour, at = null) {
    const i = addCell(c, at), live = at ? !!c.used : E.cellLive(c);
    const cls = `r10e-cell${live ? "" : " off"}${c.locked ? " locked" : ""}`;
    const lab = `<span class="lab" data-ci="${i}" data-reset="1">${esc(c.label)}</span>`;
    if (c.list && c.list.length <= 3)
      return `<div class="${cls} seg" style="--pc:${colour}">${lab}<div class="r10e-seg" role="radiogroup" aria-label="${esc(c.label)}">${c.list.map(([v, t]) =>
        `<button type="button" role="radio" class="pad${v === c.v ? " on" : ""}" aria-checked="${v === c.v}" data-ci="${i}" data-set="${v}"${live ? "" : " disabled"}>${esc(t)}</button>`).join("")}</div></div>`;
    if (c.list) return `<div class="${cls} list" style="--pc:${colour}">${lab}<label class="pick"><select data-ci="${i}" data-reset="1" aria-label="${esc(c.label)}"${live ? "" : " disabled"}>${options(c)}</select></label></div>`;
    return `<div class="${cls} num" style="--pc:${colour}">${lab}${knob(c, i, live)}${numCtl(c, null, i, live)}</div>`;
  }
  function options(c) {
    let h = "", grp = null;
    for (const [v, t, g] of c.list) {
      if ((g || "") !== grp) { if (grp) h += "</optgroup>"; grp = g || ""; if (grp) h += `<optgroup label="${esc(grp)}">`; }
      h += `<option value="${v}"${v === c.v ? " selected" : ""}>${esc(t)}</option>`;
    }
    return h + (grp ? "</optgroup>" : "");
  }
  const frac = (c, v = c.v) => (c.hi > c.lo ? (v - c.lo) / (c.hi - c.lo) : 0);
  function arc(c, v = c.v) {
    // 270 degrees from the lower left; a range around 0 draws from the top
    const a0 = 135, span = 270, r = 15, cx = 20, cy = 20;
    const pt = (deg) => [cx + r * Math.cos((deg * Math.PI) / 180), cy + r * Math.sin((deg * Math.PI) / 180)];
    const path = (d0, d1) => { if (Math.abs(d1 - d0) < 0.5) return ""; const [x0, y0] = pt(Math.min(d0, d1)), [x1, y1] = pt(Math.max(d0, d1)); return `M${x0.toFixed(1)} ${y0.toFixed(1)}A${r} ${r} 0 ${Math.abs(d1 - d0) > 180 ? 1 : 0} 1 ${x1.toFixed(1)} ${y1.toFixed(1)}`; };
    const from = c.lo < 0 && c.hi > 0 ? a0 + span * frac(c, 0) : a0, to = a0 + span * frac(c, v);
    const [px, py] = pt(to);
    return `<path class="bg" d="${path(a0, a0 + span)}"/><path class="fg" d="${path(from, to)}"/><line x1="${cx}" y1="${cy}" x2="${px.toFixed(1)}" y2="${py.toFixed(1)}"/>`;
  }
  const knob = (c, i, live) => `<div class="r10e-knob" data-ci="${i}" data-drag="1" data-reset="1" role="slider" tabindex="${live ? 0 : -1}" aria-label="${esc(c.label)}" aria-valuemin="${c.lo}" aria-valuemax="${c.hi}" aria-valuenow="${c.v}" aria-valuetext="${esc(c.text)}"${live ? "" : ' aria-disabled="true"'}><svg viewBox="0 0 40 40" aria-hidden="true">${arc(c)}</svg></div>`;
  // − value +: the value is typed into on a click, dragged up / down
  function numCtl(c, _x, i = addCell(c, null), live = !!c.used, tight = false) {
    return `<div class="r10e-num${tight ? " tight" : ""}"><button type="button" class="r10e-nb" data-ci="${i}" data-step="-1" aria-label="${esc(c.label)} down"${live ? "" : " disabled"}>−</button><span class="r10e-v" data-ci="${i}" data-drag="1" data-type="1" tabindex="${live ? 0 : -1}" title="Double-click to type, drag up or down; Alt-click or right-click for the default">${esc(c.text)}</span><button type="button" class="r10e-nb" data-ci="${i}" data-step="1" aria-label="${esc(c.label)} up"${live ? "" : " disabled"}>+</button></div>`;
  }
  // a value shown while the hand moves it (the copy's text when the kind has one)
  function showValue(i, v) {
    const { c, at } = cells[i], tgt = at || { t: E.sel.t, s: E.sel.s };
    const text = (c.list && (c.list.find((x) => x[0] === v) || [])[1]) || (c.fmt && c.fmt(v)) || model.text(c.mixer ? NV.PARAM : c.k, c.mixer ? c.pid : c.id, tgt.t, tgt.s, v) || String(v);
    for (const x of root.querySelectorAll(`[data-ci="${i}"].r10e-v`)) x.textContent = text;
    for (const k of root.querySelectorAll(`.r10e-knob[data-ci="${i}"]`)) { k.firstElementChild.innerHTML = arc(c, v); k.setAttribute("aria-valuenow", v); k.setAttribute("aria-valuetext", text); }
    for (const f of root.querySelectorAll(`.r10e-fader[data-ci="${i}"] i`)) f.style.bottom = `calc(${(frac(c, v) * 100).toFixed(1)}% - 4px)`;
  }
  const edit = (i, v, g) => { const { c, at } = cells[i]; return E.setCell(c, v, g, at); };
  const liveCell = (i) => { const x = cells[i]; return x && (x.at ? !!x.c.used : E.cellLive(x.c)); };

  // ---------------------------------------------------------------- the track list (PAGES, PATTERNS)
  function msBtns(t, s, name) {
    return `<button type="button" class="r10e-ms" data-ms="${t}:${s}" data-kind="mute" aria-pressed="false" aria-label="Mute ${esc(name)}">M</button><button type="button" class="r10e-ms solo" data-ms="${t}:${s}" data-kind="solo" aria-pressed="false" aria-label="Solo ${esc(name)}">S</button>`;
  }
  function trackList() {
    const trs = E.tracks();
    return `<div class="lab r10e-h">Tracks</div>` + trs.map((tr) => {
      const sel = E.sel.t === tr.t;
      let h = `<div class="r10e-tl${sel ? " sel" : ""}"><button type="button" class="r10e-tsel" data-sel="${tr.t}:0" aria-pressed="${sel}"><span class="r10e-chip" style="--tc:${trackColour(tr.t)}">${tr.t + 1}</span><span class="r10e-tn">${esc(tr.name)}</span></button>${msBtns(tr.t, -1, `track ${tr.t + 1}`)}</div>`;
      if (tr.kit && sel) h += `<div class="r10e-snd">${tr.sounds.map((s) => `<button type="button" class="r10e-sb${E.sel.s === s.s ? " sel" : ""}" data-sel="${tr.t}:${s.s}" aria-pressed="${E.sel.s === s.s}">${esc(s.name)}</button>`).join("")}</div>`;
      return h;
    }).join("");
  }

  // ---------------------------------------------------------------- GRID
  // pages of 16 steps: the page bar (1-4 as the longest track needs; the playhead's page marked), FOLLOW
  // the track band: every view's first row, one chip a track (the selected one lit; in ROLL a KIT dimmed, GRID on
  // hover): a click selects it (here and on the FM-1)
  function trackBand() {
    const trs = E.tracks(), roll = E.view === "roll";
    return `<div class="plate r10e-rtabs" role="tablist" aria-label="Tracks">${trs.map((x, k) => { const off = roll && x.kit, on = k === E.sel.t;
      return `<button type="button" role="tab" class="r10e-rt${on ? " on" : ""}${off ? " kit" : ""}" data-rolltrack="${k}" aria-selected="${on}"${off ? ' aria-disabled="true"' : ""} style="--tc:${trackColour(k)}" title="${off ? `Track ${k + 1} is a KIT: its drums are edited in the GRID` : `Track ${k + 1} ${esc(x.name)}${roll ? " in the roll (Cmd / Ctrl + Up / Down)" : ""}`}"><span class="r10e-chip">${k + 1}</span><span class="r10e-rtn" data-kit="${off ? "GRID" : ""}">${esc(x.short || x.name)}</span></button>`; }).join("")}</div>`;
  }
  // the page bar: four places always (a page the pattern has not: kept empty), FOLLOW after them: nothing moves
  function pageBar(n, cur, colour) {
    const pp = E.playPage();
    let h = `<div class="r10e-pbar" role="group" aria-label="Step pages"><span class="lab">Page</span>`;
    for (let p = 0; p < 4; p++)
      if (p >= n) h += `<span class="r10e-pg void" aria-hidden="true">${p + 1}</span>`;
      else h += `<button type="button" class="r10e-pg${p === cur ? " on" : ""}${p === pp ? " play" : ""}" data-page="${p}" aria-pressed="${p === cur}" style="--pc:${colour}" title="Steps ${p * 16 + 1}-${p * 16 + 16} ([ and ] step through)">${p + 1}</button>`;
    return h + `<button type="button" class="r10e-pg follow${E.followPages ? " on" : ""}" data-follow="1" aria-pressed="${E.followPages}" title="Turn the pages with the playhead">Follow</button></div>`;
  }
  // a track's row controls: LEN (− value +, drag, double-click to type, Alt-click resets) and SPEED (its picklist); its page dots
  function rowCtl(t, tr) {
    const rc = E.rowCells(t);
    let h = "";
    if (rc.len) { const i = addCell(rc.len, rc.at); h += `<span class="r10e-rlen"><span class="lab" data-ci="${i}" data-reset="1">LEN</span>${numCtl(rc.len, null, i, !!rc.len.used)}</span>`; }
    h += x2Btn(t, tr.len);
    if (rc.speed) { const i = addCell(rc.speed, rc.at); h += `<label class="pick r10e-spd"><select data-ci="${i}" aria-label="Track ${t + 1} SPEED">${options(rc.speed)}</select></label>`; }
    return h + pageDots(tr.len);
  }
  // DOUBLE (×2): the track's steps again after its LEN; off past 32 steps (64 the most)
  // ½ and ×2: the track's LEN halved (Shift + H; off at 1 step) and DOUBLE, a narrow pair in one column
  const x2Btn = (t, len) => `<span class="r10e-x2s"><button type="button" class="r10e-x2" data-halve="${t}"${len <= 1 ? " disabled" : ""} title="${len <= 1 ? "1 step: nothing to halve" : `Halve track ${t + 1}: LEN ${Math.ceil(len / 2)} (the steps after it are kept; SCOPE ALL: every track; Shift + H)`}" aria-label="Halve track ${t + 1}">½</button>${x2One(t, len)}</span>`;
  const x2One = (t, len) => `<button type="button" class="r10e-x2" data-double="${t}"${len > 32 ? " disabled" : ""} title="${len > 32 ? "64 STEPS MAX: over 32 steps a track cannot double" : `Double track ${t + 1}: its ${len} steps again after them (LEN ${len * 2}; SCOPE ALL: every track; Shift + D)`}" aria-label="Double track ${t + 1}">×2</button>`;
  function pageDots(len) {
    const n = E.pagesOf(len), pg = E.shownPage();
    if (n < 2 && pg < 1) return "";
    return `<span class="r10e-dots" title="${n} page${n > 1 ? "s" : ""} of steps">${Array.from({ length: n }, (_, p) => `<i class="${p === pg ? "on" : pg >= n && p === pg % n ? "rep" : ""}"></i>`).join("")}</span>`;
  }
  function gridView() {
    const g = E.grid(), lanes = E.lanes(), n = 16, page = E.shownPage(), first = page * n;
    const beat = Math.max(1, Math.round(g.bar / Math.max(1, g.beats)));
    const sig = E.sig();
    let h = `<div class="plate r10e-ghead"><span class="r10e-pname">${esc(g.name)}</span>`;
    if (sig.beats) h += `<div class="r10e-tr"><span class="lab">Beats</span>${numCtl(sig.beats, null)}</div>`;
    if (sig.unit) h += `<div class="r10e-tr"><span class="lab">Unit</span>${segOnly(sig.unit, C.LEMON)}</div>`;
    h += pageBar(Math.max(E.gridPages(), page + 1), page, C.GLOW);
    h += `<span class="lcd r10e-locks${g.nlock >= g.locksMax ? " hot" : ""}">LOCKS ${g.nlock}/${g.locksMax}</span>`;
    if (!g.fits) h += `<span class="lcd r10e-locks hot">MEMORY FULL ahead</span>`;
    h += `</div><div class="plate r10e-gridbox" data-keep="grid"><div class="r10e-grid" style="--n:${n}">`;
    h += `<div class="r10e-lane r10e-steps"><div class="r10e-lh"></div><div class="r10e-row">${Array.from({ length: n }, (_, j) => { const i = first + j; return `<span class="sn${i % beat === 0 ? " beat" : ""}" data-i="${i}">${i % beat === 0 ? i + 1 : ""}</span>`; }).join("")}</div></div>`;
    let lastT = -1;
    for (const L of lanes) {
      const { t, s, ln, tr, info } = L;
      const kitHead = info.kit && t !== lastT;
      lastT = t;
      if (kitHead) {
        const open = !E.closed.has(t), isSel = E.sel.t === t;
        h += `<div class="r10e-lane kithead${isSel ? " sel" : ""}" data-t="${t}"><div class="r10e-lh"><button type="button" class="r10e-open" data-open="${t}" aria-expanded="${open}" aria-label="${open ? "Close" : "Open"} the kit's sounds">${open ? "▾" : "▸"}</button><button type="button" class="r10e-tsel" data-sel="${t}:${Math.max(0, E.sel.t === t ? E.sel.s : 0)}" title="${esc(info.name)}"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span><span class="r10e-tn">${esc(info.name)}</span></button>${rowCtl(t, tr)}${msBtns(t, -1, `track ${t + 1}`)}</div>`;
        h += open ? `<div class="r10e-row empty">${lenBar(t, tr.len, first)}</div></div>` : `<div class="r10e-row">${summary(tr, first, n, beat)}${lenBar(t, tr.len, first)}</div></div>`;
        if (!open) continue;
      }
      if (L.summary) continue;
      const isSel = E.sel.t === t && (!info.kit || E.sel.s === s);
      const name = info.kit ? info.sounds[s].name : info.name;
      h += `<div class="r10e-lane${isSel ? " sel" : ""}${info.kit ? " snd" : ""}" data-t="${t}" data-s="${s}" style="--tc:${trackColour(t)}"><div class="r10e-lh">`;
      if (info.kit) h += `<button type="button" class="r10e-tsel snd" data-sel="${t}:${s}" title="${esc(name)}"><span class="r10e-tn">${esc(name)}</span></button>${msBtns(t, s, name)}`;
      else h += `<button type="button" class="r10e-tsel" data-sel="${t}:0" title="${esc(name)} (double-click: its notes in the ROLL)"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span><span class="r10e-tn">${esc(name)}</span></button>${rowCtl(t, tr)}${msBtns(t, -1, `track ${t + 1}`)}`;
      h += `</div><div class="r10e-row">${laneSteps(t, s, ln, tr, first, n, beat, !info.kit)}${lenBar(t, tr.len, first)}</div></div>`;
    }
    h += fxLaneRow(first, n, beat);
    h += `</div></div>`;
    return h + dock();
  }
  // the FX lane: the playing pattern's step-FX lane under the tracks, on the same page of 16 (its steps: the pattern's
  // 16ths, on its master length). Each entry a block from its step for its length, named and coloured by its family.
  // Closed (one row): every entry, a thin band a punch-in when several play; a span dragged, then the picklist. Open
  // (the triangle, as a kit's): a row a punch-in (its blocks alone: a drag or a click there places that one), + ADD
  function fxCells(first, n, beat, L, id) {
    let h = "";
    for (let j = 0; j < n; j++) {
      const i = first + j, out = i >= L.len;
      h += `<span class="sx${i % beat === 0 ? " beat" : ""}${out ? " out" : ""}" data-i="${i}"${out ? "" : ` data-sx="${i}"`} title="${out ? `Step ${i + 1}: past the FX lane's end (${L.len} steps, the longest track)` : `Step ${i + 1}: click or drag across steps${id < 0 ? ", then pick a punch-in" : ` to place ${esc(E.punchName(id))}`}`}"></span>`;
    }
    return h;
  }
  function fxBlocks(first, n, entries, rows) {
    let h = "";
    const m = rows ? rows.length : 1;
    for (const e of entries) {
      const a = Math.max(e.step, first), b = Math.min(e.end, first + n);
      if (b <= a) continue;
      const sel = E.sfxSel === e.step, where = e.steps > 1 ? `steps ${e.step + 1}-${e.step + e.steps}` : `step ${e.step + 1}`;
      const k = rows ? rows.indexOf(e.id) : 0, band = m > 1 ? `top:calc(3px + (100% - 6px) * ${k} / ${m});bottom:auto;height:calc((100% - 6px) / ${m} - 1px);` : "";
      h += `<span class="sfb${sel ? " sel" : ""}${E.sfxPicks.has(e.step) ? " pk" : ""}${m > 2 ? " thin" : ""}${e.step < first ? " cl" : ""}${e.end > first + n ? " cr" : ""}" data-sfx="${e.step}" role="button" tabindex="0" aria-pressed="${sel}" aria-label="${esc(e.name)} on ${where}" title="${esc(e.name)} (${FAMILY[e.family].name}) on ${where}${e.len % 4 ? ` (${e.span.toFixed(2)} steps, as recorded)` : ""}: drag to move, edges for its span, Delete or right-click" style="${band}left:calc(var(--sw) * ${(a - first).toFixed(3)});width:calc(var(--sw) * ${(b - a).toFixed(3)} - 2px);--fc:${e.colour}"><b>${esc(e.name)}</b></span>`;
    }
    return h;
  }
  function fxLaneRow(first, n, beat) {
    const L = E.fxLane(), open = E.fxOpen, rows = E.fxRows();
    let h = `<div class="r10e-lane r10e-fxlane kithead${open ? " open" : ""}" style="--tc:${C.V4}"><div class="r10e-lh"><button type="button" class="r10e-open" data-fxopen="1" aria-expanded="${open}" aria-label="${open ? "Close" : "Open"} the FX lane: a row a punch-in">${open ? "▾" : "▸"}</button><span class="r10e-fxh"><span class="r10e-chip" style="--tc:${C.V4}">FX</span><span class="r10e-tn">STEP FX</span><span class="r10e-meta">${rows.length ? `${rows.length} FX · ` : ""}${L.len} STEPS</span></span></div>`;
    h += open ? `<div class="r10e-row empty"></div></div>` : `<div class="r10e-row r10e-fxrow" data-fxid="-1" aria-label="Step FX lane: drag across steps, then pick a punch-in">${fxCells(first, n, beat, L, -1)}${fxBlocks(first, n, L.entries, rows)}</div></div>`;
    if (!open) return h;
    let page = -1;
    for (const id of rows) {
      const col = E.punchColour(id), pg = id < 16 ? 0 : 1;
      h += `<div class="r10e-lane r10e-fxlane snd${pg !== page ? " pgtop" : ""}" data-fxrow="${id}" style="--tc:${col}"><div class="r10e-lh"><span class="r10e-fxh"><span class="r10e-chip" style="--tc:${col}" title="Page ${pg + 1}, key ${(id % 16) + 1}">${pg + 1}·${(id % 16) + 1}</span><span class="r10e-tn">${esc(E.punchName(id))}</span><span class="r10e-meta">${FAMILY[FXP_FAMILY[id]].name}</span></span></div><div class="r10e-row r10e-fxrow" data-fxid="${id}" aria-label="${esc(E.punchName(id))}: drag across steps to place it">${fxCells(first, n, beat, L, id)}${fxBlocks(first, n, L.entries.filter((x) => x.id === id), null)}</div></div>`;
      page = pg;
    }
    return h + `<div class="r10e-lane r10e-fxlane snd add"><div class="r10e-lh"><span class="r10e-fxh"><button type="button" class="pad r10e-fxadd" data-fxadd="1" title="A row for another punch-in: pick it, then place it on its row">+ Add</button></span></div><div class="r10e-row empty"></div></div>`;
  }
  function segOnly(c, colour) {
    const i = addCell(c, null);
    return `<div class="r10e-seg" role="radiogroup" aria-label="${esc(c.label)}" style="--pc:${colour}">${c.list.map(([v, t]) => `<button type="button" role="radio" class="pad${v === c.v ? " on" : ""}" aria-checked="${v === c.v}" data-ci="${i}" data-set="${v}">${esc(t)}</button>`).join("")}</div>`;
  }
  // LEN's display handle: a bar after the track's last step, on the page that step is on (drag it: LEN, over the
  // page's edge the page turns)
  const lenBar = (t, len, first) => {
    const at = len - first, dragging = drag && drag.kind === "len" && drag.t === t;
    if (at > 16 || at < (dragging ? 0 : 1)) return "";
    return `<span class="lenbar" data-lenbar="${t}" style="left:calc(var(--sw) * ${at})" role="slider" aria-label="Track ${t + 1} length" aria-valuemin="1" aria-valuemax="${LEN_MAX}" aria-valuenow="${len}" title="Drag to change the track's length (LEN ${len})"></span>`;
  };
  // a step's MICRO drawn as its bar off the grid line: late leaves a gap before it, early after it (inside the cell)
  const microBox = (m) => (m > 0 ? `left:${((m / MICRO_MAX) * 50).toFixed(1)}%;` : m < 0 ? `right:${((-m / MICRO_MAX) * 50).toFixed(1)}%;` : "");
  // where column j of the page shows step i of a track: its own steps on its own pages (past LEN: dim, editable); on a
  // page past its own a dim repeat of what it plays there (its steps again: a click goes to that step's page)
  const placeOf = (tr, i) => (i < E.pagesOf(tr.len) * 16 ? { i, rep: false } : { i: i % tr.len, rep: true });
  function summary(tr, first, n, beat) {
    let h = "";
    for (let j = 0; j < n; j++) {
      const { i, rep } = placeOf(tr, first + j);
      const on = tr.lanes.filter((l) => l.trig[i] === "1").length;
      h += `<span class="st sum${(first + j) % beat === 0 ? " beat" : ""}${i >= tr.len ? " out" : ""}${rep ? " rep" : ""}" data-i="${i}"${rep ? ` data-rep="${i}"` : ""}>${on ? `<b style="height:${Math.min(100, 30 + on * 14)}%"></b>` : ""}</span>`;
    }
    return h;
  }
  function laneSteps(t, s, ln, tr, first, n, beat, melodic) {
    let h = "", bars = "";
    const held = E.hold && E.hold.t === t && E.hold.s === Math.max(0, s) ? E.hold.steps : [];
    const cur = E.cursor.t === t && E.cursor.s === Math.max(0, s) ? E.cursor.step : -1;
    for (let j = 0; j < n; j++) {
      const { i, rep } = placeOf(tr, first + j);
      const st = ln.steps[i], on = ln.trig[i] === "1", out = i >= tr.len;
      const notes = melodic && st[9] ? st[9] : null;
      let inner = "";
      if (on) {
        inner = `<b style="${microBox(st[3])}height:${Math.round((st[1] / 127) * 100)}%"></b>`;
        if (notes && notes.length) {                        // (a NOTE lock: the note it plays, marked as a lock)
          const nl = st[10] >= 0 ? st[10] : -1, low = nl >= 0 ? nl : notes[0], sg = E.song();
          const oo = sg.scale && (nl >= 0 ? !inScale(sg.scale, sg.root, nl) : notes.some((x) => !inScale(sg.scale, sg.root, x)));
          inner += `<em class="${oo ? "oo" : ""}${nl >= 0 ? " nl" : ""}">${noteName(low)}${notes.length > 1 ? `<small>+${notes.length - 1}</small>` : ""}</em>`;
        }
        if (st[0] & 2) inner += `<u class="acc" aria-hidden="true"></u>`;
        if (melodic && st[0] & 64) inner += `<u class="sld" aria-hidden="true"></u>`;   // (SLIDE, 0.5.6: into the next trig)
        if (melodic && st[2] !== 8 && !rep) bars += `<span class="len" style="left:calc(var(--sw) * ${(j + st[3] / 24).toFixed(3)});width:calc(var(--sw) * ${(st[2] / 8).toFixed(3)})"></span>`;
      }
      if (st[8]) inner += `<i class="lk" aria-hidden="true"></i>`;
      const tip = rep ? `Step ${i + 1} again (the track is ${tr.len} steps long): click to go to its page`
        : on ? `Step ${i + 1}: VEL ${st[1]}${notes && notes.length ? `, ${notes.map(noteName).join(" ")}` : ""}${st[3] ? `, MICRO ${microText(st[3])}` : ""}${st[8] ? `, ${st[8]} lock${st[8] > 1 ? "s" : ""}` : ""}${st[4] < 100 ? `, PROB ${st[4]}%` : ""}${st[0] & 2 ? ", ACCENT" : ""}${melodic && st[0] & 64 ? ", SLIDE" : ""}${out ? " (past LEN: kept, not played)" : ""}`
        : `Step ${i + 1}${out ? " (past LEN: kept, not played)" : ""}`;
      h += `<span class="st${on ? " on" : ""}${(first + j) % beat === 0 ? " beat" : ""}${out ? " out" : ""}${rep ? " rep" : ""}${held.includes(i) && !rep ? " held" : ""}${E.isPicked(t, s, i) && !rep ? " pk" : ""}${cur === i && !rep ? " cur" : ""}" data-i="${i}" ${rep ? `data-rep="${i}"` : `data-step="1"`} title="${tip}">${inner}</span>`;
    }
    return h + bars;
  }

  // ---- the dock: the selected track's pages, one at a time (all at once in PAGES)
  function dock() {
    const pages = E.trackPages(), steps = E.stepBanks();
    if (!pages.find((p) => p.name === E.dockPage)) E.dockPage = pages[0] ? pages[0].name : "SOUND";
    const tr = E.tracks()[E.sel.t];
    const who = tr.kit ? `${E.sel.t + 1} ${tr.name} · ${tr.sounds[E.sel.s].name}` : `${E.sel.t + 1} ${tr.name}`;
    const sx = E.view === "grid" && E.sfxSel !== null ? E.sfxEntry(E.sfxSel) : null;
    let h = `<div class="plate r10e-dock">${dockHead(pages, who, false)}`;
    if (E.hold) h += lockBar();
    if (sx) h += `<button type="button" class="r10e-lockbar sfx" data-sfxoff="1" style="--fc:${sx.colour}">STEP FX · ${esc(sx.name)} · ${sx.steps > 1 ? `STEPS ${sx.step + 1}-${sx.step + sx.steps}` : `STEP ${sx.step + 1}`} — Esc or click here to let go</button>`;
    // the step strip: a held step's fields (VEL NOTE LEN MICRO ...) or the FX lane's block, in a place of their own
    // above the pages' banks (never shoving them); empty, it says how to fill it
    h += `<div class="r10e-sstrip">${sx ? sfxPanel(sx) : steps ? stepPanel(steps) : `<p class="r10e-shint">STEP: hold a step (press and hold, or Shift-click) and its VEL, NOTE LEN, MICRO, PROB, COND, RATCH and RAMP show here. Alt-drag a step to move its MICRO.</p>`}</div>`;
    h += `<div class="r10e-dbody">`;
    const p = pages.find((x) => x.name === E.dockPage);
    if (p) h += p.groups.map((g) => groupHtml(g, p.colour)).join("");
    return h + `</div></div>`;
  }
  // the pages' header, one for every track and page (and PAGES): the track (a fixed block), then the six page tabs in
  // fixed places (a page the track has not, ARP on a KIT: its place kept, nothing shown), so switching never moves it
  const DOCK_PAGES = ["SOUND", "ENV", "LFO", "FX", "ARP", "TRACK"];
  function dockHead(pages, who, jump) {
    let h = `<div class="r10e-dtabs" role="tablist"><span class="r10e-who" title="${esc(who)}"><span class="r10e-chip" style="--tc:${trackColour(E.sel.t)}">${E.sel.t + 1}</span><span class="r10e-whon">${esc(who.slice(String(E.sel.t + 1).length + 1))}</span></span>`;
    for (const name of DOCK_PAGES) {
      const p = pages.find((x) => x.name === name);
      h += p ? `<button type="button" role="tab" class="r10e-pt${!jump && p.name === E.dockPage ? " on" : ""}" aria-selected="${!jump && p.name === E.dockPage}" ${jump ? `data-pjump="${p.name}"` : `data-dock="${p.name}"`} style="--pc:${p.colour}">${p.name}</button>`
        : `<span class="r10e-pt void" aria-hidden="true">${name}</span>`;
    }
    return h + `</div>`;
  }
  // the FX lane's block selected: its own K1-K4 (the entry's values, as recorded) and the punch-ins' TARGET
  function sfxPanel(x) {
    const at = { t: E.sel.t, s: E.sel.s, step: -1 };
    return `<section class="r10e-grp held sfx" style="--pc:${x.colour}"><h3 class="r10e-gt">${esc(x.name)} · ${FAMILY[x.family].name}</h3><div class="r10e-cells">${E.sfxCells(x.step).map((c) => cellHtml(c, x.colour, at)).join("")}${cellHtml(E.targetCell(), C.V4, at)}</div></section>`;
  }
  // the hold, said across the dock while it lasts (a knob now writes locks, not the sound): a click on it lets go
  function lockBar() {
    const { t, s, steps, sticky } = E.hold, tr = E.tracks()[t];
    const who = tr.kit ? `${tr.name} · ${tr.sounds[s].name}` : tr.name;
    const what = steps.length > 1 ? `LOCKING ${steps.length} STEPS · ${who}` : `LOCKING STEP ${steps[0] + 1} · ${who}`;
    return sticky ? `<button type="button" class="r10e-lockbar" data-unhold="1">${esc(what)} — Esc or click here to stop</button>`
      : `<div class="r10e-lockbar" role="status">${esc(what)} — let go of the step to stop</div>`;
  }
  const groupHtml = (g, colour, at = null) => `<section class="r10e-grp" style="--pc:${colour}"><h3 class="r10e-gt">${esc(g.title)}</h3><div class="r10e-cells">${g.cells.map((c) => cellHtml(c, colour, at)).join("")}</div></section>`;
  // a held step: its own fields and its notes
  function stepPanel(groups) {
    const { t, s, step, steps: many } = E.hold, tr = E.tracks()[t];
    const st = many.length > 1 ? null : E.grid().tracks[t].lanes[tr.kit ? s : 0].steps[step];
    let h = `<section class="r10e-grp held" style="--pc:${C.TAN}"><h3 class="r10e-gt">${many.length > 1 ? `Steps ${many.map((x) => x + 1).join(" ")}` : `Step ${step + 1}`}</h3><div class="r10e-cells">`;
    for (const g of groups) h += g.cells.map((c) => cellHtml(c, C.TAN)).join("");
    h += `</div>`;
    if (!tr.kit && st && st[9] && st[9].length > 1) {   // (a chord: its notes; one note: the NOTE cell is its pitch)
      const notes = st[9];
      h += `<div class="r10e-notes" aria-label="The step's notes"><span class="lab">Notes</span>${notes.map((nn, k) => {
        const c = { k: -1, id: k, label: `NOTE ${k + 1}`, text: noteName(nn), v: nn, lo: 0, hi: 127, used: 1, note: k };
        const i = addCell(c, { t, s: 0, step, note: k });
        return `<span class="r10e-note">${numCtl(c, null, i, true)}${notes.length > 1 ? `<button type="button" class="r10e-nb" data-unnote="${k}" aria-label="Remove ${noteName(nn)}">×</button>` : ""}</span>`;
      }).join("")}${notes.length < 6 ? `<button type="button" class="pad r10e-addn" data-addnote="${notes.length}">+ Note</button>` : ""}</div>`;
    }
    return h + `</section>`;
  }

  // ---------------------------------------------------------------- ROLL
  // the selected melodic track's notes: rows are pitches (the keys at the left; in key tinted when the song has a
  // SCALE), columns its steps (LEN, the bar's beats); a note is a bar from its step for the step's LEN, off the line by
  // its MICRO, as bright as its VEL; a chord's notes share their step's LEN, VEL and MICRO (the FM-1 stores them per
  // step). The velocity lane under it is VEL's handle (the held step's VEL cell stays the control)
  let rollSel = null;
  let ghosts = [];                                           // (the ghost notes drawn: the hover's readout looks them up)                                        // { step, k }: the note a click picked (Delete takes it off)
  function rollView() {
    const R = E.roll();
    if (R.kit) return `<div class="plate r10e-rkit lcd one">Track ${E.sel.t + 1} is a KIT: its drums are edited in the GRID. <button type="button" class="pad" data-view="grid">Grid</button></div>`;
    const { t, n, rows, top, beat, first } = R, tc = trackColour(t);
    if (rollSel && (!E.npicks.size || !R.notes.some((x) => x.step === rollSel.step && x.k === rollSel.k))) rollSel = null;
    const above = R.notes.filter((x) => x.note > top).length, below = R.notes.filter((x) => x.note <= top - rows).length;
    // the track edited: a picklist of every track (kits listed, off: their drums are the GRID's); Cmd + Up / Down too
    const trs = E.tracks();
    // the track switcher: a chip a track across the roll (the one shown lit; a KIT dimmed: its drums are the GRID's)
    let h = "";
    void trs;
    // the track's LEN here (the grid's row is not on show): − value +, drag, a double-click types it; ½ ×2; its SPEED
    const rc = E.rowCells(t), li = rc.len ? addCell(rc.len, rc.at) : -1;
    h += `<div class="plate r10e-ghead">${li >= 0 ? `<span class="r10e-rlen"><span class="lab" data-ci="${li}" data-reset="1">LEN</span>${numCtl(rc.len, null, li, !!rc.len.used)}</span>` : ""}${x2Btn(t, R.len)}<span class="r10e-meta">${esc(R.speed)}</span>`;
    if (R.scale) h += `<span class="r10e-meta">KEY ${noteName(R.root).replace(/-?\d+$/, "")} ${esc(E.song().scaleName)}</span>`;
    h += pageBar(Math.max(R.pages, R.page + 1), R.page, tc);
    // ghost notes: the other melodic tracks' notes, faint, behind (on / off; every track or one)
    const gts = E.ghostTracks();
    h += `<div class="r10e-tr r10e-ghosts"><button type="button" class="pad${E.ghost.on ? " on" : ""}" data-ghost="1" aria-pressed="${E.ghost.on}" title="Show the other tracks' notes faintly behind this one's">Ghosts</button><label class="pick"><select data-ghostsel="1" aria-label="Ghost notes of"${E.ghost.on ? "" : " disabled"}><option value="-1"${E.ghost.t < 0 ? " selected" : ""}>ALL</option>${gts.map((x) => `<option value="${x.t}"${E.ghost.t === x.t ? " selected" : ""}>${x.t + 1} ${esc(x.name)}</option>`).join("")}</select></label><span class="r10e-meta r10e-gread" data-r="ghostread"></span></div>`;
    h += `<span class="r10e-meta">${above ? `▲ ${above} above ` : ""}${below ? `▼ ${below} below` : ""}</span><span class="lcd r10e-locks">LOCKS ${E.grid().nlock}/${E.grid().locksMax}</span></div>`;
    h += `<div class="plate r10e-rollbox" data-keep="roll"><div class="r10e-roll" data-t="${t}" style="--n:${n};--rows:${rows};--tc:${tc}">`;
    // the keys
    h += `<div class="r10e-keys" aria-hidden="true">`;
    for (let r = 0; r < rows; r++) {
      const note = top - r, black = [1, 3, 6, 8, 10].includes(note % 12), kd = rowKind(R.scale, R.root, note);
      h += `<span class="rk${black ? " black" : ""}${note % 12 === 0 ? " c" : ""}${kd ? ` ${kd}` : ""}">${note % 12 === 0 || kd === "root" ? noteName(note) : ""}</span>`;
    }
    h += `</div><div class="r10e-rarea" data-rarea="1" aria-label="Notes of track ${t + 1}: click to add a note">`;
    for (let r = 0; r < rows; r++) {
      // SCALE on: in-key rows a lighter band, the root's stronger and named, the rest darker; OFF: the keys' shading
      const note = top - r, kd = rowKind(R.scale, R.root, note);
      h += `<span class="rr${!kd && [1, 3, 6, 8, 10].includes(note % 12) ? " black" : ""}${kd ? ` ${kd}` : ""}${note % 12 === 0 ? " c" : ""}" style="top:calc(var(--rh) * ${r})"${kd === "root" ? ` data-n="${noteName(note)}"` : ""}></span>`;
    }
    ghosts = E.ghost.on ? E.rollGhosts().filter((g) => top - g.note >= 0 && top - g.note < rows && g.x + g.w > 0 && g.x < n) : [];
    if (E.ghost.on) h += `<div class="rghosts" aria-hidden="true">${ghosts.map((g) => `<i class="gn" style="left:calc(100% / var(--n) * ${g.x.toFixed(3)});width:calc(100% / var(--n) * ${Math.max(0.15, g.w).toFixed(3)});top:calc(var(--rh) * ${top - g.note});--gc:${trackColour(g.t)}"></i>`).join("")}</div>`;
    h += `<div class="rcols" aria-hidden="true">${Array.from({ length: n }, (_, j) => { const i = first + j; return `<span class="rc${i % beat === 0 ? " beat" : ""}${i >= R.len ? " out" : ""}" data-i="${i}">${i % beat === 0 ? `<em>${i + 1}</em>` : ""}</span>`; }).join("")}</div>`;
    const held = E.hold && E.hold.t === t ? E.hold.steps : [];
    for (const x of R.notes) {
      const r = top - x.note;
      if (r < 0 || r >= rows || x.step < first || x.step >= first + n) continue;
      const on = rollSel && rollSel.step === x.step && rollSel.k === x.k;
      h += `<b class="rn${x.chord > 1 ? " chord" : ""}${held.includes(x.step) ? " held" : ""}${on ? " pick" : ""}${(E.npicks.size ? E.isNotePicked(t, x.step, x.note) : E.isPicked(t, 0, x.step)) ? " pk" : E.npicks.size && E.isPicked(t, 0, x.step) ? " ss" : ""}${x.step >= R.len ? " out" : ""}" data-step="${x.step}" data-k="${x.k}" data-note="${x.note}" style="left:calc(100% / var(--n) * ${(x.step - first + x.micro / 24).toFixed(3)});width:calc(100% / var(--n) * ${(x.len / 8).toFixed(3)});top:calc(var(--rh) * ${r});--vel:${(0.85 + (0.15 * x.vel) / 127).toFixed(2)}" title="${noteName(x.note)} · step ${x.step + 1} · VEL ${x.vel} · LEN ${(x.len / 8).toFixed(2)}${x.micro ? ` · MICRO ${microText(x.micro)}` : ""}${x.chord > 1 ? ` · chord of ${x.chord}` : ""}${x.locks ? ` · ${x.locks} lock${x.locks > 1 ? "s" : ""}` : ""}">${x.locks && x.k === 0 ? `<i class="lk"></i>` : ""}<u></u></b>`;
    }
    if (R.len - first >= (drag && drag.kind === "len" ? 0 : 1) && R.len - first <= n)
      h += `<span class="lenbar" data-lenbar="${t}" style="left:calc(100% / var(--n) * ${R.len - first})" role="slider" aria-label="Track ${t + 1} length" aria-valuemin="1" aria-valuemax="${LEN_MAX}" aria-valuenow="${R.len}" title="Drag to change the track's length (LEN ${R.len})"></span>`;
    h += `</div>`;
    // the velocity lane: one bar a step (a chord's notes share it)
    h += `<div class="r10e-vlab lab">VEL</div><div class="r10e-vlane" data-vlane="1">`;
    const steps = [...new Set(R.notes.map((x) => x.step))].filter((st) => st >= first && st < first + n);
    for (const st of steps) {
      const x = R.notes.find((y) => y.step === st);
      h += `<b class="rv" data-step="${st}" style="left:calc(100% / var(--n) * ${st - first});height:${Math.round((x.vel / 127) * 100)}%" title="Step ${st + 1}: VEL ${x.vel} (drag up or down)"></b>`;
    }
    h += `</div></div></div>`;
    return h + dock();
  }

  // ---------------------------------------------------------------- PUNCH
  // the 32 punch-ins as pads (PAGE 1 / PAGE 2, the FM-1's order and names), LATCH, the TARGET, REC as the FM-1 has it,
  // and K1-K4 of the pad played last (the project's values: live while it sounds)
  const PAD_CAPS = ["Q", "W", "E", "R", "T", "Y", "U", "I", "Z", "X", "C", "V", "B", "N", "M", ","];
  function punchView() {
    const T = E.punchTable(), pg = E.punchPage, ed = E.follow && E.follow.ed, rec = !!(ed && ed.rec), at = { t: E.sel.t, s: E.sel.s, step: -1 };
    const tc = E.targetCell(), ti = addCell(tc, at), sel = E.pinSel, sc = E.punchColour(sel);
    let h = `<div class="plate r10e-ghead r10e-phead"><span class="r10e-pname" style="color:${C.V4}">PUNCH-IN</span>`;
    h += `<div class="r10e-seg" role="radiogroup" aria-label="Pads page" style="--pc:${C.V4}">${[0, 1].map((p) => `<button type="button" role="radio" class="pad${pg === p ? " on" : ""}" aria-checked="${pg === p}" data-ppage="${p}">Page ${p + 1}</button>`).join("")}</div>`;
    h += `<button type="button" class="pad r10e-latch${E.latch ? " on" : ""}" data-latch="1" aria-pressed="${E.latch}" title="On: a click keeps a pad playing until it is clicked again">Latch</button>`;
    h += `<div class="r10e-tr"><span class="lab">Target</span><label class="pick"><select data-ci="${ti}" aria-label="Punch-in target">${options(tc)}</select></label></div>`;
    h += `<span class="lcd r10e-recst${rec ? " on" : ""}" title="REC is the FM-1's: with REC on and playing, the pads you hold are recorded into the FX lane">${rec ? (E.playing() ? "REC · INTO THE LANE" : "REC · PLAY TO RECORD") : "REC OFF"}</span></div>`;
    h += `<div class="plate r10e-pads" role="group" aria-label="Punch-ins, page ${pg + 1}">`;
    for (let k = 0; k < 16; k++) {
      const id = pg * 16 + k, x = T.list[id], on = E.held.has(id);
      h += `<button type="button" class="r10e-pin${on ? " on" : ""}${id === sel ? " sel" : ""}" data-pin="${id}" aria-pressed="${on}" style="--fc:${E.punchColour(id)}" title="${esc(x.name)} (${FAMILY[FXP_FAMILY[id]].name}): hold to play${E.latch ? "; LATCH: a click keeps it on" : ""}"><b>${esc(x.name)}</b><i>${FAMILY[FXP_FAMILY[id]].name}</i><kbd title="Its key: ${pg ? "Shift + " : ""}${PAD_CAPS[k]}">${pg ? "⇧" : ""}${PAD_CAPS[k]}</kbd></button>`;
    }
    h += `</div><div class="plate r10e-pknobs"><section class="r10e-grp" style="--pc:${sc}"><h3 class="r10e-gt">${esc(T.list[sel].name)} · K1-K${T.list[sel].k.length}</h3><div class="r10e-cells">${E.pinCells(sel).map((c) => cellHtml(c, sc, at)).join("")}</div></section>`;
    h += `<p class="r10e-key r10e-fams">${Object.values(FAMILY).map((f) => `<span class="r10e-fam" style="--fc:${f.colour}">${f.name}</span>`).join("")}</p></div>`;
    return h;
  }

  // ---------------------------------------------------------------- PAGES
  function pagesView() {
    const pages = E.trackPages(), steps = E.stepBanks(), tr = E.tracks()[E.sel.t];
    const who = tr.kit ? `${E.sel.t + 1} ${tr.name} · ${tr.sounds[E.sel.s].name}` : `${E.sel.t + 1} ${tr.name}`;
    const choices = E.sounds();
    let h = `<div class="plate r10e-dock r10e-phd">${dockHead(pages, who, true)}</div>`;
    if (choices.length) h += `<section class="plate r10e-sounds" aria-label="${esc(tr.name)} sounds">
      <strong>${esc(tr.name)} sounds</strong>
      ${choices.map(([name], i) => `<button type="button" class="pad" data-sound="${i}" ${E.hold ? "disabled" : ""}>${esc(name)}</button>`).join("")}
      <span>${E.hold ? "Release the step to change sounds." : "Replaces engine settings immediately. Keeps notes, locks, filters and FX."}</span></section>`;
    h += '<div class="r10e-pages">';
    if (steps) h += `<div class="r10e-page">${stepPanel(steps)}</div>`;
    for (const p of pages)
      h += `<div class="r10e-page" data-page-name="${p.name}" style="--pc:${p.colour}"><h2 class="r10e-ptitle"><span>${p.name}</span>${p.name === "SOUND" ? `<i>${esc(tr.kit ? tr.sounds[E.sel.s].name : tr.name)}</i>` : ""}</h2>${p.groups.map((g) => groupHtml(g, p.colour)).join("")}</div>`;
    return h + `</div>`;
  }

  // ---------------------------------------------------------------- MIXER
  function mixerView() {
    const strips = E.strips(), trs = E.tracks();
    let h = `<div class="r10e-mixer"><div class="r10e-strips" data-keep="strips">`, kits = "";
    for (const st of strips) {
      const t = st.t, sel = E.sel.t === t, kit = trs[t].kit, open = kit && !E.mixClosed.has(t);
      h += `<div class="plate r10e-strip${sel ? " sel" : ""}${kit ? " kit" : ""}" style="--tc:${trackColour(t)}"><div class="r10e-shead"><button type="button" class="r10e-tsel" data-sel="${t}:${kit && sel ? E.sel.s : 0}" aria-pressed="${sel}"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span><span class="r10e-tn" title="${esc(trs[t].name)}">${esc(trs[t].name)}</span></button>`;
      if (kit) h += `<button type="button" class="r10e-open" data-mixopen="${t}" aria-expanded="${open}" aria-label="${open ? "Close" : "Open"} the kit's drums" title="${open ? "Close" : "Open"} the kit's ${trs[t].lanes} drums">${open ? "▾" : "▸"}</button>`;
      h += `</div>`;
      if (open) kits += kitMix(t, trs[t]);
      if (st.midi) h += `<div class="r10e-midi lcd">MIDI<br>CH ${trs[t].chan + 1}</div>`;
      else {
        const [lvl, pan, dly, rev] = st.rows;
        const at = { t, s: 0 };
        h += `<div class="r10e-sends">${miniKnob(pan, at, "PAN")}${miniKnob(dly, at, "DLY")}${miniKnob(rev, at, "REV")}</div>`;
        const i = addCell(lvl, at);
        h += `<div class="r10e-fwrap"><div class="r10e-fader" data-ci="${i}" data-drag="1" data-reset="1" role="slider" tabindex="0" aria-label="Track ${t + 1} level" aria-valuemin="${lvl.lo}" aria-valuemax="${lvl.hi}" aria-valuenow="${lvl.v}" aria-valuetext="${esc(lvl.text)}"><i style="bottom:calc(${(frac(lvl) * 100).toFixed(1)}% - 4px)"></i></div><div class="r10e-meter" data-t="${t}" aria-hidden="true"><b></b></div></div>${numCtl(lvl, null, i, true)}`;
      }
      h += `<div class="r10e-msrow">${msBtns(t, -1, `track ${t + 1}`)}</div></div>`;
    }
    h += `</div>${kits}<div class="r10e-bus">`;
    const ret = E.returnBanks(), mst = E.masterBanks();
    h += `<div class="plate r10e-busbox"><h2 class="r10e-ptitle" style="--pc:${C.V4}"><span>Returns</span></h2>${ret.map((g) => groupHtml(g, C.V4)).join("")}</div>`;
    h += `<div class="plate r10e-busbox master"><h2 class="r10e-ptitle" style="--pc:${C.LEMON}"><span>Master</span></h2><div class="r10e-outm"><span class="lab">Out</span><div class="r10e-meter wide" data-t="out" aria-hidden="true"><b></b></div></div>${mst.map((g) => groupHtml(g, C.LEMON)).join("")}</div>`;
    return h + `</div></div>`;
  }
  // a KIT's drums: one narrow strip each (its MIX bank: LEVEL as a fader, PAN DLY REV as small knobs), its name (a
  // click selects the sound, here and on the FM-1), its mute and solo. No meter: the FM-1 meters the kit as one track
  function kitMix(t, tr) {
    const ds = E.kitStrips(t);
    let h = `<section class="plate r10e-kitmix" style="--tc:${trackColour(t)}" aria-label="Track ${t + 1} kit drums"><h3 class="r10e-kmh"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span>${esc(tr.name)} · ${ds.length} DRUMS</h3><div class="r10e-dstrips" data-keep="kit${t}" style="--n:${ds.length}">`;
    for (const d of ds) {
      const sel = E.sel.t === t && E.sel.s === d.s;
      const by = (re) => d.cells.find((c) => re.test(c.label));
      const lvl = by(/LEVEL|LVL/), rest = d.cells.filter((c) => c !== lvl);
      h += `<div class="r10e-dstrip${sel ? " sel" : ""}"><button type="button" class="r10e-tsel snd" data-sel="${t}:${d.s}" aria-pressed="${sel}" title="${esc(d.name)}"><span class="r10e-tn">${esc(d.name)}</span></button>`;
      for (const c of rest) h += tinyKnob(c, d.at, c.label.replace(/ SEND$/, "").replace(/^DELAY$/, "DLY").replace(/^REVERB$/, "REV"));
      if (lvl) {
        const i = addCell(lvl, d.at);
        h += `<div class="r10e-fader" data-ci="${i}" data-drag="1" data-reset="1" role="slider" tabindex="0" aria-label="${esc(d.name)} level" aria-valuemin="${lvl.lo}" aria-valuemax="${lvl.hi}" aria-valuenow="${lvl.v}" aria-valuetext="${esc(lvl.text)}"><i style="bottom:calc(${(frac(lvl) * 100).toFixed(1)}% - 4px)"></i></div>${numCtl(lvl, null, i, !!lvl.used, true)}`;
      }
      h += `<div class="r10e-msrow">${msBtns(t, d.s, d.name)}</div></div>`;
    }
    return h + `</div></section>`;
  }
  function tinyKnob(c, at, label) {
    const i = addCell(c, at);
    return `<div class="r10e-cell num tiny" style="--pc:${C.LEMON}"><span class="lab" data-ci="${i}" data-reset="1">${esc(label)}</span>${knob(c, i, !!c.used)}${numCtl(c, null, i, !!c.used, true)}</div>`;
  }
  function miniKnob(c, at, label) {
    const i = addCell(c, at);
    return `<div class="r10e-cell num mini" style="--pc:${C.LEMON}"><span class="lab" data-ci="${i}" data-reset="1">${label}</span>${knob(c, i, true)}${numCtl(c, null, i, true)}</div>`;
  }

  // ---------------------------------------------------------------- PATTERNS
  function patternsView() {
    const P = E.patterns(), ch = P.chain;
    let h = `<div class="r10e-pats"><div class="plate r10e-bank"><h2 class="r10e-ptitle" style="--pc:${C.LEMON}"><span>Patterns</span><i>BANK ${Math.ceil((P.bankUsed / P.bankMax) * 100)}% FULL</i></h2><div class="r10e-pgrid">`;
    for (let b = 0; b < 4; b++) {
      h += `<span class="r10e-bl">${BANKS[b]}</span>`;
      for (let k = 0; k < 16; k++) {
        const p = P.list[b * 16 + k];
        h += `<button type="button" class="r10e-pp${p.empty ? "" : " used"}${p.i === P.cur ? " cur" : ""}" data-p="${p.i}" aria-label="Pattern ${p.name}${p.empty ? ", empty" : ""}">${p.name}</button>`;
      }
    }
    h += `</div><p class="r10e-key"><span class="r10e-pp used sw">A1</span> holds steps <span class="r10e-pp play sw">A1</span> plays <span class="r10e-pp queued sw">A1</span> comes next <span class="r10e-pp sw">A1</span> empty</p></div>`;
    // the chain
    h += `<div class="plate r10e-chain"><h2 class="r10e-ptitle" style="--pc:${C.LEMON}"><span>Chain</span></h2><div class="r10e-seg" role="radiogroup" aria-label="Chain" style="--pc:${C.LEMON}"><button type="button" role="radio" class="pad${ch.on ? "" : " on"}" aria-checked="${!ch.on}" data-chain="0">Off</button><button type="button" role="radio" class="pad${ch.on ? " on" : ""}" aria-checked="${!!ch.on}" data-chain="1">On</button></div><ol class="r10e-cl">`;
    ch.pats.forEach((p, k) => {
      h += `<li data-ce="${k}"><label class="pick"><select data-centry="${k}" aria-label="Chain entry ${k + 1}">${BANKS.map((b, bi) => `<optgroup label="${b}">${P.list.slice(bi * 16, bi * 16 + 16).map((x) => `<option value="${x.i}"${x.i === p ? " selected" : ""}>${x.name}</option>`).join("")}</optgroup>`).join("")}</select></label><button type="button" class="r10e-nb" data-cdel="${k}" aria-label="Remove entry ${k + 1}">×</button></li>`;
    });
    h += `</ol>${ch.n < 16 ? `<button type="button" class="pad" data-cadd="1">+ ${esc(E.grid().name)}</button>` : ""}</div>`;
    h += `<div class="plate r10e-song"><h2 class="r10e-ptitle" style="--pc:${C.LEMON}"><span>Song</span></h2>${E.songBanks().map((g) => groupHtml(g, C.LEMON, null)).join("")}</div>`;
    return h + `</div>`;
  }

  // ---------------------------------------------------------------- the pointer
  root.addEventListener("click", (e) => {
    const b = e.target.closest("button, a.r10e-upd");
    if (!b || !root.contains(b)) return;
    const d = b.dataset;
    if (b.classList.contains("r10e-upd")) return;           // (the link to UPDATE: the deck follows the address)
    if (d.view) { E ? E.setView(d.view) : null; if (!E) draw(); return; }
    if (!E) return;
    if (d.sound !== undefined) return E.applySound(+d.sound);
    if (d.act === "play") return E.play();
    if (d.act === "undo") return E.undo();
    if (d.unhold) return E.release();
    if (d.sfxoff) return E.sfxPick(null);
    if (d.ppage !== undefined) return E.setPunchPage(+d.ppage);
    if (d.latch) return E.setLatch(!E.latch);
    if (d.double !== undefined) return E.double(+d.double);
    if (d.halve !== undefined) return E.halve(+d.halve);
    if (d.ghost) return E.setGhost({ on: !E.ghost.on });
    if (d.rolltrack !== undefined) {                        // (the roll's track chips: a KIT's drums are the GRID's)
      const k = +d.rolltrack;
      if (E.view === "roll" && E.tracks()[k].kit) return E.say(`Track ${k + 1} is a KIT: its drums are edited in the GRID.`, "cool");
      if (k !== E.sel.t) { rollSel = null; E.select(k, 0); }
      return;
    }
    if (d.sel) { const [t, s] = d.sel.split(":").map(Number); return E.select(t, s); }
    if (d.ms) { const [t, s] = d.ms.split(":").map(Number); return d.kind === "solo" ? E.solo(t, s) : E.mute(t, s); }
    if (d.open) return E.toggleOpen(+d.open);
    if (d.fxopen) { pinGrid(); return E.toggleFxOpen(); }
    if (d.fxadd) { const r = b.getBoundingClientRect(); return openPicker(r.left, r.bottom + 4, "A row for a punch-in", -1, (id) => { pinGrid(); E.fxAddRow(id); }); }
    if (d.mixopen) return E.toggleMix(+d.mixopen);
    if (d.page !== undefined) return E.setPage(+d.page);
    if (d.follow) return E.toggleFollow();
    if (d.dock) return E.setDock(d.dock);
    if (d.pjump) { main.querySelector(`[data-page-name="${d.pjump}"]`)?.scrollIntoView({ block: "start", behavior: "smooth" }); return; }
    if (d.p) return E.pick(+d.p);
    if (d.chain) return E.chain(d.chain === "1", E.patterns().chain.pats);
    if (d.cdel) { const pats = E.patterns().chain.pats.filter((_, k) => k !== +d.cdel); return E.chain(E.patterns().chain.on && pats.length, pats); }
    if (d.cadd) return E.chain(E.patterns().chain.on, [...E.patterns().chain.pats, E.grid().pat]);
    if (d.addnote) { const { t, step } = E.hold, n = E.grid().tracks[t].lanes[0].steps[step][9]; return E.setNote(t, step, +d.addnote, Math.min(127, n[n.length - 1] + 4), E.gesture()); }
    if (d.unnote) { const { t, step } = E.hold; return E.setNote(t, step, +d.unnote, 255, E.gesture()); }
    if (d.ci !== undefined && d.set !== undefined) return edit(+d.ci, +d.set, E.gesture());
    if (d.ci !== undefined && d.step !== undefined) {
      const { c } = cells[+d.ci];
      const v = c.list ? nextIn(c, +d.step) : c.v + +d.step;
      return noteOr(+d.ci, v, E.gesture());
    }
  });
  const nextIn = (c, d) => { const i = c.list.findIndex((x) => x[0] === c.v); return c.list[Math.max(0, Math.min(c.list.length - 1, i + d))][0]; };
  // a note chip edits a note; any other cell its value
  function noteOr(i, v, g) {
    const { c, at } = cells[i];
    if (c.note !== undefined) return E.setNote(at.t, at.step, c.note, Math.max(0, Math.min(127, v)), g);
    return edit(i, v, g);
  }
  root.addEventListener("change", (e) => {
    const s = e.target;
    if (!E || s.tagName !== "SELECT") return;
    setTimeout(() => s.blur(), 0);                          // (the keys are the editor's again: G, R, space ...)
    if (s.dataset.ci !== undefined) edit(+s.dataset.ci, +s.value, E.gesture());
    else if (s.dataset.ghostsel !== undefined) E.setGhost({ t: +s.value });
    else if (s.dataset.centry !== undefined) { const pats = [...E.patterns().chain.pats]; pats[+s.dataset.centry] = +s.value; E.chain(E.patterns().chain.on, pats); }
  });

  // a drag (one gesture: one UNDO): a knob, a fader, a value (up / down); a step (up / down its VEL, sideways its LEN,
  // Alt sideways its MICRO); a row's end bar (LEN); in ROLL a note (up / down its pitch, sideways onto another step,
  // its right edge its LEN, Alt its MICRO) and the velocity lane. A short press on a step turns it on or off, a long
  // one (or Shift) holds it. The moves are the window's: a redraw under the hand (the FM-1 moved on, a playhead) never
  // ends a drag, and drag.paint puts its preview back on the new elements
  let drag = null, lastTog = null;
  const stepSel = (t, s, i) => `.r10e-lane[data-t="${t}"][data-s="${s}"] .st[data-i="${i}"]`;
  const barStyle = (vel, micro) => `${microBox(micro)}height:${Math.round((vel / 127) * 100)}%`;
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  function rollGeom() {
    const area = main.querySelector(".r10e-rarea"), R = E.roll();
    const r = area.getBoundingClientRect();
    return { R, area, r, cw: r.width / R.n, rh: r.height / R.rows };
  }
  root.addEventListener("pointerdown", (e) => {
    if (e.button || !E || E.status !== "ready") return;
    const st = e.target.closest(".st[data-step]"), k = e.target.closest("[data-drag]"), lb = e.target.closest("[data-lenbar]");
    const rn = e.target.closest(".rn"), rv = e.target.closest(".rv"), ra = e.target.closest(".r10e-rarea");
    const rp = e.target.closest(".st[data-rep]");
    // a sticky hold ends with a press anywhere but the dock's controls and its own bar (a Shift-click on a step: below)
    if (E.hold && E.hold.sticky && !e.target.closest(".r10e-dock, .r10e-menu, .r10e-pages, [data-unhold]") && !(e.shiftKey && (st || rn))) E.release();   // (the dock's every control keeps it: its strip, tabs, knobs, picklists)
    const mod = e.metaKey || e.ctrlKey;
    const fb0 = e.target.closest(".sfb[data-sfx]");
    if (mod && !e.altKey && fb0) { e.preventDefault(); E.sfxPickToggle(+fb0.dataset.sfx); return; }   // (an FX block picked)
    if (E.sfxPicks.size && !mod && !(fb0 && E.sfxPicks.has(+fb0.dataset.sfx)) && !e.target.closest(".r10e-dock, .r10e-menu, .r10e-bar, .r10e-msg, .r10e-tabs")) E.sfxPicks.clear();
    // Cmd / Ctrl on the grid or the roll: a rectangle picks the steps it touches (a click: one step in or out)
    if (mod && !e.altKey && (e.target.closest(".r10e-grid") || ra)) {
      e.preventDefault();
      const one = st ? { t: +st.closest(".r10e-lane").dataset.t, s: +st.closest(".r10e-lane").dataset.s, step: +st.dataset.i }
        : rn ? { t: E.sel.t, s: 0, step: +rn.dataset.step, note: +rn.dataset.note } : null;
      drag = { kind: "rect", x: e.clientX, y: e.clientY, id: e.pointerId, moved: false, one, roll: !!ra, box: null };
      drag.move = (ev) => {
        const d = drag;
        if (!d.moved && Math.max(Math.abs(ev.clientX - d.x), Math.abs(ev.clientY - d.y)) < 4) return;
        d.moved = true;
        if (!d.box) { d.box = document.createElement("div"); d.box.className = "r10e-rect"; root.append(d.box); }
        d.r = { l: Math.min(d.x, ev.clientX), t: Math.min(d.y, ev.clientY), r: Math.max(d.x, ev.clientX), b: Math.max(d.y, ev.clientY) };
        Object.assign(d.box.style, { left: `${d.r.l}px`, top: `${d.r.t}px`, width: `${d.r.r - d.r.l}px`, height: `${d.r.b - d.r.t}px` });
      };
      return;
    }
    // a plain press away from the picked steps lets them go (a press on a picked step drags them all); on the roll's
    // empty place that press only lets go (no note added)
    if (E.picks.size && !e.shiftKey && !mod && !e.target.closest(".r10e-dock, .r10e-menu, .r10e-bar, .r10e-tabs, .r10e-pbar, .r10e-vlane")) {
      const onPick = (st && E.isPicked(+st.closest(".r10e-lane").dataset.t, +st.closest(".r10e-lane").dataset.s, +st.dataset.i)) || (rn && (E.npicks.size ? E.isNotePicked(E.sel.t, +rn.dataset.step, +rn.dataset.note) : E.isPicked(E.sel.t, 0, +rn.dataset.step)));
      if (!onPick) { E.pickClear(); if (ra && !rn) { e.preventDefault(); return; } }
    }
    if (rp) { e.preventDefault(); E.setPage(Math.floor(+rp.dataset.rep / 16)); return; }
    // PUNCH: a pad pressed plays its punch-in until the hand lets go (LATCH: a click on, a click off)
    const pin = e.target.closest("[data-pin]");
    if (pin) { e.preventDefault(); drag = { kind: "pin", pin: +pin.dataset.pin, id: e.pointerId }; E.punchPress(drag.pin); return; }
    // the FX lane: a press away from its block lets the block go; across empty steps a span to put a punch-in on; a
    // block moved, or its edges dragged (its span), sliding with the hand, red where the FM-1's rules say no
    const sfb = e.target.closest(".sfb[data-sfx]"), sx = e.target.closest(".r10e-fxrow .sx");
    if (E.sfxSel !== null && !sfb && !e.target.closest(".r10e-dock, .r10e-menu, .r10e-bar, .r10e-msg, .r10e-tabs")) E.sfxPick(null);
    if (sfb || (sx && sx.dataset.sx !== undefined)) {
      e.preventDefault();
      const row = (sfb || sx).closest(".r10e-fxrow"), cs = row.querySelectorAll(".sx"), r0 = cs[0].getBoundingClientRect();
      const pitch = cs[1] ? cs[1].getBoundingClientRect().left - r0.left : r0.width + 2, first = +cs[0].dataset.i;
      if (!sfb) {
        const a = +sx.dataset.sx, x0 = r0.left, fxid = +row.dataset.fxid, cellsSel = `.r10e-fxrow[data-fxid="${fxid}"] .sx`;
        drag = { kind: "sfxsel", a, b: a, id: e.pointerId, cx: e.clientX, cy: e.clientY, bad: false, fxid };
        drag.paint = () => {
          const d = drag, L = E.fxLane(), lo = Math.min(d.a, d.b), hi = Math.max(d.a, d.b);
          d.bad = hi >= L.len || hi - lo + 1 > SFX_SPAN_MAX;
          for (const q of main.querySelectorAll(cellsSel)) {
            const i = +q.dataset.i, on = i >= lo && i <= hi;
            q.classList.toggle("pk", on); q.classList.toggle("bad", on && d.bad); delete q.dataset.v;
          }
          const q0 = main.querySelector(`${cellsSel}[data-i="${lo}"]`);
          if (q0) q0.dataset.v = hi > lo ? `STEPS ${lo + 1}-${hi + 1}` : `STEP ${lo + 1}`;
        };
        drag.move = (ev) => {
          drag.cx = ev.clientX; drag.cy = ev.clientY;
          const b = first + clamp(Math.floor((ev.clientX - x0) / pitch), 0, 15);
          if (b !== drag.b) { drag.b = b; drag.paint(); }
        };
        drag.paint();
        return;
      }
      const step = +sfb.dataset.sfx, x = E.sfxEntry(step), br = sfb.getBoundingClientRect();
      if (!x) return;
      const atStep = first + clamp(Math.floor((e.clientX - r0.left) / pitch), 0, 15);   // (the step under the press)
      const mode = e.clientX < br.left + 7 && !sfb.classList.contains("cl") ? "l" : e.clientX > br.right - 7 && !sfb.classList.contains("cr") ? "r" : "move";
      E.sfxPick(step);
      drag = { kind: "sfxblk", step, e: x, mode, x: e.clientX, id: e.pointerId, pitch, first, d: 0, moved: false, bad: false, readout: null, atStep };
      // where the block would go: its first step and steps (move: its whole length as it plays)
      drag.place = (d) => (mode === "move" ? [step + d, x.end - x.step] : mode === "r" ? [step, x.steps + d] : [step + d, x.steps - d]);
      drag.paint = () => {
        const d = drag, b = main.querySelector(`.sfb[data-sfx="${step}"]`);
        if (!b || !d.moved) return;
        const [s0, w] = d.place(d.d);
        b.style.left = `calc(var(--sw) * ${(s0 - d.first).toFixed(3)})`;
        b.style.width = `calc(var(--sw) * ${w.toFixed(3)} - 2px)`;
        b.classList.toggle("bad", !!d.bad); b.classList.add("drag");
        b.dataset.v = d.readout;
      };
      drag.move = (ev) => {
        const d = drag, dx = ev.clientX - d.x;
        if (!d.moved && Math.abs(dx) < 4) return;
        d.moved = true;
        let k = Math.round(dx / d.pitch);
        if (d.mode === "l") k = Math.min(k, x.steps - 1);
        if (d.mode === "r") k = Math.max(k, 1 - x.steps);
        d.d = k;
        const [s0, w] = d.place(k), n = d.mode === "move" ? x.steps : w;
        d.bad = !!(d.mode === "move" ? E.sfxMoveCheck(step, s0) : E.sfxSpanCheck(step, s0, n));
        d.readout = d.mode === "move" ? `STEP ${s0 + 1}` : d.mode === "r" ? `SPAN ${n}` : `STEP ${s0 + 1} · SPAN ${n}`;
        d.paint();
      };
      return;
    }
    if (lb) {
      e.preventDefault();
      const t = +lb.dataset.lenbar, inRoll = !!lb.closest(".r10e-rarea");
      const len0 = E.grid().tracks[t].len;
      let x0, pitch;
      if (inRoll) { const g = rollGeom(); x0 = g.r.left; pitch = g.cw; }
      else { const c = lb.parentElement.querySelector(".st").getBoundingClientRect(); x0 = c.left; pitch = c.width + 2; }
      // (x0: where the shown page's first step starts; over the page's edge the page turns and x0 moves with the hand)
      drag = { kind: "len", t, id: e.pointerId, g: E.gesture(), cur: len0, x0, pitch, page: E.shownPage() };
      E.pageHold = LEN_MAX / 16;
      drag.paint = () => {
        const d = drag;
        for (const b of main.querySelectorAll(`[data-lenbar="${t}"]`)) { b.dataset.v = `LEN ${d.cur}`; b.classList.add("drag"); }
      };
      drag.move = (ev) => {
        const d = drag;
        let k = (ev.clientX - d.x0) / d.pitch;
        if (k > 16.6 && d.page < LEN_MAX / 16 - 1) { d.page++; d.x0 = ev.clientX; k = 0; E.setPage(d.page, true, LEN_MAX / 16); }
        else if (k < -0.6 && d.page > 0) { d.page--; d.x0 = ev.clientX - 16 * d.pitch; k = 16; E.setPage(d.page, true, LEN_MAX / 16); }
        const v = clamp(d.page * 16 + Math.round(Math.max(0, Math.min(16, k))), 1, LEN_MAX);
        if (v !== d.cur) {
          d.cur = v; d.changed = true;
          E.setLen(t, v, d.g);
          for (const b of main.querySelectorAll(`[data-lenbar="${t}"]`)) b.style.left = b.closest(".r10e-rarea") ? `calc(100% / var(--n) * ${v - d.page * 16})` : `calc(var(--sw) * ${v - d.page * 16})`;
          d.paint();
        }
      };
      drag.paint();
      return;
    }
    if (st) {
      const lane = st.closest(".r10e-lane"), t = +lane.dataset.t, s = +lane.dataset.s, i = +st.dataset.i;
      if (Number.isNaN(s)) return;
      e.preventDefault();
      const x = E.stepAt(t, s, i), sr = st.getBoundingClientRect();
      // a picked step drags every picked step: sideways moves them (whole steps), up / down their VEL, from the right
      // edge their LEN, Alt their MICRO; an unpicked step as before (up / down VEL, sideways LEN, Alt MICRO)
      drag = { kind: "step", t, s, i, x: e.clientX, y: e.clientY, on: x.on, vel: x.st[1], len: x.st[2], micro: x.st[3], axis: null,
        w: sr.width, g: E.gesture(), held: false, shift: e.shiftKey, alt: e.altKey, id: e.pointerId, readout: null, t0: Date.now(),
        picked: E.isPicked(t, s, i), edge: e.clientX > sr.right - 7, shiftPg: 0, turned: 0, page: E.shownPage() };
      drag.paint = () => {
        if (drag.axis === "pmove") {                        // (the picked steps shown where they would land, step by step)
          for (const q of main.querySelectorAll(".st.mv, .st.mvsrc")) { q.classList.remove("mv", "mvsrc", "bad"); delete q.dataset.v; }
          for (const p of E.pickList()) {
            const len = E.grid().tracks[p.t].len, to = (((p.step + drag.cur) % len) + len) % len;
            main.querySelector(stepSel(p.t, p.s, p.step))?.classList.add("mvsrc");
            const q = main.querySelector(stepSel(p.t, p.s, to));
            if (q) { q.classList.add("mv"); q.classList.toggle("bad", !!drag.bad); if (p.t === t && p.s === Math.max(0, s) && p.step === i) q.dataset.v = drag.readout; }
          }
          return;
        }
        const el = main.querySelector(stepSel(t, s, i));
        if (!el) return;
        if (drag.readout) el.dataset.v = drag.readout;
        const b = el.querySelector("b");
        if (b && drag.axis === "vel") b.style.cssText = barStyle(drag.cur, drag.micro);
        if (b && drag.axis === "micro") b.style.cssText = barStyle(drag.vel, drag.cur);
        el.classList.toggle("bad", !!drag.bad);
      };
      drag.move = (ev) => {
        const dx = ev.clientX - drag.x, dy = drag.y - ev.clientY;
        if (!drag.axis) {
          if (Math.max(Math.abs(dx), Math.abs(dy)) < 5) return;
          clearTimeout(drag.timer);
          if (drag.held) { drag.held = false; E.release(); }       // (a press-and-hold that moves: a drag, the hold ends)
          if (!drag.on) { drag.axis = "none"; return; }
          if (drag.picked) {
            drag.axis = drag.alt ? "pmicro" : Math.abs(dy) >= Math.abs(dx) ? "pvel" : drag.edge ? "plen" : "pmove";
            const f = { pmicro: SV.MICRO, pvel: SV.VEL, plen: SV.LEN }[drag.axis];
            if (f !== undefined) { drag.field = f; drag.bases = E.pickBases(f); }
            drag.cur = 0;
          } else drag.axis = drag.alt ? "micro" : Math.abs(dy) >= Math.abs(dx) ? "vel" : "len";
        }
        let v;
        if (drag.field !== undefined) {
          const per = { pvel: 1.2, plen: drag.w / 8, pmicro: Math.max(4, drag.w / 24) }[drag.axis];
          v = Math.round((drag.axis === "pvel" ? dy : dx) / per);
          if (v !== drag.cur) {
            drag.cur = v;
            const b0 = drag.bases.get(`${t}:${Math.max(0, s)}:${i}`) ?? 0;
            drag.readout = drag.axis === "pvel" ? `VEL ${clamp(b0 + v, 1, 127)}` : drag.axis === "plen" ? `LEN ${(clamp(b0 + v, 1, 128) / 8).toFixed(2)}` : `MICRO ${microText(clamp(b0 + v, -MICRO_MAX, MICRO_MAX))}`;
            E.pickField(drag.field, drag.bases, v, drag.g);
          }
        } else if (drag.axis === "pmove") {
          // past the grid's edge the page turns (the same place on screen is then 16 steps on)
          const row = main.querySelector(stepSel(t, s, i))?.parentElement?.getBoundingClientRect(), now = Date.now();
          if (row && now - drag.turned > 500) {
            const pages = E.gridPages();
            if (ev.clientX > row.right + 4 && drag.page < pages - 1) { drag.page++; drag.shiftPg++; drag.turned = now; E.setPage(drag.page); }
            else if (ev.clientX < row.left - 4 && drag.page > 0) { drag.page--; drag.shiftPg--; drag.turned = now; E.setPage(drag.page); }
          }
          v = Math.round(dx / (drag.w + 2)) + 16 * drag.shiftPg;
          if (v !== drag.cur) { drag.cur = v; const why = E.pickMoveCheck(v); drag.bad = !!why; const len = E.grid().tracks[t].len; drag.readout = `STEP ${((((i + v) % len) + len) % len) + 1}`; }
        } else if (drag.axis === "vel") {
          v = clamp(Math.round(drag.vel + dy / 1.2), 1, 127);
          if (v !== drag.cur) { drag.cur = v; drag.readout = `VEL ${v}`; E.stepField(t, s, i, SV.VEL, v, drag.g); }
        } else if (drag.axis === "len") {
          v = clamp(Math.round(drag.len + dx / (drag.w / 8)), 1, 128);
          if (v !== drag.cur) { drag.cur = v; drag.readout = `LEN ${(v / 8).toFixed(2)}`; E.stepField(t, s, i, SV.LEN, v, drag.g); }
        } else if (drag.axis === "micro") {
          v = clamp(drag.micro + Math.round(dx / Math.max(4, drag.w / 24)), -MICRO_MAX, MICRO_MAX);
          if (v !== drag.cur) { drag.cur = v; drag.readout = `MICRO ${microText(v)}`; E.stepField(t, s, i, SV.MICRO, v, drag.g); }
        }
        drag.paint();
      };
      // press and hold (half a second, still): the step held while the button stays down (its knobs write locks)
      if (!e.altKey && !e.shiftKey) drag.timer = setTimeout(() => { if (drag && drag.kind === "step" && !drag.axis && drag.on !== undefined) { drag.held = true; E.holdStep(t, s, i, false); } }, 500);
      return;
    }
    if (rn) {
      e.preventDefault();
      const G = rollGeom(), step = +rn.dataset.step, kk = +rn.dataset.k, x = G.R.notes.find((n) => n.step === step && n.k === kk), first = G.R.first;
      if (!x) return;
      const r = rn.getBoundingClientRect();
      // a note pressed is the note picked (that note alone: a chord's others keep their pitch); a drag then edits the
      // picked notes: up / down their pitch, sideways a move, the right edge LEN, Alt MICRO (those two the whole step's)
      if (!e.shiftKey && !E.isNotePicked(G.R.t, step, x.note)) { E.npickSet([{ t: G.R.t, step, note: x.note }]); rollSel = { step, k: kk }; }
      const multi = !e.shiftKey && E.isNotePicked(G.R.t, step, x.note);
      // the right end (6 px or a quarter of the bar, the larger: the white mark) stretches it; the left end and the
      // body move it (a move never reads as length)
      const mode = e.altKey ? "micro" : e.clientX > r.right - Math.max(6, r.width * 0.25) ? "len" : null;
      drag = { kind: "note", t: G.R.t, step, k: kk, n0: x, x: e.clientX, y: e.clientY, cw: G.cw, rh: G.rh, axis: mode, g: E.gesture(),
        id: e.pointerId, cur: null, readout: null, nmax: G.R.n, multi, shift: e.shiftKey };
      if (multi && mode) { drag.field = mode === "micro" ? SV.MICRO : SV.LEN; drag.bases = E.pickBases(drag.field); }
      const bars = () => main.querySelectorAll(`.rn[data-step="${step}"]`);
      drag.paint = () => {
        const d = drag;
        if (d.cur === null) return;
        // picked notes: every one slides with the hand, a row (semitone) or a step at a time, on the copy's places;
        // the keys light where they would land; red where they may not (released there: back to where they were)
        if (d.multi && d.field === SV.LEN) {                // (every picked note's step, its chord mates with it: one LEN)
          for (const b of main.querySelectorAll(".r10e-rarea .rn")) {
            const st = +b.dataset.step, b0 = d.bases.get(`${d.t}:0:${st}`);
            if (b0 === undefined) continue;
            const v = clamp(b0 + d.cur, 1, 128);
            b.style.width = `calc(100% / var(--n) * ${(v / 8).toFixed(3)})`;
            b.classList.toggle("max", v >= 128);
            if (st === d.step && +b.dataset.k === kk && d.readout) b.dataset.v = d.readout;
          }
          return;
        }
        if (d.multi) {
          const R = E.roll();
          for (const b of main.querySelectorAll(".r10e-rarea .rn")) {
            const st = +b.dataset.step, nt = +b.dataset.note;
            if (!E.isNotePicked(d.t, st, nt)) continue;
            const xx = R.notes.find((n) => n.step === st && n.note === nt);
            if (d.axis === "pitch") b.style.top = `calc(var(--rh) * ${R.top - nt - d.cur})`;
            if (d.axis === "move" && xx) b.style.left = `calc(100% / var(--n) * ${(st + d.cur - R.first + xx.micro / 24).toFixed(3)})`;
            b.classList.toggle("bad", !!d.bad);
            if (st === d.step && nt === x.note && d.readout) b.dataset.v = d.readout;
          }
          for (const k of main.querySelectorAll(".r10e-keys .rk.tgt")) k.classList.remove("tgt");
          if (d.axis === "pitch") {
            const keys = main.querySelectorAll(".r10e-keys .rk");
            for (const n of new Set(E.npickList().map((y) => y.note + d.cur))) keys[R.top - n]?.classList.add("tgt");
          }
          return;
        }
        for (const b of bars()) {
          const me = +b.dataset.k === kk;
          if (d.multi) continue;
          if (d.axis === "pitch" && me) b.style.top = `calc(var(--rh) * ${E.roll().top - d.cur})`;
          if (d.axis === "move") { b.style.left = `calc(100% / var(--n) * ${(d.cur - first + x.micro / 24).toFixed(3)})`; b.classList.toggle("bad", !!d.bad); }
          if (d.axis === "len") b.style.width = `calc(100% / var(--n) * ${(d.cur / 8).toFixed(3)})`;
          if (d.axis === "micro") b.style.left = `calc(100% / var(--n) * ${(step - first + d.cur / 24).toFixed(3)})`;
          if (me && d.readout) b.dataset.v = d.readout;
        }
      };
      drag.move = (ev) => {
        const d = drag, dx = ev.clientX - d.x, dy = ev.clientY - d.y;
        if (!d.axis) { if (Math.max(Math.abs(dx), Math.abs(dy)) < 4) return; d.axis = Math.abs(dy) > Math.abs(dx) ? "pitch" : "move"; }
        let v;
        if (d.multi) {                                      // (picked steps: all of them, by the same amount)
          if (d.field !== undefined) {
            if (!d.told) { d.told = true; const n = E.chordOfPicks(); if (n > 1) E.say(`${d.field === SV.LEN ? "LEN" : "MICRO"} applies to the whole chord (${n} notes).`, "cool"); }
            v = Math.round(dx / (d.field === SV.LEN ? d.cw / 8 : Math.max(4, d.cw / 24)));
            if (v !== d.cur) {                              // (sent as it moves: the copy redraws the bars where they are)
              d.cur = v;
              const b0 = d.bases.get(`${d.t}:0:${d.step}`) ?? 0;
              d.readout = d.field === SV.LEN ? `LEN ${(clamp(b0 + v, 1, 128) / 8).toFixed(2)}${b0 + v >= 128 ? " MAX" : ""}` : `MICRO ${microText(clamp(b0 + v, -MICRO_MAX, MICRO_MAX))}`;
              E.pickField(d.field, d.bases, v, d.g);
            }
          } else if (d.axis === "pitch") {
            v = -Math.round(dy / d.rh);
            if (v !== d.cur) { d.cur = v; const why = v ? E.npickPitchCheck(v) : null; d.bad = !!why; d.readout = noteName(x.note + v); }
          } else {
            v = Math.round(dx / d.cw);
            if (v !== d.cur) { d.cur = v; const why = E.npickMoveCheck(v); d.bad = !!why; const len = E.roll().len; d.readout = `STEP ${((((step + v) % len) + len) % len) + 1}`; }
          }
          d.paint();
          return;
        }
        if (d.axis === "pitch") {
          v = clamp(x.note - Math.round(dy / d.rh), 0, 127);
          if (v !== d.cur) { d.cur = v; d.readout = noteName(v); E.setNote(d.t, step, kk, v, d.g); }
        } else if (d.axis === "move") {
          v = clamp(step + Math.round(dx / d.cw), 0, LEN_MAX - 1);
          if (v !== d.cur) { d.cur = v; const o = E.stepAt(d.t, 0, v); d.bad = v !== step && !!(o && o.on); d.readout = d.bad ? `STEP ${v + 1} PLAYS` : `STEP ${v + 1}`; }
        } else if (d.axis === "len") {
          v = clamp(Math.round(x.len + dx / (d.cw / 8)), 1, 128);
          if (v !== d.cur) { d.cur = v; d.readout = `LEN ${(v / 8).toFixed(2)}${v >= 128 ? " MAX" : ""}`; E.stepField(d.t, 0, step, SV.LEN, v, d.g); }
        } else if (d.axis === "micro") {
          v = clamp(x.micro + Math.round(dx / Math.max(4, d.cw / 24)), -MICRO_MAX, MICRO_MAX);
          if (v !== d.cur) { d.cur = v; d.readout = `MICRO ${microText(v)}`; E.stepField(d.t, 0, step, SV.MICRO, v, d.g); }
        }
        d.paint();
      };
      return;
    }
    if (rv) {
      e.preventDefault();
      const step = +rv.dataset.step, x = E.stepAt(E.sel.t, 0, step), t = E.sel.t;
      drag = { kind: "rvel", step, y: e.clientY, vel: x.st[1], cur: null, g: E.gesture(), id: e.pointerId };
      if ((x.st[9] || []).length > 1) E.say(`VEL applies to the whole chord (${x.st[9].length} notes).`, "cool");
      drag.paint = () => { const b = main.querySelector(`.rv[data-step="${step}"]`); if (b && drag.cur !== null) { b.style.height = `${Math.round((drag.cur / 127) * 100)}%`; b.dataset.v = `VEL ${drag.cur}`; } };
      drag.move = (ev) => {
        const v = clamp(Math.round(drag.vel + (drag.y - ev.clientY) / 0.5), 1, 127);
        if (v !== drag.cur) { drag.cur = v; E.stepField(t, 0, step, SV.VEL, v, drag.g); drag.paint(); }
      };
      return;
    }
    const gh = ra && !rn && ghostAt(e);
    if (gh) { e.preventDefault(); rollSel = null; E.select(gh.t, 0); return; }   // (a ghost note: its track in the roll)
    if (ra) {                                               // (an empty place in the roll: a click adds a note there)
      e.preventDefault();
      drag = { kind: "add", x: e.clientX, y: e.clientY, id: e.pointerId, moved: false };
      drag.move = (ev) => { if (Math.max(Math.abs(ev.clientX - drag.x), Math.abs(ev.clientY - drag.y)) > 4) drag.moved = true; };
      return;
    }
    if (e.altKey && e.target.closest("select[data-ci]")) { e.preventDefault(); return; }   // (Alt-click: its reset, no list)
    if (k && k.dataset.ci !== undefined) {
      const i = +k.dataset.ci;
      if (!liveCell(i)) return;
      const { c } = cells[i];
      e.preventDefault();
      if (k.tabIndex >= 0) k.focus({ preventScroll: true });   // (the arrows then turn it; space stays PLAY)
      drag = { kind: "val", i, y: e.clientY, v0: c.v, v: c.v, moved: false, g: E.gesture(), id: e.pointerId,
        px: k.classList.contains("r10e-fader") ? k.getBoundingClientRect().height : 160 };
      drag.paint = () => { if (drag.moved) showValue(drag.i, drag.v); };
      drag.move = (ev) => {
        const dy = drag.y - ev.clientY;
        if (!drag.moved && Math.abs(dy) < 3) return;
        drag.moved = true;
        ev.preventDefault();
        const { c: cc } = cells[drag.i], span = cc.hi - cc.lo;
        const per = ev.shiftKey ? 0.25 : Math.max(span / drag.px, 0.12);
        const v = clamp(Math.round(drag.v0 + dy * per), cc.lo, cc.hi);
        if (v !== drag.v) { drag.v = v; showValue(drag.i, v); noteOr(drag.i, v, drag.g); }
      };
    }
  });
  function onMove(e) {
    if (!drag || e.pointerId !== drag.id || !drag.move) return;
    drag.move(e);
  }
  function endDrag(e, cancel) {
    if (!drag || (e && e.pointerId !== drag.id)) return;
    const d = drag;
    drag = null;
    if (d.kind === "len") { E.pageHold = 0; if (!d.changed && d.page === E.shownPage()) return; }   // (a click on the bar: no redraw)
    if (d.kind === "val" && !d.moved) return;              // (a click: nothing changed, no redraw: a double-click's
                                                            // second click finds the same element to type into)
    if (d.kind === "pin") { E.punchRelease(d.pin); return; }
    if (d.kind === "sfxsel") {
      for (const q of main.querySelectorAll(".r10e-fxrow .sx")) { q.classList.remove("pk", "bad"); delete q.dataset.v; }
      if (cancel) return;
      const lo = Math.min(d.a, d.b), hi = Math.max(d.a, d.b), L = E.fxLane();
      if (d.bad) { E.say(hi >= L.len ? `Past the FX lane's end: it is ${L.len} steps (the longest track).` : `SPAN ${SFX_SPAN_MAX} MAX: an entry lasts ${SFX_SPAN_MAX} steps at most.`); return; }
      if (d.fxid >= 0) { E.sfxAdd(lo, hi, d.fxid); return; }   // (a punch-in's own row: that one, no picklist)
      const here = E.sfxEntry(lo);
      openPicker(d.cx, d.cy + 10, hi > lo ? `Steps ${lo + 1}-${hi + 1}: a punch-in` : `Step ${lo + 1}: a punch-in${here ? ` (it starts ${here.name}: pick it to change its span)` : ""}`, here ? here.id : -1, (id) => E.sfxAdd(lo, hi, id));
      return;
    }
    if (d.kind === "sfxblk") {
      if (!cancel && !d.moved) { E.sfxClick(d.step, d.atStep); return draw(); }   // (a click: on its first step it goes)
      if (!cancel && d.moved && d.d) {
        const [s0, w] = d.place(d.d);
        if (d.mode === "move") E.sfxMove(d.step, s0); else E.sfxResize(d.step, s0, w);
      }
      return draw();
    }
    if (d.kind === "rect") {
      if (d.box) d.box.remove();
      if (cancel) return draw();
      if (!d.moved) { if (d.one && d.roll) E.npickToggle(d.one.t, d.one.step, d.one.note); else if (d.one && !Number.isNaN(d.one.s)) E.pickToggle(d.one.t, d.one.s, d.one.step); return draw(); }
      const hit = (el) => { const q = el.getBoundingClientRect(); return q.right > d.r.l && q.left < d.r.r && q.bottom > d.r.t && q.top < d.r.b; };
      const list = [];
      if (d.roll) {                                         // (ROLL: the notes it touches, by pitch and time)
        for (const el of main.querySelectorAll(".r10e-rarea .rn")) if (hit(el)) list.push({ t: E.sel.t, step: +el.dataset.step, note: +el.dataset.note });
        E.npickSet(list, true);
        return draw();
      }
      for (const el of main.querySelectorAll(".sfb[data-sfx]")) if (hit(el)) E.sfxPicks.add(+el.dataset.sfx);   // (FX blocks)
      for (const el of main.querySelectorAll(".r10e-lane .st[data-step]")) {
        const lane = el.closest(".r10e-lane"), s = +lane.dataset.s;
        if (!Number.isNaN(s) && hit(el)) list.push({ t: +lane.dataset.t, s, step: +el.dataset.i });
      }
      E.pickSet(list, true);
      return draw();
    }
    if (d.kind === "step") {
      clearTimeout(d.timer);
      if (d.held) {                                         // (the hand let go: so does the hold)
        // a press that only lingered (nothing edited, under a second) is still a click: the step on / off
        const lingered = !(E.hold && E.hold.edits) && Date.now() - d.t0 < 900;
        E.release();
        if (!cancel && lingered && !d.axis) { E.cursor = { t: d.t, s: Math.max(0, d.s), step: d.i }; E.toggle(d.t, d.s, d.i); }
      } else if (!cancel && d.axis === "pmove" && d.cur) E.pickMove(d.cur);
      else if (!cancel && !d.axis && !d.alt) {
        if (d.shift) {                                      // Shift-click: held until Esc or a click elsewhere
          if (d.picked && E.picks.size > 1) E.holdPicks();
          else if (E.hold && E.hold.sticky && E.hold.t === d.t && E.hold.s === Math.max(0, d.s) && E.hold.step === d.i) E.release();
          else if (d.on) E.holdStep(d.t, d.s, d.i, true);
          else E.say(`Step ${d.i + 1} is off: hold a step that plays.`);
        } else {
          // a double-click is one click: its second press, on the step just turned, changes nothing
          const now = Date.now(), dbl = lastTog && lastTog.k === `${d.t}:${d.s}:${d.i}` && now - lastTog.at < 400;
          lastTog = dbl ? null : { k: `${d.t}:${d.s}:${d.i}`, at: now };
          E.cursor = { t: d.t, s: Math.max(0, d.s), step: d.i };
          if (!dbl) E.toggle(d.t, d.s, d.i);
        }
      }
    } else if (d.kind === "note" && !cancel) {
      if (d.multi && d.axis && d.field === undefined) { if (d.cur) (d.axis === "pitch" ? E.npickPitch(d.cur) : E.npickMove(d.cur)); return draw(); }
      if (!d.axis) {
        E.cursor = { t: d.t, s: 0, step: d.step };
        if (d.shift) {
          const n = E.notesAt(d.t, d.step).length;
          if (n > 1) E.say(`Locks apply to the whole chord (${n} notes).`, "cool");
          if (E.picks.size > 1 && E.isPicked(d.t, 0, d.step)) E.holdPicks();
          else if (E.hold && E.hold.sticky && E.hold.t === d.t && E.hold.step === d.step) E.release();
          else E.holdStep(d.t, 0, d.step, true);
        } else { rollSel = { step: d.step, k: d.k }; E.npickSet([{ t: d.t, step: d.step, note: d.n0.note }]); }
        return draw();
      }
      if (d.axis === "move" && d.cur !== null && d.cur !== d.step) {
        if (rollSel && rollSel.step === d.step) rollSel = { step: d.cur, k: rollSel.k };
        E.rollMove(d.step, d.cur);
      }
    } else if (d.kind === "add" && !cancel && !d.moved) {
      const G = rollGeom();
      const j = Math.floor((d.x - G.r.left) / G.cw), step = G.R.first + j, row = Math.floor((d.y - G.r.top) / G.rh);
      if (j >= 0 && j < G.R.n && row >= 0 && row < G.R.rows) { rollSel = null; E.cursor = { t: G.R.t, s: 0, step }; E.rollAdd(step, G.R.top - row); }
    }
    draw();
  }
  addEventListener("pointermove", onMove);
  // what the pointer is over: the step or note Delete / Backspace turns off when nothing is picked (outlined on hover)
  root.addEventListener("pointermove", (e) => {
    if (!E || drag) return;
    const st = e.target.closest(".st[data-step]"), rn = e.target.closest(".rn"), fb = e.target.closest(".sfb[data-sfx]");
    if (fb) { E.hover = { sfx: +fb.dataset.sfx }; return; }
    if (st) { const lane = st.closest(".r10e-lane"), s = +lane.dataset.s; E.hover = Number.isNaN(s) ? null : { t: +lane.dataset.t, s, step: +st.dataset.i }; }
    else if (rn) E.hover = { t: E.sel.t, s: 0, step: +rn.dataset.step, note: +rn.dataset.note };
    else E.hover = null;
  });
  root.addEventListener("pointerleave", () => { if (E) E.hover = null; });
  // the ghost note under a pointer event, if any (the ghosts take no events themselves: found by place)
  function ghostAt(e) {
    if (!ghosts.length || E.view !== "roll") return null;
    const G = rollGeom(), col = (e.clientX - G.r.left) / G.cw, note = G.R.top - Math.floor((e.clientY - G.r.top) / G.rh);
    return ghosts.find((x) => x.note === note && col >= x.x && col < x.x + Math.max(0.5, x.w)) || null;
  }
  // a ghost note under the pointer: its track and pitch in the roll's readout (a click edits that track)
  root.addEventListener("pointermove", (e) => {
    const out = E && !drag && E.view === "roll" && main.querySelector("[data-r=ghostread]"), ra = out && e.target.closest(".r10e-rarea");
    if (!out) return;
    let txt = "";
    if (ra && ghosts.length) {
      const g = ghostAt(e);
      if (g) txt = `${g.name} · ${noteName(g.note)} — click to edit ${g.name}`;
    }
    if (out.textContent !== txt) out.textContent = txt;
  });
  const onUp = (e) => endDrag(e, false), onCancel = (e) => endDrag(e, true);
  addEventListener("pointerup", onUp);
  addEventListener("pointercancel", onCancel);
  // the roll: the wheel scrolls the pitches (Shift + wheel: the steps, the box's own scroll)
  root.addEventListener("wheel", (e) => {
    if (!E || e.shiftKey || !e.target.closest(".r10e-rarea, .r10e-keys")) return;
    e.preventDefault();
    E.rollScroll(e.deltaY > 0 ? -3 : 3);
  }, { passive: false });
  // a melodic track's name double-clicked in the grid: its ROLL
  root.addEventListener("dblclick", (e) => {
    if (!E) return;
    const rn = e.target.closest(".rn");
    if (rn) { e.preventDefault(); rollSel = null; E.rollDelete(+rn.dataset.step, +rn.dataset.k); return; }
    const sel = e.target.closest(".r10e-lane [data-sel]");
    if (sel && E.view === "grid") { const t = +sel.dataset.sel.split(":")[0]; if (!E.tracks()[t].kit) E.setView("roll"); }
  });

  // ---- the right-click menu: the locks of a step, a track or a sound, a parameter; a step off. The browser's own
  // menu stays everywhere else
  let menu = null;
  function closeMenu() { if (menu) { menu.remove(); menu = null; } }
  function openMenu(x, y, items) {
    closeMenu();
    menu = document.createElement("div");
    menu.className = "r10e-menu";
    menu.setAttribute("role", "menu");
    menu.innerHTML = items.map((it, k) => `<button type="button" role="menuitem" data-mi="${k}"${it.off ? " disabled" : ""}>${esc(it.label)}</button>`).join("");
    root.append(menu);
    const r = menu.getBoundingClientRect();
    menu.style.left = `${Math.max(4, Math.min(x, innerWidth - r.width - 4))}px`;
    menu.style.top = `${Math.max(4, Math.min(y, innerHeight - r.height - 4))}px`;
    menu.addEventListener("click", (ev) => {
      ev.stopPropagation();
      const b = ev.target.closest("[data-mi]");
      if (!b || b.disabled) return;
      const it = items[+b.dataset.mi];
      closeMenu();
      it.run();
    });
    menu.addEventListener("keydown", (ev) => {
      ev.stopPropagation();
      const bs = [...menu.querySelectorAll("button:not([disabled])")], i = bs.indexOf(document.activeElement);
      if (ev.key === "Escape" || ev.key === "Tab") { ev.preventDefault(); closeMenu(); }
      else if (ev.key === "ArrowDown" || ev.key === "ArrowUp") { ev.preventDefault(); if (bs.length) bs[(i + (ev.key === "ArrowDown" ? 1 : bs.length - 1)) % bs.length].focus(); }
    });
    menu.tabIndex = -1;
    (menu.querySelector("button:not([disabled])") || menu).focus();
  }
  document.addEventListener("pointerdown", (ev) => { if (menu && !menu.contains(ev.target)) closeMenu(); }, true);
  addEventListener("wheel", (ev) => { if (menu && !menu.contains(ev.target)) closeMenu(); }, { capture: true, passive: true });   // (a scroll closes it)
  const kitS = (t, s) => (E.tracks()[t].kit ? Math.max(0, s) : -1);
  const counted = (label, n) => (n ? `${label} (${n})` : label);
  function stepItems(t, s, i) {
    const n = E.lockCount(t, kitS(t, s), i), x = E.stepAt(t, s, i);
    return [{ label: counted("Clear locks on this step", n), off: !n, run: () => E.clearLocks(t, kitS(t, s), i) },
      { label: "Delete step", off: !(x && x.on), run: () => { if (E.hold && E.hold.t === t && E.hold.step === i) E.release(); E.toggle(t, s, i); } }];
  }
  // the picked steps (more than one, the click on one of them): their locks off, all of them off
  function pickItems() {
    const n = E.pickLockCount(), k = E.picks.size;
    return [{ label: counted(`Clear locks on ${k} steps`, n), off: !n, run: () => E.pickClearLocks() },
      { label: `Delete ${k} steps`, run: () => E.pickDelete() }];
  }
  // the grouped picklist of the 32 punch-ins (PAGE 1, PAGE 2 as the FM-1's keys have them; each its family's colour):
  // a click picks, the arrows walk it, Esc closes it
  function openPicker(x, y, title, cur, pick) {
    const T = E.punchTable();
    closeMenu();
    menu = document.createElement("div");
    menu.className = "r10e-menu r10e-picker";
    menu.setAttribute("role", "menu");
    menu.setAttribute("aria-label", title);
    menu.innerHTML = `<div class="r10e-pkt">${esc(title)}</div>` + [0, 1].map((p) => `<div class="r10e-pkg" role="group" aria-label="Page ${p + 1}"><span class="lab">Page ${p + 1}</span><div class="r10e-pkgrid">${T.list.slice(p * 16, p * 16 + 16).map((q) =>
      `<button type="button" role="menuitem" data-pk="${q.id}" class="r10e-pkb${q.id === cur ? " on" : ""}" style="--fc:${E.punchColour(q.id)}" title="${esc(q.name)} (${FAMILY[FXP_FAMILY[q.id]].name})">${esc(q.name)}</button>`).join("")}</div></div>`).join("");
    root.append(menu);
    const r = menu.getBoundingClientRect();
    menu.style.left = `${Math.max(4, Math.min(x, innerWidth - r.width - 4))}px`;
    menu.style.top = `${Math.max(4, Math.min(y, innerHeight - r.height - 4))}px`;
    menu.addEventListener("click", (ev) => { ev.stopPropagation(); const b = ev.target.closest("[data-pk]"); if (!b) return; closeMenu(); pick(+b.dataset.pk); });
    menu.addEventListener("keydown", (ev) => {
      const bs = [...menu.querySelectorAll("[data-pk]")], i = bs.indexOf(document.activeElement);
      const dd = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -4, ArrowDown: 4 }[ev.key];
      ev.stopPropagation();
      if (ev.key === "Escape" || ev.key === "Tab") { ev.preventDefault(); closeMenu(); }
      else if (dd && i >= 0) { ev.preventDefault(); bs[(i + dd + bs.length) % bs.length].focus(); }
    });
    (menu.querySelector(".r10e-pkb.on") || menu.querySelector("[data-pk]")).focus();
  }
  let menuAt = { x: 0, y: 0 };
  function menuFor(el) {
    const fb = el.closest(".sfb[data-sfx]");
    if (fb) {                                                // (the FX lane's block: another punch-in, or off)
      const step = +fb.dataset.sfx, x = E.sfxEntry(step), at = { ...menuAt };
      if (!x) return null;
      if (E.sfxPicks.size > 1 && E.sfxPicks.has(step)) return [{ label: `Delete ${E.sfxPicks.size} step FX`, run: () => E.sfxDeletePicks() }];
      E.sfxPick(step);
      return [{ label: "Change punch-in...", run: () => openPicker(at.x, at.y, `Step ${step + 1}: ${x.name} to`, x.id, (id) => E.sfxType(step, id)) },
        { label: `Delete ${x.name}`, run: () => E.sfxDelete(step) }];
    }
    const st = el.closest(".st[data-step]"), rn = el.closest(".rn");
    if (E.picks.size > 1) {
      if (st) { const lane = st.closest(".r10e-lane"); if (E.isPicked(+lane.dataset.t, +lane.dataset.s, +st.dataset.i)) return pickItems(); }
      if (rn && E.isPicked(E.sel.t, 0, +rn.dataset.step) && !E.npicks.size) return pickItems();
    }
    if (rn && E.npicks.size && E.isNotePicked(E.sel.t, +rn.dataset.step, +rn.dataset.note)) {
      const n = E.pickLockCount(), k = E.npicks.size;
      return [{ label: counted(`Clear locks on ${E.picks.size} step${E.picks.size > 1 ? "s" : ""}`, n), off: !n, run: () => E.pickClearLocks() },
        { label: `Delete ${k} note${k > 1 ? "s" : ""}`, run: () => E.npickDelete() }];
    }
    if (st) { const lane = st.closest(".r10e-lane"), s = +lane.dataset.s; return Number.isNaN(s) ? null : stepItems(+lane.dataset.t, s, +st.dataset.i); }
    if (rn) return stepItems(E.sel.t, 0, +rn.dataset.step);
    const ci = el.closest("[data-ci]");
    if (ci && cells[+ci.dataset.ci]) {
      const { c, at } = cells[+ci.dataset.ci];
      if (c.note !== undefined) return null;
      const reset = { label: "Reset to default", off: c.def === undefined || c.v === c.def || !liveCell(+ci.dataset.ci), run: () => E.resetCell(c, at) };
      if (c.k !== NV.PARAM) return [reset];
      const pid = c.mixer ? c.pid : c.id, t = at ? at.t : E.sel.t, s = at ? at.s : E.sel.s;
      if (E.hold && !at) return [{ label: "Remove lock", off: !c.locked, run: () => E.resetCell(c) }];
      if (c.nolock) return [reset];
      const n = E.lockCount(t, kitS(t, s), -1, pid);
      return [reset, { label: counted("Clear this parameter's locks on all steps", n), off: !n, run: () => E.clearLocks(t, kitS(t, s), -1, pid) }];
    }
    const head = el.closest(".r10e-lh, .r10e-shead, .r10e-dstrip, .r10e-tl, .r10e-strip");
    const sb = head && head.querySelector("[data-sel]");
    if (!sb) return null;
    const [t, s0] = sb.dataset.sel.split(":").map(Number), tr = E.tracks()[t];
    const sound = tr.kit && (head.closest(".r10e-lane.snd") || head.classList.contains("r10e-dstrip")) ? s0 : -1;
    const n = E.lockCount(t, sound), label = !tr.kit ? "Clear all locks on this track" : sound < 0 ? "Clear all locks on this kit" : `Clear all locks on ${tr.sounds[sound].name}`;
    return [{ label: counted(label, n), off: !n, run: () => E.clearLocks(t, sound) },
      { label: E.scopeAll() ? "Halve all tracks (SCOPE ALL)" : "Halve track", off: E.grid().tracks[t].len <= 1, run: () => E.halve(t) },
      { label: E.scopeAll() ? "Double all tracks (SCOPE ALL)" : "Double track", off: E.grid().tracks[t].len > 32, run: () => E.double(t) }];
  }
  root.addEventListener("contextmenu", (e) => {
    if (!E || E.status !== "ready" || e.target.closest(".r10e-menu")) return;
    menuAt = { x: e.clientX, y: e.clientY };
    const items = menuFor(e.target);
    if (!items) { if (e.target.closest(".st[data-step], .rn")) e.preventDefault(); return; }
    e.preventDefault();
    openMenu(e.clientX, e.clientY, items);
  });

  // a double-click on a number (its value, its knob or fader, its label) types it; an Alt-click (or the right-click
  // menu's Reset to default) puts it back to its default, or takes a held step's lock off. A single click types nothing
  const valueEl = (el) => { const r = el.closest("[data-reset],.r10e-v[data-type]"); return r && r.dataset.ci !== undefined && !r.closest(".r10e-menu") ? r : null; };
  root.addEventListener("click", (e) => {
    const r = e.altKey && valueEl(e.target);
    if (!r || !E || !liveCell(+r.dataset.ci)) return;
    e.preventDefault();
    const { c, at } = cells[+r.dataset.ci];
    if (c.note === undefined) E.resetCell(c, at);
  });
  root.addEventListener("dblclick", (e) => {
    const lb = e.target.closest("[data-lenbar]");          // (LEN's bar: its LEN typed, as the row's box)
    if (lb && E) {
      e.preventDefault();
      const t = +lb.dataset.lenbar, i = cells.findIndex((x) => x.at && x.at.t === t && x.c.k === NV.TRACK && x.c.id === 0);
      const span = i >= 0 && root.querySelector(`.r10e-v[data-type][data-ci="${i}"]`);
      if (span) typeIn(span);
      return;
    }
    const r = valueEl(e.target);
    if (!r || !E || e.altKey || !liveCell(+r.dataset.ci)) return;
    e.preventDefault();
    const span = root.querySelector(`.r10e-v[data-type][data-ci="${r.dataset.ci}"]`);
    if (span) typeIn(span);
  });
  function typeIn(span) {
    const i = +span.dataset.ci, { c, at } = cells[i];
    const inp = document.createElement("input");
    inp.className = "r10e-in"; inp.value = c.text;
    inp.style.width = `${Math.max(30, span.offsetWidth)}px`;   // (as wide as the value it stands in for: nothing moves) inp.setAttribute("aria-label", `${c.label}: type a value`);
    inp.spellcheck = false;
    span.replaceWith(inp);
    inp.focus(); inp.select();
    typingOn++;
    let done = false;
    const finish = (commit) => {
      if (done) return;
      done = true;
      typingOn = Math.max(0, typingOn - 1);
      if (commit && inp.value.trim() && inp.value.trim() !== c.text) {
        if (c.note !== undefined) { const nv = E.valueOf({ ...c, k: NV.PARAM, id: 92 }, inp.value, { t: at.t, s: 0 }); if (nv !== null) E.setNote(at.t, at.step, c.note, nv, E.gesture()); }
        else E.typeCell(c, inp.value, at);
      }
      draw();
    };
    inp.addEventListener("keydown", (e) => {
      e.stopPropagation();
      if (e.key === "Enter") { e.preventDefault(); finish(true); }
      else if (e.key === "Escape") { e.preventDefault(); finish(false); }
    });
    inp.addEventListener("blur", () => finish(true));
  }

  // ---------------------------------------------------------------- the keyboard
  // PUNCH's keys: the pads on the PANEL's piano rows (Q..I pads 1-8, Z.., pads 9-16; Shift: page 2)
  const PAD_KEYS = ["KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyZ", "KeyX", "KeyC", "KeyV", "KeyB", "KeyN", "KeyM", "Comma"];
  function onKey(e) {
    if (!E || typing(e.target)) return;
    if (menu) { if (e.code === "Escape") { e.preventDefault(); closeMenu(); } return; }   // (Esc closes any menu)
    // the views on Alt + G R P X T F D everywhere (in PANEL and PUNCH the plain letters are the keys')
    if (e.altKey && !e.metaKey && !e.ctrlKey && VIEW_KEYS_ALT[e.code]) { e.preventDefault(); E.setView(VIEW_KEYS_ALT[e.code]); return; }
    if (E.view === "panel") return;
    if (E.view === "punch" && !e.metaKey && !e.ctrlKey && !e.altKey && PAD_KEYS.includes(e.code)) {
      e.preventDefault();
      if (!e.repeat && !keyPins.has(e.code)) { const id = PAD_KEYS.indexOf(e.code) + (e.shiftKey ? 16 : 0); keyPins.set(e.code, id); E.punchPress(id); }
      return;
    }
    if (e.code === "Space" && !e.metaKey && !e.ctrlKey && !e.altKey) {   // (space is PLAY / STOP, whatever has the focus)
      e.preventDefault();
      if (!e.repeat && E.status === "ready") E.play();
      return;
    }
    if (E.confirm) { if (E.key(e)) e.preventDefault(); return; }   // (a question in the notice bar: Enter or Esc)
    const k = e.target.closest?.("[role=slider][data-ci]");
    if (k && root.contains(k) && !e.altKey) {                 // (a focused knob or fader: the arrows turn it)
      const d = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[e.code];
      if (d && liveCell(+k.dataset.ci)) { e.preventDefault(); const { c } = cells[+k.dataset.ci]; edit(+k.dataset.ci, c.v + d, E.gesture()); return; }
      if (e.code === "Delete" || e.code === "Backspace") { e.preventDefault(); const { c, at } = cells[+k.dataset.ci]; E.resetCell(c, at); return; }
    }
    const pad = e.target.closest?.("[data-pin]");          // (a focused punch-in pad: Enter held plays it)
    if (pad && e.code === "Enter") { e.preventDefault(); if (!e.repeat && !keyPins.has(e.code)) { keyPins.set(e.code, +pad.dataset.pin); E.punchPress(+pad.dataset.pin); } return; }
    if (e.code === "Enter" && e.target.closest?.("button, a, select")) return;   // (a focused control: Enter, never space)
    if (e.code === "Escape" && document.querySelector(".r10e-in")) return;
    if (E.key(e)) e.preventDefault();
  }
  addEventListener("keydown", onKey);
  const keyPins = new Map();                                 // (the keys holding a punch-in pad: their release lets it go)
  function onKeyUp(e) {
    if (e.code === "Space" && e.target instanceof Node && root.contains(e.target) && e.target.closest?.("button, select")) e.preventDefault();   // (no click on keyup)
    const id = keyPins.get(e.code); if (id === undefined) return; keyPins.delete(e.code); e.preventDefault(); if (E) E.punchRelease(id); }
  addEventListener("keyup", onKeyUp);
  // the window losing the hand (another app, a tab): what is held (not latched) is let go
  function onBlur() { keyPins.clear(); if (E && !E.latch && E.held.size) E.punchStop(); }
  addEventListener("blur", onBlur);

  // the pads keep no focus after a click: the space bar stays PLAY
  root.addEventListener("pointerup", (e) => { const p = e.target.closest(".r10e-bar .pad, .r10e-tabs .pad"); if (p) setTimeout(() => p.blur(), 0); });

  draw();
  link();

  return {
    get editor() { return E; },
    unmount() {
      removeEventListener("keydown", onKey);
      removeEventListener("keyup", onKeyUp);
      removeEventListener("blur", onBlur);
      removeEventListener("pointermove", onMove);
      removeEventListener("pointerup", onUp);
      removeEventListener("pointercancel", onCancel);
      closeMenu();
      offChange();
      unmountPanel();
      if (E) E.close();
      if (session) session.close(true);
      root.remove();
    },
  };
}
export { mountEditor as mountRemote };
