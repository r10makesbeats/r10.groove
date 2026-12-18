// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The page's one FM-1 connection, on fm1-base's port finding (lib/fm1ports.js, MPL-2.0): a port pair found by the
// screen reader's HELLO (every fm1-base firmware answers it with its name and version: "r10.groove 0.2.24").
//   import { device } from "./device.js";
//   const { name, version } = await device.connect();   // throws (code "nomidi", "denied", "notfound")
//   device.connected; device.send(Uint8Array); const off = device.onSysex((msg) => ...); device.onChange(() => ...)
// Listens with addEventListener, never onmidimessage: fm1ota.js's Updater sets onmidimessage on the same input
// during an install, and both must hear the port. During an install (device.hold) a lost port is expected and the
// page does not search again by itself.
import { askAll, pairs, IS_BLUETOOTH } from "./lib/fm1ports.js";

const fail = (code, msg) => Object.assign(new Error(msg), { code });
const sysexCbs = new Set(), changeCbs = new Set();
let access = null, port = null, busy = null;

function emit() { for (const cb of [...changeCbs]) { try { cb(device); } catch (e) { console.error(e); } } }
function onMessage(e) {
  const d = e.data;
  if (!d || d[0] !== 0xF0) return;
  for (const cb of [...sysexCbs]) { try { cb(d); } catch (err) { console.error(err); } }
}
function detach() {
  if (!port) return;
  try { port.input.removeEventListener("midimessage", onMessage); } catch (_) { /* gone */ }
  port = null;
  emit();
}
function attach(p) {
  port = p;
  p.input.addEventListener("midimessage", onMessage);
  emit();
}

async function midi() {
  if (access) return access;
  if (typeof navigator === "undefined" || !navigator.requestMIDIAccess) throw fail("nomidi", "This browser has no Web MIDI, so it can't reach the FM-1.");
  try { access = await navigator.requestMIDIAccess({ sysex: true }); }
  catch (_) { throw fail("denied", "The browser did not allow MIDI for this page. Allow it in the site settings."); }
  access.addEventListener("statechange", () => {
    if (port && (port.input.state === "disconnected" || port.output.state === "disconnected")) detach();
    else emit();
  });
  return access;
}

const versionOf = (fw) => { const m = /\s(\d+\.\d+(?:\.\d+)?(?:-[A-Za-z0-9]+)?)\s*$/.exec(fw || ""); return m ? m[1] : null; };

export const device = {
  get connected() { return !!port && port.input.state !== "disconnected" && port.output.state !== "disconnected"; },
  get name() { return port ? port.firmware : ""; },
  get version() { return port ? versionOf(port.firmware) : null; },
  get portName() { return port ? port.name : ""; },
  hold: false,                                  // an install runs: the port comes and goes on purpose

  // the Web MIDI access (asks for it once): the update panel's Updater shares it
  midi,

  // find the FM-1 (an r10.groove first, else any fm1-base firmware) -> { name, version }
  connect() {
    if (busy) return busy;
    busy = (async () => {
      const a = await midi();
      if (this.connected) return { name: port.firmware, version: versionOf(port.firmware) };
      detach();
      const found = (await askAll(a)).filter((f) => !IS_BLUETOOTH(f.name));
      const best = found.find((f) => /^r10\.groove\b/i.test(f.firmware)) || found[0];
      if (!best) throw fail("notfound", "No FM-1 answered. Check that it is switched on and plugged in by USB.");
      attach(best);
      return { name: best.firmware, version: versionOf(best.firmware) };
    })().finally(() => { busy = null; });
    return busy;
  },

  // whether a permission was given before (so the page may connect without a click)
  async granted() {
    try { return (await navigator.permissions.query({ name: "midi", sysex: true })).state === "granted"; }
    catch (_) { return false; }
  },

  // any MIDI port pairs at all (for "plug it in" against "it does not answer")
  ports() { return access ? pairs(access).map((p) => p.name) : []; },

  forget() { detach(); },

  send(bytes) {
    if (!this.connected) throw fail("notconnected", "The FM-1 is not linked. Press LINK.");
    port.output.send(bytes instanceof Uint8Array ? bytes : Uint8Array.from(bytes));
  },
  onSysex(cb) { sysexCbs.add(cb); return () => sysexCbs.delete(cb); },
  onChange(cb) { changeCbs.add(cb); return () => changeCbs.delete(cb); },
};
