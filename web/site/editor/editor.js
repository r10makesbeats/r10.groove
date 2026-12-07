// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The REMOTE pad (firmware 0.5.0): a DAW-style editor of the pattern the FM-1 plays, drawn in the firmware's own
// CANDY-32 look, and the FM-1's panel (remote/remote.js, the screen mirror) as its PANEL view. What it does is
// core.js's; this file draws it and turns the pointer and the keyboard into its calls (docs/REMOTE.md § The editor
// UI).
//   import { mountEditor } from "./editor/editor.js";
//   const pad = mountEditor(el, { device });       // pad.unmount()
// Views: GRID (every track's steps, the selected track's pages docked below), PAGES (the track's pages at once),
// MIXER (12 strips, the two returns, the master), PATTERNS (the 64 patterns, the chain, the song's settings), PANEL.
// Firmware without the editor (older than 0.5.0, or another layout): one line says to UPDATE, the PANEL shows.
import { loadModel, NV, SV } from "./model.js";
import { createSession } from "./session.js";
import { createEditor, C, PAGE_COLOUR, trackColour, noteName, meterOf, VIEWS } from "./core.js";

const VIEW_NAMES = { grid: ["Grid", "G"], pages: ["Pages", "P"], mixer: ["Mixer", "X"], patterns: ["Patterns", "T"], panel: ["Panel", "D"] };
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
      <div class="ledpad"><span class="led"></span><button type="button" class="pad" data-act="undo" data-tip="Take back the last edit on the FM-1 (Cmd or Ctrl + Z).">Undo</button></div>
      <div class="lcd r10e-stat"><span data-r="sync" class="r10e-sync"></span><span data-r="cpu" class="r10e-cpu"></span></div>
    </div>
    <div class="lcd one r10e-msg" role="status" aria-live="polite"><span data-r="msg"></span></div>
    <nav class="r10e-tabs" aria-label="Editor views">${VIEWS.map((v) => `<button type="button" class="pad" data-view="${v}" aria-pressed="false" data-tip="${{ grid: "Every track's steps, the selected track's sound below.", pages: "Every page of the selected track at once.", mixer: "Levels, pans, sends, mutes and solos; the returns and the master.", patterns: "The 64 patterns, the chain and the song's settings.", panel: "The FM-1's own screen and panel, to play by hand." }[v]}">${VIEW_NAMES[v][0]} <kbd>${VIEW_NAMES[v][1]}</kbd></button>`).join("")}</nav>
    <div class="r10e-body">
      <aside class="plate r10e-list" aria-label="Tracks"></aside>
      <div class="r10e-main"></div>
    </div>`;
  el.append(root);
  const $ = (s) => root.querySelector(s);
  const main = $(".r10e-main"), list = $(".r10e-list"), msg = $("[data-r=msg]");

  let model = null, session = null, E = null, panel = null, failed = false, linking = null;
  let gestureOn = 0, deferred = false;                     // (no redraw under a hand: the element would go)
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
        E = createEditor({ session });
        E.on("render", (what) => (what === "follow" ? drawFollow() : what === "notice" ? say() : draw()));
      }
      if (!isGroove()) { draw(); return; }
      draw();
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
    if (E.notice) return [E.notice.text, "hot"];
    if (E.status === "syncing") return ["Reading the FM-1...", ""];
    if (E.hold) return [`Step ${E.hold.step + 1} held: a knob now sets this step's lock. Double-click a lock to take it off. Esc lets go.`, "cool"];
    return ["", ""];
  }
  function say() {
    const [t, cls] = line();
    const box = msg.parentElement;
    if (t === null) msg.innerHTML = `This editor needs r10.groove 0.5.0 — <a href="#update" class="r10e-upd">UPDATE</a>`;
    else msg.textContent = t || " ";
    box.className = "lcd one r10e-msg" + (cls ? " " + cls : "") + (t === "" ? " quiet" : "");
  }

  // ---------------------------------------------------------------- drawing
  let copyOk = false, scrolled = false;                                       // (a copy of the FM-1 to show: kept while it catches up)
  function draw() {
    if (gestureOn) { deferred = true; return; }
    deferred = false;
    say();
    const view = E ? E.view : "grid";
    root.dataset.shown = view;
    if (E && E.status === "ready") copyOk = true;
    else if (!E || E.status !== "syncing") copyOk = false;
    root.querySelectorAll("[data-view]").forEach((b) => {
      const on = b.dataset.view === view, off = b.dataset.view !== "panel" && !(E && (E.status === "ready" || copyOk));
      b.classList.toggle("on", on); b.setAttribute("aria-pressed", String(on)); b.disabled = off;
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
    list.hidden = view === "mixer" || view === "grid";
    if (!list.hidden) list.innerHTML = trackList();
    main.innerHTML = view === "grid" ? gridView() : view === "pages" ? pagesView() : view === "mixer" ? mixerView() : patternsView();
    drawBar();
    drawFollow();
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
    if (!copyOk || gestureOn) return;
    // the playheads
    for (const x of main.querySelectorAll(".ph")) x.classList.remove("ph");
    if (ed && playing) ed.steps.forEach((s, t) => { if (s >= 0) for (const x of main.querySelectorAll(`.r10e-lane[data-t="${t}"] .st[data-i="${s}"], .r10e-steps .sn[data-t="${t}"][data-i="${s}"]`)) x.classList.add("ph"); });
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
  // one control per value: a knob (drag, − / +, a click on the value types it, a double-click resets), a row of pads
  // (3 choices or fewer), a picklist (more, grouped)
  function addCell(c, at) { cells.push({ c, at }); return cells.length - 1; }
  function cellHtml(c, colour, at = null) {
    const i = addCell(c, at), live = at ? !!c.used : E.cellLive(c);
    const cls = `r10e-cell${live ? "" : " off"}${c.locked ? " locked" : ""}`;
    const lab = `<span class="lab" data-ci="${i}" data-reset="1">${esc(c.label)}</span>`;
    if (c.list && c.list.length <= 3)
      return `<div class="${cls} seg" style="--pc:${colour}">${lab}<div class="r10e-seg" role="radiogroup" aria-label="${esc(c.label)}">${c.list.map(([v, t]) =>
        `<button type="button" role="radio" class="pad${v === c.v ? " on" : ""}" aria-checked="${v === c.v}" data-ci="${i}" data-set="${v}"${live ? "" : " disabled"}>${esc(t)}</button>`).join("")}</div></div>`;
    if (c.list) return `<div class="${cls} list" style="--pc:${colour}">${lab}<label class="pick"><select data-ci="${i}" aria-label="${esc(c.label)}"${live ? "" : " disabled"}>${options(c)}</select></label></div>`;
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
  function numCtl(c, _x, i = addCell(c, null), live = !!c.used) {
    return `<div class="r10e-num"><button type="button" class="r10e-nb" data-ci="${i}" data-step="-1" aria-label="${esc(c.label)} down"${live ? "" : " disabled"}>−</button><span class="r10e-v" data-ci="${i}" data-drag="1" data-type="1" tabindex="${live ? 0 : -1}" title="Click to type, drag up or down, double-click for the default">${esc(c.text)}</span><button type="button" class="r10e-nb" data-ci="${i}" data-step="1" aria-label="${esc(c.label)} up"${live ? "" : " disabled"}>+</button></div>`;
  }
  // a value shown while the hand moves it (the copy's text when the kind has one)
  function showValue(i, v) {
    const { c, at } = cells[i], tgt = at || { t: E.sel.t, s: E.sel.s };
    const text = (c.list && (c.list.find((x) => x[0] === v) || [])[1]) || model.text(c.mixer ? NV.PARAM : c.k, c.mixer ? c.pid : c.id, tgt.t, tgt.s, v) || String(v);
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
  function gridView() {
    const g = E.grid(), trs = E.tracks(), lanes = E.lanes();
    const n = Math.max(16, ...g.tracks.map((x) => x.len));
    const beat = Math.max(1, Math.round(g.bar / Math.max(1, g.beats)));
    const sig = E.sig();
    let h = `<div class="plate r10e-ghead"><span class="r10e-pname">${esc(g.name)}</span>`;
    if (sig.beats) h += `<div class="r10e-tr"><span class="lab">Beats</span>${numCtl(sig.beats, null)}</div>`;
    if (sig.unit) h += `<div class="r10e-tr"><span class="lab">Unit</span>${segOnly(sig.unit, C.LEMON)}</div>`;
    h += `<span class="lcd r10e-locks${g.nlock >= g.locksMax ? " hot" : ""}">LOCKS ${g.nlock}/${g.locksMax}</span>`;
    if (!g.fits) h += `<span class="lcd r10e-locks hot">MEMORY FULL ahead</span>`;
    h += `</div><div class="plate r10e-gridbox"><div class="r10e-grid" style="--n:${n}">`;
    h += `<div class="r10e-lane r10e-steps"><div class="r10e-lh"></div><div class="r10e-row">${Array.from({ length: n }, (_, i) => `<span class="sn${i % beat === 0 ? " beat" : ""}">${i % beat === 0 ? i + 1 : ""}</span>`).join("")}</div></div>`;
    let lastT = -1;
    for (const L of lanes) {
      const { t, s, ln, tr, info } = L;
      const kitHead = info.kit && t !== lastT;
      lastT = t;
      if (kitHead) {
        const open = !E.closed.has(t), isSel = E.sel.t === t;
        h += `<div class="r10e-lane kithead${isSel ? " sel" : ""}" data-t="${t}"><div class="r10e-lh"><button type="button" class="r10e-open" data-open="${t}" aria-expanded="${open}" aria-label="${open ? "Close" : "Open"} the kit's sounds">${open ? "▾" : "▸"}</button><button type="button" class="r10e-tsel" data-sel="${t}:${Math.max(0, E.sel.t === t ? E.sel.s : 0)}"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span><span class="r10e-tn">${esc(info.name)}</span></button><span class="r10e-meta">${tr.len} · ${esc(tr.speed)}</span>${msBtns(t, -1, `track ${t + 1}`)}</div>`;
        h += open ? `<div class="r10e-row empty"></div></div>` : `<div class="r10e-row">${summary(tr, n, beat)}</div></div>`;
        if (!open) continue;
      }
      if (L.summary) continue;
      const isSel = E.sel.t === t && (!info.kit || E.sel.s === s);
      const name = info.kit ? info.sounds[s].name : info.name;
      h += `<div class="r10e-lane${isSel ? " sel" : ""}${info.kit ? " snd" : ""}" data-t="${t}" data-s="${s}" style="--tc:${trackColour(t)}"><div class="r10e-lh">`;
      if (info.kit) h += `<button type="button" class="r10e-tsel snd" data-sel="${t}:${s}"><span class="r10e-tn">${esc(name)}</span></button>${msBtns(t, s, name)}`;
      else h += `<button type="button" class="r10e-tsel" data-sel="${t}:0"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span><span class="r10e-tn">${esc(name)}</span></button><span class="r10e-meta" title="LEN ${tr.len}, SPEED ${esc(tr.speed)}">${tr.len} · ${esc(tr.speed)}</span>${msBtns(t, -1, `track ${t + 1}`)}`;
      h += `</div><div class="r10e-row">${laneSteps(t, s, ln, tr, n, beat, !info.kit)}</div></div>`;
    }
    h += `</div></div>`;
    return h + dock();
  }
  function segOnly(c, colour) {
    const i = addCell(c, null);
    return `<div class="r10e-seg" role="radiogroup" aria-label="${esc(c.label)}" style="--pc:${colour}">${c.list.map(([v, t]) => `<button type="button" role="radio" class="pad${v === c.v ? " on" : ""}" aria-checked="${v === c.v}" data-ci="${i}" data-set="${v}">${esc(t)}</button>`).join("")}</div>`;
  }
  function summary(tr, n, beat) {
    let h = "";
    for (let i = 0; i < n; i++) {
      const on = tr.lanes.filter((l) => l.trig[i] === "1").length;
      h += `<span class="st sum${i % beat === 0 ? " beat" : ""}${i >= tr.len ? " out" : ""}" data-i="${i}">${on ? `<b style="height:${Math.min(100, 30 + on * 14)}%"></b>` : ""}</span>`;
    }
    return h;
  }
  function laneSteps(t, s, ln, tr, n, beat, melodic) {
    let h = "", bars = "";
    const held = E.hold && E.hold.t === t && E.hold.s === Math.max(0, s) ? E.hold.step : -1;
    const cur = E.cursor.t === t && E.cursor.s === Math.max(0, s) ? E.cursor.step : -1;
    for (let i = 0; i < n; i++) {
      const st = ln.steps[i], on = ln.trig[i] === "1", out = i >= tr.len;
      const notes = melodic && st[9] ? st[9] : null;
      let inner = "";
      if (on) {
        inner = `<b style="height:${Math.round((st[1] / 127) * 100)}%"></b>`;
        if (notes && notes.length) inner += `<em>${noteName(notes[0])}${notes.length > 1 ? `<small>+${notes.length - 1}</small>` : ""}</em>`;
        if (st[0] & 2) inner += `<u class="acc" aria-hidden="true"></u>`;
        if (melodic && st[2] !== 8) bars += `<span class="len" style="left:calc(var(--sw) * ${i});width:calc(var(--sw) * ${(st[2] / 8).toFixed(3)})"></span>`;
      }
      if (st[8]) inner += `<i class="lk" aria-hidden="true"></i>`;
      const tip = on ? `Step ${i + 1}: VEL ${st[1]}${notes && notes.length ? `, ${notes.map(noteName).join(" ")}` : ""}${st[8] ? `, ${st[8]} lock${st[8] > 1 ? "s" : ""}` : ""}${st[4] < 100 ? `, PROB ${st[4]}%` : ""}` : `Step ${i + 1}`;
      h += `<span class="st${on ? " on" : ""}${i % beat === 0 ? " beat" : ""}${out ? " out" : ""}${held === i ? " held" : ""}${cur === i ? " cur" : ""}" data-i="${i}" data-step="1" title="${tip}">${inner}</span>`;
    }
    return h + bars;
  }

  // ---- the dock: the selected track's pages, one at a time (all at once in PAGES)
  function dock() {
    const pages = E.trackPages(), steps = E.stepBanks();
    if (!pages.find((p) => p.name === E.dockPage)) E.dockPage = pages[0] ? pages[0].name : "SOUND";
    const tr = E.tracks()[E.sel.t];
    const who = tr.kit ? `${E.sel.t + 1} ${tr.name} · ${tr.sounds[E.sel.s].name}` : `${E.sel.t + 1} ${tr.name}`;
    let h = `<div class="plate r10e-dock"><div class="r10e-dtabs" role="tablist"><span class="r10e-who"><span class="r10e-chip" style="--tc:${trackColour(E.sel.t)}">${E.sel.t + 1}</span>${esc(who.slice(String(E.sel.t + 1).length + 1))}</span>`;
    h += pages.map((p) => `<button type="button" role="tab" class="r10e-pt${p.name === E.dockPage ? " on" : ""}" aria-selected="${p.name === E.dockPage}" data-dock="${p.name}" style="--pc:${p.colour}">${p.name}</button>`).join("");
    h += `</div><div class="r10e-dbody">`;
    if (steps) h += stepPanel(steps);
    const p = pages.find((x) => x.name === E.dockPage);
    if (p) h += p.groups.map((g) => groupHtml(g, p.colour)).join("");
    return h + `</div></div>`;
  }
  const groupHtml = (g, colour, at = null) => `<section class="r10e-grp" style="--pc:${colour}"><h3 class="r10e-gt">${esc(g.title)}</h3><div class="r10e-cells">${g.cells.map((c) => cellHtml(c, colour, at)).join("")}</div></section>`;
  // a held step: its own fields and its notes
  function stepPanel(groups) {
    const { t, s, step } = E.hold, tr = E.tracks()[t];
    const st = E.grid().tracks[t].lanes[tr.kit ? s : 0].steps[step];
    let h = `<section class="r10e-grp held" style="--pc:${C.TAN}"><h3 class="r10e-gt">Step ${step + 1}</h3><div class="r10e-cells">`;
    for (const g of groups) h += g.cells.map((c) => cellHtml(c, C.TAN)).join("");
    h += `</div>`;
    if (!tr.kit && st && st[9]) {
      const notes = st[9];
      h += `<div class="r10e-notes" aria-label="The step's notes"><span class="lab">Notes</span>${notes.map((nn, k) => {
        const c = { k: -1, id: k, label: `NOTE ${k + 1}`, text: noteName(nn), v: nn, lo: 0, hi: 127, used: 1, note: k };
        const i = addCell(c, { t, s: 0, step, note: k });
        return `<span class="r10e-note">${numCtl(c, null, i, true)}${notes.length > 1 ? `<button type="button" class="r10e-nb" data-unnote="${k}" aria-label="Remove ${noteName(nn)}">×</button>` : ""}</span>`;
      }).join("")}${notes.length < 6 ? `<button type="button" class="pad r10e-addn" data-addnote="${notes.length}">+ Note</button>` : ""}</div>`;
    }
    return h + `</section>`;
  }

  // ---------------------------------------------------------------- PAGES
  function pagesView() {
    const pages = E.trackPages(), steps = E.stepBanks(), tr = E.tracks()[E.sel.t];
    let h = `<div class="r10e-pages">`;
    if (steps) h += `<div class="r10e-page">${stepPanel(steps)}</div>`;
    for (const p of pages)
      h += `<div class="r10e-page" style="--pc:${p.colour}"><h2 class="r10e-ptitle"><span>${p.name}</span>${p.name === "SOUND" ? `<i>${esc(tr.kit ? tr.sounds[E.sel.s].name : tr.name)}</i>` : ""}</h2>${p.groups.map((g) => groupHtml(g, p.colour)).join("")}</div>`;
    return h + `</div>`;
  }

  // ---------------------------------------------------------------- MIXER
  function mixerView() {
    const strips = E.strips(), trs = E.tracks();
    let h = `<div class="r10e-mixer"><div class="r10e-strips">`;
    for (const st of strips) {
      const t = st.t, sel = E.sel.t === t;
      h += `<div class="plate r10e-strip${sel ? " sel" : ""}" style="--tc:${trackColour(t)}"><button type="button" class="r10e-tsel" data-sel="${t}:0" aria-pressed="${sel}"><span class="r10e-chip" style="--tc:${trackColour(t)}">${t + 1}</span><span class="r10e-tn">${esc(trs[t].short)}</span></button>`;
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
    h += `</div><div class="r10e-bus">`;
    const ret = E.returnBanks(), mst = E.masterBanks();
    h += `<div class="plate r10e-busbox"><h2 class="r10e-ptitle" style="--pc:${C.V4}"><span>Returns</span></h2>${ret.map((g) => groupHtml(g, C.V4)).join("")}</div>`;
    h += `<div class="plate r10e-busbox master"><h2 class="r10e-ptitle" style="--pc:${C.LEMON}"><span>Master</span></h2><div class="r10e-outm"><span class="lab">Out</span><div class="r10e-meter wide" data-t="out" aria-hidden="true"><b></b></div></div>${mst.map((g) => groupHtml(g, C.LEMON)).join("")}</div>`;
    return h + `</div></div>`;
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
    if (d.act === "play") return E.play();
    if (d.act === "undo") return E.undo();
    if (d.sel) { const [t, s] = d.sel.split(":").map(Number); return E.select(t, s); }
    if (d.ms) { const [t, s] = d.ms.split(":").map(Number); return d.kind === "solo" ? E.solo(t, s) : E.mute(t, s); }
    if (d.open) return E.toggleOpen(+d.open);
    if (d.dock) return E.setDock(d.dock);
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
    if (s.dataset.ci !== undefined) edit(+s.dataset.ci, +s.value, E.gesture());
    else if (s.dataset.centry !== undefined) { const pats = [...E.patterns().chain.pats]; pats[+s.dataset.centry] = +s.value; E.chain(E.patterns().chain.on, pats); }
  });

  // a drag on a knob, a fader, a value (up / down), or on a step (up / down: its velocity, sideways: its length); a
  // short press on a step turns it on or off, a long one (or Shift) holds it
  let drag = null;
  root.addEventListener("pointerdown", (e) => {
    if (e.button || !E || E.status !== "ready") return;
    const st = e.target.closest(".st[data-step]"), k = e.target.closest("[data-drag]");
    if (st) {
      const lane = st.closest(".r10e-lane"), t = +lane.dataset.t, s = +lane.dataset.s, i = +st.dataset.i;
      if (st.classList.contains("out") || Number.isNaN(s)) return;
      e.preventDefault();
      const ln = E.grid().tracks[t].lanes[E.tracks()[t].kit ? s : 0], step = ln.steps[i];
      drag = { kind: "step", t, s, i, x: e.clientX, y: e.clientY, on: ln.trig[i] === "1", vel: step[1], len: step[2], axis: null,
        el: st, w: st.getBoundingClientRect().width, g: E.gesture(), held: false, shift: e.shiftKey, id: e.pointerId };
      drag.timer = setTimeout(() => { if (drag && !drag.axis) { drag.held = true; E.holdStep(t, s, i); } }, 450);
      try { st.setPointerCapture(e.pointerId); } catch (_) { /* */ }
      gestureOn++;
      return;
    }
    if (k && k.dataset.ci !== undefined) {
      const i = +k.dataset.ci;
      if (!liveCell(i)) return;
      const { c } = cells[i];
      e.preventDefault();
      drag = { kind: "val", i, y: e.clientY, v0: c.v, v: c.v, moved: false, el: k, g: E.gesture(), id: e.pointerId,
        px: k.classList.contains("r10e-fader") ? k.getBoundingClientRect().height : 160 };
      gestureOn++;
    }
  });
  root.addEventListener("pointermove", (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    if (drag.kind === "val") {
      const dy = drag.y - e.clientY;
      if (!drag.moved && Math.abs(dy) < 3) return;
      if (!drag.moved) { drag.moved = true; try { drag.el.setPointerCapture(e.pointerId); } catch (_) { /* */ } }
      e.preventDefault();
      const { c } = cells[drag.i], span = c.hi - c.lo;
      const per = e.shiftKey ? 0.25 : Math.max(span / drag.px, 0.12);
      const v = Math.max(c.lo, Math.min(c.hi, Math.round(drag.v0 + dy * per)));
      if (v !== drag.v) { drag.v = v; showValue(drag.i, v); noteOr(drag.i, v, drag.g); }
      return;
    }
    const dx = e.clientX - drag.x, dy = drag.y - e.clientY;
    if (!drag.axis) {
      if (Math.max(Math.abs(dx), Math.abs(dy)) < 5) return;
      clearTimeout(drag.timer);
      if (drag.held || !drag.on) { drag.axis = "none"; return; }
      drag.axis = Math.abs(dy) >= Math.abs(dx) ? "vel" : "len";
    }
    if (drag.axis === "vel") {
      const v = Math.max(1, Math.min(127, Math.round(drag.vel + dy / 1.2)));
      if (v !== drag.cur) { drag.cur = v; const b = drag.el.querySelector("b"); if (b) b.style.height = `${Math.round((v / 127) * 100)}%`; drag.el.dataset.v = `VEL ${v}`; E.stepField(drag.t, drag.s, drag.i, SV.VEL, v, drag.g); }
    } else if (drag.axis === "len") {
      const v = Math.max(1, Math.min(128, Math.round(drag.len + dx / (drag.w / 8))));
      if (v !== drag.cur) { drag.cur = v; drag.el.dataset.v = `LEN ${(v / 8).toFixed(2)}`; E.stepField(drag.t, drag.s, drag.i, SV.LEN, v, drag.g); }
    }
  });
  function endDrag(e, cancel) {
    if (!drag || (e && e.pointerId !== drag.id)) return;
    const d = drag;
    drag = null;
    gestureOn = Math.max(0, gestureOn - 1);
    if (d.kind === "step") {
      clearTimeout(d.timer);
      delete d.el.dataset.v;
      if (!cancel && !d.axis && !d.held) {
        if (d.shift) E.holdStep(d.t, d.s, d.i);
        else if (E.hold && E.hold.t === d.t && E.hold.s === Math.max(0, d.s) && E.hold.step === d.i) E.release();   // (the held step: let go)
        else { E.cursor = { t: d.t, s: Math.max(0, d.s), step: d.i }; E.toggle(d.t, d.s, d.i); }
      }
    }
    if (deferred || d.kind === "step") draw();
  }
  root.addEventListener("pointerup", (e) => endDrag(e, false));
  root.addEventListener("pointercancel", (e) => endDrag(e, true));
  root.addEventListener("contextmenu", (e) => { if (e.target.closest(".st[data-step]")) e.preventDefault(); });

  // a single click on a value types it; a double-click (on the value, its knob or its label) resets it
  let typeT = 0;
  root.addEventListener("click", (e) => {
    const v = e.target.closest(".r10e-v[data-type]");
    if (!v || !E || !liveCell(+v.dataset.ci)) return;
    clearTimeout(typeT);
    if (e.detail > 1) return;
    typeT = setTimeout(() => typeIn(v), 230);
  });
  root.addEventListener("dblclick", (e) => {
    const r = e.target.closest("[data-reset],.r10e-v[data-type]");
    if (!r || !E || !liveCell(+r.dataset.ci)) return;
    clearTimeout(typeT);
    e.preventDefault();
    const { c, at } = cells[+r.dataset.ci];
    if (c.note !== undefined) return;
    E.resetCell(c, at);
  });
  function typeIn(span) {
    const i = +span.dataset.ci, { c, at } = cells[i];
    const inp = document.createElement("input");
    inp.className = "r10e-in"; inp.value = c.text; inp.setAttribute("aria-label", `${c.label}: type a value`);
    inp.spellcheck = false;
    span.replaceWith(inp);
    inp.focus(); inp.select();
    gestureOn++;
    let done = false;
    const finish = (commit) => {
      if (done) return;
      done = true;
      gestureOn = Math.max(0, gestureOn - 1);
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
  function onKey(e) {
    if (!E || typing(e.target) || E.view === "panel") return;
    const k = e.target.closest?.("[role=slider][data-ci]");
    if (k && root.contains(k)) {                              // (a focused knob or fader: the arrows turn it)
      const d = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[e.code];
      if (d && liveCell(+k.dataset.ci)) { e.preventDefault(); const { c } = cells[+k.dataset.ci]; edit(+k.dataset.ci, c.v + d, E.gesture()); return; }
      if (e.code === "Delete" || e.code === "Backspace") { e.preventDefault(); const { c, at } = cells[+k.dataset.ci]; E.resetCell(c, at); return; }
    }
    if ((e.code === "Space" || e.code === "Enter") && e.target.closest?.("button, a, select")) return;   // (the focused pad's)
    if (e.code === "Escape" && document.querySelector(".r10e-in")) return;
    if (E.key(e)) e.preventDefault();
  }
  addEventListener("keydown", onKey);

  // the pads keep no focus after a click: the space bar stays PLAY
  root.addEventListener("pointerup", (e) => { const p = e.target.closest(".r10e-bar .pad, .r10e-tabs .pad"); if (p) setTimeout(() => p.blur(), 0); });

  draw();
  link();

  return {
    get editor() { return E; },
    unmount() {
      removeEventListener("keydown", onKey);
      offChange();
      unmountPanel();
      if (E) E.close();
      if (session) session.close(true);
      root.remove();
    },
  };
}
export { mountEditor as mountRemote };
