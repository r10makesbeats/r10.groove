// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { spawnSync } from "node:child_process";
import factory from "../../../build/wasm_test/wasm/render.js";
import { openRenderer } from "../../../web/site/projects/render_core.js";
import { inspectSlot, restoreProject } from "../../../web/site/projects/restore.js";
import { dumpFrames, unpack7, get35, RG, DUMP, TEXT } from "../../../web/site/projects/dump.js";
const renderer = await openRenderer(factory);
const validate = bytes => renderer.setup(bytes, { loops: 1 });
const bytes = Uint8Array.from(readFileSync("build/wasm_test/starter.r10g"));

class Fake {
  connected = true;
  name = "r10.groove 1.0.0-RC1";
  sent = [];
  onSysex(f) { this.f = f; return () => { this.f = null; }; }
  send(d) {
    const text = s => this.f?.(Uint8Array.of(240,...RG,TEXT,...new TextEncoder().encode(s),247));
    const ack = line => text("restore: " + line);
    if (d[4] === DUMP) {
      if (this.unreadable) return text("dump: unreadable slot " + (d[5] + 1));
      if (!this.previous) return text("dump: empty slot " + (d[5] + 1));
      for (const frame of dumpFrames(this.previous, this.slot ?? d[5])) this.f(frame);
      return;
    }
    this.sent.push(d[5]);
    if (this.timeout) return;
    if (this.playing) return ack("stop first");
    switch (d[5]) {
    case 0: this.rx = []; return ack("ready " + get35(d, 7));
    case 1: this.rx.push(...unpack7(d.slice(11, -1))); return ack("got " + this.rx.length);
    case 2:
      this.previous = Uint8Array.from(this.rx);
      if (this.mismatch) this.previous[8] ^= 1;
      if (!this.lost) ack("done slot 2");
    }
  }
}
// An occupied slot that failed its checksum must never look available for replacement.
const damaged = Object.assign(new Fake(), { unreadable: true });
await assert.rejects(inspectSlot(damaged, 1), /unreadable slot 2/);
await assert.rejects(restoreProject(damaged, 1, bytes, null, validate), /unreadable slot 2/);
assert.deepEqual(damaged.sent, []);
const dev = new Fake();
assert.equal(await inspectSlot(dev, 1), null);
await restoreProject(dev, 1, bytes, null, validate);
assert.deepEqual(dev.previous, bytes);
dev.sent = [];
await assert.rejects(restoreProject(dev, 1, bytes, null, validate), /changed/);
await restoreProject(dev, 1, bytes, bytes, validate);
assert.deepEqual(dev.sent, []); // unchanged, no flash wear
dev.slot = 0;
await assert.rejects(inspectSlot(dev, 1), /Unexpected slot/);
for (const [flags, pattern] of [[{ playing: true }, /Stop playback/], [{ lost: true }, /unverified/],
  [{ mismatch: true }, /differs/], [{ timeout: true }, /did not answer/], [{ name: "r10.groove 0.5.14" }, /1.0.0/]]) {
  const d = Object.assign(new Fake(), flags);
  await assert.rejects(restoreProject(d, 1, bytes, null, validate, undefined, 20), pattern);
  if (flags.playing || flags.timeout) assert.equal(d.sent.at(-1), 3);
  if (flags.lost || flags.mismatch) assert.equal(d.sent.at(-1), 2);
}

// Same current-format bytes minus the v25 name give a v24 file, which must stay readable.
const old = Uint8Array.from([...bytes.slice(0,3996), ...bytes.slice(4004)]);
old[4] = 24;
new DataView(old.buffer).setUint16(6, 43996, true);
assert.ok(validate(old).pats.length);
const variants = [[4004,0], [bytes.length - 1, 127], [bytes.length - 1, 63]];
for (const [off, value] of variants) {
  const bad = bytes.slice(); bad[off] = value;
  const d = new Fake();
  await assert.rejects(restoreProject(d, 1, bad, null, validate), /project/);
  assert.deepEqual(d.sent, []);
}
const cli = spawnSync("python3", ["-c", `
from tools.export_project import validate_backup
from pathlib import Path
b = bytearray(Path("build/wasm_test/starter.r10g").read_bytes())
validate_backup(b)
for off, value in [(4004, 0), (-1, 127), (-1, 63)]:
    bad = b.copy()
    bad[off] = value
    try:
        validate_backup(bad)
    except SystemExit as e:
        assert "cannot validate" in str(e)
    else:
        raise AssertionError("invalid project accepted")
`], { encoding: "utf8" });
assert.equal(cli.status, 0, cli.stderr);
console.log("restore: verified readback, stale/playing, disconnects, legacy import and damaged bank refusals OK");
