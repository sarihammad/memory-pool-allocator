// Independent harness for sarihammad/memory-pool-allocator vs system malloc/free.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "memory_pool.hpp"

using clk = std::chrono::steady_clock;
static volatile std::uintptr_t g_sink;

template <typename F>
double median_ns_per_op(int runs, std::size_t ops, F f) {
  std::vector<double> v;
  for (int r = 0; r < runs; ++r) {
    auto t0 = clk::now();
    f();
    v.push_back(std::chrono::duration<double, std::nano>(clk::now() - t0).count() / ops);
  }
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

int main() {
  constexpr int R = 7;
  constexpr std::size_t SZ = 200;  // + header -> 256B size class
  auto& pool = hft::get_thread_pool();

  // A) alloc/free pairs
  constexpr std::size_t N = 20'000'000;
  double a_pool = median_ns_per_op(R, N, [&] {
    for (std::size_t i = 0; i < N; ++i) { void* p = pool.allocate(SZ); g_sink = (std::uintptr_t)p; pool.deallocate(p, SZ); }
  });
  double a_mal = median_ns_per_op(R, N, [&] {
    for (std::size_t i = 0; i < N; ++i) { void* p = std::malloc(SZ); g_sink = (std::uintptr_t)p; std::free(p); }
  });
  std::printf("alloc+free pair     pool=%.2f ns  malloc=%.2f ns  speedup=%.1fx\n", a_pool, a_mal, a_mal / a_pool);

  // B) burst of 400 allocs then 400 frees (fits in 512-block class)
  constexpr std::size_t B = 400, ROUNDS = 50'000;
  std::vector<void*> ptrs(B);
  double b_pool = median_ns_per_op(R, B * ROUNDS * 2, [&] {
    for (std::size_t r = 0; r < ROUNDS; ++r) {
      for (std::size_t i = 0; i < B; ++i) ptrs[i] = pool.allocate(SZ);
      for (std::size_t i = 0; i < B; ++i) pool.deallocate(ptrs[i], SZ);
    }
  });
  double b_mal = median_ns_per_op(R, B * ROUNDS * 2, [&] {
    for (std::size_t r = 0; r < ROUNDS; ++r) {
      for (std::size_t i = 0; i < B; ++i) ptrs[i] = std::malloc(SZ);
      for (std::size_t i = 0; i < B; ++i) std::free(ptrs[i]);
    }
  });
  std::printf("burst 400 (per op)  pool=%.2f ns  malloc=%.2f ns  speedup=%.1fx\n", b_pool, b_mal, b_mal / b_pool);

  // C) Linear arena: 64B bump allocations, reset every 8K allocations
  hft::LinearAllocator arena(1 << 20);
  constexpr std::size_t L = 8192, LR = 2'000;
  double c_lin = median_ns_per_op(R, L * LR, [&] {
    for (std::size_t r = 0; r < LR; ++r) {
      for (std::size_t i = 0; i < L; ++i) g_sink = (std::uintptr_t)arena.allocate(64, 8);
      arena.reset();
    }
  });
  std::vector<void*> lp(L);
  double c_mal = median_ns_per_op(R, L * LR, [&] {
    for (std::size_t r = 0; r < LR; ++r) {
      for (std::size_t i = 0; i < L; ++i) lp[i] = std::malloc(64);
      for (std::size_t i = 0; i < L; ++i) std::free(lp[i]);
    }
  });
  std::printf("arena 64B (per alloc) arena=%.2f ns  malloc+free=%.2f ns  speedup=%.1fx\n", c_lin, c_mal, c_mal / c_lin);
}
