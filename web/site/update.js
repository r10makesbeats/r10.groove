// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The UPDATE panel: the FM-1's version against the newest release, the release's notes, INSTALL. An install runs
//   CON  find the FM-1 (device.js: its HELLO says "r10.groove X.Y.Z"; else fm1ota.js's identity query)
//   BAK  r10.groove 0.1.6 on: the project in RAM and the four slots pulled (DUMP, projects/dump.js) and downloaded as
//        one ZIP of .r10g files before anything is written; a backup that fails stops the install (INSTALL ANYWAY)
//   WRT  fm1-base's update protocol (lib/fm1ota.js Updater, MPL-2.0: the same path as fm1-base's web installer)
//   RST  the FM-1 restarts into the new firmware
//   CHK  the version read back (the identity, then the HELLO)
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
  nomidi: "OPEN IN CHROME OR EDGE ON A COMPUTER",
  denied: "MIDI NOT ALLOWED · ALLOW IT IN SITE SETTINGS",
  notfound: "NO FM-1 · DATA CABLE, NO HUB, SWITCHED ON",
  model: "THAT DEVICE IS NOT AN FM-1",
  lost: "USB LOST · REPLUG, PRESS RETRY",
  stopped: "FM-1 STOPPED ANSWERING · PRESS RETRY",
  noloader: "NO UPDATE MODE SEEN · REPLUG, PRESS RETRY",
  noreturn: "NO REPLY · SWITCH THE FM-1 OFF AND ON",
  mismatch: "FM-1 REPORTS ANOTHER VERSION: ",
  badpkg: "DAMAGED DOWNLOAD · RELOAD THE PAGE",
  badreq: "FM-1 ASKED OUTSIDE THE FILE · PRESS RETRY",
  open: "THIS FIRMWARE TAKES ONLY STOCK UPDATES",
  foreign: "FM-1 WAITS IN ANOTHER UPDATE · FINISH THAT FIRST",
  fetch: "DOWNLOAD FAILED · CHECK THE CONNECTION",
};

export function mountUpdate(el) {
  const st = {
    rels: [], err: "", target: null, cur: null, run: null, done: false, msg: "", hot: false,
    confirm: false, askBak: false, skipBak: false, notesFor: null,
  };
  let writing = false, confirmT = 0;
  const support = midiSupport(navigator);
  const $ = (s) => el.querySelector(s);

  window.addEventListener("beforeunload", (e) => { if (writing) { e.preventDefault(); e.returnValue = ""; } });

  // ---------------------------------------------------------------- what the FM-1 runs
  function readDevice() {
    if (device.connected) st.cur = describeFirmware({ hello: device.name });
  }
  const offChange = device.onChange(() => { if (!writing) { readDevice(); if (!device.connected && st.cur && st.cur.kind !== "loader") st.cur = null; draw(); } });

  // ---------------------------------------------------------------- drawing
  function draw() {
    if (!el.isConnected) return;
    if (support === "none") { el.innerHTML = `<div class="plate"><div class="lcd one"><span class="hot">OPEN IN CHROME OR EDGE ON A COMPUTER</span></div></div>`; return; }
    if (st.err) { el.innerHTML = `<div class="plate"><div class="lcd one"><span class="hot">${esc(st.err)}</span></div></div>`; return; }
    if (!st.rels.length) { el.innerHTML = `<div class="plate"><div class="lcd one"><span class="dim">LOADING RELEASES...</span></div></div>`; return; }
    const top = newest(st.rels), tgt = st.target || top, r = st.run, cur = st.cur;
    const curV = cur ? (cur.version || (cur.kind === "loader" ? "UPD" : cur.kind === "stock" ? "STOCK" : cur.kind === "dev" ? "DEV" : "?.?")) : "--.--";
    const back = cur && cur.version && cmpVersion(tgt.version, cur.version) < 0;
    const same = cur && cur.version === tgt.version;
    const warn = cur && cur.version ? rollbackWarning(st.rels, cur.version, tgt) : "";
    const big = st.done ? `<span><small>OK</small><span class="cool">${esc(curV)}</span></span>`
      : r && r.fail ? `<span><small>ERR</small><span class="hot">${Math.round(r.pct)}%</span></span>`
      : r ? `<span><small>${STEPS[r.step]}</small>${Math.round(r.pct)}%</span>`
      : `<span><small>NOW</small>${esc(curV)}</span><span class="dim" aria-hidden="true">&gt;</span><span><small>${back ? "OLD" : "NEW"}</small>${esc(tgt.version)}</span>`;
    const label = st.done ? "DONE" : r && r.fail ? "RETRY" : r ? "WRITING" : st.askBak ? "INSTALL ANYWAY" : st.confirm ? "SURE?"
      : back ? "ROLL BACK" : same ? "REINSTALL" : "INSTALL";
    const tip = back ? `Installs the older ${tgt.version}. Backs up your projects first.` : same ? "Writes the same version again."
      : "Backs up your projects, then installs. Takes a few minutes.";
    el.innerHTML = `<div class="cols">
      <div class="plate stack upd-main">
        <div class="lcd big" id="updBig" aria-live="off">${big}</div>
        <div class="vu ${r && r.fail ? "fail" : ""}" aria-hidden="true">${"<i></i>".repeat(32)}</div>
        <div class="stepleds" role="list" aria-label="Install steps">${STEPS.map((s, i) => `<div role="listitem"><span class="led" data-s="${i}"></span><span class="lab">${s}</span></div>`).join("")}</div>
        <div class="lcd one" id="updMsg" role="status" aria-live="polite">${msgHtml(warn)}</div>
        ${r && r.fail ? `<div class="lcd fix"><span>1 DATA CABLE, NO HUB</span><span>2 STILL STUCK: HOLD REC + SWITCH ON</span><span>3 PRESS RETRY</span></div>` : ""}
        <div class="ledpad go"><span class="led" id="goLed"></span><button type="button" class="pad ${st.confirm || st.askBak ? "warn" : "on"} gopad" id="go" data-tip="${esc(tip)}" ${r && !r.fail && !st.done ? "disabled" : ""}>${label}</button></div>
      </div>
      <div class="plate stack upd-notes">
        <div class="row between"><span class="lab">Notes</span><span class="lab">${esc(tgt.version)}${tgt.date ? ` · ${esc(tgt.date)}` : ""}${tgt === top ? " · NEWEST" : ""}</span></div>
        <div class="notes" id="updNotes">${notesHtml(tgt.notes) || `<p class="muted">No notes.</p>`}</div>
        <label class="pick"><span class="lab">Version</span>
          <select id="updPick" ${writing ? "disabled" : ""} data-tip="Pick any release, older ones too.">
            ${groupBySeries(st.rels).map((g) => `<optgroup label="${esc(g.label)}">${g.items.map((x) => `<option value="${esc(x.version)}" ${x === tgt ? "selected" : ""}>${esc(x.version)}${x === top ? " NEWEST" : ""}${cur && cur.version === x.version ? " ON FM-1" : ""}${x.prerelease ? " BETA" : ""}</option>`).join("")}</optgroup>`).join("")}
          </select></label>
      </div></div>`;
    paint();
    $("#go").onclick = press;
    $("#updPick").onchange = (e) => { st.target = st.rels.find((x) => x.version === e.target.value) || null; reset(); draw(); };
  }

  function msgHtml(warn) {
    if (st.msg) return `<span class="${st.hot ? "hot" : ""}">${esc(st.msg)}</span>`;
    if (warn) return `<span class="hot">${esc(warn)}</span>`;
    if (support === "firefox" && !device.connected) return `<span>FIREFOX ASKS TO ADD A SITE-PERMISSION ADD-ON: ALLOW IT</span>`;
    if (!st.cur) return `<span class="dim">PLUG IN THE FM-1 BY USB, PRESS LINK</span>`;
    if (st.cur.kind === "groove" && st.cur.version === newest(st.rels).version && !st.target) return `<span>UP TO DATE</span>`;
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
  function reset() { st.run = null; st.done = false; st.msg = ""; st.hot = false; st.confirm = false; st.askBak = false; st.skipBak = false; }

  // ---------------------------------------------------------------- the pad: confirm, then install
  function press() {
    if (writing) return;
    if (st.done) { reset(); draw(); return; }
    if (st.run && st.run.fail) { st.run = null; st.msg = ""; return install(); }
    if (st.askBak) { st.skipBak = true; st.askBak = false; return install(); }
    if (!st.confirm) {
      st.confirm = true;
      st.msg = "DON'T UNPLUG UNTIL OK · PRESS AGAIN"; st.hot = false;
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

  async function install() {
    const rel = st.target || newest(st.rels);
    const run = st.run = { step: 0, pct: 0, leds: [], fail: false };
    const setStep = (k) => { for (let i = 0; i < k; i++) if (run.leds[i] !== "skip") run.leds[i] = run.leds[i] || "on"; run.leds[k] = "now"; run.step = k; run.pct = pctOf(k, 0); paint(); };
    const prog = (k, f) => { run.pct = Math.max(run.pct, pctOf(k, f)); paint(); };
    writing = true; device.hold = true;
    st.msg = ""; draw();
    let wrote = false;
    try {
      // the package first: nothing touches the FM-1 before it checks
      setStep(0);
      say(`LOADING ${rel.version}...`);
      const raw = await fetchBytes(`firmware/${rel.file}`);
      if (rel.sha256 && (await sha256hex(raw)) !== rel.sha256) throw code("badpkg");
      const product = productOf(raw);
      if (product !== productFor(rel.version)) throw code("badpkg");
      const image = logicalImage(raw);
      try { checkUfw(image); } catch (_) { throw code("badpkg"); }
      let res = null;
      if (rel.res) res = await fetchBytes(`firmware/${rel.res.file}`).catch(() => null);

      // CON
      say("LOOKING FOR THE FM-1...");
      const access = await device.midi();
      let info = null;
      try { info = await device.connect(); } catch (e) { if (e.code !== "notfound") throw e; }
      if (info) st.cur = describeFirmware({ hello: info.name });
      prog(0, 1);

      // BAK
      setStep(1);
      const canDump = info && st.cur.kind === "groove" && cmpVersion(st.cur.version, "0.1.6") >= 0;
      if (canDump && !st.skipBak) {
        say("BACKING UP PROJECTS...");
        const got = await backupAll((f) => prog(1, f));
        if (got.fail) {
          run.leds[1] = "fail"; paint();
          st.run = null; writing = false; device.hold = false; st.askBak = true;
          st.msg = `NO BACKUP: ${got.fail.toUpperCase()}`; st.hot = true;
          draw();
          return;
        }
        say(got.n ? `BACKUP SAVED: ${got.name}` : "NO PROJECTS TO BACK UP");
      } else {
        run.leds[1] = "skip";
        if (!st.skipBak) say(info ? "NOTHING TO BACK UP ON THIS FIRMWARE" : "NO BACKUP: FM-1 IN UPDATE MODE OR STOCK");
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
        if (k === "start") say("WRITING · DON'T UNPLUG");
        if (k === "verify") prog(2, Math.min(b, CHECK) / (CHECK + WRITE));
        if (k === "loader") say("FM-1 SWITCHES TO UPDATE MODE...");
        if (k === "write") { prog(2, Math.min(0.999, (CHECK + (pct == null ? b : (pct / 100) * WRITE)) / (CHECK + WRITE))); say("WRITING · DON'T UNPLUG"); }
        if (k === "reboot") { wrote = true; setStep(3); say("RESTARTING..."); }
        if (k === "done") setStep(4);
      };
      say("STARTING...");
      const ota = await up.find((id) => /^ota-/i.test(id.model));
      if (ota) {
        ota.link.close();
        if (!(await up.resume(image, step, product))) throw code("stopped");
      } else {
        await up.install(image, product, step, rel.sha256);
      }
      try { const names = [...up.answered].filter((n) => !picked.includes(n)); if (names.length) localStorage.setItem(PICKED, JSON.stringify([...picked, ...names])); } catch (_) { /* fine */ }

      if (res) {
        say("WRITING SOUNDS...");
        const c = await up.installRes(res, product, (p) => prog(3, p / 100)).catch(() => 99);
        if (c) say(`INSTALLED · EXTRA DATA NOT WRITTEN (${c}) · INSTALL AGAIN`, true);
      }

      // CHK: what it says it runs now
      setStep(4);
      say("READING THE VERSION BACK...");
      let back = null;
      for (let t = 0; t < 8 && !back; t++) {
        try { back = await device.connect(); } catch (_) { await sleep(1500); }
      }
      const v = back ? describeFirmware({ hello: back.name }) : describeFirmware({ id: product });
      if (v.version !== rel.version) throw Object.assign(code("mismatch"), { detail: v.label });
      st.cur = v;
      run.leds = STEPS.map((_, i) => (run.leds[i] === "skip" ? "" : "on"));
      run.pct = 100;
      st.run = null; st.done = true; st.target = null;
      st.msg = back ? `OK · FM-1 RUNS ${v.label.toUpperCase()}` : `OK · ${rel.version} INSTALLED`; st.hot = false;
    } catch (e) {
      console.error(e);
      run.fail = true;
      run.leds[run.step] = "fail";
      const c = e && e.code;
      st.msg = (FAILS[c] || `ERROR: ${String((e && e.message) || e).slice(0, 60).toUpperCase()}`) + (c === "mismatch" ? String(e.detail || "").toUpperCase() : "");
      if (wrote && c !== "mismatch") st.msg = "WRITTEN, NO REPLY · SWITCH THE FM-1 OFF AND ON";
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
    catch (_) { return { fail: "backup code missing" }; }
    const srcs = [[dump.CURRENT, "current"], [0, "slot-1"], [1, "slot-2"], [2, "slot-3"], [3, "slot-4"]];
    const files = [];
    for (const [i, [src, name]] of srcs.entries()) {
      try {
        const bytes = await dump.pullProject(device, src, { tries: 2, timeout: 8000, onProgress: (g, l) => onProgress((i + (l ? g / l : 0)) / srcs.length) });
        files.push({ name: `${name}.r10g`, bytes });
      } catch (e) {
        const m = String((e && e.message) || e);
        if (/empty slot|no slot/i.test(m)) continue;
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
    .then((j) => { st.rels = parseReleases(j); if (!st.rels.length) st.err = "NO RELEASES YET"; readDevice(); draw(); })
    .catch(() => { st.err = "RELEASE LIST DIDN'T LOAD · RELOAD"; draw(); });
  return { destroy() { offChange(); el.innerHTML = ""; }, get busy() { return writing; } };
}

function code(c) { return Object.assign(new Error(c), { code: c }); }
async function fetchBytes(url) {
  let r;
  try { r = await fetch(url, { cache: "no-cache" }); } catch (_) { throw code("fetch"); }
  if (!r.ok) throw code("fetch");
  return new Uint8Array(await r.arrayBuffer());
}
