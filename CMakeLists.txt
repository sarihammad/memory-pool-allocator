cmake_minimum_required(VERSION 3.15)
project(MemoryPoolAllocator VERSION 1.0.0 LANGUAGES CXX)

# C++20 required
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler flags for high performance
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
        -O3
        -march=native
        -mtune=native
        -flto
    )
endif()

# Header-only library
add_library(memory_pool INTERFACE)
target_include_directories(memory_pool INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(memory_pool INTERFACE cxx_std_20)

# Examples executable
add_executable(examples src/examples.cpp)
target_link_libraries(examples PRIVATE memory_pool)
target_compile_options(examples PRIVATE -pthread)

# Test executable
add_executable(test_allocator tests/test_allocator.cpp)
target_link_libraries(test_allocator PRIVATE memory_pool)
target_compile_options(test_allocator PRIVATE -pthread)

# Benchmark executable
add_executable(benchmark benchmarks/benchmark.cpp)
target_link_libraries(benchmark PRIVATE memory_pool)
target_compile_options(benchmark PRIVATE -pthread)

# Pool vs malloc comparison (see README "Benchmarks")
add_executable(pool_vs_malloc benchmarks/pool_vs_malloc.cpp)
target_link_libraries(pool_vs_malloc PRIVATE memory_pool)

# Enable testing
enable_testing()
add_test(NAME allocator_tests COMMAND test_allocator)

# Installation
install(TARGETS memory_pool
    EXPORT MemoryPoolTargets
    INCLUDES DESTINATION include
)

install(DIRECTORY include/
    DESTINATION include
)

install(EXPORT MemoryPoolTargets
    FILE MemoryPoolTargets.cmake
    NAMESPACE hft::
    DESTINATION lib/cmake/MemoryPool
)

# Generate package config file
include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/MemoryPoolConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY AnyNewerVersion
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MemoryPoolConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/MemoryPoolConfig.cmake"
    INSTALL_DESTINATION lib/cmake/MemoryPool
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/MemoryPoolConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/MemoryPoolConfigVersion.cmake"
    DESTINATION lib/cmake/MemoryPool
)
