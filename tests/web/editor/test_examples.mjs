// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
import assert from "node:assert/strict";
import { writeFile } from "node:fs/promises";
import factory from "../../../build/edit_test/edit.js";
import { loadModel, NV, TV } from "../../../web/site/editor/model.js";
import { projectName } from "../../../web/site/projects/dump.js";
import { sounds } from "../../../web/site/editor/sounds.js";
import { examples, exampleBytes } from "../../../web/site/projects/examples.js";

const m = await loadModel({ factory });
const checked = new Set();
for (let id = 1; id <= 18; id++) {
  m.set(NV.TRACK, TV.ENGINE, 1, 0, -1, id);
  const tr = m.tracks()[1];
  if (tr.engine !== id || tr.midi) continue;
  for (const [name, values] of sounds[tr.name]) {
    assert.equal(m.applySound(1, id, values).code, 1, name);
    assert.deepEqual(m.page(0,1).banks.flatMap(b => b.cells).filter(c => c.label && c.id < 16).map(c => c.v), values);
    checked.add(name);
  }
}
assert.equal(checked.size, 32);
assert.ok(m.applySound(1, 3, [1]).code < 0);
assert.ok(m.applySound(1, 18, [255]).code < 0);
for (const x of examples) {
  const bytes = await exampleBytes(x, factory);
  assert.equal(new DataView(bytes.buffer).getUint16(4,true),25);
  assert.equal(projectName(bytes), x.name);
  assert.ok(bytes.length > 4004);
  await writeFile(`build/edit_test/${x.name}.r10g`, bytes);
}
console.log(`examples: ${checked.size} sounds and ${examples.length} projects`);
