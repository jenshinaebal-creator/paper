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

## 6. Read stdin lines (`read_line`)

`read_line` allocates its own string; no 4096-byte buffer and no fixed limit.
Both an empty line and EOF return `""` (the same rule as `input`), so the simple
loop stops on a blank line; read a fixed count when blank lines matter.

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    int number = 1;
    while (true) {
        string line = read_line();
        if (line == "") break;
        print(number + ": " + line);
        number += 1;
    };
    return 0;
};
```

With `input(buffer)` instead, the buffer must be `alloc(4096)` and a long line
leaves the remainder for the next call.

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

## 11. Number → string (built in)

`+` formats printable values next to a `string`, and `str(value)` converts one
value explicitly. No C bridge needed now.

```paper
<IMPORT>MainLib<IMPORT>

function<int> main() {
    int count = 42;
    print("count=" + count);       // count=42
    print(1 + 2 + "x");            // 3x
    print(str(0.125));             // 0.125
    print(str(true));              // true
    print(str(L"wide"));           // wide
    return 0;
};
```

`str` takes `dynamic`, so any scalar converts implicitly. A `string` joined to
`wstring`/`strutf16` still needs `str(w)` — cross-kind `+` stays an error.
Formats that `str` does not expose (`%05d`, hex padding) still go through a C
bridge with `sprintf`.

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
    print(math.gcd(1071, 462));   // 21
    print(math.isqrt(144));       // 12
    print(math.sqrt(2.0));        // 1.41421
    print(math.clamp(15, 0, 10)); // 10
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
    PaperWindow.Window window;
    if (!window.init(800, 600, "PaperWindow")) {
        print("PaperWindow: no display available");
        return 1;
    }

    int64 cap = 5;
    if (argc > 1) { cap = atoll(argv[1]); };
    if (cap <= 0) { cap = 5; };

    PaperWindow.Mouse mouse;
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

Byte positions, half-open ranges; `StringMath.strmath` must be instantiated.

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
    bytes whole = f.read_all();    // binary-safe whole file
    print(whole.length());         // 7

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

## 23. Built-in `Map<K,V>`

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>
<IMPORT>Maps<IMPORT>

function<void> count_words(Vector<string>: words) {
    Map<string,int> counts;
    int i = 0;
    while (i < words.length()) {
        string word = words[i];
        if (counts.has(word)) counts[word] += 1;
        else counts.set(word, 1);
        i += 1;
    };

    i = 0;
    while (i < words.length()) {
        string word = words[i];
        print(word);
        print(counts[word]);
        print(counts.find(word));   // insertion-order index, -1 when absent
        i += 1;
    };
};

function<void> main() {
    Vector<string> words;
    words.append("red");
    words.append("green");
    words.append("red");
    count_words(words);

    Map<dynamic,float> mixed = {"hello": 5, 1: 2, 3.0: 4};
    print(mixed[1]);          // 2
    print(mixed.find(1));     // insertion order of the int key
    print(mixed.find("nope")); // -1
}
```

A literal always needs a `Map<K,V>` target type. A missing key reads the zero
value of `V` without inserting; use `has`/`find` when absence matters.

## 24. String search, split, slices and trimming

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

function<int> main() {
    string csv = "  alpha,beta,gamma  ";
    string text = string_trim(csv);           // "alpha,beta,gamma"
    print(string_find(text, ","));            // 5
    print(string_contains(text, "beta"));     // true
    print(string_starts_with(text, "alpha")); // true
    print(string_ends_with(text, "gamma"));   // true
    print(string_slice(text, 6, 10));         // "beta"

    int comma = string_find(text, ",");
    print(string_slice(text, 0, comma));      // "alpha"

    Vector<string> parts = string_split(text, ",");
    print(parts.length());                    // 3
    print(parts[1]);                          // beta
    print(string_join(parts, "|"));           // alpha|beta|gamma

    Vector<int> numbers;
    numbers.append(1);
    numbers.append(2);
    numbers.pop();                            // discard the last element
    print(numbers.length());                  // 1
    numbers.clear();
    print(numbers.length());                  // 0
    return 0;
};
```

All offsets are bytes, not code points; slicing can split a UTF-8 sequence.
`string_slice` clamps both bounds and returns `""` when `end <= start`.
`string_split` keeps empty pieces (`"a,b,,c"` → 4 elements), returns one piece
for an empty separator and one empty piece for empty text, and requires the
`Vector` import. `string_join` is the inverse and accepts an empty vector as
`""`.
`Vector` import. `pop` on an empty vector aborts with
`paper runtime error: Vector: pop from an empty vector`; `clear` leaves the
same handle empty.

## 25. Namespaces

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>

namespace shapes {
    const int64 OFFSET = 10;

    struct point {
        int x;
        int y;
        function<int> total() { return x + y + OFFSET; }
    }

    function<int> add(int: a, int: b) { return a + b + OFFSET; };

    function<int> total(Vector<point>: points) {
        int sum = 0;
        int i = 0;
        while (i < points.length()) {
            sum += points[i].total();
            i += 1;
        };
        return sum;
    };
}

namespace other {
    function<int> add(int: a, int: b) { return a - b; };
}

function<int> main() {
    print(shapes.add(1, 2));     // 13
    print(other.add(7, 2));      // 5
    print(shapes.OFFSET);        // 10

    shapes.point p;
    p.x = 2;
    p.y = 3;
    print(p.total());            // 15

    Vector<shapes.point> points;
    points.append(p);
    print(shapes.total(points)); // 15
    return 0;
};
```

Outside the namespace use `Name.fn(...)`, `Name.CONST`, `Name.Type`; inside,
bare names resolve through the namespace and its ancestors. Namespaces can nest,
contain imports/C functions, and mark members `private`; imports are
file-scoped. Selective imports use `<IMPORT>lib.Name<IMPORT>`. Libraries export
qualified public names, so a consumer calls `nslib.add_seed` after
`<IMPORT>nslib<IMPORT>` or `<IMPORT>nslib.nslib<IMPORT>`.

## Error cookbook — exact diagnostics

| Mistake | Diagnostic |
|---|---|
| `for (int i = 0 i < n; i += 1)` (missing `;`) | `';' after the for initializer` |
| `void* p = worker;` where `worker` takes parameters | `function 'worker' takes 1 parameter(s); only a zero-parameter function<void> can be used as a value` |
| `void* p = worker;` where `worker` returns `int` | `function 'worker' returns a value; only function<void> can be used as a value` |
| `i++;` | `expected an expression, got ';'` — no `++`; use `i += 1;` |
| `if (n)` with integer | `cannot convert 'int64' to 'bool' in if condition` — use `if (bool: n)` |
| `print("x" + someStruct)` | `operator '+' is only defined for string + string; got 'string' and 'box'` |
| `string s = "x" + n;` without `MainLib` | `string formatting requires <IMPORT>MainLib<IMPORT>` |
| `"x" + L"y"` | `operator '+' is only defined for string + string; got 'string' and 'wstring'` — use `str(L"y")` |
| `int n = "x";` | `cannot convert 'string' to 'int64' in initializer of 'n'` |
| `string s = d;` (`dynamic`) | `cannot convert 'dynamic' to 'string' in initializer of 's'; use an explicit cast, e.g. 'string: value'` |
| `Vector<int> v;` without import | `type 'Vector' requires <IMPORT>Vector<IMPORT>` |
| `string_split(...)` without `Vector` | `string_split returns Vector<string>; add <IMPORT>Vector<IMPORT>` |
| `v.push_back(x)` | `Vector has no method 'push_back' (available: append, clear, insert, length, pop, remove, reverse)` |
| `v.insert(9, x)` on 2 elements | `paper runtime error: Vector: insert index out of range` |
| `v.remove(9)` on 2 elements | `paper runtime error: Vector: remove index out of range` |
| `Map<string,int> m;` without import | `type 'Map' requires <IMPORT>Maps<IMPORT>` |
| `Map<Vector<int>,int> m;` | `Map key type 'Vector<int64>' is not supported; use a bool, char, integer, float, double, string or dynamic key` |
| `dynamic d = {"a": 1};` | `a Map literal needs a Map<K,V> target type, got 'dynamic'` |
| `m["k"]` where key is an int | `cannot convert 'int64' to 'string' in Map key` |
| `m.nope("k")` on a Map | `Map has no method 'nope' (available: find, get, has, length, set)` |
| `print(m)` on a Map | `cannot convert 'Map<string,int64>' to 'dynamic' in argument 1 of 'print'` |
| `file f;` without import | `type 'file' requires <IMPORT>StdFileIO<IMPORT>` |
| `print(v)` on a vector | `cannot convert 'Vector<int64>' to 'dynamic' in argument 1 of 'print'` |
| `print(m)` on a struct | `cannot convert 'mouse' to 'dynamic' in argument 1 of 'print'` |
| `print(1)` without import | `unknown function 'print' (did you forget <IMPORT>MainLib<IMPORT>?)` |
| `rnd(...)` without import | `unknown function 'rnd' (did you forget <IMPORT>Rnd_O<IMPORT>?)` |
| `s[0] = 'x'` on a string | `cannot assign to a string byte; strings are read-only` |
| `s[100]` past the end | runtime `string: index out of range` |
| `for (int x in vectorOfInt8)` | `for-in over Vector<int8> needs a loop variable of type 'int8', got 'int64'` |
| `b[0]` on a struct without `at`/`set` | `'Name' cannot be indexed: define function<T> at(string key) and function<void> set(string key, T value)` |
| `bytes b;` without `MainLib` | `type 'bytes' requires <IMPORT>MainLib<IMPORT>` |
| `b.length()` without `MainLib` | `bytes methods require <IMPORT>MainLib<IMPORT>` |
| `sys.run(...)` without `Sys` | `unknown function 'sys.run' (did you forget <IMPORT>Sys<IMPORT>?)` |
| constant redeclared | `duplicate constant 'X'` |
| assignment to a constant | `cannot assign to constant 'X'` |
| non-constant initializer | `constant initializer must be a literal or constant expression` |
| `d` declared with no value | `dynamic variable 'd' needs an initializer` |
| `namespace app { function<int> main(...) }` | `'main' must be a top-level function, not inside namespace 'app'` |
| `namespace sys` | `'sys' is reserved for the built-in Sys module` |
| `namespace Vector` | `'Vector' is a builtin type name` |
| duplicate `namespace dup { function f }` | `duplicate function 'dup.f'` |
| `a.raw()` where `raw` is private | `function 'a.raw' is private to namespace 'a'` |
| reading a private constant | `constant 'a.SECRET' is private to namespace 'a'` |
| naming a private type outside | `type 'a.hidden' is private to namespace 'a'` |
| `<IMPORT>MainLib.X<IMPORT>` | `built-in library 'MainLib' cannot be imported with a namespace filter` |
| `<IMPORT>lib.zzz<IMPORT>` with no such namespace | `library 'lib' has no exported namespace 'zzz'` |
| public function returns a private type | `exported function 'a.leak' uses private type 'a.hidden'` |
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
| `pop` on an empty vector | `paper runtime error: Vector: pop from an empty vector` |
| bytes read past end | `paper runtime error: bytes: index out of range` |
| bad `read_at` length | `paper runtime error: file.read_at: length must be between 0 and 67108864 bytes` |
| malformed `parse_int` | `paper runtime error: parse_int: invalid digit` |
| `parse_int` overflow | `paper runtime error: parse_int: integer overflows 64 bits` |
| malformed `parse_float` | `paper runtime error: parse_float: malformed floating-point number` |
| `int x = v.pop();` | `void value cannot be used as 'int64' in initializer of 'x'` — `pop` is void; call it as a statement |
| `sys.sleep(-1)` | `paper runtime error: sys.sleep: milliseconds must be >= 0` |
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
* Libraries export every public non-`main` function; `private` namespace members
  stay out of metadata. Use `namespace` for public grouping (`namespace geom {
  ... }` -> `geom.fn`) or prefix names to avoid `duplicate function` clashes in
  consumers.
* C in a library is private to that object; expose functionality through Paper
  wrappers, and the consumer links the recorded `clib` flags automatically.

## 26. Classic `for` and `for-in`

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Vector<IMPORT>
<IMPORT>Maps<IMPORT>

function<void> main() {
    for (int i = 0; i < 3; i += 1) {
        print(i);
    };

    Vector<int> values;
    values.append(4);
    values.append(5);
    for (int value in values) {
        print(value);
    };

    Map<string,int> counts;
    counts["a"] = 1;
    counts["b"] = 2;
    for (string key in counts) {
        print(key + "=" + counts[key]);
    };
};
```

* Classic `for`: `init` runs once, `cond` is checked before each body, `step`
  after each body; `continue` runs `step`. Init may be a declaration or an
  assignment, and either init or step may be empty.
* `for-in`: `Vector<T>` yields elements in order, `Map<K,V>` yields keys in
  insertion order; the declared type must exactly match `T`/`K`.

## 27. Bundled `Threads` library

```paper
<IMPORT>MainLib<IMPORT>
<IMPORT>Threads<IMPORT>

function<void> worker() {
    print("worker running");
};

function<int> main() {
    Threads.Thread t;
    int rc = t.start(worker);   // 0 on success
    t.lock();                   // join: wait until worker returns
    print(t.isRunning());       // false
    return 0;
};
```

* `start(void* entry)` takes a bare zero-parameter `function<void>` name; a
  running thread makes a second `start` return `-2`, a null entry returns `-3`,
  and `pthread_create` failure returns `-1`.
* `startArg(entry, arg)` passes a `void*` context to a
  `function<void>(void*)`; cast a struct handle to `void*` in the caller and back
  to `Type*` in the worker.
* `lock()` joins and reaps. `stop()` calls `pthread_cancel` and detaches without
  waiting; cancellation is best-effort, so a tight Paper loop can outlive it.
* No mutex/atomic API: keep threads independent or join before touching shared
  state. The library records `clib pthread`, so the consumer links `-lpthread`.
