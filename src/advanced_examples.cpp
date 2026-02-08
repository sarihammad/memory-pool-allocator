#include "../include/memory_pool.hpp"
#include "../include/numa_allocator.hpp"
#include "../include/huge_page_allocator.hpp"
#include "../include/pool_preheater.hpp"
#include "../include/profiling.hpp"
#include "../include/simd_memory.hpp"
#include "../include/platform.hpp"
#include <iostream>
#include <iomanip>

using namespace hft;

void example_platform_info() {
    std::cout << "=== Platform Information ===\n";
    std::cout << "Page Size: " << PlatformMemory::get_page_size() << " bytes\n";
    std::cout << "Large Page Size: " << PlatformMemory::get_large_page_size() << " bytes\n";
    std::cout << "CPU Count: " << PlatformMemory::get_cpu_count() << "\n";
    std::cout << "Cache Line Size: " << PlatformCacheInfo::CACHE_LINE_SIZE << " bytes\n";
    std::cout << "\n";
}

void example_huge_pages() {
    std::cout << "=== Huge Pages Example ===\n";
    
    try {
        // Try to allocate with huge pages
        HugePageAllocator arena(4 * 1024 * 1024);  // 4MB
        
        std::cout << "Huge Page Allocator Created:\n";
        std::cout << "  Capacity: " << arena.capacity() << " bytes\n";
        std::cout << "  Using Huge Pages: " << (arena.using_huge_pages() ? "Yes" : "No") << "\n";
        std::cout << "  Page Size: " << arena.page_size() << " bytes\n";
        
        // Prefault to ensure pages are allocated
        arena.prefault();
        std::cout << "  Pages prefaulted\n";
        
        // Allocate some memory
        void* p1 = arena.allocate(1024);
        void* p2 = arena.allocate(2048);
        
        std::cout << "  Allocated: " << arena.bytes_allocated() << " bytes\n";
        
    } catch (const std::exception& e) {
        std::cout << "  Note: Huge pages not available (" << e.what() << ")\n";
        std::cout << "  This is normal if not running with admin privileges\n";
    }
    
    std::cout << "\n";
}

void example_pool_preheating() {
    std::cout << "=== Pool Preheating Example ===\n";
    
    auto& pool = get_thread_pool();
    
    std::cout << "Warming up thread pool...\n";
    auto stats = PoolPreheater::preheat_with_stats(pool);
    
    std::cout << "Preheat Statistics:\n";
    std::cout << "  Time: " << std::fixed << std::setprecision(2) 
              << stats.warmup_time_ms << " ms\n";
    std::cout << "  Allocations: " << stats.allocations_performed << "\n";
    std::cout << "  Bytes Touched: " << stats.bytes_touched << "\n";
    std::cout << "  Throughput: " << std::fixed << std::setprecision(2)
              << (stats.allocations_performed / stats.warmup_time_ms) * 1000.0 
              << " allocs/sec\n";
    
    std::cout << "\n";
}

void example_profiling() {
    std::cout << "=== Profiling Example ===\n";
    
    // Create profiling-enabled allocator
    ProfilingAllocator<ThreadLocalPool> profiled_pool;
    
    std::cout << "Performing 1000 allocations with profiling...\n";
    
    std::vector<void*> ptrs;
    for (int i = 0; i < 1000; ++i) {
        void* p = profiled_pool.allocate(256);
        ptrs.push_back(p);
    }
    
    for (void* p : ptrs) {
        profiled_pool.deallocate(p, 256);
    }
    
    std::cout << "\n";
    AllocationProfiler::print_stats();
    std::cout << "\n";
}

void example_simd_operations() {
    std::cout << "=== SIMD Memory Operations Example ===\n";
    
    constexpr std::size_t SIZE = 4096;
    
    // Allocate aligned buffers
    void* src = PlatformMemory::allocate_aligned(SIZE, 32);
    void* dst = PlatformMemory::allocate_aligned(SIZE, 32);
    
    if (!src || !dst) {
        std::cout << "  Failed to allocate aligned memory\n\n";
        return;
    }
    
    // Fill source with test data
    auto* src_bytes = static_cast<std::byte*>(src);
    for (std::size_t i = 0; i < SIZE; ++i) {
        src_bytes[i] = static_cast<std::byte>(i & 0xFF);
    }
    
    std::cout << "Copying " << SIZE << " bytes with SIMD...\n";
    
    auto start = PlatformTimer::get_ticks();
    SimdMemory::copy_aligned(dst, src, SIZE);
    auto end = PlatformTimer::get_ticks();
    
    double ns = PlatformTimer::ticks_to_nanoseconds(end - start);
    double gb_per_sec = (SIZE / ns) * 1e9 / (1024.0 * 1024.0 * 1024.0);
    
    std::cout << "  Time: " << std::fixed << std::setprecision(2) << ns << " ns\n";
    std::cout << "  Bandwidth: " << std::fixed << std::setprecision(2) 
              << gb_per_sec << " GB/s\n";
    
    // Verify copy
    bool correct = std::memcmp(src, dst, SIZE) == 0;
    std::cout << "  Verification: " << (correct ? "PASSED" : "FAILED") << "\n";
    
    PlatformMemory::free_aligned(src);
    PlatformMemory::free_aligned(dst);
    
    std::cout << "\n";
}

void example_thread_affinity() {
    std::cout << "=== Thread Affinity Example ===\n";
    
    unsigned int num_cpus = PlatformMemory::get_cpu_count();
    std::cout << "System has " << num_cpus << " CPU cores\n";
    
    if (num_cpus > 1) {
        std::cout << "Setting thread affinity to core 0...\n";
        bool success = ThreadAffinity::set_affinity(0);
        std::cout << "  Result: " << (success ? "SUCCESS" : "FAILED") << "\n";
        
        if (!success) {
            std::cout << "  Note: May require admin privileges\n";
        }
    }
    
    std::cout << "\n";
}

void example_memory_locking() {
    std::cout << "=== Memory Locking Example ===\n";
    
    constexpr std::size_t SIZE = 4096;
    void* ptr = std::malloc(SIZE);
    
    if (ptr) {
        std::cout << "Locking " << SIZE << " bytes in memory...\n";
        bool locked = PlatformMemory::lock_memory(ptr, SIZE);
        
        std::cout << "  Result: " << (locked ? "SUCCESS" : "FAILED") << "\n";
        
        if (!locked) {
            std::cout << "  Note: May require admin privileges or ulimit adjustment\n";
        } else {
            std::cout << "  Memory is now locked (won't be paged to disk)\n";
            PlatformMemory::unlock_memory(ptr, SIZE);
            std::cout << "  Memory unlocked\n";
        }
        
        std::free(ptr);
    }
    
    std::cout << "\n";
}

void example_prefetching() {
    std::cout << "=== Memory Prefetching Example ===\n";
    
    constexpr std::size_t SIZE = 1024 * 1024;  // 1MB
    std::vector<int> data(SIZE / sizeof(int));
    
    std::cout << "Processing array with prefetching...\n";
    
    auto start = PlatformTimer::get_ticks();
    
    std::size_t sum = 0;
    for (std::size_t i = 0; i < data.size(); ++i) {
        // Prefetch ahead
        if (i + 64 < data.size()) {
            Prefetcher::prefetch_read(&data[i + 64]);
        }
        
        sum += data[i];
    }
    
    auto end = PlatformTimer::get_ticks();
    double ns = PlatformTimer::ticks_to_nanoseconds(end - start);
    
    std::cout << "  Time: " << std::fixed << std::setprecision(2) << ns / 1000.0 << " µs\n";
    std::cout << "  Checksum: " << sum << "\n";
    
    std::cout << "\n";
}

int main() {
    std::cout << "=========================================\n";
    std::cout << "Advanced Memory Allocator Features\n";
    std::cout << "=========================================\n\n";
    
    example_platform_info();
    example_huge_pages();
    example_pool_preheating();
    example_profiling();
    example_simd_operations();
    example_thread_affinity();
    example_memory_locking();
    example_prefetching();
    
    std::cout << "=========================================\n";
    std::cout << "All advanced examples completed!\n";
    std::cout << "=========================================\n";
    
    return 0;
}
