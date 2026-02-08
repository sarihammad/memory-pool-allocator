# Compiler and flags
CXX := g++
CXXFLAGS := -std=c++20 -O3 -march=native -mtune=native -Wall -Wextra -Wpedantic -pthread -flto
INCLUDES := -Iinclude

# Source files
TEST_SRC := tests/test_allocator.cpp
BENCH_SRC := benchmarks/benchmark.cpp
EXAMPLE_SRC := src/examples.cpp
ADVANCED_SRC := src/advanced_examples.cpp

# Output binaries
TEST_BIN := test_allocator
BENCH_BIN := benchmark
EXAMPLE_BIN := examples
ADVANCED_BIN := advanced_examples

# Default target
.PHONY: all
all: $(TEST_BIN) $(BENCH_BIN) $(EXAMPLE_BIN) $(ADVANCED_BIN)

# Build test
$(TEST_BIN): $(TEST_SRC) include/*.hpp
	@echo "Building tests..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(TEST_SRC) -o $(TEST_BIN)
	@echo "Test executable: $(TEST_BIN)"

# Build benchmark
$(BENCH_BIN): $(BENCH_SRC) include/*.hpp
	@echo "Building benchmark..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(BENCH_SRC) -o $(BENCH_BIN)
	@echo "Benchmark executable: $(BENCH_BIN)"

# Build examples
$(EXAMPLE_BIN): $(EXAMPLE_SRC) include/*.hpp
	@echo "Building examples..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(EXAMPLE_SRC) -o $(EXAMPLE_BIN)
	@echo "Examples executable: $(EXAMPLE_BIN)"

# Build advanced examples
$(ADVANCED_BIN): $(ADVANCED_SRC) include/*.hpp
	@echo "Building advanced examples..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(ADVANCED_SRC) -o $(ADVANCED_BIN)
	@echo "Advanced examples executable: $(ADVANCED_BIN)"

# Run tests
.PHONY: test
test: $(TEST_BIN)
	@echo "Running tests..."
	./$(TEST_BIN)

# Run benchmarks
.PHONY: bench
bench: $(BENCH_BIN)
	@echo "Running benchmarks..."
	./$(BENCH_BIN)

# Run examples
.PHONY: run
run: $(EXAMPLE_BIN)
	@echo "Running examples..."
	./$(EXAMPLE_BIN)

# Clean build artifacts
.PHONY: clean
clean:
	@echo "Cleaning..."
	rm -f $(TEST_BIN) $(BENCH_BIN) $(EXAMPLE_BIN) $(ADVANCED_BIN)
	@echo "Clean complete"

# Install (copy headers to system include directory)
.PHONY: install
install:
	@echo "Installing headers to /usr/local/include/hft..."
	mkdir -p /usr/local/include/hft
	cp include/*.hpp /usr/local/include/hft/
	@echo "Installation complete"

# Help
.PHONY: help
help:
	@echo "Memory Pool Allocator - Makefile"
	@echo "================================"
	@echo "Targets:"
	@echo "  all      - Build all executables (default)"
	@echo "  test     - Build and run tests"
	@echo "  bench    - Build and run benchmarks"
	@echo "  run      - Build and run examples"
	@echo "  clean    - Remove build artifacts"
	@echo "  install  - Install headers to /usr/local/include"
	@echo "  help     - Show this help message"
