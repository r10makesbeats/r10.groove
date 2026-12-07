#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""The flash pass (0.3.4; docs/DESIGN.md § RAM and flash): r10.groove's pass over each unit's LLVM IR before its code
is made. app/fm1.toml names it as `ir_pass`; fm1-base's tools/build.py compiles unity.c and every o2 unit to
unoptimised IR first, then calls, a unit at a time,

    size_pass.py IN.ll OUT.ll [UNIT]        (UNIT: the o2 unit's path relative to app/; none for the unity build)

and makes the unit's code from OUT.ll at the unit's own level. It changes nothing a player hears: the same C
functions run with the same arguments, only where their code sits and how the cold ones are optimised.

1. The cold pass. Every function that no audio-path root reaches gets `minsize optsize`: the main loop's code (the
   control map, the editor's pattern operations, the store, the transfer, the screen) is smaller and a little slower,
   the render's is built as before. The roots: app_render, the second core's job, the hooks the render calls
   through, every C function the assembly entries call (the interrupts, the second core's main, the fault path:
   read off the build's assembled objects and the IR's own asm blocks, so a new interrupt is a root by itself), the
   overload and panic paths, and every function whose address the code hands on or stores (a callback may be called
   from anywhere). Kept at their level too, though not the audio path's: what runs while the render is
   held off (a function that takes the render lock, and all that is called between the take and the give: a paste,
   an unpack, a quantise must not hold the audio interrupt longer), and the pattern's pack. Reachability follows
   every reference, tables included, over the whole program: all the units' IR exists before the first call, the
   graph is built once a build and cached beside the build's outputs, keyed by every input's hash. Never marked: an
   alwaysinline function, a function in a section of its own (RAM code, the second core's), the shared maths module.

2. The maths pass (o2 units only). fastmath.h's functions are static inline, so each use carries a copy of the
   polynomial: a note-on or a control hook with ten of them is mostly copies. A call of one of the big ones goes
   out of line, to the one shared copy in voice/gmath.c (fm_exp2f -> gm_exp2f), only when all of these hold:
     - its function is not kept (below),
     - its basic block is in no loop of its function,
     - no argument is a constant (inline, such a call folds away at compile time: it stays inline).
   Kept, whole: every audio-path function with a loop, and all it calls by name, through any number of functions
   and across the units; all that the loop of an event function calls; RAM code (any function in a section of its
   own) and all it reaches; what the cold pass keeps at its level for the lock. Why whole functions: moving the
   set-up maths of a function with a sample loop does not touch the loop's source, but the compiler then lays the
   function out and gives out its registers anew (measured on the 0.3.4 tree: hardly one sample loop of the render
   functions came out as the same code; sub_render's went from 85, 118, 99 and 72 instructions to 92, 129, 111 and
   67), and a callee may be built into its caller. The one kind of
   function with a loop that the pass does change is an event function: one that is handed a note (EVENT below: the
   engines' note-on and control hooks, and the helpers they pass the note to), called once a note-on or a control
   tick, so its loops are not sample loops.
   A helper changed in place is also called with constants in places: those calls go to a copy of the helper as it
   was (NAME__fold), which folds as before. A forced-inline helper that kept code uses too is not changed: the
   calls from code the pass may change go to a copy of it with the maths out of line (NAME__gm).

It fails closed: a unit it cannot read exactly as it expects is copied through unchanged, with a loud warning that
names it; if the whole-program graph cannot be built, every unit is. The last unit's call prints one summary line and
build/size_pass.json keeps the numbers (tools/check_size_pass.sh reads it and fails on a unit passed through; it
also proves on the built code what this text promises).

SIZE_PASS in the environment, for measuring and for the check only: "off" copies every unit through (the build is
then the same as one without the pass), "cold" / "maths" run one of the two. Unset: both.
SIZE_PASS_PLAN=FILE: a device build's plan (its build/size_pass.cache.json) applied to this unit as it is, no program
read: tools/check_size_pass_host.sh runs the host renderer's IR through the pass that way, to hear what it changes.
Python 3.8+, standard library only (the release builder runs it with its own python3, without a network)."""
import glob
import hashlib
import json
import os
import re
import struct
import sys

# fastmath.h's functions with a body worth a call (the one-liners stay inline everywhere)
BIG = ("fm_exp2f", "fm_expf", "fm_log2f", "fm_logf", "fm_powf", "fm_db2lin", "fm_tanhf", "fm_sinf", "fm_cosf",
       "fm_tanf", "fm_sin_turns", "fm_sqrtf", "fm_rsqrtf", "fm_sin_pi", "fm_exp2_nf", "fm_wrap_pi")
GM_ARGS = {"fm_powf": "float, float", "fm_exp2_nf": "i32, float"}       # (the rest: one float)
GM_UNIT = "src/voice/gmath.c"         # the shared copies: never given to the maths pass, never built for size
DEV = "src/dev/"                      # the dev units (0.4.3, app/fm1.toml): what they reach elsewhere does not count,
# and their code goes after the program's constants: fm1-base's script lays the flash out as every unit's code, then
# every unit's constants (device/app_packed.ld: *(.text*) *(.rodata*)), so a dev unit's code among the code would move
# every table (the wavetables, the fonts, the parameters) by its size. In a section the constants' rule takes, last
# because the dev units are the last ones linked, it moves nothing: a dev build and a release read their tables at
# the same addresses too. (Code in a .rodata section: the flash runs it in place as any other; the build's listing
# and checks cover the whole .text output section)
DEV_SECTION = ".rodata.zz_dev_code"
# .. and their constants (the strings above all) in one of their own: in the shared pool of strings the linker builds
# (.rodata.str*, placed where the first unit's are, its order the linker's), they would move the other units' constants
DEV_CONST = ".rodata.zz_dev_const"
# audio-path roots by name (every one must exist, or nothing is marked: a rename must not turn hot code cold).
# app_init.HK is app.c's core_hooks_t: the render calls the platform through it
ROOTS = ("app_render", "core_job", "app_init.HK", "app_overload", "app_panic")
# .. and the platform's own memcpy and memset: the compiler calls them for a struct copy or a cleared array where the
# IR names neither, in audio code too, so they are roots by name (0.3.6) and not by the luck of an audio function
# that spells one out
ROOTS += ("memcpy", "memset")
# not the audio path's, but kept at its level all the same (with all it reaches): the pattern's pack runs on every
# edit (the undo mark) and every pattern change, a whole pattern each time
FAST = ("pattern_pack",)
# the cold pass on the unity build (the platform, app.c, the UI): 5.4 KB on 0.3.4. It makes the compiler pack that
# build's static variables in another order, so its interrupt code reads them at other offsets (the same instructions:
# tools/check_size_pass.py). False: the unity build's object comes out byte for byte as without the pass
COLD_UNITY = True
BOOT = ("fm1_cstart",)                # what the assembly calls that is not an audio path: the start, the main loop
ASM_OBJS = ("crt0.o", "fm1_vec.o", "fm1_isr.o", "fm1_cpu1.o")           # (and asm_*.o, an app's own)
# the render lock's helpers: what is called between a take and a give runs with the audio interrupt held off, so it
# keeps its speed. core.c's own pair (it must be there), and the pair core.h hands to the rest
LOCK_UNIT, LOCK_OWN = "src/core/core.c", ("L", "U")
LOCK_API = ("core_lock", "core_unlock")
# an event function: one that is handed a note (engines/engine.h engine_note_t: the contract's note-on and control
# hooks, and the helpers they pass the note to). It runs once a note-on or a control tick, never a sample, so a loop
# in it is no sample loop
EVENT = "%struct.engine_note_t*"

NAME = r'@("[^"]+"|[\w.$]+)'
NAME_RE = re.compile(NAME)
DEFINE_RE = re.compile(r"^define\s[^@]*" + NAME + r"\(")
GLOBAL_RE = re.compile(r"^" + NAME + r" = ")
LABEL_RE = re.compile(r"^; <label>:([\w.]+):|^([\w.$-]+):(?:\s|$)")
ATTR_RE = re.compile(r"^attributes #(\d+) = \{(.*)\}\s*$")
TARGET_RE = re.compile(r"label %([\w.$-]+)")
LOCAL_RE = re.compile(r"%[\w.$-]+")
TERMINATORS = ("ret ", "br ", "switch ", "unreachable", "ret\t")


class Unreadable(Exception):
    """the IR is not in the shape this script knows: the unit goes through unchanged"""


def unq(name):
    return name[1:-1] if name.startswith('"') else name


class Fn:
    __slots__ = ("name", "start", "end", "line", "internal", "section", "attrs", "blocks", "succ")


class Unit:
    """one unit's IR, read: its lines, functions (with their blocks and branches), globals and references"""

    def __init__(self, text):
        self.lines = lines = text.split("\n")
        self.fns = {}                 # name -> Fn, in file order
        self.globals = {}             # name -> line index (definitions only)
        self.internal = set()
        self.declared = set()
        self.asm_calls = set()
        groups = {}
        cur = blk = None
        in_switch = False
        for i, ln in enumerate(lines):
            if cur is None:
                if ln.startswith("define "):
                    m = DEFINE_RE.match(ln)
                    if not m or not ln.rstrip().endswith("{"):
                        raise Unreadable(f"line {i + 1}: a define this script cannot read")
                    cur = Fn()
                    cur.name, cur.start, cur.line = unq(m.group(1)), i, ln
                    cur.internal = bool(re.match(r"define (internal|private) ", ln))
                    s = re.search(r' section "([^"]*)"', ln)
                    cur.section = s.group(1) if s else None
                    cur.blocks, cur.succ, blk = {"": []}, {"": set()}, ""
                    if cur.name in self.fns:
                        raise Unreadable(f"line {i + 1}: {cur.name} defined twice")
                    self.fns[cur.name] = cur
                    if cur.internal:
                        self.internal.add(cur.name)
                elif ln.startswith("declare "):
                    m = NAME_RE.search(ln)
                    if m:
                        self.declared.add(unq(m.group(1)))
                elif ln.startswith("module asm "):
                    m = re.search(r'(?:\\09|[\s"])call\s+([A-Za-z_][\w.$]*)', ln)   # (a tab is written \09)
                    if m:
                        self.asm_calls.add(m.group(1))
                elif ln.startswith("attributes #"):
                    m = ATTR_RE.match(ln)
                    if not m:
                        raise Unreadable(f"line {i + 1}: an attribute group this script cannot read")
                    groups[m.group(1)] = set(re.findall(r'"[^"]*"(?:="[^"]*")?|[\w]+', m.group(2)))
                else:
                    m = GLOBAL_RE.match(ln)
                    if m:
                        rest = ln[m.end():]
                        if not re.match(r"(?:[a-z_]+ )*(external|extern_weak) ", rest):
                            g = unq(m.group(1))
                            self.globals[g] = i
                            if re.match(r"(internal|private) ", rest):
                                self.internal.add(g)
                continue
            if ln == "}":
                cur.end = i
                cur = None
                continue
            if ln.startswith("define ") or ln.startswith("}"):
                raise Unreadable(f"line {i + 1}: a function inside {cur.name}, or its end not alone on a line")
            m = LABEL_RE.match(ln)
            if m:
                blk = m.group(1) or m.group(2)
                if blk in cur.blocks:
                    raise Unreadable(f"line {i + 1}: block {blk} twice in {cur.name}")
                cur.blocks[blk], cur.succ[blk] = [], set()
                in_switch = False
                continue
            s = ln.strip()
            if not s or s.startswith(";"):
                continue
            cur.blocks[blk].append(i)
            if s.startswith(("indirectbr", "invoke ", "callbr ", "catchswitch", "resume ")) or "blockaddress(" in s:
                raise Unreadable(f"line {i + 1}: control flow this script does not follow, in {cur.name}")
            if s.startswith(("br ", "switch ")) or in_switch:
                cur.succ[blk].update(TARGET_RE.findall(s))
                if s.startswith("switch "):
                    in_switch = not s.endswith("]")
                elif in_switch and s.startswith("]"):
                    in_switch = False
        if cur is not None:
            raise Unreadable(f"{cur.name} has no end")
        for f in self.fns.values():
            f.attrs = set()
            for g in re.findall(r" #(\d+)", f.line[f.line.index("("):]):
                if g not in groups:
                    raise Unreadable(f"{f.name}: attribute group #{g} is not in the unit")
                f.attrs |= groups[g]
            for b, idx in f.blocks.items():
                if not idx:
                    raise Unreadable(f"{f.name}: block {b or '(entry)'} is empty")
                last = lines[idx[-1]].strip()
                if not (last.startswith(TERMINATORS) or last == "ret void" or last.startswith("]")):
                    raise Unreadable(f"{f.name}: block {b or '(entry)'} does not end in a branch or a return")
                for t in f.succ[b]:
                    if t not in f.blocks:
                        raise Unreadable(f"{f.name}: a branch to %{t}, which is no block of it")

    def refs(self, name):
        """every name a function's body or a global's initialiser mentions"""
        f = self.fns.get(name)
        out = set()
        if f:
            for i in range(f.start + 1, f.end):
                out.update(unq(n) for n in NAME_RE.findall(self.lines[i]))
        elif name in self.globals:
            ln = self.lines[self.globals[name]]
            out.update(unq(n) for n in NAME_RE.findall(ln[GLOBAL_RE.match(ln).end():]))
        return out


def loop_blocks(fn):
    """the blocks of a function that are in a cycle of its branches (Tarjan's components, without recursion)"""
    idx, low, onst, st, res, count = {}, {}, set(), [], set(), 0
    for root in fn.blocks:
        if root in idx:
            continue
        idx[root] = low[root] = count
        count += 1
        st.append(root)
        onst.add(root)
        work = [(root, iter(sorted(fn.succ[root])))]
        while work:
            v, it = work[-1]
            for w in it:
                if w not in idx:
                    idx[w] = low[w] = count
                    count += 1
                    st.append(w)
                    onst.add(w)
                    work.append((w, iter(sorted(fn.succ[w]))))
                    break
                if w in onst:
                    low[v] = min(low[v], idx[w])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[v])
                if low[v] == idx[v]:
                    comp = []
                    while True:
                        w = st.pop()
                        onst.discard(w)
                        comp.append(w)
                        if w == v:
                            break
                    if len(comp) > 1 or v in fn.succ[v]:
                        res.update(comp)
    return res


# ---- the whole program: which functions the audio path cannot reach -------------------------------------------------

def elf_undefined(path):
    """the undefined symbols of an ELF32 object (what an assembly unit calls)"""
    d = open(path, "rb").read()
    if d[:6] != b"\x7fELF\x01\x01":
        raise Unreadable(f"{os.path.basename(path)}: not a 32-bit little-endian ELF object")
    shoff, = struct.unpack_from("<I", d, 32)
    shentsize, shnum = struct.unpack_from("<HH", d, 46)
    sh = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    out = set()
    for s in sh:
        if s[1] != 2:                 # SHT_SYMTAB
            continue
        stroff = sh[s[6]][4]
        for k in range(1, s[5] // 16):
            nm, _, _, info, _, shndx = struct.unpack_from("<IIIBBH", d, s[4] + 16 * k)
            if shndx == 0 and nm:
                o = stroff + nm
                out.add(d[o:d.index(b"\0", o)].decode("latin1"))
    return out


def unit_list(build):
    """[(unit name, its IR's path)] in build.py's order: the unity build ("" here), then the o2 units of the
    fm1.toml beside the build folder, its globs expanded as build.py does. From the settings, not from the folder: an
    IR file a removed source left behind is not part of the program"""
    app = os.path.dirname(build)
    try:
        m = re.search(r"^o2\s*=\s*\[(.*?)\]", open(os.path.join(app, "fm1.toml")).read(), re.M | re.S)
    except OSError:
        m = None
    if not m:
        raise Unreadable(f"no fm1.toml with an o2 list beside {build}")
    names = []
    for pat in re.findall(r'"([^"]+)"', m.group(1)):
        hits = sorted(glob.glob(os.path.join(app, pat))) if any(c in pat for c in "*?[") else [os.path.join(app, pat)]
        names += [os.path.relpath(h, app).replace(os.sep, "/") for h in hits]
    out = [("", os.path.join(build, "unity.ll"))]
    out += [(n, os.path.join(build, "o2", "_".join(n[:-2].split("/")) + ".ll")) for n in names]
    for n, path in out:
        if not os.path.exists(path):
            raise Unreadable(f"{n or 'unity'}: no IR at {path}")
    return out


def plan_key(units, build, mode):
    h = hashlib.sha256(open(os.path.abspath(__file__), "rb").read())
    h.update(mode.encode())
    for name, path in units:
        h.update(name.encode() + b"\0" + hashlib.sha256(open(path, "rb").read()).digest())
    for o in asm_objects(build):
        h.update(os.path.basename(o).encode() + b"\0" + hashlib.sha256(open(o, "rb").read()).digest())
    return h.hexdigest()


def asm_objects(build):
    return [os.path.join(build, f) for f in sorted(os.listdir(build))
            if f in ASM_OBJS or (f.startswith("asm_") and f.endswith(".o"))]


def build_plan(units, build):
    """the whole program's plan, by unit: "cold" the functions to build for size, "keep" those the maths pass may not
    change, "same" those of them whose code must come out as without the pass (tools/check_size_pass.py), "audio"
    what the audio path reaches, "fns" / "event" every function / the event functions"""
    U = {}
    for name, path in units:
        try:
            U[name] = Unit(open(path).read())
        except Unreadable as e:
            raise Unreadable(f"{name or 'unity'}: {e}")
    ext = {}                          # an external name -> the unit that defines it
    for name, u in U.items():
        for d in list(u.fns) + list(u.globals):
            if d not in u.internal:
                if d in ext:
                    raise Unreadable(f"{d} is defined in {ext[d] or 'unity'} and in {name or 'unity'}")
                ext[d] = name

    def resolve(unit, sym):
        u = U[unit]
        if sym in u.fns or sym in u.globals:
            return (unit, sym)
        return (ext[sym], sym) if sym in ext else None

    roots, fast = [], []
    for r in ROOTS + FAST:
        hit = [(n, r) for n, u in U.items() if r in u.fns or r in u.globals]
        if len(hit) != 1:
            raise Unreadable(f"the root {r} is defined {len(hit)} times in the program")
        (roots if r in ROOTS else fast).extend(hit)
    asm = set()
    for o in asm_objects(build):
        asm |= elf_undefined(o)
    for u in U.values():
        asm |= u.asm_calls
    asm_roots = sorted(a for a in asm if a in ext and a not in BOOT and a in U[ext[a]].fns)
    if "" in U and not asm_roots:
        raise Unreadable("no interrupt entry found (the assembly objects call no C function of the program)")
    roots += [(ext[a], a) for a in asm_roots]
    # a function whose address the code hands on or stores (a callback: the bench's output hook, a flash function a
    # RAM loop calls through a pointer) may be called from anywhere, the audio path too: a root. (One that only sits
    # in a constant table is reached when the table is)
    direct = re.compile(r"\bcall [^@]*" + NAME + r"\(")
    taken = set()
    for unit, u in U.items():
        for f in u.fns.values():
            for i in range(f.start + 1, f.end):
                names = [unq(n) for n in NAME_RE.findall(u.lines[i])]
                m = direct.search(u.lines[i])
                if m:
                    names.remove(unq(m.group(1)))
                for n in names:
                    t = resolve(unit, n)
                    if t and t[1] in U[t[0]].fns and (t[0] == unit or not unit.startswith(DEV)):   # (a dev unit's
                        taken.add(t)                                     # own only: follow(), below)
    roots += sorted(taken)
    if GM_UNIT in U:
        roots += [(GM_UNIT, f) for f in U[GM_UNIT].fns]
    held, holders = set(), set()      # what a hold calls: roots; the holder: kept as it is (its own loops run
    # inside the hold), but no root: the rest of what it calls is the main loop's
    if LOCK_UNIT in U and not all(n in U[LOCK_UNIT].fns for n in LOCK_OWN + LOCK_API):
        raise Unreadable(f"{LOCK_UNIT}: the render lock's helpers {LOCK_OWN + LOCK_API} are not all there")
    for unit, u in U.items():
        take = "|".join(LOCK_API[:1] + (LOCK_OWN[:1] if unit == LOCK_UNIT else ()))
        give = "|".join(LOCK_API[1:] + (LOCK_OWN[1:] if unit == LOCK_UNIT else ()))
        take_re = re.compile(r"\bcall [^@]*@(?:" + take + r")\(")
        give_re = re.compile(r"\bcall [^@]*@(?:" + give + r")\(")
        for f in u.fns.values():
            if f.name in LOCK_API:    # (core_lock is L and nothing else)
                continue
            on = False
            for i in range(f.start + 1, f.end):
                ln = u.lines[i]
                if take_re.search(ln):
                    on = True
                    holders.add((unit, f.name))
                elif give_re.search(ln):
                    on = False
                elif on:
                    for n in NAME_RE.findall(ln):
                        t = resolve(unit, unq(n))
                        if t and t[1] in U[t[0]].fns and (t[0] == unit or not unit.startswith(DEV)):
                            held.add(t)
    def follow(x, t):
        # (0.4.3) what a dev unit reaches outside itself does not count: the rest of the program comes out the same
        # with and without the dev units' code (a dev build and a release, tools/gen_dev.py), so it sits at the same
        # addresses in both. The dev unit's own code keeps its level by its own paths
        return t is not None and (t[0] == x[0] or not x[0].startswith(DEV))

    def closure(start):
        out, st = set(), list(start)
        while st:
            x = st.pop()
            if x in out:
                continue
            out.add(x)
            for y in U[x[0]].refs(x[1]):
                t = resolve(x[0], y)
                if follow(x, t) and t not in out:
                    st.append(t)
        return out

    audio = closure(roots)            # what the audio path reaches
    seen = closure(roots + fast + sorted(held))   # .. and what else keeps its level
    # for the maths pass: what it may not touch.
    # A function with a loop, and all it calls by name, through any number of functions and across the units: the
    # loop may be a sample loop, the compiler may build a callee into its caller, and a function whose set-up changes
    # gets its loops laid out and its registers given out anew (measured: see the top). Loops of code the audio path
    # cannot reach do not count, and neither do those of an event function (EVENT: handed a note, so called once a
    # note-on or a control tick by the engines' contract): there only what a loop itself calls is kept. A call
    # through a table is not followed (a note-on and a block's render are called that way, once an event or a
    # block), nor one into another unit's event function (no building in across units).
    # And all that RAM code (a function in a section of its own) reaches, tables included
    def event(x):
        return EVENT in U[x[0]].fns[x[1]].line

    st = []
    for x in sorted(audio):
        f = U[x[0]].fns.get(x[1])
        if f is None:
            continue
        lb = loop_blocks(f)
        if lb and not event(x):
            st.append(x)
        elif lb:
            for b in lb:
                for i in f.blocks[b]:
                    for y in NAME_RE.findall(U[x[0]].lines[i]):
                        t = resolve(x[0], unq(y))
                        if follow(x, t) and t[1] in U[t[0]].fns and t != x:
                            st.append(t)
    under = set()
    while st:
        x = st.pop()
        if x in under:
            continue
        under.add(x)
        for y in U[x[0]].refs(x[1]):
            t = resolve(x[0], y)
            if follow(x, t) and t not in under and t[1] in U[t[0]].fns and not (t[0] != x[0] and event(t)):
                st.append(t)
    reach = closure((n, f.name) for n, u in U.items() for f in u.fns.values() if f.section is not None)
    same = {name: sorted(f for f in u.fns if (name, f) in under or (name, f) in reach) for name, u in U.items()}
    # (and what keeps its level for the lock keeps its maths inline: no call added inside a hold)
    keep = {name: sorted(set(same[name]) | {f for f in u.fns if ((name, f) in seen and (name, f) not in audio)
                                                 or (name, f) in holders}) for name, u in U.items()}
    cold = {}
    for name, u in U.items():
        cold[name] = [f.name for f in u.fns.values()
                      if (name, f.name) not in seen and (name, f.name) not in holders
                      and "alwaysinline" not in f.attrs and f.section is None and name != GM_UNIT]
    return {"cold": cold, "keep": keep, "same": same,
            "audio": {name: sorted(f for f in u.fns if (name, f) in audio) for name, u in U.items()},
            "fns": {name: sorted(u.fns) for name, u in U.items()},
            "event": {name: sorted(f.name for f in u.fns.values() if EVENT in f.line) for name, u in U.items()},
            "roots": list(ROOTS) + asm_roots, "fast": list(FAST), "taken": sorted(t[1] for t in taken),
            "held": sorted(h[1] for h in held), "holders": sorted(h[1] for h in holders), "reached": len(seen)}


# ---- one unit --------------------------------------------------------------------------------------------------------

def mark_cold(u, names, lent=False):
    """` minsize optsize` on each named function's define line (after its parameters): the count.
    lent: the plan is another build's (the host comparison): a function it names that is not here is passed over"""
    n = 0
    for name in names:
        f = u.fns.get(name)
        if f is None and lent:
            continue
        if f is None or "alwaysinline" in f.attrs or f.section is not None:
            raise Unreadable(f"{name}: planned cold, but not a plain function of this unit")
        ln = u.lines[f.start]
        j = close_paren(ln, DEFINE_RE.match(ln).end())
        j += re.match(r"(?: local_unnamed_addr| unnamed_addr)?", ln[j:]).end()
        u.lines[f.start] = ln[:j] + " minsize optsize" + ln[j:]
        n += 1
    return n


def close_paren(ln, i):
    """the index after the parenthesis that closes the one before i"""
    d = 1
    while d:
        if i >= len(ln):
            raise Unreadable("a line's parentheses do not close")
        d += (ln[i] == "(") - (ln[i] == ")")
        i += 1
    return i


def split_args(s):
    out, d, a = [], 0, 0
    for i, c in enumerate(s):
        d += (c in "([{<") - (c in ")]}>")
        if c == "," and d == 0:
            out.append(s[a:i].strip())
            a = i + 1
    if s.strip():
        out.append(s[a:].strip())
    return out


# (two spellings of the IR: the device compiler's typed pointers, and a current clang's `ptr` and `noundef`, which the
# host comparison runs through this same script: tools/check_size_pass_host.sh)
PTR = r"(?:(?:float|i32)\*|ptr)"
TAIL = r", align \d+(?:, !tbaa !\d+)?$"
LIFE = r"\s*call void @llvm\.lifetime\.(?:start|end)(?:\.p0)?\(i64 \d+, (?:i8\*|ptr) "


def local_consts(u, f):
    """the values of a function that are plainly constants: a load of a local that is written once, with a literal,
    and never used but to be read (`float sr8 = SR / 8.0f;`). A constant that reaches a call some other way (through a
    struct, a second assignment) is not seen here: tools/check_size_pass.sh lists such calls from the optimiser's
    own output"""
    alloca, uses = {}, {}
    for i in range(f.start + 1, f.end):
        ln = u.lines[i]
        m = re.match(r"\s*(%[\w.$-]+) = alloca (float|i32), align \d+$", ln)
        if m:
            alloca[m.group(1)] = []
            continue
        for v in set(LOCAL_RE.findall(ln)):
            uses.setdefault(v, []).append(i)
    out = set()
    for a in alloca:
        stores, loads, ok = 0, [], True
        for i in uses.get(a, []):
            ln = u.lines[i]
            m = re.match(r"\s*store (?:float|i32) ([^%@,]+), " + PTR + " " + re.escape(a) + TAIL, ln)
            if m:
                stores += 1
                continue
            m = re.match(r"\s*(%[\w.$-]+) = load (?:float|i32), " + PTR + " " + re.escape(a) + TAIL, ln)
            if m:
                loads.append(m.group(1))
                continue
            m = re.match(r"\s*(%[\w.$-]+) = bitcast (?:float|i32)\* " + re.escape(a) + r" to i8\*$", ln)
            if m and all(re.match(LIFE + re.escape(m.group(1)) + r"\)(?: #\d+)?$", u.lines[k])
                         for k in uses.get(m.group(1), []) if k != i):
                continue              # (the markers of where the local lives: no write)
            if re.match(LIFE + re.escape(a) + r"\)(?: #\d+)?$", ln):
                continue
            ok = False
            break
        if ok and stores == 1:
            out.update(loads)
    return out


def is_const(arg, consts):
    if "%" not in arg and "@" not in arg and arg != "ptr null":
        return True
    m = re.match(r"(?:float|i32) (?:noundef )?(%[\w.$-]+)$", arg)
    return bool(m) and m.group(1) in consts


CALL_RE = re.compile(r"\bcall (?:[a-z_]+ )*(float|i32|void) " + NAME + r"\(")


def maths_out(u, keep):
    """the maths pass on a read unit: (calls moved, calls left inline for a constant, helpers copied).
    keep: the functions it may not change (the plan's, see build_plan). A forced-inline helper of theirs that a
    function outside them calls too is copied for that call, not changed."""
    lines, fns = u.lines, u.fns
    keep = set(keep)
    for n, f in fns.items():
        if f.section is not None and n not in keep:
            raise Unreadable(f"{n} has a section of its own, and the plan does not keep it")
        if n.startswith("gm_") or n.endswith(("__gm", "__fold")):
            raise Unreadable(f"{n}: a name this pass makes")
    inloop = {n: {i for b in loop_blocks(f) for i in f.blocks[b]} for n, f in fns.items()}
    free = {n for n in fns if n not in keep and n not in BIG}
    # (a copy only of a helper the compiler must build in wherever it is called: any other might be built into its
    # last caller once the others call the copy, and that caller is one the pass may not change)
    loopfree = {n for n, f in fns.items() if n not in BIG and f.section is None and not inloop[n]
                and "alwaysinline" in f.attrs}
    orig = list(lines)
    consts = {}

    def calls(n):
        """a function's call lines: (line, match, callee, its arguments are constants: any, all)"""
        if n not in consts:
            consts[n] = local_consts(u, fns[n])
        for i in range(fns[n].start + 1, fns[n].end):
            m = CALL_RE.search(orig[i])
            if not m:
                continue
            if len(CALL_RE.findall(orig[i])) != 1:
                raise Unreadable(f"{n}: two calls on one line")
            args = [is_const(a, consts[n]) for a in split_args(orig[i][m.end():close_paren(orig[i], m.end()) - 1])]
            yield i, m, unq(m.group(2)), any(args), bool(args) and all(args)

    # the helpers with maths in them: an internal function the pass changes, or may copy, that calls a big one or
    # such a helper
    maths, more = set(), True
    while more:
        more = False
        for n in sorted(loopfree | free):
            if n not in maths and n in u.internal and any(c in BIG or c in maths for _, _, c, _, _ in calls(n)):
                maths.add(n)
                more = True
    count = {"moved": 0, "kept": 0}
    copy = {}                         # (helper, "gm" | "fold") -> its copy's name
    todo = []

    def target(c, allc):
        """where a call of the helper c goes: its copy with the maths out of line, or (called with nothing but
        constants) the helper as it was, which folds to a number as before; None: as written"""
        if c not in maths:
            return None
        kind = "fold" if allc else "gm"
        if (kind == "gm") == (c in free):         # a free helper is changed in place, any other is not
            return None
        if kind == "gm" and c not in loopfree:    # (not one to copy: the call stays, its maths inline)
            return None
        if (c, kind) not in copy:
            copy[c, kind] = c + "__" + kind
            todo.append((c, kind))
        return copy[c, kind]

    def rewrite(n, kind, text):
        """the function n's lines (text: [first line index, the lines]) with its maths out of line (kind "gm") or
        as it was with its helpers' untouched copies (kind "fold")"""
        at, body = text
        for i, m, c, anyc, allc in calls(n):
            new = None
            if c in BIG:
                if kind == "gm" and i not in inloop[n]:
                    if anyc:          # (inline it folds, in part at least: left)
                        count["kept"] += 1
                    else:
                        new = "gm_" + c[3:]
                        used.add(new)
                        count["moved"] += 1
            elif c != n and i not in inloop[n]:
                new = target(c, allc) if kind == "gm" else (copy_of(c, "fold") if c in maths and c in free else None)
            if new:
                ln = body[i - at]
                ln = ln[:m.start(2)] + new + ln[m.end(2):]
                if new in u.declared and new not in fns:
                    # (0.4.3: the unit calls the shared copy by name too, so its own declaration stands, without the
                    # pass's attributes: this call says them itself, as the pass's declaration would)
                    e = close_paren(ln, m.start(2) + len(new) + 1)
                    ln = ln[:e] + " nounwind readnone" + ln[e:]
                body[i - at] = ln

    def copy_of(c, kind):
        if (c, kind) not in copy:
            copy[c, kind] = c + "__" + kind
            todo.append((c, kind))
        return copy[c, kind]

    used = set()
    for n in fns:
        if n in free:
            rewrite(n, "gm", (0, lines))
    copies = []
    while todo:
        c, kind = todo.pop()
        f = fns[c]
        body = orig[f.start:f.end + 1]
        m = DEFINE_RE.match(body[0])
        body[0] = body[0][:m.start(1)] + copy[c, kind] + body[0][m.end(1):]
        rewrite(c, kind, (f.start, body))
        copies += [""] + body
    for name in list(copy.values()) + sorted(used):
        if name in fns or name in u.globals or (name in u.declared and name not in used):
            raise Unreadable(f"{name} is taken")
    if copies or used:
        # (pure functions of their arguments: said, so that two equal calls are still one and an unused one goes;
        # a shared copy the unit declares itself keeps its declaration, its moved calls say it, above)
        decl = ["declare float @%s(%s) nounwind readnone" % (g, GM_ARGS.get("fm_" + g[3:], "float"))
                for g in sorted(used) if g not in u.declared]
        at = max(f.end for f in fns.values()) + 1
        lines[at:at] = copies + [""] + decl + [""]
    return count["moved"], count["kept"], len(copy)


# ---- the call --------------------------------------------------------------------------------------------------------

def load_json(path):
    try:
        with open(path) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def save_json(path, obj):
    with open(path + ".tmp", "w") as f:
        json.dump(obj, f, indent=1, sort_keys=True)
        f.write("\n")
    os.replace(path + ".tmp", path)


def place_dev(text, label):
    """a dev unit's functions into DEV_SECTION, its constants into DEV_CONST (above): every define, and every constant
    it defines, without a section of its own"""
    lines = text.split("\n")
    for i, ln in enumerate(lines):
        if GLOBAL_RE.match(ln) and " constant " in ln.split(" = ", 1)[1][:80] and " external " not in ln[:80] \
                and ' section "' not in ln:
            head, sep, tail = ln.rpartition(", align ")
            lines[i] = (head + f', section "{DEV_CONST}"' + sep + tail) if sep else ln + f', section "{DEV_CONST}"'
            continue
        if not ln.startswith("define ") or ' section "' in ln:
            continue
        if not ln.rstrip().endswith(" {") or re.search(r"\) [^)]*\b(align|comdat|gc|prefix|prologue|personality)\b", ln):
            print(f"WARNING: size_pass: {label}: a define it cannot place (left among the code): {ln[:80]}")
            continue
        lines[i] = ln.rstrip()[:-2] + f' section "{DEV_SECTION}" {{'
    return "\n".join(lines)


def main(argv):
    if len(argv) not in (3, 4):
        raise SystemExit(__doc__)
    src, dst, unit = argv[1], argv[2], argv[3] if len(argv) == 4 else ""
    mode = os.environ.get("SIZE_PASS", "") or "all"
    if mode not in ("all", "off", "cold", "maths"):
        raise SystemExit(f"size_pass: SIZE_PASS={mode!r}: off, cold or maths (or unset)")
    text = open(src).read()
    build = os.path.dirname(os.path.abspath(src))
    if unit:
        build = os.path.dirname(build)
    label = unit or "unity"
    report = {"marked": 0, "moved": 0, "kept": 0, "folds": 0, "failed": None}
    out = text
    key, units, plan = None, [], None
    lent = os.environ.get("SIZE_PASS_PLAN")       # the host comparison: a device build's plan, given
    try:
        if lent:
            plan = load_json(lent)
            if not plan or plan.get("error") or unit not in plan.get("cold", {}):
                raise Unreadable(f"no plan for {label} in {lent}")
            key = plan["key"] + "+lent"
            # (a function the device build does not have is kept)
            keep = set(plan["keep"][unit]) | (set(Unit(text).fns) - set(plan["fns"][unit]))
        else:
            units = unit_list(build)
            if (unit, os.path.abspath(src)) not in [(n, os.path.abspath(p)) for n, p in units]:
                raise Unreadable(f"{label} is not one of the build's units ({len(units)} found from fm1.toml)")
            key = plan_key(units, build, mode)
            if mode != "off":
                cache = os.path.join(build, "size_pass.cache.json")
                plan = load_json(cache)
                if not plan or plan.get("key") != key:
                    try:
                        plan = build_plan(units, build)
                    except Unreadable as e:
                        plan = {"error": str(e)}
                    except Exception as e:        # (anything else it trips over: the same answer, nothing marked)
                        plan = {"error": f"{type(e).__name__}: {e}"}
                    plan["key"] = key
                    save_json(cache, plan)
                if plan.get("error"):
                    raise Unreadable("the whole program: " + plan["error"])
                keep = plan["keep"][unit]
        if mode != "off":
            u = Unit(text)
            if mode in ("all", "cold") and (unit or COLD_UNITY):
                report["marked"] = mark_cold(u, plan["cold"][unit], lent=bool(lent))
            if mode in ("all", "maths") and unit and unit != GM_UNIT:
                report["moved"], report["kept"], report["folds"] = maths_out(u, keep)
            out = "\n".join(u.lines)
    except Exception as e:                        # fail closed: the unit as it came, and said loudly
        out = text
        why = str(e) if isinstance(e, Unreadable) else f"{type(e).__name__}: {e}"
        report = {"marked": 0, "moved": 0, "kept": 0, "folds": 0, "failed": why}
        print(f"WARNING: size_pass: {label} goes through UNCHANGED (its flash is not saved): {why}")
    if unit.startswith(DEV) and mode != "off" and not lent:   # (the host's comparison has no flash layout)
        out = place_dev(out, label)
    with open(dst, "w") as f:
        f.write(out)
    # the build's numbers, a unit at a time (build.py calls the unity build first: a new build's numbers start
    # there); the summary with the last unit's call
    path = os.path.join(build, "size_pass.json")
    state = load_json(path)
    key = key or "unreadable"
    if not state or state.get("key") != key or not unit:
        state = {"key": key, "mode": mode, "units": {}}
    state["units"][label] = report
    if plan and not plan.get("error") and not lent:
        state["roots"], state["held"] = plan["roots"], plan["held"]
    if units and unit == units[-1][0]:
        tot = {k: sum(r[k] for r in state["units"].values()) for k in ("marked", "moved", "kept", "folds")}
        bad = sorted(n for n, r in state["units"].items() if r["failed"])
        state["summary"] = dict(tot, units=len(units), failed=bad)
        line = (f"size_pass: {tot['marked']} functions built for size, {tot['moved']} maths calls moved to the shared "
                f"copies ({tot['kept']} with a constant left inline, {tot['folds']} helpers copied), "
                f"{len(units)} units")
        if mode != "all":
            line += f"  [SIZE_PASS={mode}]"
        if bad:
            line += f"\nWARNING: size_pass: {len(bad)} UNITS WENT THROUGH UNCHANGED: {', '.join(bad)}"
        print(line)
    save_json(path, state)


if __name__ == "__main__":
    main(sys.argv)
