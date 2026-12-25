// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The DEFAULTS pad's record and frames (web/site/defaults/codec.js) against the firmware: its field table read from
// app/src/seq/udefs.c as it stands, the engine, group and scale names from the firmware's own lists, and the frames
// the host scenario sends and expects (tests/host/defaults.txt: the simulator answers them in tools/test.sh).
//   node tests/web/defaults/test_defaults.mjs
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import * as C from "../../../web/site/defaults/codec.js";

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../../..");
const read = (f) => fs.readFileSync(path.join(ROOT, f), "utf8");
let fails = 0, n = 0;
const ok = (c, what) => { n++; if (!c) { fails++; console.log(`FAIL ${what}`); } };
const hex = (b) => Array.from(b, (x) => x.toString(16).padStart(2, "0").toUpperCase()).join(" ");
const strings = (s) => [...s.matchAll(/"([^"]*)"/g)].map((m) => m[1]);

// the field table: the C's rows, in order
const udefs = read("app/src/seq/udefs.c");
const rows = [...udefs.matchAll(/^\s*\{(\d+), (\d+), (-?\d+), (-?\d+), (-?\d+)\},\s*\/\* (\w+) \*\/$/gm)]
  .map((m) => ({ off: +m[1], size: +m[2], min: +m[3], max: +m[4], def: +m[5], id: m[6] }));
const h = read("app/src/seq/udefs.h");
ok(rows.length === +/#define UDEFS_NFIELDS (\d+)u/.exec(h)[1], `the C table's rows read (${rows.length})`);
ok(rows.length === C.FIELDS.length, "as many fields as the firmware");
rows.forEach((r, i) => {
  const f = C.FIELDS[i] || {};
  ok(["id", "off", "size", "min", "max", "def"].every((k) => r[k] === f[k]), `field ${r.id}: ${JSON.stringify(r)} / ${JSON.stringify(f)}`);
});
ok(+/#define UDEFS_BYTES (\d+)u/.exec(h)[1] === C.BYTES && +/#define UDEFS_VERSION (\d+)u/.exec(h)[1] === C.VERSION, "record size and version");

// the names: engines by id, the ENGINE picklist's order and groups, the scales, the roots
const eng = read("app/src/engines/engine.h"), nav = read("app/src/ctl/nav.c"), prj = read("app/src/seq/project.c");
ok(hex(strings(/#define ENGINE_NAMES \{([^}]*)\}/s.exec(eng)[1]).join()) === hex(C.ENGINES.join()), "engine names");
const ids = [...eng.matchAll(/^\s*(ENG_[A-Z0-9]+),/gm)].map((m) => m[1]);
ok(ids.length === C.ENGINES.length && ids[0] === "ENG_KIT" && C.KIT === 0, "engine ids");
const order = /ENG_ORDER\[ENG_LISTED\] = \{([^}]*)\}/s.exec(nav)[1].split(",").map((s) => ids.indexOf(s.trim()));
ok(order.join() === C.ENGINE_ORDER.join(), "the ENGINE list's order");
ok(strings(/ENG_GROUPS\[ENG_LISTED\] = \{([^}]*)\}/s.exec(nav)[1]).join() === C.ENGINE_GROUPS.join(), "the ENGINE list's groups");
ok(strings(/SCALE_NAMES\[SCALE_COUNT\] = \{([^}]*)\}/s.exec(prj)[1]).join() === C.SCALES.join(), "scale names");
ok(strings(/ROOT_NAMES\[12\] = \{([^}]*)\}/s.exec(prj)[1]).join() === C.ROOTS.join(), "root names");
for (const [id, list] of Object.entries(C.CHOICES)) ok(list.length === C.field(id).max - C.field(id).min + 1, `choices of ${id}`);
const defEng = /DEF_ENG\[GROOVE_TRACKS\] = \{([^}]*)\}/s.exec(prj)[1].split(",").map((s) => ids.indexOf(s.trim()));
ok(defEng.join() === Array.from({ length: 12 }, (_, t) => C.field(`engine_${t + 1}`).def).join(), "the stock engines");

// the record: stock, a round trip, the clamps, two KITs at most
const s = C.stock();
ok(C.encode(s)[0] === 1 && C.encode(s).length === 36 && C.encode(s).slice(33).every((b) => b === 0), "the stock record");
const mine = { ...s, key_vel: 1, key_lvl: 127, rate: 1, grit: 1, bpm: 90, swing: 58, scale: 2, root: 9, len: 32, beats: 3,
               count_in: 2, click: 2, mute_at: 1, engine_1: 1, engine_2: 0 };
ok(JSON.stringify(C.decode(C.encode(mine))) === JSON.stringify(mine), "encode / decode round trip");
ok(C.decode(C.encode({ ...s, bpm: 300 })).bpm === 300 && C.encode({ ...s, bpm: 300 })[5] === 0x2C && C.encode({ ...s, bpm: 300 })[6] === 1, "the tempo's two bytes");
const wild = C.fix({ ...s, bpm: 999, swing: 1, len: 200, key_lvl: 0, scale: "x", engine_3: 99 });
ok(wild.bpm === 300 && wild.swing === 50 && wild.len === 64 && wild.key_lvl === 1 && wild.scale === 0 && wild.engine_3 === 18, "clamps");
const kits = C.fix({ ...s, engine_1: 0, engine_4: 0, engine_6: 0, engine_7: 0 });
ok(kits.engine_1 === 0 && kits.engine_4 === 0 && kits.engine_6 === s.engine_6 && kits.engine_7 === s.engine_7, "a third KIT is the track's stock engine");
ok(C.fix({ ...s, engine_1: 2, engine_2: 0, engine_3: 0, engine_4: 0 }).engine_4 === s.engine_4, "a third KIT, track 1 another engine");
ok(C.fix({ ...s, engine_5: 14 }).engine_5 === 2 && !C.ENGINE_ORDER.includes(14), "the retired engine 14 is VA (0.5.2)");
const wavetable = C.encode(s);
wavetable[22] = 14;
for (const version of ["0.4.1", "0.5.0", "0.5.1"]) {
  const old = C.decode(wavetable, version);
  ok(old.engine_2 === 14 && C.encode({ ...old, bpm: 90 }, version)[22] === 14, version + " keeps WAVETABLE on a tempo change");
}
ok(C.decode(wavetable, "0.5.2").engine_2 === C.VA, "0.5.2 migrates WAVETABLE to VA");
ok(!C.enginesFor("0.5.5").some(e => e.id === 18) && C.enginesFor("0.5.6").some(e => e.id === 18), "ACID from 0.5.6");
ok(C.enginesFor("0.5.1").some(e => e.id === 14 && e.name === "WAVETABLE") &&
  !C.enginesFor("0.5.2").some(e => e.id === 14), "WAVETABLE only before 0.5.2");
ok(C.enginesFor("1.0.0").map(e => e.id).join() === C.ENGINE_ORDER.join(), "1.0.0 lists every current engine in order");
const v2 = C.encode(mine); v2[0] = 2;
ok(C.decode(v2) === null && C.decode(new Uint8Array(10)) === null, "another version, a short record: none");

// the frames: what the host scenario sends is what this builds; what the simulator must answer parses back
const scen = read("tests/host/defaults.txt").split("\n");
const sent = scen.filter((l) => l.startsWith("sysex F0 7D 52 47 07 00")).map((l) => l.slice(6));
const answers = scen.filter((l) => l.startsWith("expect_sysex F0 7D 52 47 07 01")).map((l) => l.slice(13));
ok(sent.includes(hex(C.writeFrame(mine))), "the scenario's write frame is this encoder's");
ok(C.writeFrame(mine).every((b, i, a) => b < 0x80 || i === 0 || i === a.length - 1) && C.writeFrame(mine).length <= 640, "a write frame is 7-bit and short");
ok(hex(C.readFrame()) === "F0 7D 52 47 07 01 F7" && hex(C.clearFrame()) === "F0 7D 52 47 07 02 F7", "read and clear");
ok(answers.length === 2, "the scenario expects two read answers");
const bytes = (l) => Uint8Array.from(l.trim().split(" ").map((x) => parseInt(x, 16)));
const a0 = C.parse(bytes(answers[0])), a1 = C.parse(bytes(answers[1]));
ok(a0 && a0.kind === "record" && !a0.on && JSON.stringify(a0.values) === JSON.stringify(s), "none stored: the stock record, on 0");
ok(a1 && a1.kind === "record" && a1.on && JSON.stringify(a1.values) === JSON.stringify(mine), "theirs read back, on 1");
const broken = bytes(answers[1]); broken[12] ^= 1;
ok(C.parse(broken).values === null, "a read answer with a wrong CRC: no values");
const text = (t) => Uint8Array.of(0xF0, 0x7D, 0x52, 0x47, 0x10, ...new TextEncoder().encode(t), 0xF7);
ok(C.parse(text("defaults: stop first")).text === "stop first" && C.parse(text("dump: busy")) === null && C.parse(Uint8Array.of(0xF0, 0x7D, 0x53, 0x52, 1, 0xF7)) === null, "text lines: only its own");
ok(C.knows("0.4.1") && C.knows("0.5.0") && C.knows("1.0.0") && !C.knows("0.4.0") && !C.knows("0.3.13") && !C.knows(null), "which firmware knows the frames");

console.log(`defaults codec: ${n} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
