# Paper library example

`mathlib.paper` is compiled to `/lib/paper/mathlib.o`; `app.paper` imports it by
name and the loader searches `/lib/paper` first.

```sh
# once, if /lib/paper does not exist or is not writable:
sudo mkdir -p /lib/paper
sudo chown "$USER" /lib/paper

./paper compile examples/library/mathlib.paper --library
./paper run examples/library/app.paper
```

Output:

```text
== library demo ==
42
```

For an unprivileged/local library store, override `PAPER_LIBDIR`:

```sh
PAPER_LIBDIR=/tmp/paper-libs ./paper compile examples/library/mathlib.paper --library
PAPER_LIBDIR=/tmp/paper-libs ./paper run examples/library/app.paper
```

An explicit output path with a directory also works for development:

```sh
./paper compile examples/library/mathlib.paper --library -o /tmp/mathlib.o
PAPER_LIBPATH=/tmp ./paper run examples/library/app.paper
```

The importer searches `<name>.o` in `/lib/paper` (or `PAPER_LIBDIR`), the
importing source's directory, the current directory, and directories listed in
`PAPER_LIBPATH`.

`mathlib.o` contains only exported functions (everything except `main`, which
libraries may not have). The metadata needed to type-check and link the import
is embedded in the `.paper_exports` section of the object file.
