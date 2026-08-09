// ─────────────────────────────────────────────────────────────────────────────
// ranges_pipeline.cpp - Chapter 5: lazy view pipeline, zero copies.
//
// Build: clang++ -std=c++20 ranges_pipeline.cpp -o ranges_pipeline
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <ranges>
#include <vector>

int main()
{
    const std::vector<double> prices = {100.5, 99.0, 101.25, 98.75, 102.0};

    // Pipeline: keep prices >= 100, scale by 100, take the first 3.
    // Nothing is materialised; each element flows through on demand.
    auto best = prices
              | std::views::filter([](double p) { return p >= 100.0; })
              | std::views::transform([](double p) { return p * 100.0; })
              | std::views::take(3);

    for (const double cents : best)
    {
        std::printf("%.0f cents\n", cents);
    }
    return 0;
}
