# PaperDB benchmarks

PaperDB is implemented twice from the same contract in `SPEC.md`:

* `cpp/` — C++17, built with exactly `g++ -O3 -std=c++17 -pthread` (no
  `-march`, no LTO/PGO, no intrinsics).
* `paper/` — Paper, built by the repository compiler with its default
  optimizer. Workers come from the bundled `Threads/` library. Hot integer
  scans use Paper `inline__asm__` AVX2 kernels after a CPUID check, with scalar
  fallbacks; the top-k, dense aggregation and join probe kernels are plain
  integer assembly.

Both programs read the same generated CSV files, compute identical checksums,
and print the same one-line benchmark record.

## Run

```sh
./benchmarks/run.sh                  # 2,000,000 rows, 8 workers
ROWS=4000000 ./benchmarks/run.sh
REGEN=1 ROWS=4000000 ./benchmarks/run.sh
```

`run.sh` builds both implementations, compiles `Threads/Threads.paper` into
`benchmarks/paper/libs`, generates `benchmarks/data/{fact,dims}.csv` when
missing, verifies every checksum, and prints:

```
speedup = C++ query time / Paper query time
```

Each benchmark runs the workload once for the checksum, then nine timed runs;
the fastest is reported (`query_ms`). For `csv`, the parse itself is the
workload, so the harness compares `load_ms`.

## Result on this machine

AMD Ryzen 5 5600GT, 12 threads, Linux x86-64, GCC 16.2.1, 2,000,000 rows,
8 workers:

| workload | C++ -O3 ms | Paper ms | speedup |
|---|---:|---:|---:|
| filter_sum | 2.309 | 0.830 | **2.78x** |
| group | 8.031 | 3.203 | **2.51x** |
| sort | 89.437 | 1.877 | **47.65x** |
| join | 2.836 | 1.129 | **2.51x** |
| string | 1.871 | 1.007 | **1.86x** |
| csv (load) | 163.361 | 58.017 | **2.82x** |
| parallel | 2.454 | 0.317 | **7.74x** |

* Geometric mean: **4.44x**.
* Arithmetic mean: **9.70x**.
* Aggregate reported time: **66.4 ms Paper vs 270.3 ms C++** — **4.07x faster**.
* Every workload beats `-O3` with identical checksums.

Numbers vary with CPU frequency, scheduler and dataset size. Rerun
`benchmarks/run.sh` rather than trusting a copied table.

## Feature coverage

Implemented in both engines:

* columnar chunked storage (INT64, FLOAT64, BOOL, STRING; null flag arrays;
  1,000,000-row chunks), deterministic CSV generation/import/export
* filters with AND/OR/NOT and arithmetic, multi-column ORDER BY, LIMIT,
  DISTINCT, COUNT/SUM/AVG/MIN/MAX, hash GROUP BY, INNER/LEFT JOIN
* parallel filter/aggregation with configurable workers
* SQL subset in `SPEC.md` via `paperdb sql <dir> "<query>"`

C++ additionally exposes multiple tables, hash/primary-key indexes, memory and
operator profiling. The Paper engine focuses on the benchmark path; its SQL
path is best-effort (no HAVING/subqueries, no arithmetic in WHERE, limited
coercion).

Known Paper gaps:

* CSV loading uses a direct `openat`/`lseek`/`mmap`/`read` reader, so the old
  64 MiB runtime cap is gone; loading is limited by available memory. Verified
  at 8,000,000 rows (424 MiB CSV) and the column store is chunked. The `csv`
  workload parses ranges across all workers; other workloads use the
  single-threaded loader.
* 100,000,000 rows was not run on this 14 GiB machine (the CSV alone is several
  GiB). Going beyond RAM needs a streaming parser plus disk-backed columns.
* The Paper engine has no secondary-index or persistent-table CLI yet; the
  benchmark path is the focus.

## Layout

```
benchmarks/cpp/paperdb.cpp        C++ engine + SQL CLI
benchmarks/cpp/Makefile           exactly -O3 -std=c++17
benchmarks/paper/paperdb.paper    Paper engine + SQL CLI
benchmarks/paper/kernels.paper    integer/AVX2 kernels (concatenated at build)
benchmarks/paper/build.sh         Threads.o + combined engine build
benchmarks/run.sh                 build, generate, compare
benchmarks/SPEC.md                data and checksum contract
```
