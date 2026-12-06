# Paper — verified recipes and error cookbook

Every complete program here compiles and runs with `./paper run <file>` on this
repo (Linux x86-64). Library and C recipes include their setup commands. Copy,
adapt, ship.

## 1. Hello

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    print("hello, paper");
    return 0;
};
```

## 2. Command-line arguments

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

function<int> main(int: argc, Vector<string>: argv) {
    int i = 1;                       // argv[0] is the executable path
    while (i < argv.length()) {
        print(argv[i]);
        i += 1;
    };
    return 0;
};
```

```sh
./paper run args.paper -- alpha beta
```

## 3. Vector aggregate (sum, max)

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

function<int> sum(Vector<int>: values) {
    int total = 0;
    int i = 0;
    while (i < values.length()) {
        total += values[i];
        i += 1;
    };
    return total;
};

function<int> max_of(Vector<int>: values) {
    int best = values[0];
    int i = 1;
    while (i < values.length()) {
        if (values[i] > best) { best = values[i]; };
        i += 1;
    };
    return best;
};

function<int> main() {
    Vector<int> numbers;
    numbers.append(4);
    numbers.append(9);
    numbers.append(2);
    numbers.append(7);
    print(sum(numbers));
    print(max_of(numbers));
    return 0;
};
```

## 4. Recursion and Euclid

```paper
<IMPORT>MainLib<IMPORT>

function<int> gcd(int: a, int: b) {
    while (b != 0) {
        int t = b;
        b = a % b;
        a = t;
    };
    return a;
};

function<int> fact(int: n) {
    if (n <= 1) { return 1; };
    return n * fact(n - 1);
};

function<int> main() {
    print(gcd(84, 30));
    print(fact(10));
    return 0;
};
```

## 5. FizzBuzz (the `while` shape)

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    int i = 1;
    while (i <= 20) {
        if (i % 15 == 0) {
            print("FizzBuzz");
        } else if (i % 3 == 0) {
            print("Fizz");
        } else if (i % 5 == 0) {
            print("Buzz");
        } else {
            print(i);
        };
        i += 1;
    };
    return 0;
};
```

## 6. Read stdin until EOF

`input` returns an empty string at EOF, so the loop test is on length.

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    string line = alloc(4096);        // input needs a 4096-byte buffer
    input(line);
    while (strlen(line) > 0) {
        print("> " + line);
        input(line);
    };
    return 0;
};
```

## 7. File log: write, append, read back

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StdFileIO<IMPORT>

function<int> main() {
    file log = file.open("/tmp/paper-app.log");
    log.write("line one\n");          // truncate
    log.append("line two\n");         // append
    log.append(7);                    // numbers print fine

    string text = alloc(4096);        // read needs a 4096-byte buffer
    int64 bytes = log.read(text);     // reads from the file start, up to 4095 bytes
    print(bytes);
    print(text);
    return 0;
};
```

## 8. Random numbers

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Rnd_O<IMPORT>

function<int> main() {
    string text = alloc(64);          // rnd needs a >=64-byte writable buffer
    int i = 0;
    while (i < 5) {
        print(rnd(1, 6, text));       // inclusive integer
        i += 1;
    };
    print(rnd(0.0, 1.0, text));       // double when a bound is double
    return 0;
};
```

## 9. Join a `Vector<string>`

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

function<string> join(Vector<string>: parts, string: sep) {
    string out = "";
    int i = 0;
    while (i < parts.length()) {
        out = out + parts[i];
        if (i + 1 < parts.length()) { out = out + sep; };
        i += 1;
    };
    return out;
};

function<int> main() {
    Vector<string> words;
    words.append("paper");
    words.append("is");
    words.append("small");
    print(join(words, " "));
    return 0;
};
```

## 10. Structs, classes, methods and pointer mutation

```paper
<IMPORT>MainLib<IMPORT>

struct point {
    int x = 0;
    int y = 0;
    function<int> sum() { return x + y; }
}

struct segment {
    point from;
    point to;
    bool valid = true;
}

class counter {
private int64 hidden = 41;
public int64 step = 1;

private function<int64> raw() { return hidden; }

public function<int64> bump() {
    hidden = hidden + 1;
    return raw() + step;
}
}

function<point> make_point(int: x, int: y) {
    point p;
    p.x = x;
    p.y = y;
    return p;
}

function<void> shift(point*: p, int: dx, int: dy) {
    p.x += dx;
    p.y += dy;
}

function<int> main() {
    segment s;
    s.from = make_point(1, 2);
    s.to = make_point(10, 20);
    print(s.from.sum());              // 3
    print(s.to.sum());                // 30
    print(s.valid);                   // true

    point p = make_point(3, 4);
    shift(p, 10, 20);
    print(p.x);                       // 13
    print(p.y);                       // 24

    point alias = p;                  // handle copy: one object
    alias.x = 99;
    print(p.x);                       // 99

    counter c;
    print(c.bump());                  // 43
    print(c.bump());                  // 44
    print(c.step);                    // 1
    return 0;
};
```

## 11. Number → string (there is no built-in conversion)

`"n=" + 5` is a compile error: `+` is `string + string` only. Format through a
C bridge with `sprintf`. Works for every integer and float format.

Paper has no overloads, so wrap `sprintf` in two embedded C bodies with distinct
Paper names:

```paper
<IMPORT>MainLib<IMPORT>
<C_IMPORT>stdio.h<C_IMPORT>

__C__function<int> format_int(string: buffer, string: format, int64: value) {
    return sprintf(buffer, format, (long long)value);
}

__C__function<int> format_double(string: buffer, string: format, double: value) {
    return sprintf(buffer, format, value);
}

function<string> str_int(int64: value) {
    string buffer = alloc(64);
    format_int(buffer, "%lld", value);
    return buffer;
};

function<string> str_double(double: value) {
    string buffer = alloc(64);
    format_double(buffer, "%g", value);
    return buffer;
};

function<int> main() {
    int count = 42;
    print("count=" + str_int(count));
    print("ratio=" + str_double(0.125));
    return 0;
};
```

A body-less declaration binds the C symbol of the same name, so
`__C__function<int> sprintf_double(...);` would fail to link — use a real C
body (as above), a real C symbol, or a Paper wrapper.

## 12. Parse a number from stdin (`parse_int`)

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    string line = alloc(4096);
    input(line);
    int value = parse_int(line, 10);   // aborts on malformed input
    print(value * 2);
    return 0;
};
```

`parse_int` also accepts `0x`/`0b` prefixes (`base` 0 auto-detects), `_`
separators and an optional sign. `parse_float` handles fractions/exponents.
For a non-aborting parse, keep using a C `atoi` wrapper — the runtime helpers
fail closed with exit 1.

## 13. Library pair (functions)

`mathlib.paper`:

```paper
<IMPORT>MainLib<IMPORT>

function<int> add(int: a, int: b) {
    return a + b;
};

function<string> banner(string: text) {
    return "== " + text + " ==";
};
```

`app.paper`:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>mathlib<IMPORT>

function<int> main() {
    print(banner("library demo"));
    print(add(20, 22));
    return 0;
};
```

```sh
PAPER_LIBDIR=/tmp/paper-libs ./paper compile mathlib.paper --library
PAPER_LIBDIR=/tmp/paper-libs ./paper run app.paper
readelf -p .paper_exports /tmp/paper-libs/mathlib.o   # the exported contract
```

Library mode rejects `main`; every other user function is exported; the object
name must match the `<IMPORT>` name. Full library workflow, exported
structs/classes/methods, C bridges and dependency chains: `paper-library` skill.

## 14. Library exporting a struct, a class and a method

`geomlib.paper` → `geomlib.o`:

```paper
struct Vec2 {
    int x;
    int y;
}

class Counter {
private int64 value;

public function<int64> add(int64: amount) {
    value = value + amount;
    return value;
}
}

function<int64> vec_sum(Vec2*: v) {
    return v.x + v.y;
}
```

Consumer:

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>geomlib<IMPORT>

function<int> main() {
    Vec2 p;
    p.x = 3;
    p.y = 4;
    print(vec_sum(p));        // 7

    Counter c;
    print(c.add(7));          // 7
    print(c.add(5));          // 12
    return 0;
};
```

```sh
PAPER_LIBDIR=/tmp/paper-libs ./paper compile geomlib.paper --library
PAPER_LIBDIR=/tmp/paper-libs ./paper run app.paper
```

The consumer learns `Vec2`, `Counter` and their methods from the object's
`.paper_exports` metadata; it never includes the library source.

## 15. C-backed library

`cmathlib.paper` → `cmathlib.o`. The bridge is merged into the object and
`clib m` is recorded, so the consumer links `-lm` automatically:

```paper
<C_IMPORT>math.h<C_IMPORT>
<C_LIB>m<C_LIB>

__C__function<double> sqrt(double: value);
__C__function<double> fabs(double: value);

__C__function<int64> embedded_double(int64: value) {
    return value * 2;
}

function<double> cmath_sqrt(double: x) {
    return sqrt(x);
}

function<double> cmath_abs(double: x) {
    return fabs(x);
}

function<int64> cmath_twice(int64: x) {
    return embedded_double(x);
}
```

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>cmathlib<IMPORT>

function<int> main() {
    print(cmath_sqrt(2.0));   // 1.41421
    print(cmath_abs(-3.0));   // 3
    print(cmath_twice(21));   // 42
    return 0;
};
```

C functions themselves are private to the library; only the Paper wrappers are
exported.

## 16. Bundled `math` library

`./install.sh` installs `math.o`; import it by name.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>math<IMPORT>

function<int> main() {
    print(math_gcd(1071, 462));   // 21
    print(math_isqrt(144));       // 12
    print(math_sqrt(2.0));        // 1.41421
    print(math_clamp(15, 0, 10)); // 10
    return 0;
};
```

## 17. Bundled `PaperWindow` library

Headless-safe: the example caps the polling loop and exits 1 when there is no
display.

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>
<IMPORT>PaperWindow<IMPORT>
<C_IMPORT>stdlib.h<C_IMPORT>

__C__function<int64> atoll(string: text);

function<int> main(int: argc, Vector<string>: argv) {
    PaperWindow window;
    if (!window.init(800, 600, "PaperWindow")) {
        print("PaperWindow: no display available");
        return 1;
    }

    int64 cap = 5;
    if (argc > 1) { cap = atoll(argv[1]); };
    if (cap <= 0) { cap = 5; };

    Mouse mouse;
    int64 iterations = 0;
    while (window.Poll()) {
        window.GetMouseWithinWindow(mouse);
        print(mouse.x);
        print(mouse.y);
        iterations += 1;
        if (iterations >= cap) { break; };
    }
    window.Close();
    return 0;
};
```

```sh
./paper run paperwindow.paper -- 5
```

## 18. Bundled `StringMath` library

Byte positions, half-open ranges; `strmath` must be instantiated.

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

Output: `113`, `brown`, `16`, `-1`. `str_get_pos` returns `'\0'` out of
range; `substr` clamps `[start, end)` to `[0, length]` and returns an empty
string when `end <= start`; `str_find` returns `-1` when the byte is absent.
A null `string*` aborts in `strlen` (exit 1).

## 19. Bytes, numeric parsing and random-access files

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>StdFileIO<IMPORT>

function<int> main() {
    bytes data = bytes_from_string("abc");
    data.append_char('\0');
    data.append_int(255, 16);
    print(data.length());          // 7
    print(data[0]);                // a
    print(int: data[3]);           // 0

    file f = file.open("/tmp/paper-bytes.bin");
    f.write_bytes(data);
    print(f.size());               // 7
    bytes window = f.read_at(1, 2);
    print(window.to_string());     // bc
    bytes past = f.read_at(99, 4);
    print(past.length());          // 0

    print(parse_int("0xff", 0));   // 255
    print(parse_int("-1_000", 10));// -1000
    print(parse_float("1.5e2"));   // 150
    return 0;
}
```

## 20. Map sugar over `at`/`set`

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

class IntMap {
public Vector<string> keys;
public Vector<int> values;

public function<int> at(string: key) {
    int i = 0;
    while (i < keys.length()) {
        if (keys[i] == key) { return values[i]; }
        i += 1;
    }
    return -1;
}

public function<void> set(string: key, int: value) {
    int i = 0;
    while (i < keys.length()) {
        if (keys[i] == key) { values[i] = value; return; }
        i += 1;
    }
    keys.append(key);
    values.append(value);
}
}

function<int> main() {
    IntMap m;
    m["a"] = 10;
    m["a"] += 5;          // key evaluated once
    print(m["a"]);        // 15
    print(m["missing"]);  // -1
    return 0;
}
```

## 21. Shell commands, capture and environment

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Sys<IMPORT>

function<int> main() {
    print(sys.env("PAPER_UNSET"));        // blank
    print(sys.run("true"));               // 0
    print(sys.run("false"));              // 1

    bytes out = bytes_alloc(0);
    print(sys.run_capture("echo out; echo err 1>&2", out));
    print(out.to_string());               // out + err, combined
    return 0;
}
```

## 22. Self-referential struct and compile-time constants

```paper
<IMPORT>MainLib<IMPORT>

const int64 SENTINEL = -1;

struct Node {
    int value;
    Node next;
}

function<int> total(Node: head) {
    int sum = 0;
    Node current = head;
    while (current.value != SENTINEL) {
        sum += current.value;
        current = current.next;
    }
    return sum;
}

function<int> main() {
    Node a;
    Node b;
    a.value = 1;
    b.value = SENTINEL;
    a.next = b;
    print(total(a));   // 1
    return 0;
}
```

## Error cookbook — exact diagnostics

| Mistake | Diagnostic |
|---|---|
| `for (int i = 0; ...)` | `expected ')' after arguments, got 'i'` — no `for`; use `while` |
| `i++;` | `expected an expression, got ';'` — no `++`; use `i += 1;` |
| `if (n)` with integer | `cannot convert 'int64' to 'bool' in if condition` — use `if (bool: n)` |
| `print("x" + 5)` | `operator '+' is only defined for string + string; got 'string' and 'int64'` |
| `int n = "x";` | `cannot convert 'string' to 'int64' in initializer of 'n'` |
| `string s = d;` (`dynamic`) | `cannot convert 'dynamic' to 'string' in initializer of 's'; use an explicit cast, e.g. 'string: value'` |
| `Vector<int> v;` without import | `type 'Vector' requires <IMPORT>Vector<IMPORT>` |
| `file f;` without import | `type 'file' requires <IMPORT>StdFileIO<IMPORT>` |
| `print(v)` on a vector | `cannot convert 'Vector<int64>' to 'dynamic' in argument 1 of 'print'` |
| `print(m)` on a struct | `cannot convert 'mouse' to 'dynamic' in argument 1 of 'print'` |
| `print(1)` without import | `unknown function 'print' (did you forget <IMPORT>MainLib<IMPORT>?)` |
| `rnd(...)` without import | `unknown function 'rnd' (did you forget <IMPORT>Rnd_O<IMPORT>?)` |
| `s[0]` on a string | `indexing requires a Vector value, got 'string'` — only Vector, bytes and map sugar index |
| `b[0]` on a struct without `at`/`set` | `'Name' cannot be indexed: define function<T> at(string key) and function<void> set(string key, T value)` |
| `bytes b;` without `MainLib` | `type 'bytes' requires <IMPORT>MainLib<IMPORT>` |
| `b.length()` without `MainLib` | `bytes methods require <IMPORT>MainLib<IMPORT>` |
| `sys.run(...)` without `Sys` | `unknown function 'sys.run' (did you forget <IMPORT>Sys<IMPORT>?)` |
| constant redeclared | `duplicate constant 'X'` |
| assignment to a constant | `cannot assign to constant 'X'` |
| non-constant initializer | `constant initializer must be a literal or constant expression` |
| `d` declared with no value | `dynamic variable 'd' needs an initializer` |
| `return "x"` from `function<int>` | `cannot convert 'string' to 'int64' in return statement` |
| `return double: 1.0` from `function<int>` | `return type 'double' does not match function return type 'int64'` |
| global `int counter = 0;` | `top-level statements are not allowed; put executable code inside 'function<int> main(...)'` |
| two statements on one line | `expected ';' after expression, got 'print'` |
| C-style method `int f()` in a struct | `expected ';' after field declaration, got '('` — use `function<int> f()` |
| duplicate struct | `duplicate struct 'point'` |
| duplicate field | `duplicate field 'x'` |
| duplicate method | `duplicate method 'f' in 'point'` |
| field with `void` | `field 'x' cannot have type void` |
| struct named after a builtin type | `'int' is a builtin type name` |
| private access | `field 'secret' is private to 'box'` / `method 'peek' is private to 'box'` |
| unknown field / method | `'point' has no field 'z'` / `'point' has no method 'nope'` |
| undeclared struct type | `unknown type 'point'` |
| `main` declared as a method | `'main' cannot be a method` |
| C signature uses `dynamic` | `C parameter 'value' cannot use type 'dynamic'` |
| C `main` | `'main' cannot be a C function` |
| body-less C decl without header | `needs a <C_IMPORT> header with its prototype` |
| missing library object | `cannot find Paper library 'MissingLib.o' ...` (set `PAPER_LIBPATH`) |
| `paper compile` without `--library` | `paper: 'compile' requires --library` |

Runtime errors (exit 1, stderr):

| Cause | Message |
|---|---|
| wrong `dynamic` tag | `paper runtime error: dynamic cast failed` |
| bad `dynamic` operator combo | `paper runtime error: dynamic '+': expected two numbers or two strings` |
| `/ 0` or `% 0` | `paper runtime error: division by zero` |
| vector read past end | `paper runtime error: Vector: index out of range` |
| bytes read past end | `paper runtime error: bytes: index out of range` |
| malformed `parse_int` | `paper runtime error: parse_int: invalid digit` |
| `parse_int` overflow | `paper runtime error: parse_int: integer overflows 64 bits` |
| malformed `parse_float` | `paper runtime error: parse_float: malformed floating-point number` |
| bad `read_at` length | `paper runtime error: file.read_at: length must be between 0 and 67108864 bytes` |
| non-void function falls off | `paper runtime error: function reached the end of its body without returning a value` |
| unopened `file` handle | `paper runtime error: file: handle is not open` |
| `rnd` with `min > max` | `paper runtime error: rnd: min must be <= max` |
| mismatched dynamic compare | `paper runtime error: dynamic comparison: incompatible types` |

## Behaviour gotchas worth remembering

* `int8 small = int8: 200;` prints `-56` — casts truncate, overflow wraps.
* `print(int: 3.9)` prints `3`; `double: 12` prints `12`.
* `7 / 2` is `3`; `double: 7 / double: 2` is `3.5`.
* `bool: 0` is `false`; `bool: d` on a `dynamic` uses truthiness (empty string,
  0, 0.0 are false).
* `double` printing uses `%g`: `1.0 / 3.0` prints `0.333333`.
* Vectors and structs are handles: assigning or passing one shares storage, so
  appends and field writes through a parameter are visible to the caller.
* A scalar struct field without a default is zeroed; a `dynamic` field starts with
  no usable value until assigned, and a null `string` field breaks `strlen`.
* A `Vector<T>` or `bytes` field inside a struct with no initializer is an
  allocated empty handle in a locally declared struct; imported declarations
  start zeroed. Assign before use if the field may be null.
* Self/cyclic struct fields are handles and default to 0; assign before
  dereferencing (`a.next = b;`).
* `argv[0]` is the executable path; `argv.length() == argc`.
* Semicolons may be dropped at line ends, but always writing them avoids the
  "two statements one line" class of errors.
* A struct/class declaration with methods uses `function<TYPE>` inside the
  braces; `TYPE name()` there is parsed as a field and fails.
* Imported structs start zeroed: library field defaults do not travel in
  metadata. Imported methods are callable; imported field privacy is preserved.
* Libraries export every non-`main` function. Prefix public names (`math_`,
  `geom_`) to avoid `duplicate function` clashes in consumers.
* C in a library is private to that object; expose functionality through Paper
  wrappers, and the consumer links the recorded `clib` flags automatically.
