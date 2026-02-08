#pragma once

#include "memory_pool.hpp"
#include <concepts>
#include <limits>
#include <memory>
#include <type_traits>

namespace hft {

/**
 * STL-Compatible Custom Allocator
 * 
 * Implements the C++20 Allocator requirements for use with STL containers.
 * Routes all allocations through the thread-local memory pool.
 * 
 * Usage:
 *   std::vector<int, FastPoolAllocator<int>> vec;
 *   std::list<MyStruct, FastPoolAllocator<MyStruct>> list;
 * 
 * This ensures containers never hit the global heap, eliminating lock contention
 * and providing deterministic performance in HFT systems.
 */
template <typename T>
class FastPoolAllocator {
public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using propagate_on_container_move_assignment = std::true_type;
    using is_always_equal = std::true_type;
    
    // Default constructor
    constexpr FastPoolAllocator() noexcept = default;
    
    // Copy constructor (different type)
    template <typename U>
    constexpr FastPoolAllocator(const FastPoolAllocator<U>&) noexcept {}
    
    // Destructor
    ~FastPoolAllocator() = default;
    
    /**
     * Allocate n objects of type T
     * 
     * This is marked [[nodiscard]] to ensure the caller handles the returned pointer.
     * Uses the thread-local pool for lock-free allocation.
     */
    [[nodiscard]] T* allocate(std::size_t n) {
        // Check for overflow
        if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        
        std::size_t bytes = n * sizeof(T);
        
        // Route to thread-local pool
        void* ptr = get_thread_pool().allocate(bytes);
        
        if (!ptr) {
            throw std::bad_alloc();
        }
        
        return static_cast<T*>(ptr);
    }
    
    /**
     * Deallocate memory previously allocated by this allocator
     * 
     * Marked noexcept because deallocation must not throw.
     * Returns memory to the thread-local pool's free list in O(1) time.
     */
    void deallocate(T* ptr, std::size_t n) noexcept {
        if (!ptr) return;
        
        std::size_t bytes = n * sizeof(T);
        get_thread_pool().deallocate(ptr, bytes);
    }
    
    /**
     * C++20 allocator equality comparison
     * 
     * For thread-local pools, allocators are always equal because
     * all instances share the same thread_local pool.
     */
    constexpr bool operator==(const FastPoolAllocator&) const noexcept {
        return true;
    }
    
    constexpr bool operator!=(const FastPoolAllocator&) const noexcept {
        return false;
    }
};

/**
 * Stateful Allocator - Tied to a Specific Memory Arena
 * 
 * This version allows you to have multiple independent memory arenas
 * within a single thread. Useful for isolating different subsystems.
 * 
 * Usage:
 *   LinearAllocator arena(1024 * 1024);
 *   ArenaAllocator<int> alloc(arena);
 *   std::vector<int, ArenaAllocator<int>> vec(alloc);
 */
template <typename T>
class ArenaAllocator {
public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using propagate_on_container_copy_assignment = std::false_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;
    
    // Construct with reference to arena
    explicit ArenaAllocator(LinearAllocator& arena) noexcept
        : arena_(&arena) {}
    
    // Copy constructor (same type)
    ArenaAllocator(const ArenaAllocator&) noexcept = default;
    
    // Copy constructor (different type)
    template <typename U>
    ArenaAllocator(const ArenaAllocator<U>& other) noexcept
        : arena_(other.arena_) {}
    
    /**
     * Allocate from the linear arena
     * Extremely fast: just a pointer bump
     */
    [[nodiscard]] T* allocate(std::size_t n) {
        if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        
        std::size_t bytes = n * sizeof(T);
        std::size_t alignment = alignof(T);
        
        void* ptr = arena_->allocate(bytes, alignment);
        
        if (!ptr) {
            throw std::bad_alloc();
        }
        
        return static_cast<T*>(ptr);
    }
    
    /**
     * Deallocate (no-op for linear allocator)
     * 
     * Linear allocators don't support individual deallocation.
     * Memory is freed when the entire arena is reset.
     */
    void deallocate(T* ptr, std::size_t n) noexcept {
        // No-op: linear allocator frees everything at once
        (void)ptr;
        (void)n;
    }
    
    /**
     * Allocators are equal if they point to the same arena
     */
    bool operator==(const ArenaAllocator& other) const noexcept {
        return arena_ == other.arena_;
    }
    
    bool operator!=(const ArenaAllocator& other) const noexcept {
        return arena_ != other.arena_;
    }
    
    // Expose arena for rebind and friend access
    template <typename U> friend class ArenaAllocator;
    
private:
    LinearAllocator* arena_;
};

/**
 * Placement New Helper
 * 
 * Demonstrates how to construct C++ objects directly into pre-allocated memory.
 * This is the foundation of custom allocators.
 */
template <typename T, typename... Args>
T* construct_at(void* ptr, Args&&... args) {
    return ::new (ptr) T(std::forward<Args>(args)...);
}

/**
 * Placement Delete Helper
 * 
 * Calls destructor without deallocating memory.
 */
template <typename T>
void destroy_at(T* ptr) noexcept {
    if constexpr (!std::is_trivially_destructible_v<T>) {
        ptr->~T();
    }
}

/**
 * RAII Memory Pool Guard
 * 
 * Ensures a linear allocator is reset when scope exits.
 * Useful for scoped temporary allocations.
 */
class ScopedArena {
public:
    explicit ScopedArena(LinearAllocator& arena) noexcept
        : arena_(arena)
        , checkpoint_(arena.bytes_allocated()) {}
    
    ~ScopedArena() {
        // Could implement partial reset to checkpoint if needed
        // For now, full reset
        arena_.reset();
    }
    
    ScopedArena(const ScopedArena&) = delete;
    ScopedArena& operator=(const ScopedArena&) = delete;
    
private:
    LinearAllocator& arena_;
    std::size_t checkpoint_;
};

/**
 * Helper function to create a vector with pool allocator
 */
template <typename T>
auto make_fast_vector() {
    return std::vector<T, FastPoolAllocator<T>>{};
}

/**
 * Helper function to create a vector with arena allocator
 */
template <typename T>
auto make_arena_vector(LinearAllocator& arena) {
    return std::vector<T, ArenaAllocator<T>>{ArenaAllocator<T>(arena)};
}

} // namespace hft
