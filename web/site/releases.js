// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The release list and versions, pure (no DOM, no Web MIDI): web/site/tests/releases.test.mjs runs it in Node.
//   firmware/releases.json (tools/make_pages.sh): newest first, [{tag, version, name, date, prerelease, notes (markdown),
//   file, sha256, size, res: null | {file, sha256, size}, project: PROJECT_VERSION or null}]

// "0.2.24" -> [0, 2, 24]; anything else -> null
export function parseVersion(v) {
  const m = /^v?(\d+)\.(\d+)(?:\.(\d+))?(?:-[A-Za-z0-9]+)?$/.exec(String(v || "").trim());
  return m ? [+m[1], +m[2], +(m[3] || 0)] : null;
}

// -1, 0, 1; an unreadable version sorts below every readable one
export function cmpVersion(a, b) {
  const x = parseVersion(a), y = parseVersion(b);
  if (!x || !y) return (x ? 1 : 0) - (y ? 1 : 0);
  for (let i = 0; i < 3; i++) if (x[i] !== y[i]) return x[i] < y[i] ? -1 : 1;
  const tag = (v) => String(v).trim().split("-")[1] || "";
  const l = tag(a), r = tag(b);
  if (!l || !r) return Number(!l) - Number(!r);
  return Math.sign(l.localeCompare(r, "en", { numeric: true, sensitivity: "base" }));
}

// the package identity of a release (app/fm1.toml id_prefix "FM-1_4770", releases FM-1_4770XXYYZZ) <-> its version.
// 0.3.9 and older answer FM-1_47XXYYZZ (ID_PREFIX_OLD): another firmware holds FM-1_470.. to 474.. on the Firmware
// Hub, so that form is read as r10.groove only up to OLD_LAST, the last release that used it
export const ID_PREFIX = "FM-1_4770";
export const ID_PREFIX_OLD = "FM-1_47";
export const OLD_LAST = "0.3.9";
export function productFor(version) {
  const v = parseVersion(version);
  if (!v || v.some((n) => n > 99)) return null;
  return (cmpVersion(version, OLD_LAST) > 0 ? ID_PREFIX : ID_PREFIX_OLD) + v.map((n) => String(n).padStart(2, "0")).join("");
}
export function versionOfProduct(text) {
  const s = String(text || "");
  const m = /^FM-1_4770(\d\d)(\d\d)(\d\d)$/.exec(s) || /^FM-1_47(\d\d)(\d\d)(\d\d)$/.exec(s);
  if (!m) return null;
  const v = `${+m[1]}.${+m[2]}.${+m[3]}`;
  return productFor(v) === s ? v : null;
}

// what an identity (fm1ota.js: id.text) or a HELLO name says the FM-1 runs -> {kind, version, label}
//   kind: "groove" (r10.groove X.Y.Z), "dev" (an r10.groove dev build, FM-1_477000 or the old FM-1_4700), "stock", "loader" (update mode),
//   "other" (another firmware)
export function describeFirmware({ hello = "", id = "" } = {}) {
  const h = /^r10\.groove\s+(\S+)\s*$/i.exec(hello);
  if (h) return { kind: parseVersion(h[1]) ? "groove" : "dev", version: parseVersion(h[1]) ? h[1] : null, label: `r10.groove ${h[1]}` };
  const v = versionOfProduct(id);
  if (v) return { kind: "groove", version: v, label: `r10.groove ${v}` };
  if (/^FM-1_47(7000|00)$/.test(id)) return { kind: "dev", version: null, label: "r10.groove DEV" };
  if (/^ota-/i.test(id)) return { kind: "loader", version: null, label: "UPDATE MODE" };
  if (/^FM-1_0\d\d$/.test(id)) return { kind: "stock", version: null, label: "STOCK FIRMWARE" };
  if (hello) return { kind: "other", version: null, label: hello.split(/\s+/)[0].slice(0, 16) };
  return { kind: "other", version: null, label: id ? id.slice(0, 16) : "FM-1" };
}

// a releases.json -> the usable entries, newest first (a version that does not read is dropped)
export function parseReleases(json) {
  const list = Array.isArray(json) ? json : [];
  return list
    .filter((r) => r && parseVersion(r.version) && !/-dev(?:$|-|\.)/i.test(r.version + "." + r.file) && typeof r.file === "string" && /^[\w.\-]+\.fwsc$/.test(r.file))
    .map((r) => ({
      tag: r.tag || `v${r.version}`, version: String(r.version), name: r.name || `r10.groove ${r.version}`,
      date: r.date || "", prerelease: !!r.prerelease || String(r.version).includes("-"), notes: r.notes || "", file: r.file,
      sha256: /^[0-9a-f]{64}$/.test(r.sha256 || "") ? r.sha256 : "", size: r.size | 0,
      res: r.res && typeof r.res.file === "string" ? { file: r.res.file, sha256: r.res.sha256 || "", size: r.res.size | 0 } : null,
      project: Number.isInteger(r.project) ? r.project : null,
    }))
    .sort((a, b) => cmpVersion(b.version, a.version));
}

// the newest release, prereleases only when nothing else
export const newest = (rels) => rels.find((r) => !r.prerelease) || rels[0] || null;

// the picklist's groups: [{label: "0.2", items: [release...]}], newest series first
export function groupBySeries(rels) {
  const out = [];
  for (const r of rels) {
    const [a, b] = parseVersion(r.version), label = `${a}.${b}`;
    let g = out.find((x) => x.label === label);
    if (!g) out.push((g = { label, items: [] }));
    g.items.push(r);
  }
  return out;
}

// going from version `from` (may be null: unknown) to release `to`: one line of warning, or ""
//   rollback across a project format change: the older firmware cannot open the newer projects
export function rollbackWarning(rels, from, to) {
  if (!from || !to || cmpVersion(to.version, from) >= 0) return "";
  const cur = rels.find((r) => cmpVersion(r.version, from) === 0);
  const crosses = (v) => cmpVersion(from, v) >= 0 && cmpVersion(to.version, v) < 0;
  const warnings = [];
  if (crosses("1.0.0-rc1") || (cur?.project != null && to.project != null && to.project < cur.project))
    warnings.push(`r10.groove ${to.version} can't open projects saved by ${from}.`);
  else if (cur?.project == null || to.project == null)
    warnings.push("Older firmware may not open projects saved by newer firmware.");
  if (crosses("0.5.11")) warnings.push("CODEC is unavailable.");
  if (crosses("0.5.9")) warnings.push("New hat models are unavailable.");
  return warnings.length ? warnings.join(" ") + " Keep a backup before rolling back." : "";
}

// release notes markdown -> safe HTML: paragraphs, "- " / "* " lists, **bold**, `code`, [text](https://...)
const ESC = { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" };
export const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ESC[c]);
function inline(s) {
  return esc(s)
    .replace(/`([^`]+)`/g, "<code>$1</code>")
    .replace(/\*\*([^*]+)\*\*/g, "<b>$1</b>")
    .replace(/\[([^\]]+)\]\((https:\/\/[^)\s"]+)\)/g, '<a href="$2" target="_blank" rel="noopener">$1</a>');
}
export function notesHtml(md) {
  const out = [];
  let list = null, para = [];
  const flushPara = () => { if (para.length) out.push(`<p>${inline(para.join(" "))}</p>`); para = []; };
  const flushList = () => { if (list) out.push(`<ul>${list.map((x) => `<li>${inline(x)}</li>`).join("")}</ul>`); list = null; };
  for (const raw of String(md || "").split(/\r?\n/)) {
    const line = raw.trim();
    const li = /^[-*]\s+(.*)$/.exec(line);
    if (li) { flushPara(); (list = list || []).push(li[1]); continue; }
    if (!line) { flushPara(); flushList(); continue; }
    flushList();
    para.push(line.replace(/^#+\s*/, ""));
  }
  flushPara(); flushList();
  return out.join("");
}

// the browser: "ok", "firefox" (works after a site-permission add-on), "none" (no Web MIDI at all)
export function midiSupport(nav, ua = (nav && nav.userAgent) || "") {
  if (!nav || typeof nav.requestMIDIAccess !== "function") return "none";
  return /Firefox\//.test(ua) ? "firefox" : "ok";
}

// the install's progress: shares of the bar per step (FIND, BACKUP, WRITE, RESTART, CHECK)
export const STEPS = ["FIND", "BACKUP", "WRITE", "RESTART", "CHECK"];
export const SPAN = [[0, 4], [4, 18], [18, 90], [90, 97], [97, 100]];
export const pctOf = (step, f) => { const [a, b] = SPAN[step]; return a + (b - a) * Math.max(0, Math.min(1, f)); };
