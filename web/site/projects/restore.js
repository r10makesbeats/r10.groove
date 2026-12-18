// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
import { restoreFrames, XF_RX_MAX, RG_RESTORE, XF_ABORT } from "../remote/frames.js";
import { appFrame, TEXT, RG, pullProject, isProject } from "./dump.js";
import { describeFirmware, cmpVersion } from "../releases.js";

function requireTarget(device, slot) {
  if (!Number.isInteger(slot) || slot < 0 || slot >= 4) throw new Error("Choose a slot from 1 to 4.");
  const fw = describeFirmware({ hello: device.name });
  if (!device.connected || fw.kind !== "groove" || cmpVersion(fw.version, "1.0.0-rc1") < 0)
    throw new Error("Link an FM-1 running r10.groove 1.0.0 or newer to restore a project.");
}

export async function inspectSlot(device, slot) {
  requireTarget(device, slot);
  try { return await pullProject(device, slot, { tries: 1 }); }
  catch (e) {
    if (e.message === `empty slot ${slot + 1}`) return null;
    throw e;
  }
}

const same = (a, b) => a === b || !!(a && b && a.length === b.length && a.every((x, i) => x === b[i]));

function sendOne(device, frame, expected, timeout) {
  return new Promise((resolve, reject) => {
    const done = (error) => { clearTimeout(timer); off(); error ? reject(error) : resolve(); };
    const timer = setTimeout(() => done(new Error("The FM-1 did not answer. Check the cable.")), timeout);
    const off = device.onSysex((msg) => {
      const f = appFrame(msg);
      if (f?.cmd !== TEXT) return;
      const line = String.fromCharCode(...f.body);
      if (!line.startsWith("restore: ")) return;
      done(line === "restore: " + expected ? null : new Error(line === "restore: stop first"
        ? "Stop playback on the FM-1 and try again." : "The FM-1 reported " + line.slice(9) + "."));
    });
    try { device.send(frame); } catch (e) { done(e); }
  });
}

// A user confirmed against the exact bytes in 'previous' (null for an empty slot).
// No blind retries after an ambiguous commit, and no LOAD into the player's unsaved work.
export async function restoreProject(device, slot, bytes, previous, validate, onProgress = () => {}, timeout = 10000) {
  if (!isProject(bytes) || bytes.length < 8 || bytes.length > 44004) throw new Error("Open a valid .r10g file first.");
  await validate(bytes);    // full firmware reader, including every packed pattern and sound set
  const current = await inspectSlot(device, slot);
  if (!same(current, previous)) throw new Error("That slot changed. Check it again before replacing it.");
  if (same(current, bytes)) return;
  const frames = restoreFrames(bytes, slot);
  let committing = false;
  try {
    for (let i = 0; i < frames.length; ++i) {
      requireTarget(device, slot);
      committing = i === frames.length - 1;
      const expected = i === 0 ? `ready ${bytes.length}` : committing ? `done slot ${slot + 1}`
        : `got ${Math.min(i * XF_RX_MAX, bytes.length)}`;
      await sendOne(device, frames[i], expected, timeout);
      onProgress((i + 1) / frames.length * 0.8);
    }
    const back = await pullProject(device, slot, { tries: 1, timeout, onProgress: (n, total) => onProgress(0.8 + 0.2 * n / total) });
    if (!same(back, bytes)) throw new Error("The copy on the FM-1 differs from the source.");
  } catch (e) {
    if (committing) throw new Error(`${e.message} Restore unverified. Read slot ${slot + 1} before trying again.`);
    try { device.send(Uint8Array.of(0xF0, ...RG, RG_RESTORE, XF_ABORT, 0xF7)); } catch (_) { /* unplugged */ }
    throw e;
  }
}
