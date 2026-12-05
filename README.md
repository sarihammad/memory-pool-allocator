# Thread-Local Memory Pool Allocator

A C++20 memory allocator focused on predictable latency for performance-critical, multi-threaded systems. It provides per-thread pools and fast fixed-size allocations, plus a linear arena for short-lived allocations. It integrates with the C++ standard allocator interface for drop-in use with STL containers.

## Features
- Thread-local pools to avoid cross-thread contention.
- Slab allocator with fixed-size classes for fast allocate/free.
- Linear (bump) allocator for bulk temporary allocations.
- STL-compatible `std::allocator`-style interface.
- Cache-line alignment options where appropriate.

## Design Overview
- Each thread owns its pool. Requests up to the 4 KB size class never touch the global heap; larger requests fall back to `malloc`.
- Small allocations are routed to size-class slabs.
- Short-lived allocations can use a linear arena and be reset in O(1).

## Usage

### Basic Pool Allocation
```cpp
#include "memory_pool.hpp"

auto& pool = hft::get_thread_pool();
void* ptr = pool.allocate(256);

int* data = static_cast<int*>(ptr);
data[0] = 42;

pool.deallocate(ptr, 256);
```

### STL Containers
```cpp
#include "stl_allocator.hpp"

std::vector<int, hft::FastPoolAllocator<int>> vec;
vec.push_back(1);
```

### Linear Allocator
```cpp
#include "memory_pool.hpp"

hft::LinearAllocator arena(1024 * 1024);
void* p1 = arena.allocate(128);
void* p2 = arena.allocate(256);

arena.reset();
```

## Building

### Make
```bash
make all
make test
make bench
make run
make clean
```

### CMake
```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

### Requirements
- C++20 compiler (GCC 10+, Clang 12+, MSVC 2019+)
- Recommended: `-O3 -march=native -flto`

## Benchmarks

`pool_vs_malloc` compares the thread-local pool and `LinearAllocator` against the system `malloc`/`free`.

| Scenario | Pool | malloc/free | Ratio |
|---|---|---|---|
| Burst: 400 allocations then 400 frees, 200 B requests | **9.7 ns/op** | 24 ns/op | **2.5x** |
| Back-to-back single allocate + free | 17–18 ns | 19–20 ns | ~1.1x |
| `LinearAllocator` bump allocation, 64 B (arena reset every 8K) | **~1 ns/alloc** | 46 ns for malloc+free | |

**Setup**
- Hardware: Apple M1, macOS 15.5
- Compiler: Apple clang 17, Release build
- Reported value: median of 7 batch-timed runs

**Reading the results**
- macOS `malloc` is already fast for a single hot alloc/free pair.
- The pool's advantage shows up under bursts, where `malloc` has to walk its free lists.
- `allocate_tagged` writes a header on every allocation. That's most of the single-pair cost.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
./build/pool_vs_malloc
```

## Known limitations

- **Fixed capacity.** Each size class holds 512 blocks and throws `std::bad_alloc` when it runs out, with no growth or fallback. `tests/test_allocator.cpp` (`stress_mixed_sizes`) and `benchmarks/benchmark.cpp` request more than that and currently abort.
- **Header cost.** Every slab allocation carries a `BlockHeader`, so a request is rounded up to the next size class after adding the header. For example, a 200 B request uses a 256 B block.

## References
- Wilson et al., "The Memory Allocator Problem"
- TCMalloc (Thread-Caching Malloc)
- jemalloc: A Scalable Concurrent Malloc Implementation

## License
MIT License. See `LICENSE`.

## Contributing
PRs welcome. Areas of interest:
- NUMA-aware allocation
- Huge page support
- Profiling hooks
- Additional size classes
