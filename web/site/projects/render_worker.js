// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// A render worker of the PROJECTS panel: one single-threaded instance of the export's renderer (render.js +
// render.wasm, tools/build_wasm.sh, beside this file) driven by render_core.js. The panel runs a few of these side by
// side (no SharedArrayBuffer needed: GitHub Pages sends no COOP / COEP headers). Messages, each answered once with
// { id, ok, ... } or { id, error }:
//   { op: "setup", bytes, opts }   -> { pats, bpm, readme }     (opts: render_core.js setup's)
//   { op: "master", i }            -> { files: [{ name, data, crc }], plan, clipped }
//   { op: "pass", i, ps }          -> { file: { name, data, crc }, clipped }
import createRenderer from "./render.js";
import { openRenderer } from "./render_core.js";
import { crc32 } from "./dump.js";

let r = null, last = null;            // last setup, to set a fresh instance up again after an error

async function renderer() {
  if (!r || r.broken) {
    r = await openRenderer(createRenderer);
    if (last) r.setup(last.bytes, last.opts);
  }
  return r;
}
const own = (d) => (d.byteOffset || d.byteLength !== d.buffer.byteLength ? d.slice() : d);   // (transferable alone)
const withCrc = (f) => ({ name: f.name, data: own(f.data), crc: crc32(f.data) });

self.onmessage = async ({ data: m }) => {
  try {
    const x = await renderer();
    if (m.op === "setup") {
      last = { bytes: m.bytes, opts: m.opts };
      const info = x.setup(m.bytes, m.opts);
      self.postMessage({ id: m.id, ok: true, ...info });
    } else if (m.op === "master") {
      const res = x.master(m.i), files = res.files.map(withCrc);
      self.postMessage({ id: m.id, ok: true, files, plan: res.plan, clipped: res.clipped },
        files.map((f) => f.data.buffer));
    } else if (m.op === "pass") {
      const res = x.pass(m.i, m.ps), file = withCrc(res);
      self.postMessage({ id: m.id, ok: true, file, clipped: res.clipped }, [file.data.buffer]);
    } else {
      throw new Error(`no op ${m.op}`);
    }
  } catch (e) {
    self.postMessage({ id: m.id, error: String(e && e.message || e) });
  }
};
