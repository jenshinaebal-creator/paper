#!/usr/bin/env bash
set -u

cd "$(dirname "$0")/.."

PAPER_BIN=${PAPER_BIN:-./paper}

if [[ ! -x "$PAPER_BIN" ]]; then
    make >/dev/null || exit 1
fi

pass=0
fail=0
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for source in tests/cases/*.paper; do
    name=$(basename "$source" .paper)
    expect="tests/cases/$name.expect"
    experr="tests/cases/$name.experr"
    input="tests/cases/$name.in"
    argsfile="tests/cases/$name.args"
    exitfile="tests/cases/$name.exit"
    expected_status=0
    [[ -f "$exitfile" ]] && expected_status=$(cat "$exitfile")

    program_args=()
    [[ -f "$argsfile" ]] && read -r -a program_args <"$argsfile"
    run_prefix=("$PAPER_BIN" run "$source")
    [[ ${#program_args[@]} -gt 0 ]] && run_prefix+=(-- "${program_args[@]}")

    if [[ -f "$input" ]]; then
        "${run_prefix[@]}" <"$input" >"$tmp/out" 2>"$tmp/err"
    else
        "${run_prefix[@]}" </dev/null >"$tmp/out" 2>"$tmp/err"
    fi
    status=$?

    if [[ $status -ne $expected_status ]]; then
        echo "FAIL $name: exit $status, expected $expected_status"
        sed 's/^/    /' "$tmp/err"
        fail=$((fail + 1))
        continue
    fi
    if [[ -f "$expect" ]] && ! diff -u "$expect" "$tmp/out" >"$tmp/diff"; then
        echo "FAIL $name: stdout mismatch"
        sed 's/^/    /' "$tmp/diff"
        fail=$((fail + 1))
        continue
    fi
    if [[ -f "$experr" ]] && ! grep -qF "$(cat "$experr")" "$tmp/err"; then
        echo "FAIL $name: stderr missing expected text"
        sed 's/^/    /' "$tmp/err"
        fail=$((fail + 1))
        continue
    fi
    pass=$((pass + 1))
done

for source in tests/errors/*.paper; do
    name=$(basename "$source" .paper)
    expect="tests/errors/$name.expect"
    "$PAPER_BIN" check "$source" >"$tmp/out" 2>"$tmp/err"
    status=$?
    if [[ $status -eq 0 ]]; then
        echo "FAIL error/$name: compiled successfully, expected failure"
        fail=$((fail + 1))
        continue
    fi
    if [[ -f "$expect" ]] && ! grep -qF "$(cat "$expect")" "$tmp/err"; then
        echo "FAIL error/$name: stderr missing expected text"
        echo "    expected: $(cat "$expect")"
        sed 's/^/    got: /' "$tmp/err"
        fail=$((fail + 1))
        continue
    fi
    pass=$((pass + 1))
done

# Library objects: compile with `--library`, import from PAPER_LIBPATH, link
# the object (and its transitive dependencies) into the consumer.
libdir="$tmp/libraries"
mkdir -p "$libdir"

if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/mathlib.paper --library \
    -o "$libdir/mathlib.o" >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL library compile mathlib"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" compile tests/libs/extra.paper --library -o "$libdir/extra.o" \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL library compile extra"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/consumer_extra.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/consumer_extra.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL library transitive dependency"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" check tests/libs/mathlib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL library check"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# C interoperability inside a library: the bridge is compiled into the object and
# the <C_LIB> name is recorded in .paper_exports, so the consumer links -lm
# without ever seeing the header.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/cmathlib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL C library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "clib m" "$libdir/cmathlib.o"; then
    echo "FAIL C library metadata: missing 'clib m'"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! nm "$libdir/cmathlib.o" | grep -q "paper_cwrap_cmathlib_sqrt"; then
    echo "FAIL C library metadata: wrapper symbol is not prefixed"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/cmath_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/cmath_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL C library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# Struct and method metadata: the consumer must be able to declare the imported
# struct, touch its fields, call its methods and pass it to a `T*` parameter.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/structlib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL struct library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "struct Vec2 struct 16 x:int64:0,y:int64:8" "$libdir/structlib.o"; then
    echo "FAIL struct library metadata: missing struct layout"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "method Counter add int64 int64" "$libdir/structlib.o"; then
    echo "FAIL struct library metadata: missing method signature"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "struct Box struct 8 corner:Vec2:0" "$libdir/structlib.o"; then
    echo "FAIL struct library metadata: missing forward-declared field type"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/struct_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/struct_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL struct library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/maplib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL Map library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "fn maplib_make Map<string,int64>" "$libdir/maplib.o"; then
    echo "FAIL Map library metadata: missing Map return type"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "struct mapbox struct 16 data:Map<string,int64>:0,marker:int64:8" \
    "$libdir/maplib.o"; then
    echo "FAIL Map library metadata: missing Map field type"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/map_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/map_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL Map library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# String/vector builtins crossing a library boundary: the object keeps the
# paper_string_* / paper_vec_* symbols undefined until the consumer links the
# runtime.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/vecstrlib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL vector/string library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "fn vecstr_round string string" "$libdir/vecstrlib.o"; then
    echo "FAIL vector/string library metadata: missing signature"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/vecstr_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/vecstr_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL vector/string library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# Namespaced library: qualified functions, constants and struct methods cross
# the object boundary and are called as `nslib.name`.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/nslib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL namespace library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "fn nslib.add_seed int64 int64" "$libdir/nslib.o"; then
    echo "FAIL namespace library metadata: missing qualified function"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "struct nslib.pair struct 16 a:int64:0,b:int64:8" "$libdir/nslib.o"; then
    echo "FAIL namespace library metadata: missing qualified struct"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "method nslib.pair total int64" "$libdir/nslib.o"; then
    echo "FAIL namespace library metadata: missing qualified method"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/ns_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/ns_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL namespace library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# Selective namespace imports and namespace visibility: import only `one` from
# twolib, and reject leaks of private types through public signatures.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/twolib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL selective import library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "fn one.value int64" "$libdir/twolib.o"; then
    echo "FAIL selective import metadata: missing one.value"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/twolib_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/twolib_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL selective import consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" check tests/libs/twolib_forbidden.paper >"$tmp/out" 2>"$tmp/err"; then
    echo "FAIL selective import exclusion: compiled successfully"
    fail=$((fail + 1))
elif ! grep -qF "unknown variable 'two'" "$tmp/err"; then
    echo "FAIL selective import exclusion: wrong error"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" check tests/libs/twolib_missing.paper >"$tmp/out" 2>"$tmp/err"; then
    echo "FAIL selective import namespace check: compiled successfully"
    fail=$((fail + 1))
elif ! grep -qF "has no exported namespace 'zzz'" "$tmp/err"; then
    echo "FAIL selective import namespace check: wrong error"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/privateleak.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    echo "FAIL private type export: compiled successfully"
    fail=$((fail + 1))
elif ! grep -qF "uses private type 'leak.hidden'" "$tmp/err"; then
    echo "FAIL private type export: wrong error"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

# Runtime failures inside a library must name the library's own source, not the
# consumer's: compile a library that divides by zero, run it through a consumer,
# and require the `(tests/libs/locationlib.paper:<line>)` suffix.
location_line=$(grep -n "return value / divisor" tests/libs/locationlib.paper | cut -d: -f1)
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/locationlib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL library compile locationlib"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/location_consumer.paper \
    >"$tmp/out" 2>"$tmp/err"
location_status=$?

if [[ -z "$location_line" ]]; then
    echo "FAIL library runtime location: division marker not found"
    fail=$((fail + 1))
elif [[ $location_status -ne 1 ]]; then
    echo "FAIL library runtime location: exit $location_status, expected 1"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
elif ! grep -qF "(tests/libs/locationlib.paper:$location_line)" "$tmp/err"; then
    echo "FAIL library runtime location: missing library source location"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if "$PAPER_BIN" compile tests/libs/bad_main.paper --library -o "$tmp/bad_main.o" \
    >"$tmp/out" 2>"$tmp/err"; then
    echo "FAIL library main rejection: compiled successfully"
    fail=$((fail + 1))
elif ! grep -qF "not allowed in a library" "$tmp/err"; then
    echo "FAIL library main rejection: wrong error"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBPATH="$libdir" "$PAPER_BIN" check tests/libs/consumer_conflict.paper \
    >"$tmp/out" 2>"$tmp/err"; then
    echo "FAIL library name conflict: compiled successfully"
    fail=$((fail + 1))
elif ! grep -qF "duplicate function 'add'" "$tmp/err"; then
    echo "FAIL library name conflict: wrong error"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$tmp/no-libraries" PAPER_LIBPATH="" \
    "$PAPER_BIN" run tests/libs/consumer_missing.paper \
    >"$tmp/out" 2>"$tmp/err"; then
    echo "FAIL missing library: compiled successfully"
    fail=$((fail + 1))
elif ! grep -qF "cannot find Paper library 'missinglib.o'" "$tmp/err"; then
    echo "FAIL missing library: wrong error"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

# The bundled math library is pure Paper: compile it into the temporary store
# and check the results against the same values libm would produce.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile math/math.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL math library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/math_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/math_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL math library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# The bundled StringMath library: a class API backed by small C helpers for the
# two byte-level operations Paper cannot express on a `string*` (read a byte,
# copy a range into a caller buffer).
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile StringMath/StringMath.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL StringMath library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/stringmath_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/stringmath_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL StringMath library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# Bundled Threads library: class API over pthread_create/join/cancel. The C
# bridge is merged into Threads.o; the consumer links -lpthread from metadata.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile Threads/Threads.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL Threads library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/threads_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/threads_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL Threads library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# Feature library: exported compile-time constants, Vector<Struct> parameters,
# bytes parameters/returns and self-referential struct fields through a .o.
if PAPER_LIBDIR="$libdir" "$PAPER_BIN" compile tests/libs/featurelib.paper --library \
    >"$tmp/out" 2>"$tmp/err"; then
    pass=$((pass + 1))
else
    echo "FAIL feature library compile"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if ! grep -a -q "paperlib 2" "$libdir/featurelib.o"; then
    echo "FAIL feature library metadata: missing paperlib 2 header"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "const FEATURE_LIMIT int64 3" "$libdir/featurelib.o"; then
    echo "FAIL feature library metadata: missing exported constant"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if ! grep -a -q "method Node total int64 Vector<Node>" "$libdir/featurelib.o" &&
   ! grep -a -q "fn node_total int64 Vector<Node>" "$libdir/featurelib.o"; then
    echo "FAIL feature library metadata: missing Vector<Struct> signature"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

if PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
    "$PAPER_BIN" run tests/libs/feature_consumer.paper \
    >"$tmp/out" 2>"$tmp/err" &&
    diff -u tests/libs/feature_consumer.expect "$tmp/out" >"$tmp/diff"; then
    pass=$((pass + 1))
else
    echo "FAIL feature library consumer"
    sed 's/^/    /' "$tmp/diff" 2>/dev/null || sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

# Paper-hosted runtime: build the four .paper runtime objects with the exact
# `paper_*` symbol names, merge them, and run a representative slice of the
# suite against the merged object instead of the embedded C++ runtime.
runtime_dir="$tmp/runtime"
mkdir -p "$runtime_dir"
runtime_built=1
for runtime_file in MainLib StdFileIO Rnd_O Vector Maps; do
    if ! PAPER_LIBDIR="$runtime_dir" "$PAPER_BIN" compile "runtime/$runtime_file.paper" \
        --library --runtime-symbols -o "$runtime_dir/$runtime_file.o" \
        >"$tmp/out" 2>"$tmp/err"; then
        echo "FAIL Paper runtime build: $runtime_file"
        sed 's/^/    /' "$tmp/err"
        fail=$((fail + 1))
        runtime_built=0
        break
    fi
done

if [[ $runtime_built -eq 1 ]]; then
    if ld -r -o "$runtime_dir/paper_runtime.o" \
        "$runtime_dir/MainLib.o" "$runtime_dir/StdFileIO.o" \
        "$runtime_dir/Rnd_O.o" "$runtime_dir/Vector.o" \
        "$runtime_dir/Maps.o" >"$tmp/out" 2>"$tmp/err"; then
        pass=$((pass + 1))
    else
        echo "FAIL Paper runtime merge"
        sed 's/^/    /' "$tmp/err"
        fail=$((fail + 1))
        runtime_built=0
    fi
fi

if [[ $runtime_built -eq 1 ]]; then
    for name in hello dynamic_ops vector rnd fileio file_random bytes \
                parse_numbers sys eprint constants recursive_struct map \
                vector_struct maps string_format file_read_all string_builtins \
                vector_mutate string_split; do
        source="tests/cases/$name.paper"
        expect="tests/cases/$name.expect"
        experr="tests/cases/$name.experr"
        "$PAPER_BIN" run "$source" --runtime "$runtime_dir/paper_runtime.o" \
            >"$tmp/out" 2>"$tmp/err"
        status=$?
        if [[ $status -ne 0 ]]; then
            echo "FAIL Paper runtime/$name: exit $status"
            sed 's/^/    /' "$tmp/err"
            fail=$((fail + 1))
            continue
        fi
        if [[ -f "$expect" ]] && ! diff -u "$expect" "$tmp/out" >"$tmp/diff"; then
            echo "FAIL Paper runtime/$name: stdout mismatch"
            sed 's/^/    /' "$tmp/diff"
            fail=$((fail + 1))
            continue
        fi
        if [[ -f "$experr" ]] && ! grep -qF "$(cat "$experr")" "$tmp/err"; then
            echo "FAIL Paper runtime/$name: stderr mismatch"
            sed 's/^/    /' "$tmp/err"
            fail=$((fail + 1))
            continue
        fi
        pass=$((pass + 1))
    done
fi

if "$PAPER_BIN" build tests/cases/hello.paper -o "$tmp/hello" >"$tmp/out" 2>"$tmp/err"; then
    output=$("$tmp/hello")
    if [[ "$output" == "hello, paper" ]]; then
        pass=$((pass + 1))
    else
        echo "FAIL build -o: unexpected output '$output'"
        fail=$((fail + 1))
    fi
else
    echo "FAIL build -o"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

if "$PAPER_BIN" asm tests/cases/hello.paper >"$tmp/hello.s" 2>"$tmp/err" &&
    grep -q "paper_fn_main\|^main:" "$tmp/hello.s" &&
    grep -q "call paper_print" "$tmp/hello.s"; then
    pass=$((pass + 1))
else
    echo "FAIL paper asm"
    sed 's/^/    /' "$tmp/err"
    fail=$((fail + 1))
fi

echo
echo "passed: $pass, failed: $fail"
[[ $fail -eq 0 ]]
