# Paper — runtime library, C interop, libraries and bundled objects

## MainLib

```paper
<IMPORT>MainLib<IMPORT>
```

| Function | Signature | Behaviour |
|---|---|---|
| `print` | `dynamic -> dynamic` | Prints the value plus a newline; returns the value so calls chain. |
| `eprint` | `dynamic -> dynamic` | Same, but writes to stderr (diagnostics stay off stdout). |
| `input` | `void input(string* buffer)` | Reads one line from stdin, strips trailing CR/LF. **Buffer ≥4096 bytes** — `alloc(4096)`. Lines longer than 4095 bytes stay in stdin for the next read; EOF yields an empty string. |
| `getch` | `void getch(char* buffer)` | Reads one byte. Raw mode on a TTY (terminal restored after); EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed heap allocation, 1..67108864 bytes; aborts on bad size/OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length. |
| `parse_int` | `int64 parse_int(string text, int64 base)` | Optional sign, `_` separators, decimal, `0x` hex, `0b` binary. `base` is 0 (auto) or 2..36; prefixes must match an explicit base. Malformed input/overflow → `paper runtime error: parse_int: ...`, exit 1. |
| `parse_float` | `double parse_float(string text)` | `strtod` digits/fraction/exponent; `_` ignored. Malformed/range error → `paper runtime error: parse_float: ...`, exit 1. |
| `bytes_alloc` | `bytes bytes_alloc(int64 n)` | `n` zeroed bytes, 0..67108864. |
| `bytes_from_string` | `bytes bytes_from_string(string s)` | Copies the string bytes into a new buffer. |

`string` converts implicitly to the `string*`/`char*` buffer parameters:

```paper
string name = alloc(4096);
input(name);
print("hello, " + name);

string key = alloc(2);
getch(key);
```

## StdFileIO

```paper
<IMPORT>StdFileIO<IMPORT>

file log = file.open("run.log");
log.write("fresh");
log.append(" more");

string buffer = alloc(4096);
int64 count = log.read(buffer);
```

| Function | Signature | Behaviour |
|---|---|---|
| `file.open` | `file file.open(string name)` | Opens (creating if missing) and returns a path handle. Failed open = runtime error. |
| `open` | `file handle.open(string name)` | Replaces the handle in place (`handle = file.open(name)`). |
| `append` | `file handle.append(dynamic text)` | Appends the printable form, no newline, returns the handle. |
| `write` | `file handle.write(dynamic text)` | Truncates, writes printable form, no newline, returns the handle. |
| `read` | `int64 handle.read(dynamic* buffer)` | Reads up to 4095 bytes from the file start into the buffer (≥4096 bytes), NUL-terminates, returns the byte count. |
| `size` | `int64 handle.size()` / `int64 file.size(file handle)` | Current file size in bytes. |
| `read_at` | `bytes handle.read_at(int64 offset, int64 length)` | Seeks and returns exactly the bytes read (empty past EOF), preserving embedded NULs. Offset ≥ 0; length 0..67108864. |
| `write_bytes` | `file handle.write_bytes(bytes data)` | Truncates and writes raw bytes, returns the handle. |
| `append_bytes` | `file handle.append_bytes(bytes data)` | Appends raw bytes, returns the handle. |

* `file.open` is a static constructor; the rest are methods. Chaining works:
  `file.open("x.log").write("ready");`. `file.size(handle)` is also accepted as
  a static-style call.
* A zero handle is not open — using it is a runtime error.
* Each op opens and closes the path, so text written by `append` is visible to
  `read` in the same program.
* Formatting matches `print` (strings, numbers, chars, bools, wide strings).
* Random access uses `fseek`/`fread`/`fwrite`; `read_at`/`write_bytes`/
  `append_bytes` are binary-safe.

## Sys

```paper
<IMPORT>Sys<IMPORT>

print(sys.env("HOME"));                    // "" when unset
print(sys.run("true"));                    // 0
bytes out = bytes_alloc(0);
print(sys.run_capture("echo out; echo err 1>&2", out));
print(out.to_string());                    // combined stdout+stderr
```

* `sys.run` runs through `/bin/sh` and returns the exit code (`128 + signal`,
  `-1` when the shell cannot start).
* `sys.run_capture` replaces `out` with combined stdout+stderr and returns the
  exit code.
* `sys.env` returns the environment value or `""`.
* These are the primitives the driver uses for `as`, `g++`, `ld -r` and
  `PAPER_LIBDIR`/`PAPER_LIBPATH`.

## Bytes

```paper
<IMPORT>MainLib<IMPORT>

bytes b = bytes_from_string("bin");
b.append_char('\0');
b.append_string("tail");
b[0] = 'B';
print(b.length());
print(b[0]);
bytes copy = bytes_alloc(4);
copy.append_bytes(b);
print(copy.length());
print(b.equals("Bin"));   // false: embedded NUL is data
```

* `bytes` is an 8-byte handle to a growable binary-safe buffer with an explicit
  length. Embedded NULs are data.
* `b[i]` reads/writes one `char`; OOB reads abort
  (`paper runtime error: bytes: index out of range`), OOB writes grow and
  zero-fill.
* `length`, `append_char`, `append_string`, `append_bytes` (self-append safe),
  `append_int(value, base)` (10 decimal, 16 lowercase two's-complement hex;
  other bases abort), `to_string`, `equals`.
* Buffers double on growth under the 64 MiB cap and are shared by handle.
  `bytes` does not convert to `dynamic`.

## Rnd_O

```paper
<IMPORT>Rnd_O<IMPORT>

string buffer = alloc(64);
dynamic roll = rnd(1, 6, buffer);       // integer in [1, 6]
dynamic ratio = rnd(0.0, 1.0, buffer);  // double in [0.0, 1.0]
print("roll: " + buffer);               // text form is written to the buffer
```

`dynamic rnd(dynamic min, dynamic max, dynamic* buffer)`:

* Integer-tagged bounds (bool/char/int) → inclusive integer; any double bound →
  double in `[min, max]`. `min > max` is a runtime error.
* `buffer` must be writable and ≥64 bytes; never pass a literal.

## Vector

```paper
<IMPORT>Vector<IMPORT>

Vector<int> values;
values[0] = 5;
values.append(10);
values[2] = 20;
print(values.length());   // 3
print(values[1]);         // 10
```

* `Vector<T> v;` allocates an empty vector; `T` is any scalar-sized type
  (integers, bool, char, floats, strings, `dynamic`, `file`, `bytes`, pointers,
  nested vectors, or struct/class handles). Element size must be 1..16 bytes.
  `Vector<Struct>` stores shared 8-byte handles and is exported as
  `Vector<Name>`.
* `v[i]` reads/writes one element; the index must be an integer. Reads out of
  range abort; writes grow the vector and zero-fill the gap.
* `v.append(x)` converts `x` to `T`; `v.length()` returns `int64`.
* Reference handle: assignment and argument passing share storage, so appends
  through a parameter are visible to the caller.
* Bounds are checked by the runtime. No insert/remove/clear, no literals.
* Growth is capped by the 64 MiB allocation limit and memory is never freed.

## Inline assembly

```paper
<IMPORT>assembly<IMPORT>          // lowercase

function<void> eax() {
    inline__asm__(
        mov eax, 1
        leave
        ret
    );
};
```

* Body is raw Intel-syntax text between balanced parentheses, trimmed and
  emitted verbatim in the current function. No operand constraints, clobbers, or
  save/restore.
* Runs in the live frame: `rbp`/`rsp`, stack alignment and register effects are
  the author's responsibility. Locals are reloaded from stack slots between
  statements.
* Labels/directives are emitted as-is — use unique local labels.
* Requires the `assembly` import; empty bodies are rejected; `inline__asm__(`
  is reserved as a name.
* Inline assembly works in libraries too; the raw instructions go into the
  library object.

## C interoperability

C works in executables **and** libraries. A generated C bridge is compiled with
`g++ -x c -std=gnu11 -O2 -c` and linked (or merged into the library object); if
the unit declares no C function, no bridge is generated.

```paper
<IMPORT>MainLib<IMPORT>
<C_IMPORT>stdio.h<C_IMPORT>
<C_IMPORT>math.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<double> sqrt(double: value);      // bind existing C symbol

__C__function<void> hello() {                   // embed a real C body
    printf("hello\n");
}

function<int> main() {
    hello();
    print(sqrt(9.0));
    return 0;
};
```

* `<C_IMPORT>header<C_IMPORT>` adds an include to the generated bridge;
  `<C_LIB>name<C_LIB>` adds `-lname` (a value starting `-` passes through, e.g.
  `<C_LIB>-l:libX11.so.6<C_LIB>`).
* `__C__function<T> name(params)` with `{ ... }` is an embedded C body — real C
  syntax with C semicolons and comments. Braces inside strings/chars/comments do
  not terminate it.
* A body-less declaration ending in `;` binds an existing C symbol; the imported
  header must prototype it.
* The rest of the signature is Paper syntax (`TYPE: name` parameters), and the
  function is callable from Paper with normal type checking.
* Type mapping: `void`, `bool`, `char`, `int8..int64`/`int`, `float`, `double`,
  `string` → `char*`, `T*` → `void*`.
* `dynamic`, `file`, `Vector<T>`, `wstring`, `strutf16` and structs are rejected
  in C signatures. `void*: 0` is null. Function-pointer parameters/returns are
  not supported.
* Calls go through a generated wrapper (`paper_cwrap_<prefix>_<name>`) that
  receives Paper ABI words and converts to the declared C types, so >6
  arguments, floats/doubles and pointers work. C functions are private to their
  compilation unit and are never exported by library metadata — expose them
  through Paper wrapper functions.
* Avoid names already declared by the included headers (do not define
  `printf`). C `main` is rejected.
* `__C__function` is reserved as a top-level declaration keyword.
* Extra driver flags: `--c-include <dir>`, `--c-flag <flag>`, `--c-link <flag>`.
  `paper check`/`paper asm` validate C signatures but do not compile the bridge.

### C inside a library

`paper compile --library` compiles the bridge and merges it into the library
object with `ld -r`. The single `.o` holds the Paper functions, wrappers and
embedded C bodies. Wrapper symbols are prefixed with the library name
(`paper_cwrap_<Library>_<name>`), so two libraries may wrap the same C symbol.
Every `<C_LIB>` is recorded as a `clib` metadata line; a consumer importing the
library gets the `-l` flags automatically and never needs the header:

```paper
// cmathlib.paper -> /lib/paper/cmathlib.o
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

`--c-include` and `--c-flag` also apply to `paper compile --library`.

## Libraries (.o)

```sh
./paper compile mathlib.paper --library            # -> /lib/paper/mathlib.o
./paper compile mathlib.paper --library -o Math.o  # bare -o also uses the store
./paper compile mathlib.paper --library -o /tmp/mathlib.o
PAPER_LIBDIR=/tmp/paper-libs ./paper compile mathlib.paper --library
PAPER_LIBDIR=/tmp/paper-libs ./paper run app.paper
```

```paper
<IMPORT>mathlib<IMPORT>       // basename without .o, a valid Paper identifier
```

* The output basename without `.o` is the import name and must be a valid Paper
  identifier; built-in names are reserved. `.o` is appended if omitted.
* Default output is `/lib/paper/<input-basename>.o`; a bare `-o Name.o` also
  goes to the library directory, while an `-o` path containing a directory is
  an explicit override. `PAPER_LIBDIR` changes the store for output and search.
* Library mode rejects `main` and allows zero exported functions. Top-level
  statements are still rejected.
* Every non-builtin user function is exported; there is no private visibility,
  namespacing, symbol versioning or cyclic dependency support.
* Imported functions are registered with their real signatures and are
  type-checked; name clashes with user/runtime/imported names are errors.
* Dependencies resolve recursively and link transitively; only direct imports
  are visible in source.
* `paper check file.paper --library` type-checks without requiring `main`;
  `paper asm file.paper --library` prints the library assembly including the
  `.paper_exports` metadata.
* Building, exporting and consuming libraries (naming, output paths, structs,
  methods, C bridges, dependency chains, metadata verification) is covered by
  the `paper-library` skill and its references.
* The object does not link the runtime; runtime symbols stay undefined until a
  consumer links the executable.

### Search order

`<name>.o` is searched in `PAPER_LIBDIR` (default `/lib/paper`), the importing
source/object directory, the current directory, then `PAPER_LIBPATH` (colon
separated). The resolver recursively loads dependencies, rejects cycles and
name mismatches, and records every canonical object path for the final link.

### Metadata (`.paper_exports`)

A normal ELF64 relocatable object with a non-alloc PROGBITS section read by the
compiler itself; no `nm`/`objcopy`/linker script. Text format:

```text
paperlib 2
name mathlib
import MainLib
import Vector
const MAX_TOKENS int64 4096
const PREFIX string 70617065723a
fn add int64 int64,int64
fn join string string,string
fn sum int64 Vector<int64>
fn node_total int64 Vector<Node>
struct Vec2 struct 16 x:int64:0,y:int64:8
struct Counter class 8 value:int64:0:private
method Counter add int64 int64
method Counter get int64
clib m
```

* `name <LibraryName>` must match the import name.
* `import <ImportedName>` records direct imports.
* `const <name> <type> <value>` exports a compile-time constant (`paperlib 2`).
  Values are decimal for bool/char/integers, `0x`+16 hex digits for double, hex
  bytes for string (`-` = empty). Consumers inline them; no symbol exists.
* `fn <name> <return-type> [<param-type>,...]` records every exported function.
* `struct <Name> <struct|class> <size> <field>:<type>:<offset>[:private][,...]`
  records the final layout in declaration order (including field privacy).
* `method <Struct> <name> <return-type> [<p1>,<p2>,...]` omits the hidden `this`.
* `clib <name>` records a `<C_LIB>` the consumer must add to its link line.
* Type names use the language spellings (`int64`, `Vector<int64>`, `bytes`,
  `Vector<Node>`, `string*`, `dynamic`, ...). Unknown keys, duplicate
  struct/method/constant names, bad sizes and out-of-bounds offsets are hard
  errors. Version 1 is still read (without constants); objects must be rebuilt
  when the metadata version changes.
* Struct field types and method signatures are resolved in a post-pass, so a
  struct may name another struct declared later in the same object.
* Imported structs are installed before consumer checking and marked imported:
  layout is authoritative and never recomputed. A library struct colliding with
  a consumer struct is a compile error. Imported fields keep their recorded
  privacy; imported methods are callable (method privacy is not exported).
  Field defaults are not exported, so an imported struct starts zeroed.

## Bundled libraries

### `math` — pure-Paper math

`math/math.paper` is written entirely in Paper (no `<C_IMPORT>`, no libm).
`./install.sh` compiles it to `/lib/paper/math.o`; import as
`<IMPORT>math<IMPORT>`.

| Function | Result |
|---|---|
| `math_abs(int64)` | absolute value |
| `math_imin` / `math_imax(int64, int64)` | integer minimum / maximum |
| `math_clamp(int64 v, int64 lo, int64 hi)` | clamp into `[lo, hi]` |
| `math_sign(int64)` | `-1`, `0` or `1` |
| `math_is_even(int64)` | `bool` |
| `math_gcd` / `math_lcm(int64, int64)` | Euclidean gcd, least common multiple |
| `math_ipow(int64 base, int64 exp)` | exponentiation by squaring; negative exponents return 1 |
| `math_isqrt(int64)` | largest `r` with `r*r <= n`, exact integer arithmetic |
| `math_log2(int64)` | floor of log2, `-1` for `n <= 0` |
| `math_fabs` / `math_fmin` / `math_fmax(double)` | double variants |
| `math_sqrt(double)` | Newton's method; returns 0 for `x <= 0` |
| `math_trunc` / `math_floor` / `math_ceil` / `math_round(double)` | rounding, half away from zero |
| `math_fmod(double x, double y)` | `x - trunc(x/y)*y` |
| `math_lerp(double a, double b, double t)` | `a + (b - a) * t` |
| `math_deg2rad` / `math_rad2deg(double)` | angle conversion |
| `math_hypot(double a, double b)` | `sqrt(a*a + b*b)` without intermediate overflow |

Every function is exported, so the `math_` prefix keeps the library from
colliding with consumer functions (collision is a hard `duplicate function`
error). Two documented limits: `math_sqrt` returns 0 for negative input because
Paper has no NaN and `0.0 / 0.0` traps; `math_fmod` is accurate only while
`x / y` fits in `int64` because `%` is integer-only. `sin`/`cos`/`pow` are
omitted for the same reason.

### `StringMath` — byte-string class

`StringMath/StringMath.paper` installs as `/lib/paper/StringMath.o`. The API is
a class, so instantiate it; every method takes a `string*` and the result is a
byte or a fresh string.

| Method | Result |
|---|---|
| `char str_get_pos(string* string, int64 pos)` | byte at `pos`; `'\0'` when negative or past the end |
| `string substr(string* string, int start, int end)` | fresh copy of half-open `[start, end)`, both ends clamped to `[0, length]`; `end <= start` is empty |
| `int str_find(string* str, char c)` | index of the first byte equal to `c`, `-1` when absent |

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StringMath<IMPORT>

function<int> main() {
    strmath m;
    string text = "the quick brown fox";
    print(int: m.str_get_pos(text, 4));   // 113 ('q')
    print(m.substr(text, 10, 15));        // brown
    print(m.str_find(text, 'f'));         // 16
    print(m.str_find(text, 'z'));         // -1
    return 0;
};
```

* Positions are byte offsets into NUL-terminated UTF-8, not code points; a
  position can land inside a multi-byte sequence.
* Paper cannot index a `string*` or write into an `alloc` buffer, so two
  embedded C helpers (`strmath_char_at`, `strmath_copy_range`) do those two
  operations. They are absent from metadata; the consumer needs no header and
  the object records no `clib`.
* A null `string*` aborts in `strlen` with exit 1 and the diagnostic
  `paper runtime error: strlen: null string`.
* The class has no fields; metadata records `struct strmath class 8`, so
  `strmath m;` allocates a valid zeroed handle.

### `PaperWindow` — X11 window wrapper

`PaperWindow/PaperWindow.paper` wraps Xlib and installs as
`/lib/paper/PaperWindow.o`. It is the end-to-end proof of exported structs and
methods: the consumer declares `PaperWindow` and `Mouse` using only the object's
metadata. It links `<C_LIB>-l:libX11.so.6<C_LIB>` (recorded as `clib` metadata,
so no `libX11.so` developer symlink is needed).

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
    while (window.Poll()) {
        window.GetMouseWithinWindow(mouse);
        print(mouse.x);
        print(mouse.y);
        break;                 // real code keeps a cap or an event condition
    }
    window.Close();
    return 0;
};
```

| Member | Signature | Behaviour |
|---|---|---|
| `init` | `bool init(int w, int h, string title)` | Opens the default display, creates the window, selects `StructureNotifyMask \| ButtonPressMask` (`131076`), maps and flushes. False when there is no display. |
| `GetMouseWithinWindow` | `void GetMouseWithinWindow(Mouse* mouse)` | Runs `XQueryPointer` through an embedded C body that packs x/y into one word; writes the struct fields. |
| `Poll` | `bool Poll()` | Drains queued events without blocking; false after `DestroyNotify` or without a display. |
| `Close` | `void Close()` | Destroys the window, closes the display, clears the handle; idempotent. |

`struct Mouse { int x; int y; }` is exported alongside the class.
`examples/paperwindow.paper` caps the polling loop from `argv[1]` and exits 1
with a message when no display exists, so it builds and runs headless.

## Paper-hosted runtime

`runtime/` re-implements the runtime in Paper:

```sh
make runtime                       # rebuild runtime/paper_runtime.o
./paper run app.paper              # uses the default runtime object
./paper run app.paper --runtime runtime/paper_runtime.o
```

`MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper` and `Vector.paper` are pure
Paper plus `inline__asm__` Linux x86-64 syscalls (`read`, `write`, `open`,
`close`, `lseek`, `fstat`, `mmap`, `exit`, `execve`, `fork`, `pipe`, `wait4`,
`ioctl`) with no `<C_IMPORT>`. They keep the exact `paper_print`,
`paper_alloc`, `paper_strlen`, `paper_vec_*`, `paper_file_*`, `paper_bytes_*`,
`paper_args_create`, `paper_rnd`, `paper_parse_*` and `paper_sys_*` symbols and
fail-closed error text. They are compiled with `--runtime-symbols` (asm names
`paper_<name>`) and merged with `ld -r` by `runtime/build.sh`. Byte/tag work
uses inline assembly; inline-assembly shims preserve the two-word dynamic
return. The merged runtime object is written next to the compiler and linked
by default; `--runtime`/`PAPER_RUNTIME` select another object. `make test`
builds the same runtime and runs a representative slice. Known gaps: the
runtime does not free, `%g` uses six significant digits, and `parse_int`
rejects `"-9223372036854775808"`. Embedded C output keeps program order because
the generated bridge makes C `stdout`/`stderr` unbuffered.

## install.sh

`./install.sh` builds the compiler, installs it to `/bin/paper`, and compiles
every `math/*.paper`, `libs/*.paper`, `PaperWindow/*.paper` and
`StringMath/*.paper` into `/lib/paper`. It also builds the four runtime sources
with `--runtime-symbols` and installs the merged object as
`/lib/paper/paper_runtime.o` (failure keeps only the C++ runtime).
`PAPER_BINDIR` and `PAPER_LIBDIR` override the destinations; each step retries
through `sudo` only when the direct write is refused.
