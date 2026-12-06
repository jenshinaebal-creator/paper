#!/usr/bin/env bash
# Build the Paper-hosted compiler.
#
#   PAPER=./paper compiler/build.sh        # stage0 builds stage1
#   PAPER=compiler/.build/paperc compiler/build.sh
#
# BUILD_DIR and OUT select the scratch directory and output binary.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
paper_bin=${PAPER:-$root/paper}
build_dir=${BUILD_DIR:-$root/compiler/.build}
out=${OUT:-$build_dir/paperc}

if [[ ! -x "$paper_bin" ]]; then
    echo "compiler/build.sh: stage0 compiler not found at $paper_bin" >&2
    echo "run 'make' (or set PAPER=...) first" >&2
    exit 1
fi

mkdir -p "$build_dir"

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

# The default runtime is still the C++ runtime object embedded by stage0; copy
# its raw source string into the compiler so `paper build` is self-contained.
python3 - "$root/src/runtime.cpp" >"$build_dir/embedded_runtime.paper" <<'PY'
import sys

path = sys.argv[1]
text = open(path, "r", encoding="utf-8").read()
start_marker = 'R"PAPER_RUNTIME('
start = text.index(start_marker) + len(start_marker)
end = text.index(')PAPER_RUNTIME"', start)
body = text[start:end]
escaped = body.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
sys.stdout.write("function<string> embedded_runtime_source() {\n")
sys.stdout.write('    return "' + escaped + '";\n')
sys.stdout.write("};\n")
PY
cat "$build_dir/embedded_runtime.paper" >>"$build_dir/compiler.paper"

"$paper_bin" build "$build_dir/compiler.paper" -o "$out"
echo "paper: wrote $out"
