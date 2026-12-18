# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""Export, back up and restore an r10.groove project (docs/FIRST-PLAY.md § Export and backup; the frames: docs/REMOTE.md
§ Backup and restore). Run through tools/export_project.sh.

  export_project.sh [--port NAME] [--slot N | --current | --file BACKUP] [--loops N] [--master on|off]
                    [--rate 44100|48000] [--out DIR] [--seed N] [--backup-only]
  export_project.sh --restore FILE --slot N [--port NAME]

Export: the project is pulled from the FM-1 (the one in RAM with --current, the default, or saved slot N) and written
as <name>.r10g (the bytes a save writes) first; then the computer renders it with the firmware's own code
(app/build/host/r10.groove_render, built by ./build.sh --host): per pattern a folder of WAV stems, master.wav and
pattern.mid, and a README.txt. --file renders a .r10g already on disk (no FM-1 needed). --backup-only stops after the
.r10g. Restore: a .r10g written into slot N of the FM-1 (stopped only: it refuses while playing; the slot is read back
after the commit. If the acknowledgement is lost, check the slot before trying again).

Talks to the FM-1 only with r10.groove's own frames (F0 7D 52 47: one telemetry frame, DUMP, RESTORE) and the screen
reader's HELLO that finds the port; never a button, a key or an update. Needs mido + python-rtmidi for the FM-1
(PY=~/fm1-venv/bin/python); --file needs neither.
"""
import argparse
import datetime
import os
import subprocess
import sys
import tempfile
import time
import zlib

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
RENDER = os.path.join(ROOT, "app", "build", "host", "r10.groove_render")
RG = [0x7D, 0x52, 0x47]
TELEMETRY, DUMP, RESTORE, TEXT, END = 0x01, 0x04, 0x05, 0x10, 0x11
HEAD, DATA, FIN, ABORT = 0, 1, 2, 3
CURRENT = 0x7F
RX_MAX = 448                      # core/xfer.h XF_RX_MAX
PROJECT_MAGIC = b"1GRP"           # seq/project.h: a project's first bytes
SLOTS = 4


# ------------------------------------------------------------------------------------------------------ the frames
def pack7(data):
    out = bytearray()
    for i in range(0, len(data), 7):
        g = data[i:i + 7]
        out.append(sum(((b >> 7) & 1) << j for j, b in enumerate(g)))
        out.extend(b & 0x7F for b in g)
    return bytes(out)


def unpack7(data):
    out, i = bytearray(), 0
    while i < len(data):
        top = data[i]
        g = data[i + 1:i + 8]
        if not g:
            raise ValueError("a lone top-bits byte")
        out.extend((b & 0x7F) | (((top >> j) & 1) << 7) for j, b in enumerate(g))
        i += 1 + len(g)
    return bytes(out)


def u35(v):
    return [(v >> (7 * i)) & 0x7F for i in range(5)]


def get35(b, o):
    return sum(b[o + i] << (7 * i) for i in range(5))


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF      # (jstore_crc32: the usual CRC-32)


class Dump:
    """a dump's frames (the bytes after 7D 52 47) gathered into the project's bytes"""

    def __init__(self, src=None):
        self.src = src
        self.len = self.crc = None
        self.buf = bytearray()
        self.done = False
        self.error = None

    def feed(self, body):
        """body: the frame from its command byte on"""
        if not body or self.done or self.error:
            return
        if body[0] == TEXT:
            line = bytes(body[1:]).decode("ascii", "replace")
            if line.startswith("dump:"):
                self.error = line
            return
        if body[0] != DUMP or len(body) < 2:
            return
        sub = body[1]
        if sub == HEAD:
            if len(body) != 13 or (self.src is not None and body[2] != self.src) or get35(body, 3) > 65535:
                self.error = "unexpected dump source or size"
                return
            self.len, self.crc = get35(body, 3), get35(body, 8)
            self.buf = bytearray(self.len)
        elif sub == DATA and self.len is not None:
            try:
                off = get35(body, 2)
                chunk = unpack7(bytes(body[7:]))
            except (IndexError, ValueError):
                self.error = "invalid dump frame"
                return
            if not chunk or off + len(chunk) > self.len:
                self.error = "invalid dump offset"
                return
            self.buf[off:off + len(chunk)] = chunk
        elif sub == FIN and self.len is not None:
            self.done = True
            if len(body) != 7 or get35(body, 2) != self.crc or crc32(bytes(self.buf)) != self.crc:
                self.error = "the dump's CRC does not hold"

    def data(self):
        return bytes(self.buf)


def syx_frames(raw):
    """the frames of a raw SysEx log (F0 .. F7 one after another: the host simulator's sysex_log)"""
    i = 0
    while True:
        a = raw.find(b"\xF0", i)
        if a < 0:
            return
        b = raw.find(b"\xF7", a)
        if b < 0:
            return
        yield raw[a + 1:b]
        i = b + 1


def from_syx(path):
    d = Dump()
    with open(path, "rb") as f:
        raw = f.read()
    for fr in syx_frames(raw):
        if list(fr[:3]) == RG and len(fr) > 3:
            d.feed(fr[3:])
            if d.done:
                break
    if d.error or not d.done:
        sys.exit(f"export: {path}: {d.error or 'no whole dump in it'}")
    return d.data()


def restore_frames(data, slot):
    """RESTORE's frames (the bytes between F0 and F7) for data into slot (0-based)"""
    yield [*RG, RESTORE, HEAD, slot, *u35(len(data)), *u35(crc32(data))]
    for off in range(0, len(data), RX_MAX):
        yield [*RG, RESTORE, DATA, *u35(off), *pack7(data[off:off + RX_MAX])]
    yield [*RG, RESTORE, FIN]


# ------------------------------------------------------------------------------------------------------- the FM-1
class FM1:
    def __init__(self, port):
        sys.path.insert(0, os.path.join(ROOT, "tools"))
        import device_remote  # noqa: E402  (its port search and telemetry)
        self.dr = device_remote
        self.mido, self.inp, self.out, self.name = device_remote.connect(port)

    def send(self, data):
        self.out.send(self.mido.Message("sysex", data=list(data)))

    def frames(self):
        return [(c, body) for c, body in self.dr.frames(self.inp)]

    def stopped(self):
        t = self.dr.one_tel(self.mido, self.inp, self.out)
        if t is None:
            sys.exit("export: the FM-1 does not answer r10.groove's telemetry (r10.groove 0.1.4 or later?)")
        return not t["flags"] & self.dr.FLAG_PLAYING

    def answer(self, prefix, wait=5.0):
        """the next text line starting with prefix"""
        end = time.monotonic() + wait
        while time.monotonic() < end:
            for c, body in self.frames():
                if c == TEXT:
                    line = body.decode("ascii", "replace")
                    if line.startswith(prefix):
                        return line
            time.sleep(0.002)
        return None

    def dump(self, src, tries=3):
        for _ in range(tries):
            self.frames()                 # (what was waiting)
            self.send([*RG, DUMP, src])
            d = Dump(src)
            end = time.monotonic() + 15.0
            while time.monotonic() < end and not d.done and not d.error:
                for c, body in self.frames():
                    d.feed(bytes([c]) + body)
                time.sleep(0.002)
            if d.done and not d.error:
                return d.data()
            if d.error and d.error.startswith("dump:"):
                sys.exit(f"export: the FM-1 says {d.error}")
            print(f"export: {d.error or 'the dump did not finish'}: again")
        sys.exit("export: no whole dump from the FM-1")

    def restore(self, data, slot):
        if not self.stopped():
            sys.exit("export: the FM-1 is playing: stop it first (the restore writes the flash)")
        committing = False
        try:
            for i, fr in enumerate(restore_frames(data, slot)):
                committing = fr[4] == FIN
                expected = (f"ready {len(data)}" if fr[4] == HEAD else f"done slot {slot + 1}" if committing
                            else f"got {min(i * RX_MAX, len(data))}")
                self.send(fr)
                reply = self.answer("restore:", 10.0 if fr[4] == HEAD else 5.0)
                if reply != "restore: " + expected:
                    raise ValueError(reply or "no answer")
            if self.dump(slot, tries=1) != data:
                raise ValueError("the saved copy differs from the source")
        except (Exception, SystemExit, KeyboardInterrupt) as exc:
            if committing:
                sys.exit(f"export: restore unverified ({exc}). Read slot {slot + 1} before trying again.")
            try:
                self.send([*RG, RESTORE, ABORT])
            except Exception:
                pass  # disconnected
            sys.exit(f"export: restore interrupted before commit ({exc})")
        return f"restore: slot {slot + 1} verified"


# ------------------------------------------------------------------------------------------------------ the render
def ensure_renderer():
    if not os.path.exists(RENDER):
        print("export: building the renderer (./build.sh --host)")
        subprocess.run([os.path.join(ROOT, "build.sh"), "--host"], check=True, cwd=ROOT,
                       stdout=subprocess.DEVNULL)


def validate_backup(data):
    ensure_renderer()
    # Validate the actual bytes we will send, even if the user changes the file.
    with tempfile.NamedTemporaryFile() as f:
        f.write(data)
        f.flush()
        if subprocess.run([RENDER, "--validate", f.name]).returncode:
            sys.exit("export: cannot validate this project. Check its format and rebuild with ./build.sh --host.")


def render(backup, outdir, args, source):
    ensure_renderer()
    cmd = [RENDER, backup, outdir, "--loops", str(args.loops), "--master", args.master, "--rate", str(args.rate),
           "--source", source]
    if args.seed is not None:
        cmd += ["--seed", str(args.seed)]
    if args.jobs:
        cmd += ["--jobs", str(args.jobs)]
    if args.premaster:
        cmd += ["--premaster"]
    r = subprocess.run(cmd)
    if r.returncode:
        sys.exit(f"export: the render failed ({r.returncode})")


def out_dir(args, name):
    if args.out:
        return os.path.abspath(os.path.expanduser(args.out))
    base = os.path.expanduser("~/Music/r10.groove exports")
    stem = f"{name} {datetime.date.today().isoformat()}"
    d, k = os.path.join(base, stem), 2
    while os.path.exists(d):
        d, k = os.path.join(base, f"{stem} {k}"), k + 1
    return d


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--current", action="store_true", help="the project in the FM-1's RAM (the default)")
    src.add_argument("--file", help="a .r10g backup on disk (no FM-1)")
    src.add_argument("--syx", help=argparse.SUPPRESS)      # (a raw SysEx log with a dump: the tests' host build)
    ap.add_argument("--slot", type=int, help="a saved slot, 1..4 (with --restore: the slot written)")
    ap.add_argument("--restore", metavar="FILE", help="write FILE into --slot N of the FM-1 (stopped only)")
    ap.add_argument("--loops", type=int, default=4)
    ap.add_argument("--master", choices=("on", "off"), default="off")
    ap.add_argument("--rate", type=int, choices=(44100, 48000), default=44100)
    ap.add_argument("--out", help="the export's folder (default ~/Music/r10.groove exports/<name> <date>/)")
    ap.add_argument("--seed", type=int, help="the probability dice's seed (default: the project's)")
    ap.add_argument("--jobs", type=int, help="render passes at once (default: every CPU)")
    ap.add_argument("--premaster", action="store_true", help="also premaster.wav: the mix before the master chain")
    ap.add_argument("--backup-only", action="store_true", help="write the .r10g and stop")
    args = ap.parse_args()
    if args.slot is not None and not 1 <= args.slot <= SLOTS:
        sys.exit(f"export: --slot is 1..{SLOTS}")

    if args.restore:
        if args.slot is None or args.file or args.syx or args.current:
            sys.exit("export: --restore FILE --slot N")
        with open(args.restore, "rb") as f:
            data = f.read()
        if data[:4] != PROJECT_MAGIC:
            sys.exit(f"export: {args.restore} is not an r10.groove project backup")
        validate_backup(data)
        dev = FM1(args.port)
        print(f"FM-1 on {dev.name}: restoring {os.path.basename(args.restore)} ({len(data)} bytes) into slot {args.slot}")
        print(dev.restore(data, args.slot - 1))
        print("done: HOME + SAVE, the slot, LOAD plays it")
        return

    if args.file:
        with open(args.file, "rb") as f:
            data = f.read()
        name, source = os.path.splitext(os.path.basename(args.file))[0], f"the file {os.path.basename(args.file)}"
    elif args.syx:
        data = from_syx(args.syx)
        name, source = "current", "a SysEx log of a dump"
    else:
        dev = FM1(args.port)
        if args.slot is not None:
            data = dev.dump(args.slot - 1)
            name, source = f"project {args.slot:02d}", f"slot {args.slot} of the FM-1"
        else:
            data = dev.dump(CURRENT)
            name, source = "current", "the FM-1's current project"
        print(f"FM-1 on {dev.name}: {len(data)} bytes, CRC ok")
    if data[:4] != PROJECT_MAGIC:
        sys.exit("export: not an r10.groove project")
    outdir = out_dir(args, name)
    os.makedirs(outdir, exist_ok=True)
    backup = os.path.join(outdir, f"{name}.r10g")
    if not (args.file and os.path.abspath(args.file) == backup):
        with open(backup, "wb") as f:
            f.write(data)
    print(f"backup: {backup}")
    if args.backup_only:
        return
    render(backup, outdir, args, f"{source}, {datetime.datetime.now():%Y-%m-%d %H:%M}")
    print(f"export: {outdir}")


if __name__ == "__main__":
    main()
