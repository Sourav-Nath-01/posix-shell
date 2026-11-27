CXX      = g++
CXXFLAGS = -Wall -Wextra -std=c++17 -Iinclude
SRCS     = $(wildcard src/*.cpp)
HEADERS  = $(wildcard include/*.h)
OBJS     = $(SRCS:src/%.cpp=obj/%.o)
BIN      = shell

# Ready-to-run binary for GitHub Releases: optimised, with the C++ library built in.
RELEASE_BIN   = posix-shell-linux-x86_64
RELEASE_FLAGS = -O2 -static-libstdc++ -static-libgcc

all: $(BIN)

$(BIN): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

obj/%.o: src/%.cpp $(HEADERS) | obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

obj:
	mkdir -p obj

test: $(BIN)
	./tests/run_tests.sh
	python3 tests/interactive_tests.py

release:
	$(CXX) $(CXXFLAGS) $(RELEASE_FLAGS) -o $(RELEASE_BIN) $(SRCS)

clean:
	rm -rf obj $(BIN) $(RELEASE_BIN)

.PHONY: all test release clean
