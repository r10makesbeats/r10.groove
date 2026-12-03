#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Preview r10.groove's site on this computer only.
#
#   tools/pages_preview.sh [make_pages.sh options]
#
# Builds the site (tools/make_pages.sh) into build/pages, serves it on http://127.0.0.1:PORT (localhost is a secure
# context: Web MIDI with SysEx works there) and opens it in Chrome. PORT=NNNN picks the port (default 8770, or the next
# free one); NO_OPEN=1 serves without opening a browser. Ctrl-C stops the server. Nothing leaves this computer.
#
# The PROJECTS renderer needs Emscripten: with ~/emsdk (or EMSDK=...) its environment is loaded here, with a
# Python >= 3.10 for it when the system's is older; without emcc the site is built with --no-wasm (PROJECTS then
# says its renderer is missing).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/pages"
ARGS=("$@")

wants_wasm=1
for a in "${ARGS[@]+"${ARGS[@]}"}"; do [[ "$a" == --no-wasm ]] && wants_wasm=0; done
if [[ "$wants_wasm" == 1 ]] && ! command -v emcc >/dev/null 2>&1; then
  EMSDK_DIR="${EMSDK:-$HOME/emsdk}"
  if [[ -f "$EMSDK_DIR/emsdk_env.sh" ]]; then
    if [[ -z "${EMSDK_PYTHON:-}" ]]; then
      for py in python3.13 python3.12 python3.11 python3.10 /opt/homebrew/bin/python3 /usr/local/bin/python3 python3; do
        if command -v "$py" >/dev/null 2>&1 && "$py" -c 'import sys; sys.exit(sys.version_info < (3, 10))' 2>/dev/null; then
          EMSDK_PYTHON="$(command -v "$py")"; export EMSDK_PYTHON; break
        fi
      done
    fi
    # shellcheck disable=SC1091
    source "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1 || true
  fi
  if ! command -v emcc >/dev/null 2>&1; then
    echo "No emcc (Emscripten): building without the PROJECTS renderer (--no-wasm)."
    ARGS+=(--no-wasm)
  fi
fi

"$ROOT/tools/make_pages.sh" "$OUT" "${ARGS[@]+"${ARGS[@]}"}"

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
  open "$URL" 2>/dev/null || true
  echo "Chrome wasn't found, so it opened in the default browser. UPDATE and PROJECTS need Chrome or Edge (Web MIDI)."
fi

echo "r10.groove site: $URL   (Ctrl-C stops it)"
wait "$SERVER"
