// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The PROJECTS panel's DUMP reading (web/site/projects/dump.js) without an FM-1: a dump synthesized the FM-1's way, a
// captured one (build/tests/host/backup/dump.syx, the host simulator's own xfer.c: tools/test.sh export makes it) read
// against tools/export_project.py's reading, refusals, a broken CRC, pullProject over a fake device.
//   node tests/web/projects/test_dump.mjs
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { Pool } from "../../../web/site/projects/projects.js";
import * as D from "../../../web/site/projects/dump.js";

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../../..");
let fails = 0, n = 0;
const ok = (c, what) => { n++; if (!c) { fails++; console.log(`FAIL ${what}`); } };
const eq = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

// the request: F0 7D 52 47 04 src F7
ok(eq(Array.from(D.dumpRequest(D.CURRENT)), [0xF0, 0x7D, 0x52, 0x47, 0x04, 0x7F, 0xF7]), "request current");
ok(eq(Array.from(D.dumpRequest(2)), [0xF0, 0x7D, 0x52, 0x47, 0x04, 0x02, 0xF7]), "request slot 3");

// 7-bit packing and numbers round trip; CRC-32 check value
const rnd = new Uint8Array(1000).map((_, i) => (i * 2654435761 >>> 13) & 255);
ok(eq(Array.from(D.unpack7(Uint8Array.from(D.pack7(rnd)))), Array.from(rnd)), "pack7 round trip");
ok(D.pack7(rnd).every((b) => b < 128), "pack7 7-bit");
for (const v of [0, 1, 127, 128, 0xDEADBEEF, 0xFFFFFFFF]) ok(D.get35(D.u35(v), 0) === v, `u35 ${v}`);
ok(D.crc32(new TextEncoder().encode("123456789")) === 0xCBF43926, "crc32 check value");

// a synthesized dump: a project-like blob in 196-byte pieces, fed with and without F0 / F7, pieces out of order
const proj = new Uint8Array(5003).map((_, i) => (i * 40503 + 7) & 255);
proj.set(D.MAGIC, 0);
// Two exports of Current within a minute can share every option and the source label.
// Only worker zero sees the intervening project scan. The other workers must switch too.
{
  const pool = new Pool(), workers = [{}, {}], second = proj.slice();
  second[12] ^= 1;
  pool.worker = i => workers[i];
  pool.call = async (i, { bytes }) => ({ crc: D.crc32(bytes) });
  const first = await pool.setup(1, "same options", proj, {});
  ok(await pool.setup(1, "same options", proj, {}) === first, "reuse one project across its passes");
  await pool.setup(0, "scan", second, {});
  const master = await pool.setup(0, "same options", second, {});
  const stem = await pool.setup(1, "same options", second, {});
  ok(stem.crc === master.crc && stem.crc !== first.crc, "fresh project on every render worker");
}

{
  const d = D.createDump();
  for (const f of D.dumpFrames(proj, D.CURRENT)) d.feed(f);
  ok(d.done && !d.error && eq(Array.from(d.bytes), Array.from(proj)), "synthesized dump");
  const e = D.createDump(), fr = D.dumpFrames(proj, 1);
  const mid = fr.slice(1, -1).reverse().map((f) => f.subarray(1, f.length - 1));   // (no F0 / F7, backwards)
  [fr[0], ...mid, fr[fr.length - 1]].forEach((f) => e.feed(f));
  ok(e.done && eq(Array.from(e.bytes), Array.from(proj)), "pieces out of order, bare frames");
}
{
  const fr = D.dumpFrames(proj, D.CURRENT), d = D.createDump();
  fr[3][20] ^= 0x01;                                   // a flipped bit in a piece
  fr.forEach((f) => d.feed(f));
  ok(!d.done && /checksum/.test(d.error), "a broken piece fails the CRC (the checksum)");
  const g = D.createDump(), notp = proj.slice();
  notp[0] = 0;
  D.dumpFrames(notp, 0).forEach((f) => g.feed(f));
  ok(!g.done && /not an r10.groove/.test(g.error), "not a project");
}
{
  const d = D.createDump(), t = new TextEncoder().encode("dump: empty slot 2");
  ok(d.feed(Uint8Array.of(0xF0, 0x7D, 0x52, 0x47, 0x10, ...t, 0xF7)) && d.error === "dump: empty slot 2", "refusal");
  ok(!D.createDump().feed(Uint8Array.of(0xF0, 0x7D, 0x53, 0x52, 0x10, 0x41, 0xF7)), "other frames ignored");
  ok(!D.createDump().feed(Uint8Array.of(0xF0, 0x7D, 0x52, 0x47, 0x01, 0, 0, 0xF7)), "telemetry ignored");
}

// a captured dump (the firmware's own frames from the host simulator), against export_project.py's reading
const syx = path.join(ROOT, "build/tests/host/backup/dump.syx");
if (fs.existsSync(syx)) {
  const raw = fs.readFileSync(syx), d = D.createDump();
  for (let i = 0; ;) {
    const a = raw.indexOf(0xF0, i);
    if (a < 0) break;
    const b = raw.indexOf(0xF7, a);
    if (b < 0) break;
    d.feed(raw.subarray(a, b + 1));
    i = b + 1;
  }
  ok(d.done && !d.error && D.isProject(d.bytes), "captured dump");
  try {
    const py = execFileSync("python3", ["-c",
      "import sys; sys.path.insert(0, 'tools'); import export_project as e; sys.stdout.buffer.write(e.from_syx(sys.argv[1]))",
      syx], { cwd: ROOT, maxBuffer: 1 << 26 });
    ok(eq(Array.from(py), Array.from(d.bytes)), "captured dump = export_project.py's bytes");
    console.log(`  captured dump: ${d.bytes.length} bytes, the same as export_project.py's`);
  } catch (e) {
    console.log(`  (export_project.py not run: ${e.message.split("\n")[0]})`);
  }
} else {
  console.log("  (no build/tests/host/backup/dump.syx: tools/test.sh export makes it; skipped)");
}

// pullProject over a fake device: answers the request with the frames, one retry after a dump that breaks off
{
  const subs = new Set();
  let asks = 0;
  const device = {
    connected: true,
    onSysex(cb) { subs.add(cb); return () => subs.delete(cb); },
    send(msg) {
      ok(msg[4] === 0x04 && msg[5] === 2, "pull sends DUMP slot 3");
      asks++;
      const fr = D.dumpFrames(proj, 2);
      const send = asks === 1 ? fr.slice(0, 3) : fr;   // (the first one breaks off)
      setTimeout(() => send.forEach((f) => [...subs].forEach((cb) => cb(f))), 1);
    },
  };
  const got = await D.pullProject(device, 2, { timeout: 50 });
  ok(asks === 2 && eq(Array.from(got), Array.from(proj)), "pullProject retries and gets the bytes");
  const refuse = {
    onSysex(cb) { subs.clear(); subs.add(cb); return () => subs.delete(cb); },
    send() { setTimeout(() => [...subs].forEach((cb) => cb(Uint8Array.of(0xF0, 0x7D, 0x52, 0x47, 0x10, ...new TextEncoder().encode("dump: empty slot 4"), 0xF7))), 1); },
  };
  let err = "";
  try { await D.pullProject(refuse, 3, { timeout: 50 }); } catch (e) { err = e.message; }
  ok(err === "empty slot 4", "pullProject passes a refusal on");
}

console.log(`test_dump: ${n - fails}/${n} ok`);
process.exit(fails ? 1 : 0);
