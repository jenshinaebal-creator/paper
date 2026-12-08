#!/bin/sh
# Build and install the Paper compiler and its bundled libraries.
#
#   ./install.sh                 install to /bin and /lib/paper
#   PAPER_BINDIR=... ./install.sh
#   PAPER_LIBDIR=... ./install.sh
#
# Every library source in math/, libs/, PaperWindow/, StringMath/, Threads/ and
# sockets/ is compiled with --library and copied into the library store. The
# file basename without .paper is the import name, which is why
# math/math.paper installs as /lib/paper/math.o and is imported with
# <IMPORT>math<IMPORT>.
#
# The Paper-hosted runtime in runtime/ is compiled with --runtime-symbols and
# merged into /lib/paper/paper_runtime.o. It is the default runtime linked by
# `paper build/run`; it is not an importable Paper library.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
bindir=${PAPER_BINDIR:-/bin}
libdir=${PAPER_LIBDIR:-/lib/paper}

# Install steps touch /bin and /lib/paper, which are usually root-owned. Try the
# plain command first so an overridden writable directory never asks for a
# password, then retry through sudo only if the direct attempt was refused.
as_root() {
    if "$@" 2>/dev/null; then
        return 0
    fi
    if [ "$(id -u)" -ne 0 ] && command -v sudo >/dev/null 2>&1; then
        printf '    retrying with sudo\n' >&2
        sudo "$@"
        return $?
    fi
    "$@"
}

cd "$root"

printf '==> building the compiler\n'
make

printf '==> installing paper to %s\n' "$bindir"
as_root install -d "$bindir"
as_root install -m 755 ./paper "$bindir/paper"

printf '==> creating the library store %s\n' "$libdir"
as_root install -d "$libdir"

# Collect library sources from the bundled directories. sockets/sockets.paper
# goes first because the companion sockets/http.paper imports it; PAPER_LIBPATH
# points at the staging directory so dependencies resolve there before install.
sources=""
if [ -f "$root/sockets/sockets.paper" ]; then
    sources="$root/sockets/sockets.paper"
fi
for dir in math libs PaperWindow StringMath Threads sockets; do
    [ -d "$root/$dir" ] || continue
    for src in "$root/$dir"/*.paper; do
        [ -e "$src" ] || continue
        [ "$src" = "$root/sockets/sockets.paper" ] && continue
        sources="$sources $src"
    done
done

if [ -z "$sources" ]; then
    printf '==> no library sources found, skipping\n'
else
    # Compile into a private directory first: an -o path with a directory
    # component is an explicit override, so this never writes into a
    # root-owned store as the unprivileged user.
    staging=$(mktemp -d)
    trap 'rm -rf "$staging"' EXIT INT TERM

    printf '==> building libraries\n'
    for src in $sources; do
        name=$(basename "$src" .paper)
        PAPER_LIBDIR="$staging" \
            PAPER_LIBPATH="$staging${PAPER_LIBPATH:+:$PAPER_LIBPATH}" \
            "$bindir/paper" compile "$src" --library -o "$staging/$name.o"
        as_root install -m 644 "$staging/$name.o" "$libdir/$name.o"
        printf '    %s -> %s/%s.o\n' "${src#"$root"/}" "$libdir" "$name"
    done

    rm -rf "$staging"
    trap - EXIT INT TERM
fi

# Optional Paper-hosted runtime object.
if [ -d "$root/runtime" ]; then
    staging=$(mktemp -d)
    trap 'rm -rf "$staging"' EXIT INT TERM
    printf '==> building the Paper-hosted runtime\n'
    runtime_ok=1
    for name in MainLib StdFileIO Rnd_O Vector Maps; do
        if ! PAPER_LIBDIR="$staging" "$bindir/paper" compile \
            "$root/runtime/$name.paper" --library --runtime-symbols \
            -o "$staging/$name.o" >/dev/null 2>&1; then
            printf '    %s failed\n' "$name" >&2
            runtime_ok=0
            break
        fi
    done
    if [ "$runtime_ok" -eq 1 ] && command -v ld >/dev/null 2>&1; then
        if ld -r -o "$staging/paper_runtime.o" "$staging/MainLib.o" \
            "$staging/StdFileIO.o" "$staging/Rnd_O.o" "$staging/Vector.o" \
            "$staging/Maps.o"; then
            as_root install -m 644 "$staging/paper_runtime.o" \
                "$libdir/paper_runtime.o"
            as_root install -m 644 "$staging/paper_runtime.o" \
                "$bindir/paper_runtime.o"
            printf '    runtime/ -> %s/paper_runtime.o (and next to the compiler)\n' \
                "$libdir"
        fi
    fi
    rm -rf "$staging"
    trap - EXIT INT TERM
fi

printf '==> installed\n'
printf '    paper: %s/paper\n' "$bindir"
printf '    store: %s\n' "$libdir"
ls -1 "$libdir" | sed 's/^/      /'
