#!/bin/sh
# Build the library, then run every program in sockets/tests.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
paper=${PAPER_BIN:-"$root/paper"}
store=${PAPER_LIBDIR:-"$root/.build/paper-libs"}

PAPER_BIN="$paper" PAPER_LIBDIR="$store" "$root/sockets/build.sh"

status=0
for test in "$root"/sockets/tests/*.paper; do
    name=$(basename "$test")
    printf '== %s\n' "$name"
    if ! PAPER_LIBDIR="$store" "$paper" run "$test"; then
        printf 'FAIL %s\n' "$name" >&2
        status=1
    fi
done

if [ "$status" -ne 0 ]; then
    echo "sockets tests failed" >&2
    exit 1
fi
echo "all sockets tests passed"
