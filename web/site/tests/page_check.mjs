// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The built site in headless Chrome over the DevTools protocol (no packages: Node's own WebSocket):
//   node web/site/tests/page_check.mjs URL SHOTS_DIR [PROJECT.r10g]
// (with a real .r10g the fake FM-1 answers DUMP with it, and the PROJECTS panel is checked with it too)
// Checks: no page errors or console errors; each pad opens its panel (REMOTE's editor against the fake FM-1's editor
// (0.5.0: the WebAssembly stand-in in fake_midi.js): every view, a step, a velocity drag and UNDO, the selection both
// ways, a value typed and reset, a picklist, a mute, a pattern queued, the FM-1's own edit, older firmware's UPDATE line
// and PANEL; the PANEL against the fake FM-1's mirror: its
// screen drawn, its lights, a held button, a knob, everything let go on blur and on leaving; DEFAULTS mounts, or says
// it didn't load when its module is not there); every guide section's images load; the UPDATE
// panel lists the releases; no sideways overflow at phone width; Safari-like (no Web MIDI) shows the one line; and an
// install against tests/fake_midi.js's stand-in FM-1 runs FIND BACKUP WRITE RESTART CHECK to OK, the backup downloaded first.
// Screenshots (desktop and phone) go to SHOTS_DIR. Exits non-zero on a failure.
import { spawn } from "node:child_process";
import { mkdtempSync, mkdirSync, readFileSync, writeFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { mirrorRequest } from "../remote/frames.js";
import { noteName } from "../editor/core.js";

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
  // a real click (the browser's own input: focus, default actions, scroll anchoring as a hand's click has them)
  const click = async (x, y, modifiers = 0) => {
    await cdp("Input.dispatchMouseEvent", { type: "mouseMoved", x, y, modifiers }, s);
    await cdp("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", clickCount: 1, modifiers }, s);
    await cdp("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", clickCount: 1, modifiers }, s);
  };
  // a real double-click (two presses: the browser's own dblclick, whatever redraws between them)
  const dblclick = async (x, y) => {
    await cdp("Input.dispatchMouseEvent", { type: "mouseMoved", x, y }, s);
    for (const n of [1, 2]) {
      await cdp("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", clickCount: n }, s);
      await cdp("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", clickCount: n }, s);
    }
  };
  // a real drag (the browser's own pointer events, modifiers: 1 Alt, 8 Shift) and a real key (with its modifiers)
  const rdrag = async (x, y, dx, dy = 0, modifiers = 0) => {
    await cdp("Input.dispatchMouseEvent", { type: "mouseMoved", x, y, modifiers }, s);
    await cdp("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", clickCount: 1, modifiers }, s);
    for (const k of [0.2, 0.4, 0.6, 0.8, 1]) await cdp("Input.dispatchMouseEvent", { type: "mouseMoved", x: Math.round(x + dx * k), y: Math.round(y + dy * k), button: "left", buttons: 1, modifiers }, s);
  };
  const rup = async (x, y, modifiers = 0) => cdp("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", clickCount: 1, modifiers }, s);
  const rkey = async (code, key, vk, modifiers = 0) => {
    for (const type of ["rawKeyDown", "keyUp"]) await cdp("Input.dispatchKeyEvent", { type, code, key, windowsVirtualKeyCode: vk, modifiers }, s);
  };
  return { ev, go, until, shot, close, click, dblclick, rdrag, rup, rkey, errors, downloads };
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
  check(await p.ev("[...document.querySelectorAll('.modes [data-m]')].map(b => b.dataset.m).join(' ')") === "update projects remote defaults guide", "the deck's pads: UPDATE PROJECTS REMOTE DEFAULTS GUIDE");
  await p.ev("document.querySelector('[data-m=remote]').click()");
  check(await p.until("document.querySelector('#view .r10r svg .ctl') !== null", 5000), "REMOTE opens (no FM-1: its PANEL)");
  check(await p.ev("document.querySelector('#view .r10e-msg').textContent.includes('press LINK') && [...document.querySelectorAll('#view .r10e-tabs [data-view]')].map(b => b.dataset.view).join(' ') === 'grid roll pages mixer patterns punch panel'"), "REMOTE without an FM-1: the editor's line says LINK; views GRID ROLL PAGES MIXER PATTERNS PUNCH PANEL");
  check(await p.ev("(r => r.querySelectorAll('svg [role=button]').length === 41 && r.querySelectorAll('svg [role=slider]').length === 7)(document.querySelector('#view .r10r'))"), "REMOTE: 14 buttons, 27 keys, 7 knobs");
  check(await p.ev("document.querySelector('#view .r10r-msg').textContent.includes('press LINK') && document.querySelector('#view .r10r').classList.contains('r10r-off')"), "REMOTE without an FM-1: one line says what is needed");
  await sleep(400);
  await p.shot("desk-remote-nolink");
  const hasDefaults = await p.ev("fetch('defaults/defaults.js', { method: 'HEAD' }).then(r => r.ok, () => false)");
  p.errors.length = 0;                                     // (that HEAD, when the module is not there)
  await p.ev("document.querySelector('[data-m=defaults]').click()");
  check(await p.until(hasDefaults ? "document.querySelector('#view > div') && document.querySelector('#view > div').children.length > 0 && !document.querySelector('#view').textContent.includes(\"didn't load\")"
                                  : "document.querySelector('#view').textContent.includes(\"The DEFAULTS panel didn't load\")", 5000),
        hasDefaults ? "DEFAULTS opens" : "DEFAULTS: no module in this build, the pad says it didn't load");
  if (!hasDefaults) p.errors.splice(0, p.errors.length, ...p.errors.filter((e) => !/defaults\/defaults\.js|Failed to load resource|ERR_ABORTED/.test(e)));
  if (hasDefaults) {
    check(await p.ev("(r => r && r.querySelectorAll('.r10d-trk select').length === 12 && r.querySelectorAll('.r10d-num input').length === 7 && r.querySelectorAll('.r10d-seg').length === 9 && r.querySelectorAll('.r10d-grid select').length === 3)(document.querySelector('#view .r10d'))"), "DEFAULTS: 12 track picklists, 7 numbers, 9 rows of pads, 3 picklists");
    check(await p.ev("document.querySelector('#view .r10d-msg').textContent.includes('press LINK') && document.querySelector('#view [data-act=send]').disabled && document.querySelector('#view [data-act=factory]').disabled"), "DEFAULTS without an FM-1: one line says what is needed, SEND and FACTORY are off");
    check(await p.ev("document.querySelector('#view input[data-f=bpm]').value === '120' && document.querySelector('#view select[data-f=engine_1]').value === '0' && document.querySelector('#view [data-row=key_lvl] input').disabled"), "DEFAULTS: the form starts at the factory values, LEVEL off under KEY VEL PLAYED");
    check(await p.ev("getComputedStyle(document.querySelector('#view .r10d-grid')).display === 'grid'"), "DEFAULTS: its own sheet is loaded");
  }
  await p.shot("desk-defaults");
  await p.ev("document.querySelector('[data-m=guide]').click()");
  check(await p.until("document.querySelector('#view .guide') !== null", 5000), "GUIDE opens");
  // one long page: every section and its images there at once
  const secs = await p.ev("[...document.querySelectorAll('#view .g-sec')].map(s => s.dataset.sec)");
  check(["start", "controls", "screen", "engines", "fx", "projects", "editor", "combos"].every((x) => secs.includes(x)), `guide: one page holds every section (${secs.join(" ")})`);
  check(await p.ev("!document.querySelector('#view .g-secsel') && !document.querySelector('#view details')"), "guide: no section dropdown, no folds");
  check(await p.ev("!document.querySelector('#view .guide select')"), "guide: no dropdowns left");
  check(await p.ev("document.querySelectorAll('#view .g-layer').length") === 25, "guide: every Controls layer on the page (25 since 0.5.8: Accent + slide, Generators, Swing feel + LOCK; 22 since 0.5.5: Chord follow; 21 since 0.4.2: Live chord, Strum, Live arp)");
  check(await p.ev("document.querySelectorAll('#view .g-item[data-sec=editor]').length === 12 && document.querySelectorAll('#view .g-item[data-sec=editor] img.g-wide').length === 8"), "guide: Edit in your browser (0.5.0): what you need, open it, a view a part, the keyboard; 8 editor captures");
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
  // the Drum kit section: the kit, the kits, then one block a kind of drum holding all 67 models
  check(await p.ev("(l => l.length === 71 && l.every((e) => e.querySelectorAll('.g-dk tbody tr').length > 0 && [...e.querySelectorAll('.g-dk tbody tr')].every((r) => r.cells[0].textContent.trim() && r.cells[1].textContent.trim())))([...document.querySelectorAll('#view .g-item[data-sec=kit] .g-drum')])"), "Drum kit: 71 model entries (0.5.7: CIRCUIT's 14; 0.5.9: its 4 hats), each with its knob list");
  check(await p.ev("document.querySelectorAll('#view .g-toc .g-ts[data-sec=kit]').length === 73 && document.querySelectorAll('#view .g-toc .g-tsh').length === 6"), "TOC: the kit, kits, 6 family headers and 71 models (0.5.7: CIRCUIT; 0.5.9: its hats)");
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
  await p.ev("location.hash = 'guide/projects/editor'"); await sleep(1500);
  check(await p.ev("Math.abs(document.querySelector('#view .g-sec[data-sec=editor]').getBoundingClientRect().top) < 120"), "old deep link #guide/projects/editor finds Edit in your browser");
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
  await q.ev("location.hash = 'remote'"); await sleep(1200);
  check(!(await q.ev(overflow)), "phone REMOTE: no sideways overflow");
  await q.shot("phone-remote");
  await q.ev("location.hash = 'defaults'"); await sleep(1200);
  check(!(await q.ev(overflow)), "phone DEFAULTS: no sideways overflow");
  await q.shot("phone-defaults");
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
  check(await r.ev("!!document.querySelector('[data-example]') && document.querySelector('[data-src=cur]').disabled"), "no Web MIDI: file and examples available");
  await r.ev("document.querySelector('[data-example]').click()");
  check(await r.until("document.querySelectorAll('[data-pat]:enabled').length === 2 && !document.querySelector('#r10p-save').disabled", 12000), "NIGHTBUS and its fill load without MIDI");
  await r.ev("document.querySelector('#r10p-save').click()"); await sleep(200);
  check(r.downloads.includes("NIGHTBUS.r10g"), "no Web MIDI: download the generated project");
  await r.ev("document.querySelector('[data-m=remote]').click()"); await sleep(400);
  check(await r.ev("document.querySelector('#view').textContent.includes('This browser has no Web MIDI') && !document.querySelector('#view .r10r')"), "no Web MIDI: REMOTE shows the one line");
  await r.ev("document.querySelector('[data-m=defaults]').click()"); await sleep(600);
  check(await r.ev("(m => !m || m.textContent.includes('This browser has no Web MIDI'))(document.querySelector('#view .r10d-msg'))"), "no Web MIDI: DEFAULTS shows the one line");
  check(r.errors.length === 0, `no Web MIDI: no page errors${r.errors.length ? ": " + r.errors.join(" | ") : ""}`);
  await r.close();

  // ---- a fake FM-1: link, rollback warning, install with backup, version read back (PAGE_FROM / PAGE_TO: another
  // pair of versions, as 0.3.9 to 0.3.10 across the change of the package identity)
  const FROM = process.env.PAGE_FROM || "0.5.0", TO = process.env.PAGE_TO || "1.0.0";
  const f = await page({ w: 1280, h: 900, init: PROJ + `window.__fakeFrom = '${FROM}'; window.__fakeTo = '${TO}';` });
  await f.go(URL0);
  await f.until("document.querySelector('#updPick') !== null");
  await f.ev("document.querySelector('#link').click()");
  check(await f.until(`document.querySelector('#devTxt').textContent.includes('r10.groove ${FROM}')`, 6000), "LINK finds the FM-1 by its HELLO");
  check(await f.until(`document.querySelector('#updBig').textContent.includes('${FROM}')`, 3000), "UPDATE shows the installed version");
  await f.ev("(s => { s.selectedIndex = s.options.length - 1; s.dispatchEvent(new Event('change')); })(document.querySelector('#updPick'))");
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
  // A missing HELLO is ambiguous. The same unit can still answer the OTA protocol.
  {
    const u = await page({ init: PROJ + `window.__fakeFrom = '${FROM}'; window.__fakeTo = '${TO}'; window.__fakeNoHello = true;` });
    await u.go(URL0);
    await u.until("!!document.querySelector('#updPick')");
    await u.ev(`(s => { s.value = '${TO}'; s.dispatchEvent(new Event('change')); })(document.querySelector('#updPick'))`);
    await u.ev("document.querySelector('#go').click(); document.querySelector('#go').click()");
    const prompt = await u.until("document.querySelector('#go').textContent === 'INSTALL ANYWAY' || window.__fake.log.includes('f0 22 24 35 7f f7')", 10000);
    check(prompt && await u.ev("document.querySelector('#updMsg').textContent.includes('without a backup') && !window.__fake.log.includes('f0 22 24 35 7f f7')"), "UPDATE: no upgrade request before confirming the missing backup");
    if (await u.ev("document.querySelector('#go').textContent === 'INSTALL ANYWAY'")) {
      await u.ev("document.querySelector('#go').click()");
      check(await u.until("window.__fake.log.includes('f0 22 24 35 7f f7')", 10000), "UPDATE: explicit confirmation allows recovery without a HELLO");
    }
    await u.close();
  }
  // The release list can arrive after the player left UPDATE.
  {
    const slow = await page({ init: `{
      const fetchNow = window.fetch;
      window.fetch = (url, options) => url === "firmware/releases.json"
        ? new Promise(resolve => { window.finishList = () => resolve({ok: true, json: () => [{version:"1.0.0", file:"test.fwsc"}]}); })
        : fetchNow(url, options);
    }` });
    await slow.go(URL0);
    await slow.ev("document.querySelector('[data-m=projects]').click(); window.finishList()");
    check(await slow.until("!!document.querySelector('.r10p') && !document.querySelector('#updPick')"), "UPDATE: a late list leaves PROJECTS alone");
    await slow.close();
  }
  // ---- PROJECTS on the real device.js against the fake FM-1: the current project pulled, its patterns listed
  for (const [w, h, tag] of [[1280, 900, "desk"], [390, 844, "phone"]]) {
    const g = await page({ w, h, mobile: w < 600, init: PROJ + "window.__fakeFrom = '1.0.0';" });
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
    if (R10G && pulled) {
      await g.ev("document.querySelector('[data-check]').click()");
      check(await g.until("!!document.querySelector('#r10p-old')", 5000), `${tag} PROJECTS: download before overwrite`);
      await g.ev("document.querySelector('#r10p-cancel').click()");
      await g.ev("document.querySelectorAll('[data-check]')[1].click()");
      check(await g.until("document.querySelector('#r10p-confirm')?.textContent.includes('Write slot 2')", 5000), `${tag} PROJECTS: confirm empty slot`);
      await g.ev("document.querySelector('#r10p-confirm').click()");
      check(await g.until("document.querySelector('.r10p-msg')?.textContent.includes('Slot 2 verified')", 12000), `${tag} PROJECTS: write and verify`);
    }
    check(g.errors.length === 0, `${tag} PROJECTS: no page errors${g.errors.length ? ": " + g.errors.join(" | ") : ""}`);
    await g.close();
  }
  // ---- REMOTE on the real device.js against the fake FM-1's mirror: the screen, the lights, input, letting go
  {
    const m = await page({ w: 1280, h: 900 });
    await m.go(URL0 + "#remote");
    await m.ev("document.querySelector('#link').click()");
    await m.until("document.querySelector('#devTxt').textContent.includes('r10.groove')", 6000);
    const sent = (h) => `window.__fake.log.includes(${JSON.stringify(h)})`;
    const hex = (b) => b.map((x) => x.toString(16).padStart(2, "0")).join(" ");
    const ctl = (name) => `[...document.querySelectorAll('#view .r10r svg [role=button]')].find(g => g.getAttribute('aria-label') === ${JSON.stringify(name)})`;
    const ptr = (name, type, shift = false) => `${ctl(name)}.dispatchEvent(new PointerEvent('${type}', { bubbles: true, button: 0, pointerId: 7, shiftKey: ${shift} }))`;
    check(await m.until("document.querySelector('#view .r10e-msg').textContent.includes('This editor needs r10.groove 1.0.0') && document.querySelector('#view .r10e-msg a[href=\"#update\"]') !== null", 8000), "REMOTE on older firmware: one line says the editor needs 1.0.0, with UPDATE");
    check(await m.ev("document.querySelector('#view [data-view=panel]').classList.contains('on') && document.querySelector('#view [data-view=grid]').disabled"), "REMOTE on older firmware: the PANEL shows, the editor's views are off");
    check(await m.until(sent(hex(mirrorRequest(2))), 4000), "REMOTE: linked, it asks the FM-1 for its whole screen");
    check(await m.until("(c => { const d = c.getContext('2d').getImageData(60, 70, 1, 1).data; return d[0] > 100 && d[1] > 200; })(document.querySelector('#view .r10r canvas'))", 4000), "REMOTE: the mirrored screen is drawn");
    check(await m.until(`${ctl("SEQ")}.classList.contains('lit') && ${ctl("PLAY STOP")}.classList.contains('red') && ${ctl("HOME")}.classList.contains('dim') && ${ctl("White key 1")}.classList.contains('lit')`, 3000), "REMOTE: the FM-1's lights show on the drawn buttons and keys");
    check(await m.ev("!document.querySelector('#view .r10r').classList.contains('r10r-off') && document.querySelector('#view .r10r-msg').textContent.startsWith('Click a button')"), "REMOTE: live, the line says how to play it");
    await m.shot("desk-remote");
    await m.ev(ptr("HOME", "pointerdown", true)); await m.ev(ptr("HOME", "pointerup", true)); await sleep(200);
    check(await m.ev(`${sent("f0 7d 4c 43 01 40 00 f7")} && ${ctl("HOME")}.classList.contains('held') && document.querySelector('#view .r10r-held').textContent.includes('HOME')`), "REMOTE: shift-click holds HOME (sent, shown, named)");
    await m.ev(ptr("Black key 11", "pointerdown")); await sleep(120); await m.ev(ptr("Black key 11", "pointerup")); await sleep(200);
    check(await m.ev(`${sent("f0 7d 4c 43 02 00 00 00 10 f7")} && ${sent("f0 7d 4c 43 02 00 00 00 00 f7")} && ${ctl("HOME")}.classList.contains('held')`), "REMOTE: a key clicked under the held HOME goes down and up");
    await m.shot("desk-remote-held");
    await m.ev("document.querySelector('#view .r10r svg [role=slider][aria-label^=KNOB1]').dispatchEvent(new WheelEvent('wheel', { deltaY: -100, bubbles: true, cancelable: true }))"); await sleep(200);
    check(await m.ev(sent("f0 7d 4c 43 03 03 41 f7")), "REMOTE: a wheel notch on KNOB1 turns it one click");
    await m.ev("window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Space', bubbles: true })); window.dispatchEvent(new KeyboardEvent('keyup', { code: 'Space', bubbles: true }))"); await sleep(300);
    check(await m.ev(sent("f0 7d 4c 43 01 40 08 f7")), "REMOTE: the space bar presses PLAY (HOME still held)");
    await m.ev("window.__fake.log.length = 0; window.dispatchEvent(new Event('blur'))"); await sleep(300);
    check(await m.ev(`${sent("f0 7d 4c 43 01 00 00 f7")} && !document.querySelector('#view .r10r svg .held') && document.querySelector('#view .r10r-held').textContent === ''`), "REMOTE: the window loses the focus, every held control is let go");
    await m.ev("document.querySelector('#view [data-act=hold]').click()");
    await m.ev(ptr("FX", "pointerdown")); await m.ev(ptr("FX", "pointerup")); await sleep(200);
    check(await m.ev(`${sent("f0 7d 4c 43 01 01 00 f7")} && ${ctl("FX")}.classList.contains('held')`), "REMOTE: with HOLD on, a click holds FX");
    await m.ev("window.__fake.log.length = 0; document.querySelector('[data-m=guide]').click()"); await sleep(600);
    check(await m.ev(`${sent("f0 7d 4c 43 01 00 00 f7")} && ${sent("f0 7d 4c 43 02 00 00 00 00 f7")} && ${sent(hex(mirrorRequest(0)))}`), "REMOTE: leaving the pad lets everything go and turns the mirror off");
    await m.ev("window.__fake.log.length = 0"); await sleep(2600);
    check(await m.ev("window.__fake.log.length === 0"), "REMOTE: left, nothing more is sent (no keep-alive)");
    check(m.errors.length === 0, `REMOTE: no page errors${m.errors.length ? ": " + m.errors.join(" | ") : ""}`);
    await m.close();
  }
  // ---- REMOTE's editor against the fake FM-1 0.5.0 (fake_midi.js: the editor's stand-in in WebAssembly)
  if (await (async () => { const t = await page({ fake: false }); await t.go(URL0); const h = await t.ev("fetch('editor/edit.wasm', { method: 'HEAD' }).then(r => r.ok, () => false)"); await t.close(); return h; })()) {
    const ESHOTS = process.env.EDITOR_SHOTS || SHOTS;
    mkdirSync(ESHOTS, { recursive: true });
    for (const [w, h, tag] of [[1440, 900, "desk"], [390, 844, "phone"]]) {
      const e = await page({ w, h, mobile: w < 600, init: "window.__fakeFrom = '1.0.0';" });
      const eshot = async (name, full = false) => { await e.shot(name, full); writeFileSync(join(ESHOTS, `editor-${tag}-${name}.png`), readFileSync(join(SHOTS, name + ".png"))); };
      await e.go(URL0 + "#remote");
      await e.ev("document.querySelector('#link').click()");
      const D = "window.__fakeEd.m";
      check(await e.until("document.querySelectorAll('#view .r10e-lane[data-t]').length >= 23 && document.querySelector('#view .r10e-sync').textContent === 'LINKED'", 15000), `${tag} EDITOR: linked to 1.0.0, the grid shows 12 tracks and the kit's 11 sounds`);
      await sleep(1200);
      check(await e.ev("document.querySelector('#view [data-view=grid]').classList.contains('on') && !document.querySelector('#view .r10r')"), `${tag} EDITOR: GRID is the default view, no mirror running`);
      check(!(await e.ev(overflow)), `${tag} EDITOR: no sideways overflow`);
      await eshot("grid");
      // even rows (the owner's report): with lengths 12 / 16 / 32 / 64 and the kit, every track and kit-sound row is one
      // height and the header's columns (chip, name, LEN, SPEED, page dots, M, S) stand at one x, on page 1 and page 3
      {
        for (const [t, v] of [[1, 32], [2, 64], [3, 12]]) {
          await e.ev(`document.querySelector('#view .r10e-lane[data-t="${t}"] .r10e-rlen .r10e-v').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))`);
          await e.until("document.querySelector('#view .r10e-in') !== null", 2000);
          await e.ev(`(i => { i.value = '${v}'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))`);
          await sleep(500);
        }
        const even = `(() => {
          const rows = [...document.querySelectorAll('#view .r10e-lane[data-t]')], bad = [];
          const hs = rows.map(r => r.getBoundingClientRect().height);
          if (Math.max(...hs) - Math.min(...hs) > 0.5) bad.push('heights ' + [...new Set(hs.map(x => x.toFixed(1)))].join('/'));
          for (const sel of ['.r10e-chip', '.r10e-tn', '.r10e-rlen', '.r10e-spd', '.r10e-dots', '.r10e-ms:not(.solo)', '.r10e-ms.solo']) {
            const xs = rows.filter(r => !(r.classList.contains('snd') && (sel === '.r10e-tn'))).map(r => r.querySelector('.r10e-lh ' + sel)).filter(q => q && getComputedStyle(q).display !== 'none').map(q => q.getBoundingClientRect().x);
            if (xs.length && Math.max(...xs) - Math.min(...xs) > 0.5) bad.push(sel + ' x ' + [...new Set(xs.map(Math.round))].join('/'));
          }
          for (const r of rows) { const lh = r.querySelector('.r10e-lh'); if (lh.scrollHeight > lh.clientHeight + 1) bad.push('wrapped ' + r.dataset.t); }
          return bad.join('; ');
        })()`;
        const lens = await e.ev("window.__fakeEd.grid().tracks.slice(0, 4).map(x => x.len).join()");
        const b0 = await e.ev(even);
        check(lens === "16,32,64,12" && b0 === "", `${tag} EDITOR: GRID rows even with lengths ${lens} and the kit: one height, the header's columns lined up${b0 ? " (" + b0 + ")" : ""}`);
        await e.ev("document.querySelector('#view .r10e-pg[data-page=\"2\"]').click()"); await sleep(400);
        const b2 = await e.ev(even);
        check(b2 === "", `${tag} EDITOR: GRID rows even on page 3 (page dots, repeats shown)${b2 ? " (" + b2 + ")" : ""}`);
        await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 1e4; document.querySelector('#view .r10e-ghead').scrollIntoView()"); await sleep(200);
        await eshot("grid-even");
        await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 0; document.querySelector('#view .r10e-pg[data-page=\"0\"]').click()"); await sleep(300);
        await e.ev("(f => f.classList.contains('on') || f.click())(document.querySelector('#view .r10e-pg.follow'))"); await sleep(300);
      }
      // the pattern's KEY and SCALE in the top bar (the one place for them): two picklists, one row at desktop width
      check(await e.ev(`(s => s.length === 2 && s[0].options.length === 12 && s[1].options.length === 10)([...document.querySelectorAll('#view .r10e-bar .r10e-kscale select')])`), `${tag} EDITOR: KEY (C..B) and SCALE picklists in the top bar`);
      if (tag === "desk") check(await e.ev("document.querySelector('#view .r10e-bar').getBoundingClientRect().height < 80"), "desk EDITOR: the top bar with KEY and SCALE stays one row");
      else check(await e.ev("(k => k.getBoundingClientRect().right <= innerWidth && k.getBoundingClientRect().height < 50)(document.querySelector('#view .r10e-kscale'))"), "phone EDITOR: KEY and SCALE wrap as a pair, inside the screen");
      const stepEl = (t, i) => `document.querySelector('#view .r10e-lane[data-t="${t}"]:not(.kithead) .st[data-i="${i}"]')`;
      const ptr = (t, i, type, o = "") => `(s => { const r = s.getBoundingClientRect(); s.dispatchEvent(new PointerEvent('${type}', { bubbles: true, button: 0, pointerId: 5, clientX: r.x + r.width / 2, clientY: r.y + r.height / 2 ${o} })); })(${stepEl(t, i)})`;
      if (tag === "desk") {
        // a step on: a click
        const was = await e.ev(`${D}._ew_dev_trig(3, 0, 6)`);
        await e.ev(ptr(3, 6, "pointerdown")); await e.ev(ptr(3, 6, "pointerup"));
        check(await e.until(`${D}._ew_dev_trig(3, 0, 6) === ${was ? 0 : 1} && ${stepEl(3, 6)}.classList.contains('on') === ${!was}`, 3000), "EDITOR: a click turns a step on, on the FM-1 too");
        // a velocity drag on a step that is on (track 2, step 1): down 30 px, one gesture; Cmd-Z takes it back whole
        const vel = () => e.ev(`window.__fakeEd.grid().tracks[1].lanes[0].steps[0][1]`);
        const v0 = await vel();
        await e.ev(ptr(1, 0, "pointerdown"));
        for (const dy of [6, 12, 18, 24, 30]) await e.ev(ptr(1, 0, "pointermove", `, clientY: r.y + r.height / 2 + ${dy}`));
        await e.ev(ptr(1, 0, "pointerup", ", clientY: r.y + r.height / 2 + 30"));
        check(await e.until(`window.__fakeEd.grid().tracks[1].lanes[0].steps[0][1] === ${Math.max(1, v0 - 25)}`, 3000), `EDITOR: a drag down on a step lowers its velocity (${v0} to ${Math.max(1, v0 - 25)})`);
        await sleep(300);
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
        check(await e.until(`window.__fakeEd.grid().tracks[1].lanes[0].steps[0][1] === ${v0}`, 3000), "EDITOR: Cmd-Z: one UNDO on the FM-1 takes the whole drag back");
        // a drag never freezes the grid: the FM-1's own step shows while the hand still holds a step
        const was911 = await e.ev(`${D}._ew_dev_trig(9, 0, 11)`);
        await e.ev(ptr(1, 0, "pointerdown"));
        for (const dy of [6, 12]) await e.ev(ptr(1, 0, "pointermove", `, clientY: r.y + r.height / 2 + ${dy}`));
        await e.ev(`${D}._ew_dev_toggle(9, 11)`);
        check(await e.until(`${stepEl(9, 11)}.classList.contains('on') === ${!was911}`, 3000), "EDITOR: while a step is dragged the grid still follows the FM-1");
        check(await e.ev(`${stepEl(1, 0)}.dataset.v || ''`) !== "", "EDITOR: the dragged step shows its value through the redraw");
        await e.ev(ptr(1, 0, "pointerup", ", clientY: r.y + r.height / 2 + 12"));
        await sleep(300);
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))"); await sleep(400);
        await e.ev(`${D}._ew_dev_toggle(9, 11)`); await sleep(300);
        // MICRO: Alt-drag steps sideways; their bars sit off the grid line
        const microDrag = async (t, i, dx) => {
          await e.ev(ptr(t, i, "pointerdown", ", altKey: true"));
          for (const k of [0.25, 0.5, 0.75, 1]) await e.ev(ptr(t, i, "pointermove", `, altKey: true, clientX: r.x + r.width / 2 + ${dx * k}`));
          const ro = await e.ev(`${stepEl(t, i)}.dataset.v || ''`);
          await e.ev(ptr(t, i, "pointerup", `, altKey: true, clientX: r.x + r.width / 2 + ${dx}`));
          return ro;
        };
        const ro = await microDrag(1, 0, 40);
        check(/^MICRO \+\d+$/.test(ro), `EDITOR: an Alt-drag shows its MICRO while it moves (${ro})`);
        check(await e.until(`${D}._ew_dev_micro(1, 0, 0) > 0 && ${stepEl(1, 0)}.querySelector('b').style.left !== ''`, 3000), "EDITOR: Alt-drag right: MICRO later on the FM-1, the bar drawn off the line");
        for (const [t, i, dx] of [[1, 3, -40], [2, 0, 25], [3, 4, 60]]) {
          if (!(await e.ev(`${D}._ew_dev_trig(${t}, 0, ${i})`))) { await e.ev(ptr(t, i, "pointerdown")); await e.ev(ptr(t, i, "pointerup")); await sleep(300); }
          await microDrag(t, i, dx); await sleep(250);
        }
        check(await e.ev(`${D}._ew_dev_micro(1, 0, 3) < 0`), "EDITOR: Alt-drag left: MICRO earlier");
        await e.ev(`document.querySelector('#view .r10e-gridbox').scrollTop = 0; document.querySelector('#view .r10e-ghead').scrollIntoView()`); await sleep(200);
        await eshot("grid-micro");
        // a redraw keeps the window's place and the grid box's (the owner's jump to the top)
        await e.ev(`document.querySelector('#view .r10e-gridbox').scrollTop = 120; scrollTo(0, 400)`); await sleep(200);
        const place = await e.ev(`JSON.stringify([scrollY, document.querySelector('#view .r10e-gridbox').scrollTop])`);
        await e.ev(ptr(4, 9, "pointerdown")); await e.ev(ptr(4, 9, "pointerup")); await sleep(600);
        await e.ev(`[...document.querySelectorAll('#view .r10e-dock .r10e-nb[data-step="1"]')].find(b => !b.disabled).click()`); await sleep(600);
        const after = await e.ev(`JSON.stringify([scrollY, document.querySelector('#view .r10e-gridbox').scrollTop])`);
        check(place === after && JSON.parse(place)[0] > 0, `EDITOR: editing keeps the window's and the grid's scroll (${place} then ${after})`);
        await e.ev("scrollTo(0, 0)");
        // the right-click menu on a step: its locks, the step off; Esc closes it
        await e.ev(`${stepEl(1, 3)}.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: 300, clientY: 300 }))`);
        check(await e.until("document.querySelector('.r10e-menu') && [...document.querySelectorAll('.r10e-menu button')].map(b => b.textContent).join('|').startsWith('Clear locks on this step')", 2000), "EDITOR: right-click a step: Clear locks on this step, Delete step");
        await e.ev("document.activeElement.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true }))");
        check(await e.until("!document.querySelector('.r10e-menu')", 1000), "EDITOR: Esc closes the menu");
        // LEN in the row; pages of 16 (lengths 16 / 32 / 64 / 12)
        const typeLen = async (t, v) => {
          await e.ev(`document.querySelector('#view .r10e-lane[data-t="${t}"] .r10e-rlen .r10e-v').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))`);
          await e.until("document.querySelector('#view .r10e-in') !== null", 2000);
          await e.ev(`(i => { i.value = '${v}'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))`);
          await sleep(500);
        };
        await typeLen(1, 32); await typeLen(2, 64); await typeLen(3, 12);
        check(await e.until(`window.__fakeEd.grid().tracks.slice(0, 4).map(x => x.len).join() === '16,32,64,12'`, 3000), "EDITOR: LEN typed in the track's row lands (16 32 64 12)");
        check(await e.ev("document.querySelectorAll('#view .r10e-pg[data-page]').length === 4 && document.querySelectorAll('#view .r10e-lane[data-t=\"1\"]:not(.kithead) .st').length === 16"), "EDITOR: 16 steps on show, 4 page buttons (the longest track's 64)");
        await e.ev("document.querySelector('#view .r10e-pg[data-page=\"2\"]').click()"); await sleep(400);
        check(await e.ev("document.querySelector('#view .r10e-lane[data-t=\"1\"]:not(.kithead) .st.rep') !== null && document.querySelector('#view .r10e-lane[data-t=\"2\"]:not(.kithead) .st[data-i=\"32\"][data-step]') !== null && !document.querySelector('#view .r10e-pg.follow').classList.contains('on')"), "EDITOR: page 3: a 32-step track shows its own steps again (dim), the 64-step track its steps 33-48; FOLLOW off");
        await e.ev("document.querySelector('#view .r10e-ghead').scrollIntoView()"); await sleep(200);
        await eshot("grid-pages");
        // the LEN bar of the 12-step track: dragged two steps right
        await e.ev("document.querySelector('#view .r10e-pg[data-page=\"0\"]').click()"); await sleep(300);
        const bar = `document.querySelector('#view .r10e-lane[data-t="3"] [data-lenbar]')`;
        // (the bar's place taken once: it moves with LEN as it is dragged)
        await e.ev(`window.__lb = (r => ({ x: r.x + r.width / 2, y: r.y + 5, w: document.querySelector('#view .r10e-lane[data-t="3"] .st').getBoundingClientRect().width + 2 }))(${bar}.getBoundingClientRect())`);
        const pb = (type, dx) => `(b => b.dispatchEvent(new PointerEvent('${type}', { bubbles: true, button: 0, pointerId: 7, clientX: __lb.x + ${dx} * __lb.w, clientY: __lb.y })))(${bar})`;
        await e.ev(pb("pointerdown", 0)); await e.ev(pb("pointermove", 1)); await e.ev(pb("pointermove", 2));
        check(await e.ev(`(${bar}.dataset.v || '') === 'LEN 14'`), "EDITOR: the row's end bar dragged: LEN 14 shown while it moves");
        await e.ev(pb("pointerup", 2));
        check(await e.until(`window.__fakeEd.grid().tracks[3].len === 14`, 3000), "EDITOR: LEN 14 on the FM-1");
        await e.ev("document.querySelector('#view .r10e-pg.follow').click()"); await sleep(200);
        // ROLL: the bass's notes; a click adds one
        await e.ev("document.querySelector('#view [data-sel=\"1:0\"]').click()"); await sleep(300);
        await e.ev("document.querySelector('#view [data-view=roll]').click()"); await sleep(600);
        check(await e.ev("document.querySelectorAll('#view .r10e-roll .rn').length > 0 && document.querySelectorAll('#view .r10e-keys .rk').length === 49"), "EDITOR: ROLL shows the bass's notes on 49 keys");
        // SCALE picked in the top bar: ROLL's in-key rows tint at once (C MAJOR: 7 rows of 12)
        await e.ev("(s => { s.value = '1'; s.dispatchEvent(new Event('change', { bubbles: true })); })(document.querySelectorAll('#view .r10e-kscale select')[1])");
        check(await e.until("(n => n > 20 && n < 49)(document.querySelectorAll('#view .r10e-rarea .rr.in, #view .r10e-rarea .rr.root').length) && [...document.querySelectorAll('#view .r10e-rarea .rr.root')].every(x => /^C-?\\d/.test(x.dataset.n)) && document.querySelectorAll('#view .r10e-rarea .rr.out').length > 10 && document.querySelectorAll('#view .r10e-keys .rk.root').length >= 4", 3000), "EDITOR: SCALE MAJOR from the top bar: ROLL's rows at once (C rows the named root, in key lighter, the rest darker; the keys marked)");
        // ghost notes: the other tracks' notes, faint, behind, taking no clicks; off and on; they follow the page
        check(await e.ev("document.querySelectorAll('#view .rghosts .gn').length > 0 && getComputedStyle(document.querySelector('#view .rghosts')).pointerEvents === 'none' && +getComputedStyle(document.querySelector('#view .gn')).opacity < 0.5"), "EDITOR: ROLL draws ghost notes, faint and not clickable");
        const gread = await e.ev(`(g => { const r = g.getBoundingClientRect(); document.querySelector('#view .r10e-rarea').dispatchEvent(new PointerEvent('pointermove', { bubbles: true, clientX: r.x + Math.min(3, r.width / 2), clientY: r.y + r.height / 2 })); return document.querySelector('#view [data-r=ghostread]').textContent; })(document.querySelector('#view .gn'))`);
        check(/^([A-Z0-9 ]+) · [A-G]#?-?\d — click to edit \1$/.test(gread), `EDITOR: a ghost under the pointer is named (${gread})`);
        const gl0 = await e.ev("[...document.querySelectorAll('#view .gn')].map(g => g.style.left + g.style.top).join()");
        await e.ev("document.querySelector('#view .r10e-pg[data-page=\"1\"]').click()"); await sleep(400);
        check(await e.ev(`document.querySelectorAll('#view .gn').length > 0 && [...document.querySelectorAll('#view .gn')].map(g => g.style.left + g.style.top).join() !== ${JSON.stringify(gl0)}`), "EDITOR: the ghosts follow the page (page 2: the other tracks' steps there)");
        await e.ev("document.querySelector('#view .r10e-pg[data-page=\"0\"]').click()"); await sleep(300);
        await e.ev("document.querySelector('#view .r10e-pg.follow').click()"); await sleep(200);
        await e.ev("document.querySelector('#view [data-ghost]').click()"); await sleep(300);
        check(await e.ev("!document.querySelector('#view .rghosts') && document.querySelector('#view [data-ghost]').getAttribute('aria-pressed') === 'false'"), "EDITOR: GHOSTS off: no ghost layer");
        await e.ev("document.querySelector('#view [data-ghost]').click()"); await sleep(300);
        await e.ev("document.querySelector('#view .r10e-ghead').scrollIntoView()"); await sleep(300);
        await eshot("roll-ghosts");
        // a ghost clicked: its track in the roll (and on the FM-1); the header's track list goes back
        const gt = await e.ev(`(g => { const r = g.getBoundingClientRect(), a = document.querySelector('#view .r10e-rarea'); for (const t of ['pointerdown', 'pointerup']) a.dispatchEvent(new PointerEvent(t, { bubbles: true, button: 0, pointerId: 6, clientX: r.x + Math.min(3, r.width / 2), clientY: r.y + r.height / 2 })); return g.style.getPropertyValue('--gc'); })([...document.querySelectorAll('#view .gn')].find(g => { const r = g.getBoundingClientRect(); return !document.elementsFromPoint(r.x + Math.min(3, r.width / 2), r.y + r.height / 2).some(x => x.classList.contains('rn')); }))`);
        check(await e.until(`${D}._ew_dev_track() !== 1 && document.querySelector('#view .r10e-rt.on').dataset.rolltrack === String(${D}._ew_dev_track())`, 3000), `EDITOR: a ghost note clicked: its track in the roll, selected on the FM-1 (${gt})`);
        await e.ev("document.querySelector('#view .r10e-rt[data-rolltrack=\"1\"]').click()");
        check(await e.until(`${D}._ew_dev_track() === 1 && document.querySelector('#view .r10e-rt.on').dataset.rolltrack === '1' && document.querySelector('#view .r10e-rt[data-rolltrack="0"]').classList.contains('kit')`, 3000), "EDITOR: the roll's track chips: back to BASS (the KIT shown, dimmed)");
        check(await e.ev("(r => r.length === 12 && new Set(r.map(b => Math.round(b.getBoundingClientRect().top))).size === 1 && document.querySelector('#view .r10e-rtabs').getBoundingClientRect().height === 46)([...document.querySelectorAll('#view .r10e-rt')])"), "EDITOR: ROLL: 12 track chips in one row, the switcher 46 px high");
        await e.ev("document.querySelector('#view .r10e-rt[data-rolltrack=\"0\"]').click()"); await sleep(300);
        check(await e.ev(`${D}._ew_dev_track() === 1 && document.querySelector('#view .r10e-msg').textContent.includes('is a KIT')`), "EDITOR: ROLL: a KIT's chip says its drums are the GRID's, the roll stays");
        const addAt = (col, row) => `(a => { const r = a.getBoundingClientRect(); for (const t of ['pointerdown', 'pointerup']) a.dispatchEvent(new PointerEvent(t, { bubbles: true, button: 0, pointerId: 8, clientX: r.x + r.width / 16 * (${col} + 0.5), clientY: r.y + r.height / 49 * (${row} + 0.5) })); })(document.querySelector('#view .r10e-rarea'))`;
        const emptyCol = await e.ev(`[...Array(16).keys()].find(i => !${D}._ew_dev_trig(1, 0, i))`);
        await e.ev(addAt(emptyCol, 20));
        check(await e.until(`${D}._ew_dev_trig(1, 0, ${emptyCol}) === 1`, 3000), "EDITOR: ROLL: a click on an empty place adds a note there");
        // a chord: a click on its note picks that note alone (its step mates marked); Delete takes that note off only
        await e.ev(addAt(emptyCol, 24));
        check(await e.until(`${D}._ew_dev_note(1, ${emptyCol}, 1) >= 0`, 3000), "EDITOR: ROLL: a click above a note adds a chord note");
        await sleep(300);                                   // (the roll redrawn with it)
        const nsel = `[...document.querySelectorAll('#view .rn[data-step="${emptyCol}"]')]`;
        await e.ev(`(b => { const r = b.getBoundingClientRect(); for (const t of ['pointerdown', 'pointerup']) b.dispatchEvent(new PointerEvent(t, { bubbles: true, button: 0, pointerId: 8, clientX: r.x + 3, clientY: r.y + r.height / 2 })); })(${nsel}.find(b => b.dataset.k === '1'))`);
        await sleep(300);
        check(await e.ev(`${nsel}.filter(b => b.classList.contains('pk')).length === 1 && ${nsel}.filter(b => b.classList.contains('ss')).length === 1`), "EDITOR: ROLL: a chord's note clicked: that note picked, its step mate marked");
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Delete', key: 'Delete', bubbles: true }))");
        check(await e.until(`${D}._ew_dev_note(1, ${emptyCol}, 1) === -1 && ${D}._ew_dev_note(1, ${emptyCol}, 0) >= 0`, 3000), "EDITOR: ROLL: Delete takes that note off, the other stays");
        // a note dragged up slides with the hand, a row at a time: the bar on its new row, the key lit, the note named;
        // nothing sent until the release (one commit)
        {
          const n0 = await e.ev(`${D}._ew_dev_note(1, ${emptyCol}, 0)`);
          const nb = `document.querySelector('#view .rn[data-step="${emptyCol}"]')`;
          await e.ev(`window.__nb = (b => { const r = b.getBoundingClientRect(); return { x: r.x + 3, y: r.y + r.height / 2, top: r.top, rh: document.querySelector('#view .r10e-rarea').getBoundingClientRect().height / 49 }; })(${nb})`);
          const pm = (type, rows) => `(b => b.dispatchEvent(new PointerEvent('${type}', { bubbles: true, button: 0, pointerId: 9, clientX: __nb.x, clientY: __nb.y - ${rows} * __nb.rh })))(${nb})`;
          await e.ev(pm("pointerdown", 0)); await sleep(200);
          const tops = [];
          for (const rows of [1, 2]) { await e.ev(pm("pointermove", rows)); await sleep(150); tops.push(await e.ev(`JSON.stringify([Math.round((__nb.top - ${nb}.getBoundingClientRect().top) / __nb.rh), ${nb}.dataset.v, document.querySelectorAll('#view .rk.tgt').length, ${D}._ew_dev_note(1, ${emptyCol}, 0)])`)); }
          check(JSON.stringify(tops) === JSON.stringify([JSON.stringify([1, noteName(n0 + 1), 1, n0]), JSON.stringify([2, noteName(n0 + 2), 1, n0])]), `EDITOR: ROLL: a note dragged up slides row by row, named, its key lit, nothing sent yet (${tops.join(" ")})`);
          await e.ev(pm("pointerup", 2));
          check(await e.until(`${D}._ew_dev_note(1, ${emptyCol}, 0) === ${n0 + 2}`, 3000), "EDITOR: ROLL: released: the note lands two semitones up");
        }
        await e.ev("document.querySelector('#view .r10e-ghead').scrollIntoView()"); await sleep(400);
        await eshot("roll");
        await e.ev("document.querySelector('#view [data-view=grid]').click()"); await sleep(400);
        // the selection, both ways
        await e.ev("document.querySelector('#view [data-sel=\"1:0\"]').click()");
        check(await e.until(`${D}._ew_dev_track() === 1 && document.querySelector('#view .r10e-who').textContent.includes('BASS')`, 3000), "EDITOR: a track clicked here is selected on the FM-1, its pages docked");
        await e.ev(`window.__fakeEd.devIn(Uint8Array.of(0xF0, 0x7D, 0x52, 0x47, 0x08, 0x05, 99, 0, 0, 0, 14, 5, 0, 0xF7))`);
        check(await e.until("document.querySelector('#view .r10e-lane.sel[data-t=\"5\"]') !== null", 3000), "EDITOR: a track selected on the FM-1 is selected here");
        await e.ev("document.querySelector('#view [data-sel=\"1:0\"]').click()"); await sleep(400);
        // a value: typed as the knob shows it, reset by a double-click
        await e.ev("document.querySelector('#view [data-dock=ENV]').click()"); await sleep(300);
        const cell = (label) => `[...document.querySelectorAll('#view .r10e-dock .r10e-cell')].find(c => c.querySelector('.lab').textContent === ${JSON.stringify(label)})`;
        await e.ev(`${cell("CUTOFF")}.querySelector('.r10e-v').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))`);
        check(await e.until("document.querySelector('#view .r10e-in') !== null", 2000), "EDITOR: a click on a value opens it for typing");
        await e.ev("(i => { i.value = '1.0k'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))");
        check(await e.until(`${cell("CUTOFF")} && ${cell("CUTOFF")}.querySelector('.r10e-v').textContent === '1.0k' && ${D}._ew_dev_base(1, 0, 16) < 127`, 3000), "EDITOR: CUTOFF typed as 1.0k lands on the FM-1");
        await e.ev(`${cell("CUTOFF")}.querySelector('.lab').dispatchEvent(new MouseEvent('click', { bubbles: true, altKey: true }))`);
        check(await e.until(`${D}._ew_dev_base(1, 0, 16) === 127`, 3000), "EDITOR: an Alt-click puts CUTOFF back to its default");
        // typing is a double-click: a single click types nothing; a double-click on a knob or BPM types; right-click Reset
        await e.ev(`${cell("CUTOFF")}.querySelector('.r10e-v').dispatchEvent(new MouseEvent('click', { bubbles: true, detail: 1 }))`); await sleep(400);
        check(await e.ev("document.querySelector('#view .r10e-in') === null"), "EDITOR: a single click on a value types nothing");
        await e.ev(`${cell("CUTOFF")}.querySelector('.r10e-knob').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))`);
        check(await e.until("document.querySelector('#view .r10e-dock .r10e-in') !== null && document.activeElement === document.querySelector('#view .r10e-in')", 2000), "EDITOR: a double-click on a knob types its value");
        await e.ev("(i => { i.value = '2.5k'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))");
        const typed = await e.until(`/^2\\.[3-6]k$/.test(${cell("CUTOFF")}.querySelector('.r10e-v').textContent) && ${D}._ew_dev_base(1, 0, 16) < 127`, 3000);
        check(typed, `EDITOR: 2.5k typed into the knob lands on the nearest value (${await e.ev(`${cell("CUTOFF")}.querySelector('.r10e-v').textContent`)})`);
        await e.ev(`${cell("CUTOFF")}.querySelector('.r10e-knob').dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: 300, clientY: 300 }))`);
        check(await e.until("[...document.querySelectorAll('.r10e-menu button')].some(b => b.textContent === 'Reset to default')", 2000), "EDITOR: right-click on a knob: Reset to default");
        await e.ev("[...document.querySelectorAll('.r10e-menu button')].find(b => b.textContent === 'Reset to default').click()");
        check(await e.until(`${D}._ew_dev_base(1, 0, 16) === 127`, 3000), "EDITOR: the menu's Reset to default lands");
        await e.ev("document.querySelector('#view .r10e-bar [data-r=bpm] .r10e-v').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))");
        check(await e.until("document.querySelector('#view .r10e-bar .r10e-in') !== null", 2000), "EDITOR: a double-click on BPM types it");
        await e.ev("(i => i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })))(document.querySelector('#view .r10e-in'))"); await sleep(200);
        check(await e.ev("document.querySelector('#view .r10e-in') === null"), "EDITOR: Esc leaves the typing, nothing set");
        // a picklist (grouped)
        await e.ev("document.querySelector('#view [data-dock=LFO]').click()"); await sleep(300);
        check(await e.ev(`${cell("DEST")}.querySelectorAll('optgroup').length > 3`), "EDITOR: LFO DEST is a grouped picklist");
        await e.ev(`(s => { s.value = [...s.options].find(o => o.textContent === 'RESO').value; s.dispatchEvent(new Event('change', { bubbles: true })); })(${cell("DEST")}.querySelector('select'))`);
        check(await e.until(`${D}._ew_dev_base(1, 0, 43) === 17`, 3000), "EDITOR: a picklist choice lands (LFO 1 DEST RESO)");
        await e.ev("document.querySelector('#view [data-dock=SOUND]').click()"); await sleep(300);
        // a held step: its fields and locks
        await e.ev(ptr(2, 0, "pointerdown", ", shiftKey: true")); await e.ev(ptr(2, 0, "pointerup"));
        check(await e.until("document.querySelector('#view .r10e-grp.held') !== null && document.querySelector('#view .r10e-notes') !== null", 2000), "EDITOR: Shift-click holds a step: its fields and its notes");
        await sleep(400);
        await eshot("held");
        await e.ev("[...document.querySelectorAll('#view .r10e-grp.held .r10e-cell')].find(c => c.querySelector('.lab').textContent === 'VEL').querySelector('.r10e-v').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))");
        await e.until("document.querySelector('#view .r10e-in') !== null", 2000);
        await e.ev("(i => { i.value = '90'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))");
        check(await e.until("window.__fakeEd.grid().tracks[2].lanes[0].steps[0][1] === 90", 3000), "EDITOR: a double-click on the held step's VEL types it (90)");
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', key: 'Escape', bubbles: true }))");
        check(await e.until("document.querySelector('#view .r10e-grp.held') === null", 2000), "EDITOR: Esc lets the step go");
        // a sticky hold is said across the dock; the bar, a tab or a click elsewhere ends it
        const bar_ = "document.querySelector('#view .r10e-lockbar')";
        await e.ev(ptr(2, 0, "pointerdown", ", shiftKey: true")); await e.ev(ptr(2, 0, "pointerup"));
        check(await e.until(`${bar_} && ${bar_}.tagName === 'BUTTON' && /^LOCKING STEP 1 · .+ — Esc or click here to stop$/.test(${bar_}.textContent)`, 2000), "EDITOR: a sticky hold: the dock's bar says LOCKING STEP 1");
        await e.ev(`${bar_}.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, button: 0 })); ${bar_}.click()`); await sleep(300);
        check(await e.ev(`!${bar_} && !document.querySelector('#view .r10e-grp.held')`), "EDITOR: a click on the bar ends the hold");
        await e.ev(ptr(2, 0, "pointerdown", ", shiftKey: true")); await e.ev(ptr(2, 0, "pointerup")); await sleep(300);
        await e.ev("(b => { b.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, button: 0 })); b.click(); })(document.querySelector('#view [data-dock=ENV]'))"); await sleep(300);
        check(await e.ev(`!!${bar_}`), "EDITOR: a dock tab keeps the hold (its page's knobs then lock the step)");
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', key: 'Escape', bubbles: true }))"); await sleep(300);
        await e.ev(ptr(2, 0, "pointerdown", ", shiftKey: true")); await e.ev(ptr(2, 0, "pointerup")); await sleep(300);
        await e.ev(ptr(5, 0, "pointerdown", ", altKey: true")); await e.ev(ptr(5, 0, "pointerup", ", altKey: true")); await sleep(300);
        check(await e.ev(`!${bar_}`), "EDITOR: a click on another track's step ends the hold");
        await e.ev("document.querySelector('#view [data-dock=SOUND]').click()"); await sleep(200);
        // press and hold: held while the button is down (the bar says so), let go on release, the step not toggled
        const on20 = await e.ev(`${D}._ew_dev_trig(2, 0, 0)`);
        await e.ev(ptr(2, 0, "pointerdown")); await sleep(700);
        check(await e.ev(`${bar_} && ${bar_}.tagName === 'DIV' && /let go of the step/.test(${bar_}.textContent)`), "EDITOR: press and hold: the step held while pressed, said in the dock");
        await sleep(500);
        await e.ev(ptr(2, 0, "pointerup")); await sleep(400);
        check(await e.ev(`!${bar_} && !document.querySelector('#view .r10e-grp.held') && ${D}._ew_dev_trig(2, 0, 0) === ${on20}`), "EDITOR: released: the hold ends, the step stays as it was");
        // Cmd-drag: a rectangle picks steps; a drag on one of them moves their VEL together (one gesture); Esc lets go
        const onB = await e.ev(`[0, 1, 2, 3].filter(i => ${D}._ew_dev_trig(1, 0, i))`);
        await e.ev(ptr(1, 0, "pointerdown", ", metaKey: true"));
        await e.ev(`(s => { const r = s.getBoundingClientRect(); dispatchEvent(new PointerEvent('pointermove', { bubbles: true, pointerId: 5, clientX: r.x + r.width / 2, clientY: r.y + r.height / 2 })); dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 5, clientX: r.x + r.width / 2, clientY: r.y + r.height / 2 })); })(${stepEl(1, 3)})`);
        await sleep(300);
        check(await e.ev(`document.querySelectorAll('#view .r10e-lane[data-t="1"] .st.pk').length === ${onB.length} && ${onB.length} > 1`), `EDITOR: a Cmd-drag rectangle picks the steps that play under it (${onB.length})`);
        await e.ev(`document.querySelector('#view .r10e-gridbox').scrollTop = document.querySelector('#view .r10e-lane[data-t="1"]:not(.kithead)').offsetTop - 120`); await sleep(200);
        await eshot("grid-picked");
        const vb = await e.ev(`JSON.stringify(${JSON.stringify(onB)}.map(i => window.__fakeEd.grid().tracks[1].lanes[0].steps[i][1]))`);
        await e.ev(ptr(1, onB[0], "pointerdown"));
        for (const dy of [6, 12, 18, 24]) await e.ev(ptr(1, onB[0], "pointermove", `, clientY: r.y + r.height / 2 - ${dy}`));
        await e.ev(ptr(1, onB[0], "pointerup", ", clientY: r.y + r.height / 2 - 24"));
        check(await e.until(`JSON.stringify(${JSON.stringify(onB)}.map(i => window.__fakeEd.grid().tracks[1].lanes[0].steps[i][1])) === JSON.stringify(${vb}.map(v => Math.min(127, v + 20)))`, 3000), "EDITOR: a drag up on a picked step: VEL +20 on each picked step");
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
        check(await e.until(`JSON.stringify(${JSON.stringify(onB)}.map(i => window.__fakeEd.grid().tracks[1].lanes[0].steps[i][1])) === ${JSON.stringify(vb)}`, 3000), "EDITOR: one UNDO takes the drag back on every step");
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', key: 'Escape', bubbles: true }))"); await sleep(300);
        check(await e.ev("!document.querySelector('#view .st.pk')"), "EDITOR: Esc lets the picked steps go");
        // Delete / Backspace: the step under the pointer goes off (as a click turns it off), one UNDO; never while typing
        {
          const hs = await e.ev(`[...Array(16).keys()].find(i => ${D}._ew_dev_trig(1, 0, i))`);
          await e.ev(`(s => { const r = s.getBoundingClientRect(); s.dispatchEvent(new PointerEvent('pointermove', { bubbles: true, clientX: r.x + r.width / 2, clientY: r.y + r.height / 2 })); })(${stepEl(1, hs)})`);
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Backspace', key: 'Backspace', bubbles: true }))");
          check(await e.until(`${D}._ew_dev_trig(1, 0, ${hs}) === 0`, 3000), "EDITOR: Backspace turns off the step under the pointer");
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
          check(await e.until(`${D}._ew_dev_trig(1, 0, ${hs}) === 1`, 3000), "EDITOR: one UNDO puts it back");
          await e.ev(`document.querySelector('#view .r10e-lane[data-t="1"] .r10e-rlen .r10e-v').dispatchEvent(new MouseEvent('dblclick', { bubbles: true, detail: 2 }))`);
          await e.until("document.querySelector('#view .r10e-in') !== null", 2000);
          await e.ev("document.querySelector('#view .r10e-in').dispatchEvent(new KeyboardEvent('keydown', { code: 'Backspace', key: 'Backspace', bubbles: true }))"); await sleep(300);
          check(await e.ev(`${D}._ew_dev_trig(1, 0, ${hs}) === 1 && document.querySelector('#view .r10e-in') !== null`), "EDITOR: Backspace while typing a value deletes nothing");
          await e.ev("(i => i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })))(document.querySelector('#view .r10e-in'))"); await sleep(200);
          // DOUBLE: the row's ×2
          const l1 = await e.ev("window.__fakeEd.grid().tracks[1].len");
          await e.ev(`document.querySelector('#view .r10e-lane[data-t="1"] .r10e-x2[data-double]').click()`);
          check(await e.until(`window.__fakeEd.grid().tracks[1].len === ${l1 * 2}`, 3000), `EDITOR: the row's ×2 doubles the track (${l1} to ${l1 * 2})`);
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
          check(await e.until(`window.__fakeEd.grid().tracks[1].len === ${l1}`, 3000), "EDITOR: one UNDO takes the DOUBLE back");
        }
        // no jumps (the owner's "things scroll around all the time"): 40 real clicks around the editor while it plays and
        // follows, the window scrolled to the middle and the grid box scrolled: the window and every scroll box stay
        // exactly put, and nothing shifts (layout-shift ~ 0)
        {
          const places = `JSON.stringify([scrollX, scrollY, ...[...document.querySelectorAll('#view [data-keep]')].map(b => [b.dataset.keep, b.scrollLeft, b.scrollTop])])`;
          await e.ev("window.__ls = 0; new PerformanceObserver(l => { for (const x of l.getEntries()) window.__ls += x.value; }).observe({ type: 'layout-shift' })");
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Space', key: ' ', bubbles: true }))"); await sleep(400);
          await e.ev("scrollTo(0, Math.round((document.documentElement.scrollHeight - innerHeight) / 2)); document.querySelector('#view .r10e-gridbox').scrollTop = 60; document.querySelector('#view .r10e-gridbox').scrollLeft = 0");
          await sleep(300);
          const targets = `(() => { const vis = (el) => { const r = el.getBoundingClientRect(); return r.width > 4 && r.height > 4 && r.top > 4 && r.bottom < innerHeight - 4 && r.left >= 0 && r.right <= innerWidth; };
            const pick = (sel, n) => [...document.querySelectorAll(sel)].filter(vis).slice(0, n);
            return [...pick('#view .r10e-lane:not(.kithead) .st[data-step]', 14), ...pick('#view .r10e-dtabs [data-dock]', 5), ...pick('#view .r10e-lh .r10e-tsel', 6),
              ...pick('#view .r10e-dock .r10e-knob', 5), ...pick('#view .r10e-lh .r10e-ms', 6), ...pick('#view .r10e-pbar [data-page]', 4)]
              .flatMap(el => { const r = el.getBoundingClientRect(), c = el.className.split(' ')[0], at = [Math.round(r.x + r.width / 2), Math.round(r.y + r.height / 2), c];
                return /^(st|r10e-ms)$/.test(c) ? [at, at] : [at]; }); })()`;   // (a step or a mute clicked twice: the pattern as it was)
          const p0 = await e.ev(places), moved = [];
          let n = 0;
          for (let round = 0; n < 40 && round < 1; round++) {
            for (const [x, y, what] of await e.ev(targets)) {
              if (n >= 40) break;
              await e.click(x, y); n++;
              await sleep(120);
              const p1 = await e.ev(places);
              if (p1 !== p0) { moved.push(`${what}: ${p1}`); await e.ev(`(p => { scrollTo(p[0], p[1]); for (const [k, l, t] of p.slice(2)) { const b = document.querySelector('#view [data-keep="' + k + '"]'); if (b) { b.scrollLeft = l; b.scrollTop = t; } } })(${p0})`); }
            }
          }
          const ls = await e.ev("window.__ls");
          check(n >= 40 && moved.length === 0, `EDITOR: ${n} clicks around while playing: the window and the scroll boxes stay put${moved.length ? " (" + moved.slice(0, 4).join(" | ") + ")" : ""}`);
          check(ls < 0.01, `EDITOR: no layout shift while clicking (${ls.toFixed(4)})`);
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Space', key: ' ', bubbles: true }))"); await sleep(300);
          await e.ev("scrollTo(0, 0)");
        }
        // the FX lane (GRID's last row): a drag across steps 3-6, then the punch-ins' picklist (page 1 / page 2); a click on
        // step 10 and WASH; the block's right edge dragged (SPAN 6, live); a move onto WASH red and refused; the dock
        // shows the selected block's K1-K4 and TARGET
        {
          const fx = (i) => `document.querySelector('#view .r10e-fxrow .sx[data-i="${i}"]')`;
          await e.ev("document.querySelector('#view .r10e-pg[data-page=\"0\"]').click()"); await sleep(300);
          const at = (el, type, dx = 0, o = "") => `(s => { const r = s.getBoundingClientRect(); (${type === "pointerdown" ? "s" : "window"}).dispatchEvent(new PointerEvent('${type}', { bubbles: true, button: 0, pointerId: 7, clientX: r.x + r.width / 2 + ${dx}, clientY: r.y + r.height / 2 ${o} })); })(${el})`;
          check(await e.ev("(l => l && getComputedStyle(l).position === 'sticky' && document.querySelectorAll('#view .r10e-fxrow .sx').length === 16)(document.querySelector('#view .r10e-fxlane'))"), "EDITOR: the FX lane under the tracks: 16 steps on the page, kept in view at the grid's bottom");
          await e.ev(at(fx(2), "pointerdown"));
          await e.ev(at(fx(3), "pointermove")); await e.ev(at(fx(5), "pointermove"));
          check(await e.ev(`${fx(2)}.dataset.v === 'STEPS 3-6' && document.querySelectorAll('#view .r10e-fxrow .sx.pk').length === 4`), "EDITOR: FX lane: a drag across steps shows STEPS 3-6 as it goes");
          await e.ev(at(fx(5), "pointerup"));
          check(await e.until("document.querySelectorAll('.r10e-picker [data-pk]').length === 32 && document.querySelectorAll('.r10e-picker .r10e-pkg').length === 2", 2000), "EDITOR: FX lane: then the punch-ins' picklist, PAGE 1 and PAGE 2 (32, the FM-1's names)");
          await e.ev("document.querySelector('.r10e-picker [data-pk=\"0\"]').click()");
          check(await e.until(`${D}._ew_dev_sfx(2, 0) === 1 && ${D}._ew_dev_sfx(2, 1) === 16 && document.querySelector('#view .sfb[data-sfx="2"]') !== null`, 3000), "EDITOR: FX lane: STUTTER over steps 3-6 on the FM-1, drawn as a block");
          await e.ev(at(fx(9), "pointerdown")); await e.ev(at(fx(9), "pointerup"));
          await e.until("document.querySelector('.r10e-picker [data-pk=\"20\"]') !== null", 2000);
          await e.ev("document.querySelector('.r10e-picker [data-pk=\"20\"]').click()");
          check(await e.until(`${D}._ew_dev_sfx(9, 0) === 21`, 3000), "EDITOR: FX lane: a click on step 10, WASH (page 2)");
          const blk = `document.querySelector('#view .sfb[data-sfx="2"]')`;
          const edge = (type, dx) => `(s => { const r = s.getBoundingClientRect(); (${type === "pointerdown" ? "s" : "window"}).dispatchEvent(new PointerEvent('${type}', { bubbles: true, button: 0, pointerId: 7, clientX: r.right - 3 + ${dx}, clientY: r.y + r.height / 2 })); })(${blk})`;
          const pitch = await e.ev(`${fx(3)}.getBoundingClientRect().x - ${fx(2)}.getBoundingClientRect().x`);
          await e.ev(edge("pointerdown", 0));
          await e.ev(`window.__eb = ${blk}.getBoundingClientRect().right - 3`);
          for (const k of [0.5, 1, 1.5, 2]) await e.ev(`window.dispatchEvent(new PointerEvent('pointermove', { bubbles: true, pointerId: 7, clientX: window.__eb + ${pitch * k}, clientY: ${blk}.getBoundingClientRect().y + 10 }))`);
          check(await e.ev(`${blk}.dataset.v === 'SPAN 6' && ${blk}.classList.contains('drag')`), "EDITOR: FX lane: the block's right edge slides with the hand, SPAN 6");
          await e.ev(`window.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 7, clientX: window.__eb + ${pitch * 2}, clientY: 0 }))`);
          check(await e.until(`${D}._ew_dev_sfx(2, 1) === 24`, 3000), "EDITOR: FX lane: SPAN 6 on the FM-1");
          await sleep(400);                                     // (its ACK and the copy's redraw before the next drag)
          await e.ev(at(blk, "pointerdown"));
          await e.ev(`window.__bx = ${blk}.getBoundingClientRect(); window.__bx = window.__bx.x + window.__bx.width / 2`);
          for (const k of [2, 5, 7]) await e.ev(`window.dispatchEvent(new PointerEvent('pointermove', { bubbles: true, pointerId: 7, clientX: window.__bx + ${pitch * k}, clientY: 0 }))`);
          const dg = await e.ev(`JSON.stringify([${blk} && ${blk}.className, ${blk} && ${blk}.dataset.v, [...document.querySelectorAll('#view .sfb')].map(b => b.dataset.sfx + ':' + b.className + ':' + (b.dataset.v || ''))])`);
          check(await e.ev(`!!${blk} && ${blk}.classList.contains('bad') && ${blk}.dataset.v === 'STEP 10'`), `EDITOR: FX lane: dragged onto WASH: STEP 10, red (${dg})`);
          await e.ev(`window.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 7, clientX: window.__bx + ${pitch * 7}, clientY: 0 }))`);
          check(await e.until(`document.querySelector('#view .r10e-msg').textContent.includes('Step 10 already starts WASH') && ${D}._ew_dev_sfx(2, 0) === 1 && !${blk}.classList.contains('bad')`, 3000), "EDITOR: FX lane: refused, said once, the block back at step 3");
          check(await e.ev("document.querySelectorAll('#view .r10e-grp.sfx .r10e-cell').length === 5 && document.querySelector('#view .r10e-grp.sfx select[aria-label=TARGET]') !== null"), "EDITOR: FX lane: the selected block's K1-K4 and TARGET in the dock");
          await e.ev(`document.querySelector('#view .r10e-gridbox').scrollTop = 1e4; document.querySelector('#view .r10e-ghead').scrollIntoView()`); await sleep(300);
          await eshot("fxlane");
          // the right-click menu: another punch-in, delete
          await e.ev(`${blk}.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: 300, clientY: 300 }))`);
          check(await e.until("[...document.querySelectorAll('.r10e-menu button')].map(b => b.textContent).join('|') === 'Change punch-in...|Delete STUTTER'", 2000), "EDITOR: FX lane: right-click a block: Change punch-in, Delete");
          await e.ev("document.querySelector('.r10e-menu button').click()");
          await e.until("document.querySelector('.r10e-picker [data-pk=\"4\"]') !== null", 2000);
          await e.ev("document.querySelector('.r10e-picker [data-pk=\"4\"]').click()");
          check(await e.until(`${D}._ew_dev_sfx(2, 0) === 5`, 3000), "EDITOR: FX lane: STUTTER changed to CRUSH");
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Delete', key: 'Delete', bubbles: true }))");
          check(await e.until(`${D}._ew_dev_sfx(2, 0) === 0`, 3000), "EDITOR: FX lane: Delete takes the selected block off");
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
          check(await e.until(`${D}._ew_dev_sfx(2, 0) === 5`, 3000), "EDITOR: FX lane: one UNDO puts it back");
          await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', key: 'Escape', bubbles: true }))"); await sleep(200);
          // the lane opened (as a kit): a row a punch-in; placed in its own row with no picklist; the one-start rule said
          {
            const before = await e.ev("JSON.stringify([scrollY, Math.round(document.querySelector('#view .r10e-gridbox').getBoundingClientRect().height)])");
            await e.ev("document.querySelector('#view [data-fxopen]').click()"); await sleep(400);
            const after = await e.ev("JSON.stringify([scrollY, Math.round(document.querySelector('#view .r10e-gridbox').getBoundingClientRect().height)])");
            check(await e.ev("[...document.querySelectorAll('#view [data-fxrow]')].map(r => r.dataset.fxrow).join() === '4,20' && document.querySelector('#view [data-fxadd]') !== null") && before === after, `EDITOR: FX lane open: a row each for CRUSH and WASH, + ADD; the window and the grid box stay put (${before} ${after})`);
            const rc = (id, i) => `document.querySelector('#view .r10e-fxrow[data-fxid="${id}"] .sx[data-i="${i}"]')`;
            await e.ev(at(rc(20, 12), "pointerdown")); await e.ev(at(rc(20, 13), "pointermove")); await e.ev(at(rc(20, 13), "pointerup"));
            check(await e.until(`${D}._ew_dev_sfx(12, 0) === 21 && ${D}._ew_dev_sfx(12, 1) === 8 && !document.querySelector('.r10e-picker')`, 3000), "EDITOR: FX lane open: a drag in WASH's row places WASH on steps 13-14 (no picklist)");
            await sleep(400);                                   // (WASH's ACK and its line first)
            await e.ev(at(rc(4, 9), "pointerdown")); await e.ev(at(rc(4, 9), "pointerup"));
            check(await e.until("document.querySelector('#view .r10e-msg').textContent.includes('already starts WASH: one punch-in can start on a step')", 2000) && (await e.ev(`${D}._ew_dev_sfx(9, 0)`)) === 21, "EDITOR: FX lane open: CRUSH where WASH starts: refused, the rule said");
            await e.ev("document.querySelector('#view [data-fxadd]').click()");
            await e.until("document.querySelector('.r10e-picker [data-pk=\"0\"]') !== null", 2000);
            await e.ev("document.querySelector('.r10e-picker [data-pk=\"0\"]').click()"); await sleep(300);
            check(await e.ev("document.querySelector('#view [data-fxrow=\"0\"]') !== null"), "EDITOR: FX lane open: + ADD gives STUTTER a row");
            await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 1e4; document.querySelector('#view .r10e-ghead').scrollIntoView()"); await sleep(300);
            await eshot("fxlane-open");
            // taking blocks off with the hand (the owner's FM-1: added, never gone): a real click on a block's first step,
            // Backspace over a block, Cmd-click two then Delete (one UNDO), each read back from the FM-1's own bytes
            {
              const fb = (st) => `document.querySelector('#view .sfb[data-sfx="${st}"]')`;
              const pos = async (st, dx) => e.ev(`(b => { const r = b.getBoundingClientRect(); return [Math.round(r.x + ${dx}), Math.round(r.y + r.height / 2)]; })(${fb(st)})`);
              let p = await pos(12, 10);
              await e.click(p[0], p[1]);
              check(await e.until(`${D}._ew_dev_sfx(12, 0) === 0 && !${fb(12)}`, 3000), "EDITOR: FX lane: a click on a block's first step takes it off, on the FM-1");
              p = await pos(2, 80);
              await e.click(p[0], p[1]); await sleep(300);
              check(await e.ev(`${D}._ew_dev_sfx(2, 0) === 5 && ${fb(2)}.classList.contains('sel')`), "EDITOR: FX lane: a click further in selects it (it stays)");
              await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Backspace', key: 'Backspace', bubbles: true }))");
              check(await e.until(`${D}._ew_dev_sfx(2, 0) === 0`, 3000), "EDITOR: FX lane: Backspace takes the selected block off");
              await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
              await e.until(`${D}._ew_dev_sfx(2, 0) === 5`, 3000); await sleep(400);
              p = await pos(9, 6);
              await e.ev(`(b => { const r = b.getBoundingClientRect(); b.dispatchEvent(new PointerEvent('pointermove', { bubbles: true, clientX: r.x + 6, clientY: r.y + r.height / 2 })); })(${fb(9)})`);
              await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Delete', key: 'Delete', bubbles: true }))");
              check(await e.until(`${D}._ew_dev_sfx(9, 0) === 0`, 3000), "EDITOR: FX lane: Delete over a block (none selected) takes it off");
              await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
              await e.until(`${D}._ew_dev_sfx(9, 0) === 21`, 3000); await sleep(400);
              for (const st of [2, 9]) { p = await pos(st, 30); await e.click(p[0], p[1], 4); await sleep(200); }
              check(await e.ev(`${fb(2)}.classList.contains('pk') && ${fb(9)}.classList.contains('pk')`), "EDITOR: FX lane: Cmd-click picks two blocks");
              await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Delete', key: 'Delete', bubbles: true }))");
              check(await e.until(`${D}._ew_dev_sfx(2, 0) === 0 && ${D}._ew_dev_sfx(9, 0) === 0`, 3000), "EDITOR: FX lane: Delete takes the picked blocks off together");
              await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))");
              check(await e.until(`${D}._ew_dev_sfx(2, 0) === 5 && ${D}._ew_dev_sfx(9, 0) === 21`, 3000), "EDITOR: FX lane: one UNDO brings both back");
              await sleep(300);
            }
            await e.ev("document.querySelector('#view [data-fxopen]').click()"); await sleep(300);
          }
          // a real double-click types a number wherever LEN or BEATS shows: a track row's LEN, the kit's group row, the LEN
          // bar, BEATS; ½ halves (the steps after kept)
          {
            await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 0; scrollTo(0, 0)"); await sleep(200);
            const typeAt = async (sel, v) => {
              const p = await e.ev(`(q => { q.scrollIntoView({ block: 'center' }); const r = q.getBoundingClientRect(); return [Math.round(r.x + r.width / 2), Math.round(r.y + r.height / 2)]; })(${sel})`);
              await sleep(150);
              await e.dblclick(p[0], p[1]);
              const ok1 = await e.until("document.querySelector('#view .r10e-in') !== null", 1500);
              if (ok1) await e.ev(`(i => { i.value = '${v}'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))`);
              await sleep(500);
              return ok1;
            };
            const undo = async () => { await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyZ', key: 'z', metaKey: true, bubbles: true }))"); await sleep(500); };
            const len = (t) => `window.__fakeEd.grid().tracks[${t}].len`;
            const l4 = await e.ev(len(4));
            check(await typeAt(`document.querySelector('#view .r10e-lane[data-t="4"] .r10e-rlen .r10e-v')`, 24) && await e.until(`${len(4)} === 24`, 2000), "EDITOR: a real double-click on a track row's LEN, 24, Enter: LEN 24 on the FM-1");
            await undo();
            check(await typeAt(`document.querySelector('#view .r10e-lane.kithead[data-t="0"] .r10e-rlen .r10e-v')`, 12) && await e.until(`${len(0)} === 12`, 2000), "EDITOR: a double-click on the KIT's group row LEN types it (12)");
            await undo();
            check(await typeAt(`document.querySelector('#view .r10e-lane[data-t="4"] [data-lenbar]')`, 20) && await e.until(`${len(4)} === 20`, 2000), "EDITOR: a double-click on a track's LEN bar types its LEN (20)");
            await undo();
            check(await typeAt(`[...document.querySelectorAll('#view .r10e-ghead .r10e-tr')].find(x => x.textContent.includes('Beats')).querySelector('.r10e-v')`, 3) && await e.until("window.__fakeEd.grid().beats === 3", 2000), "EDITOR: a double-click on BEATS types it (3)");
            await undo();
            await e.ev(`document.querySelector('#view .r10e-lane[data-t="4"] [data-halve]').click()`);
            check(await e.until(`${len(4)} === ${Math.ceil(l4 / 2)} && document.querySelector('#view .r10e-msg').textContent.includes('LEN ${Math.ceil(l4 / 2)}')`, 2000), `EDITOR: ½ halves track 5 (${l4} to ${Math.ceil(l4 / 2)}), said`);
            await undo();
            check(await e.ev(`${len(4)} === ${l4}`), "EDITOR: one UNDO takes ½ back");
            // ROLL: its header's LEN is the control there (the grid's rows are not on show)
            await e.ev("document.querySelector('#view .r10e-lane[data-t=\"1\"] [data-sel]').click()"); await sleep(300);
            await e.ev("document.querySelector('#view [data-view=roll]').click()"); await sleep(500);
            const l1 = await e.ev(len(1));
            check(await typeAt(`document.querySelector('#view .r10e-ghead .r10e-rlen .r10e-v')`, 24) && await e.until(`${len(1)} === 24`, 2000), `EDITOR: ROLL: a double-click on the header's LEN types it (${l1} to 24)`);
            await eshot("roll-len");
            await undo();
            // a note's right end: a mark and a resize cursor; dragged, the bar stretches live with LEN's readout
            const nb = "[...document.querySelectorAll('#view .r10e-rarea .rn')].find(b => b.getBoundingClientRect().width > 30)";
            check(await e.ev(`getComputedStyle(${nb}.querySelector('u')).cursor === 'ew-resize' && ${nb}.querySelector('u').getBoundingClientRect().width >= Math.max(6, ${nb}.getBoundingClientRect().width * 0.25) - 0.5`), "EDITOR: ROLL: every note's right end is a resize zone (6 px or a quarter of the bar)");
            await e.ev(`window.__nb = (b => { const r = b.getBoundingClientRect(); return { s: b.dataset.step, x: r.right - 2, y: r.y + r.height / 2, w: r.width, cw: document.querySelector('#view .r10e-rarea').getBoundingClientRect().width / 16 }; })(${nb})`);
            const s0 = await e.ev("window.__nb.s"), len0 = await e.ev(`window.__fakeEd.grid().tracks[1].lanes[0].steps[${s0}][2]`);
            await e.ev("document.querySelector(`#view .rn[data-step=\"${window.__nb.s}\"]`).dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, button: 0, pointerId: 9, clientX: window.__nb.x, clientY: window.__nb.y }))");
            for (const k of [0.5, 1, 1.5, 2]) await e.ev(`dispatchEvent(new PointerEvent('pointermove', { bubbles: true, pointerId: 9, clientX: window.__nb.x + window.__nb.cw * ${k}, clientY: window.__nb.y }))`);
            const ro = await e.ev("(b => [b.dataset.v || '', b.getBoundingClientRect().width])(document.querySelector(`#view .rn[data-step=\"${window.__nb.s}\"]`))");
            await eshot("roll-stretch");
            await e.ev("dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 9, clientX: window.__nb.x + window.__nb.cw * 2, clientY: window.__nb.y }))");
            check(/^LEN \d+\.\d\d( MAX)?$/.test(ro[0]) && ro[1] > (await e.ev("window.__nb.w")) + 20, `EDITOR: ROLL: the note's end dragged: the bar stretches as it goes, ${ro[0]}`);
            check(await e.until(`window.__fakeEd.grid().tracks[1].lanes[0].steps[${s0}][2] === Math.min(128, ${len0} + 16)`, 3000), `EDITOR: ROLL: LEN two steps longer on the FM-1 (${len0} to ${len0 + 16})`);
            await undo();
            check(await e.ev(`window.__fakeEd.grid().tracks[1].lanes[0].steps[${s0}][2] === ${len0}`), "EDITOR: ROLL: one UNDO takes the stretch back");
            await e.ev("document.querySelector('#view [data-view=grid]').click()"); await sleep(400);
          }
          // MICRO, with the browser's own input (the owner's report: micro-timing gone, drums and synths): an Alt-drag on a
          // drum step and on a synth step (the readout as it moves, the FM-1's value, the bar drawn off the line), Alt +
          // Right on the cursor's step, the held drum step's MICRO in the dock, an Alt-drag on a note in ROLL
          {
            await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 0; document.querySelector('#view .r10e-pg[data-page=\"0\"]').click()"); await sleep(300);
            const micro = async (t, s, label) => {
              const i = await e.ev(`[...Array(16).keys()].find(i => ${D}._ew_dev_trig(${t}, ${s}, i) && ${D}._ew_dev_micro(${t}, ${s}, i) === 0)`);
              const q = `document.querySelector('#view .r10e-lane[data-t="${t}"][data-s="${s}"] .st[data-i="${i}"]')`;
              const p = await e.ev(`(q => { q.scrollIntoView({ block: 'center' }); const r = q.getBoundingClientRect(); return [Math.round(r.x + r.width / 2), Math.round(r.y + r.height / 2)]; })(${q})`);
              await sleep(150);
              await e.rdrag(p[0], p[1], 40, 0, 1);
              const ro = await e.ev(`${q}.dataset.v || ''`);
              await e.rup(p[0] + 40, p[1], 1);
              const ok1 = await e.until(`${D}._ew_dev_micro(${t}, ${s}, ${i}) > 0 && /left:/.test(${q}.querySelector('b').getAttribute('style'))`, 3000);
              check(/^MICRO \+\d+$/.test(ro) && ok1, `EDITOR: MICRO: a real Alt-drag on a ${label} step: ${ro}, later on the FM-1, its bar off the line`);
              return { i, q, p };
            };
            const kick = await micro(0, 0, "drum");
            await micro(1, 0, "synth");
            // Alt + Right on the cursor's step (the drum step: the arrows put the cursor there first)
            kick.p = await e.ev(`(q => { q.scrollIntoView({ block: 'center' }); const r = q.getBoundingClientRect(); return [Math.round(r.x + r.width / 2), Math.round(r.y + r.height / 2)]; })(${kick.q})`);   // (the page moved since)
            for (const k of [0, 1]) { await e.click(kick.p[0], kick.p[1]); await sleep(500); }   // (off and on again: the cursor there)
            const m0 = await e.ev(`${D}._ew_dev_micro(0, 0, ${kick.i})`);
            await e.ev("document.activeElement && document.activeElement.blur && document.activeElement.blur()");
            await e.rkey("ArrowRight", "ArrowRight", 39, 1);
            check(await e.until(`${D}._ew_dev_micro(0, 0, ${kick.i}) === ${Math.min(12, m0 + 1)} && document.querySelector('#view .r10e-msg').textContent.includes('MICRO')`, 3000), `EDITOR: MICRO: Alt + Right on the cursor's drum step: one unit later (${m0} to ${m0 + 1}), said`);
            // the held drum step: its MICRO in the dock
            await e.click(kick.p[0], kick.p[1], 8); await sleep(400);
            check(await e.ev("[...document.querySelectorAll('#view .r10e-grp.held .r10e-cell .lab')].some(x => x.textContent === 'MICRO')"), "EDITOR: MICRO: a held drum step shows MICRO in the dock");
            await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Escape', key: 'Escape', bubbles: true }))"); await sleep(200);
            // ROLL: an Alt-drag on a note
            await e.ev("document.querySelector('#view .r10e-lane[data-t=\"1\"] [data-sel]').click()"); await sleep(200);
            await e.ev("document.querySelector('#view [data-view=roll]').click()"); await sleep(500);
            const nb = "[...document.querySelectorAll('#view .r10e-rarea .rn')].find(b => b.getBoundingClientRect().width > 30)";
            const np = await e.ev(`(b => { b.scrollIntoView({ block: 'center' }); const r = b.getBoundingClientRect(); return [Math.round(r.x + 8), Math.round(r.y + r.height / 2), +b.dataset.step]; })(${nb})`);
            await sleep(150);
            const nm0 = await e.ev(`${D}._ew_dev_micro(1, 0, ${np[2]})`);
            await e.rdrag(np[0], np[1], 40, 0, 1);
            const nro = await e.ev(`(b => b ? b.dataset.v || '' : '')(document.querySelector('#view .rn[data-step="${np[2]}"][data-v]'))`);
            await e.rup(np[0] + 40, np[1], 1);
            check(await e.until(`${D}._ew_dev_micro(1, 0, ${np[2]}) > ${nm0}`, 3000) && /^MICRO /.test(nro), `EDITOR: MICRO: a real Alt-drag on a note in ROLL: ${nro}, later on the FM-1`);
            await e.ev("document.querySelector('#view [data-view=grid]').click()"); await sleep(400);
          }
          // the dock's header never moves: a synth, the kit (a sound selected) and a MIDI track, every page tab: the
          // header, each tab and the first bank at the same place, no layout shift (a first pass lets the dock reach
          // its tallest; the second is measured)
          {
            const midi = await e.ev("window.__fakeEd.tracks().findIndex(x => x.name === 'MIDI')");
            const sels = ["1:0", "0:3", `${midi}:0`];
            const where = `JSON.stringify((() => { const y = scrollY, r = (q) => { const b = q.getBoundingClientRect(); return [Math.round(b.x), Math.round(b.y + y), Math.round(b.width), Math.round(b.height)]; };
              const d = document.querySelector('#view .r10e-dock'); return [r(d.querySelector('.r10e-dtabs')), [...d.querySelectorAll('.r10e-dtabs .r10e-pt')].map(r), r(d.querySelector('.r10e-who')), r(d.querySelector('.r10e-dbody > .r10e-grp')).slice(0, 2)]; })())`;   // (the first bank's place: its size is the page's
            const seen = new Set(), bad = [];
            for (const pass of [0, 1]) {
              if (pass) await e.ev("window.__ls2 = 0; new PerformanceObserver(l => { for (const x of l.getEntries()) window.__ls2 += x.value; }).observe({ type: 'layout-shift' })");
              for (const sl of sels) {
                await e.ev(`document.querySelector('#view .r10e-lane [data-sel="${sl}"]').click()`); await sleep(300);
                for (const tab of await e.ev("[...document.querySelectorAll('#view .r10e-dtabs [data-dock]')].map(b => b.dataset.dock)")) {
                  await e.ev(`document.querySelector('#view .r10e-dtabs [data-dock="${tab}"]').click()`); await sleep(200);
                  const w = await e.ev(where);
                  if (pass) { seen.add(w); if (seen.size > 1 && bad.length < 2) bad.push(`${sl} ${tab}: ${w}`); }
                }
              }
            }
            const ls2 = await e.ev("window.__ls2");
            check(seen.size === 1, `EDITOR: the dock's header, its six tab places and the first bank stay put over 3 tracks and every tab${bad.length ? " (" + bad.join(" | ") + ")" : ""}`);
            check(ls2 < 0.001, `EDITOR: no layout shift switching tracks and tabs (${ls2.toFixed(4)})`);
            await e.ev("document.querySelector('#view [data-dock=SOUND]').click()"); await sleep(200);
          }
          // the UI audit's findings, each with the browser's own input
          {
            const rect = (sel) => e.ev(`(q => q ? (r => [Math.round(r.x), Math.round(r.y), Math.round(r.width), Math.round(r.height)])(q.getBoundingClientRect()) : null)(document.querySelector(${JSON.stringify(sel)}))`);
            const center = async (sel) => { if (!(await e.ev(`!!document.querySelector(${JSON.stringify(sel)})`))) throw new Error(`no ${sel} (held: ${await e.ev("!!document.querySelector('#view .r10e-lockbar')")})`); await e.ev(`document.querySelector(${JSON.stringify(sel)}).scrollIntoView({ block: 'center' })`); await sleep(150); const r = await rect(sel); return [r[0] + r[2] / 2, r[1] + r[3] / 2]; };
            const prect = (sel) => e.ev(`(q => q ? (r => [Math.round(r.x), Math.round(r.y + scrollY), Math.round(r.width), Math.round(r.height)])(q.getBoundingClientRect()) : null)(document.querySelector(${JSON.stringify(sel)}))`);
            await e.ev("document.querySelector('#view .r10e-lane [data-sel=\"1:0\"]').click()"); await sleep(300);
            await e.ev("document.querySelector('#view [data-dock=SOUND]').click()"); await sleep(300);
            // 1: a held step's fields have their own strip: the banks never move
            const k0 = await rect("#view .r10e-dbody .r10e-knob");
            const hs = await e.ev(`[...Array(16).keys()].find(i => ${D}._ew_dev_trig(1, 0, i))`);
            const sp = await e.ev(`(q => { q.scrollIntoView({ block: 'center' }); const r = q.getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })(document.querySelector('#view .r10e-lane[data-t="1"]:not(.kithead) .st[data-i="${hs}"]'))`);
            const k0b = await rect("#view .r10e-dbody .r10e-knob");
            await e.click(sp[0], sp[1], 8); await sleep(400);
            const k1 = await rect("#view .r10e-dbody .r10e-knob");
            const mic = await e.ev("[...document.querySelectorAll('#view .r10e-sstrip .r10e-cell .lab')].some(x => x.textContent === 'MICRO')");
            await e.rkey("Escape", "Escape", 27); await sleep(300);
            const k2 = await rect("#view .r10e-dbody .r10e-knob");
            check(JSON.stringify(k0b) === JSON.stringify(k1) && JSON.stringify(k1) === JSON.stringify(k2) && mic && k0, `AUDIT 1: a held step's fields (MICRO among them) in the dock's step strip; the banks stay put (${JSON.stringify([k0b, k1, k2])})`);
            // a sticky hold survives every dock control (the owner: a click into the dock ended it, the note unlit): a knob
            // clicked and dragged, a value typed, a tab, a picklist; the held step's NOTE typed; Esc ends it
            {
              const hs2 = await e.ev(`[...Array(16).keys()].find(i => ${D}._ew_dev_trig(1, 0, i))`);
              const stq = `#view .r10e-lane[data-t="1"]:not(.kithead) .st[data-i="${hs2}"]`;
              const sp2 = await center(stq);
              await e.click(sp2[0], sp2[1], 8); await sleep(400);
              const held = () => e.ev(`!!document.querySelector('${stq}.held') && !!document.querySelector('#view .r10e-lockbar') && !!document.querySelector('#view .r10e-sstrip .r10e-grp.held')`);
              const L0 = await e.ev(`${D}._ew_dev_locks(1, -1)`);
              const kq = "#view .r10e-dbody .r10e-cell:not(.off) .r10e-knob";
              const kp = await center(kq);
              await e.click(kp[0], kp[1]); await sleep(300);
              const h1 = await held();
              await e.rdrag(kp[0], kp[1], 0, -40); await e.rup(kp[0], kp[1] - 40); await sleep(600);
              const h2 = await held(), L1 = await e.ev(`${D}._ew_dev_locks(1, -1)`);
              const vq = "#view .r10e-dbody .r10e-cell.num:not(.off) .r10e-v";
              const vp = await center(vq);
              await e.dblclick(vp[0], vp[1]); await sleep(300);
              const typing = await e.ev("document.querySelector('#view .r10e-in') !== null");
              await e.ev("(i => { i.value = '50'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))"); await sleep(600);
              const h3 = await held();
              const lfo = await center("#view [data-dock=LFO]");
              await e.click(lfo[0], lfo[1]); await sleep(400);
              const h4 = await held();
              const sq = "#view .r10e-sstrip .r10e-cell.list:not(.off) select";   // (COND: a list a held step takes)
              let h5 = false;
              if (h4) {
                const selp = await center(sq);
                // (a press on the picklist: the hold stays; its choice made as the browser's list makes it)
                await e.ev(`(s => { const r = s.getBoundingClientRect(); s.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, button: 0, clientX: r.x + 5, clientY: r.y + 5 })); s.focus(); s.value = s.options[Math.min(2, s.options.length - 1)].value; s.dispatchEvent(new Event('change', { bubbles: true })); })(document.querySelector('${sq}'))`); await sleep(600);
                void selp;
                h5 = await held();
              }
              check(h1 && h2 && typing && h3 && h4 && h5 && L1 > L0, `HOLD: Shift-click, then a knob clicked and dragged, a value typed, a tab, a picklist: the hold, its frame and its fields stay; the lock lands on the step (${[h1, h2, typing, h3, h4, h5, L0, L1].join(" ")})`);
              // the held synth step's NOTE in the step strip, typed as a note name: its NOTE lock on the FM-1
              if (!(await held())) { const sp3 = await center(stq); await e.click(sp3[0], sp3[1], 8); await sleep(400); }
              const nq = await e.ev("(c => c ? '#view .r10e-sstrip .r10e-cell:nth-child(' + ([...c.parentElement.children].indexOf(c) + 1) + ') .r10e-v' : '')([...document.querySelectorAll('#view .r10e-sstrip .r10e-cell')].find(c => c.querySelector('.lab').textContent.startsWith('NOTE')))");
              let nOk = false;
              if (nq) {
                const np2 = await center(nq);
                await e.dblclick(np2[0], np2[1]); await sleep(300);
                await e.ev("(i => { i.value = 'D#3'; i.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); })(document.querySelector('#view .r10e-in'))");
                nOk = await e.until(`window.__fakeEd.grid().tracks[1].lanes[0].steps[${hs2}][10] === 51 && document.querySelector('${stq} em.nl') !== null`, 3000);
              }
              check(!!nq && nOk && await held(), "HOLD: the held synth step's NOTE in the step strip; D#3 typed: its NOTE lock on the FM-1, the grid's label shows it, the hold stays");
              await e.rkey("Escape", "Escape", 27); await sleep(300);
              check(await e.ev(`!document.querySelector('${stq}.held') && !document.querySelector('#view .r10e-lockbar')`), "HOLD: Esc ends it");
              const dk = await center("#view [data-dock=SOUND]"); await e.click(dk[0], dk[1]); await sleep(300);
            }
            // 16 + 2: a knob clicked takes the focus            // 16 + 2: a knob clicked takes the focus (the arrows turn it); space still plays, whatever has the focus
            const kc = await center("#view .r10e-dbody .r10e-cell:not(.off) .r10e-knob");
            await e.click(kc[0], kc[1]); await sleep(200);
            check(await e.ev("document.activeElement && document.activeElement.classList.contains('r10e-knob')"), "AUDIT 16: a knob clicked has the focus");
            const tc = await center("#view [data-dock=ENV]");
            await e.click(tc[0], tc[1]); await sleep(300);
            const pl0 = await e.ev(`${D}._ew_dev_playing()`);
            await e.rkey("Space", " ", 32); await sleep(500);
            check(await e.until(`${D}._ew_dev_playing() === ${pl0 ? 0 : 1}`, 2000) && await e.ev("document.querySelector('#view [data-dock=ENV]').classList.contains('on')"), "AUDIT 2: space plays with a tab just clicked (the tab not pressed again)");
            await e.rkey("Space", " ", 32);
            await e.until(`${D}._ew_dev_playing() === ${pl0}`, 2000);
            // 6: a type-in as wide as its value
            const vsel = "#view .r10e-dbody .r10e-cell.num:not(.off) .r10e-v";
            const vw = (await rect(vsel))[2], vc = await center(vsel);
            await e.dblclick(vc[0], vc[1]); await sleep(300);
            const iw = await e.ev("(i => i ? Math.round(i.getBoundingClientRect().width) : -1)(document.querySelector('#view .r10e-in'))");
            await e.rkey("Escape", "Escape", 27); await sleep(200);
            check(Math.abs(iw - vw) <= 1, `AUDIT 6: the type-in is as wide as the value (${iw} / ${vw})`);
            // 8: a picklist's right-click: Reset to default (SPEED's own, not the track's menu)
            await e.ev("document.querySelector('#view .r10e-lane[data-t=\"1\"] .r10e-spd select').dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: 300, clientY: 300 }))");
            check(await e.until("[...document.querySelectorAll('.r10e-menu button')].map(b => b.textContent).join('|') === 'Reset to default'", 2000), "AUDIT 8: right-click on SPEED: Reset to default");
            await e.rkey("Escape", "Escape", 27);
            // 7: a menu of only disabled items closes with Esc
            const off = await e.ev(`[...Array(16).keys()].find(i => !${D}._ew_dev_trig(9, 0, i))`);
            await e.ev(`document.querySelector('#view .r10e-lane[data-t="9"] .st[data-i="${off}"]').dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: 300, clientY: 300 }))`);
            const allOff = await e.until("document.querySelector('.r10e-menu') && [...document.querySelectorAll('.r10e-menu button')].every(b => b.disabled)", 2000);
            await e.rkey("Escape", "Escape", 27); await sleep(200);
            check(allOff && await e.ev("!document.querySelector('.r10e-menu')"), "AUDIT 7: a menu of only disabled items closes with Esc");
            // 11: a double-click on a GRID step is one click (one toggle)
            const dst = `document.querySelector('#view .r10e-lane[data-t="9"] .st[data-i="${off}"]')`;
            const dp = await e.ev(`(q => { q.scrollIntoView({ block: 'center' }); const r = q.getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })(${dst})`);
            await e.dblclick(dp[0], dp[1]); await sleep(700);
            check(await e.ev(`${D}._ew_dev_trig(9, 0, ${off}) === 1`), "AUDIT 11: a double-click on a GRID step turns it on once");
            await e.click(dp[0], dp[1]); await sleep(500);
            // 18: the FX lane on the grid box's bottom edge
            await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 0"); await sleep(200);
            const gb = await rect("#view .r10e-gridbox"), fl = await rect("#view .r10e-fxlane.kithead");
            check(Math.abs((gb[1] + gb[3]) - (fl[1] + fl[3])) <= 1, `AUDIT 18: the FX lane sits on the grid box's bottom (no strip under it: ${gb[1] + gb[3]} / ${fl[1] + fl[3]})`);
            // 3 + 15: the same frame in every view: the band, the grid and roll boxes, the dock; the main area's edge
            const frame = async () => JSON.stringify([(await prect("#view .r10e-main")).slice(0, 3), await prect("#view .r10e-rtabs")]);   // (the main area's edge and width: its height is the view's
            const fGrid = await frame(), dGrid = await prect("#view .r10e-main > .r10e-dock");
            const frames = [];
            for (const v of ["roll", "pages", "mixer", "patterns", "punch", "grid"]) {
              await e.ev(`document.querySelector('#view [data-view=${v}]').click()`); await sleep(500);
              frames.push([v, await frame(), v === "roll" ? await prect("#view .r10e-main > .r10e-dock") : null]);
            }
            const badF = frames.filter(([v, f, d]) => f.split("],[")[0] !== fGrid.split("],[")[0] || (v !== "x" && JSON.parse(f)[1].join() !== JSON.parse(fGrid)[1].join()) || (d && (d[1] !== dGrid[1] || d[3] !== dGrid[3])));
            check(!badF.length, `AUDIT 3/15: every view the same edge and track band; ROLL's dock where GRID's is, the same height${badF.length ? " (" + badF.map((x) => x[0] + " " + x[1]).join(" ") + " vs " + fGrid + ")" : ""}`);
            // 4: the page bar keeps four places; ROLL's ghost readout a fixed field
            check(await e.ev("document.querySelectorAll('#view .r10e-pbar .r10e-pg:not(.follow)').length === 4"), "AUDIT 4: the page bar keeps 4 places");
            await e.ev("document.querySelector('#view [data-view=roll]').click()"); await sleep(500);
            const gw0 = await rect("#view .r10e-ghosts"), lk0 = await rect("#view .r10e-ghead .r10e-locks");
            await e.ev("document.querySelector('#view [data-r=ghostread]').textContent = 'TRACK NAME · C#4 — click to edit TRACK NAME'"); await sleep(100);
            check(JSON.stringify(gw0) === JSON.stringify(await rect("#view .r10e-ghosts")) && JSON.stringify(lk0) === JSON.stringify(await rect("#view .r10e-ghead .r10e-locks")), "AUDIT 4: a ghost note's readout moves nothing in ROLL's header");
            // 10: PANEL left with Alt + G
            await e.ev("document.querySelector('#view [data-view=panel]').click()"); await sleep(800);
            await e.rkey("KeyG", "g", 71, 1);
            check(await e.until("document.querySelector('#view [data-view=grid]').classList.contains('on')", 2000), "AUDIT 10: Alt + G leaves PANEL for GRID");
            await sleep(500);
            // 12: PUNCH's pads on the keys (Q: pad 1, held while the key is)
            await e.ev("document.querySelector('#view [data-view=punch]').click()"); await sleep(500);
            await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyQ', key: 'q', bubbles: true }))");
            const q1 = await e.until(`${D}._ew_dev_keyon() === 1`, 2000);
            await e.ev("document.dispatchEvent(new KeyboardEvent('keyup', { code: 'KeyQ', key: 'q', bubbles: true }))");
            check(q1 && await e.until(`${D}._ew_dev_keyon() === 0`, 2000) && await e.ev("document.querySelector('#view [data-pin=\"0\"] kbd').textContent === 'Q'"), "AUDIT 12: in PUNCH, Q plays pad 1 while held (its key printed on it)");
            // 13: the MIXER's M on one line, names in full (cut with a tooltip)
            await e.ev("document.querySelector('#view [data-view=mixer]').click()"); await sleep(500);
            check(await e.ev("new Set([...document.querySelectorAll('#view .r10e-strips .r10e-strip > .r10e-msrow')].map(m => Math.round(m.getBoundingClientRect().top))).size === 1 && [...document.querySelectorAll('#view .r10e-strip .r10e-tn')].every(n => n.title.length > 0)"), "AUDIT 13: the MIXER's M / S on one line, every name with its full name on hover");
            // 14: dimmed steps by colour, not opacity
            await e.ev("document.querySelector('#view [data-view=grid]').click()"); await sleep(500);
            check(await e.ev("[...document.querySelectorAll('#view .st.out, #view .st.rep')].every(q => getComputedStyle(q).opacity === '1')"), "AUDIT 14: steps past LEN and repeats dimmed by colour (opacity 1)");
            // 5: the pattern box a fixed width
            check(await e.ev("getComputedStyle(document.querySelector('#view .r10e-pat')).width === '230px'"), "AUDIT 5: the pattern box a fixed width");
          }
          // a KIT selected: ROLL off (the tab, the key); in ROLL, selecting a KIT goes back to GRID, said
          {
            await e.ev("document.querySelector('#view .r10e-lane [data-sel=\"0:3\"]').click()"); await sleep(300);
            check(await e.ev("(b => b.disabled && /melodic/.test(b.dataset.tip))(document.querySelector('#view .r10e-tabs [data-view=roll]'))"), "EDITOR: a KIT selected: the ROLL tab is off, its tip says why");
            await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyR', key: 'r', bubbles: true }))"); await sleep(300);
            check(await e.ev("document.querySelector('#view [data-view=grid]').classList.contains('on') && document.querySelector('#view .r10e-msg').textContent.includes('ROLL is for melodic tracks')"), "EDITOR: R with a KIT selected: stays in GRID, said");
            await e.ev("document.querySelector('#view .r10e-lane [data-sel=\"1:0\"]').click()"); await sleep(300);
            await e.ev("document.querySelector('#view [data-view=roll]').click()"); await sleep(400);
            await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Digit1', key: '1', bubbles: true }))");
            check(await e.until("document.querySelector('#view [data-view=grid]').classList.contains('on') && document.querySelector('#view .r10e-msg').textContent.includes('is a KIT: back to GRID')", 2000), "EDITOR: in ROLL, track 1 (a KIT) selected: GRID, said");
          }
          await e.ev("document.querySelector('#view .r10e-gridbox').scrollTop = 0; scrollTo(0, 0)");
          // PUNCH: the pads, held with the hand, LATCH; the knobs of the pad played last
          await e.ev("document.querySelector('#view [data-view=punch]').click()"); await sleep(500);
          check(await e.ev("document.querySelectorAll('#view .r10e-pads [data-pin]').length === 16 && document.querySelectorAll('#view .r10e-pknobs .r10e-cell').length === 4") && (await e.ev(`${D}._ew_dev_arm() & 2`)) === 2, "EDITOR: PUNCH: 16 pads a page, K1-K4, the pre-roll's wish on the FM-1");
          const pad = (id) => `document.querySelector('#view [data-pin="${id}"]')`;
          await e.ev(at(pad(4), "pointerdown"));
          check(await e.until(`${D}._ew_dev_keyon() === 16 && ${pad(4)}.classList.contains('on')`, 2000), "EDITOR: PUNCH: CRUSH held: it sounds on the FM-1, the pad lit");
          await e.ev("document.querySelector('#view .r10e-phead').scrollIntoView()"); await sleep(300);
          await eshot("punch");
          await e.ev(at(pad(4), "pointerup"));
          check(await e.until(`${D}._ew_dev_keyon() === 0 && !${pad(4)}.classList.contains('on')`, 2000), "EDITOR: PUNCH: let go: off");
          await e.ev("document.querySelector('#view [data-ppage=\"1\"]').click()"); await sleep(300);
          check(await e.ev(`${pad(16)} !== null && ${pad(16)}.textContent.includes('SCRATCH')`), "EDITOR: PUNCH: page 2 (SCRATCH ..)");
          await e.ev("document.querySelector('#view [data-latch]').click()"); await sleep(200);
          await e.ev(at(pad(20), "pointerdown")); await e.ev(at(pad(20), "pointerup"));
          check(await e.until(`${D}._ew_dev_keyon() === ${1 << 20}`, 2000), "EDITOR: PUNCH: LATCH: a click keeps WASH on");
          await e.ev("document.querySelector('#view [data-view=grid]').click()");
          check(await e.until(`${D}._ew_dev_keyon() === 0 && (${D}._ew_dev_arm() & 2) === 0`, 2000), "EDITOR: PUNCH: leaving the view lets go");
          await sleep(400);
        }
        // the FM-1's own edit reaches the grid
        await e.ev(`${D}._ew_dev_toggle(9, 11)`);
        check(await e.until(`${stepEl(9, 11)}.classList.contains('on')`, 3000), "EDITOR: a step set on the FM-1 shows in the grid");
        // mute, the mixer
        await e.ev("document.querySelector('#view [data-view=mixer]').click()"); await sleep(400);
        check(await e.ev("document.querySelectorAll('#view .r10e-strip').length === 12 && document.querySelectorAll('#view .r10e-strips .r10e-fader').length === 10 && document.querySelector('#view .r10e-meter[data-t=out]') !== null"), "EDITOR: MIXER: 12 strips (two MIDI), the returns and the master's meter");
        check(await e.ev("document.querySelectorAll('#view .r10e-kitmix .r10e-dstrip').length === 11 && document.querySelectorAll('#view .r10e-kitmix .r10e-meter').length === 0"), "EDITOR: MIXER: the kit's 11 drums as strips (no meters of their own)");
        await e.ev("document.querySelector('#view .r10e-dstrip [data-sel=\"0:4\"]').click()");
        check(await e.until(`window.__fakeEd.m._ew_dev_track() === 0 && document.querySelector('#view .r10e-dstrip.sel [data-sel=\"0:4\"]') !== null`, 3000), "EDITOR: MIXER: a drum strip clicked selects that sound (and the kit on the FM-1)");
        await e.ev("document.querySelector('#view .r10e-dstrip [data-ms=\"0:4\"][data-kind=mute]').click()");
        check(await e.until("document.querySelector('#view .r10e-dstrip [data-ms=\"0:4\"][data-kind=mute]').classList.contains('on')", 3000), "EDITOR: MIXER: a drum's M mutes it");
        await e.ev("document.querySelector('#view .r10e-dstrip [data-ms=\"0:4\"][data-kind=mute]').click()");
        // KIT SIZE 22 (the kit's SOUND page, its KIT bank's SIZE +)
        await e.ev("document.querySelector('#view [data-view=grid]').click()"); await sleep(400);
        await e.ev("document.querySelector('#view .kithead [data-sel]').click()"); await sleep(300);
        await e.ev("document.querySelector('#view [data-dock=SOUND]').click()"); await sleep(300);
        await e.ev(`${cell("SIZE")}.querySelector('.r10e-nb[data-step="1"]').click()`); await sleep(600);
        await e.ev("document.querySelector('#view [data-view=mixer]').click()"); await sleep(400);
        check(await e.until("document.querySelectorAll('#view .r10e-kitmix .r10e-dstrip').length === 22", 4000), "EDITOR: MIXER: KIT SIZE 22: 22 drum strips");
        check(!(await e.ev(overflow)), "EDITOR: MIXER with a 22-drum kit open: no sideways page scroll at 1440 px");
        check(await e.ev("(d => d.scrollWidth <= d.clientWidth + 1)(document.querySelector('#view .r10e-dstrips'))"), "EDITOR: MIXER: the 22 drums fit the width (no scroll inside either)");
        await sleep(400);
        await eshot("mixer-kit", true);
        await e.ev("document.querySelector('#view [data-mixopen=\"0\"]').click()"); await sleep(300);
        check(await e.ev("!document.querySelector('#view .r10e-kitmix')"), "EDITOR: MIXER: the kit's arrow closes its drums");
        await e.ev("document.querySelector('#view [data-mixopen=\"0\"]').click()"); await sleep(300);
        await e.ev("document.querySelector('#view .r10e-strip [data-ms=\"1:-1\"][data-kind=mute]').click()");
        check(await e.until("document.querySelector('#view .r10e-strip [data-ms=\"1:-1\"][data-kind=mute]').classList.contains('on')", 3000), "EDITOR: MIXER: M mutes track 2 (shown from the FM-1's telemetry)");
        await e.ev("document.querySelector('#view .r10e-strip [data-ms=\"1:-1\"][data-kind=mute]').click()");
        await sleep(400);
        await eshot("mixer");
        // patterns: PLAY, a pattern queued
        await e.ev("document.querySelector('#view [data-view=patterns]').click()"); await sleep(400);
        await e.ev("document.querySelector('#view [data-act=play]').click()");
        check(await e.until(`${D}._ew_dev_playing() === 1 && document.querySelector('#view [data-act=play]').classList.contains('on')`, 3000), "EDITOR: PLAY");
        await e.ev("document.querySelector('#view .r10e-pp[data-p=\"2\"]').click()");
        check(await e.until("document.querySelector('#view .r10e-pp[data-p=\"2\"]').classList.contains('queued') && document.querySelector('#view [data-r=queued]').textContent.includes('A3')", 3000), "EDITOR: a pattern clicked while playing is queued");
        await eshot("patterns");
        await e.ev("document.querySelector('#view [data-view=grid]').click()"); await sleep(600);
        check(await e.until("document.querySelector('#view .ph') !== null", 3000), "EDITOR: playing, the grid shows the playheads");
        await eshot("grid-playing");
        await e.ev("document.dispatchEvent(new KeyboardEvent('keydown', { code: 'Space', key: ' ', bubbles: true }))");
        check(await e.until(`${D}._ew_dev_playing() === 0`, 3000), "EDITOR: the space bar stops");
        await e.ev("document.querySelector('#view [data-view=pages]').click()"); await sleep(600);
        await e.ev("document.querySelectorAll('#view [data-rolltrack]')[1].click()");
        check(await e.until("document.querySelectorAll('#view [data-sound]').length === 2 && document.querySelector('.r10e-sounds').textContent.includes('Wire')", 3000), "EDITOR: PAGES offers both BASS sounds");
        await e.ev("document.querySelectorAll('#view [data-sound]')[1].click()");
        check(await e.until(`${D}._ew_dev_base(1, 0, 3) === 83`, 3000), "EDITOR: linked device received Wire");
        await eshot("pages");
        await e.ev("document.querySelector('#view [data-view=panel]').click()");
        check(await e.until("document.querySelector('#view .r10r svg .ctl') !== null", 4000), "EDITOR: PANEL shows the FM-1's panel");
        await sleep(800);
        await eshot("panel");
      } else {
        for (const v of ["pages", "mixer", "patterns", "punch"]) {
          await e.ev(`document.querySelector('#view [data-view=${v}]').click()`); await sleep(700);
          check(!(await e.ev(overflow)), `phone EDITOR ${v.toUpperCase()}: no sideways overflow`);
          await e.ev("document.querySelector('#view .r10e').scrollIntoView()"); await sleep(200);
          await eshot(v);
        }
      }
      check(e.errors.length === 0, `${tag} EDITOR: no page errors${e.errors.length ? ": " + e.errors.join(" | ") : ""}`);
      await e.close();
    }
  }
  // ---- DEFAULTS on the real device.js against the fake FM-1: read on link, SEND, the refusal while playing, FACTORY
  if (await (async () => { const t = await page({ fake: false }); await t.go(URL0); const h = await t.ev("fetch('defaults/defaults.js', { method: 'HEAD' }).then(r => r.ok, () => false)"); await t.close(); return h; })()) {
    const d = await page({ w: 1280, h: 900, init: "window.__fakeFrom = '0.4.1';" });
    await d.go(URL0 + "#defaults");
    await d.until("document.querySelector('#view .r10d') !== null", 5000);
    await d.ev("document.querySelector('#link').click()");
    await d.until("document.querySelector('#devTxt').textContent.includes('r10.groove')", 6000);
    const sent = (h) => `window.__fake.log.some(l => l.startsWith(${JSON.stringify(h)}))`;
    const msgHas = (t) => `document.querySelector('#view .r10d-msg').textContent.includes(${JSON.stringify(t)})`;
    check(await d.until(`${sent("f0 7d 52 47 07 01 f7")} && ${msgHas("factory defaults")}`, 4000), "DEFAULTS: linked, it reads the FM-1 (none stored: the factory defaults)");
    check(await d.ev("!document.querySelector('#view [data-act=send]').disabled"), "DEFAULTS: linked, SEND is live");
    check(await d.ev("document.querySelector('select[data-f=engine_2] option[value=\"14\"]')?.textContent === 'WAVETABLE' && !document.querySelector('select[data-f=engine_2] option[value=\"18\"]')"), "DEFAULTS: 0.4.1 offers WAVETABLE and omits ACID");
    // KEY VEL FIXED, BPM typed (held to 300), LEN stepped, a picklist, an engine; two kits at most
    await d.ev("document.querySelector('#view .r10d-seg[data-f=key_vel] [data-v=\"1\"]').click()");
    check(await d.ev("!document.querySelector('#view [data-row=key_lvl] input').disabled && document.querySelector('#view .r10d-seg[data-f=key_vel] [data-v=\"1\"]').getAttribute('aria-checked') === 'true'"), "DEFAULTS: KEY VEL FIXED turns LEVEL on");
    await d.ev("(i => { i.value = '999'; i.dispatchEvent(new Event('change', { bubbles: true })); })(document.querySelector('#view input[data-f=bpm]'))");
    check(await d.ev("document.querySelector('#view input[data-f=bpm]').value === '300'"), "DEFAULTS: a typed tempo is held to its range");
    await d.ev("(i => { i.value = '90'; i.dispatchEvent(new Event('change', { bubbles: true })); })(document.querySelector('#view input[data-f=bpm]'))");
    await d.ev("document.querySelector('#view [data-for=len][data-step=\"1\"]').click()");
    check(await d.ev("document.querySelector('#view input[data-f=len]').value === '17'"), "DEFAULTS: + steps a number");
    await d.ev("(s => { s.value = '2'; s.dispatchEvent(new Event('change', { bubbles: true })); })(document.querySelector('#view select[data-f=scale]'))");
    await d.ev("(s => { s.value = '0'; s.dispatchEvent(new Event('change', { bubbles: true })); })(document.querySelector('#view select[data-f=engine_3]'))");
    check(await d.ev("document.querySelector('#view select[data-f=engine_5] option[value=\"0\"]').disabled && !document.querySelector('#view select[data-f=engine_1] option[value=\"0\"]').disabled"), "DEFAULTS: with two kits chosen, no third track can pick KIT");
    check(await d.ev(msgHas("Press SEND")), "DEFAULTS: changed, the line says to press SEND");
    await d.ev("window.__fakePlaying = true; document.querySelector('#view [data-act=send]').click()");
    check(await d.until(msgHas("Press PLAY on it to stop"), 3000), "DEFAULTS: the FM-1 playing, SEND says to stop it first");
    await d.ev("window.__fakePlaying = false; document.querySelector('#view [data-act=send]').click()");
    check(await d.until(`${msgHas("Saved on the FM-1")} && ${sent("f0 7d 52 47 07 00")}`, 3000), "DEFAULTS: SEND stores the form on the FM-1");
    check(await d.ev("(r => r && r[0] === 1 && r[1] === 1 && r[5] === 90 && r[8] === 2 && r[10] === 17 && r[23] === 0)(window.__fake.defs)"), "DEFAULTS: the FM-1 holds what the form showed");
    await d.shot("desk-defaults-saved");
    // opened again: the form is what the FM-1 holds
    await d.ev("document.querySelector('[data-m=update]').click()"); await sleep(400);
    await d.ev("document.querySelector('[data-m=defaults]').click()");
    check(await d.until(`document.querySelector('#view .r10d') && ${msgHas("your defaults on the FM-1")} && document.querySelector('#view input[data-f=bpm]').value === '90' && document.querySelector('#view select[data-f=engine_3]').value === '0'`, 4000), "DEFAULTS: opened again, it shows what the FM-1 holds");
    // FACTORY: asked once, the second press removes them
    await d.ev("document.querySelector('#view [data-act=factory]').click()");
    check(await d.ev(`${msgHas("Press FACTORY again")} && window.__fake.defs !== null`), "DEFAULTS: FACTORY asks before it removes anything");
    await d.ev("document.querySelector('#view [data-act=factory]').click()");
    check(await d.until(`${msgHas("factory defaults again")} && window.__fake.defs === null && document.querySelector('#view input[data-f=bpm]').value === '120'`, 3000), "DEFAULTS: FACTORY again removes them, the form is the factory values");
    check(!(await d.ev(overflow)), "DEFAULTS: no sideways overflow");
    check(d.errors.length === 0, `DEFAULTS: no page errors${d.errors.length ? ": " + d.errors.join(" | ") : ""}`);
    // The link can return an unknown record version. The stale form cannot be sent.
    await d.ev("window.__fake.defs = [2, ...Array(35).fill(0)]; document.querySelector('[data-m=update]').click()");
    await d.ev("document.querySelector('[data-m=defaults]').click()");
    check(await d.until("document.querySelector('.r10d-msg')?.textContent.includes('did not read') && document.querySelector('[data-act=send]').disabled && document.querySelector('[data-act=factory]').disabled", 4000), "DEFAULTS: failed read leaves writes disabled");
    await d.close();
    // an FM-1 on older firmware: one line, nothing sent
    const o = await page({ w: 1280, h: 900, init: "window.__fakeFrom = '0.4.0';" });
    await o.go(URL0 + "#defaults");
    await o.until("document.querySelector('#view .r10d') !== null", 5000);
    await o.ev("document.querySelector('#link').click()");
    check(await o.until("document.querySelector('#view .r10d-msg').textContent.includes('needs r10.groove 0.4.1 or newer')", 6000), "DEFAULTS: older firmware, the line says to update");
    check(await o.ev("document.querySelector('#view [data-act=send]').disabled && !window.__fake.log.some(l => l.startsWith('f0 7d 52 47 07'))"), "DEFAULTS: older firmware, nothing is sent");
    await o.close();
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
