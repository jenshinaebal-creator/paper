#!/usr/bin/env bash
# Differential harness: bootstrap seed / baseline vs current Paper compilers.
#
# For every test program, both compilers compile and run it; stdout, stderr and
# exit status must match byte for byte. For every error case both compilers must
# reject it with the same bytes. For libraries, each compiler builds its own
# object store and the consumers run against it.
#
#   tests/differential.sh [baseline] [stageN...]
#
# `paper asm` output is also compared for every case and library: the generated
# assembly and `.paper_exports` metadata must be identical, not merely behave
# the same. With no arguments the baseline is ./paper and the stage list is the
# checked-in bootstrap seed.
set -u

cd "$(dirname "$0")/.."

stage0=${1:-./paper}
shift || true
stages=("$@")
if [[ ${#stages[@]} -eq 0 ]]; then
    stages=(compiler/bootstrap/paper)
fi
for stage in "${stages[@]}"; do
    if [[ ! -x "$stage" ]]; then
        echo "differential: missing compiler $stage" >&2
        exit 2
    fi
done

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
pass=0
fail=0

note_fail() {
    echo "DIFF $1"
    shift
    sed 's/^/    /' "$@" 2>/dev/null | head -20
    fail=$((fail + 1))
}

# Exact asm parity between stage0 and every stage.
for source in tests/cases/*.paper tests/errors/*.paper tests/libs/*.paper; do
    name=$(basename "$source" .paper)
    mode=()
    case "$source" in
        tests/libs/*) mode=(--library) ;;
    esac
    "$stage0" asm "$source" "${mode[@]}" >"$tmp/asm0" 2>"$tmp/err0"
    status0=$?
    for stage in "${stages[@]}"; do
        "$stage" asm "$source" "${mode[@]}" >"$tmp/asmN" 2>"$tmp/errN"
        statusN=$?
        if [[ $status0 -ne $statusN ]]; then
            note_fail "asm/$name $stage: status $status0 vs $statusN" "$tmp/err0" "$tmp/errN"
            continue
        fi
        if [[ $status0 -eq 0 ]] && ! cmp -s "$tmp/asm0" "$tmp/asmN"; then
            diff -u "$tmp/asm0" "$tmp/asmN" >"$tmp/diff"
            note_fail "asm/$name $stage: output differs" "$tmp/diff"
            continue
        fi
        if [[ $status0 -ne 0 ]] && ! cmp -s "$tmp/err0" "$tmp/errN"; then
            diff -u "$tmp/err0" "$tmp/errN" >"$tmp/diff"
            note_fail "asm-error/$name $stage: diagnostics differ" "$tmp/diff"
            continue
        fi
    done
done

# Program behaviour.
for source in tests/cases/*.paper; do
    name=$(basename "$source" .paper)
    args=()
    [[ -f "tests/cases/$name.args" ]] && read -r -a args <"tests/cases/$name.args"
    stdin=/dev/null
    [[ -f "tests/cases/$name.in" ]] && stdin="tests/cases/$name.in"

    run0=("$stage0" run "$source")
    [[ ${#args[@]} -gt 0 ]] && run0+=(-- "${args[@]}")
    "${run0[@]}" <"$stdin" >"$tmp/out0" 2>"$tmp/err0"
    status0=$?
    for stage in "${stages[@]}"; do
        runN=("$stage" run "$source")
        [[ ${#args[@]} -gt 0 ]] && runN+=(-- "${args[@]}")
        "${runN[@]}" <"$stdin" >"$tmp/outN" 2>"$tmp/errN"
        statusN=$?
        if [[ $status0 -ne $statusN ]]; then
            note_fail "run/$name $stage: exit $status0 vs $statusN" "$tmp/err0" "$tmp/errN"
            continue
        fi
        if ! cmp -s "$tmp/out0" "$tmp/outN"; then
            diff -u "$tmp/out0" "$tmp/outN" >"$tmp/diff"
            note_fail "run/$name $stage: stdout differs" "$tmp/diff"
            continue
        fi
        if ! cmp -s "$tmp/err0" "$tmp/errN"; then
            diff -u "$tmp/err0" "$tmp/errN" >"$tmp/diff"
            note_fail "run/$name $stage: stderr differs" "$tmp/diff"
            continue
        fi
    done
    pass=$((pass + 1))
done

# Compile-error diagnostics.
for source in tests/errors/*.paper; do
    name=$(basename "$source" .paper)
    "$stage0" check "$source" >"$tmp/out0" 2>"$tmp/err0"
    status0=$?
    for stage in "${stages[@]}"; do
        "$stage" check "$source" >"$tmp/outN" 2>"$tmp/errN"
        statusN=$?
        if [[ $status0 -ne $statusN ]]; then
            note_fail "error/$name $stage: exit $status0 vs $statusN"
            continue
        fi
        if ! cmp -s "$tmp/out0" "$tmp/outN"; then
            note_fail "error/$name $stage: stdout differs" "$tmp/out0" "$tmp/outN"
            continue
        fi
        if ! cmp -s "$tmp/err0" "$tmp/errN"; then
            diff -u "$tmp/err0" "$tmp/errN" >"$tmp/diff"
            note_fail "error/$name $stage: stderr differs" "$tmp/diff"
            continue
        fi
    done
    pass=$((pass + 1))
done

# Libraries and consumers. Each compiler gets its own store; the consumers run
# against the objects built by that same compiler.
libsources=(tests/libs/mathlib.paper tests/libs/extra.paper tests/libs/cmathlib.paper
            tests/libs/structlib.paper tests/libs/featurelib.paper
            math/math.paper StringMath/StringMath.paper)
consumers=(consumer consumer_extra cmath_consumer struct_consumer feature_consumer
           math_consumer stringmath_consumer)

for stage_index in 0 $(seq 1 ${#stages[@]}); do
    if [[ $stage_index -eq 0 ]]; then
        compiler=$stage0
        tag=stage0
    else
        compiler=${stages[$((stage_index - 1))]}
        tag=$(basename "$compiler")
    fi
    libdir="$tmp/libs-$tag"
    mkdir -p "$libdir"
    for source in "${libsources[@]}"; do
        if ! PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
            "$compiler" compile "$source" --library >"$tmp/outN" 2>"$tmp/errN"; then
            note_fail "libcompile/$(basename "$source") $tag" "$tmp/errN"
            continue
        fi
        # `paper compile` names the object after the source basename.
        obj="$libdir/$(basename "$source" .paper).o"
        if [[ ! -f "$obj" ]]; then
            echo "DIFF libcompile/$(basename "$source") $tag: missing $obj"
            fail=$((fail + 1))
            continue
        fi
        pass=$((pass + 1))
    done
    for consumer in "${consumers[@]}"; do
        PAPER_LIBDIR="$libdir" PAPER_LIBPATH="$libdir" \
            "$compiler" run "tests/libs/$consumer.paper" \
            >"$tmp/out-$tag-$consumer" 2>"$tmp/err-$tag-$consumer"
        echo $? >"$tmp/status-$tag-$consumer"
    done
done

for consumer in "${consumers[@]}"; do
    for stage in "${stages[@]}"; do
        tag=$(basename "$stage")
        if [[ "$(cat "$tmp/status-stage0-$consumer")" != "$(cat "$tmp/status-$tag-$consumer")" ]]; then
            note_fail "libconsumer/$consumer $tag: exit differs"
            continue
        fi
        if ! cmp -s "$tmp/out-stage0-$consumer" "$tmp/out-$tag-$consumer"; then
            diff -u "$tmp/out-stage0-$consumer" "$tmp/out-$tag-$consumer" >"$tmp/diff"
            note_fail "libconsumer/$consumer $tag: stdout differs" "$tmp/diff"
            continue
        fi
        if ! cmp -s "$tmp/err-stage0-$consumer" "$tmp/err-$tag-$consumer"; then
            diff -u "$tmp/err-stage0-$consumer" "$tmp/err-$tag-$consumer" >"$tmp/diff"
            note_fail "libconsumer/$consumer $tag: stderr differs" "$tmp/diff"
            continue
        fi
    done
    pass=$((pass + 1))
done

echo
echo "differential: passed $pass, failed $fail"
[[ $fail -eq 0 ]]
