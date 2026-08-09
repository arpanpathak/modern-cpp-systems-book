// ─────────────────────────────────────────────────────────────────────────────
// spsc_ring_test.cpp - Chapter 9: stress-test the SPSC ring buffer.
//
// Build: clang++ -std=c++20 -O2 spsc_ring_test.cpp -o spsc_ring_test
// Race-check: clang++ -std=c++20 -O1 -g -fsanitize=thread spsc_ring_test.cpp
//   (the release/acquire pair must produce ZERO TSan reports)
// ─────────────────────────────────────────────────────────────────────────────
#include "spsc_ring.hpp"
#include <cstdio>
#include <cstdint>
#include <thread>

int main()
{
    constexpr std::size_t kCapacity = 1024;   // power of two (requirement)
    constexpr std::int64_t kMessages = 1'000'000;

    SPSCRing<std::int64_t, kCapacity> ring;

    std::thread producer([&]
    {
        for (std::int64_t i = 1; i <= kMessages; ++i)
        {
            // Bounded queue + fast producer: spin briefly on full.
            while (!ring.push(i))
            {
                // backoff: yield so the consumer gets a chance to drain
                std::this_thread::yield();
            }
        }
    });

    std::thread consumer([&]
    {
        std::int64_t received = 0;
        std::int64_t last     = 0;
        std::int64_t value    = 0;
        while (received < kMessages)
        {
            if (ring.pop(value))
            {
                // The queue is FIFO and lossless: values must arrive in
                // order, with no gaps.
                if (value != last + 1)
                {
                    std::printf("ORDERING VIOLATION: got %lld after %lld\n",
                                static_cast<long long>(value),
                                static_cast<long long>(last));
                    return;
                }
                last = value;
                ++received;
            }
        }
        std::printf("received %lld messages in order\n",
                    static_cast<long long>(received));
    });

    producer.join();
    consumer.join();
    return 0;
}
