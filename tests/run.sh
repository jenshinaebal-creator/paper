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
for runtime_file in MainLib StdFileIO Rnd_O Vector; do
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
        "$runtime_dir/Rnd_O.o" "$runtime_dir/Vector.o" >"$tmp/out" 2>"$tmp/err"; then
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
                vector_struct; do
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
