# Paper 2.0.0 — compiler and runtime written in Paper

PAPER_SOURCES := $(wildcard src/*.paper) src/build.sh

paper: $(PAPER_SOURCES)
	OUT=./paper ./src/build.sh

compiler: paper

test: paper
	./tests/run.sh

runtime: paper
	./runtime/build.sh

clean:
	rm -f paper paper_runtime.o
	rm -rf src/.build

.PHONY: clean test compiler runtime
