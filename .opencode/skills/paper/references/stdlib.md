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
| `read_line` | `string read_line()` | Reads one unbounded stdin line into a fresh string, strips trailing CR/LF, returns `""` at EOF. No caller buffer. |
| `getch` | `void getch(char* buffer)` | Reads one byte. Raw mode on a TTY (terminal restored after); EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed heap allocation, 1..67108864 bytes; aborts on bad size/OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length. |
| `str` | `string str(dynamic value)` | Printable text: bools, integers, `%g` doubles, strings, chars, wide strings as UTF-8; backs implicit `string + value`. |
| `string_find` | `int64 string_find(string text, string needle)` | First byte index of `needle`, `-1` absent; empty needle → 0. |
| `string_contains` | `bool string_contains(string text, string needle)` | Substring test; empty needle → true. |
| `string_starts_with` / `string_ends_with` | `bool string_starts_with(string text, string prefix)` / `bool string_ends_with(string text, string suffix)` | Byte prefix/suffix tests; empty → true. |
| `string_slice` | `string string_slice(string text, int64 start, int64 end)` | Byte range `[start, end)`, clamped; empty when `end <= start`; may split UTF-8. |
| `string_trim` | `string string_trim(string text)` | Strips leading/trailing ASCII whitespace. |
| `string_split` | `Vector<string> string_split(string text, string separator)` | Splits on every non-overlapping separator, keeping empty pieces; empty separator yields one whole-text piece. Requires `<IMPORT>Vector<IMPORT>`; a missing import is a compile error. |
| `string_join` | `string string_join(Vector<string> parts, string separator)` | Joins elements with `separator`; empty vector yields `""`. Requires `<IMPORT>Vector<IMPORT>`. |
| `string_replace` | `string string_replace(string text, string from, string to)` | Replaces every non-overlapping `from` with `to`; empty `from` yields a copy. |
| `panic` | `void panic(string message)` | Prints `paper runtime error: <message>` plus the current source location, then exits 1. |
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
| `read_all` | `bytes handle.read_all()` / `bytes file.read_all(file handle)` | Whole file, binary-safe; empty file → empty bytes; >67108864 bytes aborts. |
| `write_bytes` | `file handle.write_bytes(bytes data)` | Truncates and writes raw bytes, returns the handle. |
| `append_bytes` | `file handle.append_bytes(bytes data)` | Appends raw bytes, returns the handle. |

* `file.open` is a static constructor; the rest are methods. Chaining works:
  `file.open("x.log").write("ready");`. `file.size(handle)` is also accepted as
  a static-style call.
* A zero handle is not open — using it is a runtime error.
* Each op opens and closes the path, so text written by `append` is visible to
  `read` in the same program.
* Formatting matches `print` (strings, numbers, chars, bools, wide strings).
* Random access uses `fseek`/`fread`/`fwrite`; `read_at`/`read_all`/
  `write_bytes`/`append_bytes` are binary-safe.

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
* `sys.sleep(ms)` sleeps for at least `ms` milliseconds; negative values abort.
* `sys.exit(code)` exits immediately with `code & 0xFF` as the status.
* `sys.time()` returns seconds since the Unix epoch. `sys.millis()` and
  `sys.nanos()` return monotonic `CLOCK_MONOTONIC` values for profiling and
  benchmark timing.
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
* `v.pop()` discards the last element; popping an empty vector is a runtime
  error (`paper runtime error: Vector: pop from an empty vector`). `v.clear()`
  drops every element and keeps the same handle. Both return `void`.
* `v.insert(index, value)` inserts before `index` (`0..length`) and shifts
  right; `v.remove(index)` deletes one element and shifts left. Both return
  `void`; invalid indices abort with `Vector: insert index out of range` /
  `Vector: remove index out of range`. `v.reverse()` reverses in place.
* Reference handle: assignment and argument passing share storage, so appends
  through a parameter are visible to the caller.
* Bounds are checked by the runtime. No vector literals.
* Growth is capped by the 64 MiB allocation limit and memory is never freed.

## Maps

```paper
<IMPORT>Maps<IMPORT>

Map<string,int> counts = {"Hello": 3, "String": 5};
print(counts["Hello"]);          // 3
counts["Extra"] = 7;
counts["Extra"] += 1;            // compound assignment
print(counts.find("String"));    // insertion-order index
print(counts.has("nope"));       // false
print(counts.get("Extra"));      // 8
print(counts.length());          // 3

Map<dynamic,float> mixed = {"hello": 5, 1: 2, 3.0: 4};
```

* `Map<K,V> m;` allocates an empty map; a literal needs a `Map<K,V>` target
  type (initializer, assignment, `return`, struct field default, call/method
  argument). `{}` is the empty literal; a duplicate key keeps the last value.
* Keys: bool, char, integer types, `float`, `double`, `string`, `dynamic`.
  String keys compare by content; dynamic keys compare by tag with string
  payloads by content; float/double keys compare raw bits. Key size 1..16.
* Values: any 1..16-byte type, including `dynamic`, `bytes`, vectors, pointers
  and struct/class handles; a nested `Map` value stores the inner handle.
* `m[key]` reads a value; a missing key reads the zero value of `V` (`0`,
  `false`, `""`, zeroed bytes) and does not insert. `m[key] = value` writes.
* Methods: `find(key)` → insertion-order entry index or `-1`; `get(key)` → value
  (zero when absent); `has(key)` → `bool`; `set(key, value)` → void;
  `length()` → `int64`.
* Reference handle: assignment, arguments and returns share storage.
* Runtime symbols: `paper_map_create`, `paper_map_set`, `paper_map_value`,
  `paper_map_find`, `paper_map_has`, `paper_map_length`, `paper_map_key_at` in
  `runtime/Maps.paper`; FNV-1a hashing, open-addressed index, insertion-ordered
  entries, index doubling near 75% load.
* `for (K key in map)` iterates keys in insertion order. No delete/clear.
  Missing reads do not insert. Maps are never freed.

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
* Public user functions and public namespace members are exported; `private`
  members and private types are omitted. There is no per-symbol export; selective
  imports filter namespace subtrees. No symbol versioning or cyclic dependencies.
  Namespaced declarations export qualified names (`ns.fn`, `ns.Type`) and
  mangled symbols.
* Imported functions are registered under their exported names with real
  signatures; name clashes with user/runtime/imported names are errors.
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
fn total int64 Map<string,int64>
fn nslib.add_seed int64 int64
struct Vec2 struct 16 x:int64:0,y:int64:8
struct Counter class 8 value:int64:0:private
struct nslib.pair struct 16 a:int64:0,b:int64:8
struct Table struct 8 counts:Map<string,int64>:0
method Counter add int64 int64
method Counter get int64
method nslib.pair total int64
clib m
```

* `name <LibraryName>` must match the import name.
* `import <ImportedName>` records direct imports.
* `const <name> <type> <value>` exports a compile-time constant (`paperlib 2`).
  Values are decimal for bool/char/integers, `0x`+16 hex digits for double, hex
  bytes for string (`-` = empty). Consumers inline them; no symbol exists.
* `fn <name> <return-type> [<param-type>,...]` records every exported
  function once; namespaced names are qualified (`fn nslib.add_seed ...`).
  Method implementations are not emitted as global `fn` entries. Private
  namespace functions are omitted.
* `const` entries for private namespace constants are omitted.
* `struct <Name> <struct|class> <size> <field>:<type>:<offset>[:private][,...]`
  records the final layout in declaration order (including field privacy).
  Namespaced struct names are qualified (`struct nslib.pair ...`); private
  namespace structs/classes are omitted.
* `method <Struct> <name> <return-type> [<p1>,<p2>,...]` omits the hidden `this`;
  the owner is qualified for a namespaced struct.
* `clib <name>` records a `<C_LIB>` the consumer must add to its link line.
* Type names use the language spellings (`int64`, `Vector<int64>`, `bytes`,
  `Vector<Node>`, `Map<string,int64>`, `ns.Name`, `string*`, `dynamic`, ...). A
  `Map<K,V>` spelling contains a comma, so parameter lists and struct-field
  lists are split only at angle-bracket depth 0. Unknown keys, duplicate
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
| `math.abs(int64)` | absolute value |
| `math.imin` / `math.imax(int64, int64)` | integer minimum / maximum |
| `math.clamp(int64 v, int64 lo, int64 hi)` | clamp into `[lo, hi]` |
| `math.sign(int64)` | `-1`, `0` or `1` |
| `math.is_even(int64)` | `bool` |
| `math.gcd` / `math.lcm(int64, int64)` | Euclidean gcd, least common multiple |
| `math.ipow(int64 base, int64 exp)` | exponentiation by squaring; negative exponents return 1 |
| `math.isqrt(int64)` | largest `r` with `r*r <= n`, exact integer arithmetic |
| `math.log2(int64)` | floor of log2, `-1` for `n <= 0` |
| `math.fabs` / `math.fmin` / `math.fmax(double)` | double variants |
| `math.sqrt(double)` | Newton's method; returns 0 for `x <= 0` |
| `math.trunc` / `math.floor` / `math.ceil` / `math.round(double)` | rounding, half away from zero |
| `math.fmod(double x, double y)` | `x - trunc(x/y)*y` |
| `math.lerp(double a, double b, double t)` | `a + (b - a) * t` |
| `math.deg2rad` / `math.rad2deg(double)` | angle conversion |
| `math.hypot(double a, double b)` | `sqrt(a*a + b*b)` without intermediate overflow |

Every function is exported under the `math` namespace (`namespace math`), so
consumer functions cannot collide with it. Two documented limits:
`math.sqrt` returns 0 for negative input because
Paper has no NaN and `0.0 / 0.0` traps; `math.fmod` is accurate only while
`x / y` fits in `int64` because `%` is integer-only. `sin`/`cos`/`pow` are
omitted for the same reason.

### `StringMath` — byte-string class

`StringMath/StringMath.paper` installs as `/lib/paper/StringMath.o`. The API is
class `strmath` inside `namespace StringMath`, so declare
`StringMath.strmath m;`; every method takes a `string*` and the result is a byte
or a fresh string.

| Method | Result |
|---|---|
| `char str_get_pos(string* string, int64 pos)` | byte at `pos`; `'\0'` when negative or past the end |
| `string substr(string* string, int start, int end)` | fresh copy of half-open `[start, end)`, both ends clamped to `[0, length]`; `end <= start` is empty |
| `int str_find(string* str, char c)` | index of the first byte equal to `c`, `-1` when absent |

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StringMath<IMPORT>

function<int> main() {
    StringMath.strmath m;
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
* The class has no fields; metadata records `struct StringMath.strmath class 8`, so
  `StringMath.strmath m;` allocates a valid zeroed handle.

### `Threads` — pthread class library

`Threads/Threads.paper` installs as `/lib/paper/Threads.o` (separate from the
runtime) and links pthreads through embedded C. Import it and use
`Threads.Thread`:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Threads<IMPORT>

function<void> worker() {
    print("worker");
};

function<int> main() {
    Threads.Thread t;
    int rc = t.start(worker);   // 0 success, -1 spawn, -2 running, -3 null
    t.lock();                   // join; blocks until worker returns
    print(t.isRunning());       // false
    return 0;
};
```

| Method | Result |
|---|---|
| `int start(void* entry)` | spawn pthread running a bare `function<void>()` name |
| `int startArg(void* entry, void* arg)` | spawn pthread running `function<void>(void*)` with `arg` (zero-parameter entries ignore it) |
| `void lock()` | join and reap the thread; no-op when not running |
| `void stop()` | `pthread_cancel` + detach, no wait; cancellation is best-effort |
| `bool isRunning()` | true while a non-zero handle is stored |

* Metadata records `struct Threads.Thread class 8 handle:int64:0`, the four
  qualified methods and `clib pthread`, so consumers link `-lpthread`.
* No mutex/atomic/condition-variable or thread-local API. The allocator is safe
  to call concurrently; shared Paper data is not synchronized. Calling `lock()`
  from the thread itself deadlocks.

### `PaperWindow` — X11 window wrapper

`PaperWindow/PaperWindow.paper` wraps Xlib and installs as
`/lib/paper/PaperWindow.o`. It is the end-to-end proof of exported structs and
methods: the consumer declares `PaperWindow.Window` and `PaperWindow.Mouse` using only
the object's metadata. It links `<C_LIB>-l:libX11.so.6<C_LIB>` (recorded as `clib` metadata,
so no `libX11.so` developer symlink is needed).

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>PaperWindow<IMPORT>

function<int> main() {
    PaperWindow.Window window;
    if (!window.init(800, 600, "PaperWindow")) {
        print("no display");
        return 1;
    }

    PaperWindow.Mouse mouse;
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

`MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper`, `Vector.paper` and
`Maps.paper` are pure Paper plus `inline__asm__` Linux x86-64 syscalls (`read`,
`write`, `open`, `close`, `lseek`, `fstat`, `mmap`, `exit`, `execve`, `fork`,
`pipe`, `wait4`, `ioctl`) with no `<C_IMPORT>`. They keep the exact
`paper_print`, `paper_alloc`, `paper_strlen`, `paper_vec_*`, `paper_map_*`,
`paper_file_*`, `paper_bytes_*`, `paper_args_create`, `paper_rnd`,
`paper_parse_*` and `paper_sys_*` symbols and fail-closed error text. They are
compiled with `--runtime-symbols` (asm names `paper_<name>`) and merged with
`ld -r` by `runtime/build.sh`. Byte/tag work uses inline assembly;
inline-assembly shims preserve the two-word dynamic return. The merged runtime
object is written next to the compiler and linked by default;
`--runtime`/`PAPER_RUNTIME` select another object. `make test` builds the same
runtime and runs a representative slice. Known gaps: the
runtime does not free, `%g` uses six significant digits, and `parse_int`
rejects `"-9223372036854775808"`. Embedded C output keeps program order because
the generated bridge makes C `stdout`/`stderr` unbuffered.

## install.sh

`./install.sh` builds the compiler, installs it to `/bin/paper`, and compiles
every `math/*.paper`, `libs/*.paper`, `PaperWindow/*.paper`,
`StringMath/*.paper` and `Threads/*.paper` into `/lib/paper`. It also builds the
four runtime sources
with `--runtime-symbols` and installs the merged object as
`/lib/paper/paper_runtime.o`. The runtime step is best-effort: a failed compile
or `ld -r` prints the failure and leaves no runtime object installed while the
compiler itself still installs.

`PAPER_BINDIR` and `PAPER_LIBDIR` override the destinations; each step retries
through `sudo` only when the direct write is refused.
