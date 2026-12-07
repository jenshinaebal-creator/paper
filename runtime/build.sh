#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

out="${1:-runtime/paper_runtime.o}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for file in MainLib StdFileIO Rnd_O Vector Maps; do
    PAPER_LIBDIR="$tmp" ./paper compile "runtime/$file.paper" --library \
        --runtime-symbols -o "$tmp/$file.o"
done

ld -r -o "$out" "$tmp/MainLib.o" "$tmp/StdFileIO.o" "$tmp/Rnd_O.o" \
    "$tmp/Vector.o" "$tmp/Maps.o"

echo "paper: wrote $out"
