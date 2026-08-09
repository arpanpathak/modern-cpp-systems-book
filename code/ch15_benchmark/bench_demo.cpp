// ─────────────────────────────────────────────────────────────────────────────
// bench_demo.cpp - Chapter 15: the benchmark harness in action.
//
// Build: clang++ -std=c++20 -O2 bench_demo.cpp -o bench_demo
// Run:   ./bench_demo
// ─────────────────────────────────────────────────────────────────────────────
#include "bench.hpp"
#include <cstdint>

int main()
{
    // A trivial workload to demonstrate the harness API: increment a
    // volatile counter (so the optimizer cannot delete the loop).
    volatile std::int64_t counter = 0;

    bench("empty increment loop", 200, 1000, [&]
    {
        counter += 1;
    });

    std::printf("(the ~1 ns/op figure is the loop overhead floor)\n");
    return 0;
}
