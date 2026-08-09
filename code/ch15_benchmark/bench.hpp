// ─────────────────────────────────────────────────────────────────────────────
// bench.hpp - Chapter 15: the benchmark harness used by the capstone.
// Calibrated iteration count, warm-up pass, steady_clock only.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <chrono>
#include <cstdint>
#include <cstdio>

// Run fn() for warmup_ms (settling caches/TLB), then count iterations in
// a fixed measure_ms window; report ns/op.
template <typename Fn>
void bench(const char* name, int warmup_ms, int measure_ms, Fn fn)
{
    // Warm-up: caches, page tables, branch predictors settle here.
    const auto t0 = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t0).count() < warmup_ms)
    {
        fn();
    }

    // Measure: count iterations in a fixed wall-clock window.
    std::int64_t iters = 0;
    const auto t1 = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t1).count() < measure_ms)
    {
        fn();
        ++iters;
    }
    const double ns_per_op = static_cast<double>(measure_ms) * 1e6 / iters;
    std::printf("%-32s %8.1f ns/op  (%lld ops)\n", name, ns_per_op,
                static_cast<long long>(iters));
}
