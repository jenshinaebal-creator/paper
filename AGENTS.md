# Paper — compiled programming language (as implemented)

Your goal is to make a compiled programming language called **Paper**. The
compiler and runtime are written in Paper itself; generated programs are native
x86-64 Linux executables.

This file is the living specification: keep it in sync with the implementation.

## Status

Implemented in this repository:

* Compiler written in Paper in `src/`; `./paper` after `make`. The
  modules cover driver, lexer, parser, sema, x86-64 codegen, ELF metadata and
  the C bridge, and are concatenated into `.build/compiler.paper` by
  `src/build.sh`.
* Bootstrap: `make` rebuilds `./paper` with the existing compiler, a local
  `src/bootstrap/paper` seed, or a `paper` on `PATH`. On a clean checkout with
  none of those it runs `src/fetch-bootstrap.sh`, which downloads the
  checksummed seed from the `bootstrap-2.0.1` GitHub release. The seed is
  gitignored; offline builds can supply it manually.
* Runtime (MainLib, StdFileIO, Rnd_O, Sys, Vector) written in Paper plus raw
  Linux x86-64 syscalls. `src/build.sh` builds and merges the four runtime
  objects into `paper_runtime.o` next to the compiler; it is the default runtime
  linked into new programs. Library objects leave runtime symbols undefined
  until a consumer links them.
* Differential harness `tests/differential.sh` compares `paper asm` output
  (assembly and metadata) byte-for-byte and compares stdout, stderr and exit
  status of every case, error case, library and consumer between the bootstrap
  seed and current stages.
* Pipeline: lexer -> recursive-descent parser -> scoped type checker -> x86-64
  assembly (GNU `as`, Intel syntax, System V ABI) -> `g++` assemble/link.
* Optimizer: enabled by default in codegen. It folds integer literal
  arithmetic and comparisons (including constant division/modulo), removes
  redundant source-location file stores, reuses the left operand in a register
  when the right operand cannot call, strength-reduces division/modulo by a
  positive power of two, and inlines Vector length/index loads, index writes,
  appends and for-in iteration with bounds checks that fall back to the runtime
  helper on the slow path. There is no separate `-O` flag; correctness is
  covered by `tests/cases/optimizer.paper` plus the full suite.
* Entry points: explicit `function<void|int> main(...)`; no top-level
  executable statements. `main` can take `argc` and a `Vector<string>` or raw
  `string*` `argv`.
* Types: `int8 int16 int32 int64 int bool char float double string wstring
  strutf16 dynamic file bytes`, `Vector<T>`, `Map<K,V>`, plus opaque `T*` buffer
  pointers. `bytes` is a growable binary-safe heap buffer with an explicit
  length.
* Control flow: `if`/`else`, `while`, classic `for (init; cond; step)`,
  `for (TYPE name in expr)`, `break`, `continue`, `return`, blocks.
* Runtime failures print `paper runtime error: ...` on stderr, append the
  executing statement's source location as `(path:line)`, and exit 1. Library
  code reports the library's own source path; inline assembly statements do not
  update the recorded location. `tests/cases/runtime_location.paper` checks the
  `(path:line)` suffix and `tests/cases/dynamic_location.paper` covers the
  dynamic-cast failure path.
* Top-level compile-time constants: `const int64 NAME = 1;` (also `int32`,
  `bool`, `char`, `double`, `string`), evaluated by sema and inlined at use.
* Expressions: arithmetic, comparisons, short-circuit logic, bitwise, shifts,
  compound assignment, explicit `TYPE: expr` casts, `Vector` and string
  indexing, `Map` indexing and literals, method calls on file/bytes handles,
  vectors and maps, map bracket sugar for structs that define `at`/`set`, and
  function references (a bare zero-parameter `function<void>` name is a `void*`
  code pointer).
* MainLib: `print`, `eprint`, `input`, `read_line`, `getch`, `alloc`, `strlen`,
  `str`, `string_find`, `string_contains`, `string_starts_with`,
  `string_ends_with`, `string_slice`, `string_trim`, `string_split`,
  `string_join`, `string_replace`, `panic`,
  `parse_int`, `parse_float`, `bytes_alloc`, `bytes_from_string` and the bytes
  methods. `string_split` requires `<IMPORT>Vector<IMPORT>`.
* StdFileIO: `file` handles, `file.open`, `file.size`, `handle.open`,
  `handle.append`, `handle.write`, `handle.read`, `handle.read_at`,
  `handle.read_all`/`file.read_all`, `handle.write_bytes`,
  `handle.append_bytes`.
* Rnd_O: `rnd(min, max, buffer)`.
* Sys: `sys.run`, `sys.run_capture`, `sys.env`, `sys.sleep`, `sys.exit`,
  `sys.time`.
* Vector: `Vector<T>` with `append`, `insert`, `remove`, `pop`, `clear`,
  `reverse`, `length`, and auto-growing indexing; `T` may be any scalar-sized
  type including structs/classes (handles).
* Maps: `Map<K,V>` with literal syntax `{"k": 1}`, `m[key]` reads/writes,
  `find`, `get`, `has`, `length`, `set`; keys are bool/char/integer/float/
  double/string/dynamic, values any scalar-sized type.
* Namespaces: `namespace Name { ... }` groups functions, constants, structs and
  classes; external references are qualified (`Name.fn(...)`, `Name.CONST`,
  `Name.Type`), symbols are mangled, and libraries export qualified names.
* Libraries: `paper compile file.paper --library` emits a relocatable `.o`
  with exported function symbols and embedded `.paper_exports` metadata;
  `<IMPORT>Name<IMPORT>` resolves `Name.o` and links it into the consumer.
  Metadata version 2 also exports compile-time constants.
* Bundled libraries: `math/` holds the pure-Paper `math` library;
  `PaperWindow/` holds the X11 window library; `StringMath/` holds the
  byte-oriented `StringMath` class library; `Threads/` holds the pthread-backed
  `Threads.Thread` library; `sockets/` holds the raw-syscall Linux socket
  library `sockets` plus its `http` companion; `./install.sh` installs
  `/bin/paper` and compiles every bundled library into `/lib/paper`.
* Benchmarks: `benchmarks/` compares PaperDB (columnar analytical database)
  implemented in C++ (`-O3 -std=c++17`) and in Paper. `benchmarks/run.sh`
  builds both, generates CSV data, verifies checksums and prints per-workload
  speedups; `benchmarks/SPEC.md` is the contract. Paper hot scans use AVX2
  `inline__asm__` kernels with CPUID + scalar fallback. It is a benchmark
  harness, not part of the installed language.
* Runtime: `runtime/` contains `MainLib.paper`, `StdFileIO.paper`,
  `Rnd_O.paper`, `Vector.paper` and `Maps.paper` implementing the runtime
  symbols using only Paper and `inline__asm__` raw Linux x86-64 syscalls (`read`,
  `write`, `open`, `close`, `lseek`, `fstat`, `mmap`, `exit`, `execve`, `fork`,
  `pipe`, `wait4`, `ioctl`) with no `<C_IMPORT>`. Each module wraps its helpers
  in an internal namespace (`MainLib`, `StdFileIO`, `Rnd_O`, `VectorRuntime`,
  `MapRuntime`) while `--runtime-symbols` keeps the exported
  `paper_<function>` names, so the import surfaces stay unchanged. `src/build.sh`
  compiles them with `--runtime-symbols`, merges them with `ld -r`, and writes
  `paper_runtime.o` next to the compiler. The driver links that object into new
  programs by default; `--runtime <object>` and `PAPER_RUNTIME` select another
  object.
* Structs and classes: `struct Name { ... }` / `class Name { ... }` with
  `public`/`private` fields and methods, `this`, field defaults, `.` member
  access and heap-handle semantics. Struct-typed fields are handles, so
  self-referential and cyclic layouts are allowed; a cyclic field defaults to 0.
* Map bracket sugar: a struct/class that defines `function<T> at(string key)`
  and `function<void> set(string key, T value)` supports `m["k"]` and
  `m["k"] = v`; `m[k] += x` stages the key once.
* Inline assembly: `<IMPORT>assembly<IMPORT>` enables the
  `inline__asm__(raw text);` statement, emitted verbatim in the function body.
* C interoperability: `<C_IMPORT>header<C_IMPORT>`, `<C_LIB>name<C_LIB>`,
  embedded `__C__function<T> f(...) { raw C }` and body-less C declarations;
  a generated C bridge exposes Paper-ABI wrappers. The bridge is merged into
  library objects too, so a `.o` can call C and carry its own `-l` metadata.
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
  `<IMPORT>Sys<IMPORT>`, `<IMPORT>Vector<IMPORT>`, `<IMPORT>Maps<IMPORT>`,
  `<IMPORT>assembly<IMPORT>`.
  Any other `<IMPORT>Name<IMPORT>` resolves a compiled Paper library `Name.o`
  and imports its exported functions. `<IMPORT>Name.Space<IMPORT>` imports only
  the `Space` namespace subtree; a filter matching nothing is an error. An
  import makes its functions/types visible; using them without it is an error.
  Imports may appear anywhere at top level or inside a namespace block (still
  file-scoped).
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
  There are no global variables; top-level `const` declarations are
  compile-time values, not storage.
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
* Functions are globally visible: recursion and forward calls work. A function
  declared inside `namespace Name` is visible outside only as `Name.fn(...)`;
  inside that namespace the bare name also resolves to it.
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

### Compile-time constants

```paper
const int64 MAX_TOKENS = 4096;
const int32 OPCODE_ADD = 0x10;
const bool DEBUG = false;
const char SEPARATOR = ',';
const double SCALE = 0.5;
const string PREFIX = "paper:";
const int64 DOUBLE_MAX = MAX_TOKENS * 2;

function<int> main() {
    print(DOUBLE_MAX);   // inlined as 8192; no global storage
    return 0;
};
```

* `const TYPE NAME = <constant expression>;` is a top-level declaration and
  may appear before or between functions. Types: integers, `bool`, `char`,
  `double`, `string`.
* Initializers must be literals or constant expressions: unary `- + ! ~`,
  arithmetic/bitwise/comparison/logical operators, string `+`, explicit casts,
  and earlier constants in declaration order. No calls, methods or indexing.
* Constants have no storage. Sema records the value and emits a typed literal at
  each use, so they cost nothing at runtime.
* Duplicate constant names, collisions with functions, non-constant
  initializers, out-of-range values and assignment to a constant are compile
  errors. A local variable may shadow a constant.
* Libraries export constants in `paperlib 2` metadata as `const <name>
  <type> <value>` lines (decimal for integer/bool/char, `0x` + 16 hex digits
  for double, hex bytes for string, `-` for the empty string). Consumers inline
  imported constants just like local ones.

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
  support `append`, `write`, `read`, `size`, `read_at`, `read_all`,
  `write_bytes` and `append_bytes` methods; a zero handle is not open and using
  it is a runtime error.
* `bytes`: opaque 8-byte handle to a growable, binary-safe heap buffer with an
  explicit byte length; requires `MainLib`. Bytes preserve embedded NULs, reads
  are bounds-checked, writes grow and zero-fill the gap. `b[i]` reads/writes
  one `char`; methods are `length`, `append_char`, `append_string`,
  `append_bytes`, `append_int(value, base)`, `to_string`, `equals(string)`.
  `bytes` values do not convert to `dynamic`.
* `Vector<T>`: 8-byte handle to a heap vector; requires `Vector`. `T` may be any
  scalar type (integers, bool, char, floats, strings, `dynamic`, `file`,
  pointers, bytes, nested vectors, and struct/class handles). Element sizes are
  1..16 bytes.
* `Map<K,V>`: 8-byte handle to a heap hash map; requires `Maps`. `K` is a
  bool/char/integer/float/double/string/`dynamic` key (1..16 bytes); `V` is any
  scalar-sized type (1..16 bytes), including struct/class handles and nested
  maps. Maps are reference handles and never convert to `dynamic`.
* `Name` where `Name` is a declared `struct` or `class`: an 8-byte **handle** to
  a heap object, exactly like `Vector` and `file`. `Name*` is the same address.
* `void` is a function return type only.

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
```

* `struct Name { ... }` and `class Name { ... }` declare a named object type. The
  optional `=` before `{` is accepted (`struct Mouse = {`). Members are separated
  by newlines and/or `;`; a trailing `;` after `}` is optional.
* Member forms: `TYPE name;`, `TYPE name = <constant>;`, and
  `function<TYPE> name(params) { body }`.
* Visibility: `public` / `private` prefixes a member and applies to the members
  that follow. A `struct` defaults to public, a `class` to private. `public:`
  and `private:` with a colon are also accepted.
* Private members are reachable only from a method of the same type. `B.x` from
  outside, or a call to a private method, is a compile error.
* Layout: fields occupy 8-byte slots in declaration order; `dynamic` takes 16
  bytes. Object size is the sum. `Type::structSize` holds it after sema layout.
* A struct/class type is interned by name: every reference shares one `Type`
  object, so the size computed during layout is visible everywhere.
* Handle semantics: a value of a struct/class type **is** the address of its
  object. Assignment, argument passing and returns copy the 8-byte handle, so
  two names refer to one object — the same rule `Vector` and `file` already
  follow. `Name` converts implicitly to a `Name*` parameter (the bits are
  already the address).
* Declaring a local without an initializer allocates `structSize` zeroed bytes
  and then evaluates each field's declared default in declaration order. Nested
  struct fields are allocated recursively unless the field name already appears
  in the allocation chain (self/cyclic fields stay 0). Vector and bytes fields
  with no initializer start as empty non-null handles.
* Field access uses `.`; `value.field` and `handle.field` (where `handle` is
  `Type*`) both load through the object address. `expr.field` is a valid
  assignment target, including compound assignment (`m.x += 1`).
* Self-referential and cyclic fields are values of the handle type, so
  `struct Node { int value; Node next; }` is legal; a field that would recurse
  forever defaults to 0. `p.next.x` and `p.next = q` work, and
  `Struct`/`Struct*` conversions remain bit-identical.
* Map bracket sugar: when a struct/class defines `function<T> at(string key)`
  and `function<void> set(string key, T value)`, `m["k"]` lowers to
  `m.at("k")` and `m["k"] = v` to `m.set("k", v)`. `m[k] += x` resolves both
  methods, stages the key and the `at` result once, then calls `set` with the
  computed value. The key parameter must be `string`; `at` and `set` must use
  the same key type. Other index receivers stay Vector/bytes only.
* `this` is an ordinary hidden first parameter of type `Type*`. Callers pass the
  receiver as argument 1, so register allocation, stack arguments and metadata
  need no special cases. Inside a method, `this.field` and a bare `field` both
  work, and a bare call to a sibling method means `this.method(...)`.
* Methods are not in the global function table: two types may both define `draw`
  or `hidden`. Their asm name is `paper_m_<Type>_<name>`.
* Defaults are ordinary constant expressions checked once, before function
  bodies, in a scope with no locals.
* Export: a library emits struct/class layout and method metadata (below), and
  a consumer installs it before checking its own bodies. Imported structs can be
  declared, read, written, passed to `T*` and used to call methods. A library
  struct that collides with a consumer declaration is an error. Field defaults
  and private-method visibility are not exported: an imported declaration starts
  zeroed and every imported method is callable.
* Limits: no constructors with parameters, no inheritance, no static methods,
  no struct literals, and structs/classes cannot appear in `dynamic` or C
  signatures. They can be `Vector<T>` elements. Self-referential and cyclic
  fields are allowed because a struct field is a handle.
* Tests: `tests/cases/structs.paper`, `tests/cases/classes.paper`,
  `tests/cases/recursive_struct.paper`, `tests/cases/map.paper` and
  `tests/cases/vector_struct.paper`; errors cover private field, private
  method, unknown field, unknown type and a non-map index target.
  `tests/libs/structlib.paper` + `tests/libs/struct_consumer.paper` cover the
  exported layout/method path through a real `.o`; `tests/libs/featurelib.paper`
  adds constants, `Vector<Struct>` and bytes signatures.

### Namespaces

```paper
namespace math {
    const int64 SCALE = 2;

    function<int> twice(int: value) {
        return value * SCALE;          // sibling constant, bare
    };

    struct pair {
        int a;
        int b;
        function<int> sum() {
            return a + b;
        }
    }
}

function<int> main() {
    print(math.twice(5));              // 10
    print(math.SCALE);                 // 2
    math.pair p;
    p.a = 1;
    p.b = 2;
    print(p.sum());                    // 3
    return 0;
};
```

* `namespace Name { ... }` is a top-level declaration and may be repeated;
  blocks with the same name merge. It may contain imports (Paper, C header and
  C library tags; imports are file-scoped regardless of placement), functions,
  `const` declarations, structs/classes, C functions and nested namespaces.
  Namespace names cannot be builtin type names and `sys` is reserved.
* Nested namespaces produce qualified names of any depth (`A.B.fn`,
  `A.B.CONST`, `A.B.Type`). Inside a namespace, bare names resolve through the
  current namespace and its ancestors before globals; local variables still
  shadow namespaces.
* `private` and `public` prefix the next namespace declaration
  (`private function`, `private const`, `private struct`, `private class`, or a
  nested `private namespace` whose members inherit the modifier).
  Private members are reachable only from that namespace or its descendants and
  are omitted from library metadata. A public function/method/field signature
  may not reference a private type. Methods of private structs/classes are not
  exported.
* Selective imports: `<IMPORT>lib.Name<IMPORT>` installs only declarations under
  namespace `Name` (functions, constants, types and their methods). A filter
  that matches nothing is a compile error; built-in imports cannot be filtered.
  Full `<IMPORT>lib<IMPORT>` installs the whole library.
* Every declaration is keyed by its qualified name (`Name.fn`, `Name.CONST`,
  `Name.Type`). Outside the namespace, call `Name.fn(...)`, read
  `Name.CONST`, and spell types as `Name.Type` — including `Vector<Name.Type>`,
  `Map<string,Name.Type>`, `Name.Type*` and local declarations
  (`Name.Type value;`).
* Symbols: normal builds mangle dots to underscores —
  `paper_fn_<Name>_<fn>`; runtime-symbol builds keep `paper_<fn>`. Methods use
  `paper_m_<Owner>_<method>` with the qualified owner mangled the same way.
  Namespaced C functions keep their plain C symbol and receive a qualified
  `paper_cwrap_<Name>_<fn>` wrapper; embedded C bodies are global C names and
  must be defined once.
* A namespaced `main` and duplicate qualified functions/constants are compile
  errors.
* Libraries export qualified public names in `fn`/`const`/`struct`/`method`
  metadata and consumers call them with the same dot syntax. Methods appear only
  as `method` records, not as global `fn` entries.
* Tests: `tests/cases/namespaces.paper`, `namespaces_nested.paper`,
  `namespace_private.paper`, `namespace_imports.paper` and
  `namespace_cfunc.paper`; errors cover namespaced `main`, duplicate qualified
  functions, unknown qualified types, private access and builtin filters.
  `tests/libs/nslib.paper` + `ns_consumer.paper` cover functions, constants,
  struct methods across a `.o`; `twolib.paper` covers selective imports and
  `privateleak.paper` covers private-type export rejection.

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
  `string + string` (allocates). A `string` operand joined with any printable
  scalar (`bool`, `char`, integers, floats, `double`, `dynamic`) formats that
  value through `str(...)` first, so `"n=" + count` is legal. Wide string kinds
  never concatenate with `string`; convert explicitly with `str(value)`.
* `dynamic` supports `==`, `!=`, ordering, `+ - * / %`, unary `-`, and
  truthiness without a cast; the runtime checks tags. Other conversions and
  operators require explicit casts.
* Pointer comparisons: `==`/`!=` only, identical pointer types.
* `Vector<T>` indexing: `values[i]` reads/writes one element; the index must be
  an integer. Reads out of range abort; writes out of range grow the vector and
  zero-fill the gap. `values.append(x)` appends (argument converts to `T`);
  `values.length()` returns `int64`. `Vector`/`file`/`bytes` values don't
  convert to `dynamic`.
* `bytes` indexing: `b[i]` reads/writes one `char`; reads out of range abort;
  writes out of range grow the buffer and zero-fill the gap. Bytes methods are
  `length`, `append_char`, `append_string`, `append_bytes`, `append_int`,
  `to_string`, `equals`.
* `string` indexing: `text[i]` reads one `char` (a signed byte) from a
  NUL-terminated string; `i` must be an integer and `< strlen(text)`. Reads out
  of range abort with `string: index out of range`. Strings are read-only:
  assigning to `text[i]` is a compile error.
* `for (init; cond; step)` is the classic loop: `init` is a declaration
  (`int i = 0`) or an assignment expression, `cond` must be `bool`, and `step`
  is an expression statement (for example `i += 1`). An empty init or step is
  accepted (`for (; cond; step)`, `for (init; cond; )`); `continue` runs `step`.
* `for (TYPE name in values)` iterates a `Vector<T>` (elements in order) or a
  `Map<K,V>` (keys in insertion order). `TYPE` must be exactly `T` (vector
  element) or `K` (map key); loop mutations, `break` and `continue` behave like
  `while`. An empty vector or map runs the body zero times. The iterable
  expression is evaluated once.
* Map bracket sugar: `m["k"]` is `m.at("k")` and `m["k"] = v` is
  `m.set("k", v)` when `m` is a struct/class with those methods. Compound
  assignment stages the key and the `at` result once.
* Method calls: `handle.append(x)`, `handle.write(x)`, `handle.read(buffer)`,
  `handle.open(name)`, `handle.size()` on `file`; `data.length()`,
  `data.append_char(c)`, `data.append_string(s)`, `data.append_bytes(b)`,
  `data.append_int(v, base)`, `data.to_string()`, `data.equals(s)` on `bytes`;
  `values.append(x)`, `values.length()` on `Vector<T>`. `file.open(name)` is a
  static constructor; `handle.open(name)` replaces the handle in place.
  `file.size(handle)` is also accepted as a static-style call.
* Compound assignment computes in the promoted type and truncates back to the
  variable's type (e.g. `int8 x; x += 1;` wraps). Compound assignment to a
  `Vector` or `bytes` element is rejected (struct map sugar is the exception).
* There is no `++`/`--`, ternary, `do`, `switch`, or overloading.
* Functions are not first-class values in general: only `function<void>()` and
  `function<void>(void*)` names may be used bare, and they become `void*` code
  pointers (useful for thread entry points and C callbacks). Other signatures
  cannot be used as values. Explicit casts between a struct/class handle and a
  pointer (`void*: value`, `Type*: pointer`) preserve the address.

### Casts and conversions

Explicit syntax: `TYPE: expr`. It binds to the following unary expression;
parenthesize for larger expressions (`double: (a + b)`). `return TYPE: expr;`
casts the entire returned expression.

Implicit (assignment, arguments, initializers, returns):

* any non-pointer value -> `dynamic`; `dynamic -> bool` (truthiness) is also
  implicit (`file`, `bytes` and `Vector<T>` handles are rejected);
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
mismatch prints `paper runtime error: dynamic cast failed` and exits 1. Runtime
diagnostics append the source location of the executing statement as
`(path:line)`; library code reports the library's own source path. Inline
assembly statements do not update the recorded location.

### Dynamic values

Tags: `1 bool`, `2 int`, `3 double`, `4 string`, `5 wstring`, `6 strutf16`,
`7 char`. Assigning packs tag+payload; `float` widens to `double`. Pointers are
rejected. `print` switches on the tag and prints a trailing newline.

Dynamic arithmetic and ordering are runtime-checked:

* `+ - * / %`, unary `-`: numeric; int-tag pairs give an int, any double gives a
  double; `+` with two strings concatenates (with a static `string` operand the
  other value formats through `str`); `%` is integer-only; integer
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

for (int i = 0; i < count; i += 1) { ... };  // classic three-clause loop
for (int value in numbers) { ... };          // Vector<int>
for (string key in counts) { ... };          // Map<string,...> keys
```

Conditions must be `bool`; use an explicit cast if the value is numeric, e.g.
`if (bool: number)`. `break`/`continue` only inside loops. The classic `for`
runs `init` once, checks `cond` before every iteration and runs `step` after
each body; `continue` jumps to `step`. A declaration in `init` is scoped to the
loop. The for-in loop variable is declared by the loop, scoped to the body, and
shadowing works like any local.

### MainLib (runtime object)

| Function | Signature | Semantics |
|---|---|---|
| `print` | `dynamic -> dynamic` | Prints value + newline (UTF-8 output for all string kinds), returns the value. |
| `eprint` | `dynamic -> dynamic` | Writes value + newline to **stderr** and returns the value; diagnostics never pollute stdout. |
| `input` | `void input(string* buffer)` | Reads a line, strips CR/LF. **Buffer must be ≥4096 bytes** (use `alloc(4096)`); longer lines leave the rest for the next read; EOF yields an empty string. |
| `read_line` | `string read_line()` | Reads one unbounded line from stdin into a fresh string, strips trailing CR/LF, returns `""` at EOF. No caller buffer. |
| `getch` | `void getch(char* buffer)` | Reads one byte; raw mode on a TTY (terminal restored afterwards); EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed allocation of 1..67108864 bytes; aborts on bad size/OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length. |
| `str` | `string str(dynamic value)` | Printable text of any value: `true`/`false`, decimal integers, `%g` doubles, the bytes of a string, one `char`, and UTF-8 conversion of `wstring`/`strutf16` values. The same rendering backs implicit `string + value` formatting. |
| `string_find` | `int64 string_find(string text, string needle)` | Byte index of the first occurrence of `needle`, `-1` when absent. Empty needle returns 0. |
| `string_contains` | `bool string_contains(string text, string needle)` | True when `needle` occurs in `text` (empty needle is true). |
| `string_starts_with` | `bool string_starts_with(string text, string prefix)` | Byte-prefix test; empty prefix is true. |
| `string_ends_with` | `bool string_ends_with(string text, string suffix)` | Byte-suffix test; empty suffix is true. |
| `string_slice` | `string string_slice(string text, int64 start, int64 end)` | Byte range `[start, end)` with both ends clamped to `[0, strlen]`; empty when `end <= start`. May split UTF-8 sequences. |
| `string_trim` | `string string_trim(string text)` | Strips leading/trailing ASCII whitespace (space, `\t`, `\n`, `\r`, `\v`, `\f`). |
| `string_split` | `Vector<string> string_split(string text, string separator)` | Splits on every non-overlapping separator; empty pieces are kept. Empty separator yields one piece (the whole text). Requires `<IMPORT>Vector<IMPORT>`. |
| `string_join` | `string string_join(Vector<string> parts, string separator)` | Joins all elements with `separator`; empty vector gives `""`. Requires `<IMPORT>Vector<IMPORT>`. |
| `string_replace` | `string string_replace(string text, string from, string to)` | Replaces every non-overlapping `from` with `to`; an empty `from` returns a copy. |
| `panic` | `void panic(string message)` | Prints `paper runtime error: <message>` with the current source location and exits 1. |
| `parse_int` | `int64 parse_int(string text, int64 base)` | Parses an optional sign, `_` separators, decimal digits, `0x` hex and `0b` binary. `base` is 0 (auto) or 2..36; prefixes must match an explicit base. Malformed input or overflow prints `paper runtime error: parse_int: ...` and exits 1. |
| `parse_float` | `double parse_float(string text)` | Parses digits, fraction and exponent with `strtod`; `_` separators are ignored. Malformed/out-of-range input prints `paper runtime error: parse_float: ...` and exits 1. |
| `bytes_alloc` | `bytes bytes_alloc(int64 n)` | Allocates `n` zeroed bytes (0..67108864). |
| `bytes_from_string` | `bytes bytes_from_string(string s)` | Copies the string bytes into a new buffer (embedded NULs cannot appear in a Paper string literal). |

`string` values convert implicitly to the pointer buffer parameters, e.g.:

```paper
string name = alloc(4096);
input(name);
print("hello, " + name);
```

* Tests: `tests/cases/read_line.paper`, `tests/cases/string_builtins.paper`,
  `tests/cases/string_index.paper` (plus the out-of-range runtime failure),
  `tests/cases/string_split.paper`, `tests/cases/string_join.paper`,
  `tests/cases/string_replace.paper` and `tests/cases/panic.paper` cover the
  builtins; `tests/errors/string_split_no_vector.paper` covers the missing
  `Vector` import.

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
| `size` | `int64 handle.size()` / `int64 file.size(file handle)` | Current file size in bytes. |
| `read_at` | `bytes handle.read_at(int64 offset, int64 length)` | Binary-safe window read: seeks to `offset` and returns exactly the bytes read (empty past EOF). Embedded NULs are preserved. Offset must be ≥0; length 0..67108864. |
| `read_all` | `bytes handle.read_all()` / `bytes file.read_all(file handle)` | Reads the whole file in one binary-safe call (empty file → empty bytes). Files larger than 67108864 bytes are a runtime error. |
| `write_bytes` | `file handle.write_bytes(bytes data)` | Truncates the file, writes the raw bytes, returns the handle. |
| `append_bytes` | `file handle.append_bytes(bytes data)` | Appends the raw bytes, returns the handle. |

* `file` is an 8-byte path handle; a zero handle is not open (runtime error).
* `append`, `write`, `read`, `size`, `read_at`, `read_all`, `write_bytes` and
  `append_bytes` are methods; `file.open` is the static constructor.
  `file.size(handle)` is also accepted as a static-style call.
  `handle.open(name)` replaces a handle in place (shorthand for
  `handle = file.open(name)`). `file.open(...).write(...)` chains.
* Handles can be parameters/returns; assignment copies the handle (same path).
* Files, bytes and vectors cannot be converted to `dynamic`.
* Random access uses `fseek`/`fread`/`fwrite` on the path stored in the handle;
  `read`, `write` and `append` keep their original text semantics.
* Tests: `tests/cases/file_read_all.paper` covers binary-safe whole-file reads,
  embedded NULs and the `file.read_all(handle)` static form.

### Sys (process and environment)

`<IMPORT>Sys<IMPORT>` exposes six process helpers:

| Function | Signature | Semantics |
|---|---|---|
| `sys.run` | `int64 sys.run(string command)` | Runs the command through `/bin/sh`, returns the shell exit code (`128 + signal` when signaled, `-1` if the shell could not start). |
| `sys.run_capture` | `int64 sys.run_capture(string command, bytes output)` | Runs the command with combined stdout+stderr captured into `output` (replacing its contents), returns the exit code. |
| `sys.env` | `string sys.env(string name)` | Returns the environment value, or `""` when unset. |
| `sys.sleep` | `void sys.sleep(int64 milliseconds)` | Sleeps for at least `milliseconds` (nanosleep); negative values are a runtime error. |
| `sys.exit` | `void sys.exit(int64 code)` | Exits the process immediately with `code & 0xFF` as the status. |
| `sys.time` | `int64 sys.time()` | Seconds since the Unix epoch (realtime clock). |
| `sys.millis` | `int64 sys.millis()` | Monotonic milliseconds (CLOCK_MONOTONIC), for profiling and benchmarks. |
| `sys.nanos` | `int64 sys.nanos()` | Monotonic nanoseconds (CLOCK_MONOTONIC); wraps after ~292 years. |

These are the primitives a Paper-hosted compiler uses for `as`, `g++`, `ld -r`
and `PAPER_LIBDIR`/`PAPER_LIBPATH`.

### Bytes

```paper
<IMPORT>MainLib<IMPORT>

bytes data = bytes_from_string("bin");
data.append_char('\0');
data.append_string("tail");
data[0] = 'B';
print(data.length());       // 8
print(data[0]);             // 'B'
print(int: data[1]);        // 'i'
bytes copy = bytes_alloc(4);
copy.append_bytes(data);
print(copy.equals("Bin"));  // false (embedded NUL is part of the bytes)
```

* `bytes` is an 8-byte handle to a growable, binary-safe buffer with an
  explicit length. Embedded NULs are data, not terminators.
* `b[i]` reads/writes one `char`. Reads past the end abort with
  `paper runtime error: bytes: index out of range`; writes past the end grow
  the buffer and zero-fill the gap, exactly like `Vector`.
* Methods: `length`, `append_char(char)`, `append_string(string)`,
  `append_bytes(bytes)` (self-append is safe), `append_int(value, base)` with
  base 10 (signed decimal) or 16 (lowercase two's-complement hex; other bases
  abort), `to_string()` (fresh NUL-terminated copy) and `equals(string)`.
* The buffer grows by doubling with a 64 MiB allocation cap. `bytes` values
  share storage through assignment and parameters like `Vector`/`file`.
* Tests: `tests/cases/bytes.paper`; `tests/libs/featurelib.paper` takes and
  returns `bytes` through a `.o`.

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
  (1..16 bytes), including nested `Vector<...>`, `bytes`, pointers and
  struct/class handles (`Vector<Node>` stores 8-byte handles; the objects are
  shared, not copied).
* Reference handle: assignment and argument passing share storage. The header
  object is stable, so appending through a parameter updates the caller too.
* `values[index]` reads/writes an element; index must be an integer. Reads out
  of range abort; writes grow and zero-fill the gap.
* `for (T name in values)` iterates elements in order; the iterable is evaluated
  once and the loop variable has the element type exactly.
* `append` converts its argument to `T`; `length()` returns `int64`; `pop()`
  removes the last element (empty vector is a runtime error) and `clear()`
  removes all elements.
* `insert(index, value)` inserts before `index` (`0..length`, with `length`
  meaning append) and shifts later elements right; `remove(index)` removes one
  element and shifts the rest left. Both are `void`; an out-of-range index is a
  runtime error (`Vector: insert index out of range` /
  `Vector: remove index out of range`). `reverse()` reverses the elements in
  place.
* Struct/class handles are stored by reference, as everywhere else.
* `Vector<Struct>` is fully supported and exported in library metadata as
  `Vector<Name>`. Append, index read/write, `length`, nested vectors, function
  parameters and library boundaries are covered by `vector_struct.paper` and
  `featurelib.paper`.
* Tests: `tests/cases/for_in.paper` covers vector and map iteration;
  `tests/cases/vector_mutate.paper` covers `pop`/`clear`;
  `tests/cases/vector_insert_remove.paper` covers `insert`/`remove` with ints
  and strings; `vector_pop_empty`, `vector_insert_range` and
  `vector_remove_range` cover the runtime errors.
* No GC: each declaration without an initializer allocates a vector; growth
  reallocates, capped by the 64 MiB allocation limit. Element access is
  bounds-checked by the runtime.

### Maps

```paper
<IMPORT>Maps<IMPORT>

Map<string,int> counts = {"Hello": 3, "String": 5};
print(counts["Hello"]);          // 3
counts["Extra"] = 7;
counts["Extra"] += 1;            // compound assignment works
print(counts.find("String"));    // insertion-order index, -1 when absent
print(counts.get("Extra"));      // 8
print(counts.has("nope"));       // false
print(counts.length());          // 3

Map<dynamic,float> mixed = {"hello": 5, 1: 2, 3.0: 4};
```

* `Map<K,V>` is an 8-byte handle to a heap hash map; `<IMPORT>Maps<IMPORT>` is
  required. Declaring without an initializer creates an empty map, exactly like
  `Vector<T>`.
* Keys: `bool`, `char`, `int8/16/32/64`, `float`, `double`, `string`,
  `dynamic`. `string` keys hash and compare by content; `dynamic` keys compare
  by tag, with string payloads by content. `float`/`double` keys compare raw
  bits, so `-0.0` differs from `0.0` and `NaN` never matches.
* Values: any scalar-sized type (1..16 bytes), including `dynamic`, `vector`,
  `bytes`, `file`, pointers and struct/class handles; a `Map` value stores the
  handle, so nested maps share their inner map.
* Literals: `{key: value, ...}` and `{}` require a `Map<K,V>` target type — a
  variable initializer, assignment, `return`, struct field default, or a call /
  method argument (including `Vector.append` and `Map.set`). Keys and values
  coerce like arguments; a duplicate key keeps the last value.
* `m[key]` reads a value and `m[key] = value` writes one; `+= -= *= /= %=`
  work on map elements. A missing key reads the zero value of `V` (`0`, `false`,
  `""`, zeroed bytes); it does not insert.
* Methods: `find(key)` returns the insertion-order entry index or `-1`,
  `get(key)` returns the value (zero when absent), `has(key)` returns `bool`,
  `set(key, value)` writes, `length()` returns entry count.
* `for (K key in map)` iterates keys in insertion order; the loop variable has
  the key type exactly. Empty maps run the body zero times.
* Reference semantics: assignment, parameters and returns copy the 8-byte
  handle; writes through a parameter are visible to the caller.
* Runtime: `runtime/Maps.paper` defines `paper_map_create`, `paper_map_set`,
  `paper_map_value`, `paper_map_find`, `paper_map_has`, `paper_map_length` and
  `paper_map_key_at` (entry pointer for for-in). FNV-1a hashing, open-addressed
  index table, insertion-ordered entries; the index grows by doubling at ~75%
  load. No delete API and no GC.
* Tests: `tests/cases/maps.paper`; errors cover the missing import, an invalid
  key type, a literal without a target type, an unknown method and a key type
  mismatch. `tests/libs/maplib.paper` + `map_consumer.paper` cover `Map`
  signatures and struct fields through a compiled `.o`.

### Libraries (.o)

```sh
./paper compile code.paper --library           # /lib/paper/code.o
./paper compile code.paper --library -o Foo.o  # /lib/paper/Foo.o, imported as Foo
PAPER_LIBDIR=/tmp/libs ./paper compile code.paper --library
```

* Library mode: parse/sema as usual, but the entry-point check is replaced by a
  hard rejection of `main`; zero exported functions is allowed. Top-level code
  is still rejected. The seven built-in names (MainLib, StdFileIO, Rnd_O, Sys,
  Vector, Maps, assembly) are reserved and always take precedence over `.o`
  lookup.
* All non-builtin user functions are exported. Codegen with
  `exportFunctions=true` emits `.globl paper_fn_<name>` for each; imported and
  runtime builtins are not re-emitted.
* Output basename minus `.o` is the library/import name and must be a Paper
  identifier. The driver appends `.o` if the path omits it. Default output is
  `/lib/paper/<input-basename>.o`; a bare `-o Name.o` also goes to the library
  directory, while an `-o` path with a directory component is an explicit
  override. `PAPER_LIBDIR` overrides the library directory for both output and
  search. The default directory may require write permission.
* `paper compile --library` writes the assembly, appends the metadata section,
  and runs `<CXX> -c -o out.o library.s`. When the source has C functions it
  also compiles the bridge and merges it with `ld -r`, producing one relocatable
  object that contains the Paper functions and the C wrappers. It does not
  compile or link the runtime; runtime/other-library symbols stay undefined
  until the consumer link.
* Metadata section `.paper_exports` is non-alloc PROGBITS. Text format:
  ```
  paperlib 2
  name <LibraryName>
  import <ImportedName>
  const <name> <type> <value>
  fn <name> <return-type> [<param-type>[,<param-type>...]]
  struct <Name> <struct|class> <size> <field>:<type>:<offset>[:private][,<field>...]
  method <Struct> <name> <return-type> [<p1>,<p2>,...]
  clib <name>
  ```
  Version 2 adds `const`; the reader accepts `paperlib 1` (constants rejected)
  and `paperlib 2`. Constant values are canonical text: decimal for
  bool/char/integers, `0x` + 16 hex digits for double, hex bytes for string and
  `-` for the empty string. `const` entries are inlined by the consumer; they
  have no symbol in the object.
  Type names are `types::nameOf` spellings (`int64`, `Vector<int64>`, `string*`,
  `dynamic`, `bytes`, `Vector<Node>`, `Map<string,int64>`, `ns.Name`, ...);
  `types::parseTypeName` parses them back. A `Map<K,V>` spelling contains a
  comma, so metadata readers split parameter and struct-field lists only at
  angle-bracket depth 0 (`lib_split_types`); the format for non-generic types is
  unchanged. `struct` records the final layout in `Program::structs` order,
  including each field's privacy; `method` omits the hidden `this` parameter.
  Names may be namespace-qualified (`fn ns.f`, `const ns.C`,
  `struct ns.T`, `method ns.T m`); method implementations are not emitted as
  global `fn` entries, and the consumer mangles qualified names back to
  `paper_fn_ns_f` / `paper_m_ns_T_m`. Private namespace members are not
  emitted. An import `<IMPORT>lib.Name<IMPORT>` installs only metadata names in
  that namespace subtree.
  `LibraryInfo` keeps struct field types, method signatures and constant values
  as type-name strings, then resolves them in a post-pass after the section is
  read, so a struct field may name another struct in the same object regardless
  of order. Unknown keys, duplicate struct/method/constant names, bad sizes and
  out-of-bounds offsets are hard errors. Imported structs are installed into
  `structs_` before `registerStructs` (marked `StructInfo::isImported`, so
  layout/re-export are skipped) and are appended to `Program::structs` for
  codegen; imported methods become `isBuiltin` entries in `Program::functions`
  so their `FunctionInfo` outlives sema, are linked into the owner's
  `StructInfo::methods`, and are never added to the global function table or
  emitted. Imported constants are decoded into the sema constant map and inlined.
  `clib` records a `<C_LIB>` the consumer must add to its link line; unknown
  entry keys are a hard error, so older readers reject newer objects.
* `src/library.paper` contains a bounds-checked ELF64 little-endian section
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
  imports, metadata for strings/doubles/dynamic/Vector/bytes, exported
  constants and `Vector<Node>`, struct layouts and methods (`structlib.o` grep +
  `struct_consumer`), transitive dependencies, library check, `main` rejection
  and missing-library diagnostics. Tests set `PAPER_LIBDIR`/`PAPER_LIBPATH` to
  the temporary library directory so they do not write to `/lib/paper`.
  `featurelib.paper` + `feature_consumer.paper` cover constants, bytes and
  `Vector<Struct>` through a real object. `vecstrlib.paper` + `vecstr_consumer`
  cover `string_split`/`string_join`/`string_replace` and `Vector.insert`/
  `remove` across a `.o` boundary. `nslib.paper` + `ns_consumer` cover
  qualified functions, constants and struct methods.

### Bundled math library (`math/math.paper`)

* Pure Paper: no `<C_IMPORT>`, no `<C_LIB>`, no libm. This is deliberate — the
  library exists to prove the language, so every function is written in it.
* `./install.sh` compiles it with `--library` and installs `/lib/paper/math.o`;
  the build-and-install block in `tests/run.sh` compiles it into the temporary
  store and diffs `tests/libs/math_consumer.paper` against
  `tests/libs/math_consumer.expect`.
* Every function lives in `namespace math`, so consumers call `math.abs`,
  `math.sqrt`, and so on. Namespaced names cannot collide with consumer
  functions.
* Integer side: `math.abs`, `math.imin`, `math.imax`, `math.clamp`,
  `math.sign`, `math.is_even`, `math.gcd`, `math.lcm`, `math.ipow`,
  `math.isqrt`, `math.log2`.
* Double side: `math.fabs`, `math.fmin`, `math.fmax`, `math.sqrt`,
  `math.trunc`, `math.floor`, `math.ceil`, `math.round`, `math.fmod`,
  `math.lerp`, `math.deg2rad`, `math.rad2deg`, `math.hypot`.
* Two documented limits, both forced by the language rather than chosen:
  `math.sqrt` returns `0` for negative input because there is no NaN
  (`0.0 / 0.0` traps), and `math.fmod` is accurate only while `x / y` fits in
  `int64` because `%` is integer-only. `sin`/`cos`/`pow` are omitted rather than
  approximated badly for the same reason: they need accurate range reduction and
  `log`/`exp`.
* `install.sh` derives the import name from the source basename, so a new
  `libs/<name>.paper` installs as `<name>.o` with no script change.

### Bundled StringMath library (`StringMath/StringMath.paper`)

* Byte-oriented string helpers exported as class `strmath` inside
  `namespace StringMath`, compiled by `./install.sh` into
  `/lib/paper/StringMath.o`.
* Import `<IMPORT>StringMath<IMPORT>`, declare `StringMath.strmath m;`, then call
  `m.str_get_pos`, `m.substr`, `m.str_find`. An empty class layout is exported
  as 8 bytes, so the handle allocation is valid.
* API:
  * `function<char> str_get_pos(string*: string, int64: pos)` — byte at `pos`,
    `'\0'` when `pos` is negative or `>= strlen`.
  * `function<string> substr(string*: string, int: start, int: end)` — fresh
    copy of the half-open byte range `[start, end)`, both ends clamped to
    `[0, length]`; `end <= start` yields an empty string.
  * `function<int> str_find(string*: str, char: c)` — index of the first byte
    equal to `c`, `-1` when absent.
* `char` is a signed byte and `string` is NUL-terminated UTF-8, so positions
  are byte offsets, not code points; multi-byte sequences can be split.
* Paper cannot index a `string*` or write a byte into an `alloc` buffer, so two
  embedded C helpers do exactly that: `strmath_char_at` and
  `strmath_copy_range`. Length, clamping and the search loop stay in Paper.
  There is no `<C_LIB>` and the consumer never sees the helpers.
* A null `string*` is rejected by `strlen` (runtime error, exit 1) before any
  helper runs; the helpers also guard null defensively.
* Metadata: one `struct StringMath.strmath class 8` and three `method
  StringMath.strmath ...` lines (the hidden receiver is omitted from method
  signatures). Methods are not exported as global `fn` entries. `int`
  parameters are recorded as `int64`.
* Tests: `tests/libs/stringmath_consumer.paper` + `.expect` cover in-range and
  out-of-range reads, clamped/empty substrings, found/absent bytes and a
  substring of a substring; `tests/run.sh` compiles the library and diffs the
  consumer output.

### Bundled Threads library (`Threads/Threads.paper`)

* Separate compiled library, not part of the runtime: `Threads/Threads.paper`
  becomes `/lib/paper/Threads.o` and is imported with
  `<IMPORT>Threads<IMPORT>`. It declares `<C_IMPORT>pthread.h<C_IMPORT>` and
  `<C_LIB>pthread<C_LIB>`; the C bridge is merged into the object and the
  consumer link adds `-lpthread` from metadata.
* Exports class `Threads.Thread` (namespace `Threads`, class `Thread`), one
  `int64 handle` field, with methods:
  * `function<int> start(void* entry)` — spawns a pthread running `entry` and
    stores its handle. Returns `0` on success, `-1` if `pthread_create` fails,
    `-2` if the thread is already running, `-3` for a null entry.
  * `function<int> startArg(void* entry, void* arg)` — same, but passes `arg`
    to a `function<void>(void*)` entry point (or ignores it for a zero-parameter
    entry). Used for worker contexts: cast a struct handle to `void*` in the
    caller and back to `Type*` in the worker.
  * `function<void> lock()` — joins the running thread and clears the handle;
    blocks until the thread returns. No-op when not running.
  * `function<void> stop()` — requests `pthread_cancel`, detaches, and clears
    the handle without waiting. Cancellation is best-effort: raw Paper syscalls
    and tight loops may not reach a cancellation point, so the thread can
    outlive the call until the process exits.
  * `function<bool> isRunning()` — true while a non-zero handle is stored.
* Entry points are Paper functions: a bare `function<void>()` or
  `function<void>(void*)` name coerces to `void*`, so `t.start(worker);` and
  `t.startArg(worker, context)` are the whole API. No other function-pointer
  shapes, no closures.
* Threads share the process: the runtime allocator is mmap-based and safe to
  call concurrently, but Paper has no mutex/atomic API and the runtime does not
  serialize user data. Keep threads independent (files, syscalls, stdout) or
  join before touching the same state. A thread that calls `t.lock()` on
  itself deadlocks.
* Tests: `tests/run.sh` compiles `Threads/Threads.paper` into the temporary
  store and diffs `tests/libs/threads_consumer.paper` against
  `tests/libs/threads_consumer.expect` (start returns 0, second start returns
  -2, worker output precedes `lock()`, `stop()` on a sleeping worker returns,
  `isRunning` clears).

### Bundled PaperWindow library (`PaperWindow/PaperWindow.paper`)

* X11 wrapper compiled by `./install.sh` into `/lib/paper/PaperWindow.o`; the
  install script already scans the `PaperWindow/` directory.
* Declares Xlib with `<C_IMPORT>X11/Xlib.h<C_IMPORT>` and links
  `<C_LIB>-l:libX11.so.6<C_LIB>`. The raw `-l:` flag is deliberate: systems can
  ship `libX11.so.6` without the `libX11.so` developer symlink, and `<C_LIB>`
  values starting with `-` pass through verbatim into the consumer link line.
* XIDs are `unsigned long` (int64 in Paper); `Display*` is an opaque `void*`.
  `__C__function<T>` declarations cover `XOpenDisplay`, `XDefaultScreen`,
  `XRootWindow`, `XCreateSimpleWindow`, `XSelectInput`, `XMapWindow`,
  `XStoreName`, `XFlush`, `XPending`, `XNextEvent`, `XDestroyWindow`,
  `XCloseDisplay`.
* Paper has no `&`, so out-parameters live in embedded C bodies:
  `paper_query_pointer` runs `XQueryPointer` and returns
  `((long long)win_x << 32) | (unsigned int)win_y`; `paper_event_type` reads
  `((XEvent*)buffer)->type`. `XEvent` is 192 bytes on x86-64, so `Poll` allocates
  a 192-byte buffer with `alloc(192)`.
* Exports `struct Mouse { int x; int y; }` and `class Window` inside
  `namespace PaperWindow`: consumers declare `PaperWindow.Window` and use
  `PaperWindow.Mouse`. The class has `init(int w, int h, string title)`,
  `GetMouseWithinWindow(Mouse*)`, `Poll()` and `Close()`. Methods need bodies;
  all state lives in instance fields because there are no globals.
* `init` selects `StructureNotifyMask (1 << 17) | ButtonPressMask (1 << 2)`
  (mask `131076`), maps and flushes; false when `XOpenDisplay("")` returns null.
  `Poll` drains `XPending` without blocking and returns false on `DestroyNotify`
  (type 17). `Close` is idempotent.
* Field defaults are `void*: 0`, `0`, `0`, `false`; because defaults are not
  exported, a consumer's `PaperWindow.Window` declaration starts zeroed, which
  matches the closed state exactly.
* `examples/paperwindow.paper` imports MainLib, Vector and PaperWindow, caps the
  polling loop from `argv[1]` (via an `atoll` C declaration), prints mouse x/y,
  and returns 1 with a message when no display is available so it never hangs
  headless.

### Bundled sockets library (`sockets/sockets.paper`)

* Linux x86-64 TCP/UDP, IPv6 and Unix-domain sockets implemented with raw
  syscalls and `inline__asm__`; there is no `<C_IMPORT>`, `<C_LIB>` or
  `__C__function` anywhere in `sockets/sockets.paper`.
* Import `<IMPORT>sockets<IMPORT>` and use the `Sockets` namespace. `Socket`
  wraps one descriptor as `fd + 1` (a zeroed imported struct is closed, not
  stdin); `Datagram` carries datagram payload plus sender, `Credentials` is
  `SO_PEERCRED`, `ReceivedMessage` is `recvmsg` with SCM_RIGHTS/credentials, and
  `SocketPair` is `socketpair(2)`.
* Surface: `tcp`/`tcp6`/`udp`/`udp6`/`unix_stream`/`unix_dgram`, `open`,
  `connect`, `connect_any` (dual-stack across all AAAA then A answers),
  `connect_ipv4`/`connect_ipv6`/`connect_unix`, `bind*`, `listen`, `accept`,
  `send*`/`recv*`, `send_fd(s)`/`recv_fds`, `shutdown*`, `set_*` options,
  `join_multicast4/6`, `wait_readable/writable`, `local_*`/`peer_*`, and
  SOCKS5/HTTP CONNECT proxy handshakes. Errors are `-errno` with `error()` and
  `error_text()`; `ERR_RESOLVE` (1000) and `ERR_PROXY` (1001) cover failures
  before the kernel.
* DNS is in-library: `/etc/hosts`, search domains and `ndots` from
  `/etc/resolv.conf`, A/AAAA over UDP with a 1.5 s per-server timeout, CNAME
  following (depth 8), and TCP retry when the TC bit is set. Public helpers:
  `resolve4/6`, `resolve_all4/6`, `resolve`, `lookup*_at`, `resolve*_at`,
  `search_domains`, `ndots`.
* `sockets/http.paper` imports `sockets` and exports `Http.Response`,
  `Http.get`/`get_at` and `Http.request_on`; it parses headers, Content-Length,
  chunked transfer encoding and binary bodies. There is no TLS: `Http` is plain
  HTTP and `sockets/README.md` documents the deliberate scope boundary.
* Build with `sockets/build.sh` (defaults to `.build/paper-libs`) and verify
  with `sockets/test.sh`. `install.sh` compiles `sockets.o` first, then the
  companion `http.o`, because `http.paper` imports `sockets`.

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
  wide strings, duplicate parameters and C `main`.
  C functions are registered in the normal function table and are callable with
  Paper type checking. Their `asmName` is `paper_cwrap_<prefix>_<name>`, where
  the prefix is the library name in library mode and empty for executables; they
  are not resolved as Paper bodies.
* Codegen skips C function definitions. Call sites use the normal Paper ABI
  (including float/double bits and stack arguments) and call the generated
  wrapper.
* `src/cffi.paper` generates one C bridge:
  * standard includes plus user `<C_IMPORT>` headers,
  * float/double bit-conversion helpers,
  * prototypes plus raw bodies for embedded functions (static by default;
    `publicBodies` makes them external for runtime-mode objects so the
    inline-assembly ABI shims can call them after `ld -r`),
  * one `long long paper_cwrap_<prefix>_<name>(long long ...)` per C function
    (or `void` return) converting Paper ABI words to the declared C types and
    converting the C result back to Paper ABI bits.
  * External declarations call the existing C symbol; embedded bodies call the
    static C function. Pointers map to `void*`, strings to `char*`.
* Driver: if any C function exists, writes `paper_c_bridge.c`, compiles with
  `<CXX> -x c -std=gnu11 -O2 -c` and adds `-I`/`--c-flag` options, then links
  the bridge object. `<C_LIB>name<C_LIB>` becomes `-lname` (values starting `-`
  pass through); `--c-link` adds raw link flags. C signatures are still checked
  by `paper check`, but the bridge is only compiled by build/run.
* C interoperability works in library mode. `paper compile --library` compiles
  the bridge, then merges it into the library object with `ld -r`, so the single
  `.o` contains the Paper functions, the wrappers and the embedded C bodies.
  Wrapper symbols are prefixed with the library name
  (`paper_cwrap_<Library>_<name>`) so two libraries can wrap the same C symbol.
  `<C_LIB>` names are recorded in the metadata as `clib <name>` lines and the
  consumer adds them to its link line, so the importer never needs the header.
  `--c-include` and `--c-flag` apply to `paper compile --library` too.
* C functions are still not exported to consumers: a library may call its own C
  functions, and exposes them through ordinary Paper wrapper functions.
* Tests: `tests/cases/c_ffi.paper` covers embedded functions, external `puts`/
  `sqrt`/`malloc` declarations, float/double/string/pointer conversion, C_LIB,
  and brace/comment scanning; `tests/libs/cmathlib.paper` plus
  `tests/libs/cmath_consumer.paper` cover a C-backed library (bridge merge,
  `clib m` metadata, prefixed wrapper symbols, consumer linking); error tests
  cover unsupported C types and C main.

## Compiler / repo map

* `src/`: the Paper compiler. `prelude.paper` (shared records),
  `util.paper` (paths/shell/raw I/O), `lexer.paper`, `parser.paper`,
  `types.paper`, `sema.paper` + `sema_expr.paper`, `codegen.paper`,
  `library.paper` (ELF/metadata), `cffi.paper`, `driver.paper` (CLI
  and toolchain). `src/build.sh` concatenates the modules in that order,
  builds the compiler, then builds and merges the runtime object next to it.
  `src/bootstrap/paper` is the local seed (gitignored) used when `./paper`
  does not exist; a `paper` on `PATH` is the next fallback, and
  `src/fetch-bootstrap.sh` downloads a checksummed seed when nothing is found.
  `src/README.md` records the bootstrap, timings, decisions and known gaps.
* `tests/differential.sh`: bootstrap-vs-stage harness over `tests/cases`,
  `tests/errors`, `tests/libs` and every consumer; `paper asm` output,
  stdout/stderr and exit status must match byte-for-byte.
* `runtime/`: the runtime (`MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper`,
  `Vector.paper`, `Maps.paper`). `runtime/build.sh` (or `make runtime`)
  compiles each with `--runtime-symbols` (asm names `paper_<name>`) and merges
  them with `ld -r` into `runtime/paper_runtime.o`. The compiler's own build
  writes the same merged object next to the binary, and it is linked by default.
  The runtime uses only Paper plus raw syscalls (`read`, `write`, `open`,
  `close`, `lseek`, `fstat`, `mmap`, `exit`, `execve`, `fork`, `pipe`, `wait4`,
  `ioctl`); byte and tag work lives in inline assembly, and
  `%g`/`parse_int`/`parse_float` are implemented in Paper.
* `examples/`, `tests/` (cases + error cases; expected stdout/stderr/exit).
  `examples/README.md` indexes the examples and argv usage. `tests/run.sh`
  takes `PAPER_BIN` (default `./paper`), builds the Paper runtime and runs a
  representative slice with `--runtime`.
* `math/math.paper`: the bundled pure-Paper math library; `install.sh` compiles
  it to `/lib/paper/math.o`.
* `StringMath/StringMath.paper`: the bundled byte-string class library;
  `install.sh` compiles it to `/lib/paper/StringMath.o`, and
  `tests/libs/stringmath_consumer.paper` exercises the exported methods.
* `Threads/Threads.paper`: the bundled pthread-backed thread library;
  `install.sh` compiles it to `/lib/paper/Threads.o`, and
  `tests/libs/threads_consumer.paper` exercises start/lock/stop/isRunning.
* `PaperWindow/PaperWindow.paper`: the bundled X11 window library; `install.sh`
  compiles it to `/lib/paper/PaperWindow.o`, and `examples/paperwindow.paper`
  demonstrates exported struct/method use without hanging headless.
* `sockets/sockets.paper`: the bundled raw-syscall Linux socket library;
  `sockets/http.paper` is its HTTP/1.x companion. `install.sh` compiles both to
  `/lib/paper/sockets.o` and `/lib/paper/http.o` (sockets first, because `http`
  imports it); `sockets/test.sh` covers TCP, UDP, IPv6, Unix, DNS, proxy,
  multicast, descriptor passing and HTTP, and `sockets/README.md` documents the
  API and the deliberate absence of TLS.
* `install.sh`: builds the compiler, installs `/bin/paper`, compiles every
  `math/*.paper`, `libs/*.paper`, `PaperWindow/*.paper`,
  `StringMath/*.paper`, `Threads/*.paper` and `sockets/*.paper` into the
  library store, and
  installs the merged `paper_runtime.o` both in the store and next to the
  compiler (so the driver
  prefers the runtime that shipped with that binary). `PAPER_BINDIR` and
  `PAPER_LIBDIR` override the destinations; each step retries through `sudo`
  only when the direct write is refused.
* `benchmarks/cpp/paperdb.cpp` and `benchmarks/paper/paperdb.paper`: the two
  PaperDB implementations; `benchmarks/paper/kernels.paper` holds the integer
  and AVX2 kernels concatenated into the Paper build; `benchmarks/run.sh`
  compares them.
* `docs.html`: complete self-contained language reference (topics, subtopics,
  grammar, quick reference). Keep it in sync with this file and `README.md`.
* Build: `make` (rebuilds `./paper` with itself or the bootstrap seed, then
  rebuilds `paper_runtime.o`); `make compiler` is the same target; test:
  `PAPER_BIN=./paper ./tests/run.sh` or `make test`;
  differential: `./tests/differential.sh ./paper src/bootstrap/paper`;
  Paper runtime: `make runtime`; generated code is assembled/linked with
  `g++` (`-O2 -std=c++17`).

When changing the language: add/adjust lexer/parser/sema/codegen, add tests,
and update this file plus `README.md` and `docs.html`. Keep codegen and the ABI
description in sync, keep the `.paper_exports` metadata format/version and
library search/link behavior in sync, and keep failure paths fail-closed
(runtime errors exit nonzero; never silent garbage).

## Known limitations

* Linux x86-64 only; `getch` uses `termios`.
* No closures, exceptions, global variables, or GC. No inheritance,
  constructors with parameters, static methods, struct literals or generics
  beyond `Vector<T>` and `Map<K,V>`. Struct/class values are heap handles, so
  assignment shares storage. Struct layouts and method signatures are exported
  to libraries, but field default expressions and private-method visibility are
  not; imported fields start zeroed and imported methods are callable.
  Cross-unit sharing is through compiled `.o` libraries, not source modules.
* Namespaces may be nested and carry `private` members, but still provide no
  symbol versioning or selective *symbol* imports (selection is per namespace
  subtree). Imports inside namespace blocks are file-scoped, namespace names
  cannot be builtin type names, `sys` is reserved, and embedded C function
  bodies keep global C names. Runtime modules use internal namespaces
  (`MainLib`, `StdFileIO`, `Rnd_O`, `VectorRuntime`, `MapRuntime`) while the
  import surfaces remain the built-in `MainLib`/`StdFileIO`/`Rnd_O`/`Vector`/
  `Maps` names.
* Libraries export every public namespace member and freestanding function;
  private namespace members and private types are omitted. There is no
  per-symbol selective export (namespace-subtree filters only) or symbol
  versioning. Metadata is `paperlib 2` (readers still accept `paperlib 1`);
  objects must be rebuilt when the format changes. Exported constants are
  inlined and carry no symbol.
* Library output defaults to `/lib/paper` (or `PAPER_LIBDIR`); the basename must
  be a valid Paper identifier and match the `<IMPORT>` name. Objects are searched
  in `PAPER_LIBDIR` (default `/lib/paper`), the importing directory, cwd and
  `PAPER_LIBPATH`. `/lib/paper` may require elevated write permission.
* C interoperability works in both executables and libraries. C declarations
  need a header prototype; `dynamic`/`file`/`Vector`/wide strings cannot cross
  the C boundary and `T*` maps to `void*`. C functions are not exported to
  consumers, and function-pointer parameters/returns are not supported, so
  callback-driven APIs (for example Wayland's `wl_registry`) cannot be wrapped
  directly.
* Linux ELF64 relocatable objects only; the compiler's embedded metadata reader
  does not use `nm`/`objcopy`.
* Inline assembly is raw text with no operand constraints, clobber tracking or
  relocation specifications. It can break the stack frame, calling convention
  or generated file; labels/directives are emitted verbatim and the compiler
  cannot verify register or memory effects.
* Pointers are opaque buffers; file/bytes/vector/map handles don't convert to
  `dynamic`. A bare zero-parameter `function<void>` name is the only function
  value; function pointers with parameters, closures, and callbacks that need a
  Paper-side context are not expressible.
* Threads come from the separate `Threads` library, not the runtime: pthreads
  only, no mutex/atomic/condition-variable API, no thread-local storage, and no
  synchronization of shared Paper data. `stop()` is best-effort because raw
  syscalls and tight loops may not reach a cancellation point. The library
  requires `-lpthread` at the consumer link (recorded as metadata `clib`).
* `file.read` reads at most 4095 bytes from the file start per call and needs a
  4096-byte buffer; use `read_at` for binary-safe random access. `rnd` writes
  text into a caller buffer (≥64 bytes) it cannot size-check. Never pass
  literals as these buffers.
* Vector elements are 1..16 bytes and have no vector literals. `append`,
  `insert`, `remove`, `pop`, `clear` and `reverse` are the mutation surface;
  struct/class elements are 8-byte shared handles. A declaration without an
  initializer allocates; vectors and bytes are never freed without GC.
* Map keys are limited to bool/char/integers/floats/doubles/strings/dynamic;
  there is no delete, sorted view or map-literal inference without a `Map<K,V>`
  target; iterate keys with `for (K key in map)` in insertion order. Missing
  reads return a zero value instead of signalling absence (use `has`/`find`).
  Float/double keys compare raw bits. Maps are never freed without GC.
* Compile-time constants accept only literal/constant expressions; there are no
  global variables and constants cannot be mutated.
* The runtime in `runtime/` is the default runtime. It uses a non-freeing
  bump allocator over mmap arenas, implements `%g` with six significant digits,
  and rejects `"-9223372036854775808"` as `parse_int` overflow.
* The generated C bridge makes `stdout`/`stderr` unbuffered so embedded C output
  keeps program order with Paper's raw writes. C code linked from a non-bridge
  library that writes stdio can still flush late.
* The compiler's string literals are NUL-terminated, so a literal containing an
  embedded `\0` is truncated at that byte in generated `.byte` data.
* The driver shells out to `mktemp`, `realpath`, `test`, `rm` and `mkdir`.
* Building from a clean checkout downloads a Linux x86-64 seed from GitHub once
  (`src/fetch-bootstrap.sh`, checksum-verified). Offline builds need a
  `paper` on `PATH`, a seed in `src/bootstrap/`, or `PAPER=...`; there is no C++
  fallback.
* `main` accepts `argc` and either a `Vector<string>` or raw `string*` `argv`;
  the raw form cannot be indexed in Paper.
* Driver requires `g++`/GNU as for assembly/linking; set `PAPER_CXX` to override
  the linker driver.
* `INT64_MIN / -1` traps via `idiv` overflow; integer overflow wraps at the
  stored width (documented C-like behavior).
