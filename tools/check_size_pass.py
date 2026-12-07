#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""What the flash pass (tools/size_pass.py) left alone, checked on two device builds of the same tree: one with the
pass off, one with it on (tools/check_size_pass.sh makes both and calls this).

    check_size_pass.py OFF_DIR ON_DIR      (OFF_DIR: the outputs kept of a SIZE_PASS=off build; ON_DIR: app/build)

It compares the code the compiler made, function by function, in the units' object files: a function's bytes and its
relocations (where it refers to another symbol, and to which). That is the code before the linker gave it an address,
so "the same" means the same instructions with the same registers, wherever the function ended up in the flash.

Checked (each one fails the run):
 1. the pass ran on every unit (build/size_pass.json: none copied through unchanged);
 2. RAM code: every function in a section of its own (.app_ram, .ram_text, the second core's) is the same in every
    unit, the linked RAM image has the same length, and where its bytes differ a relocation of a RAM function says
    so (an address of something in the flash or the RAM that moved);
 3. every function the pass promised to leave as it was (the plan's "same": each function of the audio path with a
    loop that is not a note event's, all those call by name, all RAM code reaches) is the same, and so is every
    function of the unity build that the audio path reaches (the interrupts, the render's glue). In the o2 units
    "the same" is to the byte. In the unity build it has one allowance, counted in the output: the cold pass
    changes which functions share a helper, so the compiler packs the unity build's static variables in another
    order, and code that reads them carries other offsets (`[r1+124]` for `[r1+120]`). Such a function (RAM code of
    the unity build too: then its length must be the same as well) must have, in the linked
    listing, the same instructions on the same registers in the same order, numbers aside (an offset cannot be told
    from another constant there, so no number is compared in these functions); a function whose instructions only
    changed places (an offset small enough to share a word with its neighbour) is named;
 4. the hot functions tools/target_budget.py counts (its REPORT) are the same;
 5. with the optimiser's output beside the objects (FM1B_OPT_IR=1): no call of a shared maths copy has only
    constants for arguments (inline, the compiler worked such a call out itself).
 6. a function of the audio path that changed and has a loop is an event function (it is handed a note: a note-on or
    a control hook, whose loops are not sample loops). They are named, for a reader to look over.

What this does not prove: speed (the same loops in a flash image laid out differently still miss the cache
differently: the device bench says); that the changed note-on and control code makes the same numbers (the host
comparison does, tools/check_size_pass_host.sh); anything about a build of another tree."""
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import size_pass                      # noqa: E402
import target_budget                  # noqa: E402

OWN = (".app_ram", ".ram_text", ".c1_text")       # sections of code that does not run from the flash in place


class Elf:
    """an ELF32 little-endian file: sections, symbols, relocations"""

    def __init__(self, path):
        d = self.d = open(path, "rb").read()
        if d[:6] != b"\x7fELF\x01\x01":
            raise SystemExit(f"check_size_pass: {path}: not a 32-bit little-endian ELF file")
        shoff, = struct.unpack_from("<I", d, 32)
        shentsize, shnum, shstr = struct.unpack_from("<HHH", d, 46)
        self.sh = []
        for i in range(shnum):
            name, typ, flags, addr, off, size, link, info, _, ent = struct.unpack_from("<10I", d, shoff + i * shentsize)
            self.sh.append(dict(i=i, name_off=name, type=typ, flags=flags, addr=addr, off=off, size=size, link=link,
                                info=info, entsize=ent))
        for s in self.sh:
            s["name"] = self.str(self.sh[shstr], s["name_off"])
        self.syms = []
        for s in self.sh:
            if s["type"] == 2:
                for k in range(s["size"] // 16):
                    nm, val, sz, info, _, shndx = struct.unpack_from("<IIIBBH", d, s["off"] + 16 * k)
                    self.syms.append(dict(name=self.str(self.sh[s["link"]], nm), value=val, size=sz, type=info & 15,
                                          shndx=shndx))

    def str(self, st, off):
        o = st["off"] + off
        return self.d[o:self.d.index(b"\0", o)].decode("latin1")

    def data(self, s):
        return b"\0" * s["size"] if s["type"] == 8 else self.d[s["off"]:s["off"] + s["size"]]

    def relocs(self):
        """{section index: [(offset, type, target, addend)]}"""
        out = {}
        for s in self.sh:
            if s["type"] not in (4, 9):
                continue
            n = 12 if s["type"] == 4 else 8
            for k in range(s["size"] // n):
                off, info = struct.unpack_from("<II", self.d, s["off"] + n * k)
                add = struct.unpack_from("<i", self.d, s["off"] + n * k + 8)[0] if n == 12 else 0
                y = self.syms[info >> 8]
                tgt = y["name"] or ("section " + self.sh[y["shndx"]]["name"] if y["shndx"] < len(self.sh) else "?")
                out.setdefault(s["info"], []).append((off, info & 0xFF, tgt, add))
        return out


def functions(path):
    """{name: (bytes, relocations, section name)} of an object's functions"""
    e = Elf(path)
    rel = e.relocs()
    out = {}
    for y in e.syms:
        if y["type"] == 2 and y["size"] and y["shndx"] < len(e.sh):
            s = e.sh[y["shndx"]]
            lo, hi = y["value"], y["value"] + y["size"]
            r = tuple(sorted((o - lo, t, n, a) for o, t, n, a in rel.get(s["i"], []) if lo <= o < hi))
            if y["name"] in out:
                raise SystemExit(f"check_size_pass: {path}: two functions named {y['name']}")
            out[y["name"]] = (e.data(s)[lo:hi], r, s["name"])
    return out


INSN = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*(.*)$")


class Listing:
    """a linked build's listing by address, and its symbols: a function's instructions as text, with what may differ
    between two builds of the same code taken out (where things are: a memory operand's offset, an address)"""

    def __init__(self, folder):
        elf = [f for f in os.listdir(folder) if f.endswith(".elf")]
        dis = [f for f in os.listdir(folder) if f.endswith(".dis")]
        if len(elf) != 1 or len(dis) != 1:
            raise SystemExit(f"check_size_pass: {folder}: one .elf and one .dis wanted")
        self.elf = Elf(os.path.join(folder, elf[0]))
        self.at = {}
        for y in self.elf.syms:
            if y["type"] == 2 and y["size"]:
                self.at.setdefault((y["name"], y["size"]), set()).add(y["value"])
        self.text = {}
        with open(os.path.join(folder, dis[0]), errors="replace") as f:
            for ln in f:
                m = INSN.match(ln)
                if m:
                    self.text[int(m.group(1), 16)] = m.group(3).strip()

    def shape(self, name, size):
        """the function's instructions with every number taken out (registers stay: r12 is a name); "" when the
        link dropped it (nothing calls it), None when the name and size do not say which function it is"""
        at = self.at.get((name, size), ())
        if len(at) != 1:
            return None if at else ""
        lo = next(iter(at))
        out = []
        for a in range(lo, lo + size, 2):
            t = self.text.get(a)
            if t is None:
                continue
            t = re.sub(r"call -?\d+ <([A-Za-z_][\w.$]*)(?:\+0x[0-9A-Fa-f]+)? : [0-9a-f]+ >", r"call \1", t)
            t = re.sub(r"<[^>]*>|#", "", t)       # (where an address points; the mark of two sharing a word)
            t = re.sub(r"(?<![A-Za-z_0-9])-?(?:0x[0-9A-Fa-f]+|\d+)", "N", t)
            out.append(re.sub(r"\s+", " ", t).strip())
        return out


def main(argv):
    if len(argv) != 3:
        raise SystemExit(__doc__)
    off, on = argv[1], argv[2]
    bad = []

    def fail(msg):
        bad.append(msg)
        print("  FAIL " + msg)

    # 1. the pass's own report
    state = size_pass.load_json(os.path.join(on, "size_pass.json")) or {}
    plan = size_pass.load_json(os.path.join(on, "size_pass.cache.json")) or {}
    summ = state.get("summary")
    if not summ or state.get("mode") != "all" or plan.get("key") != state.get("key") or plan.get("error"):
        raise SystemExit("check_size_pass: FAILED: the build in " + on + " has no whole report of the pass "
                         "(build/size_pass.json): was it built with SIZE_PASS set, or without ir_pass?")
    if summ["failed"]:
        fail(f"{len(summ['failed'])} units went through the pass unchanged: {', '.join(summ['failed'])}")
    else:
        print(f"  ok   the pass ran on all {summ['units']} units: {summ['marked']} functions built for size, "
              f"{summ['moved']} maths calls moved, {summ['kept']} left inline for a constant")
    off_state = size_pass.load_json(os.path.join(off, "size_pass.json")) or {}
    if off_state.get("mode") != "off":
        raise SystemExit("check_size_pass: FAILED: " + off + " is not a SIZE_PASS=off build")

    # 2-4. the objects, a unit at a time
    hot = set()
    for row in target_budget.REPORT:
        hot.update(row[2])
        if isinstance(row[4], tuple):
            hot.update(row[4])
    ram_n = kept_n = moved_n = 0
    la, lb = Listing(off), Listing(on)
    moved_ram = []                    # RAM functions that differ only in where their data is
    swapped = []                      # unity functions with the same instructions in another order
    changed = {}                      # name -> unit, every function whose code differs
    relocs_at = {}                    # a RAM function's name -> its relocations' offsets (for the linked image)
    hot_seen = set()
    for label in sorted(state["units"]):
        unit = "" if label == "unity" else label
        obj = "unity.o" if not unit else os.path.join("o2", "_".join(unit[:-2].split("/")) + ".o")
        A, B = functions(os.path.join(off, obj)), functions(os.path.join(on, obj))
        cold = set(plan["cold"][unit])
        keep = set(plan["same"][unit]) - cold
        if not unit or unit == size_pass.GM_UNIT:
            keep |= set(plan["audio"][unit])
        for name in sorted(set(A) | set(B)):
            a, b = A.get(name), B.get(name)
            if unit.startswith(size_pass.DEV):   # (0.4.3: the pass puts a dev unit's code after the constants, in
                a, b = (x and x[:2] + (size_pass.DEV_SECTION,) for x in (a, b))   # a section of its own: same code)
            own = (a or b)[2].startswith(OWN)
            if a and own:
                ram_n += 1
                relocs_at.setdefault(name, []).append((len(a[0]), [r[0] for r in a[1]]))
            if a == b:
                kept_n += name in keep
                hot_seen.add(name) if name in hot else None
                continue
            why = ("RAM code" if own else "one of the budget's hot functions" if name in hot
                   else "a function the pass keeps" if name in keep else None)
            if why and not own and not (a and b):
                continue              # (a kept helper with a copy of its own in one build only: a cold caller no
                # longer builds it in, or the other way round; the kept functions that call it are compared themselves)
            if why and not unit:      # the unity build: its static data moved (see the top)
                sa, sb = la.shape(name, len(a[0])), lb.shape(name, len(b[0]))
                same_refs = [r[:3] for r in a[1]] == [r[:3] for r in b[1]]
                if sa == "" and sb == "":         # (in neither image)
                    continue
                if sa and sa == sb and same_refs and len(a[0]) == len(b[0]):
                    moved_n += 1
                    kept_n += name in keep
                    if own:
                        moved_ram.append((name, len(a[0])))
                    continue
                if sa and sb and sorted(sa) == sorted(sb) and not own and name not in hot:
                    swapped.append(name)
                    kept_n += name in keep
                    continue
            changed[name] = unit
            if why:
                what = ("is only in the build with the pass" if not a else "is only in the build without the pass"
                        if not b else f"differs ({len(a[0])} -> {len(b[0])} B)" if a[0] != b[0]
                        else "differs in what it refers to")
                fail(f"{label}: {name} ({why}) {what}")
    if not any(m.startswith(("unity", "src/")) and "RAM code" in m for m in bad):
        print(f"  ok   RAM code: {ram_n} functions in sections of their own, the same in both builds")
    if not any("the pass keeps" in m for m in bad):
        print(f"  ok   {kept_n} functions the pass keeps (loops and all they call by name, the unity build's "
              f"audio-path code) are the same: to the byte, but {moved_n} of the unity build's that read its static "
              f"variables at other offsets (the same instructions and registers, numbers not compared)"
              + (f", and {len(swapped)} with the same instructions in another order: {', '.join(swapped)}"
                 if swapped else ""))
    if not any("hot functions" in m for m in bad):
        print(f"  ok   the budget's hot functions ({len(hot_seen)} of tools/target_budget.py's that have code of "
              f"their own) are the same")

    # 2. the linked RAM image: the same length; a byte that differs is under a relocation of a RAM function
    ra, rb = (open(os.path.join(d, "ramtext.bin"), "rb").read() for d in (off, on))
    if len(ra) != len(rb):
        fail(f"the RAM code's image is {len(ra)} B without the pass, {len(rb)} B with it")
    else:
        elf = [f for f in os.listdir(on) if f.endswith(".elf")]
        e = Elf(os.path.join(on, elf[0]))
        rt = next(s for s in e.sh if s["name"] == ".ram_text")
        cover = bytearray(len(rb))
        for y in e.syms:
            if y["type"] == 2 and y["size"] and rt["addr"] <= y["value"] < rt["addr"] + rt["size"]:
                for size, offs in relocs_at.get(y["name"], []):
                    if size == y["size"]:
                        for o in offs:            # (an instruction with an address in it: at most 8 bytes)
                            p = y["value"] - rt["addr"] + o
                            cover[p:p + 8] = b"\1" * len(cover[p:p + 8])
                if (y["name"], y["size"]) in moved_ram:   # (the same instructions, other data offsets: seen above)
                    p = y["value"] - rt["addr"]
                    cover[p:p + y["size"]] = b"\1" * y["size"]
        diff = [i for i in range(len(ra)) if ra[i] != rb[i]]
        stray = [i for i in diff if not cover[i]]
        if stray:
            fail(f"the RAM code's image differs at {len(stray)} bytes no relocation explains (first at {stray[0]:#x})")
        else:
            print(f"  ok   the RAM code's image: {len(rb)} B both, {len(diff)} bytes differ, all of them addresses "
                  f"(under a relocation of a RAM function, or in a unity RAM function checked above)")

    # 5. a shared maths copy called with constants only
    opt = sorted(f for f in os.listdir(os.path.join(on, "o2")) if f.endswith(".opt.ll"))
    if len(opt) < summ["units"] - 1:
        print("  note no optimised IR beside the objects (FM1B_OPT_IR=1): constant-only calls of the shared maths "
              "not looked for")
    else:
        lost = []
        for f in opt:
            for i, ln in enumerate(open(os.path.join(on, "o2", f)), 1):
                m = re.search(r"call [^@]*@(gm_\w+)\(([^)]*)\)", ln)
                if m and "%" not in m.group(2) and "@" not in m.group(2):
                    lost.append(f"{f}:{i} {m.group(1)}({m.group(2)})")
        if lost:
            fail(f"{len(lost)} calls of a shared maths copy with only constants (the compiler folded these when "
                 f"they were inline): " + "; ".join(lost[:6]))
        else:
            print("  ok   no call of a shared maths copy has only constants for arguments")

    # for the reader: what changed and has a loop (the listing's backward branches, as the budget finds them)
    dis = [f for f in os.listdir(off) if f.endswith(".dis")]
    if dis:
        fns = target_budget.functions(os.path.join(off, dis[0]))
        cold_all = {f for fs in plan["cold"].values() for f in fs}
        loops = sorted(n for n in changed if n in fns and fns[n] and target_budget.loops(fns[n]))
        audio = [n for n in loops if n in plan["audio"][changed[n]]]
        held = [n for n in loops if n not in cold_all and n not in audio]
        stray = [n for n in audio if n not in plan["event"][changed[n]]]
        if stray:
            fail(f"changed, on the audio path, with a loop, and no event function: {', '.join(stray)}")
        print(f"  {'FAIL' if stray else 'ok  '} {len(changed)} functions changed; {len(loops)} of them have a loop: "
              f"{len(loops) - len(audio) - len(held)} built for size (the main loop's), {len(held)} kept at their "
              f"level for the render lock ({', '.join(held) or 'none'}: a helper they shared with code built for "
              f"size is a call now), and {len(audio)} on the audio path, all event functions (note-ons, control "
              f"hooks and their helpers):")
        for i in range(0, len(audio), 8):
            print("         " + ", ".join(audio[i:i + 8]))
    if bad:
        print(f"check_size_pass: FAILED ({len(bad)})")
        return 1
    print("check_size_pass: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
