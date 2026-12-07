#!/usr/bin/env node
// Gate oracle: build both PaperDB implementations, generate a deterministic
// dataset, run the requested workloads and require Paper to beat C++ (-O3).
// Prints a single success-only marker after every assertion passes.
import { spawnSync } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";

const root = path.resolve(import.meta.dirname, "..");
const args = process.argv.slice(2);
function arg(name, fallback) {
    const i = args.indexOf(name);
    return i >= 0 && i + 1 < args.length ? args[i + 1] : fallback;
}
const single = arg("--workload", "");
const rows = Number(arg("--rows", "1000000"));
const large = args.includes("--large");
const workloads = ["filter_sum", "group", "sort", "join", "string", "csv", "parallel"];
const selected = single ? [single] : (large ? ["filter_sum"] : workloads);
if (single && !workloads.includes(single)) {
    console.error(`unknown workload: ${single}`);
    process.exit(2);
}

function run(cmd, argv, env = {}) {
    const result = spawnSync(cmd, argv, {
        cwd: root,
        encoding: "utf8",
        env: { ...process.env, ...env },
        maxBuffer: 64 * 1024 * 1024,
        timeout: 600000,
    });
    if (result.status !== 0) {
        console.error(`command failed: ${cmd} ${argv.join(" ")}`);
        console.error(result.stdout);
        console.error(result.stderr);
        process.exit(1);
    }
    return result.stdout;
}

run("make", ["-C", "benchmarks/cpp"]);
run("./benchmarks/paper/build.sh", [], { PAPER: process.env.PAPER || "./paper" });

const data = mkdtempSync(path.join(tmpdir(), "paperdb-gate-"));
try {
    run("./benchmarks/cpp/paperdb_cpp", ["gen", String(rows), data]);
    const libEnv = {
        PAPER_LIBDIR: path.join(root, "benchmarks/paper/libs"),
        PAPER_LIBPATH: path.join(root, "benchmarks/paper/libs"),
    };
    let cppTotal = 0;
    let paperTotal = 0;
    for (const workload of selected) {
        const cpp = run("./benchmarks/cpp/paperdb_cpp", ["bench", workload, data, "8"]);
        const paper = run("./benchmarks/paper/paperdb_paper", ["bench", workload, data, "8"], libEnv);
        const pick = (line, key) => {
            const m = line.match(new RegExp(`${key}=([-0-9.]+)`));
            if (!m) {
                console.error(`missing ${key} in: ${line}`);
                process.exit(1);
            }
            return m[1];
        };
        const cppSum = pick(cpp, "checksum");
        const paperSum = pick(paper, "checksum");
        if (cppSum !== paperSum) {
            console.error(`${workload}: checksum mismatch cpp=${cppSum} paper=${paperSum}`);
            process.exit(1);
        }
        const metric = workload === "csv" ? "load_ms" : "query_ms";
        const cppMs = Number(pick(cpp, metric));
        const paperMs = Number(pick(paper, metric));
        const speedup = cppMs / paperMs;
        console.log(`${workload}: cpp=${cppMs} paper=${paperMs} speedup=${speedup.toFixed(3)}x`);
        if (!(speedup > 1.0)) {
            console.error(`${workload}: Paper is not faster (${speedup.toFixed(3)}x)`);
            process.exit(1);
        }
        cppTotal += cppMs;
        paperTotal += paperMs;
    }
    if (large) {
        // rows are already the requested size; the caller picks >1.2M so the
        // CSV exceeds the old 64 MiB runtime cap.
        if (rows < 1200000) {
            console.error("large check needs at least 1,200,000 rows");
            process.exit(1);
        }
        console.log("LARGE DATASET LOAD OK");
        process.exit(0);
    }
    if (single) {
        console.log(`${single} beats cpp`);
    } else {
        if (!(paperTotal < cppTotal)) {
            console.error(`aggregate: Paper ${paperTotal}ms is not below C++ ${cppTotal}ms`);
            process.exit(1);
        }
        console.log(`aggregate: cpp=${cppTotal.toFixed(3)} paper=${paperTotal.toFixed(3)}`);
        console.log("ALL WORKLOADS BEAT CPP");
    }
} finally {
    rmSync(data, { recursive: true, force: true });
}
