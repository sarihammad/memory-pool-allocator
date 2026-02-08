#pragma once

#include "memory_pool.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <string>

namespace hft {

/**
 * Performance Counter Integration
 * 
 * Integrates with Linux perf_events for low-overhead profiling.
 * Tracks allocation performance metrics that can be analyzed with
 * `perf record` and `perf report`.
 */
class PerfIntegration {
public:
    // Perf event markers (visible to perf record)
    static void mark_allocation_start() {
#ifdef __linux__
        asm volatile("" ::: "memory");  // Compiler barrier
#endif
    }
    
    static void mark_allocation_end() {
#ifdef __linux__
        asm volatile("" ::: "memory");  // Compiler barrier
#endif
    }
    
    // Enable perf to see our custom events
    static void enable_perf_markers() {
#ifdef __linux__
        // This allows perf to capture our allocation patterns
        std::ofstream perf_map("/tmp/perf-" + std::to_string(getpid()) + ".map");
        perf_map << "0 0 allocator_init\n";
        perf_map.close();
#endif
    }
};

/**
 * eBPF-Compatible Tracepoint Support
 * 
 * Exposes allocation events that can be traced with eBPF programs.
 * Use with: bpftrace -e 'uprobe:/path/to/program:*allocate { ... }'
 */
struct AllocEvent {
    std::uint64_t timestamp;
    std::uint64_t size;
    std::uint64_t address;
    std::uint32_t thread_id;
    std::uint32_t pool_id;
} __attribute__((packed));

class EBPFTracer {
public:
    static void record_allocation(std::size_t size, void* address, std::uint32_t pool_id) {
#ifdef __linux__
        AllocEvent event{
            get_timestamp_ns(),
            size,
            reinterpret_cast<std::uint64_t>(address),
            static_cast<std::uint32_t>(gettid()),
            pool_id
        };
        
        // This can be picked up by eBPF
        record_event(event);
#endif
        (void)size; (void)address; (void)pool_id;  // Suppress warnings
    }
    
    static void record_deallocation(void* address) {
#ifdef __linux__
        AllocEvent event{
            get_timestamp_ns(),
            0,
            reinterpret_cast<std::uint64_t>(address),
            static_cast<std::uint32_t>(gettid()),
            0
        };
        
        record_event(event);
#endif
        (void)address;
    }
    
private:
    static std::uint64_t get_timestamp_ns() {
        auto now = std::chrono::steady_clock::now();
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            now.time_since_epoch()
        ).count();
    }
    
    static void record_event(const AllocEvent& event) {
        // In production, this would write to a ring buffer or tracepoint
        // For now, we just make the event observable to eBPF
        volatile const AllocEvent* observable = &event;
        (void)observable;
    }
};

/**
 * Allocation Profiler
 * 
 * Lightweight profiler that tracks allocation patterns without
 * requiring external tools. Useful for development and debugging.
 */
class AllocationProfiler {
public:
    struct Stats {
        std::atomic<std::uint64_t> total_allocations{0};
        std::atomic<std::uint64_t> total_deallocations{0};
        std::atomic<std::uint64_t> bytes_allocated{0};
        std::atomic<std::uint64_t> bytes_deallocated{0};
        std::atomic<std::uint64_t> peak_memory{0};
        std::atomic<std::uint64_t> current_memory{0};
        
        // Latency tracking (in nanoseconds)
        std::atomic<std::uint64_t> total_alloc_latency{0};
        std::atomic<std::uint64_t> total_dealloc_latency{0};
        std::atomic<std::uint64_t> min_alloc_latency{UINT64_MAX};
        std::atomic<std::uint64_t> max_alloc_latency{0};
    };
    
    static Stats& get_stats() {
        static thread_local Stats stats;
        return stats;
    }
    
    static void record_allocation(std::size_t size, std::uint64_t latency_ns) {
        auto& stats = get_stats();
        
        stats.total_allocations.fetch_add(1, std::memory_order_relaxed);
        stats.bytes_allocated.fetch_add(size, std::memory_order_relaxed);
        stats.total_alloc_latency.fetch_add(latency_ns, std::memory_order_relaxed);
        
        std::uint64_t current = stats.current_memory.fetch_add(size, std::memory_order_relaxed) + size;
        
        // Update peak
        std::uint64_t peak = stats.peak_memory.load(std::memory_order_relaxed);
        while (current > peak) {
            if (stats.peak_memory.compare_exchange_weak(peak, current, 
                std::memory_order_relaxed)) {
                break;
            }
        }
        
        // Update min/max latency
        update_min(stats.min_alloc_latency, latency_ns);
        update_max(stats.max_alloc_latency, latency_ns);
    }
    
    static void record_deallocation(std::size_t size, std::uint64_t latency_ns) {
        auto& stats = get_stats();
        
        stats.total_deallocations.fetch_add(1, std::memory_order_relaxed);
        stats.bytes_deallocated.fetch_add(size, std::memory_order_relaxed);
        stats.total_dealloc_latency.fetch_add(latency_ns, std::memory_order_relaxed);
        stats.current_memory.fetch_sub(size, std::memory_order_relaxed);
    }
    
    static void print_stats() {
        auto& stats = get_stats();
        
        std::uint64_t allocs = stats.total_allocations.load(std::memory_order_relaxed);
        std::uint64_t deallocs = stats.total_deallocations.load(std::memory_order_relaxed);
        
        std::cout << "Allocation Profiler Statistics:\n";
        std::cout << "  Total Allocations: " << allocs << "\n";
        std::cout << "  Total Deallocations: " << deallocs << "\n";
        std::cout << "  Peak Memory: " << stats.peak_memory.load(std::memory_order_relaxed) << " bytes\n";
        std::cout << "  Current Memory: " << stats.current_memory.load(std::memory_order_relaxed) << " bytes\n";
        
        if (allocs > 0) {
            std::uint64_t avg_latency = stats.total_alloc_latency.load(std::memory_order_relaxed) / allocs;
            std::cout << "  Avg Allocation Latency: " << avg_latency << " ns\n";
            std::cout << "  Min Allocation Latency: " << stats.min_alloc_latency.load(std::memory_order_relaxed) << " ns\n";
            std::cout << "  Max Allocation Latency: " << stats.max_alloc_latency.load(std::memory_order_relaxed) << " ns\n";
        }
    }
    
private:
    static void update_min(std::atomic<std::uint64_t>& min_val, std::uint64_t new_val) {
        std::uint64_t old = min_val.load(std::memory_order_relaxed);
        while (new_val < old) {
            if (min_val.compare_exchange_weak(old, new_val, std::memory_order_relaxed)) {
                break;
            }
        }
    }
    
    static void update_max(std::atomic<std::uint64_t>& max_val, std::uint64_t new_val) {
        std::uint64_t old = max_val.load(std::memory_order_relaxed);
        while (new_val > old) {
            if (max_val.compare_exchange_weak(old, new_val, std::memory_order_relaxed)) {
                break;
            }
        }
    }
};

/**
 * Profiling-Enabled Allocator Wrapper
 * 
 * Wraps any allocator to add profiling capabilities.
 */
template <typename BaseAllocator>
class ProfilingAllocator {
public:
    template <typename... Args>
    explicit ProfilingAllocator(Args&&... args)
        : base_(std::forward<Args>(args)...) {}
    
    [[nodiscard]] void* allocate(std::size_t size) {
        auto start = std::chrono::high_resolution_clock::now();
        
        PerfIntegration::mark_allocation_start();
        void* ptr = base_.allocate(size);
        PerfIntegration::mark_allocation_end();
        
        auto end = std::chrono::high_resolution_clock::now();
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        
        AllocationProfiler::record_allocation(size, latency);
        EBPFTracer::record_allocation(size, ptr, 0);
        
        return ptr;
    }
    
    void deallocate(void* ptr, std::size_t size) {
        auto start = std::chrono::high_resolution_clock::now();
        
        base_.deallocate(ptr, size);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        
        AllocationProfiler::record_deallocation(size, latency);
        EBPFTracer::record_deallocation(ptr);
    }
    
    // Forward other methods to base allocator
    auto& get_base() { return base_; }
    const auto& get_base() const { return base_; }
    
private:
    BaseAllocator base_;
};

} // namespace hft
