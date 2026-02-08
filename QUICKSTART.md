# Quick Start Guide

## 1. Build the Project (30 seconds)

```bash
cd memory-pool-allocator
make all
```

Expected output:
```
Building tests...
Test executable: test_allocator
Building benchmark...
Benchmark executable: benchmark
Building examples...
Examples executable: examples
```

## 2. Run Tests (Verify Everything Works)

```bash
make test
```

You should see:
```
===========================================
Memory Pool Allocator Test Suite
===========================================

Linear Allocator Tests:
Running linear_allocator_basic... PASSED
Running linear_allocator_alignment... PASSED

... (11 more tests)

Test Results:
  Passed: 13
  Failed: 0
===========================================
```

## 3. See It In Action

```bash
make run
```

This runs 7 examples showing:
- Basic pool allocation
- STL containers with custom allocators
- Linear allocator for temporary work
- Arena allocator with vectors
- Scoped RAII cleanup
- HFT order book simulation
- Custom tree with placement new

## 4. Use In Your Code

### Option A: Include the headers directly

```cpp
#include "include/memory_pool.hpp"
#include "include/stl_allocator.hpp"

int main() {
    // Use thread-local pool
    auto& pool = hft::get_thread_pool();
    void* p = pool.allocate(256);
    pool.deallocate(p, 256);
    
    // Or use with STL
    std::vector<int, hft::FastPoolAllocator<int>> vec;
    vec.push_back(42);
    
    return 0;
}
```

Compile with:
```bash
g++ -std=c++20 -O3 -Iinclude your_code.cpp -o your_program
```

### Option B: Install system-wide

```bash
sudo make install
```

Then use in your projects:
```cpp
#include <hft/memory_pool.hpp>
#include <hft/stl_allocator.hpp>
```

## 5. Common Usage Patterns

### Temporary Allocations (Linear Allocator)
```cpp
hft::LinearAllocator arena(1024 * 1024);  // 1MB

{
    hft::ScopedArena scope(arena);
    
    // Fast temporary allocations
    void* p1 = arena.allocate(128);
    void* p2 = arena.allocate(256);
    
    // Automatically freed when scope exits
}
```

### Thread-Local Pool
```cpp
auto& pool = hft::get_thread_pool();

// Allocate
void* p = pool.allocate(size);

// Use it
int* data = static_cast<int*>(p);
data[0] = 42;

// Deallocate
pool.deallocate(p, size);
```

### STL Containers
```cpp
// Vector with pool allocator
std::vector<MyType, hft::FastPoolAllocator<MyType>> vec;

// List with pool allocator
std::list<int, hft::FastPoolAllocator<int>> lst;

// Map with pool allocator
using MyAlloc = hft::FastPoolAllocator<std::pair<const int, std::string>>;
std::map<int, std::string, std::less<int>, MyAlloc> map;
```

### Placement New (Custom Objects)
```cpp
struct MyObject {
    int x;
    double y;
    MyObject(int x_, double y_) : x(x_), y(y_) {}
};

auto& pool = hft::get_thread_pool();
void* mem = pool.allocate(sizeof(MyObject));

// Construct object in pre-allocated memory
MyObject* obj = hft::construct_at<MyObject>(mem, 42, 3.14);

// Use object
std::cout << obj->x << ", " << obj->y << "\n";

// Destroy and deallocate
hft::destroy_at(obj);
pool.deallocate(mem, sizeof(MyObject));
```

## 6. Performance Tips

### DO:
✅ Use pool allocator for hot-path allocations
✅ Reset linear allocators frequently
✅ Align allocation sizes to size classes (64, 128, 256...)
✅ Keep allocations thread-local

### DON'T:
❌ Share pool-allocated memory across threads
❌ Mix pool allocation with system deallocation
❌ Allocate unbounded amounts (pools have limits)
❌ Use for long-lived singleton objects

## 7. Debugging

Enable assertions in debug builds:
```bash
g++ -std=c++20 -g -DDEBUG -Iinclude your_code.cpp
```

Use Valgrind for leak detection:
```bash
valgrind --leak-check=full ./your_program
```

## 8. Configuration

Adjust pool sizes in `include/memory_pool.hpp`:

```cpp
// Change number of blocks per slab
static constexpr std::size_t BLOCKS_PER_SLAB = 512;  // Default

// Change size classes
static constexpr std::size_t MIN_SIZE_CLASS = 64;   // Smallest
static constexpr std::size_t NUM_SIZE_CLASSES = 7;  // How many
```

## 9. Integration with CMake

```cmake
# In your CMakeLists.txt
include_directories(path/to/memory-pool-allocator/include)

add_executable(my_app main.cpp)
target_compile_features(my_app PRIVATE cxx_std_20)
```

## 10. Next Steps

- Read `README.md` for detailed feature overview
- Check `docs/DOCUMENTATION.md` for architecture details  
- Explore `src/examples.cpp` for more usage patterns
- Review `tests/test_simple.cpp` to understand the API

---

**You're now ready to use high-performance memory allocation in your C++ projects!**

For questions or issues, refer to the comprehensive documentation in:
- `README.md` - Feature overview and design principles
- `PROJECT_SUMMARY.md` - Complete technical deep-dive
- `docs/DOCUMENTATION.md` - Architecture and best practices
