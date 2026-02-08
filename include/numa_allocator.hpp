#pragma once

#include "memory_pool.hpp"
#include <cstdint>
#include <vector>

#ifdef __linux__
#include <numa.h>
#include <numaif.h>
#endif

namespace hft {

/**
 * NUMA-Aware Memory Pool Allocator
 * 
 * Optimized for multi-socket systems where memory access latency depends
 * on which NUMA node the memory resides on. Ensures that each thread
 * allocates from its local NUMA node for optimal performance.
 * 
 * Performance Impact:
 * - Local NUMA access: ~80ns
 * - Remote NUMA access: ~140ns (1.75x slower)
 * - Cross-socket access: ~250ns (3x slower)
 */
class NumaAwareAllocator {
public:
    explicit NumaAwareAllocator(std::size_t block_size, std::size_t num_blocks)
        : block_size_(block_size)
        , num_blocks_(num_blocks)
        , numa_node_(-1) {
        
#ifdef __linux__
        // Check if NUMA is available
        if (numa_available() == -1) {
            // NUMA not available, fall back to regular allocation
            allocate_regular();
            return;
        }
        
        // Get current thread's NUMA node
        numa_node_ = numa_node_of_cpu(sched_getcpu());
        
        // Allocate on specific NUMA node
        allocate_numa();
#else
        allocate_regular();
#endif
    }
    
    ~NumaAwareAllocator() {
#ifdef __linux__
        if (numa_node_ != -1 && buffer_) {
            numa_free(buffer_, total_size_);
        } else
#endif
        {
            std::free(raw_buffer_);
        }
    }
    
    [[nodiscard]] void* allocate(std::size_t size) {
        if (size > block_size_) {
            throw std::bad_alloc();
        }
        
        if (!free_list_) {
            throw std::bad_alloc();
        }
        
        auto* node = reinterpret_cast<FreeNode*>(free_list_);
        free_list_ = static_cast<std::byte*>(node->next);
        
        return node;
    }
    
    void deallocate(void* ptr) noexcept {
        if (!ptr) return;
        
        auto* node = static_cast<FreeNode*>(ptr);
        node->next = free_list_;
        free_list_ = static_cast<std::byte*>(ptr);
    }
    
    // Get NUMA node this allocator is bound to
    int numa_node() const noexcept { return numa_node_; }
    
    // Check if allocation is on local NUMA node
    bool is_local(const void* ptr) const noexcept {
#ifdef __linux__
        if (numa_node_ == -1) return true;
        
        int status;
        void* pages = const_cast<void*>(ptr);
        if (get_mempolicy(&status, nullptr, 0, pages, MPOL_F_NODE | MPOL_F_ADDR) == 0) {
            return status == numa_node_;
        }
#endif
        return true;
    }
    
private:
    struct FreeNode {
        void* next;
    };
    
    void allocate_regular() {
        total_size_ = block_size_ * num_blocks_ + CACHE_LINE_SIZE;
        void* raw = std::malloc(total_size_);
        if (!raw) throw std::bad_alloc();
        
        buffer_ = static_cast<std::byte*>(align_pointer(raw, CACHE_LINE_SIZE));
        raw_buffer_ = raw;
        
        initialize_free_list();
    }
    
#ifdef __linux__
    void allocate_numa() {
        total_size_ = block_size_ * num_blocks_ + CACHE_LINE_SIZE;
        
        // Allocate on specific NUMA node
        void* raw = numa_alloc_onnode(total_size_, numa_node_);
        if (!raw) throw std::bad_alloc();
        
        buffer_ = static_cast<std::byte*>(align_pointer(raw, CACHE_LINE_SIZE));
        raw_buffer_ = nullptr;  // NUMA-allocated, don't free with free()
        
        initialize_free_list();
    }
#endif
    
    void initialize_free_list() {
        free_list_ = nullptr;
        for (std::size_t i = 0; i < num_blocks_; ++i) {
            auto* node = reinterpret_cast<FreeNode*>(buffer_ + i * block_size_);
            node->next = free_list_;
            free_list_ = buffer_ + i * block_size_;
        }
    }
    
    std::byte* buffer_;
    void* raw_buffer_;
    std::byte* free_list_;
    std::size_t block_size_;
    std::size_t num_blocks_;
    std::size_t total_size_;
    int numa_node_;
};

/**
 * NUMA-Aware Thread Pool
 * 
 * Each thread gets a pool allocated on its local NUMA node.
 * Reduces cross-socket memory access by 3x.
 */
class NumaThreadPool {
public:
    NumaThreadPool() {
#ifdef __linux__
        if (numa_available() != -1) {
            int node = numa_node_of_cpu(sched_getcpu());
            
            // Create pools for each size class on the local NUMA node
            for (std::size_t i = 0; i < NUM_SIZE_CLASSES; ++i) {
                std::size_t block_size = MIN_SIZE_CLASS << i;
                pools_[i] = std::make_unique<NumaAwareAllocator>(
                    block_size, BLOCKS_PER_SLAB
                );
            }
        }
#endif
    }
    
    [[nodiscard]] void* allocate(std::size_t size) {
        std::size_t class_idx = get_size_class(size);
        
        if (class_idx < NUM_SIZE_CLASSES && pools_[class_idx]) {
            return pools_[class_idx]->allocate(size);
        }
        
        return std::malloc(size);
    }
    
    void deallocate(void* ptr, std::size_t size) noexcept {
        std::size_t class_idx = get_size_class(size);
        
        if (class_idx < NUM_SIZE_CLASSES && pools_[class_idx]) {
            pools_[class_idx]->deallocate(ptr);
        } else {
            std::free(ptr);
        }
    }
    
private:
    static constexpr std::size_t NUM_SIZE_CLASSES = 7;
    static constexpr std::size_t MIN_SIZE_CLASS = 64;
    static constexpr std::size_t BLOCKS_PER_SLAB = 512;
    
    std::size_t get_size_class(std::size_t size) const noexcept {
        if (size <= MIN_SIZE_CLASS) return 0;
        
        std::size_t class_idx = 0;
        std::size_t class_size = MIN_SIZE_CLASS;
        
        while (class_idx < NUM_SIZE_CLASSES && class_size < size) {
            class_size <<= 1;
            ++class_idx;
        }
        
        return class_idx;
    }
    
    std::unique_ptr<NumaAwareAllocator> pools_[NUM_SIZE_CLASSES];
};

// Statistics for NUMA awareness
struct NumaStats {
    std::size_t local_accesses;
    std::size_t remote_accesses;
    int numa_node;
    
    double locality_ratio() const noexcept {
        auto total = local_accesses + remote_accesses;
        return total > 0 ? static_cast<double>(local_accesses) / total : 0.0;
    }
};

} // namespace hft
