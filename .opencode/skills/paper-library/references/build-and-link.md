# Paper libraries — build, search, link and metadata

Everything here is implemented in this repo: `src/driver.paper`
(driver and metadata writer), `src/codegen.paper` (exported symbols),
`src/library.paper` (ELF reader, metadata, resolver),
`src/cffi.paper` (C bridge), `src/sema.paper` +
`src/sema_expr.paper` (import visibility).

## What a library is

`paper compile lib.paper --library` runs the normal frontend (lex, parse, sema
in library mode), emits assembly with `.globl paper_fn_<name>` for every
non-builtin function (dots in qualified names become underscores), appends a
non-alloc `.paper_exports` section, assembles it, and optionally merges a C
bridge with `ld -r`. The result is one relocatable object:

```text
lib.o
├── .text          paper_fn_* (functions), paper_m_<Type>_* (methods)
├── .rodata        string literals, float constants
├── .rela.text     calls to runtime symbols and C wrappers
├── .paper_exports paperlib 2 metadata (PROGBITS, non-alloc)
├── .symtab        T paper_fn_geo_sum / T paper_m_Vec2_sum / T paper_fn_nslib_make;
│                  U paper_missing_return; C paper_src_file / C paper_src_line
└── .note.GNU-stack
```

The object **does not link the runtime**. `paper_missing_return`, `paper_print`,
`paper_alloc`, `paper_str`, `paper_string_split`, `paper_vec_*` and any external
C symbol stay undefined until a consumer executable links the library, the
runtime and the C libraries. The generated `paper_cwrap_<lib>_*` wrappers are
defined in the merged object; calls in `.text` target them.

Every object also emits the common symbols `paper_src_file` and `paper_src_line`
and writes both before each statement, with a `lea` of the interned source path.
The path is the string the compiler was given, so an abort inside library code
prints `(lib.paper:line)`; the linker folds all objects' common definitions into
one pair. Inline assembly statements do not update the location.

## Commands

| Command | Does |
|---|---|
| `paper check lib.paper --library` | lex/parse/sema only; validates metadata types, rejects `main`; does not compile the C bridge |
| `paper asm lib.paper --library` | prints assembly **including** the `.paper_exports` byte section |
| `paper compile lib.paper --library` | builds the `.o` into the library directory |
| `paper compile lib.paper --library -o /tmp/x/lib.o` | explicit path override |
| `paper compile lib.paper --library --keep` | keeps temp assembly/bridge, prints the directory |
| `paper compile lib.paper --library --c-include dir --c-flag -DFOO` | passes flags to the C bridge compile |

Recognised by the driver: `--library` is only valid with `paper compile`,
`paper asm` and `paper check`. `paper build`/`paper run` have no library mode;
they build executables that import already-built objects.

## Output naming and location

`resolveLibraryOutput`:

1. No `-o`: `$PAPER_LIBDIR/<input-basename>.o` (default `/lib/paper`).
2. `-o` without `/` or `\`: `$PAPER_LIBDIR/<output>` (bare names stay in store).
3. `-o` containing a directory separator: used verbatim.
4. `.o` is appended when missing.

`libraryNameFromOutput` takes the final basename, strips `.o`, and that becomes
the import name. Therefore:

* `-o Renamed.o` renames the library to `Renamed`; the metadata says
  `name Renamed`; importing `<IMPORT>geo<IMPORT>` against it fails with
  `library metadata names itself 'Renamed' but it was imported as 'geo'`.
* A name that is not a Paper identifier aborts before compiling:
  `library output name 'bad-name' is not a valid Paper identifier`.
* Built-in names are reserved: `library name 'Vector' is reserved for a
  built-in library`.
* Renaming the input's basename without `-o` renames the library the same way.

`PAPER_LIBDIR` affects **output and search**. `PAPER_LIBPATH` affects search
only, colon separated. Search order for `<Name>.o`:

1. `$PAPER_LIBDIR` (default `/lib/paper`)
2. directory of the importing `.paper` / `.o`
3. current working directory
4. each entry of `$PAPER_LIBPATH`

Dependencies are resolved recursively from the *object's* directory too, so a
library that imports a sibling object keeps working when both live in the same
store. Cycles and name mismatches are hard errors.

Import syntax `<IMPORT>Name<IMPORT>` installs every exported name;
`<IMPORT>Name.Space<IMPORT>` installs only declarations whose qualified name is
`Space` or starts with `Space.` (free functions, constants, structs/classes and
their methods). Filtering a built-in library and a filter that matches nothing
are compile errors. A selected function's signatures still need their types to
be in the selected subtree; import the enclosing namespace when in doubt.

## Exported symbols

| Source | Symbol | Exported? |
|---|---|---|
| `function<int> add(...)` | `paper_fn_add` | yes, `.globl` |
| `function<int> add` inside `namespace geo` | `paper_fn_geo_add` | yes, exported as qualified `fn geo.add` |
| `function<int> helper(...)` used privately | `paper_fn_helper` | yes — there is no private function |
| `class Stack { function<int> push() }` | `paper_m_Stack_push` | yes, but not in the global function table |
| runtime builtin `print`, `str`, `string_split`, `panic`, `file.read_all`, … | `paper_print`, `paper_str`, … | never re-emitted; unresolved until consumer links the runtime |
| source-location state (every object) | `paper_src_file`, `paper_src_line` | common (C) symbols; codegen writes them before each statement |
| imported library function | `paper_fn_<name>` | not re-emitted; call resolves at consumer link |
| `__C__function<T> f()` | `paper_cwrap_<lib>_f` | yes, prefixed with the library name |
| embedded C body | static C function inside the merged bridge | no |

Methods are globally visible symbols (`paper_m_<Type>_<name>`, dots in a
qualified owner become underscores) and the source style is `obj.method()`.
Metadata emits one `method` entry per method without the hidden receiver;
methods are not emitted as global `fn` entries. Two libraries may both export
`push` on different structs; two may not export the same global function,
qualified name or struct name — that is the `duplicate function` /
struct-conflict diagnostic at import time.

## Metadata format (`paperlib 2`)

Emitted by `drv_library_metadata()` in `src/driver.paper`, in this order: header, name,
imports, constants, functions, structs, methods, clibs.

```text
paperlib 2
name cmathlib
import MainLib
import Vector
const CMATH_SCALE double 0x3fe0000000000000
fn cmath_sqrt double double
fn sum int64 Vector<int64>
fn node_total int64 Vector<Node>
fn add int64 Counter*,int64
struct Vec2 struct 16 x:int64:0,y:int64:8
struct Counter class 8 value:int64:0:private
struct Node struct 16 value:int64:0,next:Node:8
method Counter add int64 int64
method Counter get int64
clib m
```

Rules the reader enforces (`lib_read_object` in `src/library.paper`):

* First non-empty line must be `paperlib 1` or `paperlib 2`; `const` requires 2.
* Exactly one `name`; it must be an identifier and must equal the import name.
* `const <name> <type> <value>` — identifier name, allowed type
  (bool/char/integer/double/string), non-empty canonical value; duplicates
  rejected. Consumers inline the value.
* `fn <name> <return> [<p1>,<p2>,...]` — every non-builtin function, including
  methods, whose first parameter is the hidden `this` (`Counter*` here). Types
  parsed by `types::parseTypeName`; `void` parameters rejected; `main` rejected;
  duplicate function names rejected. `bytes`, `Vector<Name>` and `Map<K,V>` are
  valid.
* `method <Struct> <name> <return> [<p1>,...]` — callable signature without
  `this`; owner must exist in the same metadata; duplicate `Owner.method`
  rejected.
* `struct <Name> <struct|class> <size> <field>:<type>:<offset>[:private][,...]`
  — size must be positive, 8-byte aligned, ≤ 2^24; offsets 8-byte aligned;
  each field must fit (`dynamic` = 16 bytes, everything else = 8); duplicate
  field names rejected.
* `clib <name>` — no whitespace; values starting with `-` pass through to the
  link line verbatim (e.g. `-l:libX11.so.6`).
* Unknown keys are hard errors, which is the forward-compatibility guard:
  older readers reject newer objects. Rebuild libraries after upgrading the
  compiler.
* Struct field types and method signatures are resolved in a post-pass, so a
  struct may name another struct declared later in the same object.

### Imported structure

Sema installs imported structs into `Program::structs` before consumer layout,
marked `StructInfo::isImported`: layout is authoritative and is not recomputed
or re-exported. Imported methods become `isBuiltin` entries linked into the
owner's method list so `obj.method()` resolves. Consequences for consumers:

* Declaring a local of an imported struct allocates the recorded size and
  **does not run explicit field initialisers** (they are not in the metadata):
  scalar fields start zeroed, nested struct fields are allocated, and
  `Vector`/`Map`/`bytes` fields start as empty handles. Provide an exported
  `init` for the state an initialiser carried.
* Field privacy **is** recorded (`:private`) and enforced on access.
* Method privacy is **not** recorded — every imported method is callable.
* `T*` and `T` handles work: a struct argument is already the object address.
* A consumer struct with the same name is a hard conflict; no partial merge.

## C interop inside a library

`paper compile --library` compiles the generated bridge
`paper_c_bridge.c` with `g++ -x c -std=gnu11 -O2 -c`, then merges it into
`library.o` with `ld -r`. Result: one `.o` containing Paper code, C wrappers
and embedded C bodies.

* `__C__function<T> f(...) { ... }` — raw C body compiled into the bridge.
* `__C__function<T> f(...);` — external C symbol; the `<C_IMPORT>` header must
  prototype it.
* Wrapper symbols are `paper_cwrap_<Library>_<name>`, so two libraries can wrap
  the same C symbol without colliding.
* Every `<C_LIB>` becomes `clib <name>` metadata; the consumer's link line gets
  the flag automatically. The consumer never needs the C header.
* C functions themselves are not exported to Paper consumers — expose them
  through ordinary Paper wrapper functions.
* `paper check --library` validates C signatures but does not compile the
  bridge; `paper compile --library` does.
* C type mapping: `void`, `bool`, `char`, `int8..int64`/`int`, `float`,
  `double`, `string` → `char*`, `T*` → `void*`. Rejected: `dynamic`, `file`,
  `Vector<T>`, `wstring`, `strutf16`, structs, function pointers.

## Inline assembly inside a library

`<IMPORT>assembly<IMPORT>` plus `inline__asm__(...)` works in library functions;
the raw text is emitted into the library `.text` and exported with the function.
The usual constraints apply: no operand constraints, no clobber tracking,
`rbp`/`rsp` and stack alignment are the author's responsibility. Do not return
from an exported function by hand unless you fully control the frame — use
`return` and let codegen emit the epilogue.

## Driver pipeline details

`commandCompileLibrary`:

1. Resolve output and library name; validate identifier/reserved name.
2. Run the frontend with `libraryMode=true` and the C wrapper prefix = library
   name.
3. `CodeGen(..., exportFunctions=true)` — `.globl` on every user function and
   method.
4. Append `.paper_exports` via `.byte` directives.
5. Assemble with the system `as` (GNU as, Intel syntax).
6. If C functions exist: build the bridge, compile it, `ld -r library.o
   bridge.o -o merged.o`.
7. Copy the object into place. Success is silent (exit 0); `--keep` preserves
   the temp dir and prints it on stderr.

Failures print `paper: ...` on stderr and exit nonzero; the object is not left
half-written in the store.

## install.sh integration

`./install.sh` builds the compiler, installs `/bin/paper`, and compiles every
`math/*.paper`, `libs/*.paper`, `PaperWindow/*.paper` and
`StringMath/*.paper`, `Threads/*.paper` into `$PAPER_LIBDIR` (default `/lib/paper`) via:

```sh
paper compile "$src" --library -o "$staging/$name.o"
```

Staging first, then `install`, is what keeps an unprivileged build from writing
into a root-owned store. Add a new bundled library by dropping `libs/foo.paper`
in place; the script derives the name from the basename, so the file must be
named for its import.

## Legacy / hand-written metadata

Hand-writing `.paper_exports` into an assembly file is possible (the reader
accepts space or comma field separators, `\r\n`, blank lines, duplicate
`import`/`clib` lines collapse), but not recommended: the compiler emits and
validates the same format, and the version guard means hand-written objects
must be rebuilt when `paperlib 2` changes. Use `readelf -p .paper_exports` to
inspect, never `strings` alone (symbol names in `.strtab` can look similar).
