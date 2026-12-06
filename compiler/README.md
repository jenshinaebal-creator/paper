# Paper 2.0.0 — Paper-hosted compiler

2.0.0 is an implementation rewrite. The language, CLI, diagnostics, calling
convention, generated assembly and `paperlib 2` metadata are unchanged. The
oracle is the frozen C++ compiler in `src/` (stage0, still built by `make` as
`./paper`); everything in `compiler/` is the new implementation, written in the
Paper subset that it compiles.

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
| `compiler/build.sh` | concatenates the modules into `.build/compiler.paper`, appends the embedded default-runtime blob, and invokes stage0 |

`build.sh` reads the raw `PAPER_RUNTIME` string out of `src/runtime.cpp` and
turns it into a Paper string literal. That keeps the default runtime byte-for-
byte identical to the C++ compiler's embedded runtime, so stage1 can build
executables before the Paper runtime is linked. `runtime/` is the alternative
runtime (see below), selected with `--runtime`, exactly as in 1.0.0.

## Build

```sh
make compiler                        # stage0 (./paper) builds compiler/.build/paperc
PAPER=compiler/.build/paperc BUILD_DIR=compiler/.build/stage2 \
  OUT=compiler/.build/paperc2 compiler/build.sh
```

`build.sh` additionally uses `python3` to escape the embedded runtime literal and
`PAPER`/`BUILD_DIR`/`OUT` select the stage, scratch directory and binary. The
concatenated source is `BUILD_DIR/compiler.paper`.

## Verification

* `PAPER_BIN=compiler/.build/paperc ./tests/run.sh` — the full suite
  (127 checks) against the new compiler and the new Paper runtime.
* `tests/differential.sh [stage0] [stageN...]` — for every file under
  `tests/cases`, `tests/errors` and `tests/libs` it compares `paper asm`
  output (assembly **and** `.paper_exports`) byte-for-byte, then compiles/runs
  programs with each compiler and compares stdout, stderr and exit status.
  It also builds each library store with each compiler and compares every
  consumer. Current result: 119 checks, 0 failures with stages 1, 2 and 3.
* `make test` with `PAPER_BIN` set to each stage: 127/127 passed for stage1,
  stage2 and stage3. The Paper runtime slice is built and run by the same
  script.

The compiler is deterministic: `paper asm` for every suite input, every library
and all four runtime sources is byte-identical between stage0, stage1, stage2
and stage3. `paperc`, `paperc2` and `paperc3` differ only in ELF build-id bytes
emitted by the linker; their behaviour and their output are identical.

## Three-stage bootstrap record

Commands, in order, from the repository root:

```sh
make
PAPER=./paper BUILD_DIR=compiler/.build OUT=compiler/.build/paperc ./compiler/build.sh
PAPER=compiler/.build/paperc BUILD_DIR=compiler/.build/stage2 OUT=compiler/.build/paperc2 ./compiler/build.sh
PAPER=compiler/.build/paperc2 BUILD_DIR=compiler/.build/stage3 OUT=compiler/.build/paperc3 ./compiler/build.sh
```

Recorded timings (wall clock, including concatenation, stage0/stage1 compiler
run and the `g++` link; Linux x86-64, warm cache):

| Stage | Built by | Output | Time |
|---|---|---|---|
| stage1 | `./paper` (C++ stage0) | `compiler/.build/paperc` | 1.14 s |
| stage2 | stage1 | `compiler/.build/paperc2` | 1.23 s |
| stage3 | stage2 | `compiler/.build/paperc3` | 1.32 s |

All three binaries report `paper 2.0.0`. Stage2 is the first compiler built by
the rewrite; stage3 is built by stage2 from the same sources and is the
fixed-point check. Both pass the full suite and the differential harness
against stage0. Recorded SHA-256 (these differ by ELF build-id bytes, not by
compiler behaviour):

```
05038a06743af450feeb560958ad6d0301088b2fa343cd7e6d9bb2b49d641c98  paperc
304995cab191ac28ea35f06bf5e693f41149650fe1366468386c28e32bf90e58  paperc2
8e7704c26a481215e182f26d62a0fb1acf8c0710a7f9d5ce578d3334bfdf4402  paperc3
```

## Design decisions

* **One generic AST node.** Paper has no sum types and no `for`; a single
  `Node` record with a `kind`, literal payloads, child handles, argument vector
  and resolved type covers expressions, statements and top-level records. This
  keeps the parser, sema and codegen ports close to `src/ast.h`.
* **Handles, not pointers.** Struct/class values are heap handles in Paper.
  Self-referential fields (`Node.a`, `Node.b`, `Type.pointee`) default to the
  zero handle; the code only touches them when a flag or the node kind says
  they exist. Optional receivers use `F_HAS_RECV`, `return` uses
  `F_HAS_VALUE`, `if` uses `F_HAS_ELSE`.
* **Linear tables instead of hash maps.** Scopes, functions, structs,
  constants, libraries and loading/linked sets are `Vector` scans. The inputs
  are small; this avoids needing a map type the language does not have.
* **Bytes for output.** Assembly, metadata, source text and shell capture use
  `bytes`, not repeated `string +`, so codegen stays linear in output size.
* **Exact codegen port.** Frames, slot allocation, label numbering, rodata
  interning and every instruction string mirror `src/codegen.cpp`. That is why
  the assembly comparison is byte-identical rather than merely equivalent.
* **`os_exit` and raw writes.** Diagnostics and `paper asm` use `inline__asm__`
  syscalls (`write`, `exit`) so stdout written by the compiler is not lost when
  an error exits; normal Paper `print`/`eprint` are used by tests only.
* **Library metadata and C bridge.** `src/library.cpp` and `src/cffi.cpp` are
  ported directly; the generated bridge text and the `paperlib 2` lines match
  stage0, including the `paper_cwrap_<prefix>_<name>` naming rule.

## Runtime

`runtime/MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper` and `Vector.paper`
are pure Paper plus `inline__asm__` Linux x86-64 syscalls (`read`, `write`,
`open`, `close`, `lseek`, `fstat`, `mmap`, `exit`, `execve`, `fork`, `pipe`,
`wait4`, `ioctl`). They have no `<C_IMPORT>`/`<C_LIB>` and no embedded C. The
exported symbol names, two-word dynamic return convention, error text and
observable behaviour are unchanged. `runtime/build.sh` and `--runtime` keep
working; the embedded C++ runtime remains the default for `paper build/run`
without `--runtime`, matching 1.0.0 semantics.

The runtime allocator is an mmap-backed bump allocator (no free), because the
C++ runtime also never frees. `%g` formatting is implemented in Paper with six
significant digits, trailing-zero stripping and the `%g` exponent rule; string
comparison, `parse_int`, `parse_float`, `bytes`, `Vector`, files, `sys.run`,
`sys.run_capture`, `sys.env`, `input` and raw-mode `getch` are implemented
directly. `sys.env` reads `/proc/self/environ` because the Paper `main` ABI
does not carry `envp`; child processes receive the same environment block.

## Known gaps

* The default runtime is still the C++ runtime source embedded by stage0.
  `runtime/` is the pure-Paper runtime and is selected with `--runtime`; using
  it as the default would require the driver to build and link four Paper
  library objects on every invocation.
* With `--runtime`, Paper output uses raw `write` syscalls while C code linked
  through the bridge may buffer in libc `stdio`. In a program that mixes C
  `printf` output with Paper `print`, the C lines are flushed at process exit
  and can appear after the Paper lines (this is why `c_ffi` is not part of the
  `--runtime` suite slice). The `PaperWindow` example uses C only for X11 and
  is unaffected.
* The compiler's lexer keeps string literal text in a NUL-terminated Paper
  string, so a literal containing an embedded `\0` is truncated at that byte in
  generated `.byte` data. No shipped test or library uses embedded NULs in
  string literals.
* `parse_int` rejects magnitudes above `INT64_MAX` even for a negative sign, so
  `"-9223372036854775808"` is reported as overflow instead of `INT64_MIN`.
* `%g` formatting handles the language's usual range but is not a full
  replacement for libc `printf`: subnormals and the exact shortest-round-trip
  edge cases are approximated with six significant digits.
* The driver shells out to `mktemp`, `realpath`, `test`, `rm` and `mkdir`
  (through `Sys`) where 1.0.0 used libc/filesystem directly. The commands are
  quoted; `PAPER_CXX`, `PAPER_LIBDIR` and `PAPER_LIBPATH` keep their meaning.
* `PAPER_DEBUG_STAGE=lex|parse` is an internal debugging switch that stops the
  front end early. It is not part of the supported CLI.

## Reproduce

```sh
make
make compiler
PAPER_BIN=compiler/.build/paperc ./tests/run.sh
./tests/differential.sh ./paper compiler/.build/paperc
PAPER=compiler/.build/paperc BUILD_DIR=compiler/.build/stage2 OUT=compiler/.build/paperc2 ./compiler/build.sh
PAPER_BIN=compiler/.build/paperc2 ./tests/run.sh
./tests/differential.sh ./paper compiler/.build/paperc2
PAPER=compiler/.build/paperc2 BUILD_DIR=compiler/.build/stage3 OUT=compiler/.build/paperc3 ./compiler/build.sh
PAPER_BIN=compiler/.build/paperc3 ./tests/run.sh
./tests/differential.sh ./paper compiler/.build/paperc3
make runtime
```
