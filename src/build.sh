#!/usr/bin/env bash
# Build the Paper compiler and the Paper runtime.
#
#   ./src/build.sh                         # rebuild with ./paper, the bootstrap
#                                          # seed, or an installed paper
#   PAPER=src/.build/paperc ./src/build.sh
#
# BUILD_DIR and OUT select the scratch directory and output binary. The merged
# runtime object is written next to the compiler as paper_runtime.o, which is
# where the driver looks for its default runtime.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
build_dir=${BUILD_DIR:-$root/src/.build}
out=${OUT:-$build_dir/paperc}

paper_bin=${PAPER:-}
if [[ -z "$paper_bin" ]]; then
    if [[ -x "$root/paper" ]]; then
        paper_bin=$root/paper
    elif [[ -x "$root/src/bootstrap/paper" ]]; then
        paper_bin=$root/src/bootstrap/paper
    elif [[ "${PAPER_BOOTSTRAP_FORCE:-0}" == "1" && -x "$root/src/fetch-bootstrap.sh" ]]; then
        "$root/src/fetch-bootstrap.sh" "$root/src/bootstrap"
        paper_bin=$root/src/bootstrap/paper
    elif command -v paper >/dev/null 2>&1; then
        paper_bin=$(command -v paper)
    elif [[ -x "$root/src/fetch-bootstrap.sh" ]]; then
        "$root/src/fetch-bootstrap.sh" "$root/src/bootstrap"
        paper_bin=$root/src/bootstrap/paper
    else
        echo "src/build.sh: no Paper compiler found" >&2
        echo "place one at ./paper or src/bootstrap/paper, or set PAPER=..." >&2
        exit 1
    fi
fi

if [[ ! -x "$paper_bin" ]]; then
    echo "src/build.sh: compiler not executable: $paper_bin" >&2
    exit 1
fi

mkdir -p "$build_dir" "$(dirname "$out")"

modules=(
    src/prelude.paper
    src/util.paper
    src/lexer.paper
    src/parser.paper
    src/types.paper
    src/sema.paper
    src/sema_expr.paper
    src/codegen.paper
    src/library.paper
    src/cffi.paper
    src/driver.paper
)

: >"$build_dir/compiler.paper"
for module in "${modules[@]}"; do
    cat "$root/$module" >>"$build_dir/compiler.paper"
    printf '\n' >>"$build_dir/compiler.paper"
done

# A seed may live in src/bootstrap with its runtime object; pass it explicitly so
# the bootstrap build does not depend on compiler-relative runtime discovery.
runtime_hint="$(cd "$(dirname "$paper_bin")" && pwd)/paper_runtime.o"
if [[ -f "$runtime_hint" ]]; then
    PAPER_RUNTIME="$runtime_hint" "$paper_bin" build "$build_dir/compiler.paper" -o "$out"
else
    "$paper_bin" build "$build_dir/compiler.paper" -o "$out"
fi

# Build the runtime with the compiler we just produced, then merge the four
# objects into the single `--runtime` object the driver links by default.
runtime_dir=$(cd "$(dirname "$out")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for file in MainLib StdFileIO Rnd_O Vector Maps; do
    PAPER_LIBDIR="$tmp" "$out" compile "$root/runtime/$file.paper" --library \
        --runtime-symbols -o "$tmp/$file.o"
done
ld -r -o "$runtime_dir/paper_runtime.o" "$tmp/MainLib.o" "$tmp/StdFileIO.o" \
    "$tmp/Rnd_O.o" "$tmp/Vector.o" "$tmp/Maps.o"

echo "paper: wrote $out and $runtime_dir/paper_runtime.o"
