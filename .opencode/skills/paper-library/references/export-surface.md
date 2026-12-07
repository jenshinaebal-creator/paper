# Designing the exported surface of a Paper library

Paper has no `private` functions, no generics over structs and no source
modules. `namespace Name { ... }` groups namespaces but is not a visibility
boundary: every export remains public. Every design decision below exists to
make those limits survivable. The exported surface **is** the API: consumers see
only signatures and struct layouts from metadata.

## 1. One file, one library, one concern

There is no way to split one library across several `.paper` files. To grow a
codebase, chain libraries:

```text
mathlib        pure functions, no deps
└── geomath    imports mathlib, adds vector math
    └── physics imports geomath and mathlib
```

Rules and consequences:

* A consumer that imports `physics` can call `physics_*` functions only; calling
  `geomath_*` or `mathlib_*` requires their own `<IMPORT>` lines.
* The objects all land on the final link line transitively, so no duplicate
  object errors and no manual link flags.
* No cycles: `A imports B imports A` is rejected by the resolver.
* A dependency's C libraries (`clib`) also reach the final link line, so a
  transitive C dependency links without the consumer knowing.

## 2. Name everything like it is already public

Because it is. `namespace` is the collision defence; prefixing remains for
freestanding names and legacy libraries:

```paper
// json.paper
namespace json {
    function<bool> parse(string: text, Doc*: out) { ... }
    function<string> emit(Doc*: doc) { ... }
    function<int64> version() { return 1; }
}

struct Doc { ... }   // freestanding struct, unique name
```

* Put related functions/constants/types in `namespace json`; consumers call
  `json.parse`, `json.version` and spell types `json.Doc`.
* Freestanding functions/structs still need unique names; prefix them
  (`json_parse`, `JsonDoc`) when not namespaced.
* Avoid runtime names (`print`, `input`, `alloc`, `strlen`, `rnd`, `file`,
  `Vector`) and built-in library names.
* Duplicate exported qualified names with a consumer function, or with any
  imported library, are hard compile errors at the consumer. There is no
  shadowing.
* Names that differ only by case are distinct but confusing; don't.

If the library is purely functional, skip structs entirely — a `math`-style
module of `double` functions is the easiest thing to test and the hardest thing
to break across versions.

## 3. Functions are the stable ABI; structs are the versioned one

Function signatures of scalar/`string`/`dynamic`/`Vector<T>` types are cheap to
keep stable. Struct layouts carry field order, offsets and size, and a consumer
compiles those in. Treat a struct change as a major-version change:

* adding/removing/reordering a field breaks every consumer object,
* changing `dynamic` to 8-byte fields changes offsets,
* renaming a field breaks source compatibility.

Practical versioning without a package manager:

```paper
function<int64> json_lib_version() { return 2; }
```

Consumers can compare at startup. Real rebuild discipline still matters: after
changing a library, rebuild consumers against the new `.o`; the compiler does
not embed a hash check beyond the `paperlib 2` format version.

## 4. Construction: defaults do not cross the boundary

Explicit field initialisers run only when the *declaring* compilation unit
allocates the struct. A consumer's `JsonDoc doc;` allocates the recorded size
from zero and never runs `json.paper`'s defaults (nested structs and
`Vector`/`Map`/`bytes` handles are still synthesized, as for any declaration).
Export an initialiser:

```paper
struct JsonDoc {
    int64 count = 0;        // nice inside json.paper, invisible to consumers
    string text = "";
}

function<void> json_doc_init(JsonDoc*: doc) {
    doc.count = 0;
    doc.text = alloc(4096);
}
```

or a method:

```paper
class Buffer {
private int64 length = 0;
public function<void> init() {
    length = 0;
}
public function<void> push(char: value) { ... }
}
```

Never write a library that relies on a consumer's local being "constructed"
by metadata. `init` is the constructor Paper forces.

## 5. Objects are handles: decide who owns mutation

A struct/class value is an 8-byte pointer to a heap object. Assignment, argument
passing and return copy the handle — all names see one object.

```paper
class Counter {
private int64 value = 0;
public function<int64> add(int64: amount) {
    value = value + amount;
    return value;
}
public function<int64> get() { return value; }
}
```

Consequences:

* Take `Counter*` (or `Counter`) in free functions to mutate; both are the same
  address. Use `Counter*` in signatures to document intent and to accept
  consumers that hold the same handle.
* Returning a `Counter` returns the handle, not a copy. If you want a value
  type, allocate a new object in a factory: `function<Counter> counter_new()`.
* Do not expose a struct and then let consumers allocate it with a different
  size expectation — imported structs cannot be redeclared, and the recorded
  layout wins.
* Nested structs are pointers too: `struct Box { Vec2 corner; }` — `box.corner`
  is a handle; allocating `Box` recursively allocates a `Vec2`. Both must be
  exported in the same metadata.
* A method-only class with no fields is legal: an empty layout is recorded as
  8 bytes, so a consumer's `Object value;` still allocates a valid zeroed
  handle. Use that shape for stateless APIs (the bundled `StringMath` does).
* Self-referential fields (`struct Node { Node next; }`) export an 8-byte handle
  field and cannot recurse the layout: the cycle is recorded, not expanded.
* `Vector<Name>` is a valid exported parameter/return/element type; the consumer
  installs `Name` first, then resolves the element type. `bytes` exports as the
  built-in `bytes` spelling and needs `MainLib` in the consumer.
* `Map<K,V>` is a valid exported parameter/return/field type and spells as
  `Map<int64,string>`, `Map<string,Name>`, etc. Its comma makes the metadata
  reader split parameter and field lists only at angle-bracket depth 0, so a
  consumer that predates Maps cannot read the object. A consumer field starts
  with an empty map (the default map allocation is synthesized, like vectors).
* Top-level `const` values export as `const` metadata and inline into the
  consumer; they have no symbol. Use them for token kinds, limits and string
  constants instead of duplicate literals.

## 6. Visibility that actually survives

Exported metadata keeps **field privacy** and omits **private namespace
members**. A consumer accessing a private field gets `field 'depth' is private
to 'Stack'`; private namespace functions/constants/types are absent from
metadata, so consumers cannot name them. Public signatures must not reference
private types (the producer rejects that export). Because:
* Put invariants in private fields and public methods; that is real protection
  against accidental consumer writes.
* `private` on a namespace declaration protects callers across the library
  boundary, not code inside the same object; same-namespace/subtree code can use
  it.
* Do not rely on a private *method* being hidden: method privacy is not
  recorded, so every exported method is callable from outside (methods of
  private types are omitted).
* Constructors with parameters, static methods and inheritance do not exist.
  Module-level prefixed functions are the "static" API; `init` methods are the
  constructor API.

## 7. Strings, buffers and allocation

`string` is a NUL-terminated `char*`. Libraries that build strings allocate:

```paper
function<string> json_quote(string: text) {
    string out = alloc(strlen(text) * 2 + 3);
    // ... fill bytes through a C helper if needed
    return out;
}
```

* `+` concatenates two `string`s (still a `paper_str_concat` runtime call at
  link). `string + <printable scalar>` formats the scalar through `str`
  (`"n=" + count` works) and therefore requires `<IMPORT>MainLib<IMPORT>` in the
  library; `str(value)` does too. The consumer's runtime supplies both symbols.
* `string_find`, `string_contains`, `string_starts_with`, `string_ends_with`,
  `string_slice`, `string_trim`, `string_split` and `read_line` are MainLib
  runtime builtins available to libraries the same way. `string_split` returns
  `Vector<string>`, so the library itself needs `<IMPORT>Vector<IMPORT>`; a
  consumer that indexes or calls methods on the result needs its own Vector
  import.
* `panic(message)` aborts with `paper runtime error: <message>` and the
  library's `(path:line)`. Use it for programmer-error assertions; keep expected
  failure in return values.
* `input`/`file.read` buffers are caller-owned and must be ≥4096 bytes; `rnd`
  text buffers ≥64 bytes. A library that takes a caller buffer should document
  the minimum size — it cannot check it from Paper.
* There is no GC and no free. Long-lived library state that builds strings
  repeatedly grows memory; expose `reset` and allocate fixed buffers where
  possible.
* `string` comparisons are by content (`==`), which makes exported string
  functions predictable.

## 8. Errors: return values, not exceptions

A Paper library cannot throw, catch or return a union. Runtime checks abort the
process (`paper runtime error: ... (path:line)`, exit 1); inside library code the
path is the library's own source, embedded when it was compiled. Design exported
functions so expected failure is a value:

```paper
function<bool> json_parse(string: text, JsonDoc*: out) {
    if (strlen(text) == 0) { return false; };
    if (!json_scan(text)) { return false; };
    out.count = 0;
    return true;
}
```

* `bool` for success/failure, `int64` for error codes (`0` ok, negative codes
  documented), out-parameters as struct pointers.
* Reserve aborts for genuine programmer errors: bad `dynamic` tag, division by
  zero, reading an unopened `file`, indexing a `Vector` out of range.
* Do not paper over failures with zeros that look like valid data — "invalid"
  and "zero" must be distinguishable to the caller.

## 9. Dynamic, Vector and file in signatures

All three are legal exported types, with caveats:

* `dynamic` is 16-byte tag+payload, type-checked at runtime. A library can take
  `dynamic` and cast; the cast is fail-closed. Export wrapper functions with
  concrete types when you can — consumers get compile-time checking.
* `Vector<T>` is a handle. Libraries can accept, mutate and return vectors
  (append through a parameter is visible to the caller). `T` is a scalar-sized
  type (1..16 bytes), including struct/class handles: `Vector<Name>` stores
  8-byte handles and exports as `Vector<Name>`. Reading out of range aborts;
  writing out of range grows. `pop()` removes the last element and `clear()`
  empties the vector; both return `void`, and `pop` on an empty vector aborts.
* `file` handles are legal in signatures but the consumer needs
  `<IMPORT>StdFileIO<IMPORT>` to declare one. `file` cannot go into `dynamic`.
  `size`, `read_at` and `read_all` are available too; `read_at`/`read_all`
  return `bytes`, so both the library and any consumer touching those values
  need `<IMPORT>MainLib<IMPORT>` (the `bytes` type and methods live there).
* Pointers `T*` are opaque buffers in Paper; struct pointers are the useful
  case (`Vec2*`), string→buffer conversions are implicit in calls.

## 10. C is an implementation detail

Use C for what Paper cannot do (X11, libm, system APIs with no Paper or runtime
helper), then wrap it in a Paper function. C functions are private to the
library object — they are not in metadata — and `<C_LIB>` flags travel as
`clib` lines. That is exactly the right seam:

```paper
<C_IMPORT>math.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<double> sqrt(double: value);   // hidden from consumers

function<double> geom_distance(double: a, double: b) {
    return sqrt(a * a + b * b);              // exported Paper wrapper
}
```

Keep C signatures at the edge: no `dynamic`/`file`/`Vector`/structs. Convert at
the Paper side. If the C API needs callbacks or function pointers, Paper cannot
express them — write a polling loop or a C body that owns the callback.

## 11. Inline assembly is a liability in an exported library

It works and ships inside the `.o`, but the raw instructions have no operand
constraints or clobber tracking and the compiler cannot verify them. Keep it in
leaf helpers with documented register effects, never in code where a future
compiler version might change frame layout. Prefer C for anything that merely
needs a syscall or an instruction the language lacks.

## 12. Surface review checklist

Before treating a library as shippable, read the metadata and answer:

- [ ] Does each exported name carry the library prefix?
- [ ] Is every exported function something a consumer should call? (There is no
      hidden helper — unused helpers are still ABI.)
- [ ] Can every struct/class be allocated by a consumer safely with all fields
      zeroed, or is there an exported `init`?
- [ ] Do private fields hold the invariants, with public methods as the only
      mutation path?
- [ ] Is expected failure a return value, not an abort?
- [ ] Are buffer-size contracts documented in the function comment/Doc?
- [ ] Does the C bridge stay behind Paper wrappers?
- [ ] Is the version function present if the layout may evolve?
- [ ] Does a from-scratch consumer program compile and run using only
      `<IMPORT>lib<IMPORT>` and the metadata?
