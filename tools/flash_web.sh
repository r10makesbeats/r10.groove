#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Flash r10.groove from the browser, on this computer only.
#
#   tools/flash_web.sh [PKG.fwsc] [--build-only]
#
# Builds the site (fm1-base's tools/make_site.py: the front page, the web installer, the package) into build/site/,
# serves it on 127.0.0.1 and opens the installer in Chrome. Plug the FM-1 in by USB and press Install: it writes the
# package over Web MIDI. Ctrl-C stops the server. Nothing leaves this computer.
#
# PKG defaults to the newest dist/r10.groove-*.fwsc. It must be a release package (./build.sh --release X.Y.Z): the
# version comes from its name. PORT=NNNN picks the port (default 8765, or the next free one). NO_OPEN=1 serves
# without opening a browser. --build-only makes the site and stops.
#
# make_site.py wants the browser emulator (app/build/emu, an Emscripten build). This build has none, so the site
# gets a stub emu/ page that says so. fm1-base itself is not changed: make_site.py runs on a stand-in app directory
# (build/flash_web/app) that links to app/ and adds the stub and the manual (docs/FIRST-PLAY.md).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PKG="" BUILD_ONLY=0
for a in "$@"; do
  case "$a" in
    --build-only) BUILD_ONLY=1 ;;
    -h|--help) sed -n '3,18p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) PKG="$a" ;;
  esac
done

if [[ -z "$PKG" ]]; then
  PKG="$(ls -t "$ROOT"/dist/r10.groove-*.fwsc 2>/dev/null | head -n 1 || true)"
  [[ -n "$PKG" ]] || { echo "No dist/r10.groove-*.fwsc. Make one with ./build.sh --release X.Y.Z (docs/FLASHING.md)." >&2; exit 1; }
fi
[[ -f "$PKG" ]] || { echo "No such file: $PKG" >&2; exit 1; }
PKG="$(cd "$(dirname "$PKG")" && pwd)/$(basename "$PKG")"
VERSION="$(basename "$PKG" .fwsc)"
VERSION="${VERSION#r10.groove-}"
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+(\.[0-9]+)?$ ]]; then
  echo "Can't read a version from $(basename "$PKG"): it should be r10.groove-X.Y.Z.fwsc, a release package." >&2
  exit 1
fi

# the stand-in app directory: app/'s files, plus the manual and the emulator stub
SHIM="$ROOT/build/flash_web/app"
OUT="$ROOT/build/site"
rm -rf "$ROOT/build/flash_web"
mkdir -p "$SHIM/docs" "$SHIM/build/emu"
for f in "$ROOT"/app/*; do
  [[ "$(basename "$f")" == build ]] || ln -s "$f" "$SHIM/$(basename "$f")"
done
ln -s "$ROOT/docs/FIRST-PLAY.md" "$SHIM/docs/MANUAL.md"
ln -s "$ROOT/docs/img" "$SHIM/docs/img"
cat > "$SHIM/build/emu/index.html" <<'EOF'
<!doctype html>
<html lang="en">
<head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>r10.groove: no emulator</title>
<style>body { font: 16px/1.5 system-ui, sans-serif; max-width: 40em; margin: 3em auto; padding: 0 16px; }</style>
</head>
<body>
<h1>No emulator in this build</h1>
<p>This build of the site has no browser emulator. <a href="../install/">Install</a> r10.groove on the FM-1 instead,
or go <a href="../">back</a>.</p>
</body>
</html>
EOF
: > "$SHIM/build/emu/app.wasm"   # make_site.py checks for it; removed from the site below

python3 "$ROOT/fm1-base/tools/make_site.py" "$SHIM" "$PKG" "$VERSION" "$OUT"
rm -f "$OUT/emu/app.wasm"

[[ "$BUILD_ONLY" == 1 ]] && exit 0

# serve it on this computer only (localhost is a secure context: Web MIDI with SysEx is allowed)
PORT="${PORT:-8765}"
while lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; do PORT=$((PORT + 1)); done
python3 -m http.server --bind 127.0.0.1 "$PORT" --directory "$OUT" >/dev/null 2>&1 &
SERVER=$!
trap 'kill "$SERVER" 2>/dev/null || true' EXIT
trap 'echo; echo "Stopped."; exit 0' INT TERM

URL="http://127.0.0.1:$PORT/install/"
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
  open "$URL" || true
  echo "Chrome wasn't found, so it opened in the default browser. The installer needs Chrome or Edge (Web MIDI)."
fi

echo "r10.groove $VERSION installer: $URL"
echo "Connect the FM-1 by USB (a data cable, no hub) and press Install. Ctrl-C stops the server."
wait "$SERVER"
