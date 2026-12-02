/* r10.groove mock: the SOUND page's main box as a live picture of the sound, one scene an engine.
 * Every picture is rectangles, runs, ellipses and small polygons (no bitmaps), drawn from the four knob values and
 * from the notes of the pattern that is playing. The header, step strip and knob cells are the device's as today. */
(function () {
  'use strict';
  var L = window.R10LCD;
  if (!L) return;
  var C = L.C, sn = L.sn, clamp = L.clamp, lerp = L.lerp, pct = L.pct, t60 = L.t60;
  var AX = 8, AY = 44, AW = 224, AH = 86;             /* the picture's part of the main box */

  function frame(g, page, sub, bank) {                 /* the box, its title row, and the clip for the picture */
    L.mainFrame(g);
    L.title(g, page, sub, bank, 5);
    return g.clipIn(AX, AY, AW, AH);
  }
  function cells(label, value, unit) { return { label: label, value: value, unit: unit }; }
  function headOf(track, engine, cpu) {
    return function () { return { track: track, engine: engine, pattern: 'P01', bpm: 90, playing: 1, cpu: cpu }; };
  }
  function stepsOf(sim, lane) {
    return function (t) { return { step: sim.step(t), sel: 0, lane: lane || '', vel: sim.vel() }; };
  }
  function bip(n) { return n > 0 ? '+' + n : String(n); }

  /* ================================================================ BASS === */
  var BASS_PAT = [{ n: 28, v: 112, l: 2 }, null, null, { n: 28, v: 80, l: 1 }, null, null, { n: 35, v: 100, l: 2 }, null,
                  { n: 31, v: 108, l: 3 }, null, null, { n: 33, v: 90, l: 1 }, null, null, { n: 38, v: 96, l: 2 }, null];

  /* the plucking hand, under the strings as on the STRINGS boards: its shape is STYLE; sy is the string it plays */
  function hand(g, style, x, sy, hit, alt, age) {
    var py = sy + 14, tip;
    function reach(act) { return act ? (hit ? sy - 2 : age < 0.3 ? sy + 8 : sy + 4) : sy + 4; }
    if (style === 'PICK') {
      tip = hit ? sy - 2 : sy + 2;
      g.R(x - 10, py, 20, 16, C.SKIN1);                                /* the fist */
      g.R(x - 10, py + 14, 20, 2, C.SKIN2);
      g.R(x - 4, py - 4, 8, 4, C.SKIN1);                               /* thumb and finger on the pick */
      g.poly([x - 4, py - 4, x + 4, py - 4, x, tip], C.WHITE);         /* the pick */
    } else if (style === 'SLAP') {
      tip = hit ? sy - 2 : sy + 6;
      g.R(x + 4, py, 24, 16, C.SKIN1);                                 /* the hand side on */
      g.R(x + 4, py + 14, 24, 2, C.SKIN2);
      g.poly([x + 14, py + 2, x + 8, py + 8, x - 4, tip + 4, x + 2, tip], C.SKIN1);   /* the thumb */
    } else {
      g.R(x - 10, py, 20, 16, C.SKIN1);                                /* the palm */
      g.R(x - 10, py + 14, 20, 2, C.SKIN2);
      tip = reach(alt === 0);
      g.R(x - 6, tip, 4, py - tip, C.SKIN1);                           /* two fingers, taking turns */
      tip = reach(alt === 1);
      g.R(x + 2, tip, 4, py - tip, C.SKIN1);
    }
  }

  L.add('bass', function () {
    var sim = new L.Sim(BASS_PAT, 90), NUT = 34, BR = 194, LEN = BR - NUT, cy = 88;
    return L.std({
      head: headOf(2, 'BASS', 14),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        return cells(['PLUCK', 'PICKUP', 'TONE', 'MUTE'],
          [pct(v.pluck), pct(v.pickup), L.hz(400 * Math.pow(22.5, v.tone / 100)), pct(v.mute)],
          [v.pluck / 100, v.pickup / 100, v.tone / 100, v.mute / 100]);
      },
      main: function (g, t, v) {
        var k = frame(g, 'SOUND', 'BASS', 1), f, i, y, sy, vo = sim.voices(t, 6)[0];
        var plx = sn(BR - (0.05 + 0.45 * v.pluck / 100) * LEN), pux = sn(BR - (0.28 - 0.22 * v.pickup / 100) * LEN);
        var mute = v.mute / 100, a = 0, stop = NUT, held = false, hit = false, si = 0, semis = 0;
        if (vo) {
          si = clamp(Math.floor((vo.n - 28) / 5), 0, 3);                /* four strings in fourths, the low one on top */
          semis = vo.n - 28 - 5 * si;
          stop = sn(NUT + LEN * (1 - Math.pow(2, -semis / 12)));        /* where the note is stopped */
          a = vo.v * t60(vo.age, lerp(3.5, 0.18, mute));                /* the string's own decay; MUTE shortens it */
          if (vo.age > vo.gate) a *= t60(vo.age - vo.gate, 0.147);      /* damped at the note's end */
          held = vo.age <= vo.gate;
          hit = vo.age < 0.1;
        }
        sy = cy - 10 + si * 6;
        /* the instrument from the front, framed like the STRINGS boards: head left, body right, strings across */
        g.ell(180, cy, 44, 36, C.WOOD);
        g.R(134, 62, 46, 52, C.WOOD);
        g.ell(134, 62, 14, 8, C.WOOD);                                  /* the two horns */
        g.ell(138, 114, 14, 8, C.WOOD);
        g.R(NUT, cy - 14, 110, 28, C.SHADE);                            /* neck and fingerboard, edged so it reads */
        g.R(NUT, cy - 14, 110, 2, C.CAP);
        g.R(NUT, cy + 12, 110, 2, C.CAP);
        for (f = 1; f <= 12; f++) g.R(sn(NUT + LEN * (1 - Math.pow(2, -f / 12))), cy - 12, 2, 24, C.CAP);
        g.poly([8, 80, NUT, cy - 14, NUT, cy + 14, 14, 100], C.WOODLT);  /* the head */
        g.R(NUT - 2, cy - 14, 2, 28, C.TEXT);                           /* nut */
        g.R(pux - 4, cy - 16, 8, 32, C.BLACK);                          /* the pickup, across the strings */
        g.O(pux - 4, cy - 16, 8, 32, C.CAP);
        g.R(BR, cy - 16, 4, 32, C.TEXT);                                /* bridge */
        /* the strings: the one sounding is silent behind the stopping finger and a blur in front of it, as wide
         * as the level left */
        for (i = 0; i < 4; i++) {
          y = cy - 10 + i * 6;
          if (vo && i === si) {
            g.R(NUT, y, stop - NUT, 2, C.MUTED);
            g.band(stop, BR, y, clamp((plx - stop) / (BR - stop), 0.05, 0.95), a * 4, false, a > 0.03 ? C.GLOW : C.MUTED, C.CAP, 0);
          } else {
            g.R(NUT, y, LEN, 2, C.MUTED);
          }
        }
        if (vo && semis > 0 && held) g.R(stop - 6, sy - 4, 6, 10, C.SKIN1);   /* the stopping finger */
        if (mute > 0.02) g.R(BR - 6 - sn(mute * 8), cy - 14, 2 + sn(mute * 8), 28, C.SKIN2);   /* the palm's edge on the strings */
        g.R(pux - 2, cy - 22, 4, 4, C.TEXT);                            /* PICKUP's handle */
        g.R(plx - 2, cy - 22, 4, 4, C.TEXT);                            /* PLUCK's handle, over the plucking finger */
        hand(g, v.style, plx, sy, hit, vo ? vo.idx & 1 : 0, vo ? vo.age : 9);
        g.restore(k);
      }
    });
  });

  /* ====================================================== STRINGS, bowed === */
  var BOW_PAT = [{ n: 65, v: 96, l: 3 }, null, null, { n: 67, v: 84, l: 1 }, { n: 72, v: 100, l: 4 }, null, null, null,
                 { n: 70, v: 92, l: 2 }, null, { n: 67, v: 80, l: 2 }, null, { n: 60, v: 104, l: 4 }, null, null, null];

  L.add('bowed', function () {
    var sim = new L.Sim(BOW_PAT, 90), bow = { s: 0.3, dir: 1, idx: -1, t: 0 };
    return L.std({
      head: headOf(6, 'STRINGS', 21),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        return cells(['BRIGHT', 'POS', 'VIB', 'V RATE'],
          [pct(v.bright), pct(v.pos), pct(v.vib), (4 + 3 * v.rate / 100).toFixed(1) + 'Hz'],
          [v.bright / 100, v.pos / 100, v.vib / 100, v.rate / 100]);
      },
      main: function (g, t, v) {
        var k = frame(g, 'SOUND', 'STRINGS', 1), s = v.size / 100, cy = 88;
        var Lb = sn(64 + 56 * s), hb = sn(22 + 16 * s), Ls = sn(104 + 52 * s);       /* SIZE: violin .. double bass */
        var tot = Ls + 14 + sn(0.36 * Lb), x0 = sn(120 - tot / 2);
        var nut = x0 + 14, br = nut + Ls, bodyR = br + sn(0.36 * Lb), bodyL = bodyR - Lb;
        var ux = bodyL + sn(0.26 * Lb), lx = bodyR - sn(0.30 * Lb), wh = sn(0.58 * hb);
        var vs = sim.voices(t, 3), i, vo, si, semis, a, wob, y, dt, lev = 0, bsi = 1;
        var amp = [0, 0, 0, 0], stop = [nut, nut, nut, nut], held = [0, 0, 0, 0];
        var rate = 4 + 3 * v.rate / 100, vib = v.vib / 100;
        var bx, hw, cyb, BL = 150, tx, ty, fx, fy;
        /* the body, from the front */
        g.ell(lx, cy, 0.30 * Lb, hb, C.WOOD);
        g.ell(ux, cy, 0.26 * Lb, sn(0.82 * hb), C.WOOD);
        g.R(ux, cy - wh, lx - ux, wh * 2, C.WOOD);
        g.R(br - 8, cy - 26, 2, 8, C.BLACK);                            /* the f-holes */
        g.R(br - 8, cy + 18, 2, 8, C.BLACK);
        g.R(nut, cy - 12, sn(0.70 * Ls), 24, C.SHADE);                   /* neck and fingerboard */
        g.R(nut - 12, cy - 8, 12, 16, C.WOOD);                           /* pegbox and scroll */
        g.R(nut - 16, cy - 4, 4, 8, C.WOOD);
        g.R(nut - 10, cy - 12, 2, 4, C.CAP); g.R(nut - 6, cy - 12, 2, 4, C.CAP);
        g.R(nut - 10, cy + 8, 2, 4, C.CAP); g.R(nut - 6, cy + 8, 2, 4, C.CAP);
        g.R(nut - 2, cy - 12, 2, 24, C.TEXT);
        g.poly([br + 8, cy - 8, bodyR - 4, cy - 4, bodyR - 4, cy + 4, br + 8, cy + 8], C.BLACK);   /* tailpiece */
        g.R(br, cy - 14, 2, 28, C.SKIN1);                                /* bridge */
        /* the notes sounding: which string, where it is stopped (the finger rocks with the vibrato), its level */
        for (i = vs.length - 1; i >= 0; i--) {
          vo = vs[i];
          si = clamp(Math.floor((vo.n - 55) / 7), 0, 3);
          semis = vo.n - 55 - 7 * si;
          a = vo.age <= vo.gate ? vo.v * Math.min(1, vo.age / 0.08 + 0.15) : vo.v * t60(vo.age - vo.gate, 0.35);
          wob = vo.age > 0.25 ? Math.sin(2 * Math.PI * rate * (vo.age - 0.25)) * 3 * vib : 0;
          amp[si] = a;
          stop[si] = sn(nut + Ls * (1 - Math.pow(2, -semis / 12)) + wob);
          held[si] = vo.age <= vo.gate ? 1 : 0;
        }
        for (i = 0; i < 4; i++) {
          y = cy - 10 + i * 6;
          g.R(nut, y, stop[i] - nut, 2, C.MUTED);
          g.band(stop[i], br, y, -1, amp[i] * 4, false, amp[i] > 0.03 ? C.GLOW : C.MUTED, C.CAP, 0);
          g.R(br + 2, y, 6, 2, C.CAP);
          if (held[i] && stop[i] > nut + 1) g.R(stop[i] - 6, y - 4, 6, 10, C.SKIN1);
        }
        /* the bow: it travels while a note is held, turns on every new note; POS is where it crosses, pressure
         * (BRIGHT) is how wide the hair lies on the string */
        vo = vs[0];
        dt = clamp(t - bow.t, 0, 0.2);
        bow.t = t;
        if (vo) {
          if (vo.idx !== bow.idx) { bow.idx = vo.idx; bow.dir = -bow.dir; }
          lev = vo.age <= vo.gate ? vo.v : 0;
          bow.s += bow.dir * lev * dt * 0.5;
          if (bow.s > 0.85) { bow.s = 0.85; bow.dir = -1; }
          if (bow.s < 0.15) { bow.s = 0.15; bow.dir = 1; }
          bsi = clamp(Math.floor((vo.n - 55) / 7), 0, 3);
        }
        cyb = cy - 10 + bsi * 6;
        bx = sn(br - (0.04 + 0.22 * v.pos / 100) * Ls);
        hw = 2 + 2 * Math.round(v.bright / 100 * 2);
        tx = bx + 0.10 * BL * bow.s; ty = cyb - BL * bow.s;
        fx = bx - 0.10 * BL * (1 - bow.s); fy = cyb + BL * (1 - bow.s);
        g.poly([tx + hw + 2, ty, tx + hw + 4, ty, fx + hw + 4, fy, fx + hw + 2, fy], C.WOODLT);   /* the stick */
        g.poly([tx, ty, tx + hw, ty, fx + hw, fy, fx, fy], C.TEXT);                             /* the hair */
        g.R(sn(fx) - 2, fy - 12, hw + 8, 12, C.BLACK);                                          /* the frog */
        g.R(sn(fx), fy - 8, 2, 2, C.TEXT);
        g.R(sn(tx), ty, hw + 4, 4, C.WOODLT);                                                   /* the tip */
        g.restore(k);
      }
    });
  });

  /* ==================================================== STRINGS, plucked === */
  var PLK_PAT = [{ n: [52, 59, 64, 67], v: 104, l: 4 }, null, null, null, { n: 71, v: 80, l: 1 }, null, { n: 67, v: 70, l: 1 }, null,
                 { n: [50, 57, 62, 66], v: 100, l: 3 }, null, null, { n: 69, v: 76, l: 1 }, { n: [48, 55, 60, 64], v: 96, l: 2 }, null,
                 { n: 67, v: 84, l: 2 }, null];

  function frets(g) {
    var f;
    for (f = 1; f <= 12; f++) g.R(sn(34 + 160 * (1 - Math.pow(2, -f / 12))), 76, 2, 24, C.CAP);
    g.R(32, 76, 2, 24, C.TEXT);
  }
  var INSTR = {
    NYLON: {
      n: 6, amp: 2,
      shape: function (g) {
        g.ell(182, 88, 40, 40, C.WOOD); g.ell(128, 88, 30, 30, C.WOOD); g.R(128, 62, 54, 52, C.WOOD);
        g.ell(146, 88, 14, 14, C.CAP); g.ell(146, 88, 10, 10, C.BLACK);      /* the sound hole */
        g.R(34, 76, 100, 24, C.SHADE);
        frets(g);
        g.R(10, 74, 24, 28, C.WOOD); g.R(14, 80, 16, 4, C.BLACK); g.R(14, 92, 16, 4, C.BLACK);   /* the slotted head */
        g.R(194, 70, 6, 36, C.BLACK); g.R(194, 74, 2, 28, C.SKIN1);          /* bridge and saddle */
      },
      str: function (i) { return { a0: 34, a1: 194, base: 78 + i * 4, vert: false, c: C.MUTED }; }
    },
    STEEL: {
      n: 6, amp: 2,
      shape: function (g) {
        g.ell(180, 88, 44, 36, C.V4); g.R(134, 62, 46, 52, C.V4);
        g.ell(134, 62, 14, 8, C.V4); g.ell(138, 114, 14, 8, C.V4);           /* the two horns */
        g.R(34, 76, 106, 24, C.SHADE);
        frets(g);
        g.poly([8, 82, 34, 74, 34, 102, 14, 104], C.WOODLT);                 /* the head */
        g.R(150, 74, 6, 28, C.BLACK); g.R(170, 74, 6, 28, C.BLACK);          /* two pickups */
        g.R(194, 74, 4, 28, C.TEXT);                                         /* bridge */
      },
      str: function (i) { return { a0: 34, a1: 194, base: 78 + i * 4, vert: false, c: C.MUTED }; }
    },
    HARP: {
      n: 14, amp: 4,
      shape: function (g) {
        g.R(24, 46, 6, 82, C.WOOD);                                          /* the column */
        g.poly([24, 46, 212, 46, 212, 54, 24, 52], C.WOOD);                  /* the neck */
        g.poly([34, 130, 46, 130, 216, 58, 208, 54], C.WOOD);                /* the soundboard */
        g.R(18, 124, 30, 6, C.WOOD);
      },
      str: function (i) {
        var x = 42 + i * 12;                                                 /* C strings red, F strings blue, as on the instrument */
        return { a0: 54, a1: sn(126 - (x - 42) * 0.41), base: x, vert: true, c: i % 7 === 0 ? C.LAMPON : i % 7 === 3 ? C.V2 : C.MUTED };
      }
    },
    KOTO: {
      n: 13, amp: 2,
      shape: function (g) {
        g.poly([10, 58, 230, 54, 230, 118, 10, 114], C.WOOD);
        g.R(10, 58, 6, 56, C.SHADE); g.R(224, 54, 6, 64, C.SHADE);
      },
      str: function (i) { return { a0: 70 + i * 9, a1: 222, base: 60 + i * 4, vert: false, c: C.MUTED, dead: 16, ji: true }; }
    }
  };

  L.add('plucked', function () {
    var sim = new L.Sim(PLK_PAT, 90);
    return L.std({
      head: headOf(6, 'STRINGS', 18),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        var st = Math.round(v.strum / 100 * 200);
        return cells(['POS', 'BRIGHT', 'DECAY', 'STRUM'],
          [pct(v.pos), pct(v.bright), L.ms(150 * Math.pow(80, v.decay / 100)), st ? st + 'ms' : 'OFF'],
          [v.pos / 100, v.bright / 100, v.decay / 100, v.strum / 100]);
      },
      main: function (g, t, v) {
        var I = INSTR[v.mode] || INSTR.NYLON, k = frame(g, 'SOUND', 'STRINGS', 0), n = I.n;
        var amp = [], i, vs = sim.voices(t, 6), vo, si, ag, s, hs, last = -1, lastAge = 99;
        var strum = v.strum / 100 * 0.2, T = 0.15 * Math.pow(80, v.decay / 100);
        var pfb = 0.06 + 0.4 * v.pos / 100, soft = 1 - v.bright / 100;
        for (i = 0; i < n; i++) amp.push(0);
        for (i = vs.length - 1; i >= 0; i--) {                           /* a chord is strummed: its strings start one after another */
          vo = vs[i];
          si = vo.cn > 1 ? vo.ci + ((n - vo.cn) >> 1) : (vo.n * 5) % n;
          ag = vo.age - (vo.cn > 1 ? vo.ci * strum / (vo.cn - 1) : 0);
          if (ag < 0) continue;
          amp[si] = vo.v * t60(ag, T);
          if (ag < lastAge) { lastAge = ag; last = si; }
        }
        I.shape(g);
        for (i = 0; i < n; i++) {
          s = I.str(i);
          if (s.dead) g.R(s.dead, s.base, s.a0 - s.dead, 2, C.CAP);
          g.band(s.a0, s.a1, s.base, 1 - pfb, amp[i] * I.amp, s.vert, amp[i] > 0.03 ? C.GLOW : s.c, C.CAP, soft);
          if (s.ji) g.R(s.a0 - 2, s.base - 2, 4, 6, C.SKIN1);             /* its movable bridge */
        }
        if (last >= 0) {                                                 /* the hand, on the string plucked last, at POS */
          s = I.str(last);
          hs = sn(s.a1 - pfb * (s.a1 - s.a0));
          if (s.vert) {
            g.R(s.base + 2, hs - 2, 4, 4, C.SKIN1);
            g.R(s.base + 6, hs - 6, 12, 12, C.SKIN1);
            g.R(s.base + 6, hs + 4, 12, 2, C.SKIN2);
          } else {
            g.R(hs - 2, s.base + 2, 4, 4, C.SKIN1);
            g.R(hs - 6, s.base + 6, 12, 12, C.SKIN1);
            g.R(hs - 6, s.base + 16, 12, 2, C.SKIN2);
          }
        }
        g.restore(k);
      }
    });
  });

  /* =============================================================== CHOIR === */
  var CHO_PAT = [{ n: [60, 64, 67], v: 92, l: 6 }, null, null, null, null, null, null, null,
                 { n: [57, 60, 65], v: 100, l: 3 }, null, null, null, { n: [59, 62, 67], v: 84, l: 3 }, null, null, null];
  var VW = [4, 8, 12, 12, 16, 8], VH = [4, 8, 8, 6, 4, 2];             /* the mouth for OO OH AH EH EE MM */

  function singer(g, cx, fem, hair, skin, mw, mh, teeth) {
    var top;
    g.poly([cx - 22, 130, cx - 18, 104, cx - 6, 98, cx + 6, 98, cx + 18, 104, cx + 22, 130], C.V3);   /* the robe */
    g.R(cx - 6, 98, 12, 2, C.TEXT); g.R(cx - 4, 100, 8, 2, C.TEXT); g.R(cx - 2, 102, 4, 2, C.TEXT);   /* its collar */
    if (fem) g.R(cx - 16, 66, 32, 30, hair);                           /* long hair behind */
    g.R(cx - 4, 92, 8, 6, skin);                                       /* neck */
    g.ell(cx, 68, 16, 12, hair);
    g.ell(cx, 78, 12, 16, skin);                                       /* the face */
    if (fem) g.R(cx - 10, 62, 20, 4, hair);                            /* a fringe */
    g.R(cx - 10, 70, 6, 2, C.SHADE); g.R(cx + 4, 70, 6, 2, C.SHADE);   /* brows */
    g.R(cx - 10, 74, 6, 2, C.WHITE); g.R(cx - 8, 74, 2, 2, C.BLACK);   /* eyes: one row for every singer */
    g.R(cx + 4, 74, 6, 2, C.WHITE); g.R(cx + 6, 74, 2, 2, C.BLACK);
    g.R(cx - 2, 80, 4, 2, C.SHADE);                                    /* nose */
    if (mh < 4) { g.R(cx - 4, 86, 8, 2, C.SHADE); return; }            /* closed (silent, or MM hummed) */
    top = 84 + sn((8 - mh) / 2);
    g.R(cx - (mw >> 1), top, mw, mh, C.BLACK);
    if (teeth && mw >= 8) g.R(cx - (mw >> 1) + 2, top, mw - 4, 2, C.WHITE);
  }

  L.add('choir', function () {
    var sim = new L.Sim(CHO_PAT, 90);
    var HAIR = [C.WOOD, C.CAP, C.SHADE, C.MUTED], SKIN = [C.SKIN1, C.SKIN3, C.SKIN2, C.SKIN1], FEM = [1, 3, 0, 2];
    return L.std({
      head: headOf(7, 'CHOIR', 26),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        var oct = Math.round(v.oct), size = clamp(Math.round(v.size), 1, 4);
        return cells(['VOWEL', 'OCT', 'GENDER', 'SIZE'], [pct(v.vowel), bip(oct), pct(v.gender), String(size)],
          [v.vowel / 100, (oct + 2) / 4, v.gender / 100, (size - 1) / 3]);
      },
      main: function (g, t, v) {
        var k = frame(g, 'SOUND', 'CHOIR', 0), n = clamp(Math.round(v.size), 1, 4), vs = sim.voices(t, 3), lev = 0, i, j, vo, a;
        var open, p, vi, fr, mw, mh, fem, x0, isF, cnt;
        for (i = 0; i < vs.length; i++) {                                /* the level the section is singing at now */
          vo = vs[i];
          a = vo.age <= vo.gate ? vo.v * Math.min(1, vo.age / 0.12) : vo.v * t60(vo.age - vo.gate, 0.4);
          if (a > lev) lev = a;
        }
        open = clamp(lev * 1.4, 0, 1);
        p = clamp(v.vowel / 100, 0, 1) * 5; vi = Math.min(4, Math.floor(p)); fr = p - vi;
        mw = Math.round(lerp(VW[vi], VW[vi + 1], fr) / 4) * 4;
        mh = sn(lerp(VH[vi], VH[vi + 1], fr) * open);
        if (p > 4.6 && open > 0.2) mh = 2;                               /* MM: the lips stay shut */
        fem = Math.round(v.gender / 100 * n);
        x0 = 120 - n * 26;
        for (i = 0; i < n; i++) {
          isF = false; cnt = 0;
          for (j = 0; j < 4 && cnt < fem; j++) if (FEM[j] < n) { cnt++; if (FEM[j] === i) isF = true; }
          singer(g, x0 + i * 52 + 26, isF, HAIR[i], SKIN[i], mw, mh, p > 3.2 && p <= 4.6);
        }
        g.restore(k);
      }
    });
  });

  /* ============================================================ KIT kick === */
  var KICKV = [120, 0, 0, 70, 0, 0, 96, 0, 0, 0, 110, 60, 0, 0, 0, 0];
  var SNAREV = [0, 0, 0, 0, 112, 0, 0, 0, 0, 0, 0, 0, 118, 0, 0, 0];
  var HATV = [80, 0, 70, 0, 84, 0, 70, 60, 80, 0, 70, 0, 84, 0, 76, 50];
  var PADX = [14, 32, 50, 72, 90, 112, 130, 148, 170, 188, 210];       /* the 11 sounds, laid out like the black keys */

  L.add('kick', function () {
    var kick = new L.Sim(L.drums(KICKV), 90), snare = new L.Sim(L.drums(SNAREV), 90), hat = new L.Sim(L.drums(HATV), 90);
    function tx(s) { return 100 + sn(124 * Math.sqrt(clamp(s / 1.5, 0, 1))); }   /* a steady time axis: 0 .. 1.5 s */
    function fy(f) { return 124 - sn(clamp(Math.log(f / 20) / Math.log(400), 0, 1) * 62); }   /* 20 Hz .. 8 kHz */
    function hitNow(s, t) { var x = s.voices(t, 0.09); return x.length > 0; }
    return L.std({
      head: headOf(1, 'KIT', 23),
      steps: stepsOf(kick, 'KICK'),
      knobs: function (t, v) {
        return cells(['TUNE', 'DECAY', 'PITCH', 'PTIME'],
          [String(Math.round(30 * Math.pow(200 / 30, v.tune / 100))), L.ms(30 * Math.pow(100, v.decay / 100)),
           '+' + Math.round(v.pitch / 100 * 60), L.ms(2 * Math.pow(200, v.ptime / 100))],
          [v.tune / 100, v.decay / 100, v.pitch / 100, v.ptime / 100]);
      },
      main: function (g, t, v) {
        var k, i, x, s, f, a, y, py, hits, trig = [1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0];
        var tune = 30 * Math.pow(200 / 30, v.tune / 100), dec = 0.03 * Math.pow(100, v.decay / 100);
        var st = Math.round(v.pitch / 100 * 60), pt = 0.002 * Math.pow(200, v.ptime / 100);
        var cx = 50, cy = 94, r = sn(32 - 12 * v.tune / 100), vo = kick.voices(t, 4)[0];
        var age = vo ? vo.age : 9, env = vo ? vo.v * t60(age, dec) : 0, gb = 126, gt = 62;
        function freq(sec) { return tune * Math.pow(2, st / 12 * Math.exp(-sec / (pt / 3))); }
        L.mainFrame(g);
        L.title(g, 'KIT', 'KICK', 0, 5);
        k = g.clipIn(AX, AY, AW, AH);
        /* the kit stays in sight as a row of small pads: the one on the knobs in glow, white while it sounds */
        hits = [hitNow(kick, t), hitNow(snare, t), false, hitNow(hat, t)];
        for (i = 0; i < 11; i++) {
          x = PADX[i];
          if (hits[i]) { g.R(x, 46, 16, 8, C.TEXT); if (i === 0) g.O(x, 46, 16, 8, C.GLOW); }
          else if (i === 0) g.R(x, 46, 16, 8, C.GLOW);
          else g.O(x, 46, 16, 8, trig[i] ? C.V2 : C.CAP);
        }
        /* the drum: TUNE is its size; the head lights with each hit, as wide as the level left */
        g.line(cx - sn(r * 0.7), cy + sn(r * 0.7), cx - sn(r * 0.7) - 6, cy + r + 2, C.CAP);
        g.line(cx + sn(r * 0.7), cy + sn(r * 0.7), cx + sn(r * 0.7) + 6, cy + r + 2, C.CAP);
        g.ell(cx, cy, r, r, C.CAP);
        g.ell(cx, cy, r - 4, r - 4, C.HEAD);
        if (env > 0.02) g.ell(cx, cy, Math.max(2, (r - 6) * Math.sqrt(env)), Math.max(2, (r - 6) * Math.sqrt(env)), C.TEXT);
        for (i = 0; i < 8; i++)
          g.R(sn(cx + Math.cos(i * Math.PI / 4 + Math.PI / 8) * (r - 2)) - 2, sn(cy + Math.sin(i * Math.PI / 4 + Math.PI / 8) * (r - 2)) - 2, 4, 4, C.TEXT);
        /* the curves the knobs make: the pitch sweep (PITCH down to TUNE over PTIME) and the level (DECAY) */
        g.R(98, gt, 2, gb - gt + 2, C.CAP);
        g.R(98, gb, 130, 2, C.CAP);
        g.R(tx(0.1), gb + 2, 2, 2, C.CAP); g.R(tx(0.5), gb + 2, 2, 2, C.CAP); g.R(tx(1), gb + 2, 2, 2, C.CAP);
        for (x = 100; x <= 226; x += 2) {
          s = 1.5 * Math.pow((x - 100) / 124, 2);
          y = fy(freq(s));
          g.vrun(x, x > 100 ? py : y, y, C.V3);
          py = y;
        }
        for (x = 100; x <= 226; x += 2) {
          s = 1.5 * Math.pow((x - 100) / 124, 2);
          y = gb - 2 - sn(t60(s, dec) * (gb - gt - 4));
          g.vrun(x, x > 100 ? py : y, y, C.GLOW);
          py = y;
        }
        g.R(100, fy(freq(0)) - 2, 4, 4, C.TEXT);                         /* PITCH's handle: where the sweep starts */
        g.R(tx(pt) - 2, fy(freq(pt)) - 2, 4, 4, C.TEXT);                 /* PTIME's: where it has landed */
        g.R(tx(dec) - 2, gb - 2, 4, 4, C.TEXT);                          /* DECAY's: where the level is gone */
        if (vo && age < Math.min(dec, 1.5)) {                            /* the hit sounding: where it is on both curves */
          a = tx(age);
          g.R(a - 2, fy(freq(age)) - 2, 6, 6, C.V2);
          g.R(a - 2, gb - 4 - sn(env * (gb - gt - 4)), 6, 6, C.V2);
        }
        g.restore(k);
      }
    });
  });

  /* =========================================================== WAVETABLE === */
  var WT_PAT = [{ n: 48, v: 100, l: 3 }, null, null, { n: 55, v: 84, l: 2 }, null, null, { n: 60, v: 96, l: 2 }, null,
                { n: 51, v: 100, l: 4 }, null, null, null, { n: 58, v: 90, l: 2 }, null, { n: 55, v: 80, l: 2 }, null];
  var TABLES = ['BASIC', 'PWM', 'FORMNT'];

  function wt(tb, f, p) {                                               /* frame f (0..1) of a table, at phase p */
    var s = Math.sin(2 * Math.PI * p), tr = p < 0.25 ? p * 4 : p < 0.75 ? 2 - p * 4 : p * 4 - 4;
    var sw = p < 0.5 ? p * 2 : p * 2 - 2, sq = p < 0.5 ? 1 : -1;
    if (tb === 1) return p < 0.5 - 0.44 * f ? 1 : -1;
    if (tb === 2) return 0.5 * (1 - Math.cos(2 * Math.PI * p)) * Math.sin(2 * Math.PI * p * (1 + 7 * f));
    if (f < 1 / 3) return lerp(s, tr, f * 3);
    if (f < 2 / 3) return lerp(tr, sw, f * 3 - 1);
    return lerp(sw, sq, f * 3 - 2);
  }

  L.add('wave', function () {
    var sim = new L.Sim(WT_PAT, 90);
    return L.std({
      head: headOf(4, 'WAVETABLE', 17),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        var tb = clamp(Math.round(v.table), 0, 2), oct = Math.round(v.oct);
        return cells(['TABLE', 'OCT', 'POS', 'WARP'], [TABLES[tb], bip(oct), pct(v.pos), pct(v.warp)],
          [tb / 2, (oct + 2) / 4, v.pos / 100, v.warp / 100]);
      },
      main: function (g, t, v) {
        var k = frame(g, 'SOUND', 'WAVETABLE', 0), tb = clamp(Math.round(v.table), 0, 2);
        var base = v.pos / 100, kx = Math.pow(2, v.warp / 100 * 2);
        var ph = (t / (sim.sd * 16)) % 1, lfo = ph < 0.5 ? ph * 4 - 1 : 3 - ph * 4;   /* LFO 1 on POS: a triangle, a bar long */
        var pos = clamp(base + v.lfo / 100 * 0.5 * lfo, 0, 1), fi = pos * 15, j, d;
        function wave(x0, y0, f, c, dotted) {
          var i, y, py = 0;
          for (i = 0; i <= 130; i += 2) {
            y = y0 - sn(wt(tb, f, Math.pow(i / 130, kx)) * 8);
            if (dotted) { if (!(i & 2)) g.R(x0 + i, y, 2, 2, c); }
            else g.vrun(x0 + i, i ? py : y, y, c);
            py = y;
          }
        }
        /* the table's 16 frames on a steady stack (far ones dotted), then the frame that is sounding */
        for (j = 15; j >= 0; j--) {
          d = Math.abs(j - fi);
          wave(16 + j * 5, 114 - j * 4, j / 15, d < 1.5 ? C.MUTED : C.CAP, d >= 1.5);
        }
        wave(16 + sn(fi * 5), 114 - sn(fi * 4), pos, C.GLOW, false);
        g.R(10 + sn(base * 75), 112 - sn(base * 60), 4, 4, C.TEXT);     /* POS's handle: where the knob is */
        g.restore(k);
      }
    });
  });

  /* =============================================================== PIANO === */
  var PNO_PAT = [{ n: [48, 55, 58, 63], v: 96, l: 3 }, null, null, null, { n: 67, v: 70, l: 1 }, null, { n: 65, v: 76, l: 2 }, null,
                 { n: [65, 68, 72, 75], v: 110, l: 3 }, null, null, { n: 74, v: 60, l: 1 }, { n: [55, 58, 62, 65], v: 90, l: 2 }, null,
                 { n: 60, v: 80, l: 2 }, null];
  var WIDX = [0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6], BLK = [0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0], WNOTE = [0, 2, 4, 5, 7, 9, 11];
  function widx(n) { return Math.floor(n / 12) * 7 + WIDX[n % 12]; }   /* a note's white key (a black key: the one on its left) */

  L.add('piano', function () {
    var sim = new L.Sim(PNO_PAT, 90), win = { cur: -1 };                /* the first white key in view */
    return L.std({
      head: headOf(3, 'PIANO', 24),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        return cells(['FELT', 'TONE', 'DECAY', 'PEDAL'],
          [pct(v.felt), pct(v.tone), L.ms(400 * Math.pow(20, v.decay / 100)), pct(v.pedal)],
          [v.felt / 100, v.tone / 100, v.decay / 100, v.pedal / 100]);
      },
      main: function (g, t, v) {
        var k = frame(g, 'SOUND', 'PIANO', 0), felt = v.felt / 100, ped = v.pedal / 100, T = 0.4 * Math.pow(20, v.decay / 100);
        var st = {}, vs = sim.voices(t, 8), i, vo, a, s, d, w, n, x, target, lo = 999, hi = -1, sum = 0;
        /* a key's depth: 0 up, 1 half way, 2 down. A soft touch takes a frame longer to reach the bottom; a released
         * key is half way for as long as its damper takes to come back */
        function depth(q) {
          if (!q) return 0;
          if (q.held) return q.vel < 0.62 && q.age < 0.08 ? 1 : 2;
          return q.rel < 0.1 ? 1 : 0;
        }
        /* the strike, on the key once it is down: taller for a harder hit, dithered and shorter-lived with more FELT */
        function accent(q, ax, ay, aw, bg) {
          var ag, soft, h;
          if (!q || !q.held) return;
          ag = q.age - (q.vel < 0.62 ? 0.08 : 0);
          if (ag < 0 || ag > 0.27) return;
          soft = (ag < 0.09 ? 0 : ag < 0.18 ? 1 : 2) + felt * 2;
          if (soft >= 3) return;
          h = sn(4 + q.vel * 12);
          g.R(ax, ay - h, aw, h, C.GLOW);
          if (soft >= 1) g.checker(ax, ay - h, aw, h, bg);
        }
        /* above each key, its string and its damper: the string lights and widens with the note's level; the damper
         * is off it while the key is down, and PEDAL lifts them all (then the other strings ring along) */
        function string(nn, cx) {
          var q = st[nn], lev = Math.max(q ? q.lev : 0, ped * 0.35 * sum), dy = sn((q && q.held ? 1 : ped) * 6);
          g.band(46, 60, cx, 0.5, lev * 3, true, lev > 0.03 ? C.GLOW : C.CAP, C.CAP, 0);
          g.R(cx - 2, 54 - dy, 6, 4, dy ? C.MUTED : C.TEXT);
        }
        for (i = vs.length - 1; i >= 0; i--) {                           /* each note: its level now, and whether its key is down */
          vo = vs[i];
          a = vo.v * t60(vo.age, T);
          if (vo.age > vo.gate) a *= t60(vo.age - vo.gate, lerp(0.12, T, ped));   /* the damper comes back, unless the pedal holds it */
          st[vo.n] = { lev: a, held: vo.age <= vo.gate, age: vo.age, rel: vo.age - vo.gate, vel: vo.v };
          if (a > sum) sum = a;
          if (vo.age <= vo.gate) { lo = Math.min(lo, widx(vo.n)); hi = Math.max(hi, widx(vo.n) + BLK[vo.n % 12]); }
        }
        /* the 14 white keys in view follow the keys that are down, sliding at most two keys a frame */
        if (win.cur < 0) win.cur = hi >= 0 ? lo - 1 : 27;
        target = win.cur;
        if (hi >= 0) {
          if (lo < win.cur) target = lo - 1;
          else if (hi > win.cur + 13) target = hi - 12;
        }
        win.cur += clamp(target - win.cur, -2, 2);
        g.R(AX, 60, AW, 4, C.WOOD);                                      /* the fallboard's edge */
        g.R(AX, 126, AW, 4, C.WOOD);                                     /* the key slip */
        g.R(AX, 64, AW, 62, C.BLACK);                                    /* the gaps between the keys */
        for (w = win.cur - 1; w < win.cur + 14; w++) {                   /* white keys: bright up, darker and lipless down */
          x = AX + (w - win.cur) * 16;
          n = Math.floor(w / 7) * 12 + WNOTE[w % 7];
          s = st[n];
          string(n, x + 6);
          d = depth(s);
          if (d === 0) { g.R(x, 64, 14, 58, C.TEXT); g.R(x, 122, 14, 4, C.MUTED); }
          else if (d === 1) { g.R(x, 64, 14, 60, C.MUTED); g.R(x, 124, 14, 2, C.CAP); }
          else { g.R(x, 64, 14, 62, C.CAP); accent(s, x + 2, 120, 10, C.CAP); }
        }
        for (w = win.cur - 1; w < win.cur + 14; w++) {                   /* black keys over them: down, they lose their shine */
          if (w % 7 === 2 || w % 7 === 6) continue;
          x = AX + (w - win.cur) * 16 + 10;
          n = Math.floor(w / 7) * 12 + WNOTE[w % 7] + 1;
          s = st[n];
          string(n, x + 4);
          d = depth(s);
          g.R(x, 64, 10, d === 2 ? 40 : 38, C.BLACK);
          if (d < 2) { g.R(x + 2, 66, 2, 30, d ? C.BEVHI : C.CAP); g.R(x, d ? 100 : 98, 10, d ? 2 : 4, C.BEVHI); }
          else accent(s, x + 2, 100, 6, C.BLACK);
        }
        g.restore(k);
      }
    });
  });

  /* =============================================================== ORGAN === */
  var ORG_PAT = [{ n: [48, 60, 64, 67], v: 100, l: 5 }, null, null, null, null, null, { n: [50, 62, 65, 69], v: 100, l: 2 }, null,
                 { n: [45, 60, 64, 69], v: 100, l: 4 }, null, null, null, null, { n: [43, 59, 62, 67], v: 100, l: 2 }, null, null];
  var FEET = ['16', '5.3', '8', '4', '2.6', '2', '1.6', '1.3', '1'], RATIO = [0.5, 1.5, 1, 2, 3, 4, 5, 6, 8];
  var CAPC = [0, 0, 1, 1, 2, 1, 2, 2, 1];                               /* cap colours: brown, white, black */

  L.add('organ', function () {
    var sim = new L.Sim(ORG_PAT, 90);
    function bars(v) {
      var d = [v.d16, v.d513, v.d8, v.d4, 5, 3, 0, 2, 4], i;
      for (i = 0; i < 9; i++) d[i] = clamp(Math.round(d[i]), 0, 8);
      return d;
    }
    return L.std({
      head: headOf(5, 'ORGAN', 12),
      steps: stepsOf(sim),
      knobs: function (t, v) {
        var d = bars(v);
        return cells(["16'", "5 1/3'", "8'", "4'"], [String(d[0]), String(d[1]), String(d[2]), String(d[3])],
          [d[0] / 8, d[1] / 8, d[2] / 8, d[3] / 8]);
      },
      main: function (g, t, v) {
        var k = frame(g, 'SOUND', 'ORGAN', 0), d = bars(v), i, cx, y, c, vs = sim.voices(t, 2), lev = 0, tot = 0, x, s, ph, py = 118;
        g.R(10, 46, 220, 4, C.CAP);                                      /* the rail the bars come out of */
        for (i = 0; i < 9; i++) {
          tot += d[i];
          cx = 24 + i * 24;
          for (y = 0; y < d[i]; y++) {                                   /* the shaft: one stripe a step pulled */
            g.R(cx - 4, 50 + y * 4, 8, 2, C.MUTED);
            g.R(cx - 4, 52 + y * 4, 8, 2, C.SHADE);
          }
          y = 50 + d[i] * 4; c = CAPC[i];
          g.R(cx - 8, y, 16, 10, c === 0 ? C.WOOD : c === 1 ? C.TEXT : C.BLACK);
          if (c === 2) g.O(cx - 8, y, 16, 10, C.CAP); else g.R(cx - 8, y + 8, 16, 2, c === 0 ? C.SHADE : C.MUTED);
          g.textC(cx - 12, 24, 94, 'XS', FEET[i], i < 4 ? C.TEXT : C.DIM);   /* the four on the knobs are bright */
        }
        for (i = 0; i < vs.length; i++) if (vs[i].age <= vs[i].gate) lev = 1;   /* an organ: full while a key is down */
        for (x = 12; x <= 226; x += 2) {                                 /* the wave this registration makes, while it sounds */
          ph = (x - 12) / 214 * 2; s = 0;
          for (i = 0; i < 9; i++) s += d[i] * Math.sin(2 * Math.PI * RATIO[i] * ph);
          y = 118 - sn(clamp(s / Math.max(8, tot) * 1.8, -1, 1) * 8 * lev);
          g.vrun(x, x > 12 ? py : y, y, lev ? C.GLOW : C.CAP);
          py = y;
        }
        g.restore(k);
      }
    });
  });
})();
