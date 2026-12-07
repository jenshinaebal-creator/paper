#!/usr/bin/env bash
# Verify that a source-only checkout bootstraps and runs.
#
# Clones the current commit's tracked files (no ./paper, no src/bootstrap
# binaries), builds with the downloaded seed, and runs a program.
#
#   tests/bootstrap-clean.sh [repository]
#
# The default repository is the current working tree; pass a GitHub URL to
# exercise a published checkout. This needs network access for the first seed
# download unless PAPER points at an existing compiler.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
repo=${1:-$root}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

git clone --quiet --depth 1 "file://$repo" "$tmp/paper"
cd "$tmp/paper"

if [[ -e paper || -e src/bootstrap/paper ]]; then
    echo "bootstrap-clean: clone unexpectedly contains a compiler" >&2
    exit 1
fi

PAPER_BOOTSTRAP_FORCE=1 make >/dev/null
version=$(./paper --version)
if [[ "$version" != "paper 2.0.0" ]]; then
    echo "bootstrap-clean: unexpected version '$version'" >&2
    exit 1
fi
./paper run tests/cases/hello.paper >/dev/null
echo "bootstrap-clean: ok ($version)"
