# Paper

Paper is a statically typed, compiled programming language implemented in C++17.
The compiler (`./paper`) lexes, parses, type-checks and emits x86-64 assembly
(GNU `as`, Intel syntax), then links the program together with a small runtime
object that implements **MainLib**, **StdFileIO**, **Rnd_O**, **Sys** and
**Vector**.
There is no interpreter and no bytecode.

```paper
<IMPORT>MainLib<IMPORT>

function<int> add(int: x, int: b) {
    return int: x + b;
};

function<int> main() {
    print(add(20, 22));
    return 0;
};
```

## Quick start

```sh
make                      # build the stage0 compiler
./paper run examples/hello.paper
./paper build examples/fibonacci.paper -o fib && ./fib
./paper run examples/args.paper -- one two
./paper run examples/inline_asm.paper
./paper run examples/c_ffi.paper
./paper run examples/math.paper
./paper run examples/structs.paper
./paper run examples/paperwindow.paper -- 5
./paper compile examples/library/mathlib.paper --library
./paper run examples/library/app.paper
./paper asm examples/hello.paper | head -40
./paper check examples/tour.paper
make compiler             # build the 2.0.0 Paper-hosted compiler (compiler/.build/paperc)
PAPER_BIN=compiler/.build/paperc ./tests/run.sh
make runtime              # build the optional Paper-hosted runtime object
make test                 # end-to-end cases against ./paper
```

`tests/differential.sh ./paper compiler/.build/paperc` compares assembly and
metadata byte-for-byte, then compares stdout, stderr and exit status for every
test case, error case, library and consumer. `compiler/README.md` records the
three-stage bootstrap (stage0 → stage1 → stage2 → stage3), timings, decisions
and known gaps.

`examples/README.md` indexes every example, the supported `main` signatures and
argv usage. `docs.html` is a complete, self-contained language reference you can
open in a browser.

`./install.sh` builds the compiler, installs it to `/bin/paper`, and compiles
every bundled library into `/lib/paper` (it also tries to build the optional
Paper-hosted `paper_runtime.o`). `PAPER_BINDIR` and `PAPER_LIBDIR`
override both locations:

```sh
./install.sh
```

Requirements: Linux x86-64, a C++17 compiler for stage0, `python3` to build the
Paper-hosted compiler, and `g++` + GNU `as` on `PATH` at compile time (the
driver assembles the emitted `.s` and compiles the runtime object).
`make compiler` additionally needs stage0 (`./paper`) and `src/runtime.cpp`.
Set `PAPER_CXX` to use a different C++ driver. Generated executables need the
standard C/C++ runtime (libc and libstdc++).

## Commands

| Command | Meaning |
|---|---|
| `paper build <file.paper> [-o <output>] [--keep]` | Compile to an executable. Default output is the input basename without `.paper`. `--keep` retains the emitted `.s` and runtime source in the temp directory. |
| `paper compile <file.paper> --library [-o <output.o>] [--keep]` | Compile a library to a relocatable `.o`. The default output is `/lib/paper/<input-basename>.o`; a bare `-o name.o` also goes to the library directory, while an `-o` path containing a directory is used as given. The output basename (without `.o`) is the import name. `.o` is appended if omitted. `--keep` retains the emitted library assembly. |
| `paper run <file.paper> [-- args...]` | Compile to a temp executable and run it; exit status is the program's. |
| `paper asm <file.paper> [--library]` | Print the generated assembly. With `--library`, treat the input as a library and include export metadata. |
| `paper check <file.paper> [--library]` | Lex, parse and type-check only. With `--library`, skip the `main` requirement. |
| `paper --version` / `--help` | Version and usage. |

`paper build` and `paper run` also accept `--c-include <dir>`,
`--c-flag <flag>` and `--c-link <flag>` for C interoperability. `paper check`
and `paper asm` validate C signatures but do not compile the C bridge.

## Source language

### Files, comments, statements

* One main compilation unit per program, plus any imported library objects.
* `// line comment` and `/* block comment */`.
* Statements are terminated with `;`. A final `;` may be omitted at a line
  boundary, immediately before `}`, or at end of file; both styles appear in the
  reference examples. Statements sharing a line still need `;`.
* Function definitions end with `}` and may optionally carry the trailing `;`
  shown in the spec (`};`).
* Blocks are `{ ... }` and create a scope.

### Imports

```paper
<IMPORT>MainLib<IMPORT>
```

Built-in libraries are `MainLib`, `StdFileIO`, `Rnd_O`, `Sys`, `Vector` and
`assembly`. Each import makes its functions/types visible; using a library name
without the import is a compile error with a hint. Imports may appear anywhere
at top level. The runtime is compiled as an object file
(`paper_runtime.cpp`) and linked into every executable; a library object leaves
runtime symbols undefined until its consumer links it. `--runtime <object>`
links a Paper-built runtime object instead (see
[Paper-hosted runtime](#paper-hosted-runtime)).

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StdFileIO<IMPORT>
<IMPORT>Rnd_O<IMPORT>
<IMPORT>Sys<IMPORT>
<IMPORT>Vector<IMPORT>
```

* `MainLib` — `print`, `eprint`, `input`, `getch`, `alloc`, `strlen`,
  `parse_int`, `parse_float`, `bytes_alloc`, `bytes_from_string`.
* `StdFileIO` — the `file` type, `file.open`, and the `append` / `write` /
  `read` / `size` / `read_at` / `write_bytes` / `append_bytes` methods.
* `Rnd_O` — `rnd`.
* `Sys` — `sys.run`, `sys.run_capture`, `sys.env`.
* `Vector` — the `Vector<T>` type with `append`, `length` and indexing.
* `assembly` — the `inline__asm__` statement for raw Intel-syntax assembly.
  The import name is lowercase.

C headers and libraries use dedicated tags:

```paper
<C_IMPORT>stdio.h<C_IMPORT>
<C_LIB>m<C_LIB>
```

`<C_IMPORT>` adds an include to the generated C bridge; `<C_LIB>` adds a linker
library (`m` → `-lm`). See [C interoperability](#c-interoperability).

Any other import name is resolved as a compiled Paper library
(`<IMPORT>mylib<IMPORT>` looks for `mylib.o`). See
[Libraries](#libraries-o).

### Libraries (.o)

A library is a Paper compilation unit without `main`. Compile it with:

```sh
./paper compile code.paper --library          # writes /lib/paper/code.o
./paper compile mathlib.paper --library -o Math.o
```

`PAPER_LIBDIR` overrides the library store for an unprivileged build:

```sh
PAPER_LIBDIR=/tmp/paper-libs ./paper compile mathlib.paper --library
PAPER_LIBDIR=/tmp/paper-libs ./paper run app.paper
```

The output file basename without `.o` is the library name and must be a valid
Paper identifier, because it is what `<IMPORT>` uses. The default output is
`/lib/paper/<input-basename>.o` (for example `code.paper` → `/lib/paper/code.o`).
A bare `-o name.o` is also placed in the library directory; an `-o` path with a
directory component is treated as an explicit override. Creating `/lib/paper`
needs write permission there; use `sudo` or `PAPER_LIBDIR` if necessary. A
consumer imports it by name:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Math<IMPORT>

function<int> main() {
    print(add(20, 22));
    return 0;
};
```

* A library may not define `main`; `paper compile --library` rejects it.
* The six built-in library names (`MainLib`, `StdFileIO`, `Rnd_O`, `Sys`,
  `Vector`, `assembly`) are reserved and cannot be shadowed by a `.o` file.
* All user-defined functions in the library are exported. There is no
  `private`/`public` visibility and no namespacing beyond the import name.
* Imported library functions are visible program-wide after the import and are
  type-checked with their real parameter and return types.
* Function name clashes between a user function, a runtime function and an
  imported library function are compile errors.
* A library may import `MainLib`, `StdFileIO`, `Rnd_O`, `Sys`, `Vector`,
  `assembly` and other Paper libraries. Dependencies are resolved recursively and their
  objects are linked transitively into the consumer.
* The compiler finds `<name>.o` in `/lib/paper` (or `PAPER_LIBDIR`), the
  importing source's directory, the current directory, and colon-separated
  directories in `PAPER_LIBPATH`.
* The `.o` is a normal relocatable ELF object. It contains the compiled
  functions and a non-loadable `.paper_exports` section with the library name,
  imports, exported function signatures, exported struct layouts, method
  signatures and compile-time constants. Runtime symbols stay undefined until
  the consumer links them.
* Struct and class metadata records the kind, size and every field's name, type,
  offset and privacy (`struct Mouse struct 16 x:int64:0,y:int64:8`). Method
  metadata records the owner, name, return type and parameters, excluding the
  hidden `this` (`method PaperWindow init bool int64,int64,string`). Imported
  structs can be declared, read, written, passed as `T*` and used to call
  methods; a library struct that collides with a consumer struct is an error.
* Constants use `const <name> <type> <value>` lines in `paperlib 2` metadata and
  are inlined by the consumer. Values are decimal for bool/char/integers,
  `0x`+16 hex digits for double, and hex bytes for strings (`-` is empty).
* Field default expressions and private-method visibility are not part of the
  metadata: an imported struct starts zeroed, and imported methods are callable.
* `paper check file.paper --library` type-checks a library without producing an
  object; `paper asm file.paper --library` prints its assembly including export
  metadata.
* Library objects must be produced by a compiler with the same metadata format
  (`paperlib 2`; readers accept `paperlib 1`).

Example layout:

```text
mathlib.paper       -> paper compile mathlib.paper --library -> /lib/paper/mathlib.o
app.paper           <IMPORT>mathlib<IMPORT>
paper run app.paper
```

The importer links `mathlib.o` together with the consumer's assembly and the
runtime object. If `mathlib.paper` imports another custom library, the resolver
also links that library's object.

### Bundled math library

`math/math.paper` is the first bundled library and it is written entirely in
Paper — no `<C_IMPORT>`, no libm. `./install.sh` compiles it into
`/lib/paper/math.o`, so a consumer only needs:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>math<IMPORT>

function<int> main() {
    print(math_isqrt(144));      // 12
    print(math_gcd(1071, 462));  // 21
    print(math_sqrt(2.0));       // 1.41421
    return 0;
};
```

Every function is exported, so the `math_` prefix is what keeps the library from
colliding with a consumer's own functions (a collision is a hard
`duplicate function` error).

| Function | Result |
|---|---|
| `math_abs(int64)` | absolute value |
| `math_imin` / `math_imax(int64, int64)` | integer minimum / maximum |
| `math_clamp(int64, lo, hi)` | clamp into `[lo, hi]` |
| `math_sign(int64)` | `-1`, `0` or `1` |
| `math_is_even(int64)` | `bool` |
| `math_gcd` / `math_lcm(int64, int64)` | Euclidean gcd, least common multiple |
| `math_ipow(int64, int64)` | exponentiation by squaring; negative exponents return 1 |
| `math_isqrt(int64)` | largest `r` with `r*r <= n`, exact integer arithmetic |
| `math_log2(int64)` | floor of log2, `-1` for `n <= 0` |
| `math_fabs` / `math_fmin` / `math_fmax(double)` | double variants |
| `math_sqrt(double)` | Newton's method; returns 0 for `x <= 0` |
| `math_trunc` / `math_floor` / `math_ceil` / `math_round(double)` | rounding, half away from zero |
| `math_fmod(double, double)` | `x - trunc(x/y)*y` |
| `math_lerp(a, b, t)` | `a + (b - a) * t` |
| `math_deg2rad` / `math_rad2deg(double)` | angle conversion |
| `math_hypot(double, double)` | `sqrt(a*a + b*b)` without intermediate overflow |

Two limits are deliberate and documented in the source:

* `math_sqrt` returns `0` for negative input, because Paper has no NaN and
  `0.0 / 0.0` traps at runtime.
* `math_fmod` is only accurate while `x / y` fits in `int64`. Paper's `%` is
  integer-only, so range reduction past that bound cannot be expressed. This is
  also why there is no `sin`/`cos`/`pow` here: they need accurate range
  reduction and `log`/`exp`, which the language cannot currently write without
  lying about precision.

### Bundled StringMath library

`StringMath/StringMath.paper` is a byte-string library exported as a class,
`strmath`, and compiled by `./install.sh` into `/lib/paper/StringMath.o`.
Paper cannot index a `string*` or write a byte into an `alloc` buffer, so two
small embedded C helpers do exactly those two operations; length, clamping and
the search loop stay in Paper, and the consumer never sees the helpers.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StringMath<IMPORT>

function<int> main() {
    strmath m;
    string text = "the quick brown fox";
    print(m.str_get_pos(text, 4));  // 'q'
    print(m.substr(text, 0, 3));    // "the"
    print(m.str_find(text, 'q'));   // 4
    print(m.str_find(text, 'z'));   // -1
    return 0;
};
```

| Method | Result |
|---|---|
| `char str_get_pos(string* string, int64 pos)` | byte at `pos`; `'\0'` when negative or past the end |
| `string substr(string* string, int start, int end)` | fresh copy of the half-open byte range `[start, end)`, both ends clamped to `[0, length]`; `end <= start` is empty |
| `int str_find(string* str, char c)` | index of the first byte equal to `c`, `-1` when absent |

`char` is a signed byte and `string` is NUL-terminated UTF-8, so all positions
are byte offsets rather than code points: a position can land inside a
multi-byte sequence. The class must be instantiated (`strmath m;`) because Paper
has no static methods. A null `string*` is a runtime error via `strlen`.

### Bundled PaperWindow library

`PaperWindow/PaperWindow.paper` wraps Xlib and is compiled by `./install.sh`
into `/lib/paper/PaperWindow.o`. It is the end-to-end proof of exported structs
and methods: the consumer declares `PaperWindow` and `Mouse` using only the
object's metadata.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>PaperWindow<IMPORT>

function<int> main() {
    PaperWindow window;
    if (!window.init(800, 600, "PaperWindow")) {
        print("no display");
        return 1;
    }

    Mouse mouse;
    int64 frames = 0;
    while (window.Poll()) {
        window.GetMouseWithinWindow(mouse);
        print(mouse.x);
        print(mouse.y);
        frames += 1;
        if (frames >= 5) { break; };
    }
    window.Close();
    return 0;
};
```

| Member | Signature | Behaviour |
|---|---|---|
| `init` | `bool init(int w, int h, string title)` | Opens the default display, creates the window, selects `StructureNotifyMask \| ButtonPressMask`, maps and flushes it. False when there is no display. |
| `GetMouseWithinWindow` | `void GetMouseWithinWindow(Mouse* mouse)` | `XQueryPointer` through an embedded C body that packs x/y into one word; writes the struct fields. |
| `Poll` | `bool Poll()` | Drains queued events; false after `DestroyNotify` or without a display. Never blocks. |
| `Close` | `void Close()` | Destroys the window, closes the display, clears the handle. |

`Mouse` is `struct Mouse { int x; int y; }`, exported alongside the class. Xlib
is declared with `__C__function`; `<C_LIB>-l:libX11.so.6<C_LIB>` is recorded
verbatim in `clib` metadata so the consumer links the runtime soname without
needing a `libX11.so` developer symlink. `examples/paperwindow.paper` takes an
iteration cap from `argv[1]` and exits non-zero with a message when no display
exists, so it builds and runs headless without hanging.

### Inline assembly

```paper
<IMPORT>assembly<IMPORT>

function<void> eax() {
    inline__asm__(mov eax, 1);
};
```

`inline__asm__( ... )` is a statement that copies its body verbatim into the
generated assembly at that point in the function. The body is Intel-syntax
assembly because Paper emits `.intel_syntax noprefix`. The `assembly` import is
required; the import name is lowercase.

```paper
inline__asm__(
    mov rax, 42
    leave
    ret
);
```

* The body is raw text between the matching parentheses. Nested parentheses are
  balanced; semicolons and newlines inside the body are preserved. There are no
  operand constraints, clobber lists or compiler-inserted save/restore.
* `inline__asm__` followed by `(` is reserved and cannot be used as an ordinary
  function name.
* The instructions execute in the current function's stack frame and register
  state. Preserve `rbp`/`rsp` (and the stack alignment) unless you are
  deliberately leaving or returning from the function.
* Labels and assembler directives are emitted verbatim. Use unique local labels;
  a global label or directive can collide with or corrupt the generated file.
* Registers hold no long-lived Paper values between statements: locals are
  reloaded from their stack slots. Inline assembly can read/write registers and
  memory, but the compiler does not track those effects.
* Inline assembly works in libraries too; the raw instructions are emitted into
  the library object.

### C interoperability

Paper can embed C function bodies and call existing C symbols. C code is
compiled into a generated C bridge and linked with the program.

```paper
<IMPORT>MainLib<IMPORT>
<C_IMPORT>stdio.h<C_IMPORT>

__C__function<void> C_function() {
    printf("Hello, World!\n");
}

function<int> main() {
    C_function();
    return 0;
};
```

A body-less declaration binds an existing C function; the header must
prototype it:

```paper
<IMPORT>MainLib<IMPORT>
<C_IMPORT>math.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<double> sqrt(double: value);

function<int> main() {
    print(sqrt(9.0));
    return 0;
};
```

C bodies are real C, not Paper: use C semicolons, includes, macros and C
statements. Braces, strings, character literals and comments are scanned
correctly, so braces inside them do not close the function. The bridge is
compiled with `-x c -std=gnu11`. `__C__function` is reserved as a top-level
declaration keyword.

**Type mapping**

| Paper | C |
|---|---|
| `void` | `void` |
| `bool` | `bool` (via `stdbool.h`) |
| `char` | `char` |
| `int8`, `int16`, `int32`, `int64`, `int` | `int8_t`, `int16_t`, `int32_t`, `int64_t` |
| `float`, `double` | `float`, `double` |
| `string` | `char*` |
| `T*` | `void*` |

`dynamic`, `file`, `Vector<T>`, `wstring` and `strutf16` are rejected in C
signatures. C function parameters/returns are otherwise usable from Paper
normally. `void*: 0` is the explicit null pointer.

C function names live in the C symbol namespace: avoid names already declared by
the included C headers (for example, do not define `printf`). External
declarations bind the real C symbol of the same name.

C functions are called through generated C wrappers that use the Paper ABI, so
floating-point arguments and returns, pointer/string values, and more than six
arguments work without exposing the platform C calling convention to Paper.
Pointer parameters/returns are `void*`; casts are the author's responsibility.

C functions are compilation-unit local: they are callable from Paper code in
the same source, but are not exported by `paper compile --library`.

C interoperability also works in libraries. `paper compile --library` compiles
the bridge, merges it into the library object with `ld -r`, and records every
`<C_LIB>` as a `clib` entry in `.paper_exports`. A consumer importing the
library gets those `-l` flags automatically and never needs the header:

```paper
// cmathlib.paper -> /lib/paper/cmathlib.o (bridge merged in)
<C_IMPORT>math.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<double> sqrt(double: value);

function<double> cmath_sqrt(double: x) {
    return sqrt(x);
}
```

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>cmathlib<IMPORT>

function<int> main() {
    print(cmath_sqrt(2.0));   // 1.41421
    return 0;
};
```

Wrapper symbols carry the library name (`paper_cwrap_cmathlib_sqrt`), so two
libraries may wrap the same C function without a duplicate-symbol error.
`--c-include` and `--c-flag` apply to `paper compile --library` as well.

Extra compiler/linker controls:

```sh
./paper run app.paper --c-include /opt/glfw/include --c-flag -DGLFW_INCLUDE_NONE --c-link -lglfw
```

- `--c-include <dir>` adds an include directory for the C bridge.
- `--c-flag <flag>` adds a raw compile flag.
- `--c-link <flag>` adds a raw link flag.
- `<C_LIB>name<C_LIB>` adds `-lname`; a value starting with `-` is passed as-is.

For OpenGL, include the GLFW/GL headers, declare the functions with `C_LIB`
entries, and use `void*` for window/context handles. Modern OpenGL functions
usually need a loader such as GLAD; the generated C wrapper calls the header
macro/function-pointer name normally, so GLAD-style bindings work once its
header/object is available.

### Entry point

Executable code lives **only inside `main`**, like C/C++. The top level accepts
imports and function definitions; top-level statements or variable declarations
are a compile error.

Supported `main` forms:

```paper
function<int> main() { return 0; };
function<void> main() { return; };
function<int> main(int: argc) { return 0; };
function<int> main(int: argc, Vector<string>: argv) { ... };  // needs Vector
function<int> main(int: argc, string*: argv) { ... };         // raw C argv
```

`argc` must be an integer type; `argv` is either a `Vector<string>` built from
the process arguments (indexable, `argv.length() == argc`) or the raw C
`char**` pointer (opaque in Paper). `argv[0]` is the executable path, as in C.
`main` must return `void` or an integer type; an integer return value becomes
the process exit status, and `void` exits with 0.

### Types

| Type | Representation | Notes |
|---|---|---|
| `int8`, `int16`, `int32`, `int64` | signed two's complement, 1/2/4/8 bytes | arithmetic promotes to at least `int32` |
| `int` | alias for `int64` | |
| `bool` | 1 byte, always 0 or 1 | conditions must be `bool` |
| `char` | signed byte | literals accept `0..255`; stored/loaded as signed |
| `float` | IEEE-754 binary32 | |
| `double` | IEEE-754 binary64 | float literals have type `double` |
| `string` | `char*`, NUL-terminated UTF-8 bytes | literals and runtime strings are immutable unless written through `input`/`getch` |
| `wstring` | `uint32_t*`, NUL-terminated | UTF-32 code points |
| `strutf16` | `uint16_t*`, NUL-terminated | UTF-16 code units (surrogate pairs supported) |
| `dynamic` | 16-byte tag + payload | see below |
| `T*` | opaque 8-byte pointer | buffer/opaque pointer only; no deref or arithmetic |
| `file` | 8-byte handle | requires `StdFileIO`; see file I/O below |
| `bytes` | 8-byte handle to a growable binary buffer | requires `MainLib`; explicit length, embedded NULs preserved |
| `Vector<T>` | 8-byte handle to a heap vector | requires `Vector`; `T` is any scalar type or struct handle |
| `void` | no value | function return type only |

Literals: decimal / `0x` hex / `0b` binary integers, floating point with a
fraction and/or exponent, `"strings"` with escapes, `L"wide"`, `u"utf16"`,
`'c'` chars, `true` / `false`. Supported escapes: `\n \t \r \\ \' \" \0 \a \b
\f \v \xNN \uXXXX`.

### Variables and declarations

```paper
int x = 5;
int: y = 6;              // colon form is also accepted
dynamic anything = "text";
string buffer = alloc(4096);
bool flag = false;
file log = file.open("run.log");
Vector<int> numbers;
```

* Local variables are zero-initialized unless an initializer is given.
* `dynamic` requires an initializer.
* A `Vector<T>` declaration creates an empty heap vector even without an
  initializer; assigning one vector to another copies the handle (both names
  refer to the same vector). A `bytes` declaration starts as an empty non-null
  buffer for the same reason.
* Declarations are scoped; inner blocks may shadow outer names, redeclaration in
  the same scope is an error.
* There are no global variables and no top-level executable code. Top-level
  `const` declarations are compile-time values, not storage.

### Compile-time constants

```paper
const int64 MAX_TOKENS = 4096;
const int32 OPCODE_ADD = 0x10;
const bool DEBUG = false;
const char SEPARATOR = ',';
const double SCALE = 0.5;
const string PREFIX = "paper:";
const int64 DOUBLE_MAX = MAX_TOKENS * 2;
```

`const TYPE NAME = <constant expression>;` declares a top-level value before or
between functions. Initializers may be literals, earlier constants, unary
`- + ! ~`, arithmetic/bitwise/comparison/logical expressions, string `+`, and
explicit casts. Constants have no storage: sema evaluates them and inlines a
typed literal at every use. Duplicate names, function collisions, non-constant
initializers, out-of-range values and assignment are compile errors; a local
variable may shadow a constant. Libraries export constants in `paperlib 2`
metadata and consumers inline them.

### Structs and classes

```paper
struct mouse {
    int x;
    int y;
    dynamic label = "67";
}

class counter {
private int64 hidden = 41;
public int64 step = 1;

private function<int64> raw() {
    return hidden;
}

public function<int64> bump() {
    hidden = hidden + 1;
    return raw() + step;
}
}

function<int> main() {
    mouse m;
    m.x = 10;
    m.y = 20;
    print(m.x + m.y);   // 30

    counter c;
    print(c.bump());    // 43
    print(c.bump());    // 44
    return 0;
};
```

* `struct Name { ... }` and `class Name { ... }` declare an object type; the
  optional `=` before `{` is accepted. Members are separated by newlines and/or
  `;`.
* Members are `TYPE name;`, `TYPE name = <constant>;` or a method
  `function<TYPE> name(params) { ... }`.
* `public` / `private` prefixes a member and applies to the members that follow.
  A `struct` defaults to public, a `class` to private.
* Private fields and methods are reachable only from a method of the same type.
* Fields sit on 8-byte slots in declaration order (`dynamic` uses 16), and the
  object size is their sum.
* A struct or class value is an 8-byte **handle** to a heap object, like
  `Vector` and `file`. Declaring a local allocates it and applies each field's
  declared default; assigning or passing it copies the handle, so two names
  refer to the same object. `Name` converts implicitly to a `Name*` parameter.
  Nested struct, `Vector` and `bytes` fields without an initializer are
  allocated; a self/cyclic struct field stays 0 instead of recursing forever.
* Self-referential and cyclic fields are legal because a struct field is a
  handle: `struct Node { int value; Node next; }` builds linked lists and trees,
  and `p.next.x` / `p.next = q` work.
* Map bracket sugar: define `function<T> at(string key)` and
  `function<void> set(string key, T value)` and use `m["k"]`,
  `m["k"] = v`, `m["k"] += x`. The key parameter must be `string`; the element
  type comes from `at`, and `set` receives the coerced value.
* `value.field`, `handle.field` and `this.field` all read the same way, and
  `value.field = x` (including `+=`) is a valid assignment target.
* Inside a method, a bare `field` means `this.field`, and a bare call to a
  sibling method means `this.method(...)`.
* `Vector<Struct>` is supported: elements are shared 8-byte handles. Libraries
  export `Vector<Name>` signatures.

Not supported yet: inheritance, constructors with parameters, static methods,
struct literals, and structs in `dynamic` or C signatures. Struct layouts,
method signatures and compile-time constants are exported to compiled
libraries. Field defaults and method privacy are not, so an imported struct
starts with zeroed fields and its methods are callable.

### Functions

```paper
function<int> add(int: x, int: b) {
    return int: x + b;
};

function<void> log(string: message) {
    print(message);
    return;
};
```

* Parameters use `TYPE: name`.
* All functions are visible throughout the program (recursion and forward calls
  work).
* Calls pass up to 6 machine words in registers and the rest on the stack
  (platform System V registers `rdi rsi rdx rcx r8 r9`). A `dynamic` parameter
  consumes two words. Floats are passed as raw bits; this is a Paper-internal
  convention, while MainLib calls use the standard SysV ABI.
* Return values: scalars (and float bit patterns) in `rax`; `dynamic` as tag in
  `rax` and payload in `rdx`. A non-void function that falls off its body calls
  the runtime's missing-return trap (exit 1).

### Control flow

```paper
if (condition) {
    ...
} else if (other) {
    ...
} else {
    ...
};

while (condition) {
    ...
    if (done) { break; };
    if (skip) { continue; };
};
```

`if`/`while` conditions must be `bool` (use an explicit cast if needed).
`while` is the only loop form. `break`/`continue` are valid only inside loops.

### Expressions and operators

Precedence, tightest first:

1. calls `f(...)`, method calls `value.method(...)`, indexing `value[index]`,
   parentheses
2. unary `!`, `-`, `+`, `~`, and casts `TYPE: unaryExpression`
3. `* / %`
4. `+ -`
5. `<< >>`
6. `< > <= >=`
7. `== !=`
8. `&`
9. `^`
10. `|`
11. `&&`
12. `||`
13. assignment `= += -= *= /= %=` (right associative)

Notes:

* `TYPE: expression` casts the immediately following unary expression, so
  `double: a / b` casts `a` only. In a return statement, `return TYPE: expr;`
  casts the whole returned expression.
* Integer arithmetic uses 64-bit registers with operands promoted to the wider
  of `int32` / `int64`. Assignment and explicit casts truncate to the target
  width (e.g. `int8: 128` becomes `-128`).
* Integer `/` truncates toward zero; `%` is the remainder. Division or modulo by
  zero aborts with a runtime error.
* Mixed integer/float expressions convert to `double` if either side is
  `double`; otherwise to `float` if either side is `float`.
* `&&` and `||` short-circuit; operands must be `bool`.
* `==` / `!=` on strings, wstrings and UTF-16 strings compare content. `+` on
  `string` concatenates and allocates a new buffer. Other string ops (ordering,
  concatenation across string kinds) are errors.
* `dynamic` supports `==`, `!=`, ordering, `+ - * / %` and unary `-` directly;
  the runtime checks tags. Numeric results are int-tagged when both operands are
  integer tags and double-tagged otherwise; `+` also concatenates two strings;
  `%` requires integers; ordering compares numbers or matching string kinds.
  Other operators require an explicit cast.
* Pointer comparisons support `==` / `!=` on identical pointer types.
* `Vector<T>` indexing (`values[i]`) reads or assigns one element; the index must
  be an integer. Reading past the end is a runtime error; assigning past the end
  grows the vector and zero-fills the gap. `values.append(x)` adds one element at
  the end, and `values.length()` returns the element count.
* `bytes` indexing (`b[i]`) reads or writes one `char`, with the same
  grow-on-write rule. Bytes methods: `length`, `append_char`, `append_string`,
  `append_bytes`, `append_int(value, base)`, `to_string`, `equals`.
* Struct map sugar: `m["k"]` / `m["k"] = v` resolve to `m.at("k")` /
  `m.set("k", v)` when the struct defines those methods. `m["k"] += x` evaluates
  the key and the read once.
* `file` and `bytes` handles are opaque: only their methods consume them.
  Files, bytes and vectors cannot be converted to `dynamic`.
* No `++`/`--`, ternary, `for`, `do`/`switch`, or user-defined operators.

### Casts

Explicit cast syntax: `TYPE: value` (also accepted in return annotations).
Implicit conversions:

* `dynamic` accepts any non-pointer value (`file`, `bytes` and `Vector<T>`
  handles are rejected). Reading a `dynamic` value into a concrete type requires
  an explicit cast, except `dynamic -> bool` (truthiness), which is implicit.
* integer widening (`int8 -> int16 -> int32 -> int64`), bool/char -> integer,
  integer -> float/double, `float -> double`.
* `string -> T*` (buffer semantics) and `string -> char*`/`string*`.
* integer literals may initialize narrower integer types when the value fits;
  float literals may initialize `float`.

Explicit-only: narrowing integers, integer -> bool, float -> integer, numeric
narrowing (`double -> float`), pointer <-> pointer, string <-> pointer,
integer <-> pointer (including `void*: 0` for null), `dynamic` -> concrete.
Invalid combinations (e.g. `string -> int`, `string -> bool`) are compile
errors.

Dynamic casts are runtime-checked: `int: d` accepts tags int/bool/char and
double (converting), `double: d` accepts double and integer tags,
`string: d` requires a string tag, and so on. A mismatch prints
`paper runtime error: dynamic cast failed` and exits 1.

### Dynamic values

`dynamic` is a tagged 16-byte value. Assigning any supported value to it packs a
tag and payload; `print` switches on the tag:

| Tag | Value |
|---|---|
| 1 | bool (`true`/`false`) |
| 2 | integer (`%lld`) |
| 3 | double (`%g`; float is widened) |
| 4 | string (UTF-8) |
| 5 | wstring (converted to UTF-8) |
| 6 | strutf16 (converted to UTF-8) |
| 7 | char (single byte) |

Pointers cannot be stored in `dynamic`.

Dynamic operations are checked at runtime:

* `+ - * / %`, unary `-`: numeric operands; integer-tag pairs produce an int,
  any double operand produces a double. `/` by zero is an error for integer
  pairs; `%` requires integers. `+` with two strings concatenates them.
* `< > <= >=`: compares two numbers numerically, or two values of the same
  string kind lexicographically.
* `==`/`!=`: numeric tags compare as doubles across tags; strings compare by
  content. Different non-numeric tags are unequal.
* Truthiness (`bool:`, `!`, `&&`, `||`, `if`/`while` conditions): false for
  integer/bool/char 0, double 0.0, and empty strings; true otherwise.
* Incompatible tag combinations terminate with a runtime error.

### MainLib

| Function | Signature | Behaviour |
|---|---|---|
| `print` | `dynamic -> dynamic` | Writes the value and a newline, returns the value (so calls chain). |
| `eprint` | `dynamic -> dynamic` | Writes the value and a newline to stderr, returns the value. Diagnostics never go to stdout. |
| `input` | `void input(string* buffer)` | Reads one line from stdin into the buffer, strips trailing CR/LF. **The buffer must hold at least 4096 bytes**; allocate it with `alloc(4096)`. Lines longer than 4095 bytes leave the remainder in stdin. |
| `getch` | `void getch(char* buffer)` | Reads one byte. On a TTY it temporarily enters raw mode and restores the terminal afterwards; on pipes it reads the next byte. EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed heap allocation, `1..67108864` bytes; aborts on bad size or OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length of a NUL-terminated string. |
| `parse_int` | `int64 parse_int(string text, int64 base)` | Optional sign, `_` separators, decimal, `0x` hex and `0b` binary. Base 0 auto-detects; otherwise 2..36. Malformed input/overflow aborts with `paper runtime error: parse_int: ...`. |
| `parse_float` | `double parse_float(string text)` | `strtod`-style digits, fraction and exponent (`_` ignored). Malformed/out-of-range input aborts with `paper runtime error: parse_float: ...`. |
| `bytes_alloc` | `bytes bytes_alloc(int64 n)` | `n` zeroed bytes, 0..67108864. |
| `bytes_from_string` | `bytes bytes_from_string(string s)` | Copy the string bytes into a new buffer. |

A `string` value can be passed to the `string*` / `char*` buffer parameters
directly (implicit buffer conversion), as in:

```paper
string name = alloc(4096);
input(name);
print("hello, " + name);
string key = alloc(2);
getch(key);
```

### StdFileIO (file I/O)

```paper
<IMPORT>StdFileIO<IMPORT>

file log = file.open("run.log");   // create if missing, returns a handle
log.write("fresh contents");       // truncate and write the dynamic value
log.append(" more");               // append the dynamic value
string buffer = alloc(4096);
int64 count = log.read(buffer);    // read up to 4095 bytes into the buffer
```

| Function | Signature | Behaviour |
|---|---|---|
| `file.open` | `file file.open(string name)` | Opens (creating if needed) `name` and returns a path handle. A failed open is a runtime error. |
| `open` | `file handle.open(string name)` | Replaces the handle in place (shorthand for `handle = file.open(name)`). |
| `append` | `file handle.append(dynamic text)` | Appends the value in its printable form (no newline) and returns the handle. |
| `write` | `file handle.write(dynamic text)` | Truncates the file, writes the value in its printable form (no newline), returns the handle. |
| `read` | `int64 handle.read(dynamic* buffer)` | Reads up to 4095 bytes from the start of the file, NUL-terminates the buffer, and returns the byte count. **The buffer must hold at least 4096 bytes.** |
| `size` | `int64 handle.size()` / `int64 file.size(file handle)` | Current file size in bytes. |
| `read_at` | `bytes handle.read_at(int64 offset, int64 length)` | Seeks to `offset` and returns exactly the bytes read (empty past EOF), preserving embedded NULs. Offset ≥ 0; length 0..67108864. |
| `write_bytes` | `file handle.write_bytes(bytes data)` | Truncates and writes the raw bytes, returns the handle. |
| `append_bytes` | `file handle.append_bytes(bytes data)` | Appends the raw bytes, returns the handle. |

* `file.open` is a static constructor; `append` / `write` / `read` / `size` /
  `read_at` / `write_bytes` / `append_bytes` are methods on a file handle.
  `file.size(handle)` is also accepted as a static-style call. A zero-initialized
  handle is not open; using one is a runtime error. `handle.open(name)` replaces
  the handle in place (shorthand for `handle = file.open(name)`), so
  `file f; f.open("x"); f.write("y");` works.
  Method calls can chain: `file.open("x.log").write("ready");`.
  Text formatting matches `print`, so strings, numbers, chars, booleans and wide
  strings all work as `dynamic` arguments.
* `read`/`write`/`append` keep their text behaviour; random access uses
  `fseek`/`fread`/`fwrite` on the stored path and never NUL-terminates or
  truncates binary data.

### Sys (process and environment)

```paper
<IMPORT>Sys<IMPORT>

print(sys.env("HOME"));
print(sys.run("true"));                    // 0
bytes output = bytes_alloc(0);
print(sys.run_capture("echo out; echo err 1>&2", output));
print(output.to_string());                 // out + err, combined
```

| Function | Signature | Behaviour |
|---|---|---|
| `sys.run` | `int64 sys.run(string command)` | Runs through `/bin/sh` and returns the exit code (`128 + signal`, `-1` if the shell could not start). |
| `sys.run_capture` | `int64 sys.run_capture(string command, bytes output)` | Captures combined stdout+stderr into `output` (replacing it) and returns the exit code. |
| `sys.env` | `string sys.env(string name)` | Environment value, or `""` when unset. |

These are the primitives the driver uses for `as`, `g++`, `ld -r` and the
`PAPER_LIBDIR` / `PAPER_LIBPATH` environment.

### Bytes

```paper
<IMPORT>MainLib<IMPORT>

bytes data = bytes_from_string("bin");
data.append_char('\0');
data.append_string("tail");
data[0] = 'B';
print(data.length());       // 8
print(data[0]);             // 'B'
bytes copy = bytes_alloc(4);
copy.append_bytes(data);
print(copy.length());       // 12
```

`bytes` is a growable, binary-safe heap buffer behind an 8-byte handle with an
explicit byte length. Embedded NULs are data. `b[i]` reads/writes one `char`;
out-of-range reads abort (`paper runtime error: bytes: index out of range`) and
out-of-range writes grow and zero-fill. Methods:

* `b.length()` — byte count.
* `b.append_char(c)`, `b.append_string(s)`, `b.append_bytes(other)` — append;
  self-append is safe.
* `b.append_int(value, base)` — base 10 (signed decimal) or 16 (lowercase
  two's-complement hex); other bases abort.
* `b.to_string()` — fresh NUL-terminated copy (stops at the first NUL when
  printed).
* `b.equals(s)` — content comparison against a string.

Buffers grow by doubling under the 64 MiB allocation cap and are shared by
handle like vectors.

### Rnd_O (random numbers)

```paper
<IMPORT>Rnd_O<IMPORT>

string buffer = alloc(64);
dynamic value = rnd(1, 10, buffer);       // integer in [1, 10]
dynamic ratio = rnd(0.0, 1.0, buffer);    // double in [0.0, 1.0]
```

`dynamic rnd(dynamic min, dynamic max, dynamic* buffer)` returns a random
number. If both bounds are integer-tagged (bool/char/int) the result is an
integer drawn uniformly from the inclusive range `[min, max]`; if either bound
is `double`, the result is a double in `[min, max]`. `min > max` is a runtime
error. The result is also written as text (NUL-terminated) into `buffer`, which
must be writable and at least 64 bytes.

### Vector

```paper
<IMPORT>Vector<IMPORT>

Vector<int> numbers;
numbers[0] = 5;
numbers.append(10);
numbers[2] = 20;
print(numbers.length());   // 3
print(numbers[1]);         // 10
```

* `Vector<T> values;` declares an empty vector of `T` (any scalar type:
  integers, `bool`, `char`, floats, strings, `dynamic`, `file`, `bytes`,
  pointers, nested vectors, or struct/class handles). `Vector<Struct>` stores
  shared 8-byte handles, so mutating an element mutates the same object.
* `values[index]` reads or writes one element. Reads past the end are runtime
  errors; writes past the end grow the vector and zero-fill the gap.
* `values.append(value)` adds one element at the end; `value` must be
  convertible to `T`.
* `values.length()` returns the element count as `int64`.
* Vectors are reference handles: passing one to a function or assigning it to
  another variable shares the same storage. Elements live on the heap for the
  process lifetime (no garbage collector).

### Runtime and memory

* No garbage collector. String concatenation allocates; `alloc` returns memory
  that lives for the process lifetime; a `Vector<T>` or `bytes` declaration
  without an initializer allocates, and both grow by reallocating. Programs
  that build many strings, vectors or byte buffers will grow their heap.
* Checked failures exit nonzero with a runtime error on stderr: integer division
  by zero, failed dynamic casts, invalid dynamic operations, missing returns,
  invalid allocation sizes, out-of-memory, out-of-range vector/bytes reads,
  invalid vector/bytes indices, unopened file handles, failed file opens, bad
  `read_at` offsets/lengths, malformed `parse_int`/`parse_float` input, invalid
  `bytes.append_int` bases, and invalid `rnd` bounds. They never silently return
  garbage.
* Integer overflow wraps at the destination width; `INT64_MIN / -1` traps at the
  CPU level like other x86 `idiv` overflow.

### Paper-hosted runtime

`runtime/` re-implements the runtime symbols in pure Paper plus `inline__asm__`
Linux x86-64 syscalls (`read`, `write`, `open`, `close`, `lseek`, `fstat`,
`mmap`, `exit`, `execve`, `fork`, `pipe`, `wait4`, `ioctl`); it has no
`<C_IMPORT>` and no embedded C:

```sh
make runtime                       # runtime/paper_runtime.o
./paper run examples/hello.paper --runtime runtime/paper_runtime.o
```

`runtime/MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper` and `Vector.paper`
implement the same `paper_print`, `paper_alloc`, `paper_strlen`,
`paper_vec_*`, `paper_file_*`, `paper_bytes_*`, `paper_args_create`,
`paper_rnd`, `paper_parse_*` and `paper_sys_*` symbols with the same ABI and
fail-closed error text. The exported symbols are ordinary Paper functions
compiled with `--runtime-symbols` (asm names `paper_<name>`); byte/tag work
lives in inline assembly, dynamic returns use the two-word `rax`/`rdx` shim
convention, and `%g`, `parse_int`, `parse_float`, `bytes`, `Vector` and process
helpers are implemented in Paper. `runtime/build.sh` merges the four objects
with `ld -r`. The embedded C++ runtime remains the default for `paper
build/run` without `--runtime`; the test suite builds the Paper runtime and runs
a representative slice against it.

## Compiler structure

2.0.0 is a Paper-hosted rewrite of the language. The frozen C++ compiler in
`src/` remains stage0 and the oracle (`./paper`); `compiler/` contains the new
implementation in Paper. `compiler/build.sh` concatenates its modules into
`.build/compiler.paper` and builds it with the selected stage:

```sh
make compiler
PAPER=compiler/.build/paperc BUILD_DIR=compiler/.build/stage2 \
  OUT=compiler/.build/paperc2 compiler/build.sh
```

| Path | Role |
|---|---|
| `compiler/00_prelude.paper` | shared records, constants and compiler state |
| `compiler/10_util.paper` | paths, shell quoting, raw output/exit, file helpers |
| `compiler/20_lexer.paper` | tokens, strings/chars, comments, raw asm/C bodies, import tags |
| `compiler/30_parser.paper` | recursive-descent parser into the generic AST |
| `compiler/40_types.paper` | type construction/interning, equality, metadata names |
| `compiler/50_sema.paper`, `55_sema_expr.paper` | scopes, functions, imports, structs, constants, expressions, methods, map sugar |
| `compiler/60_codegen.paper` | x86-64 System V assembly, the same instructions as stage0 |
| `compiler/70_library.paper` | ELF `.paper_exports` reader, metadata parser, dependency resolution |
| `compiler/80_cffi.paper` | C type mapping and generated bridge |
| `compiler/90_driver.paper` | CLI, temp directories, toolchain, metadata writer |
| `src/lexer.*` | stage0 tokens, string/char literal decoding, comments, raw inline-assembly bodies |
| `src/parser.*` | stage0 recursive-descent parser, precedence climbing, AST, types, top-level constants, method calls, indexing/map sugar, `inline__asm__` |
| `src/ast.h` | stage0 AST and function/program model |
| `src/sema.*` | stage0 scopes, type checking, import gating, imported library signatures, method/map resolution, constant evaluation, cyclic struct layout, conversions, entry-point rules, inline-assembly gating |
| `src/codegen.*` | stage0 x86-64 System V assembly: stack frames, expression evaluation, calls, vector/bytes elements, map updates, data, exported library symbols, inline assembly |
| `src/library.*` | stage0 `.o` lookup, `.paper_exports` ELF metadata parsing (version 1 and 2), recursive dependency resolution |
| `src/cffi.*` | stage0 C type mapping, C function body validation support, generated C bridge/wrappers, public C bodies for runtime mode |
| `src/runtime.cpp` | MainLib, StdFileIO, Rnd_O, Sys and Vector runtime embedded as C++ source and compiled per build (still the default runtime) |
| `runtime/` | pure-Paper runtime sources and `build.sh` for `--runtime` |
| `src/main.cpp` | stage0 CLI driver, temp directory, library compilation, `--runtime`/`--runtime-symbols`, C bridge compilation, assembler/link invocation |
| `tests/differential.sh` | stage0-vs-stageN assembly/metadata and behaviour comparison |
| `docs.html` | self-contained language reference |
| `examples/` | runnable sample programs; library examples in `examples/library/` |
| `tests/` | end-to-end cases, library cases and expected output; `make test` |

Generated code uses Intel-syntax GNU assembly, RIP-relative literals, a 16-byte
stack alignment invariant, and System V argument registers. User `main` is
emitted as `paper_main`, with a C-ABI `main` wrapper that passes `argc`/`argv`
and builds the `Vector<string>` form when requested. Library compilation emits
every function as a global symbol and appends the `.paper_exports` metadata
section. The driver writes `program.s` and `paper_runtime.cpp` into a temp
directory, invokes `g++ -O2 -std=c++17`, and removes the directory unless
`--keep` is given; `paper compile --library` assembles only the library object
without the runtime.

## Limitations

* Target: Linux x86-64 only (generated code and the runtime use Linux/glibc
  facilities such as `termios` for `getch`).
* No closures, exceptions, global variables, or operator overloading.
  `Vector<T>` is the only generic type; structs and classes have no inheritance,
  no parameterised constructors and no static methods. Map syntax is user-level
  sugar over `at`/`set`, not a built-in dictionary. User code sharing is through
  compiled libraries, not modules or source imports.
* A struct or class value is a heap handle, so assigning it or passing it as an
  argument shares storage rather than copying the object. Self/cyclic fields are
  handles and default to 0.
* `wstring`/`strutf16` support literals, variables, printing and `==`/`!=`;
  string concatenation is `string` only.
* 2.0.0 keeps the embedded C++ runtime as the default; `runtime/` is the
  pure-Paper alternative selected with `--runtime`. Its allocator does not free,
  `%g` is a six-significant-digit implementation, and `parse_int` rejects
  `"-9223372036854775808"` as overflow. With `--runtime`, C `stdio` output may
  be flushed at exit after Paper output because Paper writes through raw
  syscalls; `PaperWindow` is unaffected.
* The 2.0.0 compiler is built from `compiler/*.paper`; `compiler/build.sh` needs
  stage0's `src/runtime.cpp` for the embedded default-runtime literal. The
  driver shells out to `mktemp`, `realpath`, `test`, `rm` and `mkdir`.
* Paper string literals are NUL-terminated in the compiler's token model, so a
  literal containing an embedded `\0` is truncated in generated data.
* Pointers are opaque buffers: no dereference syntax, indexing, or arithmetic.
  `file.read` and `rnd` accept pointer buffers but cannot check their size; use
  `bytes` and `read_at` for binary data.
* Vector elements are limited to scalar-sized values (1..16 bytes); struct
  elements are 8-byte shared handles. There is no `Vector` literal and no
  removal/insertion API. A declaration without an initializer allocates; vectors
  and bytes are never freed.
* Compile-time constants accept only literal/constant expressions and cannot be
  assigned; there are no global variables.
* File handles store the path; each `append`/`write`/`read` opens the file in
  the matching mode and closes it again. Files are plain stdio files.
* `file.read` reads at most 4095 bytes from the start of the file per call and
  requires a 4096-byte buffer; `read_at` is the binary-safe random-access path.
* `rnd` requires a writable buffer of at least 64 bytes when a buffer is passed;
  pass `alloc(64)` (never a string literal) to receive the text form.
* `main` may take `(int argc)`, `(int argc, Vector<string> argv)` or
  `(int argc, string* argv)`. `argv[0]` is the executable path; the raw
  `string*` form is an opaque C `char**` with no indexing in Paper.
* Library objects are ELF relocatables built by this compiler (`paperlib 2`
  metadata; version 1 is still read). All non-`main` functions are exported;
  there is no private visibility, namespacing or versioning. Imported functions
  share the global function namespace and cannot clash with runtime or other
  imported functions. Struct layouts, method signatures and constants are
  exported; field defaults and private-method visibility are not, so imported
  struct fields start zeroed and imported methods are callable.
* The Paper-hosted runtime is optional and not the default; the embedded C++
  runtime stays canonical for ABI changes.
* Custom library files must be named `<ImportName>.o` and are searched in
  `/lib/paper` (or `PAPER_LIBDIR`), the importing source's directory, the
  current directory and `PAPER_LIBPATH`. The default library output directory
  needs write permission; set `PAPER_LIBDIR` or use `-o <path>` otherwise.
* C interoperability works in executables and libraries. External C
  declarations require a header prototype; C functions are not exported to
  library consumers (expose them through Paper wrappers). `dynamic`, `file`,
  `Vector<T>` and wide string types cannot cross the C boundary, and
  function-pointer parameters/returns are not supported.
* Inline assembly is raw text with no operand constraints or clobber tracking.
  It can break the stack frame, calling convention, or generated file if used
  carelessly; the compiler cannot verify register or memory effects.
* `main` receives no other arguments.
* The compiler itself requires `g++`/`as` at runtime; emitted programs require
  libc and libstdc++.
* Integer overflow wraps at the destination width; `INT64_MIN / -1` traps at the
  CPU level like other x86 `idiv` overflow.
