# Paper library recipes — complete, verified

Every recipe below was compiled and run with this repo's `./paper` on Linux
x86-64. Commands use a scratch store so they never touch `/lib/paper`:

```sh
export PAPER_LIBDIR=/tmp/paper-libs
```

## 1. Pure function library + consumer

`textlib.paper`:

```paper
<IMPORT>MainLib<IMPORT>

function<string> textlib_banner(string: title) {
    return "== " + title + " ==";
}

function<string> textlib_repeat(string: text, int64: times) {
    string out = "";
    int64 i = 0;
    while (i < times) {
        out = out + text;
        i += 1;
    };
    return out;
}

function<bool> textlib_empty(string: text) {
    return strlen(text) == 0;
}
```

`textapp.paper`:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>textlib<IMPORT>

function<int> main() {
    print(textlib_banner("paper"));
    print(textlib_repeat("ab", 3));
    print(textlib_empty(""));
    return 0;
};
```

```sh
PAPER_LIBDIR=/tmp/paper-libs paper compile textlib.paper --library
PAPER_LIBDIR=/tmp/paper-libs paper run textapp.paper
```

Output: `== paper ==`, `ababab`, `true`.

Notes: `<IMPORT>MainLib<IMPORT>` stays in the library because it calls
`strlen`; the consumer still needs its own MainLib import for `print`. The
library's `import MainLib` metadata line is informational, not a re-export.

## 2. Struct library — exported layout, init, pointer parameters

Field defaults do not cross the library boundary, so the first exported
function is an initialiser. Zeroed is a documented starting state, not a
constructor.

`stats.paper`:

```paper
struct Stats {
    int64 count;
    int64 total;
    int64 minimum;
    int64 maximum;
}

function<void> stats_init(Stats*: stats) {
    stats.count = 0;
    stats.total = 0;
    stats.minimum = 0;
    stats.maximum = 0;
}

function<void> stats_add(Stats*: stats, int64: value) {
    if (stats.count == 0) {
        stats.minimum = value;
        stats.maximum = value;
    } else {
        if (value < stats.minimum) { stats.minimum = value; };
        if (value > stats.maximum) { stats.maximum = value; };
    };
    stats.count = stats.count + 1;
    stats.total = stats.total + value;
}

function<double> stats_mean(Stats*: stats) {
    if (stats.count == 0) { return 0.0; };
    return double: stats.total / double: stats.count;
}
```

`statsapp.paper` — `Stats` is never redeclared; metadata installs it:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>stats<IMPORT>

function<int> main() {
    Stats s;
    stats_init(s);
    stats_add(s, 4);
    stats_add(s, 9);
    stats_add(s, 2);
    print(s.count);      // 3
    print(s.total);      // 15
    print(s.minimum);    // 2
    print(s.maximum);    // 9
    print(stats_mean(s));// 5
    return 0;
};
```

`Stats*` in the library and `Stats` in the consumer are the same 8-byte
address; both spellings work for arguments and `.field` access.

## 3. Stateful class library — private state, public methods

`intstack.paper`:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

class IntStack {
private Vector<int64> items;
private int64 count = 0;

public function<void> init() {
    items.clear();
    count = 0;
}

public function<void> push(int64: value) {
    items.append(value);
    count = count + 1;
}

public function<int64> pop() {
    count = count - 1;
    int64 value = items[count];
    items.pop();
    return value;
}

public function<int64> size() {
    return count;
}

public function<bool> empty() {
    return count == 0;
}
}
```

`stackapp.paper`:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>intstack<IMPORT>

function<int> main() {
    IntStack stack;
    stack.init();
    print(stack.empty());  // true
    stack.push(3);
    stack.push(5);
    print(stack.size());   // 2
    print(stack.pop());    // 5
    print(stack.pop());    // 3
    print(stack.empty());  // true
    return 0;
};
```

`init` is not needed to make `items` usable: the consumer's allocation
synthesizes empty `Vector`/`Map`/`bytes` fields and recursively allocates nested
structs, so `push` would work on a fresh object without `init`. What does not
cross the boundary is an explicit field initialiser — a library's
`int64 count = 5;` arrives as `0` in the consumer. Export `init` for that state
and for invariants, not to repair a zero vector handle.

## 4. C-backed library — bridge merged, `clib` metadata

`cmathlib.paper`:

```paper
<C_IMPORT>math.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<double> sqrt(double: value);
__C__function<double> fabs(double: value);

function<double> cmath_sqrt(double: x) {
    return sqrt(x);
}

function<double> cmath_abs(double: x) {
    return fabs(x);
}
```

```sh
paper compile cmathlib.paper --library
readelf -p .paper_exports "$PAPER_LIBDIR/cmathlib.o"
```

```text
paperlib 2
name cmathlib
fn cmath_sqrt double double
fn cmath_abs double double
clib m
```

`cmathapp.paper` — no `<C_IMPORT>`, no `-lm`, no header:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>cmathlib<IMPORT>

function<int> main() {
    print(cmath_sqrt(2.0));   // 1.41421
    print(cmath_abs(-3.5));   // 3.5
    return 0;
};
```

```sh
nm -g "$PAPER_LIBDIR/cmathlib.o" | grep cwrap   # paper_cwrap_cmathlib_sqrt
```

The merged bridge keeps the C symbol (`sqrt`) undefined in the `.o`; `clib m`
puts `-lm` on the consumer link line, and the original header never reaches the
consumer.

## 5. Dependency chain — transitive link, direct visibility

`basemath.paper`:

```paper
function<int64> base_add(int64: a, int64: b) {
    return a + b;
}

function<int64> base_square(int64: value) {
    return value * value;
}
```

`geomath.paper`:

```paper
<IMPORT>basemath<IMPORT>

function<int64> geom_sum_squares(int64: a, int64: b) {
    return base_add(base_square(a), base_square(b));
}
```

`geomapp.paper`:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>geomath<IMPORT>
<IMPORT>basemath<IMPORT>

function<int> main() {
    print(geom_sum_squares(3, 4));  // 25
    print(base_add(20, 22));        // 42
    return 0;
};
```

```sh
paper compile basemath.paper --library
paper compile geomath.paper --library
paper run geomapp.paper
```

Dropping `<IMPORT>basemath<IMPORT>` from the consumer gives:

```text
geomapp_nodirect.paper:6:11: error: unknown function 'base_add' (did you forget <IMPORT>basemath<IMPORT>?)
```

The object still links through `geomath`, but source visibility is direct-only.

## 6. Inline assembly inside a library (advanced)

Exported functions can contain raw asm; it lands in the library `.text`:

```paper
<IMPORT>assembly<IMPORT>

function<int64> fast_seven() {
    inline__asm__(mov rax, 7);
    inline__asm__(leave);
    inline__asm__(ret);
};
```

This mirrors `tests/libs/mathlib.paper` and returns 7. It is only a
demonstration of the escape hatch: the hand-written `leave; ret` bypasses the
compiler epilogue, so the function must not depend on locals or cleanup. For
real libraries write the body in Paper and use C for single missing
instructions. There are no operand constraints, no clobbers and no compiler
verification.

## 7. Metadata inspection cheat sheet

```sh
readelf -p .paper_exports lib.o          # clean text dump
readelf -S lib.o | grep paper_exports    # section exists, PROGBITS, non-alloc
nm -g lib.o | grep ' T paper_fn_'        # exported free functions
nm -g lib.o | grep ' T paper_m_'         # exported methods
nm -g lib.o | grep ' T paper_cwrap_'     # merged C wrappers
nm -g lib.o | grep ' U paper_'           # runtime symbols still undefined
```

Expected symbol shapes:

```text
paper_fn_<name>              free function
paper_m_<Type>_<name>        method (hidden this = first parameter)
paper_cwrap_<Library>_<name> C wrapper, prefixed per library
paper_missing_return         runtime helper referenced by every non-void body
```

If `readelf -p` prints no section, the object is not a Paper library (built
with `paper build` instead of `paper compile --library`, or stripped).

## 8. Test harness for a library

```sh
#!/bin/sh
set -eu
paper=${PAPER:-./paper}
store=$(mktemp -d)
trap 'rm -rf "$store"' EXIT

"$paper" check textlib.paper --library
PAPER_LIBDIR="$store" "$paper" compile textlib.paper --library -o textlib.o
readelf -p .paper_exports "$store/textlib.o" | grep -q 'fn textlib_banner string string'

PAPER_LIBDIR="$store" "$paper" run textapp.paper > "$store/out"
printf '== paper ==\nababab\ntrue\n' | diff -u - "$store/out"
echo "ok"
```

What this catches: library-mode sema errors, output naming, metadata surface,
consumer visibility, and runtime output drift. Add a metadata assertion for
every `fn`, `struct`, `method` and `clib` line you promise.

## 9. Failure drills — exact diagnostics

These are the messages this compiler produces; run them as negative tests.

```paper
// lib.paper with a main
function<int> main() { return 0; };
```

```sh
paper compile lib.paper --library
# error: 'main' is not allowed in a library; libraries export functions only
```

```sh
paper compile geo.paper --library -o Vector.o
# paper: library name 'Vector' is reserved for a built-in library

paper compile geo.paper --library -o bad-name.o
# paper: library output name 'bad-name' is not a valid Paper identifier;
#        it must match the <IMPORT> name
```

```paper
// consumer calls a missing library
<IMPORT>MainLib<IMPORT>
<IMPORT>nothere<IMPORT>
function<int> main() { return 0; };
```

```text
consumer.paper:2:9: error: cannot find Paper library 'nothere.o'
(searched .../nothere.o, .../nothere.o; set PAPER_LIBPATH to add directories)
```

```paper
// consumer redefines an exported function
function<int64> geo_sum(int64: a) { return a; };
```

```text
dup.paper:3:1: error: duplicate function 'geo_sum' (conflicts with an imported or runtime library function)
```

```paper
// consumer redeclares an imported struct
struct Vec2 { int z; }
```

```text
clash.paper:2:9: error: struct 'Vec2' from library 'geo' conflicts with
a struct declared in this file
```

```paper
// consumer reads an imported private field
function<int> main() { Stack s; print(s.depth); return 0; };
```

```text
priv.paper:5:13: error: field 'depth' is private to 'Stack'
```

```paper
// copied object under a different filename
cp geo.o alias.o
// consumer imports alias
```

```text
aliasapp.paper:2:9: error: library '.../alias.o': library metadata names
itself 'geo' but it was imported as 'alias'
```

Field defaults and imported layout:

```paper
// geo2.paper
struct Defaults {
    int64 a = 42;
}
function<int64> geo2_a(Defaults*: d) { return d.a; }
```

A consumer's `Defaults d;` has `d.a == 0`; the 42 exists only inside the
declaring compilation unit. Always export `init`.

## 10. Bundled-library conventions to copy

* `math/math.paper`: every export is inside `namespace math` (`math.abs`,
  `math.sqrt`), every function is pure, no C, documented edge cases instead of
  NaN/abort.
* `PaperWindow/PaperWindow.paper`: exports `PaperWindow.Mouse` +
  `PaperWindow.Window`, all state in instance fields (no globals), `init`
  returns `bool`, `Close` is idempotent, C flags travel as
  `clib -l:libX11.so.6`.
* `Threads/Threads.paper`: C-backed class (`Threads.Thread`) whose metadata
  records `clib pthread` and whose methods drive embedded pthread calls.
* `StringMath/StringMath.paper`: method-only class (`StringMath.strmath`) with
  an empty layout recorded as 8 bytes; two embedded C helpers read a byte and
  copy a range because Paper cannot index a `string*`; no `clib`; exported
  ranges are
  half-open and clamped, missing bytes return `-1`, and the consumer only
  instantiates the class and calls methods.
* `tests/libs/cmathlib.paper`: C declarations hidden behind Paper wrappers,
  `clib m` metadata, consumer never imports the header.
* `tests/libs/structlib.paper`: exports a struct before its field type is
  declared (`Box` uses `Vec2`) to prove the metadata post-pass resolves names
  regardless of order.
