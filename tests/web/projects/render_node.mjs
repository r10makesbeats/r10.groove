// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The PROJECTS panel's renderer (web/site/projects/render_core.js over tools/build_wasm.sh's render.js) run in Node,
// writing the tree the desktop tool writes (README.txt, P01/master.wav, P01/pattern.mid, the stems): for comparing
// with app/build/host/r10.groove_render (tests/web/projects/test_wasm_render.sh).
//   node tests/web/projects/render_node.mjs WASM_DIR PROJECT.r10g OUTDIR [--loops N] [--master on|off]
//        [--rate 44100|48000] [--source TEXT] [--patterns 1,3]
import fs from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";
import { openRenderer } from "../../../web/site/projects/render_core.js";

const [wasmDir, file, outDir, ...rest] = process.argv.slice(2);
if (!outDir) {
  console.error("usage: render_node.mjs WASM_DIR PROJECT.r10g OUTDIR [--loops N] [--master on|off] [--rate R]");
  process.exit(2);
}
const o = { loops: 4, rate: 44100, master: false, source: "" };
let want = null;
for (let i = 0; i < rest.length; i += 2) {
  const [k, v] = [rest[i], rest[i + 1]];
  if (k === "--loops") o.loops = Number(v);
  else if (k === "--master") o.master = v === "on";
  else if (k === "--rate") o.rate = Number(v);
  else if (k === "--source") o.source = v;
  else if (k === "--patterns") want = new Set(v.split(",").map(Number));
  else { console.error(`render_node: ${k}?`); process.exit(2); }
}
const { default: createRenderer } = await import(pathToFileURL(path.resolve(wasmDir, "render.js")).href);
const write = (name, data) => {
  const p = path.join(outDir, name);
  fs.mkdirSync(path.dirname(p), { recursive: true });
  fs.writeFileSync(p, data);
};
const r = await openRenderer(createRenderer);
const t0 = performance.now();
const info = r.setup(new Uint8Array(fs.readFileSync(file)), { ...o, patterns: want ? [...want] : null });
write("README.txt", info.readme);
for (const p of info.pats) {
  const a = performance.now();
  const m = r.master(p.i);
  const tm = performance.now() - a;
  for (const f of m.files) write(f.name, f.data);
  for (const ps of m.plan) {
    const f = r.pass(p.i, ps);
    write(f.name, f.data);
  }
  console.log(`P${String(p.num).padStart(2, "0")}: ${p.steps / 16} bars, master pass ${(tm / 1000).toFixed(2)} s, ` +
    `${m.plan.length} stem passes, ${((performance.now() - a) / 1000).toFixed(2)} s in all`);
}
console.log(`render_node: ${info.pats.length} patterns, ${((performance.now() - t0) / 1000).toFixed(2)} s`);
