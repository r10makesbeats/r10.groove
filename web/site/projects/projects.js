// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The site's PROJECTS panel: a project pulled off the FM-1 over Web MIDI (the current one or a saved slot: DUMP) with explicit verified RESTORE or opened from a .r10g file, its patterns picked, one previewed, and a ZIP of WAV stems,
// master.wav and pattern.mid a pattern (plus the .r10g and README.txt), the same files tools/export_project.sh writes
// (docs/FIRST-PLAY.md § Export and backup), rendered here by the firmware's own code in WebAssembly
// (tools/build_wasm.sh puts render.js + render.wasm beside this file) in a few Web Workers.
//   import { mountProjects } from "./projects/projects.js";
//   mountProjects(panelEl, { device });     // device: the site's device.js (connect, connected, send, onSysex, onChange)
import { examples, exampleBytes } from "./examples.js";
import { inspectSlot, restoreProject } from "./restore.js";
import { pullProject, isProject, projectName, CURRENT } from "./dump.js";
import { createZip, fileSink, blobSink } from "./zip.js";
// an error's text as a sentence: its first letter up, a full stop at the end (messages are never all capitals)
const sentence = (m) => { m = String(m).trim(); return m ? m[0].toUpperCase() + m.slice(1) + (/[.!?]$/.test(m) ? "" : ".") : ""; };

const HERE = import.meta.url;
const BANKS = "ABCD";
const VU = 32;
const pn = (n) => `P${String(n).padStart(2, "0")}`;
const bankName = (n) => `${BANKS[(n - 1) >> 4]}${((n - 1) & 15) + 1}`;
const pad2 = (n) => String(n).padStart(2, "0");
const today = () => { const d = new Date(); return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())}`; };
const stamp = () => { const d = new Date(); return `${today()} ${pad2(d.getHours())}:${pad2(d.getMinutes())}`; };
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);

// ------------------------------------------------------------------------------------------------ the workers
export class Pool {
  constructor() {
    const cores = navigator.hardwareConcurrency || 2, mem = navigator.deviceMemory || 8;
    this.n = Math.max(1, Math.min(4, cores - 1, mem <= 4 ? 2 : 4));   // (each pass holds ~100-200 MB at its peak)
    this.ws = [];
    this.seq = 0;
  }
  worker(k) {
    if (!this.ws[k]) {
      const w = new Worker(new URL("./render_worker.js", HERE), { type: "module" });
      w.wait = new Map();
      w.key = null;
      w.onmessage = ({ data }) => {
        const p = w.wait.get(data.id);
        if (!p) return;
        w.wait.delete(data.id);
        if (data.error) p.reject(new Error(data.error)); else p.resolve(data);
      };
      w.onerror = (e) => { for (const p of w.wait.values()) p.reject(new Error(e.message || "the renderer failed to load")); w.wait.clear(); };
      this.ws[k] = w;
    }
    return this.ws[k];
  }
  call(k, msg) {
    const w = this.worker(k), id = ++this.seq;
    return new Promise((resolve, reject) => { w.wait.set(id, { resolve, reject }); w.postMessage({ id, ...msg }); });
  }
  async setup(k, key, bytes, opts) {    // a worker set up for these options once (the machine is set up again only on change)
    const w = this.worker(k);
    // A scan reaches only worker zero. Other workers can still hold an earlier
    // dump of Current with identical export options, including the timestamp.
    if (w.key === key && w.bytes === bytes && w.info) return w.info;
    w.key = null;
    w.info = await this.call(k, { op: "setup", bytes, opts });
    w.bytes = bytes;
    w.key = key;
    return w.info;
  }
  stop() {                             // (a cancel: the workers go, fresh ones next time)
    for (const w of this.ws) if (w) { w.terminate(); for (const p of w.wait.values()) p.reject(new Error("stopped")); }
    this.ws = [];
  }
}

// ------------------------------------------------------------------------------------------------ WAV -> audio
function wavToBuffer(ctx, bytes) {     // the renderer's 24-bit stereo PCM into an AudioBuffer
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const rate = v.getUint32(24, true), n = Math.floor(v.getUint32(40, true) / 6);
  const buf = ctx.createBuffer(2, Math.max(1, n), rate), l = buf.getChannelData(0), r = buf.getChannelData(1);
  for (let i = 0, o = 44; i < n; i++, o += 6) {
    l[i] = ((bytes[o] | bytes[o + 1] << 8 | bytes[o + 2] << 16) << 8 >> 8) / 8388607;
    r[i] = ((bytes[o + 3] | bytes[o + 4] << 8 | bytes[o + 5] << 16) << 8 >> 8) / 8388607;
  }
  return buf;
}
function download(blob, name) {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = name;
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
}

// ------------------------------------------------------------------------------------------------ the panel
export function mountProjects(panelEl, { device, support } = {}) {
  if (support === "none") device = null;
  if (!document.querySelector("link[data-r10p]")) {
    const l = document.createElement("link");
    l.rel = "stylesheet";
    l.href = new URL("./projects.css", HERE).href;
    l.dataset.r10p = "";
    document.head.append(l);
  }
  const pool = new Pool();
  const st = {
    src: null,          // "cur" | 1..4 | "file": what is loaded (or loading)
    slots: {},          // per source: { name, bpm, err } once seen
    bytes: null, name: "", source: "", pats: [], bpm: 0,
    sel: new Set(), cue: 0,
    loops: 4, rate: 44100, master: false,
    busy: "",           // "pull" | "load" | "preview" | "export"
    msg: "", hot: false, prog: 0,
    play: null,         // { src, buf, t0, n }
    cache: new Map(),   // preview AudioBuffers by pattern|rate
  };
  let actx = null;
  const root = document.createElement("div");
  root.className = "r10p";
  panelEl.append(root);
  const $ = (s) => root.querySelector(s);
  const say = (msg, hot = false) => { st.msg = msg; st.hot = hot; const e = $(".r10p-msg"); if (e) { e.textContent = msg; e.classList.toggle("hot", hot); } };
  const vu = (f) => {
    st.prog = f;
    const n = Math.round(Math.max(0, Math.min(1, f)) * VU);
    root.querySelectorAll(".r10p-vu i").forEach((el, j) => { el.className = j < n ? (j >= VU - 3 ? "on r" : j >= VU - 9 ? "on y" : "on") : ""; });
  };

  // ---------------------------------------------------------------------------------------- loading a project
  function clearSource() {
    stopPlay();
    st.cache.clear();
    st.pending = st.bytes = st.src = null;
    st.name = ""; st.cue = 0; st.pats = [];
    vu(0);
  }
  const scan = (bytes) => pool.setup(0, `scan|${Math.random()}`, bytes,
    { loops: 1, rate: 44100, master: false, source: "", patterns: null });
  async function example(x) {
    if (st.busy) return;
    clearSource();
    st.busy = "load"; say(`Building ${x.name}…`); draw();
    try { await load(await exampleBytes(x), "file", x.name, x.name); }
    catch (e) { st.busy = ""; say(sentence(e.message), true); draw(); }
  }
  async function restore(slot, confirmed = false) {
    if (st.busy || !st.bytes || !device) return;
    const pending = st.pending;
    if (confirmed && pending?.slot !== slot) return;
    stopPlay();
    st.pending = null; st.busy = "restore"; vu(0);
    say(`Checking slot ${slot + 1}…`); draw();
    try {
      if (!device.connected) {
        if (confirmed) throw new Error("Link the FM-1 and check the slot again.");
        await device.connect();
      }
      if (!confirmed) {
        const previous = await inspectSlot(device, slot);
        st.pending = { slot, previous };
        say(previous ? `Slot ${slot + 1} contains ${projectName(previous) || "a saved project"}. Download it first. Replacing it cannot be undone.`
          : `Slot ${slot + 1} is empty. Stop playback on the FM-1 before writing.`, !!previous);
      } else {
        say(`Restoring ${st.name} to slot ${slot + 1}… Keep the FM-1 connected.`);
        await restoreProject(device, slot, st.bytes, pending.previous, scan, (f) => {
          vu(f);
          if (f >= 0.8) say(`Reading slot ${slot + 1} back to verify the copy…`);
        });
        st.slots[slot + 1] = { name: st.name, bpm: st.bpm };
        vu(1);
        say(`Slot ${slot + 1} verified. Your current project is unchanged. On the FM-1 use HOME + SAVE, slot ${slot + 1}, LOAD.`);
      }
    } catch (e) { say(sentence(e.message), true); vu(0); }
    finally {
      st.busy = ""; draw();
      if (st.pending) $("#r10p-cancel")?.focus();
    }
  }
  function restoreControls() {
    if (!st.bytes || !device) return "";
    const target = st.pending, dis = st.busy ? "disabled" : "";
    return `<div class="row r10p-restore"><span class="lab">Restore · ${esc(st.name)}</span>${target ?
      `${target.previous ? '<button type="button" class="pad" id="r10p-old">Download previous</button>' : ""}
       <button type="button" class="pad" id="r10p-cancel">Cancel</button>
       <button type="button" class="pad ${target.previous ? "warn" : ""}" id="r10p-confirm">${target.previous ? "Replace" : "Write"} slot ${target.slot + 1}</button>`
      : [1,2,3,4].map(n => `<button type="button" class="pad sm" data-check="${n - 1}" ${dis}>Check slot ${n}</button>`).join("")}</div>`;
  }
  async function load(bytes, src, name, source) {
    clearSource();
    st.busy = "load";
    say("Reading the project...");
    draw();
    try {
      const info = await scan(bytes);
      name = projectName(bytes) || name.replace(/[\\/]/g, "-").replace(/^\.+/, "") || "project";
      st.bytes = bytes; st.src = src; st.name = name; st.source = source;
      st.pats = info.pats.map((p) => ({ num: p.num, steps: p.steps }));
      st.bpm = info.bpm;
      st.sel = new Set(st.pats.map((p) => p.num));
      st.cue = st.pats.length ? st.pats[0].num : 0;
      st.slots[src] = { name, bpm: info.bpm };
      say(st.pats.length ? `${st.pats.length} pattern${st.pats.length === 1 ? "" : "s"} at ${info.bpm} BPM, all picked for export.` : "This project has no pattern with steps, so there is nothing to export.", !st.pats.length);
    } catch (e) {
      pool.stop();
      st.slots[src] = { err: "unreadable" };
      say(sentence(e.message), true);
    }
    st.busy = "";
    draw();
  }
  async function fromFM1(src) {
    if (st.busy) return;
    const slot = src === "cur" ? CURRENT : src - 1;
    clearSource();
    st.busy = "pull";
    st.src = src;
    vu(0);
    draw();
    try {
      if (!device) throw new Error("This page has no MIDI connection to the FM-1.");
      if (!device.connected) { say("Linking to the FM-1..."); await device.connect(); }
      say(src === "cur" ? "Getting the current project from the FM-1..." : `Getting the project saved in slot ${src} from the FM-1...`);
      const bytes = await pullProject(device, slot, { onProgress: (got, len) => vu(got / len) });
      st.busy = "";
      await load(bytes, src, src === "cur" ? "current" : `project ${pad2(src)}`,
        src === "cur" ? "the FM-1's current project" : `slot ${src} of the FM-1`);
    } catch (e) {
      st.busy = "";
      const m = String(e.message || e);
      if (/^empty slot/.test(m)) st.slots[src] = { err: "empty" };
      say(sentence(m), true);
      vu(0);
      draw();
    }
  }
  function openFile() {
    if (st.busy) return;
    const inp = document.createElement("input");
    inp.type = "file";
    inp.accept = ".r10g,application/octet-stream";
    inp.onchange = async () => {
      const f = inp.files && inp.files[0];
      if (!f || st.busy || !root.isConnected) return;
      clearSource(); st.busy = "load"; draw();
      try {
        if (f.size > 65535) throw new Error("This file is too large for an FM-1 project.");
        const bytes = new Uint8Array(await f.arrayBuffer());
        if (!isProject(bytes)) throw new Error("That file is not an r10.groove project (.r10g).");
        await load(bytes, "file", f.name.replace(/\.r10g$/i, ""), `the file ${f.name}`);
      } catch (e) { st.busy = ""; say(sentence(e.message), true); draw(); }
    };
    inp.click();
  }
  const saveBackup = () => st.bytes && download(new Blob([st.bytes], { type: "application/octet-stream" }), `${st.name}.r10g`);

  // ---------------------------------------------------------------------------------------- preview
  function stopPlay() {
    if (!st.play) return;
    try { st.play.src.stop(); } catch { /* (already) */ }
    st.play = null;
    const b = $("#r10p-prev");
    if (b) { b.textContent = "Preview"; b.classList.remove("on"); }
  }
  async function preview() {
    if (st.play) { stopPlay(); return; }
    if (st.busy || !st.cue) return;
    const n = st.cue, key = `${n}|${st.rate}`;
    actx = actx || new AudioContext();
    actx.resume();
    let buf = st.cache.get(key);
    if (!buf) {
      st.busy = "preview";
      draw();
      say(`Rendering ${pn(n)} for the preview...`);
      vu(0);
      try {
        // one loop (made up to where the tracks line up), pre-roll and all: it loops seamlessly as the export's files do
        const opts = { loops: 1, rate: st.rate, master: false, source: "", patterns: [n] };
        await pool.setup(0, `prev|${JSON.stringify(opts)}`, st.bytes, opts);
        vu(0.3);
        const m = await pool.call(0, { op: "master", i: 0 });
        buf = wavToBuffer(actx, m.files.find((f) => f.name.endsWith("master.wav")).data);
        st.cache.set(key, buf);
        if (st.cache.size > 6) st.cache.delete(st.cache.keys().next().value);
        vu(1);
      } catch (e) {
        st.busy = "";
        say(sentence(e.message), true);
        draw();
        return;
      }
      st.busy = "";
      draw();
    }
    const src = actx.createBufferSource();
    src.buffer = buf;
    src.loop = true;
    src.connect(actx.destination);
    src.start();
    st.play = { src, buf, t0: actx.currentTime, n };
    say(`Playing ${pn(n)} (${bankName(n)} on the FM-1), ${(buf.duration).toFixed(1)} seconds a loop. Press STOP to end.`);
    const b = $("#r10p-prev");
    if (b) { b.textContent = "Stop"; b.classList.add("on"); }
    scope();
  }
  function scope() {
    const cv = $("#r10p-scope");
    if (!cv) return;
    const p = st.play, buf = p ? p.buf : null;
    const W = Math.max(60, Math.floor(cv.clientWidth / 2)), H = Math.max(10, Math.floor(cv.clientHeight / 2));
    if (cv.width !== W || cv._b !== buf) {
      cv.width = W; cv.height = H; cv._b = buf; cv._pk = new Float32Array(W);
      if (buf) {
        const d = buf.getChannelData(0), per = d.length / W;
        let mx = 0;
        for (let x = 0; x < W; x++) {
          let m = 0;
          for (let i = Math.floor(x * per); i < Math.floor((x + 1) * per); i += 3) m = Math.max(m, Math.abs(d[i]));
          cv._pk[x] = m; mx = Math.max(mx, m);
        }
        if (mx) for (let x = 0; x < W; x++) cv._pk[x] /= mx;
      }
    }
    const c = cv.getContext("2d"), cs = getComputedStyle(root);
    c.fillStyle = cs.getPropertyValue("--p-lcd") || "#050805";
    c.fillRect(0, 0, W, H);
    const ph = p ? ((actx.currentTime - p.t0) % buf.duration) / buf.duration : -1, px = Math.floor(ph * W);
    for (let x = 0; x < W; x++) {
      const h = Math.max(1, Math.round(cv._pk[x] * (H / 2 - 1)));
      c.fillStyle = x <= px ? "#b5ff3a" : "#2c4a1c";
      c.fillRect(x, (H >> 1) - h, 1, h * 2);
    }
    if (px >= 0) { c.fillStyle = "#ffe860"; c.fillRect(px, 0, 1, H); }
    if (p) requestAnimationFrame(scope);
  }

  // ---------------------------------------------------------------------------------------- export
  let cancel = null;
  async function exportZip(nums, one = false) {   // one: GET Pxx (that pattern's own ZIP)
    if (st.busy || !nums.length) return;
    stopPlay();
    const folder = `${st.name} ${today()}`, zipName = one ? `${folder} ${pn(nums[0])}.zip` : `${folder}.zip`;
    let sink, writable = null;
    if (window.showSaveFilePicker) {   // (browsers with the save picker: straight to disk, no size limit)
      try {
        const h = await window.showSaveFilePicker({ suggestedName: zipName, types: [{ description: "ZIP", accept: { "application/zip": [".zip"] } }] });
        writable = await h.createWritable();
        sink = fileSink(writable);
      } catch (e) {
        if (e.name === "AbortError") return;
        sink = blobSink();
      }
    } else sink = blobSink();
    st.busy = "export";
    let stopped = false, failed = null, clipped = 0, files = 0;
    const waiters = [];
    const kick = () => { while (waiters.length) waiters.shift()(); };
    let user = false;
    const cancelled = () => user;
    cancel = () => { user = true; stopped = true; pool.stop(); kick(); };
    draw();
    vu(0);
    const opts = { loops: st.loops, rate: st.rate, master: st.master, source: `${st.source}, ${stamp()}`, patterns: nums };
    const key = `exp|${JSON.stringify(opts)}`;
    const zip = createZip(sink);
    try {
      say("Setting up the renderer...");
      const info = await pool.setup(0, key, st.bytes, opts);
      zip.add(`${folder}/${st.name}.r10g`, st.bytes);
      zip.add(`${folder}/README.txt`, info.readme);
      files += 2;
      // the jobs: each pattern's master pass, then (as soon as it is in) its stems' passes, first in the queue
      const q = info.pats.map((p) => ({ op: "master", i: p.i, num: p.num, label: "MASTER" }));
      let masters = q.length, done = 0, planned = q.length, perPat = 8;
      const progress = () => vu(done / Math.max(1, planned + masters * perPat));
      const add = (f) => { files++; zip.add(`${folder}/${f.name}`, f.data, f.crc).catch(() => {}); };   // (finish() reports)
      const run = async (k) => {
        try {
          for (;;) {
            if (stopped) return;
            const j = q.shift();
            if (!j) {
              if (!masters) return;
              await new Promise((r) => waiters.push(r));   // (a master pass still out: its stems come)
              continue;
            }
            await job(k, j);
          }
        } catch (e) {
          if (!failed) failed = e;
          stopped = true;
          kick();
        }
      };
      const job = async (k, j) => {
        await pool.setup(k, key, st.bytes, opts);
        say(`Rendering ${pn(j.num)}, ${j.label}...`);
        if (j.op === "master") {
          const m = await pool.call(k, { op: "master", i: j.i });
          masters--;
          clipped += m.clipped;
          m.files.forEach(add);
          const stems = m.plan.map((ps) => ({ op: "pass", i: j.i, num: j.num, ps,
            label: ps.name.slice(4).replace(/\.wav$/, "").replace("/", " · ").toUpperCase() }));
          q.unshift(...stems);
          planned += stems.length;
          perPat = Math.max(1, (planned - (info.pats.length - masters)) / Math.max(1, info.pats.length - masters));
          done++;
          kick();
        } else {
          const r = await pool.call(k, { op: "pass", i: j.i, ps: j.ps });
          clipped += r.clipped;
          add(r.file);
          done++;
        }
        progress();
      };
      await Promise.all(Array.from({ length: pool.n }, (_, k) => run(k)));
      if (failed && !cancelled()) throw failed;
      if (stopped) throw new Error("stopped");
      say("Writing the ZIP file...");
      await zip.finish();
      if (writable) await writable.close(); else download(sink.blob(), zipName);
      vu(1);
      say(`Done. The ZIP holds ${files} files for ${info.pats.length} pattern${info.pats.length === 1 ? "" : "s"}.${clipped ? ` ${clipped} samples went past full scale and clip.` : ""}`, !!clipped);
    } catch (e) {
      try { if (sink.abort) await sink.abort(); } catch { /* (gone) */ }
      say(cancelled() ? "Export stopped. The ZIP was not finished." : sentence(e.message || e), true);
      pool.stop();                     // (a failed pass may leave a worker mid-job)
      vu(0);
    }
    cancel = null;
    st.busy = "";
    draw();
  }

  // ---------------------------------------------------------------------------------------- drawing
  function slotPad(id, lab) {
    const s = st.slots[id], on = st.src === id, live = device && device.connected;
    const dis = st.busy || (id !== "file" && !device);
    const sn = id === "file" ? (on && st.name ? st.name : "open") : s ? (s.err ? s.err : s.name) : live ? "load" : "not linked";
    const sb = s && s.bpm ? `${s.bpm} BPM` : id === "file" ? ".r10g" : "";
    return `<button type="button" class="pad slot ${on ? "on" : ""}" data-src="${id}" ${dis ? "disabled" : ""}>
      <span>${lab}</span><span class="sn">${esc(sn)}</span><span class="sb">${esc(sb)}</span></button>`;
  }
  function draw() {
    const loaded = !!st.bytes && st.pats.length > 0, busy = !!st.busy, has = new Map(st.pats.map((p) => [p.num, p]));
    const sel = [...st.sel].filter((n) => has.has(n)).sort((a, b) => a - b);
    const secs = sel.reduce((t, n) => t + has.get(n).steps * 15 / Math.max(1, st.bpm) * st.loops, 0);
    const banks = loaded ? [0, 1, 2, 3].filter((b) => st.pats.some((p) => (p.num - 1) >> 4 === b)) : [];
    root.innerHTML = `
    <div class="plate stack">
      <div class="row r10p-examples"><span class="lab">Examples</span>${examples.map((x,i) =>
        `<button type="button" class="pad sm" data-example="${i}" ${busy ? "disabled" : ""}>${x.name} · ${x.style} · ${x.bpm} BPM</button>`).join("")}</div>
      <div class="slots">${slotPad("cur", "Current")}${[1, 2, 3, 4].map((k) => slotPad(k, `Slot ${k}`)).join("")}${slotPad("file", "File")}</div>
      <div class="row">
        <div class="lcd r10p-lcd" role="status"><span class="r10p-msg ${st.hot ? "hot" : ""}">${esc(st.msg || (!device ? "Open a file or pick an example. USB transfers need a browser with Web MIDI." : device.connected ? "Pick the current project, one of the four saved slots, or a .r10g file." : "Link the FM-1 to get a project from it, or open a .r10g file."))}</span></div>
        <button type="button" class="pad" id="r10p-save" ${st.bytes && !busy ? "" : "disabled"}>Save .r10g</button>
      </div>
      ${restoreControls()}
      <div class="vu r10p-vu">${"<i></i>".repeat(VU)}</div>
    </div>
    ${loaded ? `<div class="plate stack" ${st.pending ? "inert" : ""}>
      <div class="row spread"><span class="lab">Patterns</span><span class="row">
        <button type="button" class="pad sm" id="r10p-all" ${busy ? "disabled" : ""}>All</button>
        <button type="button" class="pad sm" id="r10p-none" ${busy ? "disabled" : ""}>None</button></span></div>
      ${banks.map((b) => `<div class="bank"><span class="bk">${BANKS[b]}</span><div class="steps16">${Array.from({ length: 16 }, (_, i) => {
        const n = b * 16 + i + 1, p = has.get(n), on = p && st.sel.has(n);
        return `<div class="stp"><span class="led ${on ? "on" : p ? "cool" : ""}"></span><button type="button" class="pad ${on ? "on" : ""} ${st.cue === n ? "cue" : ""}" data-pat="${n}" ${p && !busy ? "" : "disabled"} title="${p ? `${pn(n)} (${bankName(n)} on the FM-1), ${p.steps / 16} bars` : "This pattern has no steps."}">${i + 1}</button></div>`;
      }).join("")}</div></div>`).join("")}
      <div class="ctrls">
        <div class="ctl"><span class="lab">Loops</span><div class="lcdstep"><button type="button" class="pad" id="r10p-ldn" aria-label="Fewer loops" ${busy ? "disabled" : ""}>-</button><div class="lcd">${pad2(st.loops)}</div><button type="button" class="pad" id="r10p-lup" aria-label="More loops" ${busy ? "disabled" : ""}>+</button></div></div>
        <div class="ctl"><span class="lab">Sample rate</span><div class="tog" id="r10p-rate">${[[44100, "44.1 kHz"], [48000, "48 kHz"]].map(([v, l]) => `<button type="button" class="pad ${st.rate === v ? "on" : ""}" data-v="${v}" ${busy ? "disabled" : ""}>${l}</button>`).join("")}</div></div>
        <div class="ctl"><span class="lab">Master FX on stems</span><div class="tog" id="r10p-mst" title="Off: the stems skip the master effects, so together they add up to the mix before them. On: each stem goes through the master effects on its own. master.wav always has them.">${[[false, "Off"], [true, "On"]].map(([v, l]) => `<button type="button" class="pad ${st.master === v ? "on" : ""}" data-v="${v ? 1 : 0}" ${busy ? "disabled" : ""}>${l}</button>`).join("")}</div></div>
      </div>
      <div class="lcd scope"><canvas id="r10p-scope"></canvas></div>
      <div class="row">
        <button type="button" class="pad ${st.play ? "on" : ""}" id="r10p-prev" ${st.cue && (!busy || st.play) ? "" : "disabled"}>${st.play ? "Stop" : "Preview"}</button>
        <button type="button" class="pad" id="r10p-one" ${st.cue && !busy ? "" : "disabled"}>Export ${st.cue ? pn(st.cue) : "P--"}</button>
        <div class="lcd summary"><span>${sel.length}<span class="dim"> PATTERNS</span></span><span>${Math.floor(secs / 60)}:${pad2(Math.round(secs % 60))}<span class="dim"> TOTAL</span></span></div>
        ${st.busy === "export" ? `<button type="button" class="pad warn big" id="r10p-stop">Stop</button>`
          : `<button type="button" class="pad on big" id="r10p-exp" ${sel.length && !busy ? "" : "disabled"}>Export</button>`}
      </div>
    </div>` : ""}`;
    vu(st.prog);
    root.querySelectorAll("[data-src]").forEach((b) => { b.onclick = () => (b.dataset.src === "file" ? openFile() : fromFM1(b.dataset.src === "cur" ? "cur" : Number(b.dataset.src))); });
    root.querySelectorAll("[data-example]").forEach(b => { b.onclick = () => example(examples[+b.dataset.example]); });
    root.querySelectorAll("[data-check]").forEach(b => { b.onclick = () => restore(+b.dataset.check); });
    if (st.pending) {
      const { slot, previous } = st.pending;
      $("#r10p-confirm").onclick = () => restore(slot, true);
      $("#r10p-cancel").onclick = () => { st.pending = null; say("Restore cancelled. Nothing was written."); draw(); };
      if (previous) $("#r10p-old").onclick = () => download(new Blob([previous]), `slot-${slot + 1}-before-${today()}.r10g`);
    }
    $("#r10p-save").onclick = saveBackup;
    if (!loaded) return;
    root.querySelectorAll("[data-pat]").forEach((b) => {
      b.onclick = () => {
        const n = Number(b.dataset.pat);
        if (st.sel.has(n) && st.cue === n) st.sel.delete(n); else st.sel.add(n);
        if (st.cue !== n) stopPlay();
        st.cue = n;
        draw();
      };
    });
    $("#r10p-all").onclick = () => { st.pats.forEach((p) => st.sel.add(p.num)); draw(); };
    $("#r10p-none").onclick = () => { st.sel.clear(); draw(); };
    $("#r10p-ldn").onclick = () => { st.loops = Math.max(1, st.loops - 1); draw(); };
    $("#r10p-lup").onclick = () => { st.loops = Math.min(64, st.loops + 1); draw(); };
    root.querySelectorAll("#r10p-rate .pad").forEach((b) => { b.onclick = () => { st.rate = Number(b.dataset.v); stopPlay(); draw(); }; });
    root.querySelectorAll("#r10p-mst .pad").forEach((b) => { b.onclick = () => { st.master = b.dataset.v === "1"; draw(); }; });
    $("#r10p-prev").onclick = preview;
    $("#r10p-one").onclick = () => exportZip([st.cue], true);
    const ex = $("#r10p-exp");
    if (ex) ex.onclick = () => exportZip(sel);
    const sp = $("#r10p-stop");
    if (sp) sp.onclick = () => cancel && cancel();
    scope();
  }

  const off = device?.onChange?.(() => {
    if (!device.connected && st.pending) { st.pending = null; say("Disconnected. Check the slot again.", true); }
    if (!st.busy) draw();
  });
  const leaving = (e) => { if (st.busy === "restore") { e.preventDefault(); e.returnValue = ""; } };
  window.addEventListener("beforeunload", leaving);
  draw();
  return {
    get busy() { return !!st.busy; },
    unmount() { off?.(); window.removeEventListener("beforeunload", leaving); stopPlay(); pool.stop(); root.remove(); },
  };
}
