// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The built site in headless Chrome over the DevTools protocol (no packages: Node's own WebSocket):
//   node web/site/tests/page_check.mjs URL SHOTS_DIR [PROJECT.r10g]
// (with a real .r10g the fake FM-1 answers DUMP with it, and the PROJECTS panel is checked with it too)
// Checks: no page errors or console errors; each pad opens its panel; every guide section's images load; the UPDATE
// panel lists the releases; no sideways overflow at phone width; Safari-like (no Web MIDI) shows the one line; and an
// install against tests/fake_midi.js's stand-in FM-1 runs FIND BACKUP WRITE RESTART CHECK to OK, the backup downloaded first.
// Screenshots (desktop and phone) go to SHOTS_DIR. Exits non-zero on a failure.
import { spawn } from "node:child_process";
import { mkdtempSync, mkdirSync, readFileSync, writeFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const [URL0, SHOTS, R10G] = process.argv.slice(2);
const PROJ = R10G ? `window.__fakeProject = ${JSON.stringify(readFileSync(R10G).toString("base64"))};` : "";
if (!URL0 || !SHOTS) { console.error("usage: page_check.mjs URL SHOTS_DIR"); process.exit(2); }
mkdirSync(SHOTS, { recursive: true });
const CHROME = process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";
const FAKE = readFileSync(new URL("./fake_midi.js", import.meta.url), "utf8");
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const fails = [];
const check = (ok, what) => { console.log(`${ok ? "ok  " : "FAIL"} ${what}`); if (!ok) fails.push(what); };

const prof = mkdtempSync(join(tmpdir(), "r10pages-"));
const port = 9400 + Math.floor(Math.random() * 400);
const chrome = spawn(CHROME, ["--headless=new", `--remote-debugging-port=${port}`, `--user-data-dir=${prof}`, "--no-first-run",
  "--no-default-browser-check", "--hide-scrollbars", "--force-device-scale-factor=1", "about:blank"], { stdio: "ignore" });
let ws;
for (let i = 0; i < 60 && !ws; i++) {
  try { const v = await (await fetch(`http://127.0.0.1:${port}/json/version`)).json(); ws = new WebSocket(v.webSocketDebuggerUrl); } catch (_) { await sleep(200); }
}
await new Promise((r) => ws.addEventListener("open", r, { once: true }));
let id = 0; const waits = new Map(), handlers = new Set();
ws.addEventListener("message", (e) => {
  const m = JSON.parse(e.data);
  if (m.id && waits.has(m.id)) { const w = waits.get(m.id); waits.delete(m.id); m.error ? w.rej(new Error(JSON.stringify(m.error))) : w.res(m.result); }
  else handlers.forEach((h) => h(m));
});
const cdp = (method, params = {}, sessionId) => new Promise((res, rej) => { const i = ++id; waits.set(i, { res, rej }); ws.send(JSON.stringify({ id: i, method, params, sessionId })); });

async function page({ w = 1280, h = 900, mobile = false, init = "", fake = true } = {}) {
  const { targetId } = await cdp("Target.createTarget", { url: "about:blank" });
  const { sessionId: s } = await cdp("Target.attachToTarget", { targetId, flatten: true });
  const errors = [], downloads = [];
  handlers.add((m) => {
    if (m.sessionId !== s) return;
    if (m.method === "Runtime.exceptionThrown") errors.push(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text);
    if (m.method === "Runtime.consoleAPICalled" && m.params.type === "error") errors.push(m.params.args.map((a) => a.value ?? a.description).join(" "));
    if (m.method === "Log.entryAdded" && m.params.entry.level === "error" && !/favicon/.test(m.params.entry.url || "")) errors.push(`${m.params.entry.text} ${m.params.entry.url || ""}`);
    if (m.method === "Page.downloadWillBegin" || m.method === "Browser.downloadWillBegin") downloads.push(m.params.suggestedFilename);
  });
  await cdp("Runtime.enable", {}, s); await cdp("Log.enable", {}, s); await cdp("Page.enable", {}, s);
  await cdp("Browser.setDownloadBehavior", { behavior: "deny", eventsEnabled: true }).catch(() => {});
  await cdp("Emulation.setDeviceMetricsOverride", { width: w, height: h, deviceScaleFactor: 1, mobile }, s);
  if (fake || init) await cdp("Page.addScriptToEvaluateOnNewDocument", { source: init + (fake ? FAKE : "") }, s);
  const ev = async (expr) => { const r = await cdp("Runtime.evaluate", { expression: expr, awaitPromise: true, returnByValue: true }, s); if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text); return r.result.value; };
  const go = async (url) => { await cdp("Page.navigate", { url }, s); await sleep(300); for (let i = 0; i < 50 && (await ev("document.readyState")) !== "complete"; i++) await sleep(100); await sleep(500); };
  const until = async (expr, ms = 10000) => { const end = Date.now() + ms; while (Date.now() < end) { if (await ev(expr)) return true; await sleep(150); } return false; };
  const shot = async (name, full = true) => {
    const m = await cdp("Page.getLayoutMetrics", {}, s);
    const H = full ? Math.min(6000, Math.ceil(m.cssContentSize.height)) : h;
    if (full) await cdp("Emulation.setDeviceMetricsOverride", { width: w, height: H, deviceScaleFactor: 1, mobile }, s);
    const { data } = await cdp("Page.captureScreenshot", { format: "png" }, s);
    if (full) await cdp("Emulation.setDeviceMetricsOverride", { width: w, height: h, deviceScaleFactor: 1, mobile }, s);
    writeFileSync(join(SHOTS, name + ".png"), Buffer.from(data, "base64"));
  };
  const close = () => cdp("Target.closeTarget", { targetId });
  return { ev, go, until, shot, close, errors, downloads };
}

// every numbered list beside a device picture: its numbers 1..n are the discs on the picture, no disc without its line
const pinsCheck = `[...document.querySelectorAll('#view .g-devfig')].map(f => {
  const box = f.closest('.g-step, .g-layer, .g-anat'), list = box && box.querySelector('.g-acts');
  if (!list) return 'a picture without its list';
  const text = [...list.querySelectorAll('.g-n')].map(e => e.textContent.trim());
  const discs = new Set([...f.querySelectorAll('.g-disc')].map(e => e.dataset.n));
  const miss = text.filter(n => !discs.has(n)), extra = [...discs].filter(n => !text.includes(n));
  return miss.length || extra.length ? (box.querySelector('h3, h2') || {}).textContent + ': missing ' + miss + ' extra ' + extra : '';
}).filter(Boolean).join('; ')`;
// the callouts: every disc outside the device (nothing sits on it) and clear of every other disc; every outline on the
// device; on a phone a disc is 26 px or more
const discCheck = (minPx) => `[...document.querySelectorAll('#view svg.g-dev')].map(svg => {
  const name = (svg.closest('.g-step, .g-layer, .g-anat').querySelector('h3, h2') || {}).textContent;
  const [x, y, w, h] = svg.dataset.dev.split(' ').map(Number), m = svg.getScreenCTM();
  const dev = { left: x * m.a + m.e, top: y * m.d + m.f, right: (x + w) * m.a + m.e, bottom: (y + h) * m.d + m.f };
  const hit = (a, b, t = 1) => a.left < b.right - t && b.left < a.right - t && a.top < b.bottom - t && b.top < a.bottom - t;
  const discs = [...svg.querySelectorAll('.g-disc')].map(d => ({ n: d.dataset.n, r: d.getBoundingClientRect() }));
  const bad = [];
  discs.forEach((d, i) => {
    if (hit(d.r, dev)) bad.push('disc ' + d.n + ' on the device');
    if (d.r.width < ${minPx} - 0.5) bad.push('disc ' + d.n + ' ' + d.r.width.toFixed(1) + ' px');
    discs.slice(i + 1).forEach(e => { if (hit(d.r, e.r)) bad.push('discs ' + d.n + '/' + e.n + ' overlap'); });
  });
  for (const t of svg.querySelectorAll('.g-tgt')) { const r = t.getBoundingClientRect();
    if (r.left < dev.left - 3 || r.right > dev.right + 3 || r.top < dev.top - 3 || r.bottom > dev.bottom + 3) bad.push('outline ' + t.dataset.n + ' off the device'); }
  return bad.length ? name + ': ' + bad.join(', ') : '';
}).filter(Boolean).join('; ')`;
const buildAll = "document.querySelector('#view .guide').dispatchEvent(new Event('guide:buildall'))";
// the captures inside the pictures load
const svgImgs = `Promise.all([...document.querySelectorAll('#view svg image')].map(i => fetch(i.getAttribute('href')).then(r => r.ok ? '' : i.getAttribute('href')))).then(l => [...new Set(l.filter(Boolean))].join(' '))`;
const overflow = "document.documentElement.scrollWidth > innerWidth + 1";
// (lazy images load only near the viewport: made eager first; a 5 s cap so a stuck one fails instead of hanging)
const imgsOk = `Promise.all([...document.querySelectorAll('#view img')].map(i => { i.loading = 'eager'; return i.complete && i.naturalWidth ? i : new Promise(r => { i.addEventListener('load', () => r(i)); i.addEventListener('error', () => r(i)); setTimeout(() => r(i), 5000); }); })).then(l => l.filter(i => !i.naturalWidth).map(i => i.getAttribute('src')))`;
try {
  // ---- desktop, no device: every pad, every guide section
  const p = await page({ w: 1280, h: 900, fake: false });
  await p.go(URL0);
  check(await p.until("document.querySelector('#updPick') !== null"), "UPDATE opens by default and lists releases");
  const n = await p.ev("document.querySelectorAll('#updPick option').length");
  const rel = JSON.parse(await p.ev("fetch('firmware/releases.json').then(r => r.text())"));
  check(n === rel.length && n > 0, `version picklist has every release (${n})`);
  check(await p.ev("document.querySelectorAll('#updPick optgroup').length >= 2"), "picklist is grouped");
  check(await p.ev(`document.querySelector('#updBig').textContent.includes(${JSON.stringify(rel.find((r) => !r.prerelease).version)})`), "big LCD shows the newest version");
  await p.shot("desk-update");
  await p.ev("document.querySelector('[data-m=projects]').click()");
  check(await p.until("document.querySelector('#view').children.length && !document.querySelector('#view').textContent.includes('LOADING')", 5000), "PROJECTS opens");
  await sleep(600);
  await p.shot("desk-projects");
  await p.ev("document.querySelector('[data-m=guide]').click()");
  check(await p.until("document.querySelector('#view .guide') !== null", 5000), "GUIDE opens");
  // one long page: every section and its images there at once
  const secs = await p.ev("[...document.querySelectorAll('#view .g-sec')].map(s => s.dataset.sec)");
  check(["start", "controls", "screen", "engines", "fx", "projects", "combos"].every((x) => secs.includes(x)), `guide: one page holds every section (${secs.join(" ")})`);
  check(await p.ev("!document.querySelector('#view .g-secsel') && !document.querySelector('#view details')"), "guide: no section dropdown, no folds");
  check(await p.ev("!document.querySelector('#view .guide select')"), "guide: no dropdowns left");
  check(await p.ev("document.querySelectorAll('#view .g-layer').length") === 18, "guide: every Controls layer on the page (18 since 0.3.9: Mutes per pattern)");
  await p.ev(buildAll); await sleep(800);
  const bad = await p.ev(imgsOk);
  check(bad.length === 0, `guide: every image loads${bad.length ? " (" + bad.join(", ") + ")" : ""}`);
  const badSvg = await p.ev(svgImgs);
  check(!badSvg, `guide: every capture in a device picture loads${badSvg ? " (" + badSvg + ")" : ""}`);
  const pc = await p.ev(pinsCheck);
  check(pc === "", `guide: each list's numbers are the discs on its picture${pc ? " (" + pc + ")" : ""}`);
  const dc = await p.ev(discCheck(20));
  check(dc === "", `guide: discs off the device and apart, outlines on it${dc ? " (" + dc.slice(0, 600) + ")" : ""}`);
  await p.shot("desk-guide-top", false);
  // the contents: a link jumps, the section is highlighted
  await p.ev("document.querySelector('#view .g-toc a[data-sec=engines]').click()"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-sec[data-sec=engines]').getBoundingClientRect().top) < 120"), "TOC: ENGINES jumps to its section");
  check(await p.ev("document.querySelector('#view .g-toc a[data-sec=engines]').classList.contains('g-now') && location.hash === '#guide/engines'"), "TOC: ENGINES highlighted, in the address");
  check(await p.ev("document.querySelector('#view .g-toc').getBoundingClientRect().top >= 0 && document.querySelector('#view .g-toc').getBoundingClientRect().top < 40"), "TOC: stays in view (sticky)");
  await p.shot("desk-guide-engines", false);
  await p.ev("location.hash = 'guide/start/3'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-step[data-step=\"3\"]').getBoundingClientRect().top) < 120"), "deep link #guide/start/3 scrolls to step 3");
  check(await p.ev("document.querySelector('#view .g-ts[data-sec=start][data-item=\"3\"]').classList.contains('g-now')"), "TOC: step 3 highlighted");
  await p.shot("desk-guide-step3", false);
  for (const k of [1, 5]) { await p.ev(`location.hash = 'guide/start/${k}'`); await sleep(1500); await p.shot(`desk-guide-step${k}`, false); }
  await p.ev("location.hash = 'guide/controls/home'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-item[data-sec=controls][data-item=home]').getBoundingClientRect().top) < 120"), "deep link #guide/controls/home scrolls to the HOME layer");
  check(await p.ev("[...document.querySelectorAll('#view .g-toc a.g-now')].some(a => a.dataset.item === 'home') && !document.querySelector('#view .g-tocsub[id$=sub-controls]').hidden"), "TOC: the Controls parts unfold, HOME highlighted");
  await p.shot("desk-guide-controls", false);
  await p.ev("location.hash = 'guide/engines/piano'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-item[data-sec=engines][data-item=piano]').getBoundingClientRect().top) < 120"), "deep link #guide/engines/piano");
  // the Drum kit section: the kit, the kits, then one block a kind of drum holding all 46 models
  check(await p.ev("(l => l.length === 46 && l.every((e) => e.querySelectorAll('.g-dk tbody tr').length > 0 && [...e.querySelectorAll('.g-dk tbody tr')].every((r) => r.cells[0].textContent.trim() && r.cells[1].textContent.trim())))([...document.querySelectorAll('#view .g-item[data-sec=kit] .g-drum')])"), "Drum kit: 46 model entries, each with its knob list");
  check(await p.ev("document.querySelectorAll('#view .g-toc .g-ts[data-sec=kit]').length === 48 && document.querySelectorAll('#view .g-toc .g-tsh').length === 4"), "TOC: the kit, kits, 4 family headers and 46 models");
  await p.ev("location.hash = 'guide/kit/thump'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-item[data-sec=kit][data-item=thump]').getBoundingClientRect().top) < 120"), "deep link #guide/kit/thump");
  check(await p.ev("document.querySelector('#view .g-toc .g-ts[data-sec=kit][data-item=thump]').classList.contains('g-now')"), "TOC: THUMP highlighted");
  await p.ev("location.hash = 'guide/engines/c-hat'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-item[data-sec=kit][data-item=c-hat]').getBoundingClientRect().top) < 120"), "old deep link #guide/engines/c-hat finds its entry");
  // every "Go deeper" link leads somewhere on the page; one followed scrolls there
  check(await p.ev(`[...document.querySelectorAll('#view .g-go a')].length >= 6 && [...document.querySelectorAll('#view .g-go a')].every((a) => {
      const [sec, sub] = a.dataset.go.split('/');
      return sub ? !!document.querySelector('#view .g-item[data-sec="' + sec + '"][data-item="' + sub + '"]') : !!document.querySelector('#view .g-sec[data-sec="' + sec + '"]'); })`), "every Go deeper link's target is on the page");
  await p.ev("document.querySelector('#view .g-step[data-step=\"1\"] .g-go a[data-go=kit]').click()"); await sleep(1500);
  check(await p.ev("location.hash === '#guide/kit' && Math.abs(document.querySelector('#view .g-sec[data-sec=kit]').getBoundingClientRect().top) < 120"), "step 1's Kit sounds link scrolls to the Drum kit");
  await p.ev("location.hash = 'guide/fx/SAT'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-item[data-item=ins-sat]').getBoundingClientRect().top) < 140"), "deep link #guide/fx/SAT finds the insert");
  await p.ev("location.hash = 'guide/screen'"); await sleep(1500);
  await p.shot("desk-guide-screen", false);
  // keyboard: the pads are buttons in the tab order
  check(await p.ev("[...document.querySelectorAll('[data-m]')].every(b => b.tagName === 'BUTTON' && b.tabIndex === 0)"), "pads are keyboard reachable");
  await p.ev("document.querySelector('#mot').click()");
  check(await p.ev("document.querySelector('#mot').getAttribute('aria-pressed') === 'false'"), "MOTION toggles");
  check(p.errors.length === 0, `desktop: no page errors${p.errors.length ? ": " + p.errors.join(" | ") : ""}`);
  await p.close();

  // ---- phone
  const q = await page({ w: 390, h: 844, mobile: true, fake: false });
  await q.go(URL0);
  await q.until("document.querySelector('#updPick') !== null");
  check(!(await q.ev(overflow)), "phone UPDATE: no sideways overflow");
  await q.shot("phone-update");
  await q.ev("location.hash = 'projects'"); await sleep(1200);
  check(!(await q.ev(overflow)), "phone PROJECTS: no sideways overflow");
  await q.shot("phone-projects");
  await q.ev("location.hash = 'guide'"); await sleep(1200);
  check(!(await q.ev(overflow)), "phone guide: no sideways overflow");
  await q.ev(buildAll); await sleep(800);
  const qdc = await q.ev(discCheck(26));
  check(qdc === "", `phone guide: discs 26 px+, off the device and apart${qdc ? " (" + qdc.slice(0, 600) + ")" : ""}`);
  await q.shot("phone-guide-top", false);
  await q.ev("location.hash = 'guide/start/1'"); await sleep(1500);
  check(await q.ev("(r => r.top >= 0 && r.top < 10)(document.querySelector('#view .g-toc').getBoundingClientRect())"), "phone: the CONTENTS bar sticks to the top");
  await q.shot("phone-guide-step1", false);
  await q.ev("window.scrollBy(0, 900)"); await sleep(600);
  await q.shot("phone-guide-step1b", false);
  await q.ev("document.querySelector('#view .g-tocbtn').click()"); await sleep(300);
  check(await q.ev("getComputedStyle(document.querySelector('#view .g-toclist')).display !== 'none' && document.querySelector('#view .g-tocbtn').getAttribute('aria-expanded') === 'true'"), "phone: CONTENTS opens the list");
  await q.shot("phone-guide-contents", false);
  await q.ev("document.querySelector('#view .g-toclist a[data-sec=fx]').click()"); await sleep(1500);
  check(await q.ev("getComputedStyle(document.querySelector('#view .g-toclist')).display === 'none' && Math.abs(document.querySelector('#view .g-sec[data-sec=fx]').getBoundingClientRect().top) < 140"), "phone: a CONTENTS link jumps and closes the list");
  check(!(await q.ev(overflow)), "phone guide FX: no sideways overflow");
  check(q.errors.length === 0, `phone: no page errors${q.errors.length ? ": " + q.errors.join(" | ") : ""}`);
  await q.close();

  // ---- no Web MIDI (Safari, iOS)
  const r = await page({ w: 1280, h: 900, init: "window.__fakeNoMidi = true;" });
  await r.go(URL0);
  check(await r.until("document.querySelector('#view').textContent.includes('This browser has no Web MIDI')", 4000), "no Web MIDI: UPDATE shows the one line");
  await r.ev("document.querySelector('[data-m=projects]').click()"); await sleep(400);
  check(await r.ev("document.querySelector('#view').textContent.includes('This browser has no Web MIDI')"), "no Web MIDI: PROJECTS shows the one line");
  check(r.errors.length === 0, `no Web MIDI: no page errors${r.errors.length ? ": " + r.errors.join(" | ") : ""}`);
  await r.close();

  // ---- a fake FM-1: link, rollback warning, install with backup, version read back (PAGE_FROM / PAGE_TO: another
  // pair of versions, as 0.3.9 to 0.3.10 across the change of the package identity)
  const FROM = process.env.PAGE_FROM || "0.2.20", TO = process.env.PAGE_TO || "0.2.24";
  const f = await page({ w: 1280, h: 900, init: PROJ + `window.__fakeFrom = '${FROM}'; window.__fakeTo = '${TO}';` });
  await f.go(URL0);
  await f.until("document.querySelector('#updPick') !== null");
  await f.ev("document.querySelector('#link').click()");
  check(await f.until(`document.querySelector('#devTxt').textContent.includes('r10.groove ${FROM}')`, 6000), "LINK finds the FM-1 by its HELLO");
  check(await f.until(`document.querySelector('#updBig').textContent.includes('${FROM}')`, 3000), "UPDATE shows the installed version");
  await f.ev("(s => { s.value = '0.2.19'; s.dispatchEvent(new Event('change')); })(document.querySelector('#updPick'))");
  check(await f.until("document.querySelector('#go').textContent.includes('ROLL BACK')", 2000), "an older pick says ROLL BACK");
  await f.ev(`(s => { s.value = '${TO}'; s.dispatchEvent(new Event('change')); })(document.querySelector('#updPick'))`);
  await f.ev("document.querySelector('#go').click()");
  check(await f.ev("document.querySelector('#go').textContent.includes('SURE')"), "INSTALL asks once more");
  await f.ev("document.querySelector('#go').click()");
  await sleep(2500);
  await f.shot("desk-update-writing", false);
  check(await f.ev("[...document.querySelectorAll('.stepleds .lab')].map((e) => e.textContent).join(' ') === 'FIND BACKUP WRITE RESTART CHECK'"), "the install's steps: FIND BACKUP WRITE RESTART CHECK");
  const ok = await f.until("document.querySelector('#updMsg') && /OK ·/.test(document.querySelector('#updMsg').textContent)", 60000);
  const msg = await f.ev("document.querySelector('#updMsg')?.textContent || ''");
  check(ok, `fake install ends OK (${msg.trim()})`);
  check(f.downloads.some((d) => d.startsWith(`r10.groove-${FROM}-backup-`) && d.endsWith(".zip")), `backup downloaded first (${f.downloads.join(", ") || "none"})`);
  check(await f.ev(`document.querySelector('#updBig').textContent.includes('${TO}')`), `version read back: ${TO}`);
  await f.shot("desk-update-done", false);
  check(f.errors.length === 0, `fake FM-1: no page errors${f.errors.length ? ": " + f.errors.join(" | ") : ""}`);
  await f.close();
  // ---- PROJECTS on the real device.js against the fake FM-1: the current project pulled, its patterns listed
  for (const [w, h, tag] of [[1280, 900, "desk"], [390, 844, "phone"]]) {
    const g = await page({ w, h, mobile: w < 600, init: PROJ });
    await g.go(URL0 + "#projects");
    await g.ev("document.querySelector('#link').click()");
    await g.until("document.querySelector('#devTxt').textContent.includes('r10.groove')", 6000);
    check(await g.until("document.querySelector('#view [data-src=cur]') && !document.querySelector('#view [data-src=cur]').disabled", 5000), `${tag} PROJECTS: mounted with device.js, CUR live`);
    await g.ev("document.querySelector('#view [data-src=cur]').click()");
    const pulled = await g.until("document.querySelector('#view [data-pat]') !== null", 15000);
    check(!R10G || pulled, `${tag} PROJECTS: CUR pulled over the fake FM-1, patterns listed`);
    await sleep(800);
    check(!(await g.ev(overflow)), `${tag} PROJECTS: no sideways overflow`);
    await g.shot(`${tag}-projects-pulled`);
    check(g.errors.length === 0, `${tag} PROJECTS: no page errors${g.errors.length ? ": " + g.errors.join(" | ") : ""}`);
    await g.close();
  }
} catch (e) {
  check(false, `driver: ${e.stack || e}`);
} finally {
  try { ws.close(); } catch (_) { /* */ }
  chrome.kill();
  await sleep(300);
  try { rmSync(prof, { recursive: true, force: true }); } catch (_) { /* */ }
}
console.log(fails.length ? `${fails.length} FAILED` : "all ok");
process.exit(fails.length ? 1 : 0);
