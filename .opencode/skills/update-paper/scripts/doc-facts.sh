#!/bin/sh
# Read-only inventory of the facts the Paper skills are derived from.
# Prints version, CLI usage, builtin imports, metadata keys, doc version
# stamps, and a file/skill inventory. Use before and after a sync.
set -eu

root=$(git rev-parse --show-toplevel 2>/dev/null ||
    (CDPATH= cd -- "$(dirname -- "$0")/../../../.." && pwd))
cd "$root"

section() { printf '\n== %s\n' "$1"; }

section "compiler version"
grep -n 'kVersion' src/main.cpp | head -3
if [ -x ./paper ]; then
    ./paper --version
else
    printf 'paper binary not built (run make)\n'
fi

section "CLI usage"
if [ -x ./paper ]; then
    ./paper --help
else
    sed -n '/void usage()/,/^}/p' src/main.cpp
fi

section "builtin imports"
awk '/bool isBuiltinLibraryName/,/^}/' src/library.cpp |
    grep -o 'name == "[^"]*"' | sed 's/name == "//;s/"//'

section "library metadata version and keys"
grep -n 'paperlib [12]' src/main.cpp src/library.cpp | head -3
awk '/std::string libraryMetadata/,/^}/' src/main.cpp |
    grep -o 'out << "[a-z]*' | sed 's/out << "//' | sort -u

section "doc version stamps"
grep -n 'Paper [0-9][0-9.]*' docs.html README.md 2>/dev/null || true

section "documentation inventory"
wc -l AGENTS.md README.md docs.html examples/README.md
printf 'docs sections: '
grep -c '<h2 id=' docs.html
printf 'examples: '
ls examples/*.paper 2>/dev/null | wc -l
printf 'test cases: '
ls tests/cases/*.paper 2>/dev/null | wc -l
printf 'error cases: '
ls tests/errors/*.paper 2>/dev/null | wc -l
printf 'library fixtures: '
ls tests/libs/*.paper 2>/dev/null | wc -l

section "skill inventory"
find .opencode/skills/paper .opencode/skills/paper-library -type f -name '*.md' 2>/dev/null |
    sort | while read -r f; do printf '%5s  %s\n' "$(wc -l <"$f")" "$f"; done

section "cross-link check"
for skill in paper paper-library; do
    SKILL=".opencode/skills/$skill/SKILL.md"
    [ -f "$SKILL" ] || continue
    grep -q 'references/' "$SKILL" && printf '%s: references listed\n' "$skill"
done
grep -l 'paper-library' .opencode/skills/paper/SKILL.md >/dev/null 2>&1 &&
    printf 'paper -> paper-library link present\n' || printf 'paper -> paper-library link MISSING\n'
grep -l 'update-paper' .opencode/skills/paper/SKILL.md >/dev/null 2>&1 &&
    printf 'paper -> update-paper link present\n' || printf 'paper -> update-paper link MISSING\n'
grep -l 'update-paper' .opencode/skills/paper-library/SKILL.md >/dev/null 2>&1 &&
    printf 'paper-library -> update-paper link present\n' || printf 'paper-library -> update-paper link MISSING\n'
