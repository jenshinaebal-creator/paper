---
name: update-paper
description: Reconcile the `paper` and `paper-library` skills with the Paper repository's actual documentation and behavior after language, runtime, CLI, library or metadata changes. Use when AGENTS.md, README.md, docs.html, examples or tests changed, when a compiler feature landed and the skills may be stale, when asked to refresh/sync/update the Paper skills, or when a skill claim conflicts with `paper --help`, `make test` or reproduced behavior. Covers drift detection, claim-by-claim evidence, surgical skill edits, verification gates and contradiction reporting.
---

# Updating the Paper skills

The `paper` and `paper-library` skills are **derived digests**: fast, accurate
operating notes for writing Paper code and building libraries. The repository
docs are the source material; the compiler and tests are the truth. This skill
is the procedure that keeps the digests true without copying the docs.

Two skills, one body of knowledge:

| Skill | Owns |
|---|---|
| `paper` | language syntax, types, conversions, runtime builtins, C interop, errors, examples, CLI basics |
| `paper-library` | `.o` packaging, exported surface design, metadata, dependency chains, library consumers, library diagnostics |

If a fact belongs to both (e.g. C works in libraries), keep the full treatment
in `paper-library` and a short pointer in `paper`.

## Source hierarchy

Read in this order and treat conflicts as findings:

1. **Behavior** — `./paper` itself, `src/*.paper`, `runtime/*.paper`, `tests/` fixtures. This is what
   users will experience. A claim in any document that behavior contradicts is
   a doc bug, not a new fact.
2. **`AGENTS.md`** — the living specification and repo map.
3. **`README.md`** — the user-facing language guide and command table.
4. **`docs.html`** — the complete self-contained reference; richest detail,
   most likely to lag behind code.
5. **`examples/`** and `examples/README.md` — compiled programs and their index.
6. **The skills** — derived; update last, never use as evidence.

Exception: when the ticket is "document a planned feature", the plan/spec is the
source. Outside that, do not write a skill claim that no code path or test
supports.

## Hard scope

Default deliverable is **edits to the two skill directories only**:

```text
.opencode/skills/paper/SKILL.md
.opencode/skills/paper/references/{language,stdlib,recipes}.md
.opencode/skills/paper-library/SKILL.md
.opencode/skills/paper-library/references/{build-and-link,export-surface,recipes}.md
```

Do not edit `src/`, `tests/`, `docs.html`, `README.md`, `AGENTS.md`,
`install.sh`, `examples/` or `makefile` unless the ticket says to sync docs or
fix the compiler. Exception: an unambiguous stale version stamp (`docs.html`
footer vs `paper --version`) may be corrected in place and named in the report.
If you find docs that contradict behavior, collect them and report; fix them
only when asked. Never silently "correct" the docs while updating skills.

## Workflow

### 0. Freeze the baseline

```sh
git status --short                     # user work in flight? read it first
git log --oneline -8                   # what changed recently
make                                   # compiler builds
./paper --version                      # version stamp to reconcile
make test                              # baseline: must be green before edits
```

Record the version and test count. If the baseline is red, fix nothing in the
skills yet: report the failing test as a blocker, because every claim you
verify will be suspect.

### 1. Inventory the corpus

```sh
wc -l AGENTS.md README.md docs.html examples/README.md
ls tests/cases tests/errors tests/libs
grep -n '^## \|^### ' AGENTS.md README.md
grep -o '<h2 id="[^"]*"' docs.html
grep -o '<h3 id="[^"]*"' docs.html
```

`docs.html`'s table of contents is generated at runtime from `<h2 id>` and
`<h3 id>`; never hand-edit a TOC.

### 2. Build a claim list from the skills

Sweep both skills top to bottom and list every *checkable* claim, not prose:

* CLI commands, flags, output paths, exit behavior,
* syntax forms and grammar snippets,
* type names, sizes, conversions, operator rules,
* runtime signatures and buffer constraints,
* struct/class layout and privacy rules,
* library naming/search/metadata/`clib` rules,
* exact diagnostics and exit codes,
* bundled library function names and behavior,
* version strings and source-of-truth references.

Do not attempt to verify every sentence; verify the claims a user would act on.

### 3. Sweep topics with `references/sync-matrix.md`

That matrix maps each topic to its anchors in AGENTS/README/docs.html, the
skills that own it, and the evidence that settles it. For each topic:

1. Read the doc sections at the anchors.
2. Read the current skill text.
3. Reproduce the behavior with the evidence command.
4. Write down one of: **matches**, **stale**, **missing**, **contradiction**.

Only `stale` and `missing` produce skill edits. A `contradiction` between docs
and behavior is a finding to report; encode the behavior in the skill and name
the doc drift in the final note.

### 4. Classify the drift

| Class | Example | Skill response |
|---|---|---|
| Removal | `for` loops never existed, a flag vanished | delete or replace; grep the skills for the old name everywhere |
| Rename | builtin or type renamed | update every occurrence and the error cookbook's diagnostics |
| New feature | structs/classes landed, C-in-library landed, metadata v2 | add minimal syntax + one example + a verification command; do not dump the spec |
| Signature change | parameter type/order, return type, buffer size | update the cheat sheet, table row, and the compile-time example |
| Diagnostic change | error text changed | update the exact string in error tables; regenerate from `tests/errors/*.expect` |
| Path/flag change | default output dir, `--keep`, `PAPER_LIBPATH` | update command blocks and path tables |
| Behavior change | defaults export, privacy, bounds, exit codes | update rules and gotchas; check the library surface reference |
| New limitation | feature removed or unsupported on a target | add to limitations, do not bury it |
| Version/documentation drift | `paper --version` vs docs footer/eyebrow | fix only if allowed; report otherwise |

### 5. Edit surgically

Rules of the house:

* **Preserve shape.** `paper/SKILL.md` is a scannable one-pager: cheat sheet,
  ten rules, references. `paper-library/SKILL.md` is packaging workflow plus
  gates. Put depth in `references/`.
* **One fact, one home.** Runtime signatures live in `paper/references/
  stdlib.md`; library metadata and exports live in
  `paper-library/references/build-and-link.md`. Other files point.
* **Do not copy prose.** Rewrite as an instruction the reader can act on. If a
  paragraph from `docs.html` would be pasted verbatim, it belongs in the docs,
  not the skill.
* **Every code fence must compile.** New syntax gets a minimal program that
  passes `./paper check`; library snippets get a real `.o` + consumer run.
* **Keep the error cookbook exact.** Quote diagnostics character-for-character
  from a real run or `tests/errors/<name>.expect`.
* **Update cross-links.** If a new topic needs a reference file, add it to the
  skill's References section and to `update-paper`'s matrix.
* **No dates, no "as of" markers, no changelog.** Skills describe the current
  compiler. Version stamps live in the repo, and stale stamps are drift.
* **Firewall the artifact.** The skill text is documentation: clean ASCII/
  Markdown, no persona voice, no commentary about the update process.

### 6. Verify every edit

Use `references/verification.md`. Minimum gates:

```sh
make test                              # 0 failures
./paper --version                      # version claims consistent
./paper --help                         # CLI claims consistent
```

Plus, for each changed area:

* new/changed `paper` snippet → `./paper check /tmp/snippet.paper` (and `run`
  when output matters),
* changed CLI/path → run the command in a scratch dir,
* changed library claim → compile a library into a scratch store, inspect with
  `readelf -p .paper_exports`, run a consumer,
* changed bundled library claim → compile from `math/`, `StringMath/`,
  `Threads/` or
  `PaperWindow/` into a scratch store and run the documented call,
* changed diagnostic → reproduce it and diff the string against the skill,
* all referenced skill files exist and all fences carry a language tag.

### 7. Report like an engineer

End with:

* files changed and the one-line reason per file,
* evidence per change (command/test that proves it),
* doc contradictions left untouched, with file:line,
* anything you could not verify, named honestly.

No claim of "synced" without a passing command behind it.

## Documentation traps

* **`docs.html` escapes `<` and `>`** in `<code>`/`<pre>` (`&lt;IMPORT&gt;`).
  When copying a snippet out, unescape it before compiling.
* **The TOC is generated** from `main h2[id], main h3[id]`; adding a section
  means adding a unique `id`, not a nav entry.
* **README and docs.html disagree in depth, not intent.** When they conflict,
  behavior decides; when both lag, `AGENTS.md` is the specification to update
  later.
* **`tests/errors/*.expect` are substring assertions**, not full messages. The
  actual diagnostic may include a path or column; quote only the stable part.
* **The `paper` skill directory is gitignored** by the bare `paper` pattern in
  `.gitignore`. Edits still land on disk; `git status` will not show them. Do
  not "fix" this while updating skills unless asked.
* **Bundled libraries need a store.** `math`, `StringMath`, `Threads` and
  `PaperWindow`
  live in `/lib/paper` after `./install.sh`; verify with `PAPER_LIBDIR` pointing
  at a scratch build instead of assuming installation.
* **`paper check`/`paper asm` do not compile the C bridge.** Verifying C claims
  requires `paper build`, `paper run` or `paper compile --library`.
* **Skills are ignored by Git but loaded by the harness at start.** A running
  session may keep the old description until reload; file contents are still
  authoritative for readers.

## When the docs themselves changed

If the ticket includes "sync the docs too", add this layer after skill edits:

1. Update `AGENTS.md` first (spec), then `README.md` (guide), then
   `docs.html` (reference), then `examples/README.md` if example coverage
   changed.
2. Keep the version string in `src/driver.paper` (usage and
   `--version`), the docs eyebrow and
   the docs footer equal. Grep for old versions after editing.
3. Re-run `make test`; docs changes do not excuse a red suite.
4. Only then commit/ship.

## References

* `references/sync-matrix.md` — topic → AGENTS/README/docs anchors → owning
  skill sections → verification evidence.
* `references/verification.md` — exact commands, scratch-store recipes,
  metadata/version/skill lint checks, and three worked drift case studies.
* `scripts/doc-facts.sh` — read-only dump of the version, CLI usage, builtin
  imports, metadata keys, doc version stamps and file inventory, for a fast
  before/after diff.
