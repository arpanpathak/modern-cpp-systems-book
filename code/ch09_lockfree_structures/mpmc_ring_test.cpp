// ─────────────────────────────────────────────────────────────────────────────
// mpmc_ring_test.cpp - Chapter 9: stress-test the multi-producer ring.
//
// Build: clang++ -std=c++20 -O2 mpmc_ring_test.cpp -o mpmc_ring_test
// Race-check: clang++ -std=c++20 -O1 -g -fsanitize=thread mpmc_ring_test.cpp
// ─────────────────────────────────────────────────────────────────────────────
#include "mpmc_ring.hpp"
#include <cstdio>
#include <cstdint>
#include <thread>
#include <vector>

int main()
{
    constexpr std::size_t kCapacity = 1024;    // power of two
    constexpr int         kProducers = 4;
    constexpr std::int64_t kPerProducer = 250'000;   // total = 1,000,000

    MPSCRing<std::int64_t, kCapacity> ring;

    std::vector<std::thread> producers;
    for (int p = 0; p < kProducers; ++p)
    {
        producers.emplace_back([&, p]
        {
            // Each producer writes values tagged with its own id: the
            // consumer uses (id * kPerProducer + j) to verify completeness.
            for (std::int64_t j = 0; j < kPerProducer; ++j)
            {
                const std::int64_t tagged = p * kPerProducer + j;
                while (!ring.push(tagged))
                {
                    std::this_thread::yield();
                }
            }
        });
    }

    std::thread consumer([&]
    {
        std::int64_t received = 0;
        std::int64_t value    = 0;
        std::vector<bool> seen(static_cast<std::size_t>(
                                   kProducers * kPerProducer), false);
        while (received < kProducers * kPerProducer)
        {
            if (ring.pop(value))
            {
                if (value < 0 ||
                    value >= kProducers * kPerProducer ||
                    seen[static_cast<std::size_t>(value)])
                {
                    std::printf("DUPLICATE OR OOB: %lld\n",
                                static_cast<long long>(value));
                    return;
                }
                seen[static_cast<std::size_t>(value)] = true;
                ++received;
            }
        }
        std::printf("received %lld unique messages\n",
                    static_cast<long long>(received));
    });

    for (auto& t : producers) t.join();
    consumer.join();
    return 0;
}
