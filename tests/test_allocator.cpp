#include "../include/memory_pool.hpp"
#include "../include/stl_allocator.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <iostream>
#include <list>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace hft;

// Test helpers
#define TEST(name) void test_##name()
#define RUN_TEST(name) do { \
    std::cout << "Running " #name "... "; \
    test_##name(); \
    std::cout << "PASSED\n"; \
} while(0)

// ============================================================================
// Linear Allocator Tests
// ============================================================================

TEST(linear_allocator_basic) {
    LinearAllocator arena(4096);
    
    // Allocate some memory
    void* p1 = arena.allocate(64);
    assert(p1 != nullptr);
    assert(arena.bytes_allocated() >= 64);
    
    void* p2 = arena.allocate(128);
    assert(p2 != nullptr);
    assert(arena.bytes_allocated() >= 192);
    
    // Reset
    arena.reset();
    assert(arena.bytes_allocated() == 0);
}

TEST(linear_allocator_alignment) {
    LinearAllocator arena(4096);
    
    // Allocate with cache line alignment
    void* p1 = arena.allocate(1, CACHE_LINE_SIZE);
    auto addr = reinterpret_cast<std::uintptr_t>(p1);
    assert(addr % CACHE_LINE_SIZE == 0);
    
    void* p2 = arena.allocate(1, CACHE_LINE_SIZE);
    addr = reinterpret_cast<std::uintptr_t>(p2);
    assert(addr % CACHE_LINE_SIZE == 0);
}

TEST(linear_allocator_overflow) {
    LinearAllocator arena(128);
    
    // This should succeed
    void* p1 = arena.allocate(64);
    assert(p1 != nullptr);
    
    // This should throw
    bool threw = false;
    try {
        arena.allocate(128);  // Would exceed capacity
    } catch (const std::bad_alloc&) {
        threw = true;
    }
    assert(threw);
}

TEST(linear_allocator_placement_new) {
    LinearAllocator arena(4096);
    
    struct TestStruct {
        int x;
        double y;
        std::string z;
        
        TestStruct(int x_, double y_, std::string z_)
            : x(x_), y(y_), z(std::move(z_)) {}
    };
    
    void* mem = arena.allocate(sizeof(TestStruct), alignof(TestStruct));
    TestStruct* obj = construct_at<TestStruct>(mem, 42, 3.14, "hello");
    
    assert(obj->x == 42);
    assert(obj->y == 3.14);
    assert(obj->z == "hello");
    
    destroy_at(obj);
}

// ============================================================================
// Slab Allocator Tests
// ============================================================================

TEST(slab_allocator_basic) {
    SlabAllocator pool(64, 10);
    
    assert(pool.block_size() >= 64);
    assert(pool.num_blocks() == 10);
    assert(pool.allocated_blocks() == 0);
    assert(pool.free_blocks() == 10);
    
    void* p1 = pool.allocate();
    assert(p1 != nullptr);
    assert(pool.allocated_blocks() == 1);
    assert(pool.free_blocks() == 9);
    
    pool.deallocate(p1);
    assert(pool.allocated_blocks() == 0);
    assert(pool.free_blocks() == 10);
}

TEST(slab_allocator_exhaustion) {
    SlabAllocator pool(64, 2);
    
    void* p1 = pool.allocate();
    void* p2 = pool.allocate();
    assert(pool.free_blocks() == 0);
    
    bool threw = false;
    try {
        pool.allocate();  // Should fail
    } catch (const std::bad_alloc&) {
        threw = true;
    }
    assert(threw);
    
    pool.deallocate(p1);
    void* p3 = pool.allocate();  // Should succeed now
    assert(p3 != nullptr);
    
    pool.deallocate(p2);
    pool.deallocate(p3);
}

TEST(slab_allocator_tagged) {
    SlabAllocator pool(256, 10);
    
    void* p1 = pool.allocate_tagged(100);
    assert(p1 != nullptr);
    
    // Verify header (internal implementation detail, but good to check)
    auto* header = reinterpret_cast<BlockHeader*>(
        static_cast<std::byte*>(p1) - sizeof(BlockHeader)
    );
    assert(header->is_valid());
    assert(header->pool_id == pool.pool_id());
    assert(header->size == 100);
    
    pool.deallocate_tagged(p1);
}

TEST(slab_allocator_ownership) {
    SlabAllocator pool1(64, 10);
    SlabAllocator pool2(64, 10);
    
    void* p1 = pool1.allocate();
    void* p2 = pool2.allocate();
    
    assert(pool1.owns(p1));
    assert(!pool1.owns(p2));
    assert(pool2.owns(p2));
    assert(!pool2.owns(p1));
    
    pool1.deallocate(p1);
    pool2.deallocate(p2);
}

// ============================================================================
// Thread-Local Pool Tests
// ============================================================================

TEST(thread_local_pool_basic) {
    auto& pool = get_thread_pool();
    
    void* p1 = pool.allocate(32);
    assert(p1 != nullptr);
    
    void* p2 = pool.allocate(256);
    assert(p2 != nullptr);
    
    void* p3 = pool.allocate(1024);
    assert(p3 != nullptr);
    
    pool.deallocate(p1, 32);
    pool.deallocate(p2, 256);
    pool.deallocate(p3, 1024);
}

TEST(thread_local_pool_size_classes) {
    auto& pool = get_thread_pool();
    
    // Test different size classes
    std::vector<std::pair<void*, std::size_t>> allocs;
    
    for (std::size_t size : {16, 64, 128, 256, 512, 1024, 2048}) {
        void* p = pool.allocate(size);
        assert(p != nullptr);
        allocs.emplace_back(p, size);
    }
    
    // Deallocate all
    for (auto [ptr, size] : allocs) {
        pool.deallocate(ptr, size);
    }
}

TEST(thread_local_pool_stats) {
    auto& pool = get_thread_pool();
    
    void* p1 = pool.allocate(64);
    void* p2 = pool.allocate(128);
    
    auto stats = pool.get_stats();
    assert(stats.total_allocated > 0);
    assert(stats.total_capacity > stats.total_allocated);
    
    pool.deallocate(p1, 64);
    pool.deallocate(p2, 128);
}

// ============================================================================
// STL Allocator Tests
// ============================================================================

TEST(stl_allocator_vector) {
    std::vector<int, FastPoolAllocator<int>> vec;
    
    for (int i = 0; i < 100; ++i) {
        vec.push_back(i);
    }
    
    assert(vec.size() == 100);
    assert(vec[50] == 50);
}

TEST(stl_allocator_list) {
    std::list<std::string, FastPoolAllocator<std::string>> lst;
    
    lst.push_back("hello");
    lst.push_back("world");
    lst.push_front("goodbye");
    
    assert(lst.size() == 3);
    assert(lst.front() == "goodbye");
    assert(lst.back() == "world");
}

TEST(stl_allocator_map) {
    using MapAlloc = FastPoolAllocator<std::pair<const int, std::string>>;
    std::map<int, std::string, std::less<int>, MapAlloc> map;
    
    map[1] = "one";
    map[2] = "two";
    map[3] = "three";
    
    assert(map.size() == 3);
    assert(map[2] == "two");
}

TEST(arena_allocator_vector) {
    LinearAllocator arena(4096);
    
    auto vec = make_arena_vector<int>(arena);
    
    for (int i = 0; i < 50; ++i) {
        vec.push_back(i * 2);
    }
    
    assert(vec.size() == 50);
    assert(vec[25] == 50);
    
    auto bytes_used = arena.bytes_allocated();
    assert(bytes_used > 0);
    
    // Reset arena - this invalidates the vector!
    // In real code, ensure vector is destroyed first
}

TEST(scoped_arena) {
    LinearAllocator arena(4096);
    
    assert(arena.bytes_allocated() == 0);
    
    {
        ScopedArena scope(arena);
        
        void* p1 = arena.allocate(128);
        void* p2 = arena.allocate(256);
        (void)p1; (void)p2;
        
        assert(arena.bytes_allocated() > 0);
    }
    
    // Arena should be reset after scope
    assert(arena.bytes_allocated() == 0);
}

// ============================================================================
// Multi-threading Tests
// ============================================================================

TEST(thread_safety) {
    constexpr int NUM_THREADS = 4;
    constexpr int ALLOCS_PER_THREAD = 1000;
    
    auto worker = []() {
        auto& pool = get_thread_pool();
        std::vector<std::pair<void*, std::size_t>> allocs;
        
        // Allocate
        for (int i = 0; i < ALLOCS_PER_THREAD; ++i) {
            std::size_t size = 64 + (i % 512);
            void* p = pool.allocate(size);
            assert(p != nullptr);
            allocs.emplace_back(p, size);
        }
        
        // Deallocate
        for (auto [ptr, size] : allocs) {
            pool.deallocate(ptr, size);
        }
    };
    
    std::vector<std::thread> threads;
    for (int i = 0; i < NUM_THREADS; ++i) {
        threads.emplace_back(worker);
    }
    
    for (auto& t : threads) {
        t.join();
    }
    
    std::cout << "\n    " << NUM_THREADS << " threads, "
              << ALLOCS_PER_THREAD << " allocs each - no crashes";
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(stress_mixed_sizes) {
    auto& pool = get_thread_pool();
    std::vector<std::pair<void*, std::size_t>> allocs;
    
    // Allocate many different sizes
    for (int i = 0; i < 10000; ++i) {
        std::size_t size = 16 + (i * 13) % 2048;  // Varying sizes
        void* p = pool.allocate(size);
        assert(p != nullptr);
        allocs.emplace_back(p, size);
    }
    
    // Deallocate in random order
    auto rng = std::default_random_engine{42};
    std::shuffle(allocs.begin(), allocs.end(), rng);
    
    for (auto [ptr, size] : allocs) {
        pool.deallocate(ptr, size);
    }
    
    std::cout << "\n    10,000 mixed-size allocations";
}

// ============================================================================
// Complex Type Tests
// ============================================================================

TEST(complex_types) {
    struct ComplexType {
        std::vector<int> data;
        std::string name;
        std::map<int, std::string> lookup;
        
        ComplexType() : data(100), name("test") {
            lookup[1] = "one";
            lookup[2] = "two";
        }
    };
    
    std::vector<ComplexType, FastPoolAllocator<ComplexType>> vec;
    
    for (int i = 0; i < 10; ++i) {
        vec.emplace_back();
    }
    
    assert(vec.size() == 10);
    assert(vec[0].name == "test");
    assert(vec[0].data.size() == 100);
    assert(vec[0].lookup[1] == "one");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "===========================================\n";
    std::cout << "Memory Pool Allocator Test Suite\n";
    std::cout << "===========================================\n\n";
    
    std::cout << "Linear Allocator Tests:\n";
    RUN_TEST(linear_allocator_basic);
    RUN_TEST(linear_allocator_alignment);
    RUN_TEST(linear_allocator_overflow);
    RUN_TEST(linear_allocator_placement_new);
    
    std::cout << "\nSlab Allocator Tests:\n";
    RUN_TEST(slab_allocator_basic);
    RUN_TEST(slab_allocator_exhaustion);
    RUN_TEST(slab_allocator_tagged);
    RUN_TEST(slab_allocator_ownership);
    
    std::cout << "\nThread-Local Pool Tests:\n";
    RUN_TEST(thread_local_pool_basic);
    RUN_TEST(thread_local_pool_size_classes);
    RUN_TEST(thread_local_pool_stats);
    
    std::cout << "\nSTL Allocator Tests:\n";
    RUN_TEST(stl_allocator_vector);
    RUN_TEST(stl_allocator_list);
    RUN_TEST(stl_allocator_map);
    RUN_TEST(arena_allocator_vector);
    RUN_TEST(scoped_arena);
    
    std::cout << "\nMulti-threading Tests:\n";
    RUN_TEST(thread_safety);
    
    std::cout << "\nStress Tests:\n";
    RUN_TEST(stress_mixed_sizes);
    
    std::cout << "\nComplex Type Tests:\n";
    RUN_TEST(complex_types);
    
    std::cout << "\n===========================================\n";
    std::cout << "All tests passed!\n";
    std::cout << "===========================================\n";
    
    return 0;
}
