// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// node web/site/tests/releases.test.mjs: the site's pure logic (releases.js). Optional argument: a releases.json to
// check as the page will read it (tools/make_pages.sh's output).
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import * as R from "../releases.js";

let n = 0;
const t = (name, fn) => { fn(); n++; };

t("parseVersion", () => {
  assert.deepEqual(R.parseVersion("0.2.24"), [0, 2, 24]);
  assert.deepEqual(R.parseVersion("v1.0"), [1, 0, 0]);
  assert.equal(R.parseVersion("0.2.x"), null);
  assert.equal(R.parseVersion(""), null);
});
t("RCs share the numeric product ID, stable sorts last", () => {
  assert.equal(R.productFor("1.0.0-rc1"), R.productFor("1.0.0"));
  assert.equal(R.cmpVersion("1.0.0-RC10", "1.0.0-rc2"), 1);
  assert.equal(R.cmpVersion("1.0.0-RC1", "1.0.0"), -1);
  assert.deepEqual(R.parseReleases([{ version: "1.0.0-dev", file: "test.fwsc" }]), []);
  assert.ok(R.parseReleases([{ version: "1.0.0-rc1", file: "test.fwsc" }])[0].prerelease);
  assert.match(R.rollbackWarning([{version:"0.5.14", project:24}], "0.5.14", {version:"0.5.8", project:24}), /CODEC.*hat/);
  assert.match(R.rollbackWarning([], "1.0.0", {version:"0.5.14"}), /can't open/);
});
t("cmpVersion", () => {
  assert.equal(R.cmpVersion("0.2.10", "0.2.9"), 1);
  assert.equal(R.cmpVersion("0.1.11", "0.2.0"), -1);
  assert.equal(R.cmpVersion("0.2.1", "0.2.1"), 0);
  assert.equal(R.cmpVersion("junk", "0.0.1"), -1);
  const s = ["0.2.2", "0.2.10", "0.1.9", "0.2.24", "0.1.10"].sort(R.cmpVersion);
  assert.deepEqual(s, ["0.1.9", "0.1.10", "0.2.2", "0.2.10", "0.2.24"]);
});
t("product identity", () => {
  assert.equal(R.productFor("0.2.24"), "FM-1_47000224");
  assert.equal(R.productFor("0.1.0"), "FM-1_47000100");
  assert.equal(R.productFor("1.100.0"), null);
  assert.equal(R.versionOfProduct("FM-1_47000110"), "0.1.10");
  assert.equal(R.versionOfProduct("FM-1_016"), null);
  // 0.3.10 on: the Firmware Hub's own prefix; the old form is r10.groove only up to 0.3.9
  assert.equal(R.productFor("0.3.9"), "FM-1_47000309");
  assert.equal(R.productFor("0.3.10"), "FM-1_4770000310");
  assert.equal(R.productFor("1.0.0"), "FM-1_4770010000");
  assert.equal(R.versionOfProduct("FM-1_4770000310"), "0.3.10");
  assert.equal(R.versionOfProduct("FM-1_47000309"), "0.3.9");
  assert.equal(R.versionOfProduct("FM-1_47030401"), null);   // another firmware's 3.4.1
  assert.equal(R.versionOfProduct("FM-1_4770000309"), null);
});
t("describeFirmware", () => {
  assert.deepEqual(R.describeFirmware({ hello: "r10.groove 0.2.24" }), { kind: "groove", version: "0.2.24", label: "r10.groove 0.2.24" });
  assert.equal(R.describeFirmware({ hello: "r10.groove dev" }).kind, "dev");
  assert.equal(R.describeFirmware({ id: "FM-1_47000201" }).version, "0.2.1");
  assert.equal(R.describeFirmware({ id: "FM-1_4700" }).kind, "dev");
  assert.equal(R.describeFirmware({ id: "FM-1_477000" }).kind, "dev");
  assert.equal(R.describeFirmware({ id: "FM-1_4770000310" }).version, "0.3.10");
  assert.equal(R.describeFirmware({ id: "FM-1_47030401" }).kind, "other");
  assert.equal(R.describeFirmware({ id: "ota-FM-1_47" }).kind, "loader");
  assert.equal(R.describeFirmware({ id: "FM-1_016" }).kind, "stock");
  assert.equal(R.describeFirmware({ hello: "X0X 1.1" }).kind, "other");
});
const sample = [
  { version: "0.2.20", file: "r10.groove-0.2.20.fwsc", project: 10, sha256: "a".repeat(64), notes: "- PIANO" },
  { version: "0.2.24", file: "r10.groove-0.2.24.fwsc", project: 11, date: "2026-12-02", res: null },
  { version: "0.3.0", file: "r10.groove-0.3.0.fwsc", prerelease: true },
  { version: "0.1.10", file: "r10.groove-0.1.10.fwsc", project: null },
  { version: "bad", file: "x.fwsc" },
  { version: "0.2.1", file: "../etc/passwd" },
];
t("parseReleases", () => {
  const r = R.parseReleases(sample);
  assert.deepEqual(r.map((x) => x.version), ["0.3.0", "0.2.24", "0.2.20", "0.1.10"]);
  assert.equal(r[2].sha256, "a".repeat(64));
  assert.equal(r[1].sha256, "");
  assert.equal(r[1].tag, "v0.2.24");
  assert.deepEqual(R.parseReleases({}), []);
});
t("newest skips prereleases", () => {
  const r = R.parseReleases(sample);
  assert.equal(R.newest(r).version, "0.2.24");
  assert.equal(R.newest(R.parseReleases([sample[2]])).version, "0.3.0");
  assert.equal(R.newest([]), null);
});
t("groupBySeries", () => {
  const g = R.groupBySeries(R.parseReleases(sample));
  assert.deepEqual(g.map((x) => [x.label, x.items.length]), [["0.3", 1], ["0.2", 2], ["0.1", 1]]);
});
t("rollbackWarning", () => {
  const r = R.parseReleases(sample), by = (v) => r.find((x) => x.version === v);
  assert.match(R.rollbackWarning(r, "0.2.24", by("0.2.20")), /can't open/);
  assert.equal(R.rollbackWarning(r, "0.2.20", by("0.2.24")), "");          // forward
  assert.equal(R.rollbackWarning(r, "0.2.24", by("0.2.24")), "");          // same
  assert.match(R.rollbackWarning(r, "0.2.20", by("0.1.10")), /may not/);   // unknown project version
  assert.match(R.rollbackWarning(r, "0.2.22", by("0.2.20")), /may not/);   // current not in the list
  assert.equal(R.rollbackWarning(r, null, by("0.2.20")), "");
});
t("notesHtml escapes and formats", () => {
  assert.equal(R.notesHtml("- a **b** `c`\n- <x>"), "<ul><li>a <b>b</b> <code>c</code></li><li>&lt;x&gt;</li></ul>");
  assert.equal(R.notesHtml("# Title\nline two\n\npara"), "<p>Title line two</p><p>para</p>");
  assert.equal(R.notesHtml("[x](javascript:alert(1))"), "<p>[x](javascript:alert(1))</p>");
  assert.match(R.notesHtml("[x](https://e.org/a)"), /<a href="https:\/\/e.org\/a" target="_blank" rel="noopener">x<\/a>/);
  assert.equal(R.notesHtml(""), "");
});
t("midiSupport", () => {
  assert.equal(R.midiSupport({}), "none");
  assert.equal(R.midiSupport({ requestMIDIAccess() {}, userAgent: "Mozilla/5.0 Chrome/140" }), "ok");
  assert.equal(R.midiSupport({ requestMIDIAccess() {}, userAgent: "Mozilla/5.0 Gecko/20100101 Firefox/140.0" }), "firefox");
});
t("progress spans", () => {
  assert.equal(R.pctOf(0, 0), 0);
  assert.equal(R.pctOf(4, 1), 100);
  for (let i = 1; i < R.SPAN.length; i++) assert.equal(R.SPAN[i][0], R.SPAN[i - 1][1]);
});
if (process.argv[2]) t("the built releases.json", () => {
  const raw = JSON.parse(readFileSync(process.argv[2], "utf8")), r = R.parseReleases(raw);
  assert.equal(r.length, raw.length, "every entry readable");
  assert.deepEqual(raw.map((x) => x.version), r.map((x) => x.version), "newest first");
  for (const x of r) {
    assert.equal(x.sha256.length, 64, `${x.version} sha256`);
    assert.equal(x.file, `r10.groove-${x.version}.fwsc`);
    for (const k of ["tag", "version", "name", "date", "prerelease", "notes", "file", "sha256", "size", "res"]) assert.ok(k in raw.find((y) => y.version === x.version), `${x.version} ${k}`);
  }
});
console.log(`releases: ${n} tests ok`);
