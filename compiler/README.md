# Paper 2.0.0 — the Paper compiler

The compiler and the runtime are written in Paper. `./paper` is this compiler:
`compiler/*.paper` concatenated by `compiler/build.sh` and compiled by the
previous Paper compiler (or the checked-in bootstrap seed on a clean checkout).
The language, CLI, diagnostics, calling convention, generated assembly and
`paperlib 2` metadata are unchanged from 1.0.0.

## Layout

| File | Role |
|---|---|
| `compiler/00_prelude.paper` | shared structs (`Token`, `Node`, `Type`, `Func`, `StructDef`, `LibraryInfo`, `Ctx`), constants |
| `compiler/10_util.paper` | raw output/exit, string and byte helpers, shell quoting, file/dir/path helpers, bit reinterpretation |
| `compiler/20_lexer.paper` | tokenizer, escapes, comments, raw `<C_IMPORT>`/`<C_LIB>` tags, inline-assembly bodies, raw C bodies |
| `compiler/30_parser.paper` | recursive descent + precedence climbing into the generic AST |
| `compiler/40_types.paper` | type construction/interning, `nameOf`, structural equality, metadata type names |
| `compiler/50_sema.paper` | scopes, functions, imports, struct layout, constants, entry point, statements |
| `compiler/55_sema_expr.paper` | expression checking, coercions, calls/methods, map sugar |
| `compiler/60_codegen.paper` | x86-64 emission, frames, calls, dynamic/vector/bytes/struct code, inline assembly |
| `compiler/70_library.paper` | ELF `.paper_exports` reader, metadata parser, recursive resolution, imported signatures |
| `compiler/80_cffi.paper` | C signature mapping and generated bridge source |
| `compiler/90_driver.paper` | CLI, temp dirs, toolchain invocation, library metadata writer, all five commands |
| `compiler/build.sh` | concatenates the modules into `.build/compiler.paper`, builds the compiler, then builds the merged Paper runtime next to it |
| `compiler/bootstrap/paper` | checked-in bootstrap seed (Linux x86-64) used when no `./paper` exists |
| `runtime/` | the runtime, written in Paper plus raw Linux x86-64 syscalls |

## Build and bootstrap

```sh
make                 # rebuild ./paper and ./paper_runtime.o
make compiler        # alias for the default target
PAPER_BIN=./paper ./tests/run.sh
```

`compiler/build.sh` selects a compiler in this order: `$PAPER`, `./paper`, then
`compiler/bootstrap/paper`. `BUILD_DIR` selects the scratch directory and `OUT`
the output binary. After linking the compiler, the script uses it to compile
`runtime/MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper` and `Vector.paper`
with `--library --runtime-symbols`, merges them with `ld -r`, and writes
`paper_runtime.o` next to the compiler. That object is the default runtime the
driver links into new programs; `--runtime <object>` and `PAPER_RUNTIME`
override it.

The compiler can be rebuilt by itself, so the chain is:

```sh
PAPER=compiler/bootstrap/paper OUT=compiler/.build/stage1/paperc1 \
  BUILD_DIR=compiler/.build/stage1 ./compiler/build.sh
PAPER=compiler/.build/stage1/paperc1 OUT=compiler/.build/stage2/paperc2 \
  BUILD_DIR=compiler/.build/stage2 ./compiler/build.sh
PAPER=compiler/.build/stage2/paperc2 OUT=compiler/.build/stage3/paperc3 \
  BUILD_DIR=compiler/.build/stage3 ./compiler/build.sh
```

Each stage also produces its own `paper_runtime.o` next to the binary, so
stage2 and stage3 run on the Paper runtime. The checked-in
`compiler/bootstrap/paper` is the previous fixed point; it is the only binary
needed on a clean checkout.

## Verification

* `PAPER_BIN=./paper ./tests/run.sh` — the full suite, **127/127** checks. The
  default runtime is now the Paper runtime, so the normal cases and the
  `--runtime` slice exercise the same implementation.
* `PAPER_BIN=compiler/.build/stage2/paperc2 ./tests/run.sh` and the same with
  `stage3` — **127/127** for both.
* `tests/differential.sh ./paper compiler/bootstrap/paper \
  compiler/.build/stage2/paperc2 compiler/.build/stage3/paperc3` — compares
  `paper asm` output (assembly and `.paper_exports`) byte-for-byte, then
  compares stdout, stderr and exit status of every case, error case, library
  and consumer. The bootstrap seed, stage2 and stage3 are all built from the
  same sources, so this is a fixed-point/regression check.
* Before the C++ stage0 was removed, the same harness compared the
  Paper-hosted compiler against it: **119/119 checks, 0 failures**, with
  byte-identical assembly and metadata. That check is recorded here but no
  longer part of the tree.
* `PaperWindow` builds and the example runs headless, exiting 1 with
  `PaperWindow: no display available`.

## Bootstrap timings

Recorded on Linux x86-64, warm cache. Each number includes concatenation,
the compiler build and the four runtime objects plus `ld -r`.

| Stage | Built by | Output | Time |
|---|---|---|---|
| stage1 | `compiler/bootstrap/paper` | `compiler/.build/stage1/paperc1` | 0.54 s |
| stage2 | stage1 | `compiler/.build/stage2/paperc2` | 0.56 s |
| stage3 | stage2 | `compiler/.build/stage3/paperc3` | 0.55 s |

All stages report `paper 2.0.0`; stage2 and stage3 pass the full suite and the
differential harness.

## Design decisions

* **One generic AST node.** Paper has no sum types and no `for`; a single
  `Node` record with a `kind`, literal payloads, child handles, argument vector
  and resolved type covers expressions, statements and top-level records.
  Optional children are zero handles guarded by flags (`F_HAS_RECV`,
  `F_HAS_VALUE`, `F_HAS_ELSE`, `F_HAS_INIT`).
* **Handles, not pointers.** Struct/class values are heap handles in Paper.
  Optional fields stay at the zero handle; the code only touches them when a
  flag or the node kind says they exist.
* **Linear tables instead of hash maps.** Scopes, functions, structs,
  constants, libraries and loading/linked sets are `Vector` scans.
* **Bytes for output.** Assembly, metadata, source text and shell capture use
  `bytes`, not repeated `string +`.
* **Exact codegen port.** Frames, slot allocation, label numbering, rodata
  interning and every instruction string mirror the 1.0.0 C++ code generator.
  Around 120 differential checks produced byte-identical assembly.
* **Raw syscalls for diagnostics.** The compiler writes errors and `paper asm`
  output with `inline__asm__` `write`/`exit` so buffered Paper output cannot be
  lost on an error exit.
* **Paper runtime by default.** `compiler/build.sh` builds the four runtime
  objects and merges them; the driver links that object unless `--runtime` or
  `PAPER_RUNTIME` selects another. The C++ runtime source is gone.

## Known gaps

* The bootstrap seed `compiler/bootstrap/paper` is a Linux x86-64 binary. A
  fresh checkout on another architecture needs a Paper compiler to seed the
  build; there is no longer a C++ stage0.
* `parse_int` rejects magnitudes above `INT64_MAX` even for a negative sign, so
  `"-9223372036854775808"` is reported as overflow instead of `INT64_MIN`.
* `%g` formatting is implemented in Paper with six significant digits,
  trailing-zero stripping and the `%g` exponent rule; subnormals and the exact
  shortest-round-trip edge cases are approximated.
* The compiler's lexer keeps string literal text in a NUL-terminated Paper
  string, so a literal containing an embedded `\0` is truncated at that byte in
  generated `.byte` data.
* The driver shells out to `mktemp`, `realpath`, `test`, `rm` and `mkdir`
  (through `Sys`) where 1.0.0 used libc/filesystem directly.
* The generated C bridge makes `stdout`/`stderr` unbuffered so embedded C
  output keeps its program order with Paper's raw writes. C code linked from a
  non-bridge library that writes stdio could still flush late.
* `PAPER_DEBUG_STAGE=lex|parse` is an internal debugging switch that stops the
  front end early. It is not part of the supported CLI.

## Reproduce

```sh
make
PAPER_BIN=./paper ./tests/run.sh

PAPER=compiler/bootstrap/paper OUT=compiler/.build/stage1/paperc1 \
  BUILD_DIR=compiler/.build/stage1 ./compiler/build.sh
PAPER=compiler/.build/stage1/paperc1 OUT=compiler/.build/stage2/paperc2 \
  BUILD_DIR=compiler/.build/stage2 ./compiler/build.sh
PAPER=compiler/.build/stage2/paperc2 OUT=compiler/.build/stage3/paperc3 \
  BUILD_DIR=compiler/.build/stage3 ./compiler/build.sh
PAPER_BIN=compiler/.build/stage3/paperc3 ./tests/run.sh

./tests/differential.sh ./paper compiler/bootstrap/paper \
  compiler/.build/stage2/paperc2 compiler/.build/stage3/paperc3

make runtime
./paper run examples/hello.paper
PAPER_LIBDIR=/tmp/pw PAPER_LIBPATH=/tmp/pw \
  ./paper compile PaperWindow/PaperWindow.paper --library
PAPER_LIBDIR=/tmp/pw PAPER_LIBPATH=/tmp/pw \
  ./paper build examples/paperwindow.paper -o /tmp/paperwindow
/tmp/paperwindow 5
```
