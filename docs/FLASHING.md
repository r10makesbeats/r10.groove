<!-- SPDX-License-Identifier: GPL-3.0-only -->
<!-- Copyright (C) 2026 r10makesbeats -->
# Installing r10.groove

The easy way: open <https://r10makesbeats.github.io/r10.groove/> in Chrome or Edge on a computer, plug the FM-1 in by
USB and press Install. The page always offers the newest release; what each release changed is in its notes on the
[releases page](https://github.com/r10makesbeats/r10.groove/releases). The FM-1 reports itself as `FM-1_4770XXYYZZ`
after the install (`FM-1_4770010000` for 1.0.0; 0.3.9 and older report `FM-1_47XXYYZZ`).

Browsers: Chrome, Edge and Opera on a desktop computer work. Firefox works after it asks you to add a
site-permission add-on (that is how Firefox grants MIDI). Safari, and every browser on an iPhone or iPad, cannot
install (no Web MIDI).

## 1. Before you start

- A USB data cable (not a charge-only one) straight into the computer, no hub.
- The FM-1 charged, or on USB power the whole time. Don't switch it off or pull the cable while it installs.
- **Keep the stock firmware's package.** The FM-1 cannot read its firmware back out over USB, so "back up the stock
  firmware" means "keep the package file". Download it now and keep it in Downloads or on the Desktop (the rescue
  script below looks there and checks it by SHA-256: V15 `db1642b2...`, V16 `d017fb65...`):
  - V16: <https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc>
  - V15, if that link has moved on, the Internet Archive's copy:
    <https://web.archive.org/web/20261009203224id_/https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc>
- Sounds you saved under the stock firmware may not survive: r10.groove keeps its projects and kits in the FM-1's
  data area. If they matter, note them down first.

### Project compatibility and recovery

Back up **Current** and each used slot separately in PROJECTS using **Save .r10g**. A current project can
have edits missing from its saved slot. Keep the original files, including an unmodified copy of the ZIP from
UPDATE. Projects do not include the FM-1's own settings, defaults or separate kit library.

| Firmware | What to keep in mind |
| --- | --- |
| 1.0.0 | Reads project formats 2 through 25. Older projects open unnamed. A new save uses format 25 with an eight-character name. |
| Before 1.0.0 | Cannot read a format 25 save. To roll back, use files saved before upgrading. |
| Before 0.5.11 | Lacks CODEC. Older firmware can change or discard insert settings even with the same project format. |
| Before 0.5.9 | Lacks the four new hats. Keep a compatible backup before saving on an older build. |

If the installer cannot verify the restart, reconnect after the write and check LINK. A full USB product ID
and a matching firmware name and version are required for success. A release candidate and its final build
share a product ID, so check the suffix too. For a unit stuck in update mode see section 4.

On 1.0, unzip any UPDATE backup, then choose **PROJECTS → File** and open one .r10g. Stop playback.
Choose **Check slot**, then **Download previous** if occupied. Confirm **Write** or **Replace** and wait
for a verified readback. Save any current edits elsewhere before HOME + SAVE → LOAD. An interrupted
confirmation can leave either copy in the slot. Read it first and compare before repeating the write.

## 2. Install

**From the site (the easy path):** open the site, plug the FM-1 in, press Install and allow MIDI when the browser
asks. Wait until the page says Done. Coming from the stock firmware, leave it running as it is: the page switches
the FM-1 to update mode itself. If the device does not identify itself, **Install anyway** skips backup.
If you are running r10.groove, cancel, reconnect and back up Current and every used slot before retrying.
The page also has the way back to the stock firmware.

**Updating from r10.groove.** Finish any sound or generator preview and stop playback.
[Back up Current and all used slots](FIRST-PLAY.md#export-and-backup), then press **LINK** and open **UPDATE**.
Check the version you picked before confirming. The installer also downloads a ZIP of Current and the
saved slots when the connected firmware supports backup. Keep it intact. If backup fails, reconnect
and retry before installing. Projects, kits and settings carry over unless the release notes say otherwise.

**Already on a test build marked 1.0.0?** Select the published 1.0.0 in UPDATE and choose **REINSTALL**.
Two builds can share both the version and the USB ID. To verify a manually downloaded package,
compare the SHA-256 of the .fwsc with the entry in SHA256SUMS from the
[1.0.0 release](https://github.com/r10makesbeats/r10.groove/releases/tag/v1.0.0).

**From a clone (developers):** `tools/flash_web.sh` serves the same installer on this computer only
(`http://127.0.0.1:8765/install/`) for the newest `dist/r10.groove-*.fwsc` (or the package given:
`tools/flash_web.sh dist/r10.groove-0.3.0.fwsc`) and opens it in Chrome; Ctrl-C stops it. Make a package with
`./build.sh --release X.Y.Z` and copy `app/build/r10.groove-X.Y.Z.fwsc` to `dist/` (gitignored), or download a
release's: `gh release download v0.3.0 --pattern '*.fwsc' --dir dist`. The command line, with Python 3 and the MIDI
modules once:

```sh
python3 -m venv ~/fm1-venv
~/fm1-venv/bin/pip install mido python-rtmidi
~/fm1-venv/bin/python fm1-base/tools/fm1_install.py dist/r10.groove-0.3.0.fwsc
```

It finds the FM-1 by itself (`--port NAME` picks one), asks before it writes (`--yes` skips the question), installs,
waits for the restart and checks the identity. Exit code 0 is done; `--info` only reads what the FM-1 is running. It
works from the stock firmware and from any fm1-base or Felucca firmware; over the stock "Open" firmware it refuses
and asks for the stock firmware first (section 5). If it cannot find the FM-1, or the FM-1 does not answer, put it in
update mode (section 4) and run the same command again: an install that was cut off finishes the same way.

`tools/export_project.sh` (backup, export, restore) uses `~/fm1-venv/bin/python` by itself when it is there
(`PY=...` another); the export's own test (`tests/export/test_export.sh`, part of `tools/test.sh`) needs `python3`
with numpy.

## 3. After the install

The FM-1 restarts into r10.groove with the project its slot holds (an empty one when nothing is saved: tap some steps
in first) and plays with PLAY. First steps: [FIRST-PLAY.md](FIRST-PLAY.md).

The header shows `CPU a/b%` (the first core measured, the second core's job) and `EST` (the estimate); `XR1`.. in
red means the audio ran out of time (underruns since power-on). Some FM-1s misread memory on the second core; on
those r10.groove runs on one core until it is switched off (the meter's CPU is then one number, and busy patterns
shed release tails sooner). Power off and on to try two cores again.

For developers, with the FM-1 still on USB:

```sh
PY=~/fm1-venv/bin/python tools/device_smoke.sh   # plays the project, flips mutes, holds a punch-in: build/device_smoke.txt
tools/device_telemetry.sh 60                # a line a second for 60 s: CPU, estimate, correction, per track
tools/device_bench.sh                       # stopped only: ~6.5 min, silent; build/device_bench.txt
tools/device_bench.sh --only live,livex     # the project in RAM as it plays (about 25 s); --load N: slot N first
tools/remote_web.sh                         # the remote: the panel under the mouse, the screen in words, the log
```

In the smoke log look for `groove cores 2` (both cores running), `xruns 0` and `redo 0`, and no new crash.
`groove cores 1` means the second core is off: `gave_up` says why (1 misread memory, 2 a job late, 3 barred after an
earlier failure, 4 faulted, 5 did not answer at start). The telemetry and bench scripts use `~/fm1-venv/bin/python` when it
exists (`PY=...` another). The bench refuses unless the FM-1 is stopped and ignores the panel until it ends (BENCH (SILENT)
on the screen). More in [REMOTE.md](REMOTE.md).

## 4. When something goes wrong

- **It shows "RESTARTED AFTER A CRASH"**, or a crash happened: `~/fm1-venv/bin/python fm1-base/tools/fm1_remote.py
  crashes --elf app/build/r10.groove.elf` prints the crash history (it survives power-offs), and `fm1_remote.py log`
  the last crash with the supplies and r10.groove's own lines. Attach both to a bug report.
- **"SAFE START / SAVED NOT LOADED"**: the previous start crashed or hung, so this start played an empty project and
  left your saved one alone. If it happens again after loading that project (HOME + SAVE, LOAD), clear its slot
  (HOME + SAVE, K2 to CLEAR, SAVE).
- **Safe mode** (after two failed starts in a row the FM-1 shows "r10.groove SAFE MODE"): no sound, USB on. Press
  PLAY to try again, or REC for update mode, then install again (section 2).
- **Update mode by hand**: hold **REC** while you switch the FM-1 on. The screen stays dark or shows the update mode;
  the site's installer (or `fm1_install.py`) can write the FM-1 from there.
- **It won't start at all, even into safe mode**: the rescue script puts the stock firmware back through the chip's
  own update mode (macOS, Linux):

  ```sh
  bash fm1-base/bsp/tools/fm1_rescue.sh
  ```

  Follow what it prints (it asks you to hold REC while switching on if the FM-1 still starts). On macOS it needs
  Apple's command line tools, and it downloads JieLi's flash loader the first time.

## 5. Back to the stock firmware

Use the site's way back, or install the stock package the same way:

```sh
~/fm1-venv/bin/python fm1-base/tools/fm1_install.py ~/Downloads/FM-1.fwsc
```

(or the maker's own updater, or the rescue script above). The stock loader rewrites the whole flash from the boot
head up, so the FM-1 is stock again afterwards; r10.groove's projects are gone with it.

## Upgrading from a build before 0.3.0

The pre-beta builds (0.1.0 to 0.2.24) were tested by hand from `dist/`. Projects, kits and settings saved by 0.1.6
or newer carry over (as of 0.2.24). **0.1.6 moved the project area: projects saved under 0.1.5 or older are erased at the
first start** (kits and settings are kept); 0.1.5 has no backup, so note down anything you want to keep. Sound
presets saved under 0.2.2 or older are not carried over (a sound inside a saved project stays). The per-version
history of those builds is in this file's git history (`git log -p docs/FLASHING.md`).
