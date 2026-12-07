# Sync matrix — topic to evidence

One row per topic. "Anchors" are where the topic is documented; "skills" is
where it must be reflected; "evidence" is what settles a conflict. Use the row
as a checklist: read the anchors, read the skill text, run the evidence, mark
matches / stale / missing / contradiction.

`docs.html` anchors are `id=` values (`#types`, `#c-libraries`, ...).
`AGENTS.md` / `README.md` anchors are section headings.

## Runtime language

| Topic | AGENTS.md | README.md | docs.html | Skills | Evidence |
|---|---|---|---|---|---|
| CLI, commands, flags, version | Status, Compiler/repo map | Quick start, Commands | #build, #commands, #toolchain | `paper/SKILL.md` Workflow + cheat sheet | `./paper --help`, `./paper --version`, run each flag in `/tmp` |
| Files, comments, statements, identifiers, literals, escapes | Syntax preamble, Literals | Files/comments/statements, Types→literals | #lexical, #literals, #escapes, #statements | `paper/SKILL.md` rules 3/9, `language.md` Files/Imports | `tests/cases/literals.paper`, `arithmetic.paper`, `tests/errors/` |
| Imports (builtins, user libs, C tags) | Syntax→Imports, C interop | Imports | #imports, #compiling-library | `paper/SKILL.md` rule 6, `stdlib.md` Libraries | `src/library.paper:lib_find`, `tests/libs/consumer.paper` |
| Entry point, `main` forms, argv | Status, Syntax→Entry point | Entry point, examples/README | #entry-point, #main-signatures, #argv | `paper/SKILL.md` rule 5, `recipes.md` #2 | `tests/cases/main_args.paper`, `hello.paper`, `examples/args.paper` |
| Types and sizes | Types | Types | #types, #type-sizes, #integer-semantics | `paper/SKILL.md` Types, `language.md` Types | `src/types.paper:type_name_of`, `tests/cases/integers.paper`, `floats.paper` |
| Variables, scope, declarations | Variables | Variables and declarations | #variables, #declarations, #scope | `paper/SKILL.md` cheat sheet | `tests/cases/locals.paper`, error cases for redeclaration |
| Structs/classes, visibility, layout, methods | Structs and classes | Structs and classes | #structs, #struct-declaration … #struct-limits | `paper/SKILL.md` cheat sheet, `language.md` Structs, `paper-library/export-surface.md` | `tests/cases/structs.paper`, `classes.paper`, `tests/libs/structlib.paper` + `readelf` |
| Namespaces (functions/const/struct/class, qualified names, mangling, exports) | Namespaces | Namespaces | #namespaces, #library-metadata | `paper/SKILL.md` Types, `language.md` Namespaces, `paper-library/SKILL.md` + `build-and-link.md` | `tests/cases/namespaces.paper`, `tests/errors/namespace_*`, `tests/libs/nslib.paper` + `ns_consumer` |
| Functions, returns, ABI | Functions | Functions | #function-syntax, #returns, #calls-and-abi, #abi | `paper/SKILL.md` rule 5, `language.md` Functions | `tests/cases/functions.paper`, `src/codegen.paper` ABI order |
| Expressions, precedence, assignment | Expressions/operators | Expressions and operators | #precedence … #assignment | `paper/SKILL.md` Operators | `tests/cases/arithmetic.paper`, `control.paper`, `dynamic_ops.paper` |
| Casts and conversions | Casts and conversions | Casts | #casts, #explicit-casts, #implicit-conversions, #explicit-only | `paper/SKILL.md` Operators/rules, `language.md` Casts | `tests/cases/floats.paper`, `dynamic.paper`, error cases |
| Dynamic values | Dynamic values | Dynamic values | #dynamic-values, #dynamic-tags, #dynamic-operations | `paper/SKILL.md` runtime table, `language.md` Dynamic | `tests/cases/dynamic.paper`, `dynamic_ops.paper` |
| Control flow | Control flow | Control flow | #control-flow, #if-else, #while, #return, #blocks | `paper/SKILL.md` Control flow + rule 1 | `tests/cases/control.paper`, `exitcode.paper` |
| Runtime/memory/failure/overflow | Known limitations | Runtime and memory, Limitations | #runtime, #memory-model, #failure-model, #overflow, #limitations | `paper/SKILL.md` rules, `language.md` Errors | `tests/cases/exitcode.paper`, runtime error cases; run a failing program |

## Runtime libraries

| Topic | AGENTS.md | README.md | docs.html | Skills | Evidence |
|---|---|---|---|---|---|
| MainLib (`print`/`input`/`getch`/`alloc`/`strlen`) | MainLib | MainLib | #mainlib | `stdlib.md` MainLib, `paper/SKILL.md` table | `tests/cases/hello.paper`, `input.paper`, `alloc` error cases |
| StdFileIO (`file`, open/append/write/read) | StdFileIO | StdFileIO | #stdfileio | `stdlib.md` StdFileIO | `tests/cases/fileio.paper`, `file_handle_open.paper` |
| Rnd_O (`rnd`, buffer ≥64, int/double) | Rnd_O | Rnd_O | #rnd-o | `stdlib.md` Rnd_O | `tests/cases/rnd.paper` |
| Vector (`Vector<T>`, indexing, append/length) | Vector | Vector | #vector-library | `stdlib.md` Vector, `paper/SKILL.md` table | `tests/cases/vector.paper`, nested vector case |
| Inline assembly | Inline assembly | Inline assembly | #inline-assembly, #inline-asm-libraries | `stdlib.md` Inline assembly, `paper-library` build-and-link | `tests/cases/inline_asm.paper`, `tests/libs/mathlib.paper:seven` |
| C interoperability | C interoperability | C interoperability | #c-interoperability, #c-functions-* , #c-libraries, #c-restrictions | `stdlib.md` C interoperability | `tests/cases/c_ffi.paper`, `tests/libs/cmathlib.paper`, `nm`/`readelf` |
| Bundled `math` | Bundled math library | Bundled math library | #runtime-libraries (math rows) | `stdlib.md` Bundled libraries | `math/math.paper`, `tests/libs/math_consumer.paper` |
| Bundled `Threads` | Bundled Threads library | Bundled Threads library | #threads | `paper/SKILL.md` runtime table, `stdlib.md` Bundled libraries, `recipes.md` #27, `paper-library/recipes.md` | `Threads/Threads.paper`, `tests/libs/threads_consumer.paper`, `readelf -p .paper_exports` |
| Bundled `StringMath` | Bundled StringMath library | Bundled StringMath library | #stringmath | `paper/SKILL.md` runtime table, `stdlib.md` Bundled libraries, `recipes.md` #18, `paper-library/recipes.md` #10 | `StringMath/StringMath.paper`, `tests/libs/stringmath_consumer.paper`, `readelf -p .paper_exports` |
| Bundled `PaperWindow` | Bundled PaperWindow | Bundled PaperWindow | #paperwindow | `stdlib.md` Bundled libraries | `PaperWindow/PaperWindow.paper`, `examples/paperwindow.paper`, `tests/libs/structlib.paper` |

## Packaging and toolchain

| Topic | AGENTS.md | README.md | docs.html | Skills | Evidence |
|---|---|---|---|---|---|
| Library naming, output path, `PAPER_LIBDIR`/`PAPER_LIBPATH`, search order | Libraries (.o) | Libraries (.o), Commands | #compiling-library, #library-example | `paper-library/SKILL.md` output rules, `build-and-link.md` | `src/driver.paper:drv_resolve_library_output`, `librarySearchDirs`; run a build |
| Exported symbols and metadata `paperlib 2` | Libraries (.o) | Libraries (.o) | #library-metadata, #library-dependencies | `paper-library/SKILL.md` metadata, `build-and-link.md` | `readelf -p .paper_exports`, `nm -g`, `src/driver.paper:drv_library_metadata` |
| Struct/class export, defaults, privacy | Libraries (.o) | Libraries (.o) | #library-metadata | `paper-library/export-surface.md`, `paper/SKILL.md` structs | `tests/libs/structlib.paper` + consumer; defaults/private probes |
| Dependency chains, cycles, transitive linking | Libraries (.o) | Libraries (.o) | #library-dependencies | `paper-library/SKILL.md` rule 7, `recipes.md` #5 | build `basemath → geomath → app`, drop direct import |
| C inside a library (bridge merge, prefixed wrappers, `clib`) | C interoperability | C interoperability | #c-libraries | `paper-library/SKILL.md` rule 8, `build-and-link.md` C interop | `tests/libs/cmathlib.paper`, `grep -a clib`, `nm` wrapper |
| C wrapper symbols and link flags | C interoperability | C interoperability | #c-libraries, #c-flags | `build-and-link.md` | `paper compile --library`, `nm -g` |
| `install.sh` and the library store | Compiler/repo map | Quick start | #toolchain | `stdlib.md` install.sh | `install.sh`; dry-run with `PAPER_LIBDIR=/tmp/...` |
| Examples index and run commands | Compiler/repo map | Quick start | #examples, #example-* | `paper/SKILL.md` Workflow, `recipes.md` | run each `examples/*.paper`; `examples/README.md` table |
| Compiler source map and tests | Compiler/repo map | Compiler structure | #pipeline, #repo-map | `paper/SKILL.md` intro, `paper-library/build-and-link.md` | `ls src`, `tests/run.sh` structure |

## Drift hotspots

These change often and are the usual stale-skill suspects:

1. **Version strings.** `src/driver.paper:kVersion`, `docs.html` eyebrow and footer,
   `paper --version`. All must agree; the skills carry no version.
2. **CLI usage.** Adding a flag or subcommand changes `usage()`, README's command
   table and docs `#commands`; skills repeat the common subset.
3. **Error messages.** Any sema/codegen change can break the cookbook; rebuild
   from `tests/errors/*.expect` and a fresh reproduction.
4. **Metadata format.** A new key or changed type spelling invalidates both
   `paper-library` metadata tables and every library recipe.
5. **Bundled library APIs.** `math.*` names/semantics,
   `StringMath.strmath` methods and `PaperWindow.Window`/`Mouse` members drift
   independently of the language.
6. **Library limits.** Currently: private namespace members are omitted (no
   per-symbol selective export; namespace-subtree filters only), no cycles,
   structs not in `Vector`/`dynamic`/C signatures, defaults not exported. If any
   limit is lifted, update `paper` limitations, `paper-library`
   export surface, README and docs together.
7. **Entry point forms.** New `main` signature or argv handling changes three
   docs and the skills' rules.
8. **Builtin import list.** `isBuiltinLibraryName` is the authority; adding a
   sixth builtin invalidates reserved-name lists in both skills.
