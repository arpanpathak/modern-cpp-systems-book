// ─────────────────────────────────────────────────────────────────────────────
// pmr_arena.cpp - Chapter 11: std::pmr gives standard containers custom
// memory - the arena (bump allocation) for request-scoped data.
//
// Build: clang++ -std=c++20 pmr_arena.cpp -o pmr_arena
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <memory_resource>   // std::pmr
#include <vector>

int main()
{
    // A monotonic (bump) buffer: allocation = pointer bump. Frees are
    // no-ops; everything is released when the buffer dies. Perfect for
    // request-scoped data.
    char buffer[4096];
    std::pmr::monotonic_buffer_resource arena(buffer, sizeof buffer);

    // This vector allocates from the ARENA, not the global heap.
    std::pmr::vector<int> prices(&arena);
    for (int i = 0; i < 100; ++i)
    {
        prices.push_back(i);        // bump-allocated, no malloc
    }

    long long sum = 0;
    for (int v : prices)
    {
        sum += v;
    }
    std::printf("sum of prices = %lld\n", static_cast<long long>(sum));
    return 0;
}
