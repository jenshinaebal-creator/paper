# Verification — proving a skill update

Every claim that changed in a skill needs a command behind it. These are the
commands, ordered from cheapest to most involved. Run them from the repo root
with `./paper` built (`make`).

## 1. Baseline

```sh
git status --short
git log --oneline -8
make
./paper --version
./paper --help
make test
```

Green suite before edits is the floor. Note the version and the pass count; if
either changes during the update and you did not intend it, stop.

## 2. Snippet harness

For language syntax you are adding or changing:

```sh
work=$(mktemp -d)
cat > "$work/probe.paper" <<'EOF'
<IMPORT>MainLib<IMPORT>
// ... the exact snippet from the skill ...
function<int> main() { return 0; };
EOF
./paper check "$work/probe.paper"       # must be silent, exit 0
./paper run "$work/probe.paper"         # when output/behavior matters
```

Rules:

* Copy the snippet from the skill verbatim, then add the smallest wrapper that
  makes it a complete program.
* A partial snippet that is not a program (e.g. an operator expression) needs
  the surrounding `main` and a `print`.
* Check the compile *and* the runtime output; a snippet can type-check and lie.
* Keep the harness in `/tmp`, never add probe files to the repo.

## 3. Diagnostics

```sh
grep -R "expected text" tests/errors/*.expect
cat > "$work/bad.paper" <<'EOF'
// the exact mistake quoted in the cookbook
EOF
./paper check "$work/bad.paper"; echo "exit=$?"
```

Quote the stable substring, not a path or column. If `tests/errors/*.expect`
already asserts the message, use that text plus the fresh run's full line to
update the skill's table.

## 4. CLI, paths and flags

Run each documented command:

```sh
./paper build "$work/hello.paper" -o "$work/hello" && "$work/hello"
./paper run "$work/hello.paper" -- one two
./paper asm "$work/hello.paper" | head -5
./paper asm "$work/hello.paper" --library | tail -5
./paper check "$work/hello.paper" --library      # must fail: main in a library
./paper --version
./paper --help
```

For output-path claims, point the store somewhere writable and observe:

```sh
store=$(mktemp -d)
PAPER_LIBDIR="$store" ./paper compile "$work/lib.paper" --library
ls "$store"
PAPER_LIBDIR="$store" ./paper compile "$work/lib.paper" --library -o Renamed.o
readelf -p .paper_exports "$store/Renamed.o" | head -20
```

Clean up with `rm -rf "$work" "$store"` when done.

## 5. Libraries and metadata

```sh
store=$(mktemp -d)
PAPER_LIBDIR="$store" ./paper check lib.paper --library
PAPER_LIBDIR="$store" ./paper compile lib.paper --library
readelf -p .paper_exports "$store/lib.o"
nm -g "$store/lib.o" | grep ' T paper_'
PAPER_LIBDIR="$store" ./paper run consumer.paper
```

What to assert, depending on the edited claim:

| Claim | Check |
|---|---|
| Export name/signature | `fn`/`method` lines in `readelf -p .paper_exports` |
| Struct layout | `struct <Name> struct <size> <fields>` line; consumer allocates/uses |
| Field privacy | consumer access fails with `field '…' is private` |
| Defaults not exported | consumer sees zeroed field even when library declares a default |
| Methods callable | consumer calls each documented method |
| C bridge | `nm` shows `paper_cwrap_<Library>_…`; `clib` line present; consumer links without header |
| Dependencies | transitive object links; direct import required for source visibility |
| Search order | remove `PAPER_LIBDIR`, rely on `PAPER_LIBPATH`/source dir, observe resolution |

## 6. Bundled libraries

Never assume `/lib/paper` is populated. Build into a scratch store:

```sh
store=$(mktemp -d)
PAPER_LIBDIR="$store" ./paper compile math/math.paper --library
PAPER_LIBDIR="$store" ./paper run tests/libs/math_consumer.paper

PAPER_LIBDIR="$store" ./paper compile StringMath/StringMath.paper --library
PAPER_LIBDIR="$store" ./paper compile Threads/Threads.paper --library
PAPER_LIBDIR="$store" ./paper run tests/libs/stringmath_consumer.paper

PAPER_LIBDIR="$store" ./paper compile PaperWindow/PaperWindow.paper --library
PAPER_LIBDIR="$store" ./paper run examples/paperwindow.paper -- 2
```

`StringMath` is class-based: instantiate `strmath` and call the exported
methods; metadata must show `struct strmath class 8` and three `method` lines.

Headless note: `examples/paperwindow.paper` exits 1 with a message when no
display exists, which is still a valid smoke test for the library build and the
`clib` link flag. On a display it prints mouse coordinates and exits 0 after the
poll cap.

## 7. Version stamps

There are three places to reconcile:

```sh
grep -n '2\.0\.0' src/driver.paper
./paper --version
grep -n 'Paper [0-9]' docs.html README.md
```

They must agree. The skills carry no version string; do not add one. If the
repo docs disagree with `paper --version`, that is doc drift to report (and fix
only when the ticket includes docs).

## 8. `docs.html` sanity

The TOC is generated from headings, so never edit it. Check structure instead:

```sh
# duplicate ids
grep -o 'id="[^"]*"' docs.html | sed 's/id="//;s/"//' | sort | uniq -d

# internal anchors that point at no id
grep -o 'href="#[^"]*"' docs.html | sed 's/href="#//;s/"//' | sort -u > /tmp/hrefs
grep -o 'id="[^"]*"' docs.html | sed 's/id="//;s/"//' | sort -u > /tmp/ids
comm -23 /tmp/hrefs /tmp/ids

# escaped code: every Paper angle bracket in prose code is &lt;...&gt;
grep -n '<pre><code>&lt;IMPORT&gt;' docs.html | head
```

Adding a section: unique `id`, `<h2>` or `<h3>` inside `<main>`, prose escaped,
code fences in `<pre><code>`. Verify the page opens and the TOC lists the new
heading (the script runs on load).

## 9. Skill lint

```sh
cd .opencode/skills/paper && \
grep -o '`references/[^`]*`' SKILL.md | tr -d '`' | \
while read -r f; do test -f "$f" || echo "MISSING $f"; done

cd ../paper-library && \
grep -o '`references/[^`]*`' SKILL.md | tr -d '`' | \
while read -r f; do test -f "$f" || echo "MISSING $f"; done

cd ../update-paper && \
grep -o '`[a-z-]*/[^`]*\.md`\|`scripts/[^`]*`' SKILL.md | tr -d '`' | \
while read -r f; do test -e "$f" || echo "MISSING $f"; done

# unlabeled opening fences (odd-numbered ``` with no language)
awk '/^```/{n++; if (n%2==1 && $0=="```") print FILENAME": unlabeled fence at "NR}' \
  ../paper/SKILL.md ../paper/references/*.md \
  ../paper-library/SKILL.md ../paper-library/references/*.md
```

Also grep for APIs that were removed or renamed during the change:

```sh
grep -rn 'oldName\|old flag\|old path' \
  .opencode/skills/paper .opencode/skills/paper-library
```

Cross-skill links must exist in both directions where relevant: `paper` points
to `paper-library` for packaging; both point to `update-paper` as the refresh
procedure.

## 10. Worked case studies

### Case A — struct/method export + PaperWindow landed

Symptom: the compiler gained exported struct layouts, method metadata and a
bundled X11 library, but the skills still described functions-only libraries.

Evidence used:

```sh
PAPER_LIBDIR=/tmp/libs ./paper compile tests/libs/structlib.paper --library
readelf -p .paper_exports /tmp/libs/structlib.o   # struct/method lines
PAPER_LIBDIR=/tmp/libs ./paper run tests/libs/struct_consumer.paper
```

Changes: new packaging rules in the library docs, struct/method sections in
`paper`, a new `paper-library` export-surface reference, recipes for stateful
classes, metadata contract, and cross-links. Lesson: when a feature adds a new
*checkable surface* (metadata keys, symbols), grep the old "functions only"
assumption out of every file.

### Case B — C in libraries

Symptom: `paper compile --library` began merging the C bridge and emitting
`clib` metadata, while `paper/references/stdlib.md` still said C was
"executable-only".

Evidence used:

```sh
PAPER_LIBDIR=/tmp/libs ./paper compile tests/libs/cmathlib.paper --library
readelf -p .paper_exports /tmp/libs/cmathlib.o | grep clib
nm -g /tmp/libs/cmathlib.o | grep cwrap
PAPER_LIBDIR=/tmp/libs ./paper run tests/libs/cmath_consumer.paper
```

Lesson: support changes leave *negative* claims behind. Search for
`executable-only`, `not supported`, `rejected`, `only` in every skill after a
capability lands.

### Case C — version footer drift

Symptom found while wiring this skill: `paper --version` printed 0.11.0,
`docs.html`'s eyebrow said 0.11.0, and the footer still said 0.10.0.

```sh
grep -n '2\.0\.0' src/driver.paper
./paper --version
grep -n 'Paper [0-9]' docs.html
```

Lesson: a version appears in several places; grep the whole repo, not the one
line you remember. If the skill workflow is docs-read-only, report the drift;
fix it only when the ticket includes docs.

## 11. Report template

```text
Updated:
- <skill file> — <section> — <what changed> — evidence: <command/result>
- <skill file> — <section> — <what changed> — evidence: <command/result>

Verified:
- make test: <passed>/<failed>
- ./paper --version: <version>; docs stamps: <agree|drift at file:line>
- <new snippet>: check+run clean
- <library>: built, metadata inspected, consumer ran

Unresolved doc contradictions:
- <file:line> says <X>; behavior at <evidence> is <Y> (not edited)
```
