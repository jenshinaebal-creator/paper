CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
LDFLAGS ?=

SRC := $(wildcard src/*.cpp)
OBJ := $(SRC:.cpp=.o)
HDR := $(wildcard src/*.h)

paper: $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJ) $(LDFLAGS)

%.o: %.cpp $(HDR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f paper $(OBJ)

test: paper
	./tests/run.sh

compiler: paper
	./compiler/build.sh

runtime: paper
	./runtime/build.sh

.PHONY: clean test compiler runtime
