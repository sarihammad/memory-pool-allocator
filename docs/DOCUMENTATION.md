# Project Structure

```
memory-pool-allocator/
├── include/
│   ├── memory_pool.hpp        - Core allocator implementations
│   └── stl_allocator.hpp      - STL-compatible allocator wrappers
├── tests/
│   └── test_simple.cpp        - Comprehensive test suite
├── benchmarks/
│   └── benchmark_lite.cpp     - Performance benchmarks
├── src/
│   └── examples.cpp           - Usage examples
├── CMakeLists.txt             - CMake build configuration
├── Makefile                   - Simple Makefile for building
└── README.md                  - Project documentation
```

## Building

### Option 1: Using Make (Recommended for Quick Start)
```bash
make all        # Build all executables
make test       # Build and run tests
make run        # Build and run examples
make clean      # Clean build artifacts
```

### Option 2: Using CMake (Full-Featured)
```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

## Running

### Tests
```bash
./test_simple
```

Expected output:
```
===========================================
Memory Pool Allocator Test Suite
===========================================

Linear Allocator Tests:
Running linear_allocator_basic... PASSED
Running linear_allocator_alignment... PASSED

... (13 total tests)

Test Results:
  Passed: 13
  Failed: 0
===========================================
```

### Examples
```bash
./examples
```

Demonstrates:
- Basic thread-local pool usage
- STL container integration
- Linear allocator (bump allocator)
- Arena allocator
- Scoped RAII arenas
- HFT order book simulation
- Placement new with custom types

### Performance Demo
```bash
./bench_simple
```

Shows allocation performance comparison between pool allocator and standard malloc.

## Key Features Demonstrated

### 1. Zero Lock Contention
Each thread gets its own pool via `thread_local` storage. No mutexes, no atomics, no contention.

### 2. O(1) Operations
- Linear allocator: Pointer bump
- Slab allocator: Free list pop/push

### 3. Cache-Line Alignment
All allocations aligned to 64-byte cache lines to prevent false sharing.

### 4. Memory Tagging
Optional debug headers with:
- Magic number validation
- Pool ownership tracking
- Allocation size
- Timestamp

### 5. STL Integration
Full C++20 allocator interface for use with:
- `std::vector`
- `std::list`
- `std::map`
- Any STL container

## Architecture

### Linear (Bump) Allocator
```
┌─────────────────────────────────────────┐
│  Memory Arena (1MB)                     │
├─────────────────────────────────────────┤
│ Alloc 1 │ Alloc 2 │ Alloc 3 │ Free     │
│   64B   │  128B   │  256B   │  ...     │
└─────────────────────────────────────────┘
         ▲                       ▲
         │                       │
      start                   current
```

Fast allocation: `ptr = buffer + current; current += size;`

Fast deallocation: `current = 0;` (reset entire arena)

### Slab/Pool Allocator
```
Size Class: 256 bytes
┌───────┬───────┬───────┬───────┬───────┐
│Block 1│Block 2│Block 3│Block 4│Block 5│
│ 256B  │ 256B  │ 256B  │ 256B  │ 256B  │
└───────┴───────┴───────┴───────┴───────┘
    ↓       ↓
   free    free
```

Free list (intrusive):
- Each free block stores pointer to next free block
- Allocation: Pop from head
- Deallocation: Push to head

### Thread-Local Pool Manager
```
Thread 1                    Thread 2
┌─────────────────┐        ┌─────────────────┐
│ Pool (7 slabs)  │        │ Pool (7 slabs)  │
│ 64B, 128B, ...  │        │ 64B, 128B, ...  │
└─────────────────┘        └─────────────────┘
     ↓                           ↓
  No locks!                   No locks!
```

## Performance Characteristics

### Allocation Latency
- **Linear Allocator**: ~5-10ns (just pointer arithmetic)
- **Slab Allocator**: ~10-30ns (free list pop)
- **Standard malloc**: ~50-500ns (varies with contention)

### Jitter (Worst-Case Spikes)
- **Pool Allocator**: Very low (~2-5x mean latency)
- **Standard malloc**: High (can be 100x mean due to system calls)

### Throughput
- **Single Thread**: 10-50 million allocations/sec
- **Multi-Thread**: Scales linearly (no lock contention)

## Use Cases

### Perfect For:
- High-frequency trading (HFT) systems
- Real-time systems with strict latency requirements
- Multi-threaded applications with thread-affine data
- Temporary scratch allocations (linear allocator)
- Game engines (frame allocators)

### Not Ideal For:
- Long-lived, shared objects across threads
- Memory-constrained embedded systems
- Applications with unpredictable allocation patterns

## Technical Details

### Size Classes
7 size classes with power-of-2 sizes:
- 64B, 128B, 256B, 512B, 1KB, 2KB, 4KB
- Allocations routed to smallest fitting class
- Larger allocations fall back to system malloc

### Memory Overhead
- Slab allocator: ~512 blocks × 7 classes = ~3.5MB per thread
- Linear allocator: User-configurable (default 1MB)
- Header overhead: 32 bytes per tagged allocation

### Thread Safety
- **NOT thread-safe**: Each allocator instance is single-threaded
- **Thread-local pools**: Each thread gets isolated pool
- **No shared state**: True zero contention

## Best Practices

### DO:
✓ Use for thread-local, short-lived allocations
✓ Reset linear allocators frequently
✓ Profile to ensure pool sizes are adequate
✓ Use with STL containers for automatic integration

### DON'T:
✗ Share pointers across threads (undefined behavior)
✗ Mix system malloc with pool deallocation
✗ Allocate unbounded amounts (pools have limits)
✗ Use for long-lived singletons

## Troubleshooting

### `std::bad_alloc` Exception
**Cause**: Pool exhausted
**Solution**: Increase `BLOCKS_PER_SLAB` in memory_pool.hpp or use larger size classes

### Segmentation Fault
**Cause**: Double-free or use-after-free
**Solution**: Enable memory tagging, use assertions in debug builds

### Poor Performance
**Cause**: Allocation size doesn't match size class
**Solution**: Use sizes that align with size classes (64B, 128B, etc.)

## Future Enhancements

Potential improvements for production use:
- NUMA-aware allocation for multi-socket systems
- Transparent huge pages (2MB pages) support
- Statistical profiling integration
- Per-size-class tuning
- Dynamic pool resizing

## License

MIT License - See LICENSE file

## Contributing

This is a portfolio/educational project demonstrating advanced C++ memory management techniques.
For production use, consider established libraries like:
- jemalloc
- tcmalloc
- mimalloc

However, this implementation showcases the fundamental principles these libraries use.
