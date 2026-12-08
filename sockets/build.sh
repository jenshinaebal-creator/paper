#!/bin/sh
# Build sockets/sockets.paper and its companion sockets/http.paper into
# $PAPER_LIBDIR. The default store is .build/paper-libs so a checkout never
# needs root and never touches /lib/paper.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
paper=${PAPER_BIN:-"$root/paper"}
store=${PAPER_LIBDIR:-"$root/.build/paper-libs"}

if [ ! -x "$paper" ]; then
    echo "paper not found at $paper; run make first or set PAPER_BIN" >&2
    exit 1
fi

mkdir -p "$store"

# sockets.o first: http.paper imports it.
PAPER_LIBDIR="$store" "$paper" check "$root/sockets/sockets.paper" --library
PAPER_LIBDIR="$store" "$paper" compile "$root/sockets/sockets.paper" --library
echo "built $store/sockets.o"

for src in "$root"/sockets/*.paper; do
    [ -e "$src" ] || continue
    name=$(basename "$src" .paper)
    [ "$name" = "sockets" ] && continue
    PAPER_LIBDIR="$store" "$paper" check "$src" --library
    PAPER_LIBDIR="$store" "$paper" compile "$src" --library
    echo "built $store/$name.o"
done
