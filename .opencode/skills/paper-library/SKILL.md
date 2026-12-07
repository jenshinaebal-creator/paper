---
name: paper-library
description: Build, export, test and ship a Paper library — one `.paper` file compiled to a relocatable `.o` with `paper compile --library`, imported by basename with `<IMPORT>Name<IMPORT>`. Use when packaging Paper code for reuse, designing an exported function/struct/class surface (including namespace grouping), embedding C or inline asm in a library, building dependency chains, writing a consumer executable, or debugging library name, metadata, link and import errors.
---

# Paper libraries

A Paper library is **one source file → one ELF64 relocatable `.o`**. There are no
source modules, no header files and no linker scripts for Paper code. The
consumer writes `<IMPORT>Name<IMPORT>` and the compiler reads `Name.o`'s
`.paper_exports` section for signatures, struct layouts and methods.

The deal:

* **Public by default; private namespace members stay private.** Every public
  non-builtin function is exported. `namespace Name` groups names as
  `Name.fn` / `Name.Type`; `private` namespace members and private types are
  omitted from metadata. No dead-code strip.
* **Import name = object basename.** `geo.paper` → `geo.o` → `<IMPORT>geo<IMPORT>`.
  `<IMPORT>geo.Space<IMPORT>` imports only the `Space` namespace subtree.
* **No `main`.** Library mode rejects it; zero functions is legal but pointless.
* **Runtime is not linked.** The `.o` keeps runtime calls (`paper_print`,
  `paper_string_split`, `paper_vec_*`, …) undefined until a consumer executable
  links against it. A library may call any runtime builtin — `print`, `str`,
  `string_split`, `panic`, `file.read_all`, … — with the matching `<IMPORT>` in
  the library; the consumer's runtime resolves them.
* **Runtime errors name the producer.** Codegen writes `paper_src_file`/
  `paper_src_line` before each statement, so an abort inside library code prints
  `(lib.paper:line)` using the path recorded when the library was compiled, not
  the consumer's call site. Those globals are common symbols shared at link.
* **Rebuild after compiler changes.** Producers emit `paperlib 2`; readers also
  accept `paperlib 1` (without constants), and unknown metadata keys are hard
  import errors.

Language syntax: see the `paper` skill. This skill covers the packaging layer.

## Fast path (verified, no root)

`src/` hosts the compiler; `make` builds `./paper` and its runtime object.
The commands below work with `./paper` or any bootstrap stage.

```sh
cd /tmp/paper-work
export PAPER_LIBDIR=/tmp/paper-libs                # store for output AND search

/path/to/paper check geo.paper --library           # type-check library mode
/path/to/paper compile geo.paper --library         # -> $PAPER_LIBDIR/geo.o
readelf -p .paper_exports $PAPER_LIBDIR/geo.o      # verify the exported surface

/path/to/paper run app.paper                       # consumer: <IMPORT>geo<IMPORT>
```

`PAPER_LIBDIR` defaults to `/lib/paper` (often root-owned). Always set it in
tests and CI so a build never needs `sudo` and never pollutes the real store.

## The two files

Library `geo.paper`:

```paper
<IMPORT>MainLib<IMPORT>

struct Vec2 {
    int x = 0;
    int y = 0;
    function<int> sum() {
        return x + y;
    }
}

class Stack {
private int64 depth = 0;
public function<int64> push() {
    depth = depth + 1;
    return depth;
}
}

function<int64> geo_sum(Vec2*: point) {
    return point.x + point.y;
}
```

Consumer `app.paper` — the structs arrive from metadata, never redeclare them:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>geo<IMPORT>

function<int> main() {
    Vec2 v;
    v.x = 4;
    v.y = 5;
    print(v.sum());        // 9
    print(geo_sum(v));     // 9
    Stack s;
    print(s.push());       // 1
    print(s.push());       // 2
    return 0;
};
```

## Golden rules

1. **Name the file for the import.** Basename must be a Paper identifier and
   must not be `MainLib`, `StdFileIO`, `Rnd_O`, `Sys`, `Vector`, `Maps` or
   `assembly`. The compiler refuses reserved names.
2. **Namespace the public API.** Put related exports in `namespace geo` and
   consumers call `geo.sum`, `geo.Doc`; freestanding names should still be
   prefixed (`geo_sum`). Everything is exported and a clash with a consumer or
   another library is a hard `duplicate function` error.
3. **No `main`, no top-level statements.** Imports, functions, structs,
   classes, `const` and `namespace` blocks only. Shared state lives in
   struct/class instances passed as handles.
4. **Struct/class layout is exported; explicit field initialisers are not.** A
   consumer's `Vec2 v;` zeroes scalar fields even when the library declared a
   default, and recursively allocates nested struct fields. `Vector`/`Map`/
   `bytes` fields are created empty by the consumer's allocation, never left as
   zero handles. Provide an exported `init(...)` for the state an initialiser
   carried and for invariants.
5. **Field privacy is exported; method privacy is not.** Imported private fields
   stay private. Every imported method is callable from outside.
6. **Methods resolve through their owning type in source** (`v.sum()`).
   Metadata records each method once, as a `method` line without the hidden
   `this`; method bodies are not exported as global `fn` entries. Their symbols
   are `paper_m_<Type>_<name>`, so two types can both define `push`. Qualified
   owners mangle dots to underscores (`paper_m_ns_T_sum`).
7. **Direct imports only are visible.** A → B → C: A's consumer can import A and
   call A's functions; to call C's functions it also writes `<IMPORT>C<IMPORT>`.
   `<IMPORT>A.Space<IMPORT>` installs only the `Space` subtree of A; a filter
   matching nothing is an error. The C object still links transitively through B.
8. **C and inline asm work in libraries.** The C bridge is merged with `ld -r`
   into the same `.o`, wrapper symbols are prefixed `paper_cwrap_<Library>_…`,
   and every `<C_LIB>` becomes `clib` metadata so the consumer links it without
   knowing the header.
9. **A consumer cannot see bodies.** Design the exported signatures as the
   contract; changing a struct layout or signature requires rebuilding every
   consumer.
10. **One library, one concern.** Composition beats a monolith: small
    dependency-chained objects are cheap to rebuild and test.

## Build → verify → consume

```sh
# 1. static check in library mode
paper check lib.paper --library

# 2. build into a scratch store (never /lib/paper in tests)
PAPER_LIBDIR=/tmp/paper-libs paper compile lib.paper --library
PAPER_LIBDIR=/tmp/paper-libs paper compile lib.paper --library -o /tmp/paper-libs/lib.o

# 3. inspect the contract
readelf -p .paper_exports /tmp/paper-libs/lib.o
readelf -S /tmp/paper-libs/lib.o | grep paper_exports
nm -g /tmp/paper-libs/lib.o | grep ' T paper_'

# 4. consumer
PAPER_LIBDIR=/tmp/paper-libs paper run app.paper

# 5. regressions
make test
```

`paper compile --library --keep` preserves the generated assembly and bridge
(look for the printed temp directory) when a link step misbehaves.

## Output path rules

| Invocation | Result |
|---|---|
| `paper compile geo.paper --library` | `/lib/paper/geo.o` (or `$PAPER_LIBDIR/geo.o`) |
| `... --library -o geo.o` | bare name, still goes to the library directory |
| `... --library -o /tmp/lib/geo.o` | path with a directory = explicit override |
| `... --library -o Renamed.o` | import name becomes `Renamed`, not `geo` |

`PAPER_LIBDIR` changes both where objects are written and where they are found.
`PAPER_LIBPATH` (colon separated) only adds search directories. Search order:
`PAPER_LIBDIR`, importing source directory, cwd, `PAPER_LIBPATH`.

## Metadata contract

```text
paperlib 2
name geo
import MainLib
const GEO_SCALE int64 3
const GEO_TAG string 67656f
fn sum int64 Vec2*
fn push int64 Stack*
fn geo_sum int64 Vec2*
fn node_total int64 Vector<Node>
struct Vec2 struct 16 x:int64:0,y:int64:8
struct Stack class 8 depth:int64:0:private
struct Node struct 16 value:int64:0,next:Node:8
method Vec2 sum int64
method Stack push int64
```

* Every public non-builtin function is recorded once as an `fn` entry.
  Namespaced declarations are recorded qualified (`fn math.abs ...`); methods
  appear only as `method` lines, binding the callable signature to the owning
  struct. `private` namespace functions/constants/types are omitted from
  metadata.
* `const <name> <type> <value>` exports compile-time constants (version 2).
  Values are decimal for bool/char/integers, `0x`+16 hex digits for double, hex
  bytes for string (`-` = empty). The consumer inlines them; there is no symbol.
  Private constants are omitted.
* `struct` records size and every field offset, so the consumer allocates the
  same layout; `dynamic` fields take 16 bytes, other fields 8. Struct fields may
  refer to the same struct (`Node next`) or another imported struct. Private
  namespace structs/classes are omitted, and public signatures cannot reference
  them.
* `Vector<Name>` is a valid metadata type and the consumer installs the
  imported struct before checking it. `Map<K,V>` is valid too; because the
  spelling contains a comma, metadata parameter and field lists are split only
  at angle-bracket depth 0.
* `clib` lines are C libraries the consumer link line must include.
* Unknown keys, duplicate structs/methods/constants, unaligned sizes and
  out-of-bounds offsets are hard import errors.
* Readers accept `paperlib 1` (no constants) and `paperlib 2`; producers always
  emit version 2.

Full details: `references/build-and-link.md`.

## Verification gates

Ship a library only when all of these pass:

- [ ] `paper check lib.paper --library` clean.
- [ ] `paper compile lib.paper --library` clean; object exists in the store.
- [ ] `readelf -p .paper_exports lib.o` shows exactly the intended `fn`,
      `struct`, `method`, `clib` lines and the right `name`.
- [ ] A source containing `main` compiled with `--library` fails with
      `'main' is not allowed in a library` (negative test).
- [ ] A consumer imports the library and calls every exported function and
      method — including a struct passed to a `T*` parameter.
- [ ] Runtime builtins used by the library (`str`, the `string_*` helpers,
      `string_split`, `panic`, `file.read_all`, …) resolve at consumer link.
- [ ] A `panic` or runtime check inside the library reports the library's own
      `path:line`, not the consumer's.
- [ ] C-backed library: consumer links without the original header, `nm` shows
      the prefixed `paper_cwrap_<Library>_<name>` wrapper, `clib` present.
- [ ] Dependency library: consumer imports the top library only and runs;
      importing the dependency directly also works when its names are used.
- [ ] Collision guards fire: consumer redefining an exported function name or a
      struct name produces the documented diagnostic.
- [ ] `make test` still passes after any compiler-side change.

## Top failure modes

| Symptom | Cause / fix |
|---|---|
| `cannot find Paper library 'x.o'` | Wrong basename, missing `PAPER_LIBDIR`/`PAPER_LIBPATH`, or `-o Renamed.o` renamed it — import must match. |
| `'main' is not allowed in a library; libraries export functions only` | Delete `main`; libraries export functions only. |
| `library name 'Vector' is reserved` | Rename the source and the import. |
| `library output name 'bad-name' is not a valid Paper identifier` | File basename must be a Paper identifier. |
| `duplicate function 'x' (conflicts with an imported or runtime library function)` | Prefix the library's exported names. |
| `struct 'X' from library 'y' conflicts with a struct declared in this file` | Do not redeclare imported structs; use the metadata one. |
| `unknown function 'x' (did you forget <IMPORT>x<IMPORT>?)` | Dependency functions need their own direct import. |
| Field values are zero in the consumer though the library set defaults | Defaults are not exported; call an exported `init`. |
| `undefined reference to 'paper_fn_...'` | Import resolves metadata but object not on the link line — check the store path/`-o` rename. |
| Consumer prints stale behaviour | Rebuild the library after changing its source; consumers link the old `.o`. |

More diagnostics and recipes: `references/recipes.md`.

## References

* `references/build-and-link.md` — driver pipeline, output/search rules,
  exported symbols, full `paperlib 2` metadata contract, C bridge merge,
  `install.sh` integration, `--keep`.
* `references/export-surface.md` — designing the exported API: naming,
  versioning, init vs defaults, handle ownership, field/method privacy,
  errors as values, buffers, C wrappers, inline asm, review checklist.
* `references/recipes.md` — complete verified libraries (pure functions,
  struct + init, stateful class, C-backed, dependency chain, inline asm),
  consumer programs, test harness, exact diagnostics and negative tests.
* `../update-paper/SKILL.md` — refresh procedure when the compiler, language
  docs or library metadata change; keeps this skill reconciled with the repo.
