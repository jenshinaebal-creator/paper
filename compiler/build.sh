#!/usr/bin/env bash
# Build the Paper compiler and the Paper-hosted runtime.
#
#   ./compiler/build.sh                    # self-hosted build using ./paper,
#                                          # or compiler/bootstrap/paper on a
#                                          # clean checkout
#   PAPER=compiler/.build/paperc ./compiler/build.sh
#
# BUILD_DIR and OUT select the scratch directory and output binary. The merged
# runtime object is written next to the compiler as paper_runtime.o, which is
# where the driver looks for its default runtime.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
build_dir=${BUILD_DIR:-$root/compiler/.build}
out=${OUT:-$build_dir/paperc}

paper_bin=${PAPER:-}
if [[ -z "$paper_bin" ]]; then
    if [[ -x "$root/paper" ]]; then
        paper_bin=$root/paper
    elif [[ -x "$root/compiler/bootstrap/paper" ]]; then
        paper_bin=$root/compiler/bootstrap/paper
    else
        echo "compiler/build.sh: no bootstrap compiler found" >&2
        echo "expected ./paper or compiler/bootstrap/paper (set PAPER=...)" >&2
        exit 1
    fi
fi

if [[ ! -x "$paper_bin" ]]; then
    echo "compiler/build.sh: compiler not executable: $paper_bin" >&2
    exit 1
fi

mkdir -p "$build_dir" "$(dirname "$out")"

modules=(
    compiler/00_prelude.paper
    compiler/10_util.paper
    compiler/20_lexer.paper
    compiler/30_parser.paper
    compiler/40_types.paper
    compiler/50_sema.paper
    compiler/55_sema_expr.paper
    compiler/60_codegen.paper
    compiler/70_library.paper
    compiler/80_cffi.paper
    compiler/90_driver.paper
)

: >"$build_dir/compiler.paper"
for module in "${modules[@]}"; do
    cat "$root/$module" >>"$build_dir/compiler.paper"
    printf '\n' >>"$build_dir/compiler.paper"
done

"$paper_bin" build "$build_dir/compiler.paper" -o "$out"

# Build the runtime with the compiler we just produced, then merge the four
# objects into the single `--runtime` object the driver links by default.
runtime_dir=$(cd "$(dirname "$out")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for file in MainLib StdFileIO Rnd_O Vector; do
    PAPER_LIBDIR="$tmp" "$out" compile "$root/runtime/$file.paper" --library \
        --runtime-symbols -o "$tmp/$file.o"
done
ld -r -o "$runtime_dir/paper_runtime.o" "$tmp/MainLib.o" "$tmp/StdFileIO.o" \
    "$tmp/Rnd_O.o" "$tmp/Vector.o"

echo "paper: wrote $out and $runtime_dir/paper_runtime.o"
