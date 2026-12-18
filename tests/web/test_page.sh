#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The remote page without a device: its frames against fm1-base's fm1_remote.py (test_frames.mjs, Node), then the
# page itself in headless Chrome with a stand-in Web MIDI and FM-1 (page_harness.html): it must load without a script
# error, find the stand-in by its HELLO answer and send the frames fm1_remote.py would for what is played on it.
#   tests/web/test_page.sh      (needs node, python3 and Google Chrome; writes only build/remote_web/)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
node "$ROOT/tests/web/test_frames.mjs" 2>/dev/null

CHROME="${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}"
[[ -x "$CHROME" ]] || { echo "page: SKIP (no Chrome at $CHROME; CHROME=...)"; exit 0; }
"$ROOT/tools/remote_web.sh" --build-only >/dev/null
OUT="$ROOT/build/remote_web"
cp "$ROOT/tests/web/page_harness.html" "$OUT/harness.html"
PROFILE="$(mktemp -d)"
if [[ -f "$OUT/projects/render.wasm" ]]; then
  R="$ROOT/app/build/host/r10.groove_render"
  [[ -x "$R" ]] || "$ROOT/build.sh" --host >/dev/null
  "$R" --starter "$PROFILE/test.r10g"
  python3 - "$PROFILE/test.r10g" "$OUT/harness.html" <<'PY2'
from pathlib import Path
import sys
test, html = map(Path, sys.argv[1:])
html.write_text(html.read_text().replace('window.fixture ||', str(list(test.read_bytes())) + ' ||'))
PY2
fi
PORT=8790
while lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; do PORT=$((PORT + 1)); done
python3 -m http.server --bind 127.0.0.1 "$PORT" --directory "$OUT" >/dev/null 2>&1 &
SERVER=$!
trap 'kill "$SERVER" 2>/dev/null || true; wait "$SERVER" 2>/dev/null || true; rm -rf "$PROFILE" "$OUT/harness.html"' EXIT
for _ in $(seq 50); do curl -fs -o /dev/null "http://127.0.0.1:$PORT/" && break; sleep 0.1; done
"$CHROME" --headless=new --disable-gpu --no-first-run --user-data-dir="$PROFILE" --virtual-time-budget=30000 \
  --dump-dom "http://127.0.0.1:$PORT/harness.html" 2>/dev/null > "$PROFILE/dom.html"
python3 - "$PROFILE/dom.html" <<'PY'
import html, json, re, sys
dom = open(sys.argv[1]).read()
m = re.search(r'<pre id="result">(.*?)</pre>', dom, re.S)
text = html.unescape(m.group(1)) if m else "no result"
if not text.startswith("{"):
    sys.exit(f"page: FAIL: {text[:400]}")
r = json.loads(text)
sent = r["sent"]
want = [
    ("status", r["status"] == "Connected: r10.groove"), ("firmware from HELLO", r["fw"] == "r10.groove 1.0.0"),
    ("readout cpu", r["cpu"] == "41%"), ("readout est", r["est"] == "38/35"), ("readout xruns", r["xruns"] == "2"),
    ("readout cores", r["cores"] == "2"), ("readout voices", r["voices"] == "9"),
    ("SAY printed", "screen: TRACK 1 KIT STOPPED" in r["say"]),
    ("telemetry state", r["tel"]["state"] == "STOPPED"), ("telemetry correction", r["tel"]["corr"] == "x2.07 / x1.58"),
    ("telemetry sheds", r["tel"]["sheds"] == "36"), ("telemetry tracks", r["tel"]["tracks"] == 8),
    ("telemetry engine", r["tel"]["eng1"] == "KIT"), ("telemetry readout cpu", r["tel"]["cpu"] == "57%"),
    ("bench rows", len(r["benchRows"]) == 3 and r["benchRows"][1] == "eng VA m0 r44 v161.270.5"),
    ("bench end said", "bench: 3 rows" in r["benchSay"]),
    ("bench copied", r["copied"].startswith("bench start items 3") and "fx SAT typ mono pm 0.9" in r["copied"]),
    ("playing: bench held back", "stop it" in r["playSay"] and r["playState"] == "PLAYING"),
    ("bench asked once", sum(s.startswith("f0 7d 52 47 03") for s in sent) == 1),
    ("backup downloaded", r["dlName"] == "current.r10g" and r["dlSame"] and "CRC ok" in r["backupSay"]),
    ("shared verifier", r["restoreOps"][:1] == [0] and r["restoreOps"][-1:] == [2]
      and r["restoreOps"][1:-1] and all(op == 1 for op in r["restoreOps"][1:-1])
      and "done slot 2, verified" in r["restoreSay"] and "stop it first" in r["restorePlaySay"]
      if r["available"] else not r["restoreOps"]),
    ("no script error", not r["errors"]),
]
seq = [
    "f0 7d 4c 43 01 00 08 f7", "f0 7d 4c 43 01 00 00 f7",        # PLAY down, up (bit 10)
    "f0 7d 4c 43 02 01 00 00 00 f7", "f0 7d 4c 43 02 00 00 00 00 f7",   # key 0 (Z) down, up
    "f0 7d 4c 43 01 40 00 f7",                                     # HOME latched (bit 6)
    "f0 7d 4c 43 02 00 00 00 10 f7", "f0 7d 4c 43 02 00 00 00 00 f7",   # key 25 (9) down, up, HOME still held
    "f0 7d 4c 43 01 00 00 f7",                                     # HOME let go
    "f0 7d 4c 43 03 03 42 f7",                                     # K1 +2 (two wheel notches at once: one frame)
    "f0 7d 4c 47 f7",                                              # LOG
    "f0 7d 53 52 03 f7",                                           # WHERE
    "f0 7d 4c 43 04 01 20 f7",                                     # release all: MASTER the pot's
    "f0 7d 4c 43 01 00 10 f7", "f0 7d 4c 43 03 06 3e f7", "f0 7d 4c 43 04 00 10 f7",   # script: tap REC, K4 -2, master 2048
    "f0 7d 52 47 01 0a f7",                                        # TELEMETRY on, 10 a second
    "f0 7d 52 47 03 01 f7",                                        # BENCH (stopped), CORE 2 ticked
    "f0 7d 52 47 04 7f f7",                                        # BACKUP: DUMP of the current project
    "f0 7d 52 47 01 00 f7", "f0 7d 52 47 01 0a f7",                # TELEMETRY off, on
]
pos = 0
for s in sent:
    if pos < len(seq) and s.startswith(seq[pos]):
        pos += 1
want.append((f"frames in order (missing from: {seq[pos] if pos < len(seq) else '-'})", pos == len(seq)))
want.append(("no frame to the other port but HELLOs", all(s.startswith("other f0 7d 53 52 01") for s in sent if s.startswith("other"))))
bad = [n for n, ok in want if not ok]
for n, ok in want:
    print(("ok   " if ok else "FAIL ") + n)
if bad:
    print("sent:", *sent, sep="\n  ")
    sys.exit(1)
print(f"page: {len(want)} checks passed")
PY
