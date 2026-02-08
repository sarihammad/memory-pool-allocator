#include "../include/memory_pool.hpp"
#include "../include/stl_allocator.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <vector>

using namespace hft;

// High-resolution timer
class Timer {
public:
    void start() {
        start_ = std::chrono::high_resolution_clock::now();
    }
    
    double elapsed_ns() const {
        auto end = std::chrono::high_resolution_clock::now();
        return std::chrono::duration<double, std::nano>(end - start_).count();
    }
    
    double elapsed_us() const {
        return elapsed_ns() / 1000.0;
    }
    
    double elapsed_ms() const {
        return elapsed_ns() / 1000000.0;
    }
    
private:
    std::chrono::high_resolution_clock::time_point start_;
};

// Statistics calculator
struct Stats {
    double mean;
    double median;
    double min;
    double max;
    double p95;
    double p99;
    double stddev;
    
    static Stats calculate(std::vector<double> samples) {
        if (samples.empty()) return {0, 0, 0, 0, 0, 0, 0};
        
        std::sort(samples.begin(), samples.end());
        
        Stats s;
        s.min = samples.front();
        s.max = samples.back();
        s.median = samples[samples.size() / 2];
        
        size_t p95_idx = static_cast<size_t>(samples.size() * 0.95);
        size_t p99_idx = static_cast<size_t>(samples.size() * 0.99);
        s.p95 = samples[p95_idx];
        s.p99 = samples[p99_idx];
        
        double sum = 0;
        for (double v : samples) sum += v;
        s.mean = sum / samples.size();
        
        double var_sum = 0;
        for (double v : samples) {
            double diff = v - s.mean;
            var_sum += diff * diff;
        }
        s.stddev = std::sqrt(var_sum / samples.size());
        
        return s;
    }
    
    void print(const std::string& prefix) const {
        std::cout << prefix << " Latency Statistics (ns):\n";
        std::cout << "  Mean:   " << std::fixed << std::setprecision(2) << mean << " ns\n";
        std::cout << "  Median: " << median << " ns\n";
        std::cout << "  Min:    " << min << " ns\n";
        std::cout << "  Max:    " << max << " ns\n";
        std::cout << "  P95:    " << p95 << " ns\n";
        std::cout << "  P99:    " << p99 << " ns\n";
        std::cout << "  StdDev: " << stddev << " ns\n";
    }
};

// ============================================================================
// Benchmark 1: Allocation Latency (Single Size)
// ============================================================================

void benchmark_allocation_latency() {
    std::cout << "\n========================================\n";
    std::cout << "Benchmark 1: Allocation Latency\n";
    std::cout << "========================================\n";
    
    constexpr int ITERATIONS = 10000;  // Reduced from 100000
    constexpr size_t ALLOC_SIZE = 256;
    
    std::vector<double> pool_times;
    std::vector<double> malloc_times;
    
    Timer timer;
    
    // Benchmark pool allocator
    {
        auto& pool = get_thread_pool();
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        for (int i = 0; i < ITERATIONS; ++i) {
            timer.start();
            void* p = pool.allocate(ALLOC_SIZE);
            double elapsed = timer.elapsed_ns();
            pool_times.push_back(elapsed);
            ptrs.push_back(p);
        }
        
        // Cleanup
        for (void* p : ptrs) {
            pool.deallocate(p, ALLOC_SIZE);
        }
    }
    
    // Benchmark malloc
    {
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        for (int i = 0; i < ITERATIONS; ++i) {
            timer.start();
            void* p = std::malloc(ALLOC_SIZE);
            double elapsed = timer.elapsed_ns();
            malloc_times.push_back(elapsed);
            ptrs.push_back(p);
        }
        
        // Cleanup
        for (void* p : ptrs) {
            std::free(p);
        }
    }
    
    auto pool_stats = Stats::calculate(pool_times);
    auto malloc_stats = Stats::calculate(malloc_times);
    
    std::cout << "\nPool Allocator:\n";
    pool_stats.print("  ");
    
    std::cout << "\nStandard malloc:\n";
    malloc_stats.print("  ");
    
    double speedup = malloc_stats.mean / pool_stats.mean;
    std::cout << "\nSpeedup: " << std::fixed << std::setprecision(2) 
              << speedup << "x faster\n";
}

// ============================================================================
// Benchmark 2: Allocation Jitter (Histogram)
// ============================================================================

void benchmark_allocation_jitter() {
    std::cout << "\n========================================\n";
    std::cout << "Benchmark 2: Allocation Jitter\n";
    std::cout << "========================================\n";
    
    constexpr int ITERATIONS = 10000;  // Reduced from 100000
    constexpr size_t ALLOC_SIZE = 128;
    
    std::vector<double> pool_times;
    std::vector<double> malloc_times;
    
    Timer timer;
    
    // Pool allocator
    {
        auto& pool = get_thread_pool();
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        for (int i = 0; i < ITERATIONS; ++i) {
            timer.start();
            void* p = pool.allocate(ALLOC_SIZE);
            double elapsed = timer.elapsed_ns();
            pool_times.push_back(elapsed);
            ptrs.push_back(p);
        }
        
        for (void* p : ptrs) {
            pool.deallocate(p, ALLOC_SIZE);
        }
    }
    
    // malloc
    {
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        for (int i = 0; i < ITERATIONS; ++i) {
            timer.start();
            void* p = std::malloc(ALLOC_SIZE);
            double elapsed = timer.elapsed_ns();
            malloc_times.push_back(elapsed);
            ptrs.push_back(p);
        }
        
        for (void* p : ptrs) {
            std::free(p);
        }
    }
    
    // Create histogram
    auto create_histogram = [](const std::vector<double>& times, int bins) {
        std::map<int, int> hist;
        for (double t : times) {
            int bucket = static_cast<int>(t / 10);  // 10ns buckets
            hist[bucket]++;
        }
        return hist;
    };
    
    auto pool_hist = create_histogram(pool_times, 20);
    auto malloc_hist = create_histogram(malloc_times, 20);
    
    std::cout << "\nPool Allocator Latency Distribution (10ns buckets):\n";
    for (const auto& [bucket, count] : pool_hist) {
        if (count > ITERATIONS / 100) {  // Show buckets with >1% of samples
            int bar_len = (count * 50) / ITERATIONS;
            std::cout << std::setw(6) << bucket * 10 << "ns: " 
                      << std::string(bar_len, '#') << " (" << count << ")\n";
        }
    }
    
    std::cout << "\nStandard malloc Latency Distribution (10ns buckets):\n";
    for (const auto& [bucket, count] : malloc_hist) {
        if (count > ITERATIONS / 100) {
            int bar_len = (count * 50) / ITERATIONS;
            std::cout << std::setw(6) << bucket * 10 << "ns: " 
                      << std::string(bar_len, '#') << " (" << count << ")\n";
        }
    }
    
    auto pool_stats = Stats::calculate(pool_times);
    auto malloc_stats = Stats::calculate(malloc_times);
    
    double pool_jitter = pool_stats.max - pool_stats.min;
    double malloc_jitter = malloc_stats.max - malloc_stats.min;
    
    std::cout << "\nJitter Analysis:\n";
    std::cout << "  Pool Allocator Jitter:  " << std::fixed << std::setprecision(2) 
              << pool_jitter << " ns\n";
    std::cout << "  Standard malloc Jitter: " << malloc_jitter << " ns\n";
    std::cout << "  Jitter Reduction:       " 
              << (1.0 - pool_jitter / malloc_jitter) * 100.0 << "%\n";
}

// ============================================================================
// Benchmark 3: Throughput (Allocations per Second)
// ============================================================================

void benchmark_throughput() {
    std::cout << "\n========================================\n";
    std::cout << "Benchmark 3: Throughput\n";
    std::cout << "========================================\n";
    
    constexpr int DURATION_MS = 1000;
    constexpr size_t ALLOC_SIZE = 256;
    
    Timer timer;
    
    // Pool allocator throughput
    {
        auto& pool = get_thread_pool();
        std::vector<void*> ptrs;
        ptrs.reserve(1000000);
        
        timer.start();
        int count = 0;
        
        while (timer.elapsed_ms() < DURATION_MS) {
            void* p = pool.allocate(ALLOC_SIZE);
            ptrs.push_back(p);
            ++count;
        }
        
        double elapsed_sec = timer.elapsed_ms() / 1000.0;
        double throughput = count / elapsed_sec;
        
        std::cout << "\nPool Allocator:\n";
        std::cout << "  Allocations: " << count << "\n";
        std::cout << "  Time: " << std::fixed << std::setprecision(3) 
                  << elapsed_sec << " seconds\n";
        std::cout << "  Throughput: " << std::fixed << std::setprecision(2) 
                  << throughput / 1000000.0 << " million allocs/sec\n";
        
        // Cleanup
        for (void* p : ptrs) {
            pool.deallocate(p, ALLOC_SIZE);
        }
    }
    
    // malloc throughput
    {
        std::vector<void*> ptrs;
        ptrs.reserve(1000000);
        
        timer.start();
        int count = 0;
        
        while (timer.elapsed_ms() < DURATION_MS) {
            void* p = std::malloc(ALLOC_SIZE);
            ptrs.push_back(p);
            ++count;
        }
        
        double elapsed_sec = timer.elapsed_ms() / 1000.0;
        double throughput = count / elapsed_sec;
        
        std::cout << "\nStandard malloc:\n";
        std::cout << "  Allocations: " << count << "\n";
        std::cout << "  Time: " << std::fixed << std::setprecision(3) 
                  << elapsed_sec << " seconds\n";
        std::cout << "  Throughput: " << std::fixed << std::setprecision(2) 
                  << throughput / 1000000.0 << " million allocs/sec\n";
        
        // Cleanup
        for (void* p : ptrs) {
            std::free(p);
        }
    }
}

// ============================================================================
// Benchmark 4: Mixed Allocation Sizes
// ============================================================================

void benchmark_mixed_sizes() {
    std::cout << "\n========================================\n";
    std::cout << "Benchmark 4: Mixed Allocation Sizes\n";
    std::cout << "========================================\n";
    
    constexpr int ITERATIONS = 50000;
    std::vector<size_t> sizes = {64, 128, 256, 512, 1024, 2048};
    
    std::vector<double> pool_times;
    std::vector<double> malloc_times;
    
    Timer timer;
    std::mt19937 rng(42);
    std::uniform_int_distribution<size_t> dist(0, sizes.size() - 1);
    
    // Pool allocator
    {
        auto& pool = get_thread_pool();
        std::vector<std::pair<void*, size_t>> ptrs;
        ptrs.reserve(ITERATIONS);
        
        for (int i = 0; i < ITERATIONS; ++i) {
            size_t size = sizes[dist(rng)];
            
            timer.start();
            void* p = pool.allocate(size);
            double elapsed = timer.elapsed_ns();
            
            pool_times.push_back(elapsed);
            ptrs.emplace_back(p, size);
        }
        
        for (auto [p, size] : ptrs) {
            pool.deallocate(p, size);
        }
    }
    
    // Reset RNG for fair comparison
    rng.seed(42);
    
    // malloc
    {
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        for (int i = 0; i < ITERATIONS; ++i) {
            size_t size = sizes[dist(rng)];
            
            timer.start();
            void* p = std::malloc(size);
            double elapsed = timer.elapsed_ns();
            
            malloc_times.push_back(elapsed);
            ptrs.push_back(p);
        }
        
        for (void* p : ptrs) {
            std::free(p);
        }
    }
    
    auto pool_stats = Stats::calculate(pool_times);
    auto malloc_stats = Stats::calculate(malloc_times);
    
    std::cout << "\nPool Allocator:\n";
    pool_stats.print("  ");
    
    std::cout << "\nStandard malloc:\n";
    malloc_stats.print("  ");
    
    double speedup = malloc_stats.mean / pool_stats.mean;
    std::cout << "\nSpeedup: " << std::fixed << std::setprecision(2) 
              << speedup << "x faster\n";
}

// ============================================================================
// Benchmark 5: STL Container Performance
// ============================================================================

void benchmark_stl_containers() {
    std::cout << "\n========================================\n";
    std::cout << "Benchmark 5: STL Container Performance\n";
    std::cout << "========================================\n";
    
    constexpr int ITERATIONS = 10000;
    
    Timer timer;
    
    // Vector with pool allocator
    {
        timer.start();
        std::vector<int, FastPoolAllocator<int>> vec;
        
        for (int i = 0; i < ITERATIONS; ++i) {
            vec.push_back(i);
        }
        
        double elapsed = timer.elapsed_us();
        std::cout << "\nvector<int, FastPoolAllocator>:\n";
        std::cout << "  Time: " << std::fixed << std::setprecision(2) 
                  << elapsed << " µs\n";
        std::cout << "  Time per push_back: " << elapsed / ITERATIONS << " µs\n";
    }
    
    // Vector with std::allocator
    {
        timer.start();
        std::vector<int> vec;
        
        for (int i = 0; i < ITERATIONS; ++i) {
            vec.push_back(i);
        }
        
        double elapsed = timer.elapsed_us();
        std::cout << "\nvector<int, std::allocator>:\n";
        std::cout << "  Time: " << std::fixed << std::setprecision(2) 
                  << elapsed << " µs\n";
        std::cout << "  Time per push_back: " << elapsed / ITERATIONS << " µs\n";
    }
}

// ============================================================================
// Benchmark 6: Deallocation Performance
// ============================================================================

void benchmark_deallocation() {
    std::cout << "\n========================================\n";
    std::cout << "Benchmark 6: Deallocation Performance\n";
    std::cout << "========================================\n";
    
    constexpr int ITERATIONS = 10000;  // Reduced from 100000
    constexpr size_t ALLOC_SIZE = 256;
    
    Timer timer;
    
    // Pool allocator
    {
        auto& pool = get_thread_pool();
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        // Allocate
        for (int i = 0; i < ITERATIONS; ++i) {
            ptrs.push_back(pool.allocate(ALLOC_SIZE));
        }
        
        // Deallocate and measure
        std::vector<double> times;
        for (void* p : ptrs) {
            timer.start();
            pool.deallocate(p, ALLOC_SIZE);
            times.push_back(timer.elapsed_ns());
        }
        
        auto stats = Stats::calculate(times);
        std::cout << "\nPool Allocator Deallocation:\n";
        stats.print("  ");
    }
    
    // malloc/free
    {
        std::vector<void*> ptrs;
        ptrs.reserve(ITERATIONS);
        
        // Allocate
        for (int i = 0; i < ITERATIONS; ++i) {
            ptrs.push_back(std::malloc(ALLOC_SIZE));
        }
        
        // Deallocate and measure
        std::vector<double> times;
        for (void* p : ptrs) {
            timer.start();
            std::free(p);
            times.push_back(timer.elapsed_ns());
        }
        
        auto stats = Stats::calculate(times);
        std::cout << "\nStandard free:\n";
        stats.print("  ");
    }
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "===========================================\n";
    std::cout << "Memory Pool Allocator Benchmark Suite\n";
    std::cout << "===========================================\n";
    
    benchmark_allocation_latency();
    benchmark_allocation_jitter();
    benchmark_throughput();
    benchmark_mixed_sizes();
    benchmark_stl_containers();
    benchmark_deallocation();
    
    std::cout << "\n===========================================\n";
    std::cout << "Benchmarks Complete!\n";
    std::cout << "===========================================\n";
    
    return 0;
}
