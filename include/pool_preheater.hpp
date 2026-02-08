#pragma once

#include "memory_pool.hpp"
#include <algorithm>
#include <chrono>
#include <vector>

namespace hft {

/**
 * Memory Pool Preheater
 * 
 * Warms up memory pools before the critical path to ensure:
 * - All pages are faulted in (no page faults during hot path)
 * - CPU caches are warm
 * - TLB is populated
 * - Branch predictors are trained
 * 
 * Performance Impact:
 * - First allocation without warming: ~500-1000ns (page fault)
 * - First allocation with warming: ~10-30ns (cache hit)
 * - Eliminates cold start penalties
 */
class PoolPreheater {
public:
    /**
     * Preheat a linear allocator by allocating and touching memory
     */
    static void preheat(LinearAllocator& arena, std::size_t target_usage = 0) {
        if (target_usage == 0) {
            target_usage = arena.capacity() / 2;  // Warm up 50% by default
        }
        
        std::vector<void*> allocated;
        std::size_t allocated_size = 0;
        
        // Allocate in various sizes to train the allocator
        constexpr std::size_t sizes[] = {64, 128, 256, 512, 1024, 2048, 4096};
        
        while (allocated_size < target_usage) {
            for (auto size : sizes) {
                if (allocated_size + size > target_usage) break;
                
                void* ptr = arena.allocate(size, CACHE_LINE_SIZE);
                allocated.push_back(ptr);
                allocated_size += size;
                
                // Touch the memory to ensure page is faulted in
                touch_memory(ptr, size);
            }
        }
        
        // Reset arena to free all test allocations
        arena.reset();
    }
    
    /**
     * Preheat a slab allocator by cycling through allocations
     */
    static void preheat(SlabAllocator& pool, std::size_t warmup_cycles = 100) {
        std::vector<void*> allocated;
        allocated.reserve(warmup_cycles);
        
        // Allocate and deallocate to warm up the free list
        for (std::size_t i = 0; i < warmup_cycles; ++i) {
            void* ptr = pool.allocate();
            touch_memory(ptr, pool.block_size());
            allocated.push_back(ptr);
        }
        
        // Deallocate in different order to train branch predictors
        std::reverse(allocated.begin(), allocated.end());
        for (void* ptr : allocated) {
            pool.deallocate(ptr);
        }
    }
    
    /**
     * Preheat thread-local pool by warming all size classes
     */
    static void preheat(ThreadLocalPool& pool) {
        constexpr std::size_t sizes[] = {64, 128, 256, 512, 1024, 2048, 4096};
        constexpr std::size_t warmup_per_size = 50;
        
        for (auto size : sizes) {
            std::vector<void*> allocated;
            allocated.reserve(warmup_per_size);
            
            for (std::size_t i = 0; i < warmup_per_size; ++i) {
                void* ptr = pool.allocate(size);
                touch_memory(ptr, size);
                allocated.push_back(ptr);
            }
            
            for (void* ptr : allocated) {
                pool.deallocate(ptr, size);
            }
        }
    }
    
    /**
     * Benchmark-style preheating with timing
     */
    struct PreheatStats {
        double warmup_time_ms;
        std::size_t allocations_performed;
        std::size_t bytes_touched;
    };
    
    static PreheatStats preheat_with_stats(ThreadLocalPool& pool) {
        auto start = std::chrono::high_resolution_clock::now();
        
        PreheatStats stats{0, 0, 0};
        
        constexpr std::size_t sizes[] = {64, 128, 256, 512, 1024, 2048, 4096};
        constexpr std::size_t warmup_per_size = 100;
        
        for (auto size : sizes) {
            std::vector<void*> allocated;
            allocated.reserve(warmup_per_size);
            
            for (std::size_t i = 0; i < warmup_per_size; ++i) {
                void* ptr = pool.allocate(size);
                touch_memory(ptr, size);
                allocated.push_back(ptr);
                
                stats.allocations_performed++;
                stats.bytes_touched += size;
            }
            
            for (void* ptr : allocated) {
                pool.deallocate(ptr, size);
            }
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        stats.warmup_time_ms = std::chrono::duration<double, std::milli>(end - start).count();
        
        return stats;
    }
    
private:
    /**
     * Touch memory to ensure pages are faulted in and caches are warm
     */
    static void touch_memory(void* ptr, std::size_t size) {
        auto* bytes = static_cast<volatile std::byte*>(ptr);
        
        // Touch every cache line
        for (std::size_t i = 0; i < size; i += CACHE_LINE_SIZE) {
            bytes[i] = std::byte{0};
        }
        
        // Also touch the last byte
        if (size > 0) {
            bytes[size - 1] = std::byte{0};
        }
    }
};

/**
 * Automatic Pool Warmer
 * 
 * RAII-style warmer that preheats pool on construction.
 * Useful for ensuring pools are warm at application startup.
 */
class AutoPoolWarmer {
public:
    explicit AutoPoolWarmer(ThreadLocalPool& pool) : pool_(pool) {
        auto stats = PoolPreheater::preheat_with_stats(pool_);
        warmup_time_ms_ = stats.warmup_time_ms;
    }
    
    double warmup_time() const noexcept { return warmup_time_ms_; }
    
private:
    ThreadLocalPool& pool_;
    double warmup_time_ms_;
};

/**
 * Periodic Rewarmer
 * 
 * For long-running applications, periodically rewarm pools
 * to ensure caches stay hot and pages remain resident.
 */
class PeriodicRewarmer {
public:
    PeriodicRewarmer(ThreadLocalPool& pool, std::chrono::seconds interval)
        : pool_(pool)
        , interval_(interval)
        , last_warmup_(std::chrono::steady_clock::now()) {}
    
    void check_and_rewarm() {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - last_warmup_);
        
        if (elapsed >= interval_) {
            PoolPreheater::preheat(pool_);
            last_warmup_ = now;
        }
    }
    
private:
    ThreadLocalPool& pool_;
    std::chrono::seconds interval_;
    std::chrono::steady_clock::time_point last_warmup_;
};

/**
 * Memory Prefetcher
 * 
 * Uses CPU prefetch instructions to bring data into cache before use.
 */
class Prefetcher {
public:
    // Prefetch for read
    static void prefetch_read(const void* ptr) {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_prefetch(ptr, 0, 3);  // Read, high temporal locality
#endif
    }
    
    // Prefetch for write
    static void prefetch_write(void* ptr) {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_prefetch(ptr, 1, 3);  // Write, high temporal locality
#endif
    }
    
    // Prefetch multiple cache lines ahead
    static void prefetch_range(const void* ptr, std::size_t size) {
        auto* bytes = static_cast<const std::byte*>(ptr);
        for (std::size_t i = 0; i < size; i += CACHE_LINE_SIZE) {
            prefetch_read(bytes + i);
        }
    }
};

} // namespace hft
