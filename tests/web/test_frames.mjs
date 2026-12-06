// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The remote page's frames (web/site/remote/frames.js: the local page and the site's REMOTE pad share it) against fm1-base's tools/fm1_remote.py: the same commands must
// give the same bytes. Also the answers' parsers and the screen mirror's decoder, on frames made here.
//   node tests/web/test_frames.mjs        (needs python3; fm1-base is only read)
import { execFileSync } from "node:child_process";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import * as F from "../../web/site/remote/frames.js";

const here = dirname(fileURLToPath(import.meta.url));
let fails = 0, checks = 0;
const eq = (what, got, want) => {
  checks++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { fails++; console.log(`FAIL ${what}\n  got  ${g}\n  want ${w}`); }
};

// 1. the commands, byte for byte with fm1_remote.py
const LINES = [
  "press FX", "release FX", "tap PLAY", "tap REC", "tap OCT-", "tap OCT+", "press HOME tapkey 6 tapkey 7 release HOME",
  "press SEL press SAVE release SEL release SAVE", "key 0 down", "key 0 down key 26 down key 0 up key 26 up",
  "tapkey 13", "tapkey 26", "turn SELECT 1", "turn ALGO -1", "turn PRESET 63", "turn K1 64", "turn K2 -100",
  "turn K3 200", "turn K4 -63", "master 0", "master 2048", "master 4096", "master 5000", "master -3", "master pot",
  "release-all", "listen", "screen", "log", "crashes", "crashes --clear", "stats", "stats --clear",
  "press FX key 0 down wait 2000 key 0 up release FX wait 2000 log",
  "tap PLAY press HOME tapkey 6 tapkey 7 tapkey 9 tapkey 11 release HOME wait 800 screen log crashes",
];
const py = JSON.parse(execFileSync("python3", [join(here, "remote_frames.py"), ...LINES], { encoding: "utf8", stdio: ["ignore", "pipe", "ignore"] }));
for (const line of LINES) {
  const js = F.compile(line.split(/\s+/)).flatMap(F.stepFrames);
  eq(`"${line}"`, js, py[line]);
}

// 2. answers
eq("hello", F.classify([0xF0, 0x7D, 0x53, 0x52, 1, 1, ...Buffer.from("r10.groove 0.1.3\0https://x/w.json"), 0xF7]),
   { kind: "hello", name: "r10.groove 0.1.3", words: "https://x/w.json" });
eq("hello echo", F.classify(F.srHelloFrame()).kind, "echo");
eq("say", F.classify([0xF0, 0x7D, 0x53, 0x52, 16, 1, ...Buffer.from("PLAYING"), 0xF7]), { kind: "say", flags: 1, text: "PLAYING" });
eq("log", F.classify([0xF0, 0x7D, 0x4C, 0x47, ...Buffer.from("end"), 0xF7]), { kind: "log", text: "end" });
eq("ack", F.classify([0xF0, 0x7D, 0x4C, 0x43, 3, 0xF7]), { kind: "ack", op: 3 });
eq("other", F.classify([0xF0, 0x41, 0x10, 0xF7]), null);
eq("groove cores", F.grooveLine("groove cores 2 at start 2 gave_up 0 bad 0"), { cores: 2, coresAtStart: 2, gaveUp: 0, bad: 0 });
eq("groove cpu", F.grooveLine("groove cpu 41 xruns 3 est 38/35"), { cpu: 41, xruns: 3, est0: 38, est1: 35 });
eq("groove jobs", F.grooveLine("groove jobs 1200 redo 0"), { jobs: 1200, redo: 0 });
eq("groove c2", F.grooveLine("groove c2 30 stk 512 voices 9"), { c2: 30, stk: 512, voices: 9 });
eq("not groove", F.grooveLine("supply 5v 4980"), null);
const cr = F.parseCrashes(["crash 1/1 n 3 vec 1c pc 00012A40 rets 00012A10 sp 0001F000 ms 5123 emu 0 dbg 0 psr 0 build ABCD seq 7",
                           "stk 1/1 main 1024 irq 512 c1 -1 guard 0", "end 1"]);
eq("crash parse", [cr.end, cr.recs.length, cr.recs[0].count, cr.recs[0].pc, cr.recs[0].stk.main], [1, 1, 3, 0x12A40, 1024]);
eq("crash format", F.formatCrash(cr.recs[0])[0], "crash 1/1: n 3 vec 0x1c pc 00012A40 rets 00012A10");
const st = F.parseStats(["stat 1/1 seq 4 up 3720 build 1 flags 5 boots 2 crashes 0 late 0 maxus 900 gap 0 lock 0 pass 1 prog 0 cpu2 1 bt 0 wifi 0",
                         "stk 1/1 main 900 irq 400 ever main 800 irq 300 c1 200", "app 1/1 cpu 40 xr 0", "end 1"]);
eq("stats parse", [st.end, st.recs[0].up, st.recs[0].flags, st.recs[0].ever.c1, st.recs[0].app.cpu], [1, 3720, 5, 200, 40]);
eq("stats format", F.formatStats(st.recs[0]).slice(0, 37), "stat 1/1 seq 4 up 1:02 [periodic,play");

// 3. the mirror: pack7 round trip, a hello, a fill and a coded rect (mirror.c's pixel code) read back
const bytes = Array.from({ length: 300 }, (_, i) => (i * 37 + 11) & 255);
eq("pack7 round trip", F.unpack7(F.pack7(bytes)).slice(0, 300), bytes);
eq("pack7 is 7-bit", F.pack7(bytes).every((b) => b < 128), true);
eq("mirror request", F.classify(F.mirrorRequest(1)).kind, "mirror");
const got = { rects: [], hello: null, input: null };
const M = F.createMirror({ rect: (...r) => got.rects.push(r), hello: (h) => (got.hello = h), input: (s) => (got.input = s) });
M.feed(F.mirrorFrame(F.MR_REQ, [5, 1, 239, 239]));
eq("mirror hello", got.hello, { version: 5, on: true, w: 240, h: 240 });
M.feed(F.mirrorFrame(F.MR_FILL, [0, 0, 240, 2, 0, 0xF8, 0x00]));
eq("mirror fill", [M.screen[0], M.screen[239 + 240]], [0xF800, 0xF800]);
// a 4 x 2 rect: 3 px 0x07E0 (new colour, n = 2), 1 px 0x001F (new), 1 px of cache[hash(0x07E0)], 3 more (run, n = 2)
const h = (c) => (Math.imul(c, 40503) >>> 10) & 63;
const code = [0xC0 | 2, 0x07, 0xE0, 0xC0 | 0, 0x00, 0x1F, 0x80 | h(0x07E0), 2];
M.feed(F.mirrorFrame(F.MR_RECT, [10, 20, 4, 2, 1, ...code]));
eq("mirror rect", Array.from([0, 1, 2, 3, 240, 241, 242, 243], (o) => M.screen[20 * 240 + 10 + o]),
   [0x07E0, 0x07E0, 0x07E0, 0x001F, 0x07E0, 0x07E0, 0x07E0, 0x07E0]);
eq("mirror rect bad", M.stats.bad, 0);
const bad = F.mirrorFrame(F.MR_RECT, [10, 20, 4, 2, 2, ...code]);
bad[bad.length - 2] ^= 1;
M.feed(bad);
eq("mirror checksum", M.stats.bad, 1);
eq("rgb565", F.rgb565(0xFFFF), [255, 255, 255]);

// 4. r10.groove's telemetry (docs/REMOTE.md § Telemetry, app/src/core/remote.c): a frame made by its layout reads back
const tb = [1, 41, 30, 38, 35, 5, 0, 2, ...[1, 0, 2, 0, 0, 0, 3, 1], ...[0, 0, 1, 2, 3, 4, 5, 6], ...Array(8).fill(10), 6, 7, 8,
            36, 0, 79, 1, 70, 0, 3, 42];
const tf = F.classify(F.rgFrame(F.RG_TELEMETRY, ...tb));
const t = F.parseTelemetry(tf.body);
eq("telemetry", [tf.kind, t.cpu, t.xruns, t.cores, t.voices[2], t.engines[7], t.out, t.sends], ["app", [41, 30], 5, 2, 2, 6, 6, [7, 8]]);
eq("telemetry 0.1.4", [t.sheds, t.ratio, t.playing, t.bench, t.mirror], [36, [2.07, 0.7], true, 42, false]);
eq("telemetry short", F.parseTelemetry(tb.slice(0, 35)), null);
// version 2 (12 tracks): the same values, the per-track runs 12 long
const tb2 = [2, 41, 30, 38, 35, 5, 0, 2, ...[1, 0, 2, 0, 0, 0, 3, 1, 0, 0, 0, 4], ...[0, 0, 1, 2, 3, 4, 5, 6, 9, 10, 15, 7],
             ...Array(12).fill(10), 6, 7, 8, 36, 0, 79, 1, 70, 0, 3, 42];
const t2 = F.parseTelemetry(F.classify(F.rgFrame(F.RG_TELEMETRY, ...tb2)).body);
eq("telemetry v2", [t2.voices.length, t2.voices[11], t2.engines[10], t2.out, t2.sends, t2.sheds, t2.bench],
   [12, 4, 15, 6, [7, 8], 36, 42]);
eq("telemetry v2 short", F.parseTelemetry(tb2.slice(0, 54)), null);
// version 3 (0.2.6): version 2's bytes, then the stage profile (not the page's): read as version 2
const t3 = F.parseTelemetry(F.classify(F.rgFrame(F.RG_TELEMETRY, 3, ...tb2.slice(1), 5, 43, 0, 2, 0, 19,
                                                  ...Array(76).fill(1))).body);
eq("telemetry v3", [t3.voices.length, t3.voices[11], t3.sheds, t3.bench], [12, 4, 36, 42]);
const t4 = F.parseTelemetry(F.classify(F.rgFrame(F.RG_TELEMETRY, 4, ...tb2.slice(1), 5, 43, 0, 2, 0, 19,
                                                  ...Array(76).fill(1), 12, ...Array(84).fill(2))).body);
eq("telemetry v4", [t4.voices.length, t4.voices[11], t4.sheds, t4.bench], [12, 4, 36, 42]);
// 5. the bench's rows (app/src/core/bench.c bench_row)
eq("bench row eng", F.parseBenchRow("eng VA m0 r44 v1 pm 33.1 c2 40.2"), { name: "eng VA m0 r44 v1", pm: 33.1, c2: 40.2 });
eq("bench row fx", F.parseBenchRow("fx SAT typ mono pm 0.3"), { name: "fx SAT typ mono", pm: 0.3, c2: null });
eq("bench row c2 job", F.parseBenchRow("c2 job pm 0.4"), { name: "c2 job", pm: 0.4, c2: null });
eq("bench row off", F.parseBenchRow("c2 job off"), { name: "c2 job off", pm: null, c2: null });
eq("bench own lines", [F.parseBenchRow("bench start items 373"), F.parseBenchRow("bench: stop first")], [null, null]);
eq("bench frame", F.benchRequest(), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0xF7]);
eq("bench frame core 2", F.benchRequest(true), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0x01, 0xF7]);
// 0.2.9: some kinds only (a mask after the flags: song 13, live 18, livex 19), a slot's load, the live rows
eq("bench frame only", F.benchRequest(false, "live,livex,song"), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0x00, 0x00, 0x40, 0x30, 0xF7]);
eq("bench frame only core 2", F.benchRequest(true, ["pool", "mixn"]), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0x01, 0x01, 0x00, 0x02, 0xF7]);
eq("bench frame only nothing known", F.benchRequest(false, "nope"), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0xF7]);
eq("load frame", F.loadRequest(2), [0xF0, 0x7D, 0x52, 0x47, 0x06, 0x02, 0xF7]);
// 0.2.10: a pattern picked first (after the mask), the noteon kind (bit 20), its rows
eq("bench frame pattern", F.benchRequest(false, "live,noteon", 2), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0x00, 0x00, 0x00, 0x50, 0x02, 0xF7]);
eq("bench frame pattern alone", F.benchRequest(true, null, 17), [0xF0, 0x7D, 0x52, 0x47, 0x03, 0x01, 0x00, 0x00, 0x00, 0x11, 0xF7]);
eq("bench row noteon", F.parseBenchRow("noteon KEYS pm 31.2 warm 12.1 cyc 65180"), { name: "noteon KEYS", pm: 31.2, c2: null });
eq("bench row noteon part", F.parseBenchRow("noteon KEYS part lane pm 9.4 cyc 19640"), { name: "noteon KEYS part lane", pm: 9.4, c2: null });
eq("bench row live worst", F.parseBenchRow("live LOWLAT worst begin 12 seq 9 split 14 disp 359"),
   { name: "live LOWLAT worst begin 12 seq 9 split 14 disp 359", pm: null, c2: null });
eq("bench row live stage", F.parseBenchRow("live LOWLAT c2 voices pm 570.2 max 1100.3"),
   { name: "live LOWLAT c2 voices", pm: 570.2, c2: null });
eq("bench row live spread", F.parseBenchRow("livex POWER pm 1050.3 p50 1010 p90 1300 p99 1580 max 1620"),
   { name: "livex POWER", pm: 1050.3, c2: null });
eq("bench row live late", F.parseBenchRow("live LOWLAT late 850 of 1723 xr 800"),
   { name: "live LOWLAT late 850 of 1723 xr 800", pm: null, c2: null });
// 0.2.13: the debt valve's row, and a livex the valve muted (no pm: the name is the whole line)
eq("bench row live valve", F.parseBenchRow("live LOWLAT valve debt 540 admit 12 fast 3 deep 0 mute 0"),
   { name: "live LOWLAT valve debt 540 admit 12 fast 3 deep 0 mute 0", pm: null, c2: null });
eq("bench row livex abort", F.parseBenchRow("livex LOWLAT abort blk 37 debt 2045"),
   { name: "livex LOWLAT abort blk 37 debt 2045", pm: null, c2: null });
eq("telemetry on", F.telemetryOn(10), [0xF0, 0x7D, 0x52, 0x47, 0x01, 10, 0xF7]);
// 6. backup and restore (firmware 0.1.6): the restore's frames byte for byte with tools/export_project.py, a dump
// gathered back from its frames, the CRC's check value
const proj = Array.from({ length: 1000 }, (_, i) => (i * 73 + 5) & 255);
const pyx = JSON.parse(execFileSync("python3", ["-c", `
import json, sys
sys.path.insert(0, ${JSON.stringify(join(here, "..", "..", "tools"))})
import export_project as e
d = bytes((i * 73 + 5) & 255 for i in range(1000))
print(json.dumps([[0xF0, *f, 0xF7] for f in e.restore_frames(d, 2)]))`], { encoding: "utf8" }));
eq("restore frames vs export_project.py", F.restoreFrames(proj, 2), pyx);
eq("crc32 check value", F.crc32(Array.from("123456789", (c) => c.charCodeAt(0))), 0xCBF43926);
eq("pack7 round trip", F.xfUnpack7(F.xfPack7(proj)), proj);
{
  const d = F.createDump(), s35 = F.u35, crc = F.crc32(proj);
  d.feed([F.XF_HEAD, 0x7F, ...s35(proj.length), ...s35(crc)]);
  for (let off = 0; off < proj.length; off += 196) d.feed([F.XF_DATA, ...s35(off), ...F.xfPack7(proj.slice(off, off + 196))]);
  d.feed([F.XF_END, ...s35(crc)]);
  eq("dump gathered", [d.done, d.error, Array.from(d.bytes)], [true, "", proj]);
}
eq("dump request", F.dumpRequest(F.XF_CURRENT), [0xF0, 0x7D, 0x52, 0x47, 0x04, 0x7F, 0xF7]);

console.log(`${checks - fails}/${checks} checks passed (${LINES.length} command lines against fm1_remote.py)`);
process.exit(fails ? 1 : 0);
