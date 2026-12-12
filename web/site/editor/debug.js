// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The editor link's test page (debug.html): session.js and model.js on a real FM-1 with the plainest of views. Not
// the editor's UI: a proof that the link, the copy and the edits work end to end.
import { device } from "../device.js";
import { loadModel, PID } from "./model.js";
import { createSession } from "./session.js";

const $ = (s) => document.querySelector(s);
const log = (t) => { const l = $("#log"); l.textContent = `${new Date().toLocaleTimeString()} ${t}\n` + l.textContent.slice(0, 6000); };
let s = null, track = 0, follow = null;

function draw() {
  if (!s || !s.state.synced) return;
  const m = s.model, tracks = m.tracks(), g = m.grid(), pats = m.patterns(), mix = m.mixer();
  $("#pats").innerHTML = pats.list.map((p) => `<button class="pat${p.i === g.pat ? " on" : ""}${p.empty ? "" : " used"}" data-p="${p.i}">${p.name}</button>`).join("");
  let h = "";
  for (const t of g.tracks) {
    const tr = tracks[t.t], steps = follow?.ed?.steps?.[t.t] ?? -1;
    for (const ln of t.lanes) {
      const name = tr.kit ? `${t.t + 1} ${tr.sounds[ln.sound]?.name || ""}` : `${t.t + 1} ${tr.name}`;
      h += `<div class="row"><button class="trk${t.t === track ? " on" : ""}" data-t="${t.t}" data-s="${Math.max(0, ln.sound)}">${name}</button>`;
      for (let i = 0; i < t.len; i++)
        h += `<button class="st${ln.trig[i] === "1" ? " t" : ""}${i === steps ? " ph" : ""}" data-t="${t.t}" data-s="${Math.max(0, ln.sound)}" data-i="${i}" title="${i + 1}"></button>`;
      h += "</div>";
      if (!tr.kit) break;
    }
  }
  $("#grid").innerHTML = h;
  $("#lv").textContent = mix[track].rows[0].text;
}

$("#grid").addEventListener("click", async (e) => {
  const b = e.target.closest("button");
  if (!b || !s) return;
  if (b.dataset.i !== undefined) {
    const r = await s.toggle(+b.dataset.t, +b.dataset.s, +b.dataset.i);
    log(`step ${+b.dataset.i + 1} of track ${+b.dataset.t + 1}: ${r.code === 0 ? "done" : r.text}`);
  } else {
    track = +b.dataset.t;
    const r = await s.select(track, +b.dataset.s);
    log(`track ${track + 1} selected: ${r.code === 0 ? "done" : r.text}`);
  }
  draw();
});
$("#pats").addEventListener("click", async (e) => {
  const b = e.target.closest("button[data-p]");
  if (!b || !s) return;
  const r = await s.pick(+b.dataset.p);
  log(`pattern ${b.textContent}: ${r.code === 0 ? "picked (queued while playing)" : r.text}`);
});
const level = async (d) => {
  if (!s) return;
  const v = s.model.mixer()[track].rows[0].v + d;
  const r = await s.param(track, 0, PID.VOL, -1, v);
  log(`track ${track + 1} LEVEL ${v}: ${r.code === 0 ? "done" : r.text}`);
  draw();
};
$("#lvdn").addEventListener("click", () => level(-4));
$("#lvup").addEventListener("click", () => level(4));
$("#play").addEventListener("click", () => s && s.play(!(follow && follow.playing)));
$("#undo").addEventListener("click", async () => { if (s) log(`undo: ${(await s.undo()).text || "done"}`); });

$("#link").addEventListener("click", async () => {
  try {
    await device.connect();
  } catch (e) { $("#status").textContent = e.message; return; }
  const model = await loadModel();
  if (s) s.close(true);
  s = createSession({ device, model });
  s.on("state", (x) => {
    $("#status").textContent = x.status === "readonly" ? "This FM-1 cannot be edited from here: UPDATE it to r10.groove 0.5.11."
      : `${x.status}${x.text ? ` (firmware ${x.text})` : ""}`;
    log(`state ${x.status}${x.reason ? " " + x.reason : ""}`);
  });
  s.on("synced", () => { log("copy of the FM-1 ready"); draw(); });
  s.on("changed", (c) => { log(`changed: ${c.regions.map((r) => ["sounds", "pattern", "bank"][r]).join(", ")}`); draw(); });
  s.on("notice", (n) => log(`notice: ${n.text}`));
  s.on("follow", (f) => {
    const was = follow?.ed?.track;
    follow = f;
    if (f.ed && f.ed.track !== was) { track = f.ed.track; draw(); }
    for (const el of document.querySelectorAll(".st.ph")) el.classList.remove("ph");
    if (f.ed) f.ed.steps.forEach((st, t) => { const el = document.querySelector(`.st[data-t="${t}"][data-i="${st}"]`); if (el) el.classList.add("ph"); });
  });
  const st = await s.connect();
  const fp = s.model.fingerprint();
  $("#fp").textContent = `fingerprint ${Array.from(fp.subarray(0, 12), (b) => b.toString(16).padStart(2, "0")).join(" ")} .. (${st.status})`;
});
