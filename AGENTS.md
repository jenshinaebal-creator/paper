# Paper — compiled programming language (as implemented)

Your goal is to make a compiled programming language in C++ called **Paper**.
This file is the living specification: keep it in sync with the implementation.

## Status

Implemented in this repository:

* C++17 compiler in `src/` (`./paper` after `make`).
* Pipeline: lexer -> recursive-descent parser -> scoped type checker -> x86-64
  assembly (GNU `as`, Intel syntax, System V ABI) -> `g++` assemble/link.
* Runtime (MainLib, StdFileIO, Rnd_O, Vector) embedded as C++ source and
  compiled as an object into every executable; library objects leave runtime
  symbols undefined until a consumer links them.
* Entry points: explicit `function<void|int> main(...)`; no top-level
  executable statements. `main` can take `argc` and a `Vector<string>` or raw
  `string*` `argv`.
* Types: `int8 int16 int32 int64 int bool char float double string wstring
  strutf16 dynamic file`, `Vector<T>`, plus opaque `T*` buffer pointers.
* Control flow: `if`/`else`, `while`, `break`, `continue`, `return`, blocks.
* Expressions: arithmetic, comparisons, short-circuit logic, bitwise, shifts,
  compound assignment, explicit `TYPE: expr` casts, `Vector` indexing, method
  calls on file handles and vectors.
* MainLib: `print`, `input`, `getch`, `alloc`, `strlen`.
* StdFileIO: `file` handles, `file.open`, `handle.open`, `handle.append`,
  `handle.write`, `handle.read`.
* Rnd_O: `rnd(min, max, buffer)`.
* Vector: `Vector<T>` with `append`, `length`, and auto-growing indexing.
* Libraries: `paper compile file.paper --library` emits a relocatable `.o`
  with exported function symbols and embedded `.paper_exports` metadata;
  `<IMPORT>Name<IMPORT>` resolves `Name.o` and links it into the consumer.
* Inline assembly: `<IMPORT>assembly<IMPORT>` enables the
  `inline__asm__(raw text);` statement, emitted verbatim in the function body.
* C interoperability: `<C_IMPORT>header<C_IMPORT>`, `<C_LIB>name<C_LIB>`,
  embedded `__C__function<T> f(...) { raw C }` and body-less C declarations;
  a generated C bridge exposes Paper-ABI wrappers.
* End-to-end tests (`make test`), examples in `examples/`, docs in
  `README.md` and `docs.html`.
* Target: Linux x86-64; `g++`/GNU-as required at compile time.

## Syntax

* Statements end with `;`; a final `;` may be omitted at a line boundary,
  immediately before `}`, or at EOF (the reference examples use both forms).
  Statements sharing a line still need `;`. Function definitions may end with
  `};` or `}`.
* `//` line comments and `/* ... */` block comments.
* Imports: built-ins are `<IMPORT>MainLib<IMPORT>`,
  `<IMPORT>StdFileIO<IMPORT>`, `<IMPORT>Rnd_O<IMPORT>`,
  `<IMPORT>Vector<IMPORT>`, `<IMPORT>assembly<IMPORT>`. Any other
  `<IMPORT>Name<IMPORT>` resolves a compiled Paper library `Name.o` and imports
  its exported functions. An import makes its functions/types visible; using
  them without it is an error. Imports may appear anywhere at top level.
* Inline assembly syntax: `inline__asm__(mov eax, 1);` — raw text between
  balanced parentheses, emitted into the current function. Requires the
  lowercase `assembly` import; body may span lines and contain semicolons.
* C interoperability syntax: `<C_IMPORT>header<C_IMPORT>` and
  `<C_LIB>name<C_LIB>` top-level declarations; `__C__function<T> name(params)`
  is a raw C body or a `;`-terminated declaration. Paper calls the C function
  through a generated Paper-ABI wrapper.
* Method-call syntax: `handle.append(value)`, `values.append(value)`,
  `values.length()`. Index syntax: `values[index]` (read or assign).
* Entry point: only `main`; top-level statements are rejected.
  `function<void|int> main()` and parameter forms `main(int argc)`,
  `main(int argc, Vector<string> argv)` and `main(int argc, string* argv)` are
  supported. Libraries are compiled in library mode and must not define `main`.
  There are no global variables.
* Blocks create scopes; inner redeclaration of a name is allowed (shadowing),
  same-scope redeclaration is an error.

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

* Parameters are `TYPE: name`, comma separated.
* `function<void>` has no return value and uses `return;`.
* Return type must match `return` statements. `return TYPE: expr;` annotates and
  casts the whole returned expression; `TYPE` must equal the declared return
  type.
* Functions are globally visible: recursion and forward calls work.
* A non-void function that falls off its body hits a runtime missing-return trap
  (exit 1).
* ABI: Paper-to-Paper calls pass up to 6 machine words in `rdi rsi rdx rcx r8
  r9` and then on the stack. `dynamic` takes two words; `file` and `Vector<T>`
  handles take one. Float/double are passed as raw integer bits. Returns:
  scalar/`float` bits in `rax`, `dynamic` as tag in `rax` + payload in `rdx`.
  MainLib/file/vector runtime calls follow normal SysV. The user `main` is
  emitted as `paper_main`; a C-ABI `main` wrapper forwards `argc`/`argv` and
  builds `Vector<string>` via `paper_args_create` when the signature asks for
  it. Keep caller and callee in sync if you change this.

### Variables

```paper
int x = 5;
int: y = 6;
dynamic value = "text";
string buffer = alloc(4096);
file log = file.open("run.log");
Vector<int> numbers;
```

* `TYPE name = expr;` is canonical; `TYPE: name = expr;` is also accepted.
* Locals zero-initialize when no initializer is present.
* `dynamic` requires an initializer.
* A `Vector<T>` declaration creates an empty heap vector even without an
  initializer. Assigning a vector copies the handle (shared storage).
* `void` variables are rejected.

### Types

* `int64`, `int32`, `int16`, `int8`: signed two's complement.
* `int` is an alias for `int64`.
* `bool`: normalized 0/1; conditions of `if`/`while` and operands of `!`, `&&`,
  `||` must be `bool`.
* `char`: signed byte; literals accept `0..255`.
* `float` = IEEE binary32, `double` = IEEE binary64; float literals are
  `double`.
* `string`: NUL-terminated UTF-8 bytes (`char*`).
* `wstring`: NUL-terminated UTF-32 (`uint32_t*`).
* `strutf16`: NUL-terminated UTF-16 code units (`uint16_t*`); surrogate pairs
  supported by the runtime.
* `dynamic`: 16-byte tag+payload; see below.
* `T*`: opaque buffer pointer; no dereference/indexing/arithmetic. `string`
  converts implicitly to pointer parameter types for buffer APIs.
* `file`: opaque 8-byte handle to a file path; requires `StdFileIO`. Handles
  support `append`/`write`/`read` methods; a zero handle is not open and using
  it is a runtime error.
* `Vector<T>`: 8-byte handle to a heap vector; requires `Vector`. `T` may be any
  scalar type (integers, bool, char, floats, strings, `dynamic`, `file`,
  pointers, nested vectors). Element sizes are 1..16 bytes.
* `void` is a function return type only.

### Literals

* Integers: decimal, `0x` hex, `0b` binary, `_` separators.
* Floats: digits with `.` fraction and/or exponent.
* `"utf-8 string"`, `L"wide string"`, `u"utf16 string"`, `'c'`.
* Escapes: `\n \t \r \\ \' \" \0 \a \b \f \v \xNN \uXXXX`.
* `true`, `false`.

### Expressions / operators

Precedence (tightest first): call/parens/method calls/indexing; unary `! - + ~`
and casts `TYPE: unaryExpr`; `* / %`; `+ -`; `<< >>`; `< > <= >=`; `== !=`;
`&`; `^`; `|`; `&&`; `||`; assignment `= += -= *= /= %=` (right associative).

Semantics:

* Integer promotion: binary integer arithmetic promotes both operands to
  `int32` minimum, result width is the wider operand (up to `int64`).
* Mixed int/float: `double` if either is `double`; otherwise `float` if either
  is `float`.
* Assignment and explicit casts truncate to the target width (so `int8: 128`
  is `-128`).
* `/` truncates toward zero; `%` is integer remainder; division/modulo by zero
  is a runtime error (exit 1).
* `&&`/`||` short-circuit; bool only.
* `==`/`!=` on `string`/`wstring`/`strutf16` compare content. `+` concatenates
  `string + string` (allocates). No concatenation across string kinds.
* `dynamic` supports `==`, `!=`, ordering, `+ - * / %`, unary `-`, and
  truthiness without a cast; the runtime checks tags. Other conversions and
  operators require explicit casts.
* Pointer comparisons: `==`/`!=` only, identical pointer types.
* `Vector<T>` indexing: `values[i]` reads/writes one element; the index must be
  an integer. Reads out of range abort; writes out of range grow the vector and
  zero-fill the gap. `values.append(x)` appends (argument converts to `T`);
  `values.length()` returns `int64`. `Vector`/`file` values don't convert to
  `dynamic`.
* Method calls: `handle.append(x)`, `handle.write(x)`, `handle.read(buffer)`,
  `handle.open(name)` on `file`; `values.append(x)`, `values.length()` on
  `Vector<T>`. `file.open(name)` is a static constructor; `handle.open(name)`
  replaces the handle in place.
* Compound assignment computes in the promoted type and truncates back to the
  variable's type (e.g. `int8 x; x += 1;` wraps). Compound assignment to a
  `Vector` element is rejected.
* There is no `++`/`--`, ternary, `for`, `do`, `switch`, or overloading.

### Casts and conversions

Explicit syntax: `TYPE: expr`. It binds to the following unary expression;
parenthesize for larger expressions (`double: (a + b)`). `return TYPE: expr;`
casts the entire returned expression.

Implicit (assignment, arguments, initializers, returns):

* any non-pointer value -> `dynamic`; `dynamic -> bool` (truthiness) is also
  implicit (`file` and `Vector<T>` handles are rejected);
* integer widening, bool/char -> integer, integer -> float/double, `float ->
  double`;
* integer literals into narrower integer types when the value fits; float
  literals into `float`;
* `string` -> `T*` / `char*` / `string*` buffer conversions.

Explicit-only:

* narrowing integers, integer -> bool, float -> integer, `double -> float`;
* pointer <-> pointer, `string` <-> pointer, integer <-> pointer (including
  `void*: 0` for null), `dynamic` -> concrete;
* invalid: `string` -> numeric/bool, unrelated types.

Reading a `dynamic` requires a cast. Runtime checks are fail-closed: a tag
mismatch prints `paper runtime error: dynamic cast failed` and exits 1.

### Dynamic values

Tags: `1 bool`, `2 int`, `3 double`, `4 string`, `5 wstring`, `6 strutf16`,
`7 char`. Assigning packs tag+payload; `float` widens to `double`. Pointers are
rejected. `print` switches on the tag and prints a trailing newline.

Dynamic arithmetic and ordering are runtime-checked:

* `+ - * / %`, unary `-`: numeric; int-tag pairs give an int, any double gives a
  double; `+` with two strings concatenates; `%` is integer-only; integer
  division by zero is an error.
* `< > <= >=`: numbers compare numerically; matching string kinds compare
  lexicographically.
* `==`/`!=`: numeric tags compare as doubles; strings by content; differing
  non-numeric tags are unequal.
* Truthiness (`bool:`, `!`, `&&`, `||`, conditions): false for 0, 0.0 and empty
  strings; true otherwise.
* Incompatible tags abort with a runtime error (exit 1).

### Control flow

```paper
if (cond) { ... } else if (cond) { ... } else { ... };

while (cond) {
    ...
    if (done) { break; };
    if (skip) { continue; };
};
```

Conditions must be `bool`; use an explicit cast if the value is numeric, e.g.
`if (bool: number)`. `break`/`continue` only inside loops.

### MainLib (runtime object)

| Function | Signature | Semantics |
|---|---|---|
| `print` | `dynamic -> dynamic` | Prints value + newline (UTF-8 output for all string kinds), returns the value. |
| `input` | `void input(string* buffer)` | Reads a line, strips CR/LF. **Buffer must be ≥4096 bytes** (use `alloc(4096)`); longer lines leave the rest for the next read; EOF yields an empty string. |
| `getch` | `void getch(char* buffer)` | Reads one byte; raw mode on a TTY (terminal restored afterwards); EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed allocation of 1..67108864 bytes; aborts on bad size/OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length. |

`string` values convert implicitly to the pointer buffer parameters, e.g.:

```paper
string name = alloc(4096);
input(name);
print("hello, " + name);
```

### StdFileIO (file handles)

```paper
<IMPORT>StdFileIO<IMPORT>

file log = file.open("run.log");
log.write("fresh");
log.append(" more");
string buffer = alloc(4096);
int64 count = log.read(buffer);
```

| Function | Signature | Semantics |
|---|---|---|
| `file.open` | `file file.open(string name)` | Creates the file if missing and returns a path handle. Failed open = runtime error. |
| `open` | `file handle.open(string name)` | Replaces the handle in place (shorthand for `handle = file.open(name)`). |
| `append` | `file handle.append(dynamic text)` | Opens for append, writes the value in printable form (no newline), returns the handle. |
| `write` | `file handle.write(dynamic text)` | Truncates, writes the value in printable form (no newline), returns the handle. |
| `read` | `int64 handle.read(dynamic* buffer)` | Reads up to 4095 bytes from the file start, NUL-terminates, returns the byte count. **Buffer must be ≥4096 bytes.** |

* `file` is an 8-byte path handle; a zero handle is not open (runtime error).
* `append`/`write`/`read` are methods; `file.open` is the static constructor.
  `handle.open(name)` replaces a handle in place (shorthand for
  `handle = file.open(name)`). `file.open(...).write(...)` chains.
* Handles can be parameters/returns; assignment copies the handle (same path).
* Files and vectors cannot be converted to `dynamic`.

### Rnd_O (random numbers)

`dynamic rnd(dynamic min, dynamic max, dynamic* buffer)` returns a uniformly
random value. Integer-tagged bounds (bool/char/int) give an inclusive integer;
any `double` bound gives a double in `[min, max]`. `min > max` aborts. The result
is also written as NUL-terminated text into `buffer`, which must be writable and
≥64 bytes (`rnd` cannot validate it; pass `alloc(64)`, never a literal).

### Vector

```paper
<IMPORT>Vector<IMPORT>

Vector<int> values;
values[0] = 5;
values.append(10);
values[2] = 20;
print(values.length());  // 3
```

* `Vector<T> values;` creates an empty heap vector; `T` is any scalar-sized type
  (1..16 bytes), including nested `Vector<...>`.
* Reference handle: assignment and argument passing share storage. The header
  object is stable, so appending through a parameter updates the caller too.
* `values[index]` reads/writes an element; index must be an integer. Reads out
  of range abort; writes grow and zero-fill the gap.
* `append` converts its argument to `T`; `length()` returns `int64`.
* No GC: each declaration without an initializer allocates a vector; growth
  reallocates, capped by the 64 MiB allocation limit. Element access is
  bounds-checked by the runtime.

### Libraries (.o)

```sh
./paper compile code.paper --library           # /lib/paper/code.o
./paper compile code.paper --library -o Foo.o  # /lib/paper/Foo.o, imported as Foo
PAPER_LIBDIR=/tmp/libs ./paper compile code.paper --library
```

* Library mode: parse/sema as usual, but the entry-point check is replaced by a
  hard rejection of `main`; zero exported functions is allowed. Top-level code
  is still rejected. The five built-in names are reserved and always take
  precedence over `.o` lookup.
* All non-builtin user functions are exported. Codegen with
  `exportFunctions=true` emits `.globl paper_fn_<name>` for each; imported and
  runtime builtins are not re-emitted.
* Output basename minus `.o` is the library/import name and must be a Paper
  identifier. The driver appends `.o` if the path omits it. Default output is
  `/lib/paper/<input-basename>.o`; a bare `-o Name.o` also goes to the library
  directory, while an `-o` path with a directory component is an explicit
  override. `PAPER_LIBDIR` overrides the library directory for both output and
  search. The default directory may require write permission.
* `paper compile --library` writes only the assembly, appends the metadata
  section, and runs `<CXX> -c -o out.o library.s`. It does not compile or link
  the runtime; runtime/other-library symbols stay undefined until the consumer
  link.
* Metadata section `.paper_exports` is non-alloc PROGBITS. Text format:
  ```
  paperlib 1
  name <LibraryName>
  import <ImportedName>
  fn <name> <return-type> [<param-type>[,<param-type>...]]
  ```
  Type names are `types::nameOf` spellings (`int64`, `Vector<int64>`, `string*`,
  `dynamic`, ...); `types::parseTypeName` parses them back.
* `src/library.cpp` contains a bounds-checked ELF64 little-endian section
  reader (no external `nm`/`objcopy` dependency), metadata parser, and
  `LibraryResolver`. It searches `PAPER_LIBDIR` (default `/lib/paper`), the
  importing source/object directory, the current directory, then
  `PAPER_LIBPATH` (colon separated), recursively loads dependencies, rejects
  cycles and name mismatches, and records canonical object paths for the final
  link.
* Sema registers each direct import's exported functions in the function table
  as external builtins with `asmName = "paper_fn_<name>"`, their real parameter
  and return types, and import line/col. Duplicate names against runtime,
  imported or user functions are compile errors. Transitive dependency
  functions are linked but not made visible.
* The executable driver appends all resolved `.o` paths to the `g++` link
  command after the consumer assembly and runtime source.
* `paper check file --library` and `paper asm file --library` also use library
  mode; asm includes the metadata section.
* Tests: `tests/libs/` plus a special block in `tests/run.sh` covering direct
  imports, metadata for strings/doubles/dynamic/Vector, transitive dependencies,
  library check, `main` rejection and missing-library diagnostics. Tests set
  `PAPER_LIBDIR`/`PAPER_LIBPATH` to the temporary library directory so they do
  not write to `/lib/paper`.

### Inline assembly

```paper
<IMPORT>assembly<IMPORT>

function<void> eax() {
    inline__asm__(mov eax, 1);
};
```

* Lexer: after an identifier exactly `inline__asm__`, optional whitespace, and
  `(`, it scans raw text with parenthesis-depth tracking until the matching `)`
  and emits `Tok::InlineAsm` carrying the trimmed body. Newlines and semicolons
  inside the body are preserved; nested parentheses are allowed.
* Parser: `Tok::InlineAsm` is a statement (`InlineAsmStmt`); body is stored raw.
  Semicolon termination follows the normal statement rule.
* Sema: requires `hasAssembly_` from `<IMPORT>assembly<IMPORT>` (lowercase) and
  rejects an empty body. The name is reserved when followed by `(`.
* Codegen: `emitInlineAsm` splits body lines and emits each verbatim with the
  normal instruction indentation. No operand constraints, clobbers, relocation
  specs or register allocation are involved. The raw text runs in the current
  frame; rbp/rsp/stack alignment are the author's responsibility. Labels and
  directives are emitted as-is.
* Inline assembly is supported in library objects. The type conversion matrix
  and library metadata are unaffected.
* Tests: `tests/cases/inline_asm.paper` executes a raw `leave; ret` return path;
  errors cover missing import and empty body; examples in
  `examples/inline_asm.paper`.

### C interoperability

```paper
<C_IMPORT>stdio.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<void> hello() {
    printf("hello\n");
}

__C__function<double> sqrt(double: value);
```

* Lexer tags: `<C_IMPORT>...<C_IMPORT>` and `<C_LIB>...<C_LIB>` are scanned as
  single raw tokens (`Tok::CImport`, `Tok::CLib`); header/lib text is trimmed.
  The closing tag is the same string as the opening tag.
* `__C__function` sets `pendingCFunction_`. While pending, a declaration `;`
  clears it; a `{` triggers `lexCBody`, a brace/string/char/comment-aware raw
  scanner that emits `Tok::CBody` (outer braces excluded). The rest of the
  signature is normal Paper syntax (`TYPE: name`).
* AST: `FunctionInfo::isC`, `hasCBody`, `cBody`. Body-less declarations are
  external C symbols; bodies are compiled into the bridge.
* Sema validates C-compatible signature types (void/bool/char/int types,
  float/double, string, opaque pointers), rejects `dynamic`/`file`/`Vector`/
  wide strings, duplicate parameters, C `main`, and any C use in library mode.
  C functions are registered in the normal function table and are callable with
  Paper type checking. Their `asmName` is `paper_cwrap_<name>`; they are not
  resolved as Paper bodies.
* Codegen skips C function definitions. Call sites use the normal Paper ABI
  (including float/double bits and stack arguments) and call the generated
  wrapper.
* `src/cffi.cpp` generates one C bridge:
  * standard includes plus user `<C_IMPORT>` headers,
  * float/double bit-conversion helpers,
  * static prototypes plus raw bodies for embedded functions,
  * one `long long paper_cwrap_<name>(long long ...)` per C function (or
    `void` return) converting Paper ABI words to the declared C types and
    converting the C result back to Paper ABI bits.
  * External declarations call the existing C symbol; embedded bodies call the
    static C function. Pointers map to `void*`, strings to `char*`.
* Driver: if any C function exists, writes `paper_c_bridge.c`, compiles with
  `<CXX> -x c -std=gnu11 -O2 -c` and adds `-I`/`--c-flag` options, then links
  the bridge object. `<C_LIB>name<C_LIB>` becomes `-lname` (values starting `-`
  pass through); `--c-link` adds raw link flags. C signatures are still checked
  by `paper check`, but the bridge is only compiled by build/run.
* C interoperability is executable-only for now: library mode rejects C imports,
  libs and functions with a clear error. C functions are not exported in library
  metadata.
* Tests: `tests/cases/c_ffi.paper` covers embedded functions, external `puts`/
  `sqrt`/`malloc` declarations, float/double/string/pointer conversion, C_LIB,
  and brace/comment scanning; error tests cover unsupported C types, C main and
  C library mode.

## Compiler / repo map

* `src/lexer.*`: tokens, escapes, comments, UTF-8 handling in literals, raw
  `inline__asm__` body scanning, C import/lib tags, raw C function bodies.
* `src/parser.*`: recursive descent + precedence climbing; import tag syntax is
  lexed as two `<IMPORT>` tokens around a library name; `Vector<T>` types,
  method calls, indexing, inline assembly, C function definitions/declarations.
* `src/sema.*`: scopes, function table, entry-point rules, implicit/explicit
  conversion matrix, import gating, imported library signatures, method
  resolution, compound-assignment lowering, inline-assembly gating, C signature
  validation and library-mode C rejection.
* `src/codegen.*`: per-function stack frames, slot allocation, expression
  evaluation, calls/stack arguments/alignment, literals as rodata, dynamic
  packing/unpacking, vector element code, runtime calls, exported library
  symbols, raw inline assembly emission; C functions are wrappers called with
  the Paper ABI.
* `src/cffi.*`: C compatibility/type mapping, generated bridge source with
  C-ABI wrappers and raw embedded C bodies.
* `src/library.*`: `.o` search, ELF64 `.paper_exports` parsing, metadata type
  decoding, recursive dependency resolution and link-object list.
* `src/runtime.cpp`: embedded MainLib/StdFileIO/Rnd_O/Vector runtime source
  written and compiled per build.
* `src/main.cpp`: CLI (`build`, `run`, `compile --library`, `asm`, `check`),
  temp dirs, library object assembly, C bridge compilation, `--c-include`/
  `--c-flag`/`--c-link`, toolchain.
* `examples/`, `tests/` (cases + error cases; expected stdout/stderr/exit).
  `examples/README.md` indexes the examples and argv usage.
* `docs.html`: complete self-contained language reference (topics, subtopics,
  grammar, quick reference). Keep it in sync with this file and `README.md`.
* Build: `make`; test: `make test`; compiler flags: `-std=c++17 -O2 -Wall
  -Wextra -Wpedantic` (clean).

When changing the language: add/adjust lexer/parser/sema/codegen, add tests,
and update this file plus `README.md` and `docs.html`. Keep codegen and the ABI
description in sync, keep the `.paper_exports` metadata format/version and
library search/link behavior in sync, and keep failure paths fail-closed
(runtime errors exit nonzero; never silent garbage).

## Known limitations

* Linux x86-64 only; `getch` uses `termios`.
* No structs, maps, classes, closures, exceptions, global variables, or GC.
  `Vector<T>` is the only generic type. Cross-unit sharing is through compiled
  `.o` libraries, not source modules.
* Libraries export every non-`main` function; there is no private visibility,
  namespacing, symbol versioning or cyclic-dependency support. Metadata is
  `paperlib 1`; objects must be rebuilt when the format changes.
* Library output defaults to `/lib/paper` (or `PAPER_LIBDIR`); the basename must
  be a valid Paper identifier and match the `<IMPORT>` name. Objects are searched
  in `PAPER_LIBDIR` (default `/lib/paper`), the importing directory, cwd and
  `PAPER_LIBPATH`. `/lib/paper` may require elevated write permission.
* C interoperability is executable-only: C imports/libs/functions are rejected
  in `paper compile --library`. C declarations need a header prototype; C
  functions are not exported to Paper libraries, and `dynamic`/`file`/`Vector`/
  wide strings cannot cross the C boundary. `T*` maps to `void*`.
* Linux ELF64 relocatable objects only; the compiler's embedded metadata reader
  does not use `nm`/`objcopy`.
* Inline assembly is raw text with no operand constraints, clobber tracking or
  relocation specifications. It can break the stack frame, calling convention
  or generated file; labels/directives are emitted verbatim and the compiler
  cannot verify register or memory effects.
* Pointers are opaque buffers; file/vector handles don't convert to `dynamic`.
* `file.read` reads at most 4095 bytes from the file start per call and needs a
  4096-byte buffer; `rnd` writes text into a caller buffer (≥64 bytes) it cannot
  size-check. Never pass literals as these buffers.
* Vector elements are 1..16 bytes; no insert/remove/clear API, no vector
  literals. A declaration without an initializer allocates; vectors are never
  freed without GC.
* `main` accepts `argc` and either a `Vector<string>` or raw `string*` `argv`;
  the raw form cannot be indexed in Paper.
* Driver requires `g++`/GNU as; set `PAPER_CXX` to override the C++ driver.
* `INT64_MIN / -1` traps via `idiv` overflow; integer overflow wraps at the
  stored width (documented C-like behavior).
