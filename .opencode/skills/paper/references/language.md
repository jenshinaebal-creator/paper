# Paper — language reference digest

Complete reference: repo `README.md`, `AGENTS.md` and `docs.html`. This is the
working digest; check `paper --version` for the compiler in use. The 2.0.0
compiler is hosted in Paper under `compiler/`; `src/` is the frozen C++ stage0
and oracle, and `./paper` after `make` is stage0. `make compiler` builds
`compiler/.build/paperc`; `PAPER_BIN` selects the compiler for the test suite.

## Files, comments, statements

* One main compilation unit per program, plus imported `.o` libraries.
* `// line comment`, `/* block comment */`.
* Statements end with `;`. The final `;` may be omitted at a line boundary,
  immediately before `}`, or at EOF. Statements sharing a line still need `;`.
* Function definitions end with `}` or `};` (both legal). Struct/class
  declarations take an optional trailing `;`.
* Blocks `{ ... }` create a scope. Shadowing in an inner block is allowed;
  redeclaration in the same scope is an error.
* Top level accepts imports, function definitions, `struct`/`class`
  declarations, C import/lib tags, and `__C__function` definitions or
  declarations. Top-level statements and variables are compile errors.

## Imports

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StdFileIO<IMPORT>
<IMPORT>Rnd_O<IMPORT>
<IMPORT>Sys<IMPORT>
<IMPORT>Vector<IMPORT>
<IMPORT>assembly<IMPORT>          // lowercase; enables inline__asm__
```

Any other `<IMPORT>Name<IMPORT>` resolves a compiled Paper library `Name.o`
(searched in `PAPER_LIBDIR` / `/lib/paper`, the importing directory, cwd, and
`PAPER_LIBPATH`). Imports may appear anywhere at top level. Using a library's
functions, structs or methods without its import is a compile error.

C uses separate tags:

```paper
<C_IMPORT>stdio.h<C_IMPORT>
<C_LIB>m<C_LIB>                  // becomes -lm
<C_LIB>-l:libX11.so.6<C_LIB>     // leading '-' passes through verbatim
```

Built-in names `MainLib`, `StdFileIO`, `Rnd_O`, `Sys`, `Vector`, `assembly` are
reserved and always take precedence over `.o` lookup.

## Entry point

Only `main`, and it must be a function — no top-level code, no global
variables. Top-level `const` declarations are compile-time values with no
storage.

```paper
function<int> main() { return 0; };
function<void> main() { return; };
function<int> main(int: argc) { return 0; };
function<int> main(int: argc, Vector<string>: argv) { ... };   // needs <IMPORT>Vector<IMPORT>
function<int> main(int: argc, string*: argv) { ... };          // raw C argv, opaque
```

* `argc` must be an integer type; at most two parameters.
* `Vector<string>` form is indexable and `argv.length() == argc`; `argv[0]` is
  the executable path.
* `main` returns `void` or an integer (integer becomes exit status; `void` → 0).
* `main` cannot be a C function or a method.
* Library mode (`paper compile --library`) must not define `main`.

## Types

| Type | Size / repr | Notes |
|---|---|---|
| `int8 int16 int32 int64` | 1/2/4/8 bytes, two's complement | arithmetic promotes to at least `int32` |
| `int` | alias for `int64` | |
| `bool` | 1 byte, always 0/1 | conditions must be `bool` |
| `char` | signed byte | literals accept `0..255` |
| `float` / `double` | IEEE binary32 / binary64 | float literals are `double` |
| `string` | `char*`, NUL-terminated UTF-8 | literals immutable unless written via `input`/`getch` |
| `wstring` | `uint32_t*` UTF-32 | literals `L"..."` |
| `strutf16` | `uint16_t*` UTF-16 | literals `u"..."` |
| `dynamic` | 16-byte tag+payload | tagged value, see below |
| `T*` | opaque 8-byte pointer | no deref, indexing or arithmetic; struct pointers support `.field` and method calls |
| `file` | 8-byte handle | requires `StdFileIO`; `size`/`read_at`/`write_bytes`/`append_bytes` added |
| `bytes` | 8-byte handle | requires `MainLib`; binary-safe growable buffer with explicit length |
| `Vector<T>` | 8-byte handle | requires `Vector`; scalar element size 1..16 bytes, including struct handles |
| `struct`/`class` `Name` | 8-byte handle to a heap object | fields on 8-byte slots; `dynamic` field takes 16 |
| `Name*` | same address as `Name` | implicit from `Name`; field access and methods work |
| `void` | — | return type only |

Nested vectors, `bytes` and `dynamic`/`file` elements are allowed in
`Vector<T>`. Struct/class handles are allowed too: `Vector<Name>` is supported
and exported as `Vector<Name>`. Structs in `dynamic` and C signatures are not
supported (see the limits section).

## Literals

* Integers: decimal, `0x` hex, `0b` binary, `_` separators.
* Floats: fraction and/or exponent (`1.5`, `1e-3`, `3.0`).
* `"utf-8"`, `L"wide"`, `u"utf16"`, `'c'`, `true`, `false`.
* Escapes: `\n \t \r \\ \' \" \0 \a \b \f \v \xNN \uXXXX`.

## Declarations

```paper
int x = 5;
int: y = 6;                 // colon form accepted
dynamic anything = "text";  // a dynamic LOCAL requires an initializer
string buffer = alloc(4096);
bool flag = false;
file log = file.open("run.log");
Vector<int> numbers;        // allocates an empty vector even without initializer
point p;                    // allocates and applies field defaults
```

* Locals are zero-initialized without an initializer (except local `dynamic`,
  which requires one).
* Assigning a `Vector`, `bytes` or struct value copies the handle (shared
  storage).
* `void` variables are rejected. No globals.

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

Top-level `const TYPE NAME = <constant expression>;` declarations have no
storage; sema evaluates them and inlines a typed literal at each use. Types are
integer kinds, `bool`, `char`, `double`, `string`. Initializers accept literals,
earlier constants, unary `- + ! ~`, arithmetic/bitwise/comparison/logical
operators, string `+` and explicit casts — no calls/methods/indexing. Duplicate
names, function collisions, out-of-range values, non-constant initializers and
assignment are errors. A local may shadow a constant. Libraries export
constants in `paperlib 2` metadata.

## Structs and classes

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

* `struct Name { ... }` and `class Name { ... }` declare an object type. The
  optional `=` before `{` is accepted (`struct Mouse = {`). Members are
  separated by newlines and/or `;`; a trailing `;` after `}` is optional.
* A name that is a builtin type word is rejected. Duplicate struct names,
  duplicate fields and duplicate methods in one type are compile errors.
* Member forms:
  * `TYPE name;` — field, zero-initialized.
  * `TYPE name = <constant>;` — field with a default.
  * `function<TYPE> name(params) { body }` — method. C-style `TYPE name(...)`
    inside a struct is **not** the syntax.
* Visibility: `public` / `private` prefixes a member and applies to subsequent
  members; `public:` and `private:` are accepted. A `struct` defaults public, a
  `class` defaults private. Private fields and methods are reachable only from a
  method of the same type.
* Defaults are checked once before function bodies in a scope with no locals;
  each construction evaluates them in declaration order.

### Layout and handles

* Fields occupy 8-byte slots in declaration order; `dynamic` takes 16 bytes. The
  object size is the sum. Nested struct fields are allocated recursively unless
  the type already appears in the allocation chain (self/cyclic fields stay 0).
* A struct/class value is an 8-byte **handle** to a heap object, exactly like
  `Vector` and `file`. Declaring a local without an initializer allocates
  `structSize` zeroed bytes and then evaluates each field's declared default in
  declaration order.
* Assignment, argument passing and return copy the handle, so two names refer to
  one object. `Name` converts implicitly to a `Name*` parameter because the
  handle already is the address.
* Self-referential and cyclic fields are legal because a struct field is a
  handle: `struct node { int value; node next; }` works, `p.next.x` and
  `p.next = q` use ordinary handle rules.
* A `Vector<T>` or `bytes` field with no initializer starts as an empty,
  non-null handle (unlike imported declarations, which start zeroed). Nested
  acyclic struct fields are allocated recursively.
* An imported library struct starts with zeroed fields; its field defaults are
  not exported.

### Map bracket sugar

A struct/class that defines `function<T> at(string key)` and
`function<void> set(string key, T value)` supports `m["k"]`, `m["k"] = v` and
`m["k"] += x`. The key parameter must be `string` and both methods must use the
same key type; the element type comes from `at`'s return type and the assigned
value is coerced to `set`'s value parameter. Compound assignment stages the key
and the `at` result once before calling `set`.

### Fields, `this` and methods

* `value.field`, `handle.field` (where `handle` is `Type*`) and `this.field` all
  load through the object address.
* `value.field = x` and compound assignment (`m.x += 1`) are valid targets.
* `this` is an ordinary hidden first parameter of the method, of type `Name*`.
  Callers pass the receiver as argument 1.
* Inside a method, a bare `field` means `this.field`, and a bare call to a
  sibling method means `this.method(...)`.
* Methods are not in the global function table: two types may both define
  `draw`, and calls resolve through the receiver type. Their asm symbol is
  `paper_m_<Type>_<name>`.
* Methods can be called through a `Name` value or a `Name*` handle.

### Library export (brief)

A library exports struct/class layout and method signatures in `.paper_exports`.
Field privacy is recorded; method privacy is not, so exported methods are
callable by consumers. Imported structs can be declared, read, written, passed
to `T*` and used to call methods. A library struct name that collides with a
consumer declaration is a compile error. See `references/stdlib.md` for the
metadata format.

### Not supported yet

Inheritance, virtual methods, constructors with parameters, static methods,
struct literals, structs in `dynamic` or in C signatures, C-backed methods.
`Vector<Struct>` is supported. `main` cannot be a method.

## Functions

```paper
function<int> add(int: x, int: b) {
    return int: x + b;
};

function<void> log(string: message) {
    print(message);
    return;
};
```

* Parameters use `TYPE: name`, comma separated; duplicate parameter names are
  rejected.
* All functions are globally visible — recursion and forward calls work.
* Function names are unique; there is no overloading, default arguments,
  closures or function pointers.
* Return types must match; `return TYPE: expr;` annotates and casts the whole
  returned expression, and `TYPE` must equal the declared return type.
* A non-void function that falls off its body aborts at runtime (exit 1).
* Paper-to-Paper ABI: 6 machine words in `rdi rsi rdx rcx r8 r9`, then stack.
  `dynamic` takes two words; `file`/`Vector`/struct handles take one; struct
  pointers take one; float/double pass as raw integer bits. Returns: scalar and
  float bits in `rax`; `dynamic` as tag in `rax` + payload in `rdx`.
* Methods add the hidden `this` as parameter 1 and are called through the normal
  Paper ABI. MainLib/runtime calls use normal SysV.
* The user `main` is emitted as `paper_main`; a C-ABI `main` wrapper forwards
  `argc`/`argv` and builds `Vector<string>` when requested.

## Expressions and operators

Precedence, tightest first:

1. postfix: calls `f(...)`, method calls `v.method(...)`, field access
   `value.field`, indexing `v[i]`, parentheses
2. unary `! - + ~`, casts `TYPE: unaryExpr`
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

Semantics:

* Integer promotion: both operands to at least `int32`; result width is the
  wider operand. Assignment and casts truncate to the target width
  (`int8: 128` → `-128`).
* Mixed int/float: `double` if either is `double`, else `float` if either is
  `float`.
* `/` truncates toward zero, `%` is integer remainder; division/modulo by zero
  is a runtime error.
* `&&`/`||` short-circuit and require `bool` operands.
* `==`/`!=` on `string`/`wstring`/`strutf16` compare content. `+` concatenates
  `string + string` only (allocates). No concatenation across string kinds and
  no implicit number→string.
* `dynamic` supports `== != < > <= >= + - * / %` and unary `-` directly
  (runtime-tagged), plus implicit truthiness in conditions. Other operators need
  explicit casts.
* Pointer comparisons: `==`/`!=` on identical pointer types.
* Struct/class values support field access and method calls, not arithmetic or
  equality. Struct handles cannot convert to `dynamic`.
* `Vector<T>` indexing `v[i]` reads or assigns one element; reads OOB abort,
  writes grow and zero-fill. `bytes` indexing `b[i]` reads/writes a `char` with
  the same rules. A struct/class with `at`/`set` supports `m[k]`.
* Compound assignment computes in the promoted type and truncates back
  (`int8 x; x += 1;` wraps). Compound assignment to a field works; compound
  assignment to a `Vector`/`bytes` element is rejected. Struct map sugar
  (`m[k] += x`) is the exception and stages the key once.
* No `++`/`--`, ternary, `for`, `do`, `switch`, or user-defined operators.

## Casts and conversions

Explicit syntax: `TYPE: expr`, binding to the following unary expression.
Parenthesize larger ones: `double: (a + b)`.

Implicit (assignment, arguments, initializers, returns):

* any supported scalar/string value → `dynamic`; `dynamic -> bool` truthiness;
  pointers, `file`, `bytes`, `Vector` and struct handles are rejected;
* integer widening; `bool`/`char` → integer; integer → `float`/`double`;
  `float` → `double`;
* integer literals into narrower integer types when the value fits; float
  literals into `float`;
* `string` → `T*` / `char*` / `string*` buffer conversions;
* `Name` → `Name*` for the same struct/class type.

Explicit only:

* narrowing integers, integer → `bool`, float → integer, `double` → `float`;
* pointer ↔ pointer, `string` ↔ pointer, integer ↔ pointer
  (`void*: 0` is null);
* `dynamic` → concrete type.

Invalid: `string` → numeric/`bool`; unrelated types; `file`/`Vector`/struct →
`dynamic`; unrelated struct types.

Dynamic casts are runtime-checked: `int: d` accepts int/bool/char tags and
converts from double; `double: d` accepts numbers; `string: d` requires the
string tag. A mismatch prints `paper runtime error: dynamic cast failed` and
exits 1.

## Dynamic values

Tags: `1 bool`, `2 int`, `3 double`, `4 string`, `5 wstring`, `6 strutf16`,
`7 char`. `float` widens to `double`. Pointers, `file`, `Vector` and struct
handles are rejected. `print` switches on the tag and appends a newline.

Runtime-checked operations:

* `+ - * / %`, unary `-`: numeric tags; two integer tags give an int, any
  double gives a double; `%` requires integers; `+` with two strings
  concatenates; integer `/` or `%` by zero aborts.
* `< > <= >=`: numbers numerically, matching string kinds lexicographically.
* `==`/`!=`: numeric tags compare as doubles; strings by content; differing
  non-numeric tags are unequal.
* Truthiness (`bool:`, `!`, `&&`, `||`, conditions): false for 0, 0.0, empty
  string; true otherwise. `if (d)` with a `dynamic` is legal.
* Incompatible tag pairs abort with a runtime error.

## Control flow

```paper
if (cond) { ... } else if (cond) { ... } else { ... };

while (cond) {
    ...
    if (done) { break; };
    if (skip) { continue; };
};
```

Conditions must be `bool` (`dynamic` allowed, integers not). `while` is the only
loop. `break`/`continue` only inside loops.

## Runtime failures (all exit 1, message on stderr)

Integer division/modulo by zero, failed/incorrect `dynamic` casts, invalid
`dynamic` operations, missing return from a non-void function, invalid `alloc`
size, out of memory, out-of-range `Vector`/`bytes` read, invalid
`Vector`/`bytes` index, unopened `file` handle, failed `file.open`, bad
`read_at` offset/length, malformed `parse_int`/`parse_float` input or overflow,
invalid `bytes.append_int` base, `min > max` in `rnd`, and a failed
`sys.run_capture` shell.

Integer overflow wraps at the stored width; `INT64_MIN / -1` traps in `idiv`.
Runtime messages look like `paper runtime error: division by zero`.

## Known language limits

* Linux x86-64 only; `getch` uses `termios`.
* No built-in map/dictionary: bracket syntax is sugar over `at`/`set`. No
  closures, exceptions, global variables or GC; `Vector<T>` is the only generic
  type. Cross-unit sharing is via compiled `.o` libraries, not source modules.
* Structs/classes: heap handles (assignment shares storage), no inheritance,
  parameterised constructors, static methods or literals. Self/cyclic fields
  are legal handles; field defaults and method privacy are not exported through
  libraries, so imported fields start zeroed.
* Structs are supported in `Vector<T>` as 8-byte handles, but not in `dynamic`
  or C signatures.
* Pointers are opaque buffers; `file`, `bytes`, `Vector` and struct handles
  never become `dynamic`.
* `file.read` reads at most 4095 bytes from the file start and needs a
  4096-byte buffer; use `read_at` for binary-safe random access. `rnd` writes
  text into a buffer it cannot size-check.
* Compile-time constants accept only literal/constant expressions and cannot be
  assigned.
* No vector literals, no insert/remove/clear.
* All non-`main` library functions are exported; no private functions,
  namespacing, symbol versioning or cyclic dependencies. Constants are exported
  in `paperlib 2` metadata and inlined by consumers.
* C interop works in executables and libraries, but C functions are private to
  their compilation unit and function-pointer parameters/returns are not
  supported.
