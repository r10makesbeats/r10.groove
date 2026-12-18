#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The remote: drive a connected FM-1 running r10.groove from this computer, in Chrome or Edge (docs/REMOTE.md).
#
#   tools/remote_web.sh [--build-only]
#
# Puts web/remote/, the frames it shares with the site's REMOTE pad (web/site/remote/frames.js) and fm1-base's panel
# drawing and port search (web/fm1panel.js, web/fm1ports.js: copied, fm1-base is not changed) into build/remote_web/, serves it on 127.0.0.1 and opens it in Chrome (else Edge, else the default
# browser). Plug the FM-1 in by USB and press CONNECT. Ctrl-C stops the server. Nothing leaves this computer.
#
# PORT=NNNN picks the port (default 8770, or the next free one). NO_OPEN=1 serves without opening a browser.
# --build-only makes build/remote_web/ and stops.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_ONLY=0
for a in "$@"; do
  case "$a" in
    --build-only) BUILD_ONLY=1 ;;
    -h|--help) sed -n '3,14p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "Unknown argument: $a (tools/remote_web.sh --help)" >&2; exit 1 ;;
  esac
done

OUT="$ROOT/build/remote_web"
rm -rf "$OUT"
mkdir -p "$OUT"
cp "$ROOT"/web/remote/* "$OUT"/
cp "$ROOT/web/site/remote/frames.js" "$OUT/frames.js"      # (one copy of the frame code: the site's)
mkdir -p "$OUT/projects" "$OUT/remote"
cp "$OUT/frames.js" "$OUT/remote/frames.js"
cp "$ROOT/web/site/releases.js" "$OUT/"
cp "$ROOT/web/site/projects/"{dump,restore,render_core}.js "$OUT/projects/"
# Keep the local control panel usable without the toolchain. Never write an unchecked backup.
if command -v emcc >/dev/null 2>&1; then
  "$ROOT/tools/build_wasm.sh" "$OUT/projects" >&2
  echo 'export const canValidate = true;' > "$OUT/validator.js"
else
  echo 'export const canValidate = false;' > "$OUT/validator.js"
  echo "Remote: no emcc. For verified restore use PROJECTS on the companion site." >&2
fi
for f in fm1panel.js fm1ports.js; do
  [[ -f "$ROOT/fm1-base/web/$f" ]] || { echo "No fm1-base/web/$f: git submodule update --init --recursive" >&2; exit 1; }
  cp "$ROOT/fm1-base/web/$f" "$OUT/$f"
done

[[ "$BUILD_ONLY" == 1 ]] && { echo "$OUT"; exit 0; }

# this computer only (localhost is a secure context: Web MIDI with SysEx is allowed)
PORT="${PORT:-8770}"
while lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; do PORT=$((PORT + 1)); done
python3 -m http.server --bind 127.0.0.1 "$PORT" --directory "$OUT" >/dev/null 2>&1 &
SERVER=$!
trap 'kill "$SERVER" 2>/dev/null || true' EXIT
trap 'echo; echo "Stopped."; exit 0' INT TERM

URL="http://127.0.0.1:$PORT/"
for _ in $(seq 50); do
  curl -fs -o /dev/null "$URL" && break
  kill -0 "$SERVER" 2>/dev/null || { echo "The server did not start on port $PORT." >&2; exit 1; }
  sleep 0.1
done

if [[ -n "${NO_OPEN:-}" ]]; then
  :
elif open -a "Google Chrome" "$URL" 2>/dev/null; then
  :
elif open -a "Microsoft Edge" "$URL" 2>/dev/null; then
  :
else
  open "$URL" 2>/dev/null || xdg-open "$URL" 2>/dev/null || true
  echo "Chrome wasn't found, so it opened in the default browser. The remote needs Chrome or Edge (Web MIDI)."
fi

echo "r10.groove remote: $URL"
echo "Connect the FM-1 by USB (a data cable, no hub) and press CONNECT. Ctrl-C stops the server."
wait "$SERVER"
