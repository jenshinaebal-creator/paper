#!/usr/bin/env bash
# Build PaperDB in both languages, generate the dataset and compare workloads.
#   ROWS=2000000 WORKERS=8 ./benchmarks/run.sh
set -euo pipefail
cd "$(dirname "$0")/.."

ROWS=${ROWS:-2000000}
WORKERS=${WORKERS:-8}
PAPER=${PAPER:-./paper}
DATA=${DATA:-benchmarks/data}
CPP=benchmarks/cpp/paperdb_cpp
PAPERDB=benchmarks/paper/paperdb_paper
PAPER_LIBS=benchmarks/paper/libs

mkdir -p "$DATA" "$PAPER_LIBS"

printf '==> building C++ (-O3)\n'
make -C benchmarks/cpp >/dev/null

printf '==> building Threads.o + PaperDB (Paper)\n'
PAPER="$PAPER" ./benchmarks/paper/build.sh >/dev/null

if [[ ! -f "$DATA/fact.csv" || ! -f "$DATA/dims.csv" || \
      ${REGEN:-0} == 1 ]]; then
    printf '==> generating %s rows\n' "$ROWS"
    "$CPP" gen "$ROWS" "$DATA" >/dev/null
fi

WORKLOADS=(filter_sum group sort join string csv parallel)
printf '\n%-12s %14s %14s %10s %12s\n' workload cpp_query_ms paper_query_ms speedup checksum
failed=0
for workload in "${WORKLOADS[@]}"; do
    cpp=$("$CPP" bench "$workload" "$DATA" "$WORKERS" | tail -n 1)
    paper=$(PAPER_LIBDIR="$PAPER_LIBS" PAPER_LIBPATH="$PAPER_LIBS" \
        "$PAPERDB" bench "$workload" "$DATA" "$WORKERS" | tail -n 1)
    cpp_ms=$(sed -n 's/.*query_ms=\([0-9.]*\).*/\1/p' <<<"$cpp")
    paper_ms=$(sed -n 's/.*query_ms=\([0-9.]*\).*/\1/p' <<<"$paper")
    cpp_sum=$(sed -n 's/.*checksum=\([-0-9]*\).*/\1/p' <<<"$cpp")
    paper_sum=$(sed -n 's/.*checksum=\([-0-9]*\).*/\1/p' <<<"$paper")
    if [[ -z "$cpp_ms" || -z "$paper_ms" ]]; then
        printf '%-12s ERROR: could not parse benchmark output\n' "$workload"
        printf '  cpp:   %s\n  paper: %s\n' "$cpp" "$paper"
        failed=1
        continue
    fi
    if [[ "$cpp_sum" != "$paper_sum" ]]; then
        printf '%-12s CHECKSUM MISMATCH cpp=%s paper=%s\n' \
            "$workload" "$cpp_sum" "$paper_sum"
        failed=1
        continue
    fi
    if [[ "$workload" == "csv" ]]; then
        cpp_ms=$(sed -n 's/.*load_ms=\([0-9.]*\).*/\1/p' <<<"$cpp")
        paper_ms=$(sed -n 's/.*load_ms=\([0-9.]*\).*/\1/p' <<<"$paper")
    fi
    speedup=$(awk -v c="$cpp_ms" -v p="$paper_ms" 'BEGIN {
        if (p <= 0) printf "inf"; else printf "%.2fx", c / p
    }')
    printf '%-12s %14s %14s %10s %12s\n' \
        "$workload" "$cpp_ms" "$paper_ms" "$speedup" "$cpp_sum"
done

if [[ $failed -ne 0 ]]; then
    echo
    echo "benchmark failed (checksum mismatch or unparseable output)" >&2
    exit 1
fi
printf '\nspeedup = C++ query time / Paper query time (higher is better for Paper)\n'
