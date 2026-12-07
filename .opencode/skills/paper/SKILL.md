---
name: Paper
description: Write, edit and debug Paper (.paper) programs — the statically typed, compiled language implemented in this repo. Use when creating or changing .paper files, declaring structs/classes and methods, using MainLib/StdFileIO/Rnd_O/Sys/Vector/Maps/bytes, declaring namespaces, wrapping C, or fixing Paper compile/runtime errors. For packaging code as a reusable `.o` library (exports, metadata, dependencies, consumers), load the `paper-library` skill.
---

# Paper

Paper is a small statically typed, compiled language (x86-64 Linux target). The
compiler and runtime are written in Paper: the compiler lives in `src/`
and is installed as `./paper` by `make`; the runtime lives in `runtime/` and is
built into `paper_runtime.o` next to it. The compiler lexes, parses, type-checks
and emits GNU `as` Intel-syntax assembly, then links the runtime object with
`g++`; there is no interpreter and no bytecode.

Syntax is C-like but deliberately narrower: **no `++`/`--`, no ternary, no
`do`/`switch`, no arrays, no global variables, no top-level statements.**
Conditions must be `bool`; loops are `while` and `for (TYPE name in expr)`. Programs are imports, functions,
`struct`/`class` declarations and one `main`. Structs and classes have fields,
field defaults, `public`/`private` visibility and methods; every struct/class
value is a heap handle.

Source of truth in the repo: `README.md`, `AGENTS.md`, `docs.html`, the
working programs in `examples/`, and this skill. Keep them in sync when you
change the language.

## Keep this skill current

This skill is part of the source of truth, not documentation that follows
later. **When you add, change, or remove anything in Paper, update this skill
in the same change, as you go.** A feature is not done until the compiler,
tests, `README.md`, `AGENTS.md`, `docs.html`, `examples/`, and this skill agree.
Do not batch skill edits for the end of the session, and do not leave a stale
"not supported yet" claim behind after implementing the feature.

Update the matching file immediately:

| Change | Update |
|---|---|
| syntax, types, operators, control flow, casts, struct/class rules, methods, ABI | `references/language.md` and the cheat sheet / ten rules in `SKILL.md` |
| runtime builtin, `file`/`Vector`/`rnd` behavior, CLI flag, inline asm, C interop | `references/stdlib.md` and the runtime table in `SKILL.md` |
| library exports, metadata, search/link behavior, bundled library API | `references/stdlib.md`, `references/recipes.md`, and the `paper-library` skill |
| new diagnostic, changed error text, new pitfall, new working pattern | `references/recipes.md` (error cookbook / gotchas) plus a runnable recipe |
| any user-visible feature | a short usage example in `references/recipes.md` and, when useful, `examples/` |

Rules for the edit:

* Keep signatures, type spellings, symbols, and runtime error text exact; copy
  them from the implementation, do not paraphrase.
* Verify every changed snippet: `./paper check` for fragments and libraries,
  `./paper run` for complete programs, `make test` before shipping.
* When code and prose disagree, fix the code or the prose in the same patch —
  never document an aspiration as implemented behavior.
* If a compiler change alters the Paper library format, update the metadata
  section in `references/stdlib.md` and the `paper-library` skill together.

## Workflow

```sh
make                                   # build ./paper and ./paper_runtime.o
make compiler                          # same target, rebuilds ./paper
./paper check prog.paper               # lex + parse + type-check — run this first
./paper run prog.paper -- arg1 arg2    # compile to a temp exe and run it
./paper build prog.paper -o prog && ./prog
./paper asm prog.paper                 # inspect generated assembly
./paper compile lib.paper --library    # -> /lib/paper/lib.o (see paper-library skill)
PAPER_LIBDIR=/tmp/paper-libs ./paper run app.paper
make runtime                           # rebuild runtime/paper_runtime.o (default runtime)
./paper run app.paper --runtime runtime/paper_runtime.o
PAPER_BIN=./paper ./tests/run.sh
./tests/differential.sh ./paper src/bootstrap/paper
make test                              # end-to-end suite
./install.sh                           # compiler + bundled libraries
```

Compile errors are `file:line:col: error: ...`; runtime failures print
`paper runtime error: ... (path:line)` on stderr and exit 1. `paper check` and
`paper asm` accept `--library`; `build`/`run` compile the C bridge, while
`check`/`asm` only validate C signatures.

Target and toolchain: Linux x86-64, `g++` + GNU `as` on `PATH` at compile time,
libc/libstdc++ for generated executables. `PAPER_CXX` overrides the linker
driver; `PAPER_LIBDIR`/`PAPER_LIBPATH` control library storage and search. The
compiler is built by `src/build.sh` with `PAPER`/`BUILD_DIR`/`OUT`. The
canonical bootstrap chain is 1.0.0 → 2.0.0 → main: build the C++17 compiler
from tag `v1.0.0` with `make`, build the 2.0.0 branch with
`PAPER=<1.0.0>/paper OUT=<stage2>/paper ./src/build.sh`, then build main with
`PAPER=<stage2>/paper OUT=<stage3>/paper ./src/build.sh`. `src/bootstrap/paper`
is a gitignored seed slot for clean checkouts, filled by
`src/fetch-bootstrap.sh` (checksummed download of the `bootstrap-2.0.1` fixed
point) or by a compiler placed there manually; `src/README.md` records the
chain.

## Minimal valid program

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    print("hello");
    return 0;
};
```

## Cheat sheet (memorize before writing)

```paper
<IMPORT>MainLib<IMPORT>          // print, eprint, input/read_line, str, string_*, panic, bytes
<IMPORT>StdFileIO<IMPORT>        // file type + open/append/write/read/size/read_at/read_all
<IMPORT>Rnd_O<IMPORT>            // rnd
<IMPORT>Sys<IMPORT>              // sys.run, sys.run_capture, sys.env, sys.sleep, sys.exit, sys.time, sys.millis, sys.nanos
<IMPORT>Vector<IMPORT>           // Vector<T>
<IMPORT>Maps<IMPORT>             // Map<K,V> with literals, find/get/has/set
<IMPORT>assembly<IMPORT>         // inline__asm__

namespace geo {                  // call geo.fn(...), read geo.SCALE, type geo.coord
    const int64 SCALE = 2;
    function<int> twice(int: value) { return value * SCALE; };
    struct coord { int x; int y; }
}

struct point {                   // struct/class values are heap handles
    int x = 0;
    int y = 0;
    function<int> sum() {        // methods use function<TYPE>, not C-style
        return x + y;            // bare field means this.x
    }
}

class counter {
private int64 hidden = 41;       // class defaults to private
public int64 step = 1;           // public applies to later members

private function<int64> raw() { return hidden; }
public function<int64> bump() {
    hidden = hidden + 1;
    return raw() + step;         // bare sibling call means this.raw()
}
}

function<int> add(int: a, int: b) {   // TYPE: name parameters
    return int: a + b;                // return TYPE: expr casts the whole expr
};

function<int> main(int: argc, Vector<string>: argv) {
    point p;
    p.x = 2;
    p.y = 3;
    print(p.sum());                   // 5
    counter c;
    print(c.bump());                  // 43

    int i = 0;                        // locals zero-init without initializer
    while (i < argv.length()) {       // while is the ONLY loop
        print(argv[i]);
        i += 1;
    };
    if (argc > 1) { print("args"); } else { print("none"); };
    return 0;                         // int main -> exit status; void main -> 0
};
```

### Types

`int8 int16 int32 int64 int bool char float double string wstring strutf16
dynamic file bytes` + `Vector<T>` + `Map<K,V>` + opaque `T*` + declared
`struct`/`class` names. `int` = `int64`. `void` is a return type only.

* `Vector<T>` is an 8-byte handle to a heap vector; `T` is a scalar-sized type
  (1..16 bytes, including strings, `dynamic`, `file`, `bytes`, pointers, nested
  vectors, and struct/class handles: `Vector<Struct>` is supported).
* `Map<K,V>` is an 8-byte handle to a heap hash map; `K` is a
  bool/char/integer/float/double/string/`dynamic` key, `V` any 1..16-byte type.
  `m[key]` reads a value (missing = zero value), `m[key] = v` writes,
  `find`/`get`/`has`/`set`/`length` are methods, literals need a target type.
* `bytes` is an 8-byte handle to a growable binary buffer with an explicit
  length: `b[i]`, `length`, `append_char/string/bytes/int`, `to_string`,
  `equals`. Requires `MainLib`; does not convert to `dynamic`.
* A `struct`/`class` value is an 8-byte handle to a heap object. Fields occupy
  8-byte slots in declaration order; `dynamic` takes 16 bytes. `Name*` is the
  same address, and `Name` converts implicitly to `Name*`.
* `Name` and `Name*` support `.field` access (read, write, compound assign) and
  method calls. Struct values do not convert to `dynamic`, do not support
  arithmetic or `==`, and the documented language does not support struct
  literals or structs in C signatures. Self/cyclic fields are legal handles.
* `namespace Name { ... }` groups functions, `const`s, structs and classes.
  Namespaces nest; they may contain imports and C functions; `private`/`public`
  prefix a member. Outside use `Name.fn(...)`, `Name.CONST`, `Name.Type` (also
  in `Vector<Name.Type>`, `Map<...,Name.Type>`, local declarations and casts).
  Selective imports use `<IMPORT>lib.Name<IMPORT>`. Libraries export qualified
  public names and consumers call them the same way.

```paper
int x = 5;
int: y = 6;              // colon form also legal
dynamic d = "text";      // a dynamic LOCAL requires an initializer
string buf = alloc(4096);
Vector<int> nums;        // declaration allocates an empty vector
Map<string,int> counts = {"a": 1};  // map literal needs a Map<K,V> target
bytes data;              // empty non-null binary buffer
point p;                 // struct point { int x; int y; } must be declared
point q = p;             // copies the handle: q and p share one object
```

Top-level compile-time constants are inlined and have no storage:

```paper
const int64 MAX_TOKENS = 4096;
const string PREFIX = "paper:";
const int64 DOUBLE_MAX = MAX_TOKENS * 2;
```

Initializers are literals or constant expressions (unary/arithmetic/comparison,
string `+`, casts, earlier constants). Assignment and duplicates are errors.

### Operators

`* / %`, `+ -`, `<< >>`, `< > <= >=`, `== !=`, `&`, `^`, `|`, `&&`, `||`,
assignment `= += -= *= /= %=` (right associative). `! - + ~` unary, member
access `.`, method calls, indexing `v[i]`, and casts `TYPE: expr`.

* `&&`/`||`/`!` and `if`/`while` conditions take `bool` only (`dynamic` also
  works via implicit truthiness); cast numbers explicitly: `if (bool: n)`.
* `+` concatenates `string + string`, and a `string` joined with a bool, char,
  integer, float, double or `dynamic` formats that value first — `"n=" + 5`
  works and returns `string`. Wide string kinds need `str(value)` to convert;
  struct/bytes/vector/map/file handles cannot be formatted.
* `/` truncates toward zero; `%` is remainder; division by zero aborts.
* Integer promotion: at least `int32`; result width is the wider operand.
* Explicit casts: `TYPE: expr` binds to the next unary expression — parenthesize
  bigger expressions (`double: (a + b)`).
* Struct handles share storage: assignment, argument passing and return copy the
  handle, not the object.

### Control flow

```paper
if (cond) {
    ...
} else if (cond) {
    ...
} else {
    ...
};

while (cond) {
    if (done) { break; };
    if (skip) { continue; };
};
```

### Runtime library

| | |
|---|---|
| `print(v)` | `dynamic -> dynamic`, prints value + newline |
| `eprint(v)` | same, to stderr (diagnostics stay off stdout) |
| `input(buf)` | reads a line; **buf must be ≥4096 bytes** (`alloc(4096)`) |
| `read_line()` | reads one unbounded stdin line into a fresh string, strips CR/LF, `""` at EOF |
| `getch(buf)` | one byte into `char*` |
| `alloc(n)` | zeroed string buffer, 1..67108864 bytes |
| `strlen(s)` | byte length |
| `str(v)` | printable text of any value; backs `string + value` |
| `string_find/contains/starts_with/ends_with(s, x)` | byte search and prefix/suffix tests |
| `string_slice(s, start, end)`, `string_trim(s)` | byte slice (clamped) and whitespace trim |
| `string_split(s, sep)` | `Vector<string>` split, empty pieces kept; needs the `Vector` import |
| `string_join(parts, sep)` | joins `Vector<string>` with a separator; needs the `Vector` import |
| `string_replace(s, from, to)` | replaces every non-overlapping occurrence; empty `from` returns a copy |
| `panic(msg)` | `paper runtime error: msg (path:line)`, exit 1 |
| `parse_int(s, base)` | decimal/0x/0b/underscore/sign; base 0 or 2..36; aborts on bad input |
| `parse_float(s)` | digits/fraction/exponent; aborts on bad input |
| `bytes_alloc(n)`, `bytes_from_string(s)` | new binary buffer |
| `b.length/append_char/append_string/append_bytes/append_int/to_string/equals` | bytes API; `b[i]` reads/writes a char |
| `file.open(name)` | returns a handle; `.open`, `.append`, `.write`, `.read`, `.size`, `.read_at`, `.read_all`, `.write_bytes`, `.append_bytes` |
| `file.size(h)` / `h.size()` | file size |
| `rnd(min, max, buf)` | int or double; **buf must be ≥64 bytes** |
| `sys.run(cmd)`, `sys.run_capture(cmd, out)`, `sys.env(name)`, `sys.sleep(ms)`, `sys.exit(code)`, `sys.time()`, `sys.millis()`, `sys.nanos()` | shell exit code, combined capture, environment, sleep, immediate exit, epoch seconds, monotonic ms/ns |
| `v.append(x)`, `v.length()`, `v.pop()`, `v.clear()`, `v.insert(i, x)`, `v.remove(i)`, `v.reverse()`, `v[i]` | Vector API; OOB reads abort, writes grow, range/empty errors abort |
| `m[k]`, `m.find(k)`, `m.get(k)`, `m.has(k)`, `m.set(k,v)`, `m.length()` | Map API; missing reads return the zero value, `find` gives insertion order or -1 |
| map sugar `m["k"]` | `at(string)` / `set(string, T)` on a struct (separate from `Map`) |
| `<IMPORT>math<IMPORT>` | bundled pure-Paper `math.*` functions |
| `<IMPORT>StringMath<IMPORT>` | bundled byte-string class `StringMath.strmath` |
| `<IMPORT>Threads<IMPORT>` | bundled pthread class `Threads.Thread` (`start`/`lock`/`stop`/`isRunning`) |
| `<IMPORT>PaperWindow<IMPORT>` | bundled X11 `PaperWindow.Window` + `PaperWindow.Mouse` |

Details: `references/stdlib.md`.

## Ten rules that prevent almost every Paper bug

1. **Loops are `while`, classic `for (init; cond; step)` and `for (TYPE name in
   expr)`.** There is no `for` over a C-style comma list, no range syntax, and no
   `do` loop.
2. **No `++`/`--`, no `?:`, no `switch`, no arrays.** Structs/classes DO
   exist; there is no inheritance, parameterised constructor, static method or
   struct literal.
3. **Always terminate statements with `;`** (optional only at a line boundary,
   before `}`, or EOF — when in doubt, write it). Two statements on one line
   need `;` between them.
4. **`if`/`while` conditions are `bool`** — cast numbers with `bool:`, and cast
   `dynamic` values to the type you actually want.
5. **`return TYPE: expr;` must match the declared return type**, and a non-void
   function must return on every path (falling off aborts at runtime).
6. **Import before use**: `Vector` for `Vector<T>`, `Maps` for `Map<K,V>`,
   `StdFileIO` for `file`,
   `Rnd_O` for `rnd`, `Sys` for `sys.*`, `MainLib` for
   `print`/`eprint`/`input`/`read_line`/`alloc`/`strlen`/`str`/`string_*`/
   `panic`/`getch`/`parse_*`/`bytes_*`,
   `assembly` for `inline__asm__` (lowercase). Imported libraries by basename.
7. **Buffers are sized explicitly** — `alloc(4096)` for `input`/`file.read`,
   `alloc(64)` for `rnd`; prefer `read_line()` and `read_all()` when you do not
   need a caller-owned buffer. Never pass a string literal as a writable buffer.
   Use `bytes` + `read_at`/`write_bytes` for binary-safe data.
8. **No globals and no top-level statements** — everything executable lives in
   `main`; shared state is passed as parameters, returned, or held in a struct.
   Top-level `const` declarations are compile-time values, not storage.
9. **Strings are immutable/pointer-like**: `s[i]` is illegal; write through
   `input`/`getch` buffers or struct fields. Use the built-in `string_find`,
   `string_contains`, `string_slice` and `string_trim` helpers for byte search
   and slicing, or the bundled `StringMath` class when you need methods on a
   handle. `string_split` returns `Vector<string>` and needs the `Vector`
   import. Compare strings with `==` and concatenate with `+`.
10. **Vectors and structs share storage** — assignment and parameter passing copy
    the handle, so writes through either name are visible to both.

## References

* `references/language.md` — full spec digest: lexical rules, types,
  structs/classes, methods, conversions, dynamic values, entry points, errors.
* `references/stdlib.md` — MainLib, StdFileIO, Sys, bytes, Rnd_O, Vector,
  inline asm,
  C interop, libraries/metadata, bundled math, StringMath, Threads and
  PaperWindow.
* `references/recipes.md` — copy-paste programs (args, vectors, structs,
  classes, stdin, files, random, libraries, C interop) and an error cookbook
  with the exact diagnostics.
* `../paper-library/SKILL.md` — building, exporting, testing and importing
  `.o` libraries: naming rules, output/search paths, dependency chains,
  exported structs/classes/methods, merged C bridges, metadata verification,
  library-specific diagnostics and complete recipes.
* `../update-paper/SKILL.md` — the refresh procedure when the language or docs
  change; reconciles this skill and `paper-library` with AGENTS.md,
  README.md, docs.html, examples, tests and compiler behavior.
