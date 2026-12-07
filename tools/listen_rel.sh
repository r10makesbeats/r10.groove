#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Listening material for 0.5.0's release (tools/listen_rel.c): WAVs and LISTEN.html in OUTDIR. With OLDTREE (a copy
# of the tree before 0.5.0's release change, 19519a3, with fm1-base in it) the same phrases as that firmware played
# them too, named -before. Host only.
#   tools/listen_rel.sh OUTDIR [OLDTREE]
set -eu
cd "$(dirname "$0")/.."
out="${1:?usage: tools/listen_rel.sh OUTDIR [OLDTREE]}"
mkdir -p "$out" build/tests
here=$(pwd)
build() {   # $1 tree, $2 binary, $3 extra flags
    (cd "$1" && srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort) &&
        ${CC:-cc} -std=c99 -O2 -ffp-contract=off $3 -Iapp/src -Ifm1-base/include -Itools -Itests/unit -o "$2" \
            $srcs tools/loadtests.c tests/unit/fixture.c tests/unit/pack_v7.c tests/unit/pack_v8.c tests/unit/pack_v9.c \
            tests/unit/pack_v10.c tests/unit/pack_v11.c "$here/tools/listen_rel.c" -lm)
}
if [ $# -ge 2 ]; then
    build "$2" "$here/build/tests/listen_rel_old" -DLR_OLD
    build/tests/listen_rel_old "$out"
fi
build "$here" "$here/build/tests/listen_rel" ""
build/tests/listen_rel "$out"
