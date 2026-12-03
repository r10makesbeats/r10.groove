#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Install the local git hooks once per clone: a pre-commit hook that runs tools/check_public.sh --staged, so a commit
# that would carry a private file (CLAUDE.md even with `git add -f`, a project backup, a key) or private text (a home
# folder path, a mail address, a token) is refused. A pre-commit hook of another kind already there is kept and run
# first, from .git/hooks/pre-commit.local.
set -eu
cd "$(dirname "$0")/.."
hooks=$(git rev-parse --git-path hooks)
mkdir -p "$hooks"
hook="$hooks/pre-commit"
mark="# r10.groove: tools/install_hooks.sh"
if [ -f "$hook" ] && ! grep -q "$mark" "$hook"; then
    mv "$hook" "$hook.local"
    echo "install_hooks: the old pre-commit hook kept as $hook.local (run first)"
fi
cat > "$hook" <<EOF
#!/bin/sh
$mark
# Refuses a commit that would make something private public (tools/check_public.sh).
set -e
top=\$(git rev-parse --show-toplevel)
if [ -x "\$(git rev-parse --git-path hooks)/pre-commit.local" ]; then "\$(git rev-parse --git-path hooks)/pre-commit.local" "\$@"; fi
exec "\$top/tools/check_public.sh" --staged
EOF
chmod +x "$hook"
echo "install_hooks: $hook runs tools/check_public.sh --staged before every commit"
