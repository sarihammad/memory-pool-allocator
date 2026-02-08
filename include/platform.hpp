#pragma once

#include <cstddef>
#include <cstdint>

// Platform detection
#if defined(_WIN32) || defined(_WIN64)
    #define HFT_PLATFORM_WINDOWS
    #include <windows.h>
#elif defined(__APPLE__) && defined(__MACH__)
    #define HFT_PLATFORM_MACOS
    #include <mach/mach.h>
    #include <sys/mman.h>
    #include <unistd.h>
#elif defined(__linux__)
    #define HFT_PLATFORM_LINUX
    #include <sys/mman.h>
    #include <unistd.h>
#endif

namespace hft {

/**
 * Cross-Platform Memory Allocation
 * 
 * Provides platform-specific optimizations:
 * - Windows: VirtualAlloc with large pages
 * - macOS: mach_vm_allocate with VM_FLAGS_SUPERPAGE
 * - Linux: mmap with MAP_HUGETLB
 */
class PlatformMemory {
public:
    /**
     * Allocate aligned memory with platform-specific optimizations
     */
    static void* allocate_aligned(std::size_t size, std::size_t alignment) {
#if defined(HFT_PLATFORM_WINDOWS)
        return _aligned_malloc(size, alignment);
#elif defined(HFT_PLATFORM_MACOS) || defined(HFT_PLATFORM_LINUX)
        void* ptr = nullptr;
        if (posix_memalign(&ptr, alignment, size) != 0) {
            return nullptr;
        }
        return ptr;
#else
        return std::aligned_alloc(alignment, size);
#endif
    }
    
    /**
     * Free aligned memory
     */
    static void free_aligned(void* ptr) {
#if defined(HFT_PLATFORM_WINDOWS)
        _aligned_free(ptr);
#else
        std::free(ptr);
#endif
    }
    
    /**
     * Allocate large pages (2MB/4MB depending on platform)
     */
    static void* allocate_large_pages(std::size_t size) {
#if defined(HFT_PLATFORM_WINDOWS)
        // Windows: Use VirtualAlloc with MEM_LARGE_PAGES
        HANDLE token;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
            TOKEN_PRIVILEGES tp;
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            
            if (LookupPrivilegeValue(nullptr, SE_LOCK_MEMORY_NAME, &tp.Privileges[0].Luid)) {
                AdjustTokenPrivileges(token, FALSE, &tp, 0, nullptr, nullptr);
            }
            CloseHandle(token);
        }
        
        SIZE_T large_page_size = GetLargePageMinimum();
        if (large_page_size == 0) {
            return nullptr;
        }
        
        SIZE_T aligned_size = (size + large_page_size - 1) & ~(large_page_size - 1);
        
        return VirtualAlloc(nullptr, aligned_size, 
                          MEM_COMMIT | MEM_RESERVE | MEM_LARGE_PAGES,
                          PAGE_READWRITE);
                          
#elif defined(HFT_PLATFORM_MACOS)
        // macOS: Use vm_allocate with superpage flags
        vm_address_t addr = 0;
        kern_return_t kr = mach_vm_allocate(
            mach_task_self(),
            &addr,
            size,
            VM_FLAGS_ANYWHERE | VM_FLAGS_SUPERPAGE_SIZE_2MB
        );
        
        return kr == KERN_SUCCESS ? reinterpret_cast<void*>(addr) : nullptr;
        
#elif defined(HFT_PLATFORM_LINUX)
        // Linux: Use mmap with MAP_HUGETLB
        void* ptr = mmap(nullptr, size,
                        PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB,
                        -1, 0);
        
        return ptr != MAP_FAILED ? ptr : nullptr;
#else
        return nullptr;
#endif
    }
    
    /**
     * Free large pages
     */
    static void free_large_pages(void* ptr, std::size_t size) {
#if defined(HFT_PLATFORM_WINDOWS)
        VirtualFree(ptr, 0, MEM_RELEASE);
#elif defined(HFT_PLATFORM_MACOS)
        mach_vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(ptr), size);
#elif defined(HFT_PLATFORM_LINUX)
        munmap(ptr, size);
#endif
        (void)size;  // Suppress unused warning for Windows
    }
    
    /**
     * Lock memory to prevent paging to disk
     */
    static bool lock_memory(void* ptr, std::size_t size) {
#if defined(HFT_PLATFORM_WINDOWS)
        return VirtualLock(ptr, size) != 0;
#elif defined(HFT_PLATFORM_MACOS) || defined(HFT_PLATFORM_LINUX)
        return mlock(ptr, size) == 0;
#else
        (void)ptr; (void)size;
        return false;
#endif
    }
    
    /**
     * Unlock memory
     */
    static void unlock_memory(void* ptr, std::size_t size) {
#if defined(HFT_PLATFORM_WINDOWS)
        VirtualUnlock(ptr, size);
#elif defined(HFT_PLATFORM_MACOS) || defined(HFT_PLATFORM_LINUX)
        munlock(ptr, size);
#endif
        (void)ptr; (void)size;
    }
    
    /**
     * Get page size
     */
    static std::size_t get_page_size() {
#if defined(HFT_PLATFORM_WINDOWS)
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        return si.dwPageSize;
#elif defined(HFT_PLATFORM_MACOS) || defined(HFT_PLATFORM_LINUX)
        return static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
#else
        return 4096;  // Default to 4KB
#endif
    }
    
    /**
     * Get large page size
     */
    static std::size_t get_large_page_size() {
#if defined(HFT_PLATFORM_WINDOWS)
        return GetLargePageMinimum();
#elif defined(HFT_PLATFORM_MACOS)
        return 2 * 1024 * 1024;  // 2MB
#elif defined(HFT_PLATFORM_LINUX)
        return 2 * 1024 * 1024;  // 2MB (can be 1GB on some systems)
#else
        return 2 * 1024 * 1024;
#endif
    }
    
    /**
     * Prefault pages to ensure they're allocated
     */
    static void prefault(void* ptr, std::size_t size) {
        auto* bytes = static_cast<volatile char*>(ptr);
        std::size_t page_size = get_page_size();
        
        for (std::size_t i = 0; i < size; i += page_size) {
            bytes[i] = 0;
        }
    }
    
    /**
     * Get number of CPU cores
     */
    static unsigned int get_cpu_count() {
#if defined(HFT_PLATFORM_WINDOWS)
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        return si.dwNumberOfProcessors;
#elif defined(HFT_PLATFORM_MACOS) || defined(HFT_PLATFORM_LINUX)
        return static_cast<unsigned int>(sysconf(_SC_NPROCESSORS_ONLN));
#else
        return 1;
#endif
    }
};

/**
 * Cross-Platform Thread Affinity
 */
class ThreadAffinity {
public:
    /**
     * Pin thread to specific CPU core
     */
    static bool set_affinity(unsigned int core) {
#if defined(HFT_PLATFORM_WINDOWS)
        DWORD_PTR mask = 1ULL << core;
        return SetThreadAffinityMask(GetCurrentThread(), mask) != 0;
        
#elif defined(HFT_PLATFORM_LINUX)
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(core, &cpuset);
        return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) == 0;
        
#elif defined(HFT_PLATFORM_MACOS)
        // macOS doesn't support thread affinity in the same way
        // Use thread affinity tags instead
        thread_affinity_policy_data_t policy = { static_cast<integer_t>(core) };
        return thread_policy_set(
            mach_thread_self(),
            THREAD_AFFINITY_POLICY,
            (thread_policy_t)&policy,
            THREAD_AFFINITY_POLICY_COUNT
        ) == KERN_SUCCESS;
#else
        (void)core;
        return false;
#endif
    }
};

/**
 * Cross-Platform High-Resolution Timer
 */
class PlatformTimer {
public:
    static std::uint64_t get_ticks() {
#if defined(HFT_PLATFORM_WINDOWS)
        LARGE_INTEGER counter;
        QueryPerformanceCounter(&counter);
        return static_cast<std::uint64_t>(counter.QuadPart);
        
#elif defined(HFT_PLATFORM_MACOS)
        return mach_absolute_time();
        
#elif defined(HFT_PLATFORM_LINUX)
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return static_cast<std::uint64_t>(ts.tv_sec) * 1000000000ULL + 
               static_cast<std::uint64_t>(ts.tv_nsec);
#else
        return 0;
#endif
    }
    
    static double ticks_to_nanoseconds(std::uint64_t ticks) {
#if defined(HFT_PLATFORM_WINDOWS)
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return (static_cast<double>(ticks) * 1000000000.0) / frequency.QuadPart;
#else
        return static_cast<double>(ticks);  // Already in nanoseconds
#endif
    }
};

/**
 * Platform-Specific Cache Line Size
 */
struct PlatformCacheInfo {
    static constexpr std::size_t CACHE_LINE_SIZE = 
#if defined(__x86_64__) || defined(_M_X64)
        64;  // x86-64: 64 bytes
#elif defined(__aarch64__) || defined(_M_ARM64)
        64;  // ARM64: typically 64 bytes
#elif defined(__powerpc64__)
        128; // PowerPC: 128 bytes
#else
        64;  // Default to 64 bytes
#endif
};

} // namespace hft
