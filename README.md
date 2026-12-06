# Paper

Paper is a statically typed, compiled programming language implemented in C++17.
The compiler (`./paper`) lexes, parses, type-checks and emits x86-64 assembly
(GNU `as`, Intel syntax), then links the program together with a small runtime
object that implements **MainLib**, **StdFileIO**, **Rnd_O** and **Vector**.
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
make                      # build the compiler
./paper run examples/hello.paper
./paper build examples/fibonacci.paper -o fib && ./fib
./paper run examples/args.paper -- one two
./paper run examples/inline_asm.paper
./paper run examples/c_ffi.paper
./paper compile examples/library/mathlib.paper --library
./paper run examples/library/app.paper
./paper asm examples/hello.paper | head -40
./paper check examples/tour.paper
make test                 # end-to-end cases
```

`examples/README.md` indexes every example, the supported `main` signatures and
argv usage. `docs.html` is a complete, self-contained language reference you can
open in a browser.

Requirements: Linux x86-64, a C++17 compiler for the compiler itself, and
`g++` + GNU `as` on `PATH` at compile time (the driver assembles the emitted
`.s` and compiles the runtime object). Set `PAPER_CXX` to use a different
C++ driver. Generated executables need the standard C/C++ runtime (libc and
libstdc++).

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

Built-in libraries are `MainLib`, `StdFileIO`, `Rnd_O`, `Vector` and
`assembly`. Each import makes its functions/types visible; using a library name
without the import is a compile error with a hint. Imports may appear anywhere
at top level. The runtime is compiled as an object file
(`paper_runtime.cpp`) and linked into every executable; a library object leaves
runtime symbols undefined until its consumer links it.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StdFileIO<IMPORT>
<IMPORT>Rnd_O<IMPORT>
<IMPORT>Vector<IMPORT>
```

* `MainLib` — `print`, `input`, `getch`, `alloc`, `strlen`.
* `StdFileIO` — the `file` type, `file.open`, and the `append` / `write` /
  `read` methods on file handles.
* `Rnd_O` — `rnd`.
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
* The five built-in library names (`MainLib`, `StdFileIO`, `Rnd_O`, `Vector`,
  `assembly`) are reserved and cannot be shadowed by a `.o` file.
* All user-defined functions in the library are exported. There is no
  `private`/`public` visibility and no namespacing beyond the import name.
* Imported library functions are visible program-wide after the import and are
  type-checked with their real parameter and return types.
* Function name clashes between a user function, a runtime function and an
  imported library function are compile errors.
* A library may import `MainLib`, `StdFileIO`, `Rnd_O`, `Vector`, `assembly`
  and other Paper libraries. Dependencies are resolved recursively and their
  objects are linked transitively into the consumer.
* The compiler finds `<name>.o` in `/lib/paper` (or `PAPER_LIBDIR`), the
  importing source's directory, the current directory, and colon-separated
  directories in `PAPER_LIBPATH`.
* The `.o` is a normal relocatable ELF object. It contains the compiled
  functions and a non-loadable `.paper_exports` section with the library name,
  imports and exported function signatures. Runtime symbols stay undefined until
  the consumer links them.
* `paper check file.paper --library` type-checks a library without producing an
  object; `paper asm file.paper --library` prints its assembly including export
  metadata.
* Library objects must be produced by a compiler with the same metadata format
  (`paperlib 1`).

Example layout:

```text
mathlib.paper       -> paper compile mathlib.paper --library -> /lib/paper/mathlib.o
app.paper           <IMPORT>mathlib<IMPORT>
paper run app.paper
```

The importer links `mathlib.o` together with the consumer's assembly and the
runtime object. If `mathlib.paper` imports another custom library, the resolver
also links that library's object.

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
the same source, but are not exported by `paper compile --library`. C
interoperability is currently rejected in library mode.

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
| `Vector<T>` | 8-byte handle to a heap vector | requires `Vector`; `T` is any scalar type |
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
  refer to the same vector).
* Declarations are scoped; inner blocks may shadow outer names, redeclaration in
  the same scope is an error.
* There are no global variables and no top-level executable code.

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
* `file` handles are opaque: only `file.open` and the file methods consume them.
  Files and vectors cannot be converted to `dynamic`.
* No `++`/`--`, ternary, `for`, `do`/`switch`, or user-defined operators.

### Casts

Explicit cast syntax: `TYPE: value` (also accepted in return annotations).
Implicit conversions:

* `dynamic` accepts any non-pointer value (`file` and `Vector<T>` handles are
  rejected). Reading a `dynamic` value into a concrete type requires an explicit
  cast, except `dynamic -> bool` (truthiness), which is implicit.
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
| `input` | `void input(string* buffer)` | Reads one line from stdin into the buffer, strips trailing CR/LF. **The buffer must hold at least 4096 bytes**; allocate it with `alloc(4096)`. Lines longer than 4095 bytes leave the remainder in stdin. |
| `getch` | `void getch(char* buffer)` | Reads one byte. On a TTY it temporarily enters raw mode and restores the terminal afterwards; on pipes it reads the next byte. EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed heap allocation, `1..67108864` bytes; aborts on bad size or OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length of a NUL-terminated string. |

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

* `file.open` is a static constructor; `append` / `write` / `read` are methods on
  a file handle. A zero-initialized handle is not open; using one is a runtime
  error. `handle.open(name)` replaces the handle in place (shorthand for
  `handle = file.open(name)`), so `file f; f.open("x"); f.write("y");` works.
  Method calls can chain: `file.open("x.log").write("ready");`.
  Text formatting matches `print`, so strings, numbers, chars, booleans and wide
  strings all work as `dynamic` arguments.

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
  integers, `bool`, `char`, floats, strings, `dynamic`, `file`, pointers or
  nested vectors).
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
  that lives for the process lifetime; a `Vector<T>` declaration without an
  initializer allocates a vector, and vectors grow by reallocating. Programs
  that build many strings or vectors will grow their heap.
* Checked failures exit nonzero with a runtime error on stderr: integer division
  by zero, failed dynamic casts, invalid dynamic operations, missing returns,
  invalid allocation sizes, out-of-memory, out-of-range vector reads, invalid
  vector indices, unopened file handles, failed file opens, and invalid `rnd`
  bounds. They never silently return garbage.
* Integer overflow wraps at the destination width; `INT64_MIN / -1` traps at the
  CPU level like other x86 `idiv` overflow.

## Compiler structure

| Path | Role |
|---|---|
| `src/lexer.*` | tokens, string/char literal decoding, comments, raw inline-assembly bodies |
| `src/parser.*` | recursive-descent parser, precedence climbing, AST, `Vector<T>` types, method calls, indexing, `inline__asm__` |
| `src/ast.h` | AST and function/program model |
| `src/sema.*` | scopes, type checking, import gating, imported library signatures, method resolution, implicit/explicit conversions, entry-point rules, inline-assembly gating |
| `src/codegen.*` | x86-64 System V assembly: stack frames, expression evaluation, calls, vector elements, data, exported library symbols, inline assembly |
| `src/library.*` | `.o` lookup, `.paper_exports` ELF metadata parsing, recursive dependency resolution |
| `src/cffi.*` | C type mapping, C function body validation support, generated C bridge/wrappers |
| `src/runtime.cpp` | MainLib, StdFileIO, Rnd_O and Vector runtime embedded as C++ source and compiled per build |
| `src/main.cpp` | CLI driver, temp directory, library compilation, C bridge compilation, assembler/link invocation |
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
* No structs, maps, classes, closures, exceptions, global variables, or operator
  overloading. `Vector<T>` is the only generic type. User code sharing is
  through compiled libraries, not modules or source imports.
* `wstring`/`strutf16` support literals, variables, printing and `==`/`!=`;
  string concatenation is `string` only.
* Pointers are opaque buffers: no dereference syntax, indexing, or arithmetic.
  `file.read` and `rnd` accept pointer buffers but cannot check their size.
* Vector elements are limited to scalar-sized values (1..16 bytes); there is no
  `Vector` literal and no removal/insertion API. A declaration without an
  initializer allocates a vector; vectors are never freed.
* File handles store the path; each `append`/`write`/`read` opens the file in
  the matching mode and closes it again. Files are plain stdio files.
* `file.read` reads at most 4095 bytes from the start of the file per call and
  requires a 4096-byte buffer.
* `rnd` requires a writable buffer of at least 64 bytes when a buffer is passed;
  pass `alloc(64)` (never a string literal) to receive the text form.
* `main` may take `(int argc)`, `(int argc, Vector<string> argv)` or
  `(int argc, string* argv)`. `argv[0]` is the executable path; the raw
  `string*` form is an opaque C `char**` with no indexing in Paper.
* Library objects are ELF relocatables built by this compiler (`paperlib 1`
  metadata). All non-`main` functions are exported; there is no private
  visibility, namespacing or versioning. Imported functions share the global
  function namespace and cannot clash with runtime or other imported functions.
* Custom library files must be named `<ImportName>.o` and are searched in
  `/lib/paper` (or `PAPER_LIBDIR`), the importing source's directory, the
  current directory and `PAPER_LIBPATH`. The default library output directory
  needs write permission; set `PAPER_LIBDIR` or use `-o <path>` otherwise.
* C interoperability is limited to executable compilation units. C functions
  and C imports/libs are rejected in `paper compile --library` mode for now.
  External C declarations require a header prototype; C functions are not
  exported to libraries. `dynamic`, `file`, `Vector<T>` and wide string types
  cannot cross the C boundary.
* Inline assembly is raw text with no operand constraints or clobber tracking.
  It can break the stack frame, calling convention, or generated file if used
  carelessly; the compiler cannot verify register or memory effects.
* `main` receives no other arguments.
* The compiler itself requires `g++`/`as` at runtime; emitted programs require
  libc and libstdc++.
* Integer overflow wraps at the destination width; `INT64_MIN / -1` traps at the
  CPU level like other x86 `idiv` overflow.
