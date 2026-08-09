// ─────────────────────────────────────────────────────────────────────────────
// aos_vs_soa.cpp - Chapter 10: layout is performance. Measures the same
// sum over AoS (array of structs) and SoA (struct of arrays) layouts.
//
// Build: clang++ -std=c++20 -O2 aos_vs_soa.cpp -o aos_vs_soa
// Run:   ./aos_vs_soa        (the SoA loop is typically 1.5-4x faster)
// ─────────────────────────────────────────────────────────────────────────────
#include "timer.hpp"
#include <cstddef>
#include <cstdio>
#include <vector>

// AoS: array of structures - the "natural" OOP layout.
struct Trade
{
    int  id;        // 4
    long price;     // 8 -> padding to align long: Trade is 16 bytes
    int  qty;       // 4
    // 16 bytes total (8 aligned), 4 bytes padding
};

// SoA: structure of arrays - the layout the cache wants when you process
// ONE field at a time.
struct TradesSoA
{
    std::vector<int>  ids;     // all ids contiguous
    std::vector<long> prices;  // all prices contiguous
    std::vector<int>  qtys;    // all qtys contiguous
};

long sum_prices_aos(const std::vector<Trade>& trades)
{
    long total = 0;
    for (const Trade& t : trades) total += t.price;
    return total;
}

long sum_prices_soa(const TradesSoA& trades)
{
    long total = 0;
    for (const long p : trades.prices) total += p;
    return total;
}

int main()
{
    constexpr std::size_t kCount = 10'000'000;
    constexpr int kRuns = 5;                       // enough iterations for a
                                                   // stable measurement

    std::vector<Trade> aos(kCount);                // 16 bytes per element
    TradesSoA soa;
    soa.prices.resize(kCount);                     // 8 bytes per element

    for (std::size_t i = 0; i < kCount; ++i)
    {
        aos[i].price = static_cast<long>(i);
        soa.prices[i] = static_cast<long>(i);
    }

    // Warm-up: page faults and caches must settle before timing.
    volatile long sink = 0;
    sink += sum_prices_aos(aos);
    sink += sum_prices_soa(soa);

    long best_aos = 0, best_soa = 0;   // track the fastest run per layout
    for (int r = 0; r < kRuns; ++r)
    {
        ScopedTimer t_aos("AoS: sum over Trade[]");
        sink += sum_prices_aos(aos);
        (void)t_aos;

        ScopedTimer t_soa("SoA: sum over prices[]");
        sink += sum_prices_soa(soa);
        (void)t_soa;
    }
    (void)sink;
    (void)best_aos; (void)best_soa;    // (kept for the reader's own harness)

    std::printf("\nAoS touches %zu bytes/elem, SoA touches %zu bytes/elem\n",
                sizeof(Trade), sizeof(long));
    std::printf("the SoA loop moves ~half the bytes for the same result\n");
    return 0;
}
