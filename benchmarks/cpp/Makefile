CXX ?= g++
CXXFLAGS := -O3 -std=c++17
LDLIBS := -pthread

paperdb_cpp: paperdb.cpp
	$(CXX) $(CXXFLAGS) -o $@ paperdb.cpp $(LDLIBS)

clean:
	rm -f paperdb_cpp

.PHONY: clean
