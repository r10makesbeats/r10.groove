// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 r10makesbeats
// A store-only ZIP written as it goes (WAVs do not compress): entries are added one at a time and handed to a sink,
// so an export of many stems never sits in memory whole. ZIP64 records only where an offset passes 4 GiB (a long
// export of all 64 patterns can). Names in UTF-8. The CRC-32 comes with each entry (the worker takes it).
//   const z = createZip(sink);          // sink: { write(Uint8Array): Promise|void }
//   await z.add("a/b.wav", bytes, crc); ... await z.finish();
//   fileSink(writable) (showSaveFilePicker's stream), blobSink() (.blob() at the end)
import { crc32 } from "./dump.js";

const enc = new TextEncoder();
const MAX32 = 0xFFFFFFFF;

function dos(d) {
  const y = Math.max(1980, d.getFullYear());
  return [(d.getHours() << 11) | (d.getMinutes() << 5) | (d.getSeconds() >> 1),
    ((y - 1980) << 9) | ((d.getMonth() + 1) << 5) | d.getDate()];
}

class W {                              // a little-endian byte writer
  constructor(n) { this.b = new Uint8Array(n); this.v = new DataView(this.b.buffer); this.o = 0; }
  u16(x) { this.v.setUint16(this.o, x, true); this.o += 2; return this; }
  u32(x) { this.v.setUint32(this.o, x >>> 0, true); this.o += 4; return this; }
  u64(x) { this.u32(x % 2 ** 32); this.u32(Math.floor(x / 2 ** 32)); return this; }
  bytes(a) { this.b.set(a, this.o); this.o += a.length; return this; }
}

export function createZip(sink, when = new Date()) {
  const [time, date] = dos(when);
  const dir = [];
  let at = 0, chain = Promise.resolve();
  const put = (a) => { at += a.length; return sink.write(a); };
  return {
    // entries are written in the order add() is called (each waits for the one before)
    add(name, data, crc = crc32(data)) {
      chain = chain.then(async () => {
        const n = enc.encode(name);
        if (data.length > MAX32) throw new Error("zip: a file over 4 GiB");
        const h = new W(30 + n.length).u32(0x04034b50).u16(10).u16(0x0800).u16(0).u16(time)
          .u16(date).u32(crc).u32(data.length).u32(data.length).u16(n.length).u16(0).bytes(n);
        dir.push({ n, crc, size: data.length, off: at });
        await put(h.b);
        await put(data);
      });
      return chain;
    },
    finish() {
      chain = chain.then(async () => {
        const cdStart = at;
        for (const e of dir) {
          const big = e.off > MAX32;
          const c = new W(46 + e.n.length + (big ? 12 : 0)).u32(0x02014b50).u16(big ? 45 : 10).u16(big ? 45 : 10)
            .u16(0x0800).u16(0).u16(time).u16(date).u32(e.crc).u32(e.size).u32(e.size).u16(e.n.length)
            .u16(big ? 12 : 0).u16(0).u16(0).u16(0).u32(0).u32(big ? MAX32 : e.off).bytes(e.n);
          if (big) c.u16(0x0001).u16(8).u64(e.off);
          await put(c.b);
        }
        const cdSize = at - cdStart, z64 = cdStart > MAX32 || at > MAX32 || dir.length > 0xFFFF;
        if (z64) {
          const recAt = at;
          await put(new W(56).u32(0x06064b50).u64(44).u16(45).u16(45).u32(0).u32(0).u64(dir.length)
            .u64(dir.length).u64(cdSize).u64(cdStart).b);
          await put(new W(20).u32(0x07064b50).u32(0).u64(recAt).u32(1).b);
        }
        await put(new W(22).u32(0x06054b50).u16(0).u16(0).u16(Math.min(dir.length, 0xFFFF))
          .u16(Math.min(dir.length, 0xFFFF)).u32(Math.min(cdSize, MAX32)).u32(z64 ? MAX32 : cdStart).u16(0).b);
      });
      return chain;
    },
  };
}

// the bytes into a file the user picked (showSaveFilePicker's FileSystemWritableFileStream)
export const fileSink = (writable) => ({ write: (a) => writable.write(a), close: () => writable.close(),
  abort: () => writable.abort() });

// the bytes into Blobs (the browser may keep big ones on disk): blob() at the end
export function blobSink() {
  const parts = [];
  let small = [], n = 0;
  const flush = () => { if (small.length) { parts.push(new Blob(small)); small = []; n = 0; } };
  return {
    write(a) {
      if (a.length > 65536) { flush(); parts.push(new Blob([a])); } else { small.push(a); n += a.length; if (n > 1 << 20) flush(); }
    },
    close() { flush(); },
    abort() { parts.length = 0; small = []; },
    blob() { flush(); return new Blob(parts, { type: "application/zip" }); },
  };
}
