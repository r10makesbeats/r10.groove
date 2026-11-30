# Flashing r10.groove 0.1.4 (macOS)

The package is `dist/r10.groove-0.1.4.fwsc` (616,816 bytes; SHA-256
`a52e85f25f9ad7cf92ee54c153cfac26b1a6aa1e646b6711e2e0de35fe9af364`). Build it again with
`./build.sh --release 0.1.4` and copy `app/build/r10.groove-0.1.4.fwsc` to `dist/` if it is missing (the build
writes the same package for the same sources). The FM-1 reports itself as `FM-1_47000104` after the install.

## 1. Before you start

- A USB data cable (not a charge-only one) straight into the Mac, no hub.
- The FM-1 charged, or on USB power the whole time. Don't switch it off or pull the cable while it installs.
- For the command line only: Python 3 with the MIDI modules, once:

  ```sh
  python3 -m venv ~/fm1-venv
  ~/fm1-venv/bin/pip install mido python-rtmidi
  ```

### Keep the stock firmware

The FM-1 has no way to read its firmware back out over USB, so "back up the stock firmware" means "keep M-VAVE's
package file". Download it now and keep it next to `dist/`:

- M-VAVE's FM-1 firmware (V16):
  <https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc>
- V15, if that link has moved on: the Internet Archive's copy,
  <https://web.archive.org/web/20261009203224id_/https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc>

`fm1-base/bsp/tools/fm1_rescue.sh` checks these two files by SHA-256 (V15 `db1642b2...`, V16 `d017fb65...`) and
finds them in `~/Downloads` or on the Desktop, so keeping them there helps later.

Sounds you saved under the stock firmware may not survive: r10.groove keeps its projects and presets in the
FM-1's data area. If they matter, note them down first.

## 2. Install

**With the web installer (the easy path, Chrome or Edge):**

```sh
cd "r10.groove"
tools/flash_web.sh
```

1. It builds the installer page for the newest `dist/r10.groove-*.fwsc` into `build/site/` (or give it a package:
   `tools/flash_web.sh dist/r10.groove-0.1.4.fwsc`).
2. It serves the page on this computer only (`http://127.0.0.1:8765/install/`, or the next free port) and opens
   it in Chrome.
3. Plug the FM-1 in by USB and press Install. Allow MIDI when the browser asks.
4. Wait until the page says Done. Then press Ctrl-C in the terminal to stop the server.

Coming from the stock firmware, leave it running as it is: the page switches the FM-1 to update mode itself. The
page also offers m-bootloader and has the way back to the stock firmware. Nothing is put online. Later the same
page goes on <https://r10makesbeats.github.io/r10.groove/install/>.

**With the command line (the fallback):**

```sh
cd "r10.groove"
~/fm1-venv/bin/python fm1-base/tools/fm1_install.py dist/r10.groove-0.1.4.fwsc
```

It finds the FM-1 by itself (`--port NAME` picks one), asks before it writes (`--yes` skips the question), installs,
waits for the restart and checks the identity. Exit code 0 is done. `fm1_install.py --info` only reads what the
FM-1 is running. It works from M-VAVE's firmware and from any fm1-base or Felucca firmware; over M-VAVE's "Open"
firmware it refuses and asks for the stock firmware first (section 5, then this). If it says it can't
find the FM-1, or the FM-1 does not answer, put it in update mode (below) and run the same command again: an
install that was cut off finishes the same way.

## 3. After the install

The FM-1 restarts into r10.groove with the starter project: press PLAY. Then, with the FM-1 still on USB:

```sh
PY=~/fm1-venv/bin/python tools/device_smoke.sh
```

It plays the starter, unmutes tracks 4-7, holds a punch-in, stops, and saves what the FM-1 says to
`build/device_smoke.txt`. Look for `groove cores 2` (both cores running), `xruns 0` and `redo 0`, and no new crash.
The header shows `CPU a/b%` (first core measured, second core's job) and `EST` (the estimate); `XR1`.. in red
means the audio ran out of time (underruns since power-on): tell the next session which pattern did it.

`groove cores 1` means the second core is off: `gave_up` says why (1 misread memory, 2 a job late, 3 barred after
an earlier failure, 4 faulted, 5 did not answer at start). Some FM-1s misread memory on the second core; on those
r10.groove runs on one core until it is switched off (the meter's CPU is then one number, and busy patterns shed
release tails sooner). Power off and on to try two cores again.

To play it from the computer and watch it at the same time, `tools/remote_web.sh` opens the remote in Chrome: the
panel under the mouse and keyboard, what the screen says, the log with CPU, EST and underruns polled live, the crash
history and the stats ([REMOTE.md](REMOTE.md)).

From 0.1.4, the device's own numbers (REMOTE.md § The app's frames):

```sh
PY=~/fm1-venv/bin/python tools/device_telemetry.sh 60    # a line a second for 60 s: CPU, estimate, correction, per track
PY=~/fm1-venv/bin/python tools/device_bench.sh           # stopped only: ~3 min, silent; build/device_bench.txt
                                                         # (--core2: the engines on the second core too, opt-in)
```

The bench refuses unless the FM-1 is stopped (it never stops it: press PLAY to stop first) and the FM-1 ignores its
panel until it ends (BENCH (SILENT) on the screen). Its table puts each measured row beside the governor's figure.

## 4. When something goes wrong

- **It shows "RESTARTED AFTER A CRASH"**, or a crash happened: `~/fm1-venv/bin/python fm1-base/tools/fm1_remote.py
  crashes --elf app/build/r10.groove.elf` prints the crash history (it survives power-offs), and
  `fm1_remote.py log` the last crash with the supplies and r10.groove's own lines. Keep both for the next session.
- **"SAFE START / SAVED NOT LOADED"**: the previous start crashed or hung, so this start played the factory project
  and left your saved one alone. If it happens again after loading that project (HOME + SAVE, LOAD), clear its slot
  (HOME + SAVE, K2 to CLEAR, SAVE).
- **Safe mode** (after two failed starts in a row the FM-1 shows "r10.groove SAFE MODE"): no sound, USB on. Press
  PLAY to try again, or REC for update mode, then install again (section 2), this package or another.
- **Update mode by hand**: hold **REC** while you switch the FM-1 on. The screen stays dark or shows the update
  mode; any installer can write the FM-1 from there (run `fm1_install.py` as above).
- **It won't start at all, even into safe mode**: the rescue script puts M-VAVE's firmware back through the chip's
  own update mode (macOS):

  ```sh
  bash fm1-base/bsp/tools/fm1_rescue.sh
  ```

  Follow what it prints (it asks you to hold REC while switching on if the FM-1 still starts). It needs Apple's
  command line tools and downloads JieLi's flash loader the first time.

## 5. Back to the stock firmware

Install M-VAVE's package the same way:

```sh
~/fm1-venv/bin/python fm1-base/tools/fm1_install.py ~/Downloads/FM-1.fwsc
```

(or M-VAVE's own updater, or the rescue script above). M-VAVE's loader rewrites the whole flash from the boot head
up, so the FM-1 is stock again afterwards; r10.groove's projects are gone with it.
