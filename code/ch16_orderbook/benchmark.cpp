// ─────────────────────────────────────────────────────────────────────────────
// benchmark.cpp - Chapter 16: end-to-end benchmark of the capstone.
//
// Build: clang++ -std=c++20 -O2 benchmark.cpp -o benchmark
// Run:   ./benchmark
//
// Three measurements:
//   1. book: add that MATCHES (no rest) - the crossing path.
//   2. book: add + cancel (resting path) - pool recycle (Ch. 11).
//   3. feed path: producer -> SPSC ring (Ch. 9) -> matching thread -> book,
//      the full market-data handoff, measured end-to-end.
// ─────────────────────────────────────────────────────────────────────────────
#include "../ch15_benchmark/bench.hpp"
#include "order_book.hpp"
#include "spsc_ring.hpp"
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>

// The message the feed carries: type 0 = add, 1 = cancel.
struct FeedMsg
{
    std::uint8_t  type  = 0;
    std::uint8_t  side  = 0;
    std::int64_t  id    = 0;
    std::int64_t  price = 0;
    std::int64_t  qty   = 0;
};

int main()
{
    auto book = std::make_unique<OrderBook>();

    // Seed the book so the matching path has a counterparty to trade
    // against (huge quantities, never exhausted by the benchmark).
    // NEGATIVE ids: reserved, so they can never collide with feed ids
    // (the id table is open addressing - duplicate ids corrupt it, and
    // the book asserts against them in debug builds).
    book->add(-1, 0,  900, 1LL << 40);    // giant bid @ 900
    book->add(-2, 1, 1000, 1LL << 40);    // giant ask @ 1000 (spread = 100)

    // --- Benchmark 1: matching path (orders always cross, nothing rests) ----
    std::int64_t counter = 0;
    bench("book: add (crossing, no rest)", 200, 1000, [&]
    {
        // A bid at 1400 crosses the seeded ask @ 1000; an ask at 700
        // crosses the seeded bid @ 900. Both fully fill: no allocation.
        book->add(counter, static_cast<std::uint8_t>(counter & 1),
                  counter & 1 ? 700 : 1400, 1);
        ++counter;
    });

    // --- Benchmark 2: resting path (add then cancel, pool recycles) ---------
    bench("book: add + cancel (resting)", 200, 1000, [&]
    {
        // Prices below the seeded ask (@ 1000) always rest, so the cancel
        // always finds them: the pool allocates, then recycles (Ch. 11).
        const std::int64_t id = counter;
        book->add(id, 0, 100 + (id % 500), 1);
        book->cancel(id);
        ++counter;
    });

    // --- Benchmark 3: the full feed path (Ch. 9's SPSC ring) ----------------
    constexpr std::int64_t kMessages = 1'000'000;   // add/cancel pairs
    SPSCRing<FeedMsg, 1024> ring;

    std::thread producer([&]
    {
        for (std::int64_t i = 0; i < kMessages; ++i)
        {
            FeedMsg add_msg;
            add_msg.type   = 0;                       // add
            add_msg.side   = 0;                       // bid
            add_msg.id     = i;
            add_msg.price  = 100 + (i % 500);         // resting price
            add_msg.qty    = 1;
            while (!ring.push(add_msg))
            {
                std::this_thread::yield();            // bounded: spin on full
            }

            FeedMsg cancel_msg;
            cancel_msg.type = 1;                      // cancel
            cancel_msg.id   = i;
            while (!ring.push(cancel_msg))
            {
                std::this_thread::yield();
            }
        }
    });

    // Matching thread: drain the ring, apply to the book (the hot path).
    std::int64_t applied = 0;
    bench("feed path: ring -> book (e2e)", 200, 2000, [&]
    {
        FeedMsg m;
        while (ring.pop(m))
        {
            if (m.type == 0)
            {
                book->add(m.id, m.side, m.price, m.qty);
            }
            else
            {
                book->cancel(m.id);
            }
            ++applied;
        }
    });

    producer.join();

    std::printf("\napplied %lld feed messages; %lld trades; best bid %lld / ask %lld\n",
                static_cast<long long>(applied),
                static_cast<long long>(book->trades()),
                static_cast<long long>(book->best_bid()),
                static_cast<long long>(book->best_ask()));
    std::printf("measured with the Chapter 15 harness: steady_clock, warmup,\n");
    std::printf("fixed window; machine + compiler flags belong next to the numbers\n");
    return 0;
}
