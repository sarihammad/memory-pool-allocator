#include "../include/memory_pool.hpp"
#include "../include/stl_allocator.hpp"
#include <cassert>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <thread>
#include <vector>

using namespace hft;

int tests_passed = 0;
int tests_failed = 0;

#define TEST_ASSERT(cond) do { \
    if (!(cond)) { \
        std::cerr << "  FAILED: " << #cond << " at line " << __LINE__ << "\n"; \
        ++tests_failed; \
        return false; \
    } \
} while(0)

#define RUN_TEST(name) do { \
    std::cout << "Running " #name "... "; \
    if (test_##name()) { \
        std::cout << "PASSED\n"; \
        ++tests_passed; \
    } else { \
        std::cout << "FAILED\n"; \
        ++tests_failed; \
    } \
} while(0)

// ============================================================================
// Linear Allocator Tests
// ============================================================================

bool test_linear_allocator_basic() {
    LinearAllocator arena(4096);
    
    void* p1 = arena.allocate(64);
    TEST_ASSERT(p1 != nullptr);
    TEST_ASSERT(arena.bytes_allocated() >= 64);
    
    void* p2 = arena.allocate(128);
    TEST_ASSERT(p2 != nullptr);
    TEST_ASSERT(arena.bytes_allocated() >= 192);
    
    arena.reset();
    TEST_ASSERT(arena.bytes_allocated() == 0);
    
    return true;
}

bool test_linear_allocator_alignment() {
    LinearAllocator arena(4096);
    
    void* p1 = arena.allocate(1, CACHE_LINE_SIZE);
    auto addr = reinterpret_cast<std::uintptr_t>(p1);
    TEST_ASSERT(addr % CACHE_LINE_SIZE == 0);
    
    void* p2 = arena.allocate(1, CACHE_LINE_SIZE);
    addr = reinterpret_cast<std::uintptr_t>(p2);
    TEST_ASSERT(addr % CACHE_LINE_SIZE == 0);
    
    return true;
}

// ============================================================================
// Slab Allocator Tests
// ============================================================================

bool test_slab_allocator_basic() {
    SlabAllocator pool(64, 10);
    
    TEST_ASSERT(pool.block_size() >= 64);
    TEST_ASSERT(pool.num_blocks() == 10);
    TEST_ASSERT(pool.allocated_blocks() == 0);
    TEST_ASSERT(pool.free_blocks() == 10);
    
    void* p1 = pool.allocate();
    TEST_ASSERT(p1 != nullptr);
    TEST_ASSERT(pool.allocated_blocks() == 1);
    TEST_ASSERT(pool.free_blocks() == 9);
    
    pool.deallocate(p1);
    TEST_ASSERT(pool.allocated_blocks() == 0);
    TEST_ASSERT(pool.free_blocks() == 10);
    
    return true;
}

bool test_slab_allocator_tagged() {
    SlabAllocator pool(256, 10);
    
    void* p1 = pool.allocate_tagged(100);
    TEST_ASSERT(p1 != nullptr);
    
    // Verify header
    auto* header = reinterpret_cast<BlockHeader*>(
        static_cast<std::byte*>(p1) - sizeof(BlockHeader)
    );
    TEST_ASSERT(header->is_valid());
    TEST_ASSERT(header->pool_id == pool.pool_id());
    TEST_ASSERT(header->size == 100);
    
    pool.deallocate_tagged(p1);
    
    return true;
}

bool test_slab_allocator_ownership() {
    SlabAllocator pool1(64, 10);
    SlabAllocator pool2(64, 10);
    
    void* p1 = pool1.allocate();
    void* p2 = pool2.allocate();
    
    TEST_ASSERT(pool1.owns(p1));
    TEST_ASSERT(!pool1.owns(p2));
    TEST_ASSERT(pool2.owns(p2));
    TEST_ASSERT(!pool2.owns(p1));
    
    pool1.deallocate(p1);
    pool2.deallocate(p2);
    
    return true;
}

// ============================================================================
// Thread-Local Pool Tests
// ============================================================================

bool test_thread_local_pool_basic() {
    auto& pool = get_thread_pool();
    
    void* p1 = pool.allocate(32);
    TEST_ASSERT(p1 != nullptr);
    
    void* p2 = pool.allocate(256);
    TEST_ASSERT(p2 != nullptr);
    
    void* p3 = pool.allocate(1024);
    TEST_ASSERT(p3 != nullptr);
    
    pool.deallocate(p1, 32);
    pool.deallocate(p2, 256);
    pool.deallocate(p3, 1024);
    
    return true;
}

bool test_thread_local_pool_size_classes() {
    auto& pool = get_thread_pool();
    
    std::vector<std::pair<void*, std::size_t>> allocs;
    
    for (std::size_t size : {16, 64, 128, 256, 512, 1024, 2048}) {
        void* p = pool.allocate(size);
        TEST_ASSERT(p != nullptr);
        allocs.emplace_back(p, size);
    }
    
    for (auto [ptr, size] : allocs) {
        pool.deallocate(ptr, size);
    }
    
    return true;
}

// ============================================================================
// STL Allocator Tests
// ============================================================================

bool test_stl_allocator_vector() {
    std::vector<int, FastPoolAllocator<int>> vec;
    
    for (int i = 0; i < 100; ++i) {
        vec.push_back(i);
    }
    
    TEST_ASSERT(vec.size() == 100);
    TEST_ASSERT(vec[50] == 50);
    
    return true;
}

bool test_stl_allocator_list() {
    std::list<std::string, FastPoolAllocator<std::string>> lst;
    
    lst.push_back("hello");
    lst.push_back("world");
    lst.push_front("goodbye");
    
    TEST_ASSERT(lst.size() == 3);
    TEST_ASSERT(lst.front() == "goodbye");
    TEST_ASSERT(lst.back() == "world");
    
    return true;
}

bool test_arena_allocator_vector() {
    LinearAllocator arena(4096);
    
    auto vec = make_arena_vector<int>(arena);
    
    for (int i = 0; i < 50; ++i) {
        vec.push_back(i * 2);
    }
    
    TEST_ASSERT(vec.size() == 50);
    TEST_ASSERT(vec[25] == 50);
    TEST_ASSERT(arena.bytes_allocated() > 0);
    
    return true;
}

bool test_scoped_arena() {
    LinearAllocator arena(4096);
    
    TEST_ASSERT(arena.bytes_allocated() == 0);
    
    {
        ScopedArena scope(arena);
        
        void* p1 = arena.allocate(128);
        void* p2 = arena.allocate(256);
        (void)p1; (void)p2;
        
        TEST_ASSERT(arena.bytes_allocated() > 0);
    }
    
    TEST_ASSERT(arena.bytes_allocated() == 0);
    
    return true;
}

// ============================================================================
// Multi-threading Tests
// ============================================================================

bool test_thread_safety() {
    constexpr int NUM_THREADS = 4;
    constexpr int ALLOCS_PER_THREAD = 100;
    
    auto worker = []() {
        auto& pool = get_thread_pool();
        std::vector<std::pair<void*, std::size_t>> allocs;
        
        for (int i = 0; i < ALLOCS_PER_THREAD; ++i) {
            std::size_t size = 64 + (i % 256);
            void* p = pool.allocate(size);
            if (!p) return false;
            allocs.emplace_back(p, size);
        }
        
        for (auto [ptr, size] : allocs) {
            pool.deallocate(ptr, size);
        }
        
        return true;
    };
    
    std::vector<std::thread> threads;
    for (int i = 0; i < NUM_THREADS; ++i) {
        threads.emplace_back(worker);
    }
    
    for (auto& t : threads) {
        t.join();
    }
    
    return true;
}

// ============================================================================
// Complex Type Tests
// ============================================================================

bool test_complex_types() {
    struct ComplexType {
        std::vector<int> data;
        std::string name;
        
        ComplexType() : data(10), name("test") {}
    };
    
    std::vector<ComplexType, FastPoolAllocator<ComplexType>> vec;
    
    for (int i = 0; i < 10; ++i) {
        vec.emplace_back();
    }
    
    TEST_ASSERT(vec.size() == 10);
    TEST_ASSERT(vec[0].name == "test");
    TEST_ASSERT(vec[0].data.size() == 10);
    
    return true;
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
    
    std::cout << "\nSlab Allocator Tests:\n";
    RUN_TEST(slab_allocator_basic);
    RUN_TEST(slab_allocator_tagged);
    RUN_TEST(slab_allocator_ownership);
    
    std::cout << "\nThread-Local Pool Tests:\n";
    RUN_TEST(thread_local_pool_basic);
    RUN_TEST(thread_local_pool_size_classes);
    
    std::cout << "\nSTL Allocator Tests:\n";
    RUN_TEST(stl_allocator_vector);
    RUN_TEST(stl_allocator_list);
    RUN_TEST(arena_allocator_vector);
    RUN_TEST(scoped_arena);
    
    std::cout << "\nMulti-threading Tests:\n";
    RUN_TEST(thread_safety);
    
    std::cout << "\nComplex Type Tests:\n";
    RUN_TEST(complex_types);
    
    std::cout << "\n===========================================\n";
    std::cout << "Test Results:\n";
    std::cout << "  Passed: " << tests_passed << "\n";
    std::cout << "  Failed: " << tests_failed << "\n";
    std::cout << "===========================================\n";
    
    return tests_failed > 0 ? 1 : 0;
}
