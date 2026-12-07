#!/usr/bin/env bash
# Builds the Paper implementation of PaperDB.
#
#   1. compiles the bundled Threads library into benchmarks/paper/libs
#   2. builds benchmarks/paper/paperdb_paper against that library store
#
# Run from anywhere; paths are resolved from this script's location.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"

mkdir -p "$here/libs"

paper_bin=${PAPER:-$root/paper}
mkdir -p "$here/.build"
cat "$here/paperdb.paper" "$here/kernels.paper" > "$here/.build/paperdb.paper"

PAPER_LIBDIR="$here/libs" \
    "$paper_bin" compile "$root/Threads/Threads.paper" --library \
    -o "$here/libs/Threads.o"

PAPER_LIBDIR="$here/libs" PAPER_LIBPATH="$here/libs" \
    "$paper_bin" build "$here/.build/paperdb.paper" -o "$here/paperdb_paper"

echo "built $here/paperdb_paper"
