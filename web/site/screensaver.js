// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// The page's ground: a banded sky, drifting stars, spinning low-poly crystals, a pixel groovebox chasing 16 steps at
// 90 BPM and a neon grid floor rushing in. One canvas at half resolution (the 2 px grid), 30 fps at most, nothing
// drawn while the tab is hidden; motion off (the MOTION pad, or prefers-reduced-motion) = one still frame.

const STEP = 60 / 90 / 4;
const SKY = ["#080808", "#0a0a1c", "#100c28", "#180e34", "#22103c", "#2c1444", "#36184a"];
const FLOOR = ["#1a0a2c", "#140822", "#0e0618", "#08040e"];
const CANDY = [["#ffe0a0", "#ffb848", "#e06a2c", "#a02814"], ["#e8c8ff", "#c890f0", "#8040c0", "#3a1060"],
  ["#d8fff4", "#a8f8e8", "#50c0b8", "#2a6a80"], ["#c0e8ff", "#48b8e0", "#2068a8", "#0a2450"], ["#e0ffb8", "#a8e870", "#50a040", "#185020"]];
const PC = ["#ff7331", "#ffe860", "#b5ff3a", "#7bd6ff"];

function rng(seed) { let s = seed >>> 0 || 1; return () => (s = (s * 1664525 + 1013904223) >>> 0) / 4294967296; }

export function startScreensaver(canvas, { motion = true } = {}) {
  const g = canvas.getContext("2d");
  let W = 0, H = 0, stars = [], gems = [], on = motion, last = 0, raf = 0;

  function size() {
    W = Math.ceil(innerWidth / 2); H = Math.ceil(innerHeight / 2);
    canvas.width = W; canvas.height = H;
    const R = rng(7);
    stars = Array.from({ length: Math.round(W * H / 700) }, () => ({ x: R() * W, y: R() * H * 0.62, z: 1 + Math.floor(R() * 3), t: R() * 6 }));
    gems = CANDY.map((c, i) => ({ c, x: (i + 0.5) / CANDY.length, y: 0.18 + R() * 0.34, s: 10 + R() * 10, a: R() * 6, sp: 0.15 + R() * 0.25, dx: (R() - 0.5) * 6, ph: R() * 6 }));
  }
  const R = (x, y, w, h, c) => { g.fillStyle = c; g.fillRect(Math.round(x), Math.round(y), Math.round(w), Math.round(h)); };

  // an octahedron seen from the side: 4 upper + 4 lower facets, flat-shaded by facing
  function gem(cx, cy, r, ang, c) {
    const pts = [0, 1, 2, 3].map((k) => { const a = ang + k * Math.PI / 2; return { x: Math.cos(a) * r, z: Math.sin(a) }; });
    const order = [0, 1, 2, 3].sort((p, q) => (pts[p].z + pts[(p + 1) % 4].z) - (pts[q].z + pts[(q + 1) % 4].z));
    for (const k of order) {
      const p = pts[k], q = pts[(k + 1) % 4], face = (p.z + q.z) / 2;
      if (face < -0.2) continue;
      const shade = face > 0.6 ? 0 : face > 0.15 ? 1 : 2;
      for (const [tip, sh] of [[-r * 1.3, shade], [r * 1.3, Math.min(3, shade + 1)]]) {
        g.fillStyle = c[sh]; g.beginPath();
        g.moveTo(Math.round(cx), Math.round(cy + tip)); g.lineTo(Math.round(cx + p.x), Math.round(cy)); g.lineTo(Math.round(cx + q.x), Math.round(cy));
        g.closePath(); g.fill();
      }
    }
  }

  // a floating pixel groovebox: LCD with a moving wave, four turning knobs, 4x4 pads, a 16-step chase
  function groovebox(t, hz) {
    const bw = Math.round(Math.max(64, Math.min(124, W * 0.16))), bh = Math.round(bw * 0.58), D = Math.max(3, Math.round(bw * 0.05));
    const cx = W * (0.5 + 0.34 * Math.sin(t * 0.06)), cy = H * 0.3 + Math.sin(t * 0.9) * 4;
    const x0 = Math.round(cx - bw / 2), y0 = Math.round(cy - bh / 2);
    const sy = hz + Math.round((H - hz) * 0.3), sw = bw * (0.95 - Math.sin(t * 0.9) * 0.05);
    for (let i = 0; i < 3; i++) R(cx - sw / 2 + i * sw * 0.12, sy + i, sw * (1 - i * 0.24), 1, "rgba(0,0,0,0.5)");
    R(x0 - 1, y0 - 1, bw + 2, bh + D + 2, "#000"); R(x0, y0 + bh, bw, D, "#212929"); R(x0, y0, bw, bh, "#3a4242");
    R(x0, y0, bw, 1, "#7a838b"); R(x0, y0, 1, bh, "#5a636b"); R(x0 + bw - 1, y0, 1, bh, "#212929");
    const lw = Math.round(bw * 0.42), lh = Math.round(bh * 0.3), lx = x0 + 4, ly = y0 + 4;
    R(lx - 1, ly - 1, lw + 2, lh + 2, "#000"); R(lx, ly, lw, lh, "#050805");
    for (let x = 1; x < lw - 1; x++) {
      const v = Math.sin(x * 0.45 + t * 4) * Math.sin(x * 0.11 - t), h = Math.max(1, Math.round(Math.abs(v) * (lh / 2 - 1)));
      R(lx + x, ly + Math.round(lh / 2) - h, 1, h * 2, x % 2 ? "#b5ff3a" : "#6ab02a");
    }
    const ks = Math.max(4, Math.round(bw * 0.07)), ky = ly + lh + 4;
    for (let i = 0; i < 4; i++) {
      const kx = Math.round(lx + i * (lw / 4) + (lw / 4 - ks) / 2);
      R(kx, ky, ks, ks, "#101414"); R(kx + 1, ky + 1, ks - 2, ks - 2, "#c8ccd0");
      const a = t * (0.6 + i * 0.35) + i, r = ks / 2 - 1.5;
      R(kx + ks / 2 - 0.5 + Math.cos(a) * r, ky + ks / 2 - 0.5 + Math.sin(a) * r, 1, 1, "#ff7331");
    }
    const step = Math.floor(t / STEP) % 16;
    const ax = x0 + Math.round(bw * 0.52), aw = x0 + bw - 4 - ax, ah = bh - 14, ps = Math.max(3, Math.floor(Math.min(aw, ah) / 4) - 1);
    const gx = Math.round(ax + (aw - (ps + 1) * 4 + 1) / 2), gy = Math.round(y0 + 4 + (ah - (ps + 1) * 4 + 1) / 2);
    const lit = [step, (step * 5 + 3) % 16, step % 4 === 0 ? 12 : -1];
    for (let i = 0; i < 16; i++) {
      const px = gx + (i % 4) * (ps + 1), py = gy + Math.floor(i / 4) * (ps + 1), hot = lit.includes(i);
      R(px, py, ps, ps, hot ? PC[i >> 2] : "#1c2424"); R(px, py, ps, 1, hot ? "#ffffff" : "#2c3434");
    }
    const sw2 = Math.max(1, Math.floor((bw - 8 - 15) / 16)), ox = x0 + Math.round((bw - (sw2 + 1) * 16 + 1) / 2);
    for (let i = 0; i < 16; i++) R(ox + i * (sw2 + 1), y0 + bh - 6, sw2, 2, i === step ? "#b5ff3a" : i % 4 === 0 ? "#2c3f33" : "#213129");
  }

  function draw(t) {
    const hz = Math.round(H * 0.64);
    SKY.forEach((c, i) => R(0, Math.floor(i * hz / SKY.length), W, Math.ceil(hz / SKY.length) + 1, c));
    for (const s of stars) {
      const x = ((s.x - t * 3 * s.z) % W + W) % W, tw = Math.sin(t * 2 + s.t) > 0.6;
      g.fillStyle = s.z === 3 ? "#ffffff" : s.z === 2 ? "#cfe6ff" : "#6a6aa0";
      g.fillRect(Math.floor(x), Math.floor(s.y), tw && s.z === 3 ? 2 : 1, 1);
    }
    FLOOR.forEach((c, i) => R(0, hz + Math.floor(i * (H - hz) / 4), W, Math.ceil((H - hz) / 4) + 1, c));
    R(0, hz, W, 1, "#ff58d8");
    g.fillStyle = "#6a2a8a";
    for (let i = 0; i < 12; i++) { const f = (i + (t * 0.6) % 1) / 12; g.fillRect(0, hz + Math.round((H - hz) * f * f), W, 1); }
    g.strokeStyle = "#4a1e66"; g.lineWidth = 1;
    for (let k = -14; k <= 14; k++) { g.beginPath(); g.moveTo(W / 2 + k * 4, hz); g.lineTo(W / 2 + k * W / 10, H); g.stroke(); }
    R(0, hz - 3, W, 3, "rgba(255,88,216,0.18)"); R(0, hz - 7, W, 7, "rgba(255,88,216,0.08)");
    for (const m of gems) {
      const x = ((m.x * W + Math.sin(t * 0.2 + m.ph) * W * 0.04 + t * m.dx) % W + W) % W, y = m.y * H + Math.sin(t * m.sp + m.ph) * 8;
      gem(x, y, m.s, m.a + t * m.sp, m.c);
    }
    groovebox(t, hz);
  }

  function frame(now) {
    raf = 0;
    if (!on || document.hidden) return;
    if (now - last > 33) { draw(now / 1000); last = now; }
    raf = requestAnimationFrame(frame);
  }
  const run = () => { if (on && !document.hidden && !raf) raf = requestAnimationFrame(frame); };

  size(); draw(0);
  addEventListener("resize", () => { size(); draw(performance.now() / 1000); });
  document.addEventListener("visibilitychange", run);
  run();
  return {
    get motion() { return on; },
    setMotion(v) { on = !!v; if (on) run(); else if (raf) { cancelAnimationFrame(raf); raf = 0; } },
  };
}
