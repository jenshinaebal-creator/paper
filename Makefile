# Paper 2.0.0 — the compiler and runtime are written in Paper.
#
# `make` rebuilds ./paper with the compiler itself when one is present, or with
# the checked-in bootstrap seed on a clean checkout. `compiler/build.sh` also
# builds the merged Paper runtime object next to the binary (paper_runtime.o),
# which is the default runtime linked into new programs.

PAPER_SOURCES := $(wildcard compiler/*.paper) compiler/build.sh compiler/bootstrap/paper

paper: $(PAPER_SOURCES)
	OUT=./paper ./compiler/build.sh

compiler: paper

test: paper
	./tests/run.sh

runtime: paper
	./runtime/build.sh

clean:
	rm -f paper paper_runtime.o
	rm -rf compiler/.build

.PHONY: clean test compiler runtime
