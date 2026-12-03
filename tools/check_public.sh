#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The guard that keeps private files off GitHub and off the site. Exits non-zero and names each offender.
#
#   tools/check_public.sh              the files git tracks (their content as staged), fm1-base/ aside (a submodule)
#   tools/check_public.sh --staged     only the files staged for the next commit (the pre-commit hook:
#                                      tools/install_hooks.sh)
#   tools/check_public.sh --site DIR   a built site (tools/make_pages.sh's OUT_DIR)
#
# Refused in git: CLAUDE.md / CLAUDE.local.md (any folder), anything under .claude/ or .planning/, .env*, *.r10g
# (project backups), *.bak, *.pem, *.key, device_bench*.txt. Refused in a site: *.md, CLAUDE*, dotfiles, *.r10g,
# *.bak, source maps, and any file type outside make_pages.sh's allowlist. Refused in either, in any text: a home
# folder path of macOS, a mail address at the big free mail host, a GitHub token, a private key block.
set -uo pipefail
cd "$(dirname "$0")/.."

# (the patterns are put together from pieces so that this file does not match itself)
P_HOME='/'"Users"'/'
P_MAIL='@''gmail\.com'
P_TOKEN='gh[pousr]''_[A-Za-z0-9]{20,}'
P_KEY='-----BEGIN'' .*PRIVATE'' KEY'
CONTENT="$P_HOME|$P_MAIL|$P_TOKEN|$P_KEY"

# the site's allowlist (tools/make_pages.sh copies only these)
SITE_EXT='html|css|js|mjs|json|svg|png|jpg|webp|ttf|woff2|wasm|fwsc|bin'
SITE_TXT='^(licen[cs]e|copying|notice|ofl|from)'   # .txt files: licence and attribution texts only

bad=0
offend() { echo "check_public: $1" >&2; bad=1; }

name_rule_git() {        # a path git must never carry: prints the reason, or nothing
    local p="$1" b
    b=$(basename "$p")
    case "$b" in
        CLAUDE.md|CLAUDE.local.md) echo "coding-session notes"; return ;;
        .env|.env.*) echo "an environment file"; return ;;
        *.r10g) echo "a project backup"; return ;;
        *.bak) echo "a backup file"; return ;;
        *.pem|*.key) echo "a key file"; return ;;
        device_bench*.txt) echo "a device bench log"; return ;;
    esac
    case "/$p/" in
        */.claude/*) echo "under .claude/"; return ;;
        */.planning/*) echo "under .planning/"; return ;;
    esac
}

name_rule_site() {
    local p="$1" b ext lb
    b=$(basename "$p"); lb=$(printf '%s' "$b" | tr 'A-Z' 'a-z')
    case "$b" in CLAUDE*) echo "coding-session notes"; return ;; esac
    case "/$p" in */.*) echo "a dotfile"; return ;; esac
    case "$lb" in
        *.md) echo "a markdown file"; return ;;
        *.r10g) echo "a project backup"; return ;;
        *.bak) echo "a backup file"; return ;;
        *.map) echo "a source map"; return ;;
    esac
    ext="${lb##*.}"
    [ "$ext" = "$lb" ] && { echo "a file with no type"; return; }
    if [ "$ext" = txt ]; then
        printf '%s' "$lb" | grep -Eq "$SITE_TXT" || echo "a .txt that is not a licence"
        return
    fi
    printf '%s' "$ext" | grep -Eqx "$SITE_EXT" || echo "a .$ext file (not in the site's allowlist)"
}

if [ "${1:-}" = "--site" ]; then
    dir="${2:?usage: tools/check_public.sh --site DIR}"
    [ -d "$dir" ] || { echo "check_public: no folder $dir" >&2; exit 2; }
    n=0
    while IFS= read -r -d '' f; do
        rel="${f#"$dir"/}"
        n=$((n + 1))
        why=$(name_rule_site "$rel")
        [ -n "$why" ] && offend "$dir/$rel: $why"
        # every file, the binaries too (a build path in a .wasm or a package is a leak as well)
        if grep -a -E -q "$CONTENT" "$f"; then
            offend "$dir/$rel: private text (a home path, a mail address, a token or a key)"
        fi
    done < <(find "$dir" -mindepth 1 \( -type f -o -type l \) -print0)
    [ $bad = 0 ] && echo "check_public: site $dir clean ($n files)"
    exit $bad
fi

if [ "${1:-}" = "--staged" ]; then
    mode=staged
    list() { git diff --cached --name-only --diff-filter=ACMR -z; }
else
    [ $# = 0 ] || { echo "usage: tools/check_public.sh [--staged | --site DIR]" >&2; exit 2; }
    mode=tracked
    list() { git ls-files -z; }
fi

files=()
while IFS= read -r -d '' p; do
    case "$p" in fm1-base|fm1-base/*) continue ;; esac
    files+=("$p")
    why=$(name_rule_git "$p")
    [ -n "$why" ] && offend "$p: $why (never public; it belongs in .gitignore)"
done < <(list)

# the content as git has it (the index: what the next commit, or the checkout, holds), text files only
if [ ${#files[@]} -gt 0 ]; then
    hits=$(git grep --cached -I -n -E "$CONTENT" -- "${files[@]}" 2>/dev/null | cut -c1-160)
    if [ -n "$hits" ]; then
        while IFS= read -r h; do offend "${h%%:*}: private text, line $(echo "$h" | cut -d: -f2)"; done <<<"$hits"
    fi
fi

[ $bad = 0 ] && echo "check_public: ${#files[@]} $mode files clean"
exit $bad
