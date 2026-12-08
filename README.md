# Paper

Paper is a statically typed, compiled programming language. The 2.0.0 compiler
and runtime are written in Paper; generated programs are native x86-64 Linux
executables.
The compiler (`./paper`) lexes, parses, type-checks and emits x86-64 assembly
(GNU `as`, Intel syntax), then links the program together with a small runtime
object that implements **MainLib**, **StdFileIO**, **Rnd_O**, **Sys**,
**Vector** and **Maps**.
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
make                      # build ./paper and ./paper_runtime.o
./paper run examples/hello.paper
./paper build examples/fibonacci.paper -o fib && ./fib
./paper run examples/args.paper -- one two
./paper run examples/inline_asm.paper
./paper run examples/c_ffi.paper
./paper run examples/math.paper
./paper run examples/structs.paper
./paper run examples/threads.paper
./paper run examples/paperwindow.paper -- 5
./paper compile examples/library/mathlib.paper --library
./paper run examples/library/app.paper
./paper asm examples/hello.paper | head -40
./paper check examples/tour.paper
./benchmarks/run.sh                # PaperDB vs C++ -O3
make compiler             # same target: rebuild the compiler and runtime
PAPER_BIN=./paper ./tests/run.sh
make runtime              # rebuild runtime/paper_runtime.o explicitly
make test                 # end-to-end cases against ./paper
```

`tests/differential.sh ./paper src/bootstrap/paper` compares assembly and
metadata byte-for-byte, then compares stdout, stderr and exit status for every
test case, error case, library and consumer. `src/README.md` records the
three-stage bootstrap, timings, decisions and known gaps.

`examples/README.md` indexes every example, the supported `main` signatures and
argv usage. `docs.html` is a complete, self-contained language reference you can
open in a browser.

`./install.sh` builds the compiler, installs it to `/bin/paper`, compiles
every bundled library into `/lib/paper`, and installs the default
`paper_runtime.o` both in `/lib/paper` and next to the compiler (the driver
prefers that copy). `PAPER_BINDIR` and `PAPER_LIBDIR` override both locations:

```sh
./install.sh
```

Requirements: Linux x86-64, `g++` + GNU `as` on `PATH` at compile time (the
driver assembles the emitted `.s` and links the runtime object), and libc for
generated programs. A clean checkout needs no compiler: `make` downloads a checksummed bootstrap
seed from the `bootstrap-2.0.1` GitHub release into `src/bootstrap/` when
`./paper`, a local seed and a `paper` on `PATH` are all absent. Offline builds
can place one in `src/bootstrap/paper` or set `PAPER=...`; mirrors can set
`PAPER_BOOTSTRAP_URL`. `PAPER_BOOTSTRAP_FORCE=1` makes the build fetch the
verified seed instead of using a compiler on `PATH` (used by the clean-checkout
test and CI).
Set `PAPER_CXX` to use a different linker driver.

## Commands

| Command | Meaning |
|---|---|
| `paper build <file.paper> [-o <output>] [--keep]` | Compile to an executable. Default output is the input basename without `.paper`. `--keep` retains the emitted `.s` in the temp directory. |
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

Built-in libraries are `MainLib`, `StdFileIO`, `Rnd_O`, `Sys`, `Vector`, `Maps`
and `assembly`. Each import makes its functions/types visible; using a library
name without the import is a compile error with a hint. Imports may appear
anywhere at top level or inside a namespace block (still file-scoped).
`<IMPORT>lib.Space<IMPORT>` imports only the `Space` namespace subtree. The
runtime is a Paper object (`paper_runtime.o`) linked into every executable; a
library object leaves runtime symbols undefined until its consumer links it.
`--runtime <object>` selects another runtime object (see
[Runtime](#runtime)).

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StdFileIO<IMPORT>
<IMPORT>Rnd_O<IMPORT>
<IMPORT>Sys<IMPORT>
<IMPORT>Vector<IMPORT>
<IMPORT>Maps<IMPORT>
```

* `MainLib` — `print`, `eprint`, `input`, `read_line`, `getch`, `alloc`,
  `strlen`, `str`, `string_find`, `string_contains`, `string_starts_with`,
  `string_ends_with`, `string_slice`, `string_trim`, `string_split`,
  `string_join`, `string_replace`, `panic`,
  `parse_int`, `parse_float`, `bytes_alloc`, `bytes_from_string`.
* `StdFileIO` — the `file` type, `file.open`, and the `append` / `write` /
  `read` / `size` / `read_at` / `read_all` / `write_bytes` / `append_bytes`
  methods.
* `Rnd_O` — `rnd`.
* `Sys` — `sys.run`, `sys.run_capture`, `sys.env`, `sys.sleep`, `sys.exit`,
  `sys.time`, `sys.millis`, `sys.nanos`.
* `Vector` — the `Vector<T>` type with `append`, `insert`, `remove`, `pop`,
  `clear`, `reverse`, `length` and indexing.
* `Maps` — the `Map<K,V>` type with literals, indexing, `find`, `get`, `has`,
  `set` and `length`.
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
* The seven built-in library names (`MainLib`, `StdFileIO`, `Rnd_O`, `Sys`,
  `Vector`, `Maps`, `assembly`) are reserved and cannot be shadowed by a `.o`
  file.
* Public functions and public namespace members are exported; `private`
  namespace members and private types are omitted. `namespace Name` groups
  exports as `Name.fn`/`Name.Type`. A consumer can import the whole library or
  one namespace subtree with `<IMPORT>lib.Name<IMPORT>`; imported names stay
  qualified.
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
  hidden `this` (`method PaperWindow.Window init bool int64,int64,string`).
  Names may be namespace-qualified; methods are not emitted as global `fn`
  entries. Imported structs can be declared, read, written, passed as `T*` and
  used to call methods; a library struct that collides with a consumer struct
  is an error.
* Namespaced exports use qualified names in `fn`/`const`/`struct`/`method`
  lines (`fn math.abs int64 int64`), and the consumer mangles dots to
  underscores for symbols (`paper_fn_math_abs`, `paper_m_ns_T_m`). Private
  namespace members are omitted, and `<IMPORT>lib.Name<IMPORT>` installs only
  that namespace subtree.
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
    print(math.isqrt(144));      // 12
    print(math.gcd(1071, 462));  // 21
    print(math.sqrt(2.0));       // 1.41421
    return 0;
};
```

Functions live in `namespace math`, so they cannot collide with consumer
functions; callers write `math.abs`, `math.sqrt`, and so on.

| Function | Result |
|---|---|
| `math.abs(int64)` | absolute value |
| `math.imin` / `math.imax(int64, int64)` | integer minimum / maximum |
| `math.clamp(int64, lo, hi)` | clamp into `[lo, hi]` |
| `math.sign(int64)` | `-1`, `0` or `1` |
| `math.is_even(int64)` | `bool` |
| `math.gcd` / `math.lcm(int64, int64)` | Euclidean gcd, least common multiple |
| `math.ipow(int64, int64)` | exponentiation by squaring; negative exponents return 1 |
| `math.isqrt(int64)` | largest `r` with `r*r <= n`, exact integer arithmetic |
| `math.log2(int64)` | floor of log2, `-1` for `n <= 0` |
| `math.fabs` / `math.fmin` / `math.fmax(double)` | double variants |
| `math.sqrt(double)` | Newton's method; returns 0 for `x <= 0` |
| `math.trunc` / `math.floor` / `math.ceil` / `math.round(double)` | rounding, half away from zero |
| `math.fmod(double, double)` | `x - trunc(x/y)*y` |
| `math.lerp(a, b, t)` | `a + (b - a) * t` |
| `math.deg2rad` / `math.rad2deg(double)` | angle conversion |
| `math.hypot(double, double)` | `sqrt(a*a + b*b)` without intermediate overflow |

Two limits are deliberate and documented in the source:

* `math.sqrt` returns `0` for negative input, because Paper has no NaN and
  `0.0 / 0.0` traps at runtime.
* `math.fmod` is only accurate while `x / y` fits in `int64`. Paper's `%` is
  integer-only, so range reduction past that bound cannot be expressed. This is
  also why there is no `sin`/`cos`/`pow` here: they need accurate range
  reduction and `log`/`exp`, which the language cannot currently write without
  lying about precision.

### Bundled StringMath library

`StringMath/StringMath.paper` is a byte-string library exported as class
`strmath` inside `namespace StringMath`, and compiled by `./install.sh` into
`/lib/paper/StringMath.o`. Consumers declare `StringMath.strmath`.
Paper cannot index a `string*` or write a byte into an `alloc` buffer, so two
small embedded C helpers do exactly those two operations; length, clamping and
the search loop stay in Paper, and the consumer never sees the helpers.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StringMath<IMPORT>

function<int> main() {
    StringMath.strmath m;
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
multi-byte sequence. The class must be instantiated (`StringMath.strmath m;`)
because Paper has no static methods. A null `string*` is a runtime error via
`strlen`.

### Bundled Threads library

`Threads/Threads.paper` is a separate compiled library (not part of the
runtime) that wraps pthreads in class `Threads.Thread`, compiled by
`./install.sh` into `/lib/paper/Threads.o`. Import it and pass a zero-argument
`function<void>` by name:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Threads<IMPORT>

function<void> worker() {
    print("worker running");
};

function<int> main() {
    Threads.Thread t;
    print(t.start(worker));   // 0
    t.lock();                 // waits until worker returns
    print(t.isRunning());     // false
    return 0;
};
```

* `start(entry)` spawns a pthread and stores its handle. Returns `0` on success,
  `-1` if `pthread_create` fails, `-2` if a thread is already running, `-3` for
  a null entry.
* `lock()` joins and reaps the running thread, blocking until it returns; it is
  a no-op when nothing is running. Calling `lock()` from inside the thread on
  itself deadlocks.
* `stop()` requests `pthread_cancel`, detaches, and returns without waiting.
  Cancellation is best-effort: raw Paper syscalls and tight loops may not reach
  a cancellation point, so the thread can outlive the call until the process
  exits.
* `startArg(entry, arg)` is the context form: the entry must be
  `function<void>(void*)`, and callers cast a struct handle to `void*` and cast
  it back to `Type*` inside the worker.
* `isRunning()` is true while a handle is stored.
* No mutex, condition variable, atomic or thread-local API. The allocator is
  mmap-based and safe to call concurrently, but shared Paper data is not
  synchronized: keep threads independent or join before touching shared state.
* The C bridge is merged into `Threads.o`; its metadata records `clib pthread`,
  so consumers link `-lpthread` automatically. `tests/run.sh` compiles the
  library into the temporary store and checks `tests/libs/threads_consumer`.

### Bundled PaperWindow library

`PaperWindow/PaperWindow.paper` wraps Xlib and is compiled by `./install.sh`
into `/lib/paper/PaperWindow.o`. It is the end-to-end proof of exported structs
and methods: the consumer declares `PaperWindow.Window` and `PaperWindow.Mouse`
using only the object's metadata.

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

### Bundled sockets library

`sockets/sockets.paper` is a Linux x86-64 TCP/UDP, IPv6 and Unix-domain socket
library written entirely in Paper with raw `syscall` instructions; it has no C
interop. `./install.sh` compiles it to `/lib/paper/sockets.o` (and the companion
`sockets/http.paper` to `/lib/paper/http.o`).

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>sockets<IMPORT>

function<int> main() {
    Sockets.Socket server;
    server.tcp();
    server.set_reuse_address(true);
    server.bind("0.0.0.0", 6767);
    server.listen(16);

    while (true) {
        Sockets.Socket client = server.accept();
        if (client.valid() == false) continue;
        client.send_all(client.recv(4096));
        client.close();
    };
    return 0;
};
```

`Sockets.Socket` covers `tcp`/`tcp6`/`udp`/`udp6`/`unix_*`, `connect`,
`connect_any` (dual-stack over all AAAA then A answers), `bind*`, `listen`,
`accept`, `send*`/`recv*`, `shutdown*`, socket options, `poll` helpers,
multicast membership, SOCKS5 and HTTP CONNECT proxies, and SCM_RIGHTS descriptor
passing. DNS is in-library: `/etc/hosts`, search domains and `ndots` from
`/etc/resolv.conf`, CNAME following, and TCP fallback when a UDP answer is
truncated. `Datagram`, `Credentials`, `ReceivedMessage` and `SocketPair` are
exported structs.

`sockets/http.paper` exports `Http.Response`, `Http.get`, `Http.get_at` and
`Http.request_on`; it parses headers, Content-Length, chunked encoding and
binary bodies. It is plain HTTP: TLS is deliberately not implemented, because a
correct TLS stack needs a full cryptography and X.509 layer rather than a socket
wrapper. See `sockets/README.md` for the complete API and the exact scope.

`sockets/build.sh` builds both libraries into `.build/paper-libs` by default,
and `sockets/test.sh` runs the TCP, UDP, IPv6, Unix, DNS, HTTP, proxy,
multicast, descriptor-passing and error-path tests.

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

Extra src/linker controls:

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
| `Map<K,V>` | 8-byte handle to a heap hash map | requires `Maps`; `K` is a bool/char/integer/float/double/string/`dynamic` key |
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
Map<string,int> counts = {"a": 1};
```

* Local variables are zero-initialized unless an initializer is given.
* `dynamic` requires an initializer.
* A `Vector<T>` declaration creates an empty heap vector even without an
  initializer; assigning one vector to another copies the handle (both names
  refer to the same vector). A `Map<K,V>` declaration creates an empty map, and
  a `bytes` declaration starts as an empty non-null buffer for the same reason.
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
* `Map<K,V>` fields and signatures are exported as `Map<K,V>` names; struct
  fields start with an empty map in the consumer, exactly like vectors.

Not supported yet: inheritance, constructors with parameters, static methods,
struct literals, and structs in `dynamic` or C signatures. Struct layouts,
method signatures and compile-time constants are exported to compiled
libraries. Field defaults and method privacy are not, so an imported struct
starts with zeroed fields and its methods are callable.

### Namespaces

```paper
<IMPORT>MainLib<IMPORT>

namespace math {
    const int64 SCALE = 2;

    function<int> twice(int: value) {
        return value * SCALE;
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
    print(math.twice(5));    // 10
    print(math.SCALE);       // 2
    math.pair p;
    p.a = 1;
    p.b = 2;
    print(p.sum());          // 3
    return 0;
};
```

* `namespace Name { ... }` is top level; repeated blocks merge. It may contain
  imports (file-scoped), functions, `const`, structs/classes, C functions and
  nested namespaces. Namespace names cannot be builtin type names, and `sys`
  is reserved.
* Nested namespaces give qualified names of any depth (`A.B.fn`, `A.B.Type`).
  Inside, bare names resolve through the current namespace and ancestors before
  globals.
* `private`/`public` prefix the next declaration, including a nested `private
  namespace` whose members inherit the modifier. Private members are reachable
  only within that namespace subtree and are not exported; public signatures
  cannot reference private types.
* Outside, functions are called `Name.fn(...)`, constants read `Name.CONST`,
  and types spelled `Name.Type` — including `Vector<Name.Type>`,
  `Map<string,Name.Type>`, `Name.Type*` and local declarations.
* Selective imports: `<IMPORT>lib.Name<IMPORT>` installs only namespace `Name`
  (functions, constants, types, methods); a missing namespace and filtered
  builtins are errors.
* Libraries export qualified public names (`nslib.add_seed`, `nslib.SEED`,
  `nslib.pair`); consumers use the same dot syntax. Methods are exported as
  `method` records only, not as global functions.
* Symbols are mangled: `paper_fn_<Name>_<fn>`, `paper_m_<Owner>_<method>` (dots
  become underscores). Runtime-symbol builds keep `paper_<fn>`. Namespaced C
  functions call their plain C symbol through a qualified `paper_cwrap_` wrapper.
* Tests: `tests/cases/namespaces.paper`, `namespaces_nested.paper`,
  `namespace_private.paper`, `namespace_imports.paper`, `namespace_cfunc.paper`
  and `tests/libs/nslib.paper` + `twolib.paper` consumers.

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

for (int i = 0; i < count; i += 1) { ... };  // classic three-clause loop
for (int value in numbers) { ... };          // Vector<int>
for (string key in counts) { ... };          // Map<string,...> keys
```

`if`/`while` conditions must be `bool` (use an explicit cast if needed). The
classic `for` runs its initializer once, checks the condition before each
iteration and runs the step after each body; `continue` jumps to the step and a
declaration in the initializer is scoped to the loop. `for (TYPE name in expr)`
iterates a `Vector<T>` element by element or a `Map<K,V>` by key in insertion
order; `TYPE` must be exactly `T` or `K`. The for-in variable is scoped to the
body. `break`/`continue` are valid only inside loops.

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
  `string` concatenates and allocates a new buffer. Joining a `string` with a
  bool, char, integer, float, double or `dynamic` formats that value first
  (`"n=" + count` works); wide strings still need `str(value)` to convert.
* `str(value)` returns the printable text of a value (same rendering as
  `print` without the newline), including `wstring`/`strutf16` converted to
  UTF-8.
* `dynamic` supports `==`, `!=`, ordering, `+ - * / %` and unary `-` directly;
  the runtime checks tags. Numeric results are int-tagged when both operands are
  integer tags and double-tagged otherwise; `+` also concatenates two strings;
  when one operand is statically `string`, the dynamic value is formatted
  through `str` first.
  `%` requires integers; ordering compares numbers or matching string kinds.
  Other operators require an explicit cast.
* Pointer comparisons support `==` / `!=` on identical pointer types.
* `Vector<T>` indexing (`values[i]`) reads or assigns one element; the index must
  be an integer. Reading past the end is a runtime error; assigning past the end
  grows the vector and zero-fills the gap. `values.append(x)` adds one element at
  the end, `values.length()` returns the element count, `values.pop()` removes
  the last element (an empty vector is a runtime error), `values.clear()`
  removes every element, `values.insert(i, x)` inserts before `i`, and
  `values.remove(i)` deletes element `i`; `values.reverse()` reverses in place.
* `bytes` indexing (`b[i]`) reads or writes one `char`, with the same
  grow-on-write rule. Bytes methods: `length`, `append_char`, `append_string`,
  `append_bytes`, `append_int(value, base)`, `to_string`, `equals`.
* A bare `function<void>()` or `function<void>(void*)` name used as a value
  becomes a `void*` code pointer: `void* entry = worker;`. This is the
  entry-point mechanism for `Threads.Thread.start`/`startArg`; other signatures
  cannot be used as values, and Paper cannot call a `void*` directly. Explicit
  casts between a struct handle and a pointer preserve the address
  (`void*: value`, `Type*: pointer`), which is how a worker receives a context.
* String indexing (`text[i]`) reads one `char` at byte offset `i`; `i` must be
  an integer below `strlen(text)`. An out-of-range read aborts with
  `string: index out of range`. Strings are read-only, so assigning to
  `text[i]` is a compile error.
* Struct map sugar: `m["k"]` / `m["k"] = v` resolve to `m.at("k")` /
  `m.set("k", v)` when the struct defines those methods. `m["k"] += x` evaluates
  the key and the read once.
* `file` and `bytes` handles are opaque: only their methods consume them.
  Files, bytes and vectors cannot be converted to `dynamic`.
* No `++`/`--`, ternary, `do`/`switch`, or user-defined operators.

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
| `read_line` | `string read_line()` | Reads one unbounded line from stdin into a fresh string, strips trailing CR/LF, returns `""` at EOF. No caller-sized buffer. |
| `getch` | `void getch(char* buffer)` | Reads one byte. On a TTY it temporarily enters raw mode and restores the terminal afterwards; on pipes it reads the next byte. EOF stores 0. |
| `alloc` | `string alloc(int64 bytes)` | Zeroed heap allocation, `1..67108864` bytes; aborts on bad size or OOM. |
| `strlen` | `int64 strlen(string text)` | Byte length of a NUL-terminated string. |
| `str` | `string str(dynamic value)` | Printable text of a value: bools, integers, `%g` doubles, strings, chars, and UTF-8 conversion of wide strings. Also drives implicit `string + value`. |
| `string_find` | `int64 string_find(string text, string needle)` | Byte index of `needle`, or `-1`; empty needle → 0. |
| `string_contains` | `bool string_contains(string text, string needle)` | Substring test; empty needle → true. |
| `string_starts_with` / `string_ends_with` | `bool string_starts_with(string text, string prefix)` / `bool string_ends_with(string text, string suffix)` | Byte prefix/suffix tests. |
| `string_slice` | `string string_slice(string text, int64 start, int64 end)` | Byte range `[start, end)`, clamped; empty when `end <= start`. |
| `string_trim` | `string string_trim(string text)` | Strips leading/trailing ASCII whitespace. |
| `string_split` | `Vector<string> string_split(string text, string separator)` | Splits on each separator, keeping empty pieces; empty separator → one whole-text piece. Needs `<IMPORT>Vector<IMPORT>`. |
| `string_join` | `string string_join(Vector<string> parts, string separator)` | Joins elements with `separator`; empty vector gives `""`. Needs `<IMPORT>Vector<IMPORT>`. |
| `string_replace` | `string string_replace(string text, string from, string to)` | Replaces every non-overlapping `from` with `to`; empty `from` returns a copy. |
| `panic` | `void panic(string message)` | Aborts with `paper runtime error: <message>` plus the current source location, exit 1. |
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
| `read_all` | `bytes handle.read_all()` / `bytes file.read_all(file handle)` | Reads the whole file in one binary-safe call; an empty file gives empty bytes. Files over 67108864 bytes abort. |
| `write_bytes` | `file handle.write_bytes(bytes data)` | Truncates and writes the raw bytes, returns the handle. |
| `append_bytes` | `file handle.append_bytes(bytes data)` | Appends the raw bytes, returns the handle. |

* `file.open` is a static constructor; `append` / `write` / `read` / `size` /
  `read_at` / `read_all` / `write_bytes` / `append_bytes` are methods on a file
  handle.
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
| `sys.sleep` | `void sys.sleep(int64 milliseconds)` | Sleeps for at least `milliseconds`; negative values abort. |
| `sys.exit` | `void sys.exit(int64 code)` | Exits immediately with `code & 0xFF` as the process status. |
| `sys.time` | `int64 sys.time()` | Seconds since the Unix epoch (realtime clock). |
| `sys.millis` | `int64 sys.millis()` | Monotonic milliseconds (`CLOCK_MONOTONIC`) for profiling. |
| `sys.nanos` | `int64 sys.nanos()` | Monotonic nanoseconds; wraps after ~292 years. |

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
* `values.append(value)` adds one element; `values.length()` returns the count.
  `values.pop()` removes the last element (popping an empty vector aborts) and
  `values.clear()` empties the vector. `values.insert(index, value)` inserts
  before `index` and shifts right; `values.remove(index)` deletes one element
  and shifts left; out-of-range indices abort.
* `values.pop()` removes and discards the last element; popping an empty vector
  aborts with a runtime error.
* `values.clear()` removes every element, leaving an empty vector with the same
  handle.
* Vectors are reference handles: passing one to a function or assigning it to
  another variable shares the same storage. Elements live on the heap for the
  process lifetime (no garbage collector).

### Maps

```paper
<IMPORT>Maps<IMPORT>

Map<string,int> counts = {"Hello": 3, "String": 5};
print(counts["Hello"]);        // 3
counts["Extra"] = 7;
counts["Extra"] += 1;          // compound assignment
print(counts.find("String"));  // insertion-order index
print(counts.has("nope"));     // false
print(counts.get("Extra"));    // 8
print(counts.length());        // 3

Map<dynamic,float> mixed = {"hello": 5, 1: 2, 3.0: 4};
```

* `Map<K,V> values;` declares an empty map; without an initializer it allocates
  an empty map, exactly like `Vector<T>`. `<IMPORT>Maps<IMPORT>` is required.
* Keys: `bool`, `char`, `int8/16/32/64`, `float`, `double`, `string`,
  `dynamic`. String keys hash and compare by content; dynamic keys compare by
  tag, with string payloads by content; float/double keys compare raw bits.
* Values: any scalar type (1..16 bytes), including `dynamic`, `bytes`, vectors,
  pointers and struct/class handles; nested maps store inner handles.
* Literals `{key: value, ...}` and `{}` need a `Map<K,V>` target: a variable
  initializer, assignment, `return`, struct field default or call/method
  argument (including `Vector.append` and `Map.set`). Duplicate keys keep the
  last value; keys and values coerce like call arguments.
* `values[key]` reads a value; a missing key reads the zero value of `V`
  (`0`, `false`, `""`, zeroed bytes) without inserting. `values[key] = value`
  writes, and `+= -= *= /= %=` work on map elements.
* `find(key)` returns the insertion-order entry index or `-1`; `get(key)` reads
  a value; `has(key)` tests membership; `set(key, value)` writes; `length()`
  returns the entry count.
* Maps are reference handles: assigning or passing one shares the same storage.
  Keys iterate in insertion order with `for (K key in map)`. There is no delete
  or clear API, and no garbage collector.
* Runtime: FNV-1a hashing over an open-addressed index table with
  insertion-ordered entries; the index doubles at roughly 75% load. Keys are
  capped at 16 bytes and values at 16 bytes.

### Runtime and memory

* No garbage collector. String concatenation allocates; `alloc` returns memory
  that lives for the process lifetime; a `Vector<T>`, `Map<K,V>` or `bytes`
  declaration without an initializer allocates, and containers grow by
  reallocating. Programs that build many strings, vectors, maps or byte buffers
  will grow their heap.
* Checked failures exit nonzero with a runtime error on stderr: integer division
  by zero, failed dynamic casts, invalid dynamic operations, missing returns,
  invalid allocation sizes, out-of-memory, out-of-range vector/bytes reads,
  invalid vector/bytes indices, unopened file handles, failed file opens, bad
  `read_at` offsets/lengths, files too large for `read_all`, malformed
  `parse_int`/`parse_float` input, invalid `bytes.append_int` bases, and invalid
  `rnd` bounds. They never silently return garbage. Diagnostics append the
  executing statement's source location as `(path:line)`; library code reports
  the library's source path. Inline assembly statements do not update it.
* Integer overflow wraps at the destination width; `INT64_MIN / -1` traps at the
  CPU level like other x86 `idiv` overflow.

### Runtime

`runtime/` implements the runtime symbols in pure Paper plus `inline__asm__`
Linux x86-64 syscalls (`read`, `write`, `open`, `close`, `lseek`, `fstat`,
`mmap`, `exit`, `execve`, `fork`, `pipe`, `wait4`, `ioctl`); it has no
`<C_IMPORT>` and no embedded C. It is the default runtime: `src/build.sh`
builds and merges it into `paper_runtime.o` next to `./paper`, and the driver
links that object into new programs. `--runtime <object>` and `PAPER_RUNTIME`
select another object:

```sh
make runtime                       # rebuild runtime/paper_runtime.o
./paper run examples/hello.paper
./paper run examples/hello.paper --runtime runtime/paper_runtime.o
```

`runtime/MainLib.paper`, `StdFileIO.paper`, `Rnd_O.paper`, `Vector.paper` and
`Maps.paper` implement the same `paper_print`, `paper_alloc`, `paper_strlen`,
`paper_vec_*`, `paper_map_*`, `paper_file_*`, `paper_bytes_*`,
`paper_args_create`, `paper_rnd`, `paper_parse_*` and `paper_sys_*` symbols with
the same ABI and fail-closed error text. The exported symbols are ordinary Paper
functions compiled with `--runtime-symbols` (asm names `paper_<name>`);
byte/tag work lives in inline assembly, dynamic returns use the two-word
`rax`/`rdx` shim convention, and `%g`, `parse_int`, `parse_float`, `bytes`,
`Vector`, `Map` and process helpers are implemented in Paper. Each runtime
module uses an internal namespace (`MainLib`, `StdFileIO`, `Rnd_O`,
`VectorRuntime`, `MapRuntime`); `--runtime-symbols` keeps flat `paper_<name>`
symbols, so consumers see no namespace change.
`runtime/build.sh` merges the five objects with `ld -r`. The test suite builds
the same runtime and runs a representative slice against it; normal runs use the
copy next to the compiler.

## Optimizer

The compiler optimizes by default; there is no `-O` flag. Codegen performs
integer constant folding (including constant division and comparisons),
source-location store elision, left-operand register reuse when the right
operand cannot call, strength reduction of division/modulo by positive powers
of two, and inlined Vector fast paths for `length()`, indexing (read and
write), `append()` and `for-in`. Every fast path keeps the runtime helper as a
guarded slow path so bounds, null handles and growth behave exactly as before.
`tests/cases/optimizer.paper` locks the arithmetic; the full suite exercises
the Vector paths.

## Benchmarks

`benchmarks/` contains PaperDB, a columnar analytical database implemented
twice: C++ compiled with `-O3 -std=c++17` and Paper compiled by this compiler.
`./benchmarks/run.sh` builds both, generates a deterministic CSV dataset,
verifies every checksum and reports per-workload speedups.

AMD Ryzen 5 5600GT, 12 threads, GCC 16.2.1, 2,000,000 rows, 8 workers:

| workload | C++ -O3 ms | Paper ms | speedup |
|---|---:|---:|---:|
| filter_sum | 2.309 | 0.830 | **2.78x** |
| group | 8.031 | 3.203 | **2.51x** |
| sort | 89.437 | 1.877 | **47.65x** |
| join | 2.836 | 1.129 | **2.51x** |
| string | 1.871 | 1.007 | **1.86x** |
| csv load | 163.361 | 58.017 | **2.82x** |
| parallel | 2.454 | 0.317 | **7.74x** |

Aggregate reported time is **66.4 ms Paper vs 270.3 ms C++ (4.07x faster)**;
geometric mean 4.44x. Every workload beats `-O3` with identical checksums.
The Paper hot paths use AVX2/SSE inline-assembly kernels with a CPUID check and
scalar fallback, an mmap-based CSV reader, parallel CSV parsing, a materialised
string prefix column and sampled top-k selection; the rest of the engine is
Paper, including the SQL parser and worker threads. `GATES.md` records the
benchmark gates and `benchmarks/README.md` has the full method and caveats
(100M-row runs are memory-bound and were not executed on this machine).

```sh
./benchmarks/run.sh                    # 2,000,000 rows, 8 workers
ROWS=4000000 REGEN=1 ./benchmarks/run.sh
```

## Compiler structure

The compiler is written in Paper. `src/build.sh` concatenates its modules
into `.build/compiler.paper`, builds `./paper` with the existing compiler (or
`src/bootstrap/paper` on a clean checkout), then builds and merges the
runtime object next to it:

```sh
make
PAPER=src/bootstrap/paper OUT=src/.build/stage1/paperc1 \
  BUILD_DIR=src/.build/stage1 src/build.sh
```

| Path | Role |
|---|---|
| `src/prelude.paper` | shared records, constants and compiler state |
| `src/util.paper` | paths, shell quoting, raw output/exit, file helpers |
| `src/lexer.paper` | tokens, strings/chars, comments, raw asm/C bodies, import tags |
| `src/parser.paper` | recursive-descent parser into the generic AST |
| `src/types.paper` | type construction/interning, equality, metadata names |
| `src/sema.paper`, `sema_expr.paper` | scopes, functions, imports, structs, constants, expressions, methods, map sugar |
| `src/codegen.paper` | x86-64 System V assembly, the same instructions as the 1.0.0 implementation |
| `src/library.paper` | ELF `.paper_exports` reader, metadata parser, dependency resolution |
| `src/cffi.paper` | C type mapping and generated bridge |
| `src/driver.paper` | CLI, temp directories, toolchain, metadata writer |
| `runtime/` | pure-Paper runtime sources and `build.sh`; the merged object is the default runtime |
| `tests/differential.sh` | bootstrap-vs-stage assembly/metadata and behaviour comparison |
| `docs.html` | self-contained language reference |
| `examples/` | runnable sample programs; library examples in `examples/library/` |
| `tests/` | end-to-end cases, library cases and expected output; `make test` |
| `src/bootstrap/` | gitignored local seed slot (`paper`, `paper_runtime.o`), filled by `src/fetch-bootstrap.sh` or a manual compiler |
| `src/fetch-bootstrap.sh` | downloads and checksum-verifies the bootstrap seed release assets |

Generated code uses Intel-syntax GNU assembly, RIP-relative literals, a 16-byte
stack alignment invariant, and System V argument registers. User `main` is
emitted as `paper_main`, with a C-ABI `main` wrapper that passes `argc`/`argv`
and builds the `Vector<string>` form when requested. Library compilation emits
every function as a global symbol and appends the `.paper_exports` metadata
section. The driver writes `program.s` into a temp directory, invokes
`g++ -O2 -std=c++17` with the runtime object, and removes the directory unless
`--keep` is given; `paper compile --library` assembles only the library object
without the runtime.

## Limitations

* Target: Linux x86-64 only (generated code and the runtime use Linux/glibc
  facilities such as `termios` for `getch`).
* No closures, exceptions, global variables, or operator overloading. Only a
  `function<void>()` and `function<void>(void*)` can be used as values (a
  `void*` code pointer); other function-pointer shapes and Paper-callable
  callbacks do not exist.
  `Vector<T>` and `Map<K,V>` are the generic types; structs and classes have no
  inheritance, no parameterised constructors and no static methods. Struct map
  bracket syntax is user-level sugar over `at`/`set`; the built-in `Map<K,V>`
  is separate. User code sharing is through compiled libraries, not modules or
  source imports.
* A struct or class value is a heap handle, so assigning it or passing it as an
  argument shares storage rather than copying the object. Self/cyclic fields are
  handles and default to 0.
* `wstring`/`strutf16` support literals, variables, printing and `==`/`!=`;
  string concatenation is `string` only.
* The runtime allocator does not free, `%g` is a six-significant-digit
  implementation, and `parse_int` rejects `"-9223372036854775808"` as overflow.
  The generated C bridge makes C `stdout`/`stderr` unbuffered so embedded C
  output keeps program order with Paper's raw writes; C code from a non-bridge
  library can still flush late.
* The compiler is built from `src/*.paper`. The driver shells out to
  `mktemp`, `realpath`, `test`, `rm` and `mkdir`. A clean checkout downloads
  the bootstrap seed once from GitHub (`src/fetch-bootstrap.sh`, checksummed);
  offline builds need `paper` on `PATH`, a seed in `src/bootstrap/`, or
  `PAPER=...`.
* Paper string literals are NUL-terminated in the compiler's token model, so a
  literal containing an embedded `\0` is truncated in generated data.
* Pointers are opaque buffers: no dereference syntax, indexing, or arithmetic.
  `file.read` and `rnd` accept pointer buffers but cannot check their size; use
  `bytes` and `read_at` for binary data.
* Vector elements are limited to scalar-sized values (1..16 bytes); struct
  elements are 8-byte shared handles. There is no `Vector` literal;
  `append`, `insert`, `remove`, `pop`, `clear` and `reverse` are the mutation
  surface. A declaration without an initializer allocates; vectors and bytes are
  never freed.
* Compile-time constants accept only literal/constant expressions and cannot be
  assigned; there are no global variables.
* Threads are a separate `Threads` library over pthreads. There is no
  mutex/atomic/condition-variable API, no thread-local storage, and no
  synchronization of shared Paper data; `stop()` is best-effort because raw
  syscalls and tight loops may not reach a cancellation point.
* File handles store the path; each `append`/`write`/`read` opens the file in
  the matching mode and closes it again. Files are plain stdio files.
* `file.read` reads at most 4095 bytes from the start of the file per call and
  requires a 4096-byte buffer; `read_at` is the binary-safe random-access path.
* `rnd` requires a writable buffer of at least 64 bytes when a buffer is passed;
  pass `alloc(64)` (never a string literal) to receive the text form.
* `main` may take `(int argc)`, `(int argc, Vector<string> argv)` or
  `(int argc, string* argv)`. `argv[0]` is the executable path; the raw
  `string*` form is an opaque C `char**` with no indexing in Paper.
* Namespaces may be nested and carry `private` members. Selection is per
  namespace subtree (`<IMPORT>lib.Name<IMPORT>`), not per symbol; imports inside
  namespace blocks are file-scoped. Runtime modules use internal namespaces
  (`MainLib`, `StdFileIO`, `Rnd_O`, `VectorRuntime`, `MapRuntime`) while the
  built-in import names stay flat.
* Library objects are ELF relocatables built by this compiler (`paperlib 2`
  metadata; version 1 is still read). Public namespace members and freestanding
  functions are exported; private namespace members and private types are
  omitted. Selective imports work per namespace subtree (`<IMPORT>lib.Name<IMPORT>`),
  not per symbol; there is no symbol versioning. Namespaced declarations are
  exported under qualified names (`ns.fn`, `ns.Type`) and mangled symbols.
  Struct layouts, method signatures and constants are exported; field defaults
  and private-method visibility are not, so imported struct fields start zeroed
  and imported methods are callable.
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
