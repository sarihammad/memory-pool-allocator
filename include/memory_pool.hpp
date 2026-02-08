#pragma once

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <vector>

namespace hft {

// Cache line size for modern x86-64 processors
static constexpr std::size_t CACHE_LINE_SIZE = 64;

// Alignment helper - ensures pointer is aligned to cache line boundary
inline void* align_pointer(void* ptr, std::size_t alignment) noexcept {
    auto addr = reinterpret_cast<std::uintptr_t>(ptr);
    auto aligned = (addr + alignment - 1) & ~(alignment - 1);
    return reinterpret_cast<void*>(aligned);
}

// Memory block header for tracking and debugging
struct alignas(CACHE_LINE_SIZE) BlockHeader {
    std::uint32_t magic;        // Magic number for validation
    std::uint32_t pool_id;      // Which pool owns this block
    std::size_t size;           // Size of the allocation
    std::uint64_t timestamp;    // Allocation timestamp for debugging
    
    static constexpr std::uint32_t MAGIC_VALUE = 0xDEADBEEF;
    
    bool is_valid() const noexcept {
        return magic == MAGIC_VALUE;
    }
};

/**
 * Linear (Bump) Allocator
 * 
 * Ultra-fast allocator that simply bumps a pointer forward.
 * Perfect for temporary allocations that are freed all at once.
 * Achieves near-zero overhead: just a pointer increment and bounds check.
 * 
 * Thread-Safety: NOT thread-safe. Use with thread_local storage.
 */
class LinearAllocator {
public:
    explicit LinearAllocator(std::size_t capacity = 1024 * 1024)  // 1MB default
        : capacity_(capacity)
        , current_(0)
        , peak_usage_(0) {
        
        // Allocate aligned memory
        void* raw = std::malloc(capacity + CACHE_LINE_SIZE);
        if (!raw) throw std::bad_alloc();
        
        buffer_ = static_cast<std::byte*>(align_pointer(raw, CACHE_LINE_SIZE));
        raw_buffer_ = raw;
    }
    
    ~LinearAllocator() {
        std::free(raw_buffer_);
    }
    
    // Non-copyable, movable
    LinearAllocator(const LinearAllocator&) = delete;
    LinearAllocator& operator=(const LinearAllocator&) = delete;
    LinearAllocator(LinearAllocator&& other) noexcept
        : buffer_(other.buffer_)
        , raw_buffer_(other.raw_buffer_)
        , capacity_(other.capacity_)
        , current_(other.current_)
        , peak_usage_(other.peak_usage_) {
        other.buffer_ = nullptr;
        other.raw_buffer_ = nullptr;
    }
    
    /**
     * Allocate memory with specified alignment
     * O(1) complexity - just pointer arithmetic
     */
    [[nodiscard]] void* allocate(std::size_t size, std::size_t alignment = CACHE_LINE_SIZE) {
        // Align the current position
        std::size_t aligned_current = (current_ + alignment - 1) & ~(alignment - 1);
        std::size_t new_current = aligned_current + size;
        
        if (new_current > capacity_) {
            throw std::bad_alloc();
        }
        
        current_ = new_current;
        peak_usage_ = std::max(peak_usage_, current_);
        
        return buffer_ + aligned_current;
    }
    
    /**
     * Reset the allocator - frees all allocations at once
     * This is the key advantage: O(1) mass deallocation
     */
    void reset() noexcept {
        current_ = 0;
    }
    
    // Statistics
    std::size_t bytes_allocated() const noexcept { return current_; }
    std::size_t peak_usage() const noexcept { return peak_usage_; }
    std::size_t capacity() const noexcept { return capacity_; }
    
private:
    std::byte* buffer_;
    void* raw_buffer_;
    std::size_t capacity_;
    std::size_t current_;
    std::size_t peak_usage_;
};

/**
 * Slab/Pool Allocator with Free List
 * 
 * Manages fixed-size chunks using an intrusive free list.
 * Provides O(1) allocation and deallocation without fragmentation.
 * Each free block stores a pointer to the next free block.
 * 
 * Thread-Safety: NOT thread-safe. Use with thread_local storage.
 */
class SlabAllocator {
private:
    struct FreeNode {
        FreeNode* next;
    };
    
public:
    SlabAllocator(std::size_t block_size, std::size_t num_blocks)
        : block_size_(std::max(block_size, sizeof(FreeNode)))
        , num_blocks_(num_blocks)
        , allocated_count_(0)
        , peak_allocated_(0)
        , pool_id_(next_pool_id_++) {
        
        // Ensure block size is cache-line aligned
        block_size_ = (block_size_ + CACHE_LINE_SIZE - 1) & ~(CACHE_LINE_SIZE - 1);
        
        // Allocate the entire slab
        std::size_t total_size = block_size_ * num_blocks + CACHE_LINE_SIZE;
        void* raw = std::malloc(total_size);
        if (!raw) throw std::bad_alloc();
        
        buffer_ = static_cast<std::byte*>(align_pointer(raw, CACHE_LINE_SIZE));
        raw_buffer_ = raw;
        
        // Initialize the free list
        free_list_ = nullptr;
        for (std::size_t i = 0; i < num_blocks_; ++i) {
            auto* node = reinterpret_cast<FreeNode*>(buffer_ + i * block_size_);
            node->next = free_list_;
            free_list_ = node;
        }
    }
    
    ~SlabAllocator() {
        std::free(raw_buffer_);
    }
    
    // Non-copyable, movable
    SlabAllocator(const SlabAllocator&) = delete;
    SlabAllocator& operator=(const SlabAllocator&) = delete;
    SlabAllocator(SlabAllocator&& other) noexcept
        : buffer_(other.buffer_)
        , raw_buffer_(other.raw_buffer_)
        , free_list_(other.free_list_)
        , block_size_(other.block_size_)
        , num_blocks_(other.num_blocks_)
        , allocated_count_(other.allocated_count_)
        , peak_allocated_(other.peak_allocated_)
        , pool_id_(other.pool_id_) {
        other.buffer_ = nullptr;
        other.raw_buffer_ = nullptr;
        other.free_list_ = nullptr;
    }
    
    /**
     * Allocate a fixed-size block from the pool
     * O(1) - just pop from free list
     */
    [[nodiscard]] void* allocate() {
        if (!free_list_) {
            throw std::bad_alloc();
        }
        
        // Pop from free list
        void* block = free_list_;
        free_list_ = free_list_->next;
        
        ++allocated_count_;
        peak_allocated_ = std::max(peak_allocated_, allocated_count_);
        
        return block;
    }
    
    /**
     * Allocate with memory tagging for debugging
     */
    [[nodiscard]] void* allocate_tagged(std::size_t requested_size) {
        if (requested_size + sizeof(BlockHeader) > block_size_) {
            throw std::bad_alloc();
        }
        
        auto* block = static_cast<std::byte*>(allocate());
        
        // Write header
        new (block) BlockHeader{
            BlockHeader::MAGIC_VALUE,
            pool_id_,
            requested_size,
            get_timestamp()
        };
        
        return block + sizeof(BlockHeader);
    }
    
    /**
     * Deallocate a block - return it to the free list
     * O(1) - just push to free list
     */
    void deallocate(void* ptr) noexcept {
        if (!ptr) return;
        
        assert(owns(ptr) && "Pointer does not belong to this pool");
        
        // Push to free list
        auto* node = static_cast<FreeNode*>(ptr);
        node->next = free_list_;
        free_list_ = node;
        
        --allocated_count_;
    }
    
    /**
     * Deallocate with header validation
     */
    void deallocate_tagged(void* ptr) noexcept {
        if (!ptr) return;
        
        auto* block = static_cast<std::byte*>(ptr) - sizeof(BlockHeader);
        auto* header = reinterpret_cast<BlockHeader*>(block);
        
        assert(header->is_valid() && "Corrupted block header");
        assert(header->pool_id == pool_id_ && "Block from wrong pool");
        
        deallocate(block);
    }
    
    /**
     * Check if a pointer belongs to this pool
     */
    bool owns(const void* ptr) const noexcept {
        auto addr = reinterpret_cast<std::uintptr_t>(ptr);
        auto start = reinterpret_cast<std::uintptr_t>(buffer_);
        auto end = start + block_size_ * num_blocks_;
        return addr >= start && addr < end;
    }
    
    // Statistics
    std::size_t block_size() const noexcept { return block_size_; }
    std::size_t num_blocks() const noexcept { return num_blocks_; }
    std::size_t allocated_blocks() const noexcept { return allocated_count_; }
    std::size_t free_blocks() const noexcept { return num_blocks_ - allocated_count_; }
    std::size_t peak_allocated() const noexcept { return peak_allocated_; }
    std::uint32_t pool_id() const noexcept { return pool_id_; }
    
private:
    static std::uint64_t get_timestamp() noexcept {
        // Use a portable timestamp instead of TSC
        auto now = std::chrono::steady_clock::now();
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                now.time_since_epoch()
            ).count()
        );
    }
    
    std::byte* buffer_;
    void* raw_buffer_;
    FreeNode* free_list_;
    std::size_t block_size_;
    std::size_t num_blocks_;
    std::size_t allocated_count_;
    std::size_t peak_allocated_;
    std::uint32_t pool_id_;
    
    static inline std::atomic<std::uint32_t> next_pool_id_{1};
};

/**
 * Thread-Local Memory Pool Manager
 * 
 * Combines multiple slab allocators for different size classes.
 * Each thread gets its own instance via thread_local storage,
 * completely eliminating lock contention.
 */
class ThreadLocalPool {
private:
    // Size classes (in bytes): 64, 128, 256, 512, 1024, 2048, 4096
    static constexpr std::size_t NUM_SIZE_CLASSES = 7;
    static constexpr std::size_t MIN_SIZE_CLASS = 64;
    static constexpr std::size_t BLOCKS_PER_SLAB = 512;  // 512 blocks per slab
    
public:
    ThreadLocalPool() {
        // Initialize slab allocators for each size class
        for (std::size_t i = 0; i < NUM_SIZE_CLASSES; ++i) {
            std::size_t block_size = MIN_SIZE_CLASS << i;
            slabs_[i] = std::make_unique<SlabAllocator>(block_size, BLOCKS_PER_SLAB);
        }
    }
    
    /**
     * Allocate memory of specified size
     * Automatically selects the appropriate slab allocator
     */
    [[nodiscard]] void* allocate(std::size_t size) {
        std::size_t size_class = get_size_class(size);
        
        if (size_class < NUM_SIZE_CLASSES) {
            return slabs_[size_class]->allocate_tagged(size);
        }
        
        // Fall back to system allocator for large allocations
        return std::malloc(size);
    }
    
    /**
     * Deallocate memory
     * Automatically routes to the correct slab allocator
     */
    void deallocate(void* ptr, std::size_t size) noexcept {
        if (!ptr) return;
        
        std::size_t size_class = get_size_class(size);
        
        if (size_class < NUM_SIZE_CLASSES) {
            slabs_[size_class]->deallocate_tagged(ptr);
        } else {
            std::free(ptr);
        }
    }
    
    // Get statistics for all pools
    struct Stats {
        std::size_t total_allocated;
        std::size_t total_capacity;
        std::size_t peak_usage;
    };
    
    Stats get_stats() const noexcept {
        Stats stats{0, 0, 0};
        for (const auto& slab : slabs_) {
            if (slab) {
                stats.total_allocated += slab->allocated_blocks() * slab->block_size();
                stats.total_capacity += slab->num_blocks() * slab->block_size();
                stats.peak_usage += slab->peak_allocated() * slab->block_size();
            }
        }
        return stats;
    }
    
private:
    std::size_t get_size_class(std::size_t size) const noexcept {
        // Add header size
        size += sizeof(BlockHeader);
        
        // Find the smallest size class that fits
        if (size <= MIN_SIZE_CLASS) return 0;
        
        // Use bit manipulation to find the size class
        std::size_t class_idx = 0;
        std::size_t class_size = MIN_SIZE_CLASS;
        
        while (class_idx < NUM_SIZE_CLASSES && class_size < size) {
            class_size <<= 1;
            ++class_idx;
        }
        
        return class_idx;
    }
    
    std::unique_ptr<SlabAllocator> slabs_[NUM_SIZE_CLASSES];
};

// Thread-local pool instance - each thread gets its own
inline thread_local ThreadLocalPool thread_pool;

/**
 * Get the thread-local pool for the current thread
 * This is the main entry point for using the allocator
 */
inline ThreadLocalPool& get_thread_pool() noexcept {
    return thread_pool;
}

} // namespace hft
