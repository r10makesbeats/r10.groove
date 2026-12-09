// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The export's renderer (tools/render.c in WebAssembly: tools/render_wasm.c, tools/build_wasm.sh) driven a pass at a
// time. The desktop tool forks every pass from one machine set up once; here the whole linear memory is copied after
// setup (up to the heap's top) and put back before each pass, the rest zeroed as a fresh process's would be: every
// pass starts from the same bits, so the stems line up with the mix sample for sample, as on the desktop. No DOM and
// no Worker here: render_worker.js runs it in the browser, tests/web/projects/ in Node.
//   const r = await openRenderer(createRenderer);       // createRenderer: render.js's default export
//   const info = r.setup(bytes, { loops, rate, master, source, patterns });   // patterns: [1, 3] (default: all)
//                                // -> { pats: [{ i, num, steps, loop, cycle }], bpm, readme }
//   const m = r.master(i);       // { files: [{ name, data }], plan: [{ kind, track, lane, name }], clipped }
//   const f = r.pass(i, plan[k]); // { name, data, clipped }

const OUT = "/x";
const IN = "/in.r10g";
const MASTER = 0;

export async function openRenderer(createRenderer, opts = {}) {
  const lines = [];
  const M = await createRenderer({
    print: (s) => lines.push(String(s)),
    printErr: (s) => lines.push(String(s)),
    ...opts,
  });
  const mem = () => new Uint8Array(M.wasmMemory.buffer);
  const snap = () => mem().slice(0, M._rw_brk());
  const pristine = snap();
  let ready = null;              // the memory right after setup
  let broken = false;

  function put(s) {              // the memory back to s, everything above it zero (as fresh memory)
    const m = mem();
    m.set(s);
    m.fill(0, s.length);
  }
  function call(name, types, args) {
    if (broken) throw new Error("renderer: needs a restart");
    try {
      return M.ccall(name, types[0], types.slice(1), args);
    } catch (e) {
      broken = true;             // (die() is exit(): the instance is spent; the worker opens a new one)
      const msg = lines.filter((l) => l.startsWith("r10.groove_render:")).pop();
      throw new Error(msg || String(e && e.message || e));
    }
  }
  function take(path) {          // a file out of the in-memory file system (removed: memory back)
    const data = M.FS.readFile(path);
    M.FS.unlink(path);
    return data;
  }
  function clips() {             // run_pass's "N samples past full scale" lines since the last call
    let n = 0;
    for (const l of lines.splice(0)) {
      const k = /: (\d+) samples past full scale/.exec(l);
      if (k) n += Number(k[1]);
    }
    return n;
  }
  const pdirOf = (num) => `${OUT}/P${String(num).padStart(2, "0")}`;
  let pats = [];

  return {
    get broken() { return broken; },
    setup(bytes, { loops = 4, rate = 44100, master = false, source = "", patterns = null } = {}) {
      let lo = patterns ? 0 : 0xFFFFFFFF, hi = lo;
      for (const n of patterns || []) {
        if (n >= 1 && n <= 32) lo |= 1 << (n - 1);
        else if (n >= 33 && n <= 64) hi |= 1 << (n - 33);
      }
      put(pristine);
      try { M.FS.unlink(IN); } catch { /* (none yet) */ }
      M.FS.writeFile(IN, bytes);
      const np = call("rw_setup", ["number", "string", "string", "number", "number", "number", "string", "number",
        "number"], [IN, OUT, loops, rate, master ? 1 : 0, source, lo >>> 0, hi >>> 0]);
      M.FS.unlink(IN);
      if (np === -2) throw new Error("another firmware version's project");
      if (np < 0) throw new Error("not an r10.groove project");
      pats = [];
      for (let i = 0; i < np; i++) {
        const q = (w) => call("rw_pat", ["number", "number", "number"], [i, w]);
        pats.push({ i, num: q(0), steps: q(1), loop: q(2), cycle: q(3) });
      }
      const bpm = call("rw_bpm", ["number"], []);
      const readme = take(`${OUT}/README.txt`);
      lines.length = 0;
      ready = snap();
      return { pats, bpm, readme };
    },
    // pattern i's master pass: master.wav and pattern.mid, and the stems' passes it calls for
    master(i) {
      if (!ready) throw new Error("renderer: setup first");
      const p = pats[i], pdir = pdirOf(p.num), rel = pdir.slice(OUT.length + 1);
      put(ready);
      call("rw_run", [null, "number", "number", "number", "number", "string", "string"],
        [i, MASTER, 0, 0, `${pdir}/master.wav`, pdir]);
      const files = [
        { name: `${rel}/master.wav`, data: take(`${pdir}/master.wav`) },
        { name: `${rel}/pattern.mid`, data: take(`${pdir}/pattern.mid`) },
      ];
      const clipped = clips();
      put(ready);                // (the plan from the set-up machine, as the desktop's parent makes it)
      const n = call("rw_plan", ["number", "number", "string"], [i, pdir]);
      if (n < 0) throw new Error("the master pass left no notes list");
      const plan = [];
      for (let k = 0; k < n; k++) {
        const q = (w) => call("rw_plan_pass", ["number", "number", "number"], [k, w]);
        const path = M.UTF8ToString(call("rw_plan_path", ["number", "number"], [k]));
        plan.push({ kind: q(0), track: q(1), lane: q(2), name: path.slice(OUT.length + 1) });
      }
      return { files, plan, clipped };
    },
    // one stem's pass (an entry of master()'s plan)
    pass(i, ps) {
      if (!ready) throw new Error("renderer: setup first");
      const path = `${OUT}/${ps.name}`;
      put(ready);
      call("rw_run", [null, "number", "number", "number", "number", "string", "string"],
        [i, ps.kind, ps.track, ps.lane, path, path.slice(0, path.lastIndexOf("/"))]);
      return { name: ps.name, data: take(path), clipped: clips() };
    },
  };
}
