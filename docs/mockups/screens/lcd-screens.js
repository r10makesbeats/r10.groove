/* r10.groove mock: three existing screens (the playing screen, the mixer, the envelope page) drawn as today and
 * with a polished finish, and three motion demos on today's screens. Same layout: nothing moves place. */
(function () {
  'use strict';
  var L = window.R10LCD;
  if (!L) return;
  var C = L.C, TH = L.TH, sn = L.sn, clamp = L.clamp, t60 = L.t60, pad2 = L.pad2;

  var NAMES = ['KICK', 'SNARE', 'CLAP', 'C HAT', 'O HAT', 'LO TOM', 'MD TOM', 'HI TOM', 'RIM', 'COWBEL', 'SHAKER'];
  var PADX = [14, 32, 50, 72, 90, 112, 130, 148, 170, 188, 210];
  var KICKV = [120, 0, 0, 70, 0, 0, 96, 0, 0, 0, 110, 60, 0, 0, 0, 0];
  var SNAREV = [0, 0, 0, 0, 112, 0, 0, 0, 0, 0, 0, 0, 118, 0, 0, 0];
  var HATV = [80, 0, 70, 0, 84, 0, 70, 60, 80, 0, 70, 0, 84, 0, 76, 50];
  var KITV = [120, 0, 70, 70, 112, 0, 96, 60, 80, 0, 110, 60, 118, 0, 76, 50];
  var KIT_TRIGS = [1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0];
  var BASS_PAT = [{ n: 28, v: 112, l: 2 }, null, null, { n: 28, v: 80, l: 1 }, null, null, { n: 35, v: 100, l: 2 }, null,
                  { n: 31, v: 108, l: 3 }, null, null, { n: 33, v: 90, l: 1 }, null, null, { n: 38, v: 96, l: 2 }, null];
  var KEY_PAT = [{ n: 60, v: 90, l: 6 }, null, null, null, null, null, null, { n: 63, v: 84, l: 5 },
                 null, null, null, null, null, null, null, null];
  var TRK = [C.GLOW, C.V2, C.V3, C.V4];                 /* the track colours: the four voice colours, in order */
  var MIX = { vol: [90, 108, 60, 80, 96, 84, 84, 100], pan: [128, 128, 128, 128, 128, 128, 128, 128],
              mute: [0, 0, 0, 1, 1, 1, 1, 0], solo: [0, 0, 0, 0, 0, 0, 0, 0], sel: 1,
              eng: ['KIT', 'BAS', 'KEY', 'VA', 'FM2', 'STR', 'BRS', 'MID'] };
  var FENV = [0, 60, 10, 30, 0, 40], AENV = [0, 62, 100, 52, 0, 40];   /* A D S R and the two curves, raw */
  var FSEC = { a: 0.001, d: 0.3, r: 0.1 }, ASEC = { a: 0.001, d: 0.235, r: 0.147 };

  function Kit(bpm) {
    this.kick = new L.Sim(L.drums(KICKV), bpm); this.snare = new L.Sim(L.drums(SNAREV), bpm); this.hat = new L.Sim(L.drums(HATV), bpm);
  }
  Kit.prototype.hits = function (t) {                   /* which of the 11 sounds is sounding now */
    var h = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
    h[0] = this.kick.voices(t, 0.09).length ? 1 : 0;
    h[1] = this.snare.voices(t, 0.09).length ? 1 : 0;
    h[3] = this.hat.voices(t, 0.09).length ? 1 : 0;
    return h;
  };

  /* the level a track is putting out now, from its notes */
  function lvl(vs, T, Tr) {
    var m = 0, i, a;
    for (i = 0; i < vs.length; i++) {
      a = vs[i].v * t60(vs[i].age, T);
      if (vs[i].age > vs[i].gate) a *= t60(vs[i].age - vs[i].gate, Tr);
      if (a > m) m = a;
    }
    return m;
  }
  function Mixer(bpm) {
    this.kit = new L.Sim(L.drums(KITV), bpm); this.bas = new L.Sim(BASS_PAT, bpm); this.key = new L.Sim(KEY_PAT, bpm);
  }
  Mixer.prototype.levels = function (t) {
    return [lvl(this.kit.voices(t, 1), 0.3, 0.3) * MIX.vol[0] / 127, lvl(this.bas.voices(t, 3), 1.5, 0.15) * MIX.vol[1] / 127,
            lvl(this.key.voices(t, 4), 2.5, 0.4) * MIX.vol[2] / 127, 0, 0, 0, 0, 0];
  };

  /* level meters with a real ballistic: up at once, down at a steady rate, a peak tick that holds, then falls */
  function Meters(n) {
    var i;
    this.d = []; this.p = []; this.pt = []; this.t = 0;
    for (i = 0; i < n; i++) { this.d.push(-60); this.p.push(-60); this.pt.push(0); }
  }
  Meters.prototype.run = function (t, lev, rel, hold) {
    var dt = clamp(t - this.t, 0, 0.25), i, db;
    this.t = t;
    for (i = 0; i < this.d.length; i++) {
      db = lev[i] > 0.001 ? Math.max(-60, 20 * Math.log(lev[i]) / Math.LN10) : -60;
      this.d[i] = db > this.d[i] ? db : Math.max(db, this.d[i] - rel * dt);
      if (this.d[i] >= this.p[i]) { this.p[i] = this.d[i]; this.pt[i] = t; }
      else if (t - this.pt[i] > hold) this.p[i] = Math.max(this.d[i], this.p[i] - rel * 2 * dt);
    }
  };
  function meterCol(g, x, y, w, h, M, i) {              /* -48 .. 0 dB over h */
    var bar = sn(clamp((M.d[i] + 48) / 48, 0, 1) * h), pk = sn(clamp((M.p[i] + 48) / 48, 0, 1) * h);
    g.R(x, y, w, h, C.BLACK);
    g.R(x, y + h - bar, w, bar, C.GLOW);
    if (pk >= 2) g.R(x, y + h - pk, w, 2, M.p[i] > -1.5 ? C.HOT : C.TEXT);
  }

  /* ------------------------------------------------- the envelope graphs --- */
  function bend(x, k) { return x / (x + k * (1 - x) + 1e-9); }
  function envShape(e) {                                /* the steady axis: A, D, R 2..54 px by their raw values, S 28 px */
    return { wa: 2 + Math.floor(e[0] * 26 / 127) * 2, wd: 2 + Math.floor(e[1] * 26 / 127) * 2, ws: 28,
             wr: 2 + Math.floor(e[3] * 26 / 127) * 2, s: e[2] * 0.01, ka: Math.pow(2, e[4] * 0.05), kd: Math.pow(2, e[5] * 0.05) };
  }
  function envV(sh, i) {
    var u;
    if (i <= sh.wa) { u = i / sh.wa; return 1 - bend(1 - u, sh.ka); }
    if (i <= sh.wa + sh.wd) { u = (i - sh.wa) / sh.wd; return sh.s + (1 - sh.s) * bend(1 - u, sh.kd); }
    if (i <= sh.wa + sh.wd + sh.ws) return sh.s;
    u = (i - sh.wa - sh.wd - sh.ws) / sh.wr;
    return sh.s * bend(1 - u, sh.kd);
  }
  function envLive(e, sec, vo) {                        /* where the newest note's envelope is now */
    var sh = envShape(e), age, rel, u;
    function at(ag) {
      if (ag < sec.a) return 1 - bend(1 - ag / sec.a, sh.ka);
      if (ag < sec.a + sec.d) return sh.s + (1 - sh.s) * bend(1 - (ag - sec.a) / sec.d, sh.kd);
      return sh.s;
    }
    if (!vo) return null;
    age = vo.age;
    if (age <= vo.gate) {
      if (age < sec.a) return { stage: 1, t: age / sec.a, lvl: at(age) };
      if (age < sec.a + sec.d) return { stage: 2, t: (age - sec.a) / sec.d, lvl: at(age) };
      return { stage: 3, t: 0, lvl: sh.s };
    }
    rel = age - vo.gate;
    if (rel > sec.r) return null;
    u = rel / sec.r;
    return { stage: 4, t: u, lvl: at(vo.gate) * bend(1 - u, sh.kd) };
  }
  /* sty: { on, off: the curve's colours, dot: the live dot, fill: under the curve on the knobs (or 0) } */
  function envGraph(g, x, y, w, h, e, on, live, label, sty) {
    var sh = envShape(e), x0 = x + 2, top = y + 4, span = h - 8, bot = top + span, i, py = bot, yy, sy, dx, dy;
    var c = on ? sty.on : sty.off;
    g.R(x, bot + 2, w, 2, C.CAP);
    g.text(x + w - g.tw('XS', label) - 2, y, 'XS', label, on ? C.MUTED : C.DIM);
    for (i = 0; i <= sh.wa + sh.wd + sh.ws + sh.wr; i += 2) {
      yy = bot - Math.floor(envV(sh, i) * span + 0.5);
      if (on && sty.fill) g.R(x0 + i, yy & ~1, 2, bot + 2 - (yy & ~1), sty.fill);
      g.vrun(x0 + i, i ? py : yy, yy, c);
      py = yy;
    }
    if (on) {                                           /* the handles the knobs move */
      sy = (bot - Math.floor(sh.s * span + 0.5)) & ~1;
      g.R((x0 + sh.wa - 1) & ~1, top - 2, 4, 4, C.TEXT);
      g.R((x0 + sh.wa + sh.wd - 1) & ~1, sy - 1, 4, 4, C.TEXT);
      g.R((x0 + sh.wa + sh.wd + sh.ws - 1) & ~1, sy - 1, 4, 4, C.TEXT);
      g.R((x0 + sh.wa + sh.wd + sh.ws + sh.wr - 1) & ~1, bot - 1, 4, 4, C.TEXT);
    }
    if (live && live.stage) {
      dx = live.stage === 1 ? live.t * sh.wa : live.stage === 2 ? sh.wa + live.t * sh.wd
         : live.stage === 3 ? sh.wa + sh.wd + sh.ws / 2 : sh.wa + sh.wd + sh.ws + live.t * sh.wr;
      dy = bot - live.lvl * span;
      g.R((x0 + dx - 3) & ~1, (dy - 3) & ~1, 6, 6, sty.dot);
    }
  }
  var STY_NOW = { on: C.GLOW, off: C.DIM, dot: C.V2, fill: 0 };

  /* --------------------------------------------------- the pages as today --- */
  function pageKit(g, m) {
    var s, x, y, t, hit, sel;
    L.title(g, 'KIT', 'DRUM 1-4', 0, 5);
    for (s = 0; s < 11; s++) {
      x = PADX[s]; sel = s === m.sel; hit = m.hits[s]; t = String(s + 1);
      if (hit || sel) {
        g.R(x, 48, 16, 26, hit ? C.TEXT : C.GLOW);
        if (hit && sel) g.O(x, 48, 16, 26, C.GLOW);
        g.textC(x, 16, 55, 'XS', t, C.BLACK);
      } else {
        g.O(x, 48, 16, 26, m.trigs[s] ? C.V2 : C.CAP);
        g.textC(x, 16, 55, 'XS', t, C.TEXT);
      }
    }
    for (s = 0; s < 11; s++) {
      x = 10 + (s & 3) * 56; y = 82 + (s >> 2) * 14;
      x = g.text(x, y, 'XS', String(s + 1), C.MUTED);
      g.text(x + 6, y, 'XS', NAMES[s], s === m.sel ? C.GLOW : C.TEXT);
    }
  }
  function pageEnv(g, liveF, liveA) {
    L.title(g, 'ENV', 'AMP ENV', 4, 6);
    envGraph(g, 10, 44, 220, 42, FENV, false, liveF, 'FILTER', STY_NOW);
    envGraph(g, 10, 88, 220, 42, AENV, true, liveA, 'AMP', STY_NOW);
  }
  function pageGlo(g, m, hits, M) {                     /* M: meters in place of the sounding lamps (or null: as today) */
    var i, sx, h, sel, out, px, t;
    L.title(g, 'GLO', 'MIX', 0, 15);
    for (i = 0; i < 8; i++) {
      sx = 8 + i * 28; h = Math.floor(m.vol[i] * 40 / 127) & ~1; sel = i === m.sel; out = !!m.mute[i]; t = String(i + 1);
      g.text(sx + 2, 46, 'XS', t, sel ? C.GLOW : out ? C.DIM : C.TEXT);
      if (!M) {
        g.R(sx + 12, 46, 10, 10, C.BLACK);
        g.R(sx + 14, 48, 6, 6, hits[i] ? C.LAMPON : C.LAMPOFF);
      }
      g.text(sx + 2, 60, 'XS', m.eng[i], out ? C.DIM : C.MUTED);
      g.O(sx + 4, 74, 16, 44, sel ? C.GLOW : C.CAP);
      g.R(sx + 6, 116 - h, 12, h, out ? C.DIM : sel ? C.GLOW : C.V2);
      px = sx + 2 + (Math.floor(m.pan[i] * 16 / 256) & ~1);
      g.R(sx + 2, 124, 20, 2, C.BEVHI);
      g.R(px, 122, 4, 6, C.TEXT);
      if (M && m.eng[i] !== 'MID') meterCol(g, sx + 22, 74, 4, 44, M, i);
    }
  }

  /* ---------------------------------------------------- the polished finish --- */
  function headP(g, h) {
    var t = String(h.track), k = h.track >= 10 ? 26 : 16, x, c, s;
    g.menu(0, 0, 240, 22, 3);
    g.R(0, 22, 240, 2, h.pc);                           /* the rule under the header takes the page's colour */
    g.R(4, 4, k, 16, h.tc);                             /* the track's chip takes the track's colour */
    g.textC(4, k, 4, 'B', t, C.BLACK);
    x = g.text(8 + k, 6, 'XS', h.engine, C.TEXT);
    if (h.preset) g.text(x + 6, 6, 'XS', h.preset, C.MUTED);
    g.text(122, 6, 'XS', h.pattern, C.TEXT);
    g.text(164, 6, 'XS', String(h.bpm), C.TEXT);
    g.R(184, 4, 26, 16, C.BLACK);
    for (k = 0; k < 3; k++) g.R(188 + k * 2, 6 + k * 2, 2, 12 - k * 4, h.playing ? C.GLOW : C.LAMPOFF);
    c = h.rec ? C.LAMPON : C.LAMPOFF;
    g.R(200, 8, 4, 2, c); g.R(198, 10, 8, 4, c); g.R(200, 14, 4, 2, c);
    s = h.cpu + '%';
    g.text(236 - g.tw('XS', s), 6, 'XS', s, C.MUTED);   /* CPU is context: quieter until it warns */
  }
  function titleP(g, t, sub, bank, nb, pc) {            /* the page's name on a chip of its colour */
    var w = g.tw('XS', t) + 8, i;
    g.R(8, 32, w, 12, pc);
    g.text(12, 32, 'XS', t, C.BLACK);
    if (sub) g.text(8 + w + 6, 32, 'XS', sub, C.TEXT);
    for (i = 0; i < nb && nb > 1; i++) g.R(230 - (nb - i) * 6, 36, 4, 4, i === bank ? pc : C.CAP);
  }
  function knobsP(g, k) {                               /* the number big, its unit small beside it */
    var i, x, b, lit, m, xx;
    g.menu(0, 192, 240, 48, 3);
    g.R(0, 192, 240, 2, k.pc);
    for (i = 0; i < 4; i++) {
      x = i * 60;
      if (i) g.R(x, 196, 2, 40, C.BEVHI);
      g.text(x + 6, 197, 'XS', k.label[i], C.MUTED);
      m = /^([+\-]?[0-9.]+)([A-Za-z%]+)$/.exec(k.value[i]);
      if (m) {
        xx = g.text(x + 6, 211, 'B', m[1], C.TEXT);
        g.text(xx + 2, 213, 'XS', m[2], C.MUTED);
      } else {
        g.text(x + 6, 211, 'B', k.value[i], C.TEXT);
      }
      if (k.unit[i] >= 0) {
        lit = Math.max(1, Math.round(k.unit[i] * 12));
        for (b = 0; b < 12; b++) g.R(x + 6 + b * 4, 230, 2, 4, b < lit ? k.pc : C.CAP);
      }
    }
  }
  /* the step strip, same 14 px pitch: a trig's height is its velocity, a lock is a dot under it, the playhead is a
   * glow block in its own lane above the steps, and the step it is on turns white */
  function stepsP(g, s) {
    var i, x, sx, on, ph, h, r;
    g.body(0, 144, 240, 48, 0);
    g.box(4, 146, 232, 42);
    x = g.text(10, 148, 'XS', 'STEP', C.MUTED);
    x = g.text(x + 6, 148, 'XS', s.sel >= 0 ? pad2(s.sel + 1) : '--', s.sel >= 0 ? C.TEXT : C.DIM);
    if (s.lane) g.text(x + 12, 148, 'XS', s.lane, C.TEXT);
    L.runner(g, s.runner !== undefined ? s.runner : s.step, 158, 4);
    for (i = 0; i < 16; i++) {
      sx = 8 + i * 14; on = s.vel[i] > 0; ph = i === s.step;
      g.R(sx, 164, 12, 18, C.BLACK);
      if (on) {
        h = 4 + sn(s.vel[i] / 127 * 14);
        g.R(sx, 182 - h, 12, h, ph ? C.TEXT : C.V2);
        if (s.maybe && s.maybe[i]) g.checker(sx, 182 - h, 12, h, C.BLACK);
        if (s.ratch && s.ratch[i] > 1)
          for (r = 1; r < s.ratch[i]; r++) g.R(sx, 182 - sn(h * r / s.ratch[i]), 12, 2, C.BLACK);
      } else {
        g.R(sx, 180, 12, 2, (i & 3) === 0 ? C.MUTED : C.CAP);     /* an empty step: its floor, the beats brighter */
        if (ph) g.O(sx, 164, 12, 18, C.GLOW);
      }
      if (s.lock && s.lock[i]) g.R(sx + 4, 184, 4, 2, C.V3);
    }
  }
  function pageKitP(g, m, pc) {
    var s, x, y, t, hit, sel, lit;
    titleP(g, 'KIT', 'DRUM 1-4', 0, 5, pc);
    for (s = 0; s < 11; s++) {
      x = PADX[s]; sel = s === m.sel; hit = m.hits[s]; t = String(s + 1); lit = hit || sel;
      if (lit) {
        g.R(x, 48, 16, 26, hit ? C.TEXT : pc);
        if (hit && sel) g.O(x, 48, 16, 26, pc);
      } else {                                            /* a pad at rest: a small bevelled key */
        g.R(x, 48, 16, 26, C.BEVHI);
        g.R(x, 48, 16, 2, C.CAP); g.R(x, 48, 2, 26, C.CAP);
        g.R(x, 72, 16, 2, C.BLACK); g.R(x + 14, 48, 2, 26, C.BLACK);
      }
      g.textC(x, 16, 52, 'XS', t, lit ? C.BLACK : C.TEXT);
      if (m.trigs[s]) g.R(x + 4, 66, 8, 2, lit ? C.BLACK : C.V2);   /* it has trigs on this page */
    }
    for (s = 0; s < 11; s++) {                            /* numbers right-aligned, so the names line up */
      x = 10 + (s & 3) * 56; y = 82 + (s >> 2) * 14;
      g.textR(x + 12, y, 'XS', String(s + 1), C.MUTED);
      g.text(x + 18, y, 'XS', NAMES[s], s === m.sel ? pc : C.TEXT);
    }
  }
  function pageGloP(g, m, M, pc) {
    var i, sx, h, sel, out, px, t, tc;
    titleP(g, 'GLO', 'MIX', 0, 15, pc);
    for (i = 0; i < 8; i++) {
      sx = 8 + i * 28; h = Math.floor(m.vol[i] * 40 / 127) & ~1; sel = i === m.sel; out = !!m.mute[i]; t = String(i + 1);
      tc = TRK[i & 3];
      if (m.solo[i]) { g.R(sx + 2, 46, 12, 12, C.LAMPON); g.textC(sx + 2, 12, 46, 'XS', t, C.BLACK); }
      else if (out) { g.O(sx + 2, 46, 12, 12, C.CAP); g.textC(sx + 2, 12, 46, 'XS', t, C.DIM); }   /* muted: a hollow chip */
      else { g.R(sx + 2, 46, 12, 12, tc); g.textC(sx + 2, 12, 46, 'XS', t, C.BLACK); }
      g.text(sx + 2, 60, 'XS', m.eng[i], sel ? C.TEXT : out ? C.DIM : C.MUTED);
      g.R(sx + 2, 74, 14, 44, C.BLACK);                   /* the fader in a well, filled in the track's colour */
      g.O(sx + 2, 74, 14, 44, sel ? C.TEXT : C.CAP);
      g.R(sx + 4, 116 - h, 10, h, out ? C.DIM : tc);
      if (m.eng[i] !== 'MID') meterCol(g, sx + 18, 74, 6, 44, M, i);   /* its level beside it */
      px = sx + 2 + (Math.floor(m.pan[i] * 16 / 256) & ~1);
      g.R(sx + 2, 124, 8, 2, C.CAP);                      /* pan: the rail's gap is the centre */
      g.R(sx + 14, 124, 8, 2, C.CAP);
      g.R(px, 122, 4, 6, C.TEXT);
    }
  }
  function pageEnvP(g, liveF, liveA, pc, fill) {
    var sty = { on: pc, off: C.DIM, dot: C.GLOW, fill: fill };
    titleP(g, 'ENV', 'AMP ENV', 4, 6, pc);
    envGraph(g, 10, 44, 220, 42, FENV, false, liveF, 'FILTER', sty);
    envGraph(g, 10, 88, 220, 42, AENV, true, liveA, 'AMP', sty);
  }

  var KIT_KNOBS = { label: ['TUNE', 'DECAY', 'PITCH', 'PTIME'], value: ['48', '525ms', '+22', '20ms'], unit: [0.25, 0.62, 0.37, 0.43] };
  var MIX_KNOBS = { label: ['VOL', 'PAN', 'SEND A', 'SEND B'], value: ['85', 'C', '0', '0'], unit: [0.85, 0.5, 0, 0] };
  var ENV_KNOBS = { label: ['ATK', 'DEC', 'SUS', 'REL'], value: ['1ms', '235ms', '100%', '147ms'], unit: [0.02, 0.49, 1, 0.41] };
  function withPc(k, pc) { return { label: k.label, value: k.value, unit: k.unit, pc: pc }; }
  var LOCKS = [0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0];

  /* ====================================================== B · PROPOSED === */
  L.add('p-play', function () {
    var kit = new Kit(120), pc = C.GLOW;
    return L.std({
      headFn: headP, stepsFn: stepsP, knobsFn: knobsP,
      head: function () { return { track: 1, engine: 'KIT', pattern: 'P01', bpm: 120, playing: 1, cpu: 0, pc: pc, tc: TRK[0] }; },
      steps: function (t) { return { step: kit.kick.step(t), sel: 0, lane: 'KICK', vel: KICKV, lock: LOCKS }; },
      knobs: function () { return withPc(KIT_KNOBS, pc); },
      main: function (g, t) {
        L.mainFrame(g);
        pageKitP(g, { sel: 0, hits: kit.hits(t), trigs: KIT_TRIGS }, pc);
      }
    });
  });

  L.add('p-mix', function () {
    var mix = new Mixer(120), M = new Meters(8), pc = C.LEMON;
    return L.std({
      headFn: headP, stepsFn: stepsP, knobsFn: knobsP,
      head: function () { return { track: 2, engine: 'BASS', pattern: 'P01', bpm: 120, playing: 1, cpu: 0, pc: pc, tc: TRK[1] }; },
      steps: function (t) { return { step: mix.bas.step(t), sel: 0, lane: '', vel: mix.bas.vel() }; },
      knobs: function () { return withPc(MIX_KNOBS, pc); },
      main: function (g, t) {
        M.run(t, mix.levels(t), 20, 0.6);
        L.mainFrame(g);
        pageGloP(g, MIX, M, pc);
      }
    });
  });

  L.add('p-env', function () {
    var bas = new L.Sim(BASS_PAT, 120), pc = C.V2, fill = L.pk(L.mixc(TH.V2, TH.MENU, 0.72));
    return L.std({
      headFn: headP, stepsFn: stepsP, knobsFn: knobsP,
      head: function () { return { track: 2, engine: 'BASS', pattern: 'P01', bpm: 120, playing: 1, cpu: 0, pc: pc, tc: TRK[1] }; },
      steps: function (t) { return { step: bas.step(t), sel: 0, lane: '', vel: bas.vel() }; },
      knobs: function () { return withPc(ENV_KNOBS, pc); },
      main: function (g, t) {
        var vo = bas.voices(t, 3)[0];
        L.mainFrame(g);
        pageEnvP(g, envLive(FENV, FSEC, vo), envLive(AENV, ASEC, vo), pc, fill);
      }
    });
  });

  /* ========================================================= C · MOTION === */
  /* 1. the playhead glides: a glow block in the free 2 px row above the steps, pushed alone (228 x 2 px) at 30 a
   * second; the steps themselves are pushed only when the step changes, as today */
  L.add('m-glide', function () {
    var kit = new Kit(90);
    function data(t, v) {
      return { step: kit.kick.step(t), sel: 0, lane: 'KICK', vel: KICKV, runner: v.glide === false ? undefined : kit.kick.pos(t) };
    }
    return L.std({
      head: function () { return { track: 1, engine: 'KIT', pattern: 'P01', bpm: 90, playing: 1, cpu: 23 }; },
      steps: data,
      stepsKey: function (t, v) { return kit.kick.step(t) + (v.glide === false ? 'j' : 'g'); },
      knobs: function () { return KIT_KNOBS; },
      main: function (g, t) {
        L.mainFrame(g);
        pageKit(g, { sel: 0, hits: kit.hits(t), trigs: KIT_TRIGS });
      },
      extra: [{ x: 6, y: 160, w: 228, h: 2, ms: 30, draw: function (g, t, v) { L.steps(g, data(t, v)); } }]
    });
  });

  /* 2. meters on the mixer: one 4 x 44 px column a track, each pushed alone at 30 a second */
  L.add('m-meters', function () {
    var mix = new Mixer(90), M = new Meters(8), cols = [], i;
    function run(t, v) { M.run(t, mix.levels(t), clamp(v.release || 20, 2, 80), clamp(v.hold === undefined ? 600 : v.hold, 0, 3000) / 1000); }
    function col(n) {
      return { x: 8 + n * 28 + 22, y: 74, w: 4, h: 44, ms: 30, draw: function (g, t, v) { run(t, v); meterCol(g, 8 + n * 28 + 22, 74, 4, 44, M, n); } };
    }
    for (i = 0; i < 7; i++) cols.push(col(i));
    return L.std({
      head: function () { return { track: 2, engine: 'BASS', pattern: 'P01', bpm: 90, playing: 1, cpu: 31 }; },
      steps: function (t) { return { step: mix.bas.step(t), sel: 0, lane: '', vel: mix.bas.vel() }; },
      knobs: function () { return MIX_KNOBS; },
      main: function (g, t, v) {
        run(t, v);
        L.mainFrame(g);
        pageGlo(g, MIX, null, M);
      },
      extra: cols
    });
  });

  /* 3. a page change: the main box is pushed as 2 to 3 strips top to bottom, one a frame (40 ms), instead of one
   * 240 x 120 block; the knob cells change at once. The pages change by themselves here only to show it. */
  L.add('m-wipe', function () {
    var kit = new Kit(90), mix = new Mixer(90);
    var CELLS = [KIT_KNOBS, ENV_KNOBS, MIX_KNOBS];
    function every(v) { return clamp(v.every || 2.5, 1, 10); }
    function page(g, n, t) {
      var vo;
      L.mainFrame(g);
      if (n === 0) pageKit(g, { sel: 0, hits: kit.hits(t), trigs: KIT_TRIGS });
      else if (n === 1) { vo = kit.kick.voices(t, 3)[0]; pageEnv(g, envLive(FENV, FSEC, vo), envLive(AENV, ASEC, vo)); }
      else pageGlo(g, MIX, mix.levels(t).map(function (x) { return x > 0.05; }), null);
    }
    return L.std({
      mainMs: 40,
      head: function () { return { track: 1, engine: 'KIT', pattern: 'P01', bpm: 90, playing: 1, cpu: 23 }; },
      steps: function (t) { return { step: kit.kick.step(t), sel: 0, lane: 'KICK', vel: KICKV }; },
      knobs: function (t, v) { return CELLS[Math.floor(t / every(v)) % 3]; },
      main: function (g, t, v) {
        var ev = every(v), idx = Math.floor(t / ev), cur = idx % 3, prev = (idx + 2) % 3, frames = clamp(Math.round(v.frames || 3), 1, 4);
        var fr = idx === 0 ? frames : Math.min(frames, 1 + Math.floor((t - idx * ev) / 0.04)), k;
        if (fr < frames) {
          page(g, prev, t);
          k = g.clipIn(0, 24, 240, Math.round(120 * fr / frames));
          page(g, cur, t);
          g.restore(k);
        } else {
          page(g, cur, t);
        }
      }
    });
  });
})();
