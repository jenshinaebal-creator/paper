#!/usr/bin/env bash
# Download the Paper bootstrap seed for a source-only checkout.
#
# The seed is the previous fixed-point compiler plus its runtime object. It is
# kept out of git (src/bootstrap/.gitignore); this script fetches the exact
# release assets and verifies their checksums.
#
#   src/fetch-bootstrap.sh [directory]     # default: src/bootstrap
#
# Set PAPER_BOOTSTRAP_URL to an alternative release base URL for mirrors.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-$root/src/bootstrap}
base=${PAPER_BOOTSTRAP_URL:-https://github.com/jenshinaebal-creator/paper/releases/download/bootstrap-2.0.1}

paper_sha=383498462d723d0141b274db88fba4ce58675e2284ad15141b9fd5e553df6aea
runtime_sha=219bfed3298de4dd6c22e187ccdac12599cf46b29d091d7333b66ea00b3ebee9

hash_of() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{print $1}'
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "$1" | awk '{print $1}'
    else
        echo "fetch-bootstrap: sha256sum or shasum is required" >&2
        exit 1
    fi
}

download() {
    local url=$1 target=$2 expected=$3
    if [[ -f "$target" && "$(hash_of "$target")" == "$expected" ]]; then
        return 0
    fi
    local tmp="$target.download.$$"
    rm -f "$tmp"
    echo "paper: fetching $(basename "$target")" >&2
    if command -v curl >/dev/null 2>&1; then
        curl -fsSL --retry 3 --connect-timeout 20 -o "$tmp" "$url"
    elif command -v wget >/dev/null 2>&1; then
        wget -q -O "$tmp" "$url"
    else
        echo "fetch-bootstrap: curl or wget is required" >&2
        exit 1
    fi
    local actual
    actual=$(hash_of "$tmp")
    if [[ "$actual" != "$expected" ]]; then
        rm -f "$tmp"
        echo "fetch-bootstrap: checksum mismatch for $(basename "$target")" >&2
        echo "  expected $expected" >&2
        echo "  got      $actual" >&2
        exit 1
    fi
    mv -f "$tmp" "$target"
}

mkdir -p "$dir"
download "$base/paper-linux-x86_64" "$dir/paper" "$paper_sha"
chmod +x "$dir/paper"
download "$base/paper_runtime-linux-x86_64.o" "$dir/paper_runtime.o" "$runtime_sha"
echo "paper: bootstrap seed ready in $dir" >&2
