#pragma once

#include "memory_pool.hpp"
#include <cstdint>
#include <sys/mman.h>

namespace hft {

/**
 * Transparent Huge Pages (THP) Allocator
 * 
 * Uses 2MB pages instead of 4KB pages for significant performance benefits:
 * - Fewer TLB misses (Translation Lookaside Buffer)
 * - Reduced page table walks (4 levels -> 3 levels)
 * - Better memory bandwidth utilization
 * 
 * Performance Impact:
 * - TLB miss latency: ~200 cycles (4KB pages) vs ~10 cycles (2MB pages)
 * - TLB coverage: 32 entries × 4KB = 128KB vs 32 entries × 2MB = 64MB
 * - Effective speedup: 5-15% for memory-intensive workloads
 */
class HugePageAllocator {
public:
    static constexpr std::size_t HUGE_PAGE_SIZE = 2 * 1024 * 1024;  // 2MB
    
    explicit HugePageAllocator(std::size_t capacity)
        : capacity_(align_to_huge_page(capacity))
        , current_(0)
        , buffer_(nullptr)
        , use_huge_pages_(true) {
        
        allocate_with_huge_pages();
    }
    
    ~HugePageAllocator() {
        if (buffer_) {
            munmap(buffer_, capacity_);
        }
    }
    
    // Non-copyable, movable
    HugePageAllocator(const HugePageAllocator&) = delete;
    HugePageAllocator& operator=(const HugePageAllocator&) = delete;
    
    [[nodiscard]] void* allocate(std::size_t size, std::size_t alignment = CACHE_LINE_SIZE) {
        std::size_t aligned_current = (current_ + alignment - 1) & ~(alignment - 1);
        std::size_t new_current = aligned_current + size;
        
        if (new_current > capacity_) {
            throw std::bad_alloc();
        }
        
        current_ = new_current;
        return buffer_ + aligned_current;
    }
    
    void reset() noexcept {
        current_ = 0;
    }
    
    std::size_t bytes_allocated() const noexcept { return current_; }
    std::size_t capacity() const noexcept { return capacity_; }
    bool using_huge_pages() const noexcept { return use_huge_pages_; }
    
    // Get actual page size being used
    std::size_t page_size() const noexcept {
        return use_huge_pages_ ? HUGE_PAGE_SIZE : 4096;
    }
    
    // Prefault all huge pages (optional preheating)
    void prefault() {
        if (!buffer_) return;
        
        // Touch each huge page to ensure it's allocated
        for (std::size_t offset = 0; offset < capacity_; offset += HUGE_PAGE_SIZE) {
            volatile std::byte touch = buffer_[offset];
            (void)touch;
        }
    }
    
    // Advise kernel about access patterns
    void advise_sequential() {
#ifdef __linux__
        if (buffer_) {
            madvise(buffer_, capacity_, MADV_SEQUENTIAL);
        }
#endif
    }
    
    void advise_random() {
#ifdef __linux__
        if (buffer_) {
            madvise(buffer_, capacity_, MADV_RANDOM);
        }
#endif
    }
    
private:
    static std::size_t align_to_huge_page(std::size_t size) noexcept {
        return (size + HUGE_PAGE_SIZE - 1) & ~(HUGE_PAGE_SIZE - 1);
    }
    
    void allocate_with_huge_pages() {
#ifdef __linux__
        // Try to allocate with huge pages
        buffer_ = static_cast<std::byte*>(mmap(
            nullptr,
            capacity_,
            PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB,
            -1,
            0
        ));
        
        if (buffer_ == MAP_FAILED) {
            // Huge pages failed, try transparent huge pages (THP)
            buffer_ = static_cast<std::byte*>(mmap(
                nullptr,
                capacity_,
                PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS,
                -1,
                0
            ));
            
            if (buffer_ == MAP_FAILED) {
                throw std::bad_alloc();
            }
            
            // Advise kernel to use THP
            madvise(buffer_, capacity_, MADV_HUGEPAGE);
            use_huge_pages_ = false;  // Using THP, not explicit huge pages
        }
#else
        // Fallback for non-Linux systems
        buffer_ = static_cast<std::byte*>(mmap(
            nullptr,
            capacity_,
            PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS,
            -1,
            0
        ));
        
        if (buffer_ == MAP_FAILED) {
            throw std::bad_alloc();
        }
        
        use_huge_pages_ = false;
#endif
    }
    
    std::byte* buffer_;
    std::size_t capacity_;
    std::size_t current_;
    bool use_huge_pages_;
};

/**
 * Huge Page Pool Allocator
 * 
 * Combines huge pages with slab allocation for best of both worlds:
 * - Large backing store uses 2MB pages (reduced TLB pressure)
 * - Fixed-size allocation uses free list (O(1) operations)
 */
class HugePagePoolAllocator {
public:
    HugePagePoolAllocator(std::size_t block_size, std::size_t num_blocks)
        : huge_page_alloc_(block_size * num_blocks)
        , block_size_(block_size)
        , num_blocks_(num_blocks)
        , allocated_count_(0) {
        
        // Prefault to ensure huge pages are allocated
        huge_page_alloc_.prefault();
        
        // Initialize free list
        initialize_free_list();
    }
    
    [[nodiscard]] void* allocate() {
        if (!free_list_) {
            throw std::bad_alloc();
        }
        
        void* block = free_list_;
        free_list_ = reinterpret_cast<FreeNode*>(free_list_)->next;
        ++allocated_count_;
        
        return block;
    }
    
    void deallocate(void* ptr) noexcept {
        if (!ptr) return;
        
        auto* node = static_cast<FreeNode*>(ptr);
        node->next = free_list_;
        free_list_ = node;
        --allocated_count_;
    }
    
    bool using_huge_pages() const noexcept {
        return huge_page_alloc_.using_huge_pages();
    }
    
    std::size_t page_size() const noexcept {
        return huge_page_alloc_.page_size();
    }
    
private:
    struct FreeNode {
        FreeNode* next;
    };
    
    void initialize_free_list() {
        // Allocate all blocks from huge page arena
        std::byte* base = static_cast<std::byte*>(
            huge_page_alloc_.allocate(block_size_ * num_blocks_, block_size_)
        );
        
        free_list_ = nullptr;
        for (std::size_t i = 0; i < num_blocks_; ++i) {
            auto* node = reinterpret_cast<FreeNode*>(base + i * block_size_);
            node->next = free_list_;
            free_list_ = node;
        }
    }
    
    HugePageAllocator huge_page_alloc_;
    FreeNode* free_list_;
    std::size_t block_size_;
    std::size_t num_blocks_;
    std::size_t allocated_count_;
};

/**
 * THP Statistics
 */
struct HugePageStats {
    std::size_t huge_pages_allocated;
    std::size_t huge_page_size;
    std::size_t total_memory;
    bool using_thp;
    
    double huge_page_coverage() const noexcept {
        return total_memory > 0 
            ? static_cast<double>(huge_pages_allocated * huge_page_size) / total_memory
            : 0.0;
    }
};

} // namespace hft
