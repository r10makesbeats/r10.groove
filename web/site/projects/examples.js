// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// Recipes only. A separate, unlinked editor instance builds the file in this browser.
import { loadModel, NV, TV, SV, PID } from "../editor/model.js";
import { V } from "../editor/protocol.js";
import { sounds } from "../editor/sounds.js";

export const examples = [
  { name: "NIGHTBUS", style: "Swing", bpm: 88, swing: 59, kick: [0,3,7,10,14], snare: [4,12], hats: [0,2,4,6,7,8,10,12,14,15],
    bass: [1,0,[[0,36,3],[3,43,1],[7,39,2],[10,34,3],[14,31,2]]],
    lead: [2,0,[[1,[55,58,63],5],[9,[53,56,60],3],[14,[50,55,58],2]]] },
  { name: "RIPPLE", style: "Four on the floor", bpm: 124, swing: 53, kick: [0,4,8,12], snare: [4,12], hats: [2,6,10,13,14,15],
    bass: [1,0,[[0,33,2],[2,45,2],[5,40,1],[6,43,2],[8,33,2],[10,36,2],[11,40,1],[14,31,2]]],
    lead: [4,0,[[3,72,2],[7,69,2],[9,76,2],[13,67,1]]] },
  { name: "EMBER", style: "Half time", bpm: 142, swing: 50, kick: [0,6,11,15], snare: [8], hats: [0,2,4,6,8,10,11,12,14],
    bass: [1,1,[[0,38,5],[6,41,4],[11,36,3],[15,33,1]]],
    lead: [9,1,[[0,69,3],[3,65,2],[6,62,4],[10,60,2],[13,64,3]]] },
];

export async function exampleBytes(x, factory) {
  const m = await loadModel({ factory });
  const put = ({ code }) => { if (code < 0) throw new Error(`Cannot build ${x.name} (${code})`); };
  put(m.set(NV.GLOBAL, 0, 0, 0, -1, x.bpm));
  put(m.set(NV.GLOBAL, 1, 0, 0, -1, x.swing));
  for (const [lane, steps, vel] of [[0,x.kick,114],[1,x.snare,104],[3,x.hats,76]])
    for (const step of steps) put(m.toggle(0, lane, step, vel - (step % 2 ? 19 : step % 4 ? 8 : 0)));
  const acid = x.name === "RIPPLE";
  if (acid) put(m.set(NV.TRACK, TV.ENGINE, 1, 0, -1, 18));
  if (x.name === "EMBER") put(m.set(NV.TRACK, TV.ENGINE, 1, 0, -1, 8));
  for (const [t, patch, notes] of [x.bass, x.lead]) {
    const tr = m.tracks()[t];
    put(m.applySound(t, tr.engine, sounds[tr.name][patch][1]));
    if (t !== 1) put(m.param(t, 0, PID.SEND_B, -1, 28));
    for (const [step, chord, len] of notes) {
      for (const note of [chord].flat()) put(m.addNote(t, step, note));
      put(m.step(t, 0, step, SV.LEN, len));
      put(m.step(t, 0, step, SV.VEL, (t === 1 ? 101 : 79) - (step % 3) * 7));
      if (acid && t === 1) put(m.step(t, 0, step, step === 10 ? SV.SLIDE : SV.ACCENT, [0,6,10,14].includes(step) ? 1 : 0));
    }
  }
  if (x.name === "NIGHTBUS") {
    if (!m.variation()) throw new Error("Cannot copy the example pattern");
    for (const [step, vel] of [[10,54],[13,63],[15,88]]) put(m.toggle(0, 1, step, vel));
    put(m.toggle(0, 4, 14, 68));
    put(m.note(1, 14, 0, 43));
    if (!m.home()) throw new Error("Cannot save the example variation");
    put(m.verb(V.CHAIN, [1,4,0,0,0,1]));
  }
  return m.pack(x.name);
}
