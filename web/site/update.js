// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The UPDATE panel: the FM-1's version against the newest release, the release's notes, INSTALL. An install runs
//   FIND     find the FM-1 (device.js: its HELLO says "r10.groove X.Y.Z"; else fm1ota.js's identity query)
//   BACKUP   r10.groove 0.1.6 on: the project in RAM and the four slots pulled (DUMP, projects/dump.js) and downloaded as
//            one ZIP of .r10g files before anything is written; a backup that fails stops the install (INSTALL ANYWAY)
//   WRITE    fm1-base's update protocol (lib/fm1ota.js Updater, MPL-2.0: the same path as fm1-base's web installer)
//   RESTART  the FM-1 restarts into the new firmware
//   CHECK    the version read back (the identity, then the HELLO)
// OLDER picks any earlier release; a rollback across a project format change says so in one line.
import { device } from "./device.js";
import { productOf, logicalImage, checkUfw, sha256hex, ufwEntries } from "./lib/fm1pkg.js";
import { Updater } from "./lib/fm1ota.js";
import {
  parseReleases, newest, groupBySeries, cmpVersion, productFor, describeFirmware, rollbackWarning, notesHtml, esc,
  midiSupport, STEPS, pctOf,
} from "./releases.js";

const PICKED = "fm1-ports";                      // ports the user picked, shared with fm1-base's installer page
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const today = () => { const d = new Date(), p = (n) => String(n).padStart(2, "0"); return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}`; };

const FAILS = {
  nomidi: "This browser has no Web MIDI, so it can't reach the FM-1. Open this page on a computer, in a browser that supports Web MIDI.",
  denied: "The browser did not allow MIDI for this page. Allow MIDI for this site in the browser's site settings, then press RETRY.",
  notfound: "No FM-1 answered. Switch it on, plug it straight into the computer with a USB data cable (no hub), close any other app that may be using it, then press RETRY.",
  model: "The device that answered is not an FM-1. Unplug other MIDI devices, then press RETRY.",
  lost: "The USB connection to the FM-1 dropped. Plug it back in, then press RETRY.",
  stopped: "The FM-1 stopped answering during the install. Press RETRY.",
  noloader: "The FM-1 did not switch to update mode. Unplug the USB cable, plug it back in, then press RETRY. The FM-1 stays in update mode until the install finishes.",
  noreturn: "The FM-1 did not come back after the restart. Switch it off and on again.",
  mismatch: "The FM-1 came back with a different version than the one just installed. Press RETRY to install again. It reports ",
  badpkg: "The firmware file did not download correctly. Nothing was written. Reload the page and try again.",
  badreq: "The FM-1 asked for data outside the firmware file. Press RETRY.",
  open: "The FM-1 runs a stock firmware that only accepts stock updates. Nothing was written. Put the stock firmware back first (docs/FLASHING.md in the source code, section 5), then install again.",
  foreign: "The FM-1 is in the stock firmware's update mode, which can't take this firmware. Nothing was written. Finish that stock update first, then install again.",
  fetch: "The firmware file did not download. Check the internet connection, then press RETRY.",
};

export function mountUpdate(el) {
  const st = {
    rels: [], err: "", target: null, cur: null, run: null, done: false, msg: "", hot: false,
    confirm: false, askBak: null,
  };
  let writing = false, destroyed = false, confirmT = 0;
  const support = midiSupport(navigator);
  const $ = (s) => el.querySelector(s);

  const leaving = (e) => { if (writing) { e.preventDefault(); e.returnValue = ""; } };
  window.addEventListener("beforeunload", leaving);

  // ---------------------------------------------------------------- what the FM-1 runs
  function readDevice() {
    if (device.connected) st.cur = describeFirmware({ hello: device.name });
  }
  const offChange = device.onChange(() => {
    if (writing) return;
    if (st.askBak && (st.askBak.name !== device.name || st.askBak.port !== device.portName)) reset();
    readDevice();
    if (!device.connected && st.cur && st.cur.kind !== "loader") st.cur = null;
    draw();
  });

  // ---------------------------------------------------------------- drawing
  function draw() {
    if (destroyed || !el.isConnected) return;
    if (support === "none") { el.innerHTML = `<div class="plate"><div class="lcd one"><span class="hot">This browser has no Web MIDI, so it can't reach the FM-1. Open this page on a computer, in a browser that supports Web MIDI.</span></div></div>`; return; }
    if (st.err) { el.innerHTML = `<div class="plate"><div class="lcd one"><span class="hot">${esc(st.err)}</span></div></div>`; return; }
    if (!st.rels.length) { el.innerHTML = `<div class="plate"><div class="lcd one"><span class="dim">Loading the list of releases...</span></div></div>`; return; }
    const top = newest(st.rels), tgt = st.target || top, r = st.run, cur = st.cur;
    const curV = cur ? (cur.version || (cur.kind === "loader" ? "UPDATE MODE" : cur.kind === "stock" ? "STOCK" : cur.kind === "dev" ? "DEV" : "?.?")) : "--.--";
    const back = cur && cur.version && cmpVersion(tgt.version, cur.version) < 0;
    const same = cur && cmpVersion(cur.version, tgt.version) === 0;
    const warn = cur && cur.version ? rollbackWarning(st.rels, cur.version, tgt) : "";
    const big = st.done ? `<span><small>OK</small><span class="cool">${esc(curV)}</span></span>`
      : r && r.fail ? `<span><small>ERROR</small><span class="hot">${Math.round(r.pct)}%</span></span>`
      : r ? `<span><small>${STEPS[r.step]}</small>${Math.round(r.pct)}%</span>`
      : `<span><small>NOW</small>${esc(curV)}</span><span class="dim" aria-hidden="true">&gt;</span><span><small>${back ? "OLD" : "NEW"}</small>${esc(tgt.version)}</span>`;
    const label = st.done ? "DONE" : r && r.fail ? "RETRY" : r ? "INSTALLING" : st.askBak ? "INSTALL ANYWAY" : st.confirm ? "SURE? PRESS AGAIN"
      : back ? "ROLL BACK" : same ? "REINSTALL" : "INSTALL";
    const tip = back ? `Backs up your projects if it can, then installs the older ${tgt.version}.` : same ? "Installs the same version again."
      : "Backs up your projects if it can, then installs. Takes a few minutes.";
    el.innerHTML = `<div class="cols">
      <div class="plate stack upd-main">
        <div class="lcd big" id="updBig" aria-live="off">${big}</div>
        <div class="vu ${r && r.fail ? "fail" : ""}" aria-hidden="true">${"<i></i>".repeat(32)}</div>
        <div class="stepleds" role="list" aria-label="Install steps">${STEPS.map((s, i) => `<div role="listitem"><span class="led" data-s="${i}"></span><span class="lab">${s}</span></div>`).join("")}</div>
        <div class="lcd one" id="updMsg" role="status" aria-live="polite">${msgHtml(warn)}</div>
        ${r && r.fail ? `<div class="lcd fix"><span>1. Use a USB data cable straight into the computer, no hub.</span><span>2. Still stuck? Switch the FM-1 off, then hold REC while you switch it on. It starts in update mode.</span><span>3. Press RETRY.</span></div>` : ""}
        <div class="ledpad go"><span class="led" id="goLed"></span><button type="button" class="pad ${st.confirm || st.askBak ? "warn" : "on"} gopad" id="go" data-tip="${esc(tip)}" ${r && !r.fail && !st.done ? "disabled" : ""}>${label}</button></div>
      </div>
      <div class="plate stack upd-notes">
        <div class="row between"><span class="lab">Release notes</span><span class="lab">${esc(tgt.version)}${tgt.date ? ` · ${esc(tgt.date)}` : ""}${tgt === top ? " · NEWEST" : ""}</span></div>
        <div class="notes" id="updNotes">${notesHtml(tgt.notes) || `<p class="muted">This release has no notes.</p>`}</div>
        <label class="pick"><span class="lab">Version</span>
          <select id="updPick" ${writing ? "disabled" : ""} data-tip="Pick the release to install, older ones too.">
            ${groupBySeries(st.rels).map((g) => `<optgroup label="${esc(g.label)}">${g.items.map((x) => `<option value="${esc(x.version)}" ${x === tgt ? "selected" : ""}>${esc(x.version)}${x === top ? " NEWEST" : ""}${cur && cmpVersion(cur.version, x.version) === 0 ? " ON FM-1" : ""}${x.prerelease ? " BETA" : ""}</option>`).join("")}</optgroup>`).join("")}
          </select></label>
      </div></div>`;
    paint();
    $("#go").onclick = press;
    $("#updPick").onchange = (e) => { st.target = st.rels.find((x) => x.version === e.target.value) || null; reset(); draw(); };
  }

  function msgHtml(warn) {
    if (st.msg) return `<span class="${st.hot ? "hot" : ""}">${esc(st.msg)}</span>`;
    if (warn) return `<span class="hot">${esc(warn)}</span>`;
    if (support === "firefox" && !device.connected) return `<span>This browser asks you to add a site-permission add-on before it allows MIDI. Allow it when it asks.</span>`;
    if (!st.cur) return `<span class="dim">Plug in the FM-1 by USB and press LINK to read its version, or press INSTALL.</span>`;
    if (st.cur.kind === "groove" && cmpVersion(st.cur.version, newest(st.rels).version) === 0 && !st.target) return `<span>The FM-1 runs the newest release.</span>`;
    return `<span class="dim">${esc(st.cur.label)}</span>`;
  }

  // the VU and the step LEDs, without redrawing the panel
  function paint() {
    const r = st.run, n = Math.round(((r ? r.pct : st.done ? 100 : 0) / 100) * 32);
    el.querySelectorAll(".vu i").forEach((e, i) => { e.className = i < n ? "on" + (i >= 28 ? " r" : i >= 22 ? " y" : "") : ""; });
    el.querySelectorAll(".stepleds .led").forEach((e, i) => {
      const k = r ? r.leds[i] : st.done ? "on" : "";
      e.className = "led" + (k === "now" ? " now" : k === "on" ? " on" : k === "fail" ? " hot" : "");
    });
    const big = $("#updBig");
    if (big && r && !r.fail) big.innerHTML = `<span><small>${STEPS[r.step]}</small>${Math.round(r.pct)}%</span>`;
  }
  function say(text, hot = false) { st.msg = text; st.hot = hot; const m = $("#updMsg"); if (m) m.innerHTML = msgHtml(""); }
  function reset() { st.run = null; st.done = false; st.msg = ""; st.hot = false; st.confirm = false; st.askBak = null; }

  // ---------------------------------------------------------------- the pad: confirm, then install
  function press() {
    if (writing) return;
    if (st.done) { reset(); draw(); return; }
    if (st.run && st.run.fail) { st.run = null; st.msg = ""; return install(); }
    if (st.askBak) { const consent = st.askBak; st.askBak = null; return install(consent); }
    if (!st.confirm) {
      st.confirm = true;
      st.msg = "Press again to start. Don't unplug the FM-1 until this line says OK."; st.hot = false;
      draw();
      $("#go").focus();
      clearTimeout(confirmT);
      confirmT = setTimeout(() => { if (st.confirm && !writing) { st.confirm = false; st.msg = ""; draw(); } }, 8000);
      return;
    }
    clearTimeout(confirmT);
    st.confirm = false;
    install();
  }

  function askWithoutBackup(reason) {
    st.run = null;
    st.askBak = { name: device.name, port: device.portName };
    st.msg = reason + " Nothing was written. Press INSTALL ANYWAY to install without a backup.";
    st.hot = true;
  }

  async function install(consent) {
    const rel = st.target || newest(st.rels), shownVersion = st.cur?.version;
    const run = st.run = { step: 0, pct: 0, leds: [], fail: false };
    const setStep = (k) => { for (let i = 0; i < k; i++) if (run.leds[i] !== "skip") run.leds[i] = run.leds[i] || "on"; run.leds[k] = "now"; run.step = k; run.pct = pctOf(k, 0); paint(); };
    const prog = (k, f) => { run.pct = Math.max(run.pct, pctOf(k, f)); paint(); };
    writing = true; device.hold = true;
    st.msg = ""; draw();
    let wrote = false, installedId = "";
    try {
      // the package first: nothing touches the FM-1 before it checks
      setStep(0);
      say(`Downloading r10.groove ${rel.version}...`);
      const raw = await fetchBytes(`firmware/${rel.file}`);
      if (rel.sha256 && (await sha256hex(raw)) !== rel.sha256) throw code("badpkg");
      const product = productOf(raw);
      if (product !== productFor(rel.version)) throw code("badpkg");
      const image = logicalImage(raw);
      try { checkUfw(image); } catch (_) { throw code("badpkg"); }
      let res = null;
      if (rel.res) {
        res = await fetchBytes(`firmware/${rel.res.file}`);
        if (rel.res.sha256 && await sha256hex(res) !== rel.res.sha256) throw code("badpkg");
      }

      // CON
      say("Looking for the FM-1...");
      const access = await device.midi();
      let info = null;
      try { info = await device.connect(); } catch (e) { if (e.code !== "notfound") throw e; }
      st.cur = info ? describeFirmware({ hello: info.name }) : null;
      // If INSTALL found the firmware for the first time, show any rollback warning
      // and let the player confirm against that version before continuing.
      if (st.cur?.version !== shownVersion && rollbackWarning(st.rels, st.cur?.version, rel)) {
        reset();
        return;
      }
      prog(0, 1);

      // BAK
      setStep(1);
      const canDump = info && st.cur.kind === "groove" && cmpVersion(st.cur.version, "0.1.6") >= 0;
      // Consent covers one attempt on the same link. A newly answering unit gets its own backup.
      const skipBak = consent && consent.name === device.name && consent.port === device.portName;
      if (canDump && !skipBak) {
        say("Backing up your projects from the FM-1...");
        const got = await backupAll((f) => prog(1, f));
        if (got.fail) return askWithoutBackup(`The backup failed (${got.fail}).`);
        say(`Backup downloaded as ${got.name}.`);
      } else if (!skipBak) {
        return askWithoutBackup(info ? "This firmware cannot send projects to the page."
          : "No firmware answered LINK. Check USB first. Stock firmware and update mode cannot send projects.");
      } else {
        run.leds[1] = "skip";
      }

      // WRT
      setStep(2);
      device.forget();
      let picked = [];
      try { picked = JSON.parse(localStorage.getItem(PICKED) || "[]").filter((x) => typeof x === "string"); } catch (_) { /* none */ }
      const up = new Updater(access, (t) => console.debug("[update]", t));
      picked.forEach((n) => up.allow(n));
      // the bar: bytes the FM-1 reads, as fm1-base's installer counts them (check, then the write)
      const ent = ufwEntries(image), fl = ent[0], ldr = ent[100];
      const CHECK = 0x400 + 0x400 + (ldr ? ldr.len - 0x20 : 0);
      const WRITE = fl && fl.len > 0x4000 && fl.len <= 0x100000 ? 0x400 + 0x20 + fl.len + (fl.len - 0x4000) : image.length;
      const step = (k, a, b, pct) => {
        if (k === "start") say("Writing the firmware. Don't unplug the FM-1.");
        if (k === "verify") prog(2, Math.min(b, CHECK) / (CHECK + WRITE));
        if (k === "loader") say("The FM-1 is switching to update mode...");
        if (k === "write") { prog(2, Math.min(0.999, (CHECK + (pct == null ? b : (pct / 100) * WRITE)) / (CHECK + WRITE))); say("Writing the firmware. Don't unplug the FM-1."); }
        if (k === "reboot") { wrote = true; setStep(3); say("The FM-1 is restarting into the new firmware..."); }
        if (k === "done") { installedId = a; setStep(4); }
      };
      say("Starting the install...");
      const ota = await up.find((id) => /^ota-/i.test(id.model));
      if (ota) {
        ota.link.close();
        if (!(await up.resume(image, step, product))) throw code("stopped");
      } else {
        await up.install(image, product, step, rel.sha256);
      }
      try { const names = [...up.answered].filter((n) => !picked.includes(n)); if (names.length) localStorage.setItem(PICKED, JSON.stringify([...picked, ...names])); } catch (_) { /* fine */ }

      // The base updater also accepts a short prefix. Require its full reply
      // before touching resources, then require HELLO including any RC suffix.
      if (installedId !== product) throw Object.assign(code("mismatch"), { detail: installedId || "no product ID" });
      if (res) {
        say("Writing the firmware's extra data...");
        const c = await up.installRes(res, product, (p) => prog(3, p / 100)).catch(() => 99);
        if (c) throw code("resources");
      }

      // CHK: what it says it runs now
      setStep(4);
      say("Checking which version the FM-1 runs now...");
      let back = null;
      for (let t = 0; t < 8 && !back; t++) {
        try { back = await device.connect(); } catch (_) { await sleep(1500); }
      }
      if (!back) throw code("noreturn");
      const v = describeFirmware({ hello: back.name });
      if (!v.version || v.version.toLowerCase() !== rel.version.toLowerCase()) throw Object.assign(code("mismatch"), { detail: v.label });
      st.cur = v;
      run.leds = STEPS.map((_, i) => (run.leds[i] === "skip" ? "" : "on"));
      run.pct = 100;
      st.run = null; st.done = true; st.target = null;
      st.msg = `OK · The FM-1 now runs ${v.label}. You can unplug it.`; st.hot = false;
    } catch (e) {
      console.error(e);
      run.fail = true;
      run.leds[run.step] = "fail";
      const c = e && e.code;
      st.msg = (FAILS[c] || `The install stopped with an error (${String((e && e.message) || e).slice(0, 60)}). Press RETRY.`) + (c === "mismatch" ? String(e.detail || "") + "." : "");
      if (c === "resources") st.msg = "Firmware installed, but extra data could not be verified. Install again.";
      else if (wrote && c !== "mismatch") st.msg = "The firmware was written, but the FM-1 did not answer afterwards. Switch it off and on, then press LINK to check its version.";
      st.hot = true;
    } finally {
      writing = false; device.hold = false;
      draw();
    }
  }

  // the project in RAM and the four slots, as one ZIP download -> { n, name } or { fail }
  async function backupAll(onProgress) {
    let dump, zipm;
    try { [dump, zipm] = await Promise.all([import("./projects/dump.js"), import("./projects/zip.js")]); }
    catch (_) { return { fail: "the backup code didn't load" }; }
    const srcs = [[dump.CURRENT, "current"], [0, "slot-1"], [1, "slot-2"], [2, "slot-3"], [3, "slot-4"]];
    const files = [];
    for (const [i, [src, name]] of srcs.entries()) {
      try {
        const bytes = await dump.pullProject(device, src, { tries: 2, timeout: 8000, onProgress: (g, l) => onProgress((i + (l ? g / l : 0)) / srcs.length) });
        files.push({ name: `${name}.r10g`, bytes });
      } catch (e) {
        const m = String((e && e.message) || e);
        if (src !== dump.CURRENT && (m === `empty slot ${src + 1}` || m === `no slot ${src + 1}`)) continue;
        return { fail: `${name} ${m}`.slice(0, 40) };
      }
      onProgress((i + 1) / srcs.length);
    }
    if (!files.length) return { n: 0 };
    const sink = zipm.blobSink(), z = zipm.createZip(sink);
    for (const f of files) await z.add(f.name, f.bytes);
    await z.finish();
    const name = `r10.groove-${st.cur.version}-backup-${today()}.zip`;
    const a = document.createElement("a");
    a.href = URL.createObjectURL(sink.blob()); a.download = name;
    document.body.append(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000);
    return { n: files.length, name };
  }

  // ---------------------------------------------------------------- start
  draw();
  fetch("firmware/releases.json", { cache: "no-cache" })
    .then((r) => { if (!r.ok) throw new Error(r.status); return r.json(); })
    .then((j) => { st.rels = parseReleases(j); if (!st.rels.length) st.err = "No releases are published yet. Check back later."; readDevice(); draw(); })
    .catch(() => { st.err = "The list of releases didn't load. Check the internet connection and reload the page."; draw(); });
  return { destroy() { destroyed = true; window.removeEventListener("beforeunload", leaving); clearTimeout(confirmT); offChange(); el.innerHTML = ""; }, get busy() { return writing; } };
}

function code(c) { return Object.assign(new Error(c), { code: c }); }
async function fetchBytes(url) {
  let r;
  try { r = await fetch(url, { cache: "no-cache" }); } catch (_) { throw code("fetch"); }
  if (!r.ok) throw code("fetch");
  return new Uint8Array(await r.arrayBuffer());
}
