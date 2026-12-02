/* r10.groove screen mock library.
 * Draws the 240 x 240 panel the way the firmware does: rectangles, 2 px runs, small tables and the Terminus bitmap
 * type, into a frame quantised to RGB565, pushed in strips (header, main box, steps, knob cells), each at a rate the
 * panel's SPI link allows. Colours are the firmware's CANDY-32 SMOKE tokens; a few inks for pictures are added from
 * the brand kit and marked as new. */
(function () {
  'use strict';
  var W = 240, H = 240;

  /* ---------------------------------------------------------------- type --- */
  /* Terminus 6 x 12 (regular) and 8 x 16 (bold), ASCII 32-126, one byte a row, the high bit the left pixel. */
  var XS_HEX = [
    '00000000000000000000000000002020202020002020000000505050000000000000000000005050F85050F850500000',
    '00002070A8A07028A8702000000048A85010202854480000000020505020689090680000002020200000000000000000',
    '000010204040404020100000000040201010101020400000000000005020F82050000000000000002020F82020000000',
    '000000000000000020204000000000000000F80000000000000000000000000020200000000008081010202040400000',
    '0000708898A8C88888700000000020602020202020700000000070888808102040F80000000070880830080888700000',
    '00000818284888F8080800000000F88080F00808887000000000708080F08888887000000000F8080810102020200000',
    '000070888870888888700000000070888888780808700000000000002020000020200000000000002020000020204000',
    '00000008102040201008000000000000F80000F800000000000000402010081020400000000070888810200020200000',
    '0000708898A8A89880780000000070888888F888888800000000F08888F0888888F00000000070888080808088700000',
    '0000E0908888888890E000000000F88080F0808080F800000000F88080F0808080800000000070888080B88888700000',
    '0000888888F888888888000000007020202020202070000000003810101010909060000000008890A0C0C0A090880000',
    '000080808080808080F80000000088D8A8A888888888000000008888C8A8988888880000000070888888888888700000',
    '0000F0888888F080808000000000708888888888A87008000000F0888888F0A090880000000070888070080888700000',
    '0000F8202020202020200000000088888888888888700000000088888850505020200000000088888888A8A8D8880000',
    '0000888850202050888800000000888850502020202000000000F8081020408080F80000000070404040404040700000',
    '00004040202010100808000000007010101010101070000000205088000000000000000000000000000000000000F800',
    '40200000000000000000000000000000700878888878000000008080F088888888F00000000000007088808088700000',
    '000008087888888888780000000000007088F88080780000000018207020202020200000000000007888888888780870',
    '00008080F088888888880000002020006020202020700000000808001808080808084830000040404850606050480000',
    '00006020202020202070000000000000F0A8A8A8A8A8000000000000F088888888880000000000007088888888700000',
    '00000000F088888888F0808000000000788888888878080800000000B8C0808080800000000000007880700808F00000',
    '000020207020202020180000000000008888888888780000000000008888505020200000000000008888A8A8A8700000',
    '00000000885020205088000000000000888888888878087000000000F810204080F80000000018202040202020180000',
    '0000202020202020202000000000601010081010106000000048A8900000000000000000'
  ].join('');
  var B_HEX = [
    '00000000000000000000000000000000000018181818181818001818000000000066666600000000000000000000000000006C6C6CFE6C6CFE6C6C6C00000000',
    '0010107CD6D0D07C1616D67C10100000000066D66C0C181830366B66000000000000386C6C3876DCCCCCDC760000000000181818000000000000000000000000',
    '00000C18303030303030180C00000000000030180C0C0C0C0C0C18300000000000000000006C38FE386C000000000000000000000018187E1818000000000000',
    '0000000000000000000018183000000000000000000000FE000000000000000000000000000000000000181800000000000006060C0C18183030606000000000',
    '00007CC6C6CEDEF6E6C6C67C0000000000001838781818181818187E0000000000007CC6C6060C183060C0FE0000000000007CC6C6063C0606C6C67C00000000',
    '0000060E1E3666C6FE060606000000000000FEC0C0C0FC060606C67C0000000000003C60C0C0FCC6C6C6C67C000000000000FE06060C0C181830303000000000',
    '00007CC6C6C67CC6C6C6C67C0000000000007CC6C6C6C67E06060C78000000000000000000181800000018180000000000000000001818000000181830000000',
    '000000060C18306030180C06000000000000000000FE0000FE000000000000000000006030180C060C1830600000000000007CC6C6C60C181800181800000000',
    '00007CC6CED6D6D6D6CEC07E0000000000007CC6C6C6C6FEC6C6C6C6000000000000FCC6C6C6FCC6C6C6C6FC0000000000007CC6C6C0C0C0C0C6C67C00000000',
    '0000F8CCC6C6C6C6C6C6CCF8000000000000FEC0C0C0F8C0C0C0C0FE000000000000FEC0C0C0F8C0C0C0C0C00000000000007CC6C6C0C0DEC6C6C67C00000000',
    '0000C6C6C6C6FEC6C6C6C6C60000000000003C18181818181818183C0000000000001E0C0C0C0C0C0CCCCC78000000000000C6C6CCD8F0F0D8CCC6C600000000',
    '0000C0C0C0C0C0C0C0C0C0FE00000000000082C6EEFED6C6C6C6C6C6000000000000C6C6C6E6F6DECEC6C6C60000000000007CC6C6C6C6C6C6C6C67C00000000',
    '0000FCC6C6C6C6FCC0C0C0C00000000000007CC6C6C6C6C6C6C6DE7C060000000000FCC6C6C6C6FCF0D8CCC60000000000007CC6C0C07C0606C6C67C00000000',
    '0000FF181818181818181818000000000000C6C6C6C6C6C6C6C6C67C000000000000C6C6C6C6C66C6C6C3838000000000000C6C6C6C6C6D6FEEEC68200000000',
    '0000C6C66C6C38386C6CC6C6000000000000C3C366663C1818181818000000000000FE06060C183060C0C0FE0000000000003C30303030303030303C00000000',
    '00006060303018180C0C06060000000000003C0C0C0C0C0C0C0C0C3C0000000000183C6600000000000000000000000000000000000000000000000000FE0000',
    '3018000000000000000000000000000000000000007C067EC6C6C67E000000000000C0C0C0FCC6C6C6C6C6FC0000000000000000007CC6C0C0C0C67C00000000',
    '00000606067EC6C6C6C6C67E0000000000000000007CC6C6FEC0C07C0000000000001E3030FC3030303030300000000000000000007EC6C6C6C6C67E06067C00',
    '0000C0C0C0FCC6C6C6C6C6C60000000000001818003818181818183C0000000000000606000E06060606060666663C000000C0C0C0C6CCD8F0D8CCC600000000',
    '00003818181818181818183C000000000000000000FCD6D6D6D6D6D6000000000000000000FCC6C6C6C6C6C60000000000000000007CC6C6C6C6C67C00000000',
    '0000000000FCC6C6C6C6C6FCC0C0C00000000000007EC6C6C6C6C67E060606000000000000DEF0E0C0C0C0C00000000000000000007EC0C07C0606FC00000000',
    '0000303030FC30303030301E000000000000000000C6C6C6C6C6C67E000000000000000000C6C6C66C6C3838000000000000000000C6C6D6D6D6D67C00000000',
    '0000000000C6C66C386CC6C6000000000000000000C6C6C6C6C6C67E06067C000000000000FE0C183060C0FE0000000000001C30303060303030301C00000000',
    '000018181818181818181818000000000000701818180C1818181870000000000073DBCE000000000000000000000000'
  ].join('');
  function decode(hex, w, h) {
    var n = hex.length >> 1, a = new Uint8Array(n), i;
    for (i = 0; i < n; i++) a[i] = parseInt(hex.substr(i * 2, 2), 16);
    return { w: w, h: h, d: a };
  }
  var FONTS = { XS: decode(XS_HEX, 6, 12), B: decode(B_HEX, 8, 16) };

  /* -------------------------------------------------------------- colour --- */
  function q565(c) {                                  /* what the panel shows, back as 0xRRGGBB */
    var r = (c >> 19) & 31, g = (c >> 10) & 63, b = (c >> 3) & 31;
    return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
  }
  function pk(c) {                                    /* 0xRRGGBB -> a frame pixel */
    c = q565(c);
    return (0xFF000000 | ((c & 255) << 16) | (c & 0xFF00) | ((c >> 16) & 255)) >>> 0;
  }
  function scale(c, k) {                              /* each channel x k / 256 */
    return ((((c >> 16) & 255) * k >> 8) << 16) | ((((c >> 8) & 255) * k >> 8) << 8) | ((c & 255) * k >> 8);
  }
  function mixc(a, b, t) {                            /* a -> b by t (0..1) */
    var k = Math.round(t * 256);
    var r = (((a >> 16) & 255) * (256 - k) + ((b >> 16) & 255) * k) >> 8;
    var g = (((a >> 8) & 255) * (256 - k) + ((b >> 8) & 255) * k) >> 8;
    var bl = ((a & 255) * (256 - k) + (b & 255) * k) >> 8;
    return r << 16 | g << 8 | bl;
  }
  var TH = {                                          /* app/src/ui/theme.h */
    BODY_TOP: 0x5C6268, BODY_BOT: 0x101214, MENU: 0x0A0E0C, MENU_TOP: 0x141816, MENU_MID: 0x0F1311,
    BEVHI: 0x3A4240, BEVLO: 0x040605, BLACK: 0x000000, TITLE: 0xC5FF4A, GLOW: 0xB8FF38, HOT: 0xFF7030,
    CAP: 0x687078, TEXT: 0xE8ECEC, MUTED: 0xA0A8AE, DIM: 0x6E767C, LAMPON: 0xFF5070, LAMPOFF: 0x9A9A9A,
    V2: 0x7BD6FF, V3: 0xB58CFF, V4: 0x4AA5A5,
    /* new on the device, from the brand kit: a lemon page colour and the four baked env-map inks */
    LEMON: 0xFFDE42, WHITE: 0xF7F7F7, SKY: 0x94B5DE, TAN: 0xB58C52, SHADE: 0x3A4A5A
  };
  TH.WOOD = mixc(TH.TAN, TH.MENU, 0.3);               /* picture inks mixed from them */
  TH.WOODLT = mixc(TH.TAN, TH.WHITE, 0.2);
  TH.SKIN1 = mixc(TH.TAN, TH.WHITE, 0.45);
  TH.SKIN2 = mixc(TH.TAN, TH.WHITE, 0.12);
  TH.SKIN3 = mixc(TH.TAN, TH.BLACK, 0.3);
  TH.FELT = mixc(TH.WHITE, TH.TAN, 0.25);
  TH.HEAD = mixc(TH.SHADE, TH.CAP, 0.5);
  var C = {}, key;
  for (key in TH) if (TH.hasOwnProperty(key)) C[key] = pk(TH[key]);

  var BAND = [], MENUB = [];
  (function () {
    var b, c, m = [TH.MENU_TOP, TH.MENU_MID, TH.MENU, TH.MENU];
    for (b = 0; b < 12; b++) {
      c = mixc(TH.BODY_TOP, TH.BODY_BOT, Math.floor(b * 256 / 11) / 256);
      BAND.push([[pk(c), pk(scale(c, 166))], [pk(scale(c, 232)), pk(scale(scale(c, 232), 166))]]);
    }
    for (b = 0; b < 4; b++) MENUB.push([pk(m[b]), pk(scale(m[b], 232))]);
  })();

  /* ---------------------------------------------------------- small maths --- */
  function sn(v) { return Math.round(v / 2) * 2; }    /* onto the 2 px grid */
  function clamp(v, a, b) { return v < a ? a : v > b ? b : v; }
  function lerp(a, b, t) { return a + (b - a) * t; }
  function tri(u, p) { p = clamp(p, 0.02, 0.98); return u < p ? u / p : (1 - u) / (1 - p); }
  function pad2(n) { return n < 10 ? '0' + n : String(n); }
  function pct(v) { return Math.round(v) + '%'; }
  function ms(v) { return v >= 1000 ? (v / 1000).toFixed(v >= 9950 ? 0 : 1) + 's' : Math.round(v) + 'ms'; }
  function hz(v) { return v >= 1000 ? (v / 1000).toFixed(1) + 'kHz' : Math.round(v) + 'Hz'; }
  function t60(age, t) { return age <= 0 ? 1 : Math.pow(10, -3 * age / t); }   /* a decay that is -60 dB at t */

  /* ------------------------------------------------------------ the frame --- */
  function Gfx() { this.b = new Uint32Array(W * H); this.x0 = 0; this.y0 = 0; this.x1 = W; this.y1 = H; }
  var P = Gfx.prototype;
  P.clip = function (x, y, w, h) {
    this.x0 = Math.max(0, x); this.y0 = Math.max(0, y); this.x1 = Math.min(W, x + w); this.y1 = Math.min(H, y + h);
  };
  P.clipIn = function (x, y, w, h) {                   /* narrow the clip; returns the old one for restore */
    var k = [this.x0, this.y0, this.x1, this.y1];
    this.x0 = Math.max(this.x0, x); this.y0 = Math.max(this.y0, y);
    this.x1 = Math.min(this.x1, x + w); this.y1 = Math.min(this.y1, y + h);
    return k;
  };
  P.restore = function (k) { this.x0 = k[0]; this.y0 = k[1]; this.x1 = k[2]; this.y1 = k[3]; };
  P.R = function (x, y, w, h, c) {
    x = Math.round(x); y = Math.round(y); w = Math.round(w); h = Math.round(h);
    var xa = Math.max(x, this.x0), xb = Math.min(x + w, this.x1), ya = Math.max(y, this.y0), yb = Math.min(y + h, this.y1), j;
    if (xb <= xa || yb <= ya) return;
    for (j = ya; j < yb; j++) this.b.fill(c, j * W + xa, j * W + xb);
  };
  P.px = function (x, y, c) {
    if (x >= this.x0 && x < this.x1 && y >= this.y0 && y < this.y1) this.b[y * W + x] = c;
  };
  P.O = function (x, y, w, h, c) {                     /* a 2 px outline */
    this.R(x, y, w, 2, c); this.R(x, y + h - 2, w, 2, c); this.R(x, y, 2, h, c); this.R(x + w - 2, y, 2, h, c);
  };
  P.checker = function (x, y, w, h, c) {               /* the 2 x 2 checker */
    var i, j;
    for (j = 0; j < h; j += 2)
      for (i = ((j >> 1) & 1) * 2; i < w; i += 4) this.R(x + i, y + j, Math.min(2, w - i), Math.min(2, h - j), c);
  };
  P.vrun = function (x, y0, y1, c) {                   /* a curve's 2 px column, joined to the last one */
    var a = Math.min(y0, y1) & ~1, b = Math.max(y0, y1) & ~1;
    this.R(x & ~1, a, 2, b - a + 2, c);
  };
  P.line = function (x0, y0, x1, y1, c) {              /* 2 x 2 blocks on the 2 px grid */
    x0 = Math.round(x0 / 2); y0 = Math.round(y0 / 2); x1 = Math.round(x1 / 2); y1 = Math.round(y1 / 2);
    var dx = Math.abs(x1 - x0), dy = Math.abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx - dy, e2, n = 0;
    while (n++ < 400) {
      this.R(x0 * 2, y0 * 2, 2, 2, c);
      if (x0 === x1 && y0 === y1) break;
      e2 = 2 * e;
      if (e2 > -dy) { e -= dy; x0 += sx; }
      if (e2 < dx) { e += dx; y0 += sy; }
    }
  };
  P.ell = function (cx, cy, rx, ry, c) {               /* a filled ellipse in 2 px rows */
    var y, yy, hw;
    cx = sn(cx); cy = sn(cy); rx = Math.max(2, rx); ry = Math.max(2, sn(ry));
    for (y = -ry; y < ry; y += 2) {
      yy = (y + 1) / ry;
      hw = sn(rx * Math.sqrt(Math.max(0, 1 - yy * yy)));
      if (hw > 0) this.R(cx - hw, cy + y, hw * 2, 2, c);
    }
  };
  P.poly = function (p, c) {                           /* a filled polygon in 2 px rows; p = [x, y, x, y ...] */
    var n = p.length >> 1, ymin = 1e9, ymax = -1e9, i, j, y, xs, xa, xb, x0, y0, x1, y1;
    for (i = 0; i < n; i++) { ymin = Math.min(ymin, p[i * 2 + 1]); ymax = Math.max(ymax, p[i * 2 + 1]); }
    for (y = sn(ymin); y < ymax; y += 2) {
      xs = [];
      for (i = 0, j = n - 1; i < n; j = i++) {
        x0 = p[j * 2]; y0 = p[j * 2 + 1]; x1 = p[i * 2]; y1 = p[i * 2 + 1];
        if ((y0 <= y + 1) !== (y1 <= y + 1)) xs.push(x0 + (y + 1 - y0) * (x1 - x0) / (y1 - y0));
      }
      xs.sort(function (a, b) { return a - b; });
      for (i = 0; i + 1 < xs.length; i += 2) {
        xa = sn(xs[i]); xb = sn(xs[i + 1]);
        if (xb > xa) this.R(xa, y, xb - xa, 2, c);
      }
    }
  };
  P.text = function (x, y, f, s, c) {
    var F = FONTS[f], i, r, k, ch, row;
    s = String(s); x = Math.round(x); y = Math.round(y);
    for (i = 0; i < s.length; i++) {
      ch = s.charCodeAt(i);
      if (ch < 32 || ch > 126) ch = 63;
      ch -= 32;
      for (r = 0; r < F.h; r++) {
        row = F.d[ch * F.h + r];
        if (!row) continue;
        for (k = 0; k < F.w; k++) if (row & (128 >> k)) this.px(x + k, y + r, c);
      }
      x += F.w;
    }
    return x;
  };
  P.tw = function (f, s) { return FONTS[f].w * String(s).length; };
  P.textC = function (x, w, y, f, s, c) { return this.text(x + ((w - this.tw(f, s)) >> 1), y, f, s, c); };
  P.textR = function (x, y, f, s, c) { return this.text(x - this.tw(f, s), y, f, s, c); };
  P.body = function (x, y, w, h, sh) {                 /* the shell's 12 hard bands with the dither */
    var xa = Math.max(x, this.x0), xb = Math.min(x + w, this.x1), ya = Math.max(y, this.y0), yb = Math.min(y + h, this.y1), i, j, b;
    for (j = ya; j < yb; j++) {
      b = clamp(Math.floor(j * 12 / 240), 0, 11);
      for (i = xa; i < xb; i++) this.b[j * W + i] = BAND[b][(i + j) & 1][sh ? 1 : 0];
    }
  };
  P.menu = function (x, y, w, h, nb) {                 /* menu bands with the dither */
    var xa = Math.max(x, this.x0), xb = Math.min(x + w, this.x1), ya = Math.max(y, this.y0), yb = Math.min(y + h, this.y1), i, j, b;
    for (j = ya; j < yb; j++) {
      b = clamp(Math.floor((j - y) * nb / h), 0, 3);
      for (i = xa; i < xb; i++) this.b[j * W + i] = MENUB[b][(i + j) & 1];
    }
  };
  P.box = function (x, y, w, h) {                      /* a menu box: hard drop, black edge, bands, 2 px bevel */
    this.body(x + 4, y + h, w, 4, 1);
    this.body(x + w, y + 4, 4, h - 4, 1);
    this.R(x - 1, y - 1, w + 2, h + 2, C.BLACK);
    this.menu(x, y, w, h, 4);
    this.R(x, y, w, 2, C.BEVHI); this.R(x, y, 2, h, C.BEVHI);
    this.R(x, y + h - 2, w, 2, C.BEVLO); this.R(x + w - 2, y, 2, h, C.BEVLO);
  };
  P.blk = function (a, b, vert, c) { if (vert) this.R(b, a, 2, 2, c); else this.R(a, b, 2, 2, c); };
  /* The blur a sounding string fills, from a0 to a1 along it, base its rest row (or column when vert).
   * pf 0..1: where it was plucked, as a share of its length from a0: the blur is the parallelogram a plucked string
   * sweeps (up at the pluck point, down at its mirror). pf < 0: bowed (two parabolas). soft 0..1 rounds the shape
   * toward the fundamental (a darker string). cE the edge, cF the checker inside. */
  P.band = function (a0, a1, base, pf, amp, vert, cE, cF, soft) {
    var a, u, up, dn, hi, lo, r, s, n = a1 - a0;
    a0 = sn(a0);
    if (n < 4) return;
    for (a = a0; a < a1; a += 2) {
      u = clamp((a - a0 + 1) / n, 0, 1);
      if (pf < 0) { up = dn = 4 * u * (1 - u); }
      else {
        up = tri(u, pf); dn = tri(u, 1 - pf);
        if (soft) { s = Math.sin(Math.PI * u); up += (s - up) * soft; dn += (s - dn) * soft; }
      }
      hi = sn(up * amp); lo = sn(dn * amp);
      for (r = -hi; r <= lo; r += 2) {
        if (r === -hi || r === lo) this.blk(a, base + r, vert, cE);
        else if (((a + r) >> 1) & 1) this.blk(a, base + r, vert, cF);
      }
    }
  };

  /* -------------------------------------------- the pattern that is playing --- */
  /* 16 steps; a step is null or { n: note or [notes], v: velocity 1..127, l: length in steps }. Everything that
   * moves on a mock screen reads this: there is no canned animation. */
  function Sim(pat, bpm) { this.pat = pat; this.bpm = bpm; this.sd = 15 / bpm; }
  Sim.prototype.step = function (t) { return Math.floor(t / this.sd) % 16; };
  Sim.prototype.pos = function (t) { return (t / this.sd) % 16; };
  Sim.prototype.voices = function (t, maxAge) {        /* the notes started in the last maxAge seconds, newest first */
    var out = [], p = Math.floor(t / this.sd), k, s, age, i, ns;
    for (k = 0; k < 64 && p - k >= 0; k++) {
      age = t - (p - k) * this.sd;
      if (age > maxAge) break;
      s = this.pat[(p - k) % 16];
      if (!s) continue;
      ns = s.n instanceof Array ? s.n : [s.n];
      for (i = 0; i < ns.length; i++)
        out.push({ n: ns[i], v: s.v / 127, age: age, gate: (s.l || 1) * this.sd, idx: p - k, st: (p - k) % 16, ci: i, cn: ns.length });
    }
    return out;
  };
  Sim.prototype.vel = function () {                    /* the lane's velocities for the step strip */
    var a = [], i;
    for (i = 0; i < 16; i++) a.push(this.pat[i] ? this.pat[i].v : 0);
    return a;
  };
  function drums(v) {                                  /* a drum lane from 16 velocities */
    var a = [], i;
    for (i = 0; i < 16; i++) a.push(v[i] ? { v: v[i] } : null);
    return a;
  }

  /* ----------------------------------------- the device's strips, as today --- */
  function head(g, h) {
    var t = String(h.track), k = h.track >= 10 ? 26 : 16, x, c, s;
    g.menu(0, 0, 240, 22, 3);
    g.R(0, 22, 240, 2, C.CAP);
    g.R(4, 4, k, 16, C.GLOW);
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
    g.text(236 - g.tw('XS', s), 6, 'XS', s, C.TEXT);
  }
  function knobs(g, k) {                               /* k: { label[4], value[4], unit[4] 0..1 or -1 } */
    var i, x, b, big, lit;
    g.menu(0, 192, 240, 48, 3);
    g.R(0, 192, 240, 2, C.CAP);
    for (i = 0; i < 4; i++) {
      x = i * 60;
      big = g.tw('B', k.value[i]) <= 52;
      if (i) g.R(x, 196, 2, 40, C.BEVHI);
      g.text(x + 6, 197, 'XS', k.label[i], C.MUTED);
      g.text(x + 6, big ? 211 : 213, big ? 'B' : 'XS', k.value[i], C.TEXT);
      if (k.unit[i] >= 0) {
        lit = Math.max(1, Math.round(k.unit[i] * 12));
        for (b = 0; b < 12; b++) g.R(x + 6 + b * 4, 230, 2, 4, b < lit ? C.TEXT : C.CAP);
      }
    }
  }
  function steps(g, s) {   /* s: { step, sel, lane, vel[16], lock[16]?, maybe[16]?, ratch[16]?, runner? } */
    var i, x, sx, on, ph, fill, y = 162;
    g.body(0, 144, 240, 48, 0);
    g.box(4, 146, 232, 42);
    x = g.text(10, 148, 'XS', 'STEP', C.MUTED);
    x = g.text(x + 6, 148, 'XS', s.sel >= 0 ? pad2(s.sel + 1) : '--', s.sel >= 0 ? C.TEXT : C.DIM);
    if (s.lane) g.text(x + 12, 148, 'XS', s.lane, C.TEXT);
    for (i = 0; i < 16; i++) {
      sx = 8 + i * 14; on = s.vel[i] > 0; ph = i === s.step;
      fill = ph ? C.GLOW : s.vel[i] >= 110 ? C.TEXT : C.V2;
      if (on) {
        g.R(sx, y, 12, 16, fill);
        if (s.maybe && s.maybe[i]) g.checker(sx, y, 12, 16, C.BLACK);
        if (s.ratch && s.ratch[i] > 1) g.text(sx + 3, y + 2, 'XS', String(s.ratch[i]), C.BLACK);
      } else {
        g.O(sx, y, 12, 16, ph ? C.GLOW : C.CAP);
      }
      if (ph && on) g.O(sx, y, 12, 16, C.GLOW);
      if (s.lock && s.lock[i]) g.R(sx, 180, 12, 2, C.V3);
      if (i === s.sel) g.R(sx + 2, 183, 8, 2, C.TEXT);
    }
    if (s.runner !== undefined) runner(g, s.runner, 160, 2);
  }
  function runner(g, pos, y, h) {                      /* the playhead as a block that glides along a thin lane */
    var x = 8 + sn(pos * 14), k = g.clipIn(6, y, 228, h);
    g.R(x, y, 12, h, C.GLOW);
    if (x > 218) g.R(x - 224, y, 12, h, C.GLOW);       /* leaving on the right, it comes in on the left */
    g.restore(k);
  }
  function mainFrame(g) { g.body(0, 24, 240, 120, 0); g.box(4, 28, 232, 106); }
  function title(g, t, sub, bank, nb) {
    var x = g.text(10, 32, 'XS', t, C.MUTED), i;
    if (sub) g.text(x + 6, 32, 'XS', sub, C.TEXT);
    for (i = 0; i < nb && nb > 1; i++) g.R(230 - (nb - i) * 6, 36, 4, 4, i === bank ? C.GLOW : C.CAP);
  }

  /* A scene's regions: the device's four strips (and any thinner strip a scene adds), each with its own rate.
   * o: { head(t, v), main(g, t, v), steps(t, v), knobs(t, v), headFn?, stepsFn?, knobsFn?, mainMs?, extra? } */
  function std(o) {
    var regs = [
      { x: 0, y: 0, w: 240, h: 24, ms: 240, draw: function (g, t, v) { (o.headFn || head)(g, o.head(t, v)); } },
      { x: 0, y: 24, w: 240, h: 120, ms: o.mainMs || 80, draw: function (g, t, v) { o.main(g, t, v); } },
      { x: 0, y: 144, w: 240, h: 48, ms: o.stepsMs || 30, key: o.stepsKey, draw: function (g, t, v) { (o.stepsFn || steps)(g, o.steps(t, v)); } },
      { x: 0, y: 192, w: 240, h: 48, ms: 60, draw: function (g, t, v) { (o.knobsFn || knobs)(g, o.knobs(t, v)); } }
    ];
    return { regions: regs.concat(o.extra || []) };
  }

  /* ---------------------------------------------------------------- mount --- */
  var SCENES = {};
  function mount(canvas, id, vals) {
    var ctx, g = new Gfx(), img, front, scene = null, st = { v: vals || {}, dead: false, raf: 0, t0: 0, warned: false };
    canvas.width = W; canvas.height = H;
    ctx = canvas.getContext('2d');
    img = ctx.createImageData(W, H);
    front = new Uint32Array(img.data.buffer);
    function push(r) {                                 /* one blit: never more than 240 x 120 px */
      var j, a;
      for (j = r.y; j < r.y + r.h; j++) { a = j * W + r.x; front.set(g.b.subarray(a, a + r.w), a); }
      ctx.putImageData(img, 0, 0, r.x, r.y, r.w, r.h);
    }
    function frame(now) {
      var i, r, t, k;
      if (st.dead) return;
      st.raf = requestAnimationFrame(frame);
      if (!scene) {
        if (!SCENES[id]) return;
        scene = SCENES[id]();
        st.t0 = now;
      }
      t = (now - st.t0) / 1000;
      for (i = 0; i < scene.regions.length; i++) {
        r = scene.regions[i];
        if (r.last !== undefined && now - r.last < r.ms) continue;
        r.last = now;
        if (r.key) {                                   /* a strip is pushed only when what it shows has changed */
          k = r.key(t, st.v);
          if (k === r.shown) continue;
          r.shown = k;
        }
        g.clip(r.x, r.y, r.w, r.h);
        try { r.draw(g, t, st.v); } catch (e) {
          if (!st.warned) { st.warned = true; if (window.console) window.console.error('lcd scene ' + id, e); }
        }
        push(r);
      }
    }
    st.raf = requestAnimationFrame(frame);
    return {
      set: function (v) { st.v = v || {}; },
      stop: function () { st.dead = true; cancelAnimationFrame(st.raf); }
    };
  }

  window.R10LCD = {
    W: W, H: H, C: C, TH: TH, Sim: Sim, drums: drums, std: std, mount: mount,
    add: function (id, fn) { SCENES[id] = fn; },
    has: function (id) { return !!SCENES[id]; },
    head: head, knobs: knobs, steps: steps, runner: runner, mainFrame: mainFrame, title: title,
    pk: pk, mixc: mixc, sn: sn, clamp: clamp, lerp: lerp, tri: tri, pad2: pad2, pct: pct, ms: ms, hz: hz, t60: t60
  };
})();
