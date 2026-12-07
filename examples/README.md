# Paper examples

Every example uses the C-style entry point: imports and function definitions sit
at the top level, and all executable code lives inside `main`. Top-level
statements are a compile error.

The supported `main` forms are:

```paper
function<int>  main()
function<void> main()
function<int>  main(int: argc)
function<int>  main(int: argc, Vector<string>: argv)
function<int>  main(int: argc, string*: argv)
```

The `Vector<string>` form is the usable argv: `argv[0]` is the executable path,
`argv[1]` is the first user argument, and `argv.length() == argc`. The raw
`string*` form is the C `char**` pointer, opaque in Paper.

Run any example with:

```sh
./paper run examples/hello.paper
./paper run examples/greet.paper -- Ada
./paper run examples/fileio.paper -- /tmp/my-paper-log.txt
```

| Example | Shows |
|---|---|
| `hello.paper` | Minimal `function<int> main()`. |
| `greet.paper` | `argc` / `argv`, `input`, `getch`, string concatenation. |
| `args.paper` | Iterating `Vector<string> argv` with `length()` and indexing. |
| `integers.paper` | Integer widths, wraparound, chars, bools. |
| `fibonacci.paper` | Recursion and `while`. |
| `tour.paper` | Dynamic values, casting, strings, vectors, random numbers, file I/O. |
| `vector.paper` | `Vector<int>`, indexing, append, length, nested vectors. |
| `threads.paper` | `Threads.Thread`: start a worker, join it with `lock()`, query `isRunning`. |
| `vectors.paper` | `Vector<int>` lifecycle: append, index reads/writes (including growth), `insert`, `remove`, `reverse`, `pop`, `clear`, `length`. |
| `bytes.paper` | `bytes` buffers, binary-safe file `read_at`/`write_bytes`, `parse_int`, `parse_float`. |
| `sys.paper` | `Sys`: environment lookup, shell exit codes, combined-output capture, epoch time and sleep. |
| `constants.paper` | Top-level `const` values inlined at use. |
| `formatting.paper` | `str(value)` and implicit `string + value` formatting for numbers, bools, chars, dynamic values and wide strings. |
| `lines.paper` | `read_line()`: unbounded stdin lines with a running label, no fixed buffer; EOF ends the loop and prints the count. |
| `strings.paper` | `string_trim`, search helpers, `string_slice`, `string_replace`, plus split/join on a small CSV. |
| `wordfreq.paper` | stdin word frequency: `read_line`, `string_split`, `Map` counts, `Vector.reverse`, formatted output and `sys.time`. |
| `map.paper` | Map bracket sugar (`at`/`set`), compound updates and a self-referential linked list. |
| `maps.paper` | The built-in `Map<K,V>`: literals, index reads/writes, `+=`, `find`/`get`/`has`/`length`, dynamic keys. |
| `rnd.paper` | Integer and double `rnd` with a text buffer. |
| `fileio.paper` | File handles, write/append/read, optional path from `argv[1]`. |
| `inline_asm.paper` | Raw `inline__asm__` block with a direct `leave; ret` return. |
| `c_ffi.paper` | Embedded C, external C declarations, `C_LIB`, floats and pointers. |
| `math.paper` | The bundled pure-Paper `math` library: `math.isqrt`, `math.gcd`, `math.sqrt`, `math.hypot`. |
| `structs.paper` | `struct` / `class`, field defaults, `public`/`private`, methods, `this` and `T*` handles. |
| `paperwindow.paper` | The bundled X11 `PaperWindow` library: `PaperWindow.Window` loop, capped by `argv[1]`. |
| `namespaces.paper` | `namespace` functions, constants, structs/classes, qualified calls and qualified local types. |

`paper run` forwards arguments after `--` to the program:

```sh
./paper run examples/args.paper -- one two
```

Expected output:

```text
3
/path/to/the/temporary/program
one
two
```

The compiler itself and every generated program target Linux x86-64 and need
`g++`/GNU as at compile time; see `../README.md` for the full language guide.

Library examples live in `library/`. Compile `library/mathlib.paper` with
`--library` first, then run `library/app.paper`; see `library/README.md`.

`math.paper` imports the bundled `math` library, which `./install.sh` compiles
into `/lib/paper/math.o`. Until it is installed, run the example with
`PAPER_LIBDIR` pointing at a directory containing `math.o`.

`paperwindow.paper` imports `PaperWindow`, installed as `PaperWindow.o` by the
same script; it links `libX11.so.6` and exits 1 with a message when no display
is available. The optional argument caps the polling loop.

The OpenGL/GLFW starter lives in `opengl/` and requires GLFW dev libraries; see
`opengl/README.md`.
