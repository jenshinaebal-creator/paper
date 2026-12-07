# PaperDB benchmark contract

Both implementations must produce the same dataset, the same checksums and the
same one-line benchmark output. C++ is compiled with exactly `-O3`; Paper is
compiled by `./paper` (optimizer enabled).

## Layout

```
benchmarks/cpp/        C++ implementation + Makefile
benchmarks/paper/      Paper implementation + build.sh
benchmarks/run.sh      builds both, generates data, runs workloads, prints table
benchmarks/data/       generated CSVs (gitignored)
```

## CLI

```
paperdb gen <rows> <dir>                       # write fact.csv + dims.csv
paperdb bench <workload> <dir> [workers]       # load, run, print one line
paperdb sql <dir> "<query>"                    # run one SQL query, print rows
```

Build outputs are `benchmarks/cpp/paperdb_cpp` and
`benchmarks/paper/paperdb_paper`.

## Dataset

`fact.csv` columns/header: `id,grp,val,score,flag,name`

For `i` in `0 .. rows-1`, with unsigned 64-bit arithmetic:

```
id    = i
grp   = i % 1024
val   = ((uint64)i * 2654435761 + 12345) & 0x3fffffffffffffff
score = (val % 100000) / 100.0
flag  = (i % 3 == 0)
name  = "user_" + decimal(i % 100) + "_" + WORDS[i % 8]
WORDS = alpha,beta,gamma,delta,epsilon,zeta,eta,theta
```

CSV text: header, then one row per line, comma separated, no spaces:
`<id>,<grp>,<val>,<score with exactly two decimals>,<true|false>,<name>`
Example: `0,0,12345,45.67,true,user_0_alpha`

`dims.csv` columns/header: `grp,label`
For `g` in `0 .. 1023`: `g,group_<g>`.

## Benchmarks

`bench` loads both CSVs (fact always; dims only for `join`), runs the workload
once for the checksum, then runs it 3 times and reports the median query time.
Checksums use wrapping signed 64-bit arithmetic (two's complement).

| workload | operation | checksum |
|---|---|---|
| `filter_sum` | WHERE (val & 1023) == 0, SUM(val) | sum of matching val |
| `group` | GROUP BY grp over all rows: COUNT, SUM(val), MIN(val), MAX(val) | sum over groups of `count + 3*sum + 5*min + 7*max` |
| `sort` | ORDER BY val DESC, id ASC LIMIT 1000 | sum of the 1000 selected val |
| `join` | INNER JOIN dims ON grp; WHERE flag; SUM(val) | sum of joined val |
| `string` | WHERE name starts with `user_1`, COUNT(*) and SUM(strlen(name)) | `count*1000003 + sum(len)` |
| `csv` | parse fact.csv only, no query | `sum(id) + 3*sum(val) + 7*sum(len(name))` |
| `parallel` | same as `filter_sum`, using `workers` threads (default 8) | sum of matching val |

`rows` reported equals the parsed fact row count. For the `csv` workload the
query is the parse itself, so compare `load_ms` (the harness reports `query_ms`
for every workload and uses `load_ms` for `csv`).

## Output

One line on stdout, exactly:

```
workload=<name> rows=<n> checksum=<int64> load_ms=<float3> query_ms=<float3>
```

`load_ms` covers CSV parsing for the loaded tables; `query_ms` is the median of
the three timed executions.

## SQL subset (for `paperdb sql`)

```
SELECT [DISTINCT] <select-list> FROM fact [alias] [join]
  [WHERE <expr>] [GROUP BY <column>] [ORDER BY <column> [ASC|DESC][, ...]]
  [LIMIT <n>]

join        := [INNER|LEFT] JOIN dims ON fact.grp = dims.grp
select-list := * | item [, item]
item        := col [AS alias] | COUNT(*) | SUM(col) | AVG(col) | MIN(col) | MAX(col)
expr        := comparison (AND|OR comparison)*, parentheses, NOT
comparison  := column | integer | string literal, op in = != < > <= >=
```

Output SQL results as CSV rows on stdout (no header unless `SELECT *`, which
prints the source header first). This path is for feature coverage, not
benchmark timing.
