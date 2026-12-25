#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Assemble r10.groove's static site (the project's pages, served under /r10.groove/: every path in it is relative).
#
#   tools/make_pages.sh OUT_DIR [--fwsc-dir DIR] [--releases FILE.json] [--no-wasm]
#
# OUT_DIR gets: the deck (web/site/ but projects/ and tests/), lib/ (fm1-base's fm1ports.js, fm1pkg.js, fm1ota.js, fm1panel.js
# and the panel's Barlow face, MPL-2.0 / OFL, copied unmodified), img/fw/ (the guide's screen captures from tests/golden/), firmware/ (the .fwsc files and
# releases.json, newest first) and projects/ (web/site/projects/ plus, unless --no-wasm, tools/build_wasm.sh's
# render.js + render.wasm beside projects.js); editor/ gets the editor's edit.js + edit.wasm (build_wasm.sh --edit).
#
# --fwsc-dir DIR      the r10.groove-X.Y.Z.fwsc files (and any r10.groove-X.Y.Z-res.bin); default: dist/
# --releases FILE     the CI's release list: [{tag, version, name, date, prerelease, notes, file, sha256, size,
#                     res: null | {file, sha256, size}}], `file` (and res.file) names inside --fwsc-dir. Without it the
#                     list is made from the .fwsc files found: the date and notes from the git commits whose subject
#                     names the version (none matched: the file's date, no notes).
# Each entry also gets `project`, the PROJECT_VERSION its firmware saves (app/src/seq/project.h at the matched commit;
# null when git can't tell): the UPDATE panel warns when a rollback goes to firmware that can't open newer projects.
# Only an allowlist of file types is copied (allowed below; .txt only as licence texts), and the finished site goes
# through tools/check_public.sh --site: no markdown, notes, dotfiles, backups or source maps ever reach it.
# Needs bash, python3 (standard library only), git (optional: notes, dates, project versions).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="" FWSC="$ROOT/dist" RELEASES="" WASM=1
while [[ $# -gt 0 ]]; do
  case "$1" in
    --fwsc-dir) FWSC="${2:?--fwsc-dir DIR}"; shift 2 ;;
    --releases) RELEASES="${2:?--releases FILE}"; shift 2 ;;
    --no-wasm) WASM=0; shift ;;
    -h|--help) sed -n '3,21p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    -*) echo "make_pages.sh: unknown option $1" >&2; exit 2 ;;
    *) [[ -z "$OUT" ]] || { echo "make_pages.sh: one OUT_DIR only" >&2; exit 2; }; OUT="$1"; shift ;;
  esac
done
[[ -n "$OUT" ]] || { echo "usage: tools/make_pages.sh OUT_DIR [--fwsc-dir DIR] [--releases FILE.json] [--no-wasm]" >&2; exit 2; }
[[ -d "$FWSC" ]] || { echo "make_pages.sh: no folder $FWSC (--fwsc-dir)" >&2; exit 1; }
[[ -z "$RELEASES" || -f "$RELEASES" ]] || { echo "make_pages.sh: no file $RELEASES (--releases)" >&2; exit 1; }
case "$OUT" in /|"$ROOT"|"$ROOT/"|"$HOME"|"$HOME/") echo "make_pages.sh: refusing OUT_DIR $OUT" >&2; exit 1 ;; esac

SITE="$ROOT/web/site"

# the file types a site may hold (tools/check_public.sh --site checks the same list)
allowed() {
  local b ext
  b=$(basename "$1" | tr 'A-Z' 'a-z'); ext="${b##*.}"
  case "$b" in .*|*.md|claude*) return 1 ;; esac
  case "$ext" in
    html|css|js|mjs|json|svg|png|jpg|webp|ttf|woff2|wasm|fwsc|bin) return 0 ;;
    txt) case "$b" in licen[cs]e*|copying*|notice*|ofl*|from*) return 0 ;; esac ;;
  esac
  return 1
}
# copy SRC_DIR's allowed files into DST_DIR (keeping folders), the rest named and left out
copy_tree() {
  local src="$1" dst="$2"; shift 2
  ( cd "$src" && find . -type f "$@" -print0 ) |
    while IFS= read -r -d '' f; do
      f="${f#./}"
      if allowed "$f"; then mkdir -p "$dst/$(dirname "$f")"; cp "$src/$f" "$dst/$f"
      else case "$(basename "$f")" in .DS_Store) ;; *) echo "make_pages.sh: left out $f (not a site file type)" ;; esac
      fi
    done
}
rm -rf "$OUT"
mkdir -p "$OUT/lib" "$OUT/img" "$OUT/firmware"
OUT="$(cd "$OUT" && pwd)"
FWSC="$(cd "$FWSC" && pwd)"

# the deck
# (no .nojekyll: Pages deploys this folder from an Actions artifact, no Jekyll runs)
copy_tree "$SITE" "$OUT" ! -path './projects/*' ! -path './tests/*' ! -path './guide/shots/*' ! -name 'package.json'

# Build the dictionary named in the firmware's HELLO even on Pages, which never builds the device.
# Keep the generated C header outside the site and leave local build caches alone.
words_tmp=$(mktemp -d)
trap 'rm -rf "$words_tmp"' EXIT
python3 "$ROOT/fm1-base/tools/gen_words.py" "$ROOT/app/words.tsv" "$OUT/words" "$words_tmp/ann_words.h"
cp "$ROOT/LICENSE" "$OUT/LICENSE.txt"
cp "$ROOT/NOTICE" "$OUT/NOTICE.txt"

# fm1-base's browser modules, as they are (their MPL-2.0 headers kept)
for f in fm1ports.js fm1pkg.js fm1ota.js fm1panel.js; do cp "$ROOT/fm1-base/web/$f" "$OUT/lib/$f"; done
# the panel drawing's label face (Barlow Semi Condensed, SIL OFL 1.1, with its licence and where it came from)
mkdir -p "$OUT/lib/fonts"
for f in BarlowSemiCondensed-600.woff2 OFL.txt FROM.txt; do cp "$ROOT/fm1-base/web/fonts/$f" "$OUT/lib/fonts/$f"; done

# the guide's screen captures: each "fw/NAME" the guide names is the host's 0.2.24 screen tests/golden/NAME.png
# (the shots tools/test.sh checks; committed, so CI has them too)
mkdir -p "$OUT/img/fw"
for n in $(grep -oE '"fw/[a-z0-9_]+"' "$SITE/guide/guide.js" | tr -d '"' | sed 's#^fw/##' | sort -u); do
  [[ -f "$ROOT/tests/golden/$n.png" ]] || { echo "make_pages.sh: the guide names fw/$n, but tests/golden/$n.png is missing" >&2; exit 1; }
  cp "$ROOT/tests/golden/$n.png" "$OUT/img/fw/$n.png"
done
# the quick start's own captures: each "qs/NAME" the guide names is web/site/guide/shots/NAME.png (shot by
# tests/host/quickstart.txt, which does the quick start as written; committed)
mkdir -p "$OUT/img/qs"
for n in $(grep -oE '"qs/[a-z0-9_]+"' "$SITE/guide/guide.js" | tr -d '"' | sed 's#^qs/##' | sort -u); do
  [[ -f "$SITE/guide/shots/$n.png" ]] || { echo "make_pages.sh: the guide names qs/$n, but web/site/guide/shots/$n.png is missing" >&2; exit 1; }
  cp "$SITE/guide/shots/$n.png" "$OUT/img/qs/$n.png"
done
# the editor's captures: each "ed/NAME" the guide names is web/site/guide/shots/editor/NAME.png (the REMOTE pad
# against page_check.mjs's stand-in FM-1 at 1440 x 900, cut to the editor; committed)
mkdir -p "$OUT/img/ed"
for n in $(grep -oE '"ed/[a-z0-9_]+"' "$SITE/guide/guide.js" | tr -d '"' | sed 's#^ed/##' | sort -u); do
  [[ -f "$SITE/guide/shots/editor/$n.png" ]] || { echo "make_pages.sh: the guide names ed/$n, but web/site/guide/shots/editor/$n.png is missing" >&2; exit 1; }
  cp "$SITE/guide/shots/editor/$n.png" "$OUT/img/ed/$n.png"
done

# the firmware and its list
python3 - "$ROOT" "$FWSC" "$OUT/firmware" "$RELEASES" <<'PY'
import hashlib, json, os, re, shutil, subprocess, sys, datetime

root, fwsc, out, releases = sys.argv[1:5]
NAME = re.compile(r"^r10\.groove-(\d{1,2}\.\d{1,2}(?:\.\d{1,2})?(?:-[A-Za-z0-9]+)?)\.fwsc$")
def package(v, name):
    # Diagnostic images share the numeric product ID. Never offer them as updates.
    return (bool(NAME.fullmatch(name)) and name == f"r10.groove-{v}.fwsc"
            and not re.search(r"-dev(?:$|-)", v, flags=re.I))

def vt(v):
    version, _, suffix = v.lower().partition("-")
    nums = [int(n) for n in version.split(".")]
    return (*nums, *([0] * (3 - len(nums))), not suffix,
            [(0, int(s)) if s.isdigit() else (1, s) for s in re.findall(r"[0-9]+|[a-z]+", suffix)])

def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()

def git(*args):
    try:
        return subprocess.run(["git", "-C", root, *args], capture_output=True, text=True, check=True).stdout
    except Exception:
        return None

log = [l.split("\t", 2) for l in (git("log", "--format=%H\t%ad\t%s", "--date=short") or "").splitlines() if l.count("\t") >= 2]

def commits_for(v):
    # the subject names the release at its end: "... (0.2.24)", "...; 0.1.9", "...; release 0.1.5"
    pat = re.compile(r"(?:\(|[;,]\s*(?:release\s+)?|\brelease\s+)" + re.escape(v) + r"\)?\s*$")
    return [c for c in log if pat.search(c[2])]

def clean(subject, v):
    s = re.sub(r"^(feat|fix|perf|test|tools|docs|chore|refactor)(\([^)]*\))?:\s*", "", subject)
    s = re.sub(r"\s*\(" + re.escape(v) + r"\)\s*$", "", s)
    s = re.sub(r"[;,]\s*(release\s+)?" + re.escape(v) + r"\s*$", "", s)
    s = s.strip()
    return s[:1].upper() + s[1:] if s else ""

def project_at(h):
    src = git("show", f"{h}:app/src/seq/project.h")
    m = re.search(r"#define\s+PROJECT_VERSION\s+(\d+)u?", src or "")
    return int(m.group(1)) if m else None

def from_git(v):
    cs = commits_for(v)
    real = [c for c in cs if not c[2].startswith("docs:")]
    notes = "\n".join("- " + n for n in (clean(c[2], v) for c in reversed(real)) if n)
    pick = (real or cs)
    first = pick[-1] if pick else None      # (log is newest first: the release's own commit is the oldest match)
    project = project_at("v" + v) or (project_at(first[0]) if first else None)
    # The local v1 candidate is assembled before a release tag exists.
    if project is None and v.split("-")[0] in ("1.0", "1.0.0"):
        project = 25
    return {"date": first[1] if first else "", "notes": notes, "project": project}

def file_info(name):
    p = os.path.join(fwsc, name)
    return {"file": name, "sha256": sha(p), "size": os.path.getsize(p)}

if releases:
    with open(releases) as f:
        rels = json.load(f)
    if not isinstance(rels, list):
        sys.exit("make_pages.sh: --releases must hold a JSON list")
    keep = []
    for r in rels:
        v, name = str(r.get("version", "")).lstrip("v"), r.get("file") or ""
        if not package(v, name) or not os.path.isfile(os.path.join(fwsc, os.path.basename(name))):
            print(f"make_pages.sh: skipping release {r.get('version')!r}: no file {name!r} in {fwsc}", file=sys.stderr)
            continue
        r["version"], r["file"] = v, os.path.basename(name)
        info = file_info(r["file"])
        if r.get("sha256") and r["sha256"] != info["sha256"]:
            sys.exit(f"make_pages.sh: {r['file']}: sha256 differs from the release list")
        r.update(info)
        res = r.get("res")
        if res and res.get("file") and os.path.isfile(os.path.join(fwsc, os.path.basename(res["file"]))):
            r["res"] = file_info(os.path.basename(res["file"]))
        else:
            r["res"] = None
        r.setdefault("tag", "v" + v); r.setdefault("name", "r10.groove " + v)
        r.setdefault("date", ""); r["prerelease"] = bool(r.get("prerelease") or "-" in v); r.setdefault("notes", "")
        if r.get("project") is None:
            r["project"] = from_git(v)["project"]
        keep.append(r)
    rels = keep
else:
    rels = []
    for name in os.listdir(fwsc):
        m = NAME.match(name)
        if not m or not package(m.group(1), name):
            continue
        v = m.group(1)
        g = from_git(v)
        date = g["date"] or datetime.datetime.utcfromtimestamp(os.path.getmtime(os.path.join(fwsc, name))).strftime("%Y-%m-%d")
        res = f"r10.groove-{v}-res.bin"
        rels.append({"tag": "v" + v, "version": v, "name": "r10.groove " + v, "date": date, "prerelease": "-" in v,
                     "notes": g["notes"], **file_info(name),
                     "res": file_info(res) if os.path.isfile(os.path.join(fwsc, res)) else None,
                     "project": g["project"]})

rels.sort(key=lambda r: vt(r["version"]), reverse=True)
# a release git could not place sits between two that it could: when both save the same project version, so does it
for i, r in enumerate(rels):
    if r["project"] is None:
        newer = next((x["project"] for x in reversed(rels[:i]) if x["project"] is not None), None)
        older = next((x["project"] for x in rels[i + 1:] if x["project"] is not None), None)
        if newer is not None and newer == older:
            r["project"] = newer

for r in rels:
    shutil.copy2(os.path.join(fwsc, r["file"]), os.path.join(out, r["file"]))
    if r["res"]:
        shutil.copy2(os.path.join(fwsc, r["res"]["file"]), os.path.join(out, r["res"]["file"]))
with open(os.path.join(out, "releases.json"), "w") as f:
    json.dump(rels, f, indent=1)
    f.write("\n")
print(f"firmware: {len(rels)} releases" + (f", newest {rels[0]['version']}" if rels else ""))
PY

# PROJECTS: its panel, and the renderer in WebAssembly beside projects.js
if [[ -d "$SITE/projects" ]]; then
  mkdir -p "$OUT/projects"
  copy_tree "$SITE/projects" "$OUT/projects"
  if [[ "$WASM" == 1 ]]; then
    "$ROOT/tools/build_wasm.sh" "$OUT/projects"
  fi
fi
# the editor (0.5.0): its copy of the machine in WebAssembly beside its modules (web/site/editor/, copied with the deck)
if [[ -d "$SITE/editor" && "$WASM" == 1 ]]; then
  "$ROOT/tools/build_wasm.sh" --edit "$OUT/editor"
fi

# the guard: nothing private, nothing outside the allowlist
"$ROOT/tools/check_public.sh" --site "$OUT"
echo "site: $OUT"
