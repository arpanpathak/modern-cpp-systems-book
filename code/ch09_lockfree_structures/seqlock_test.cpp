// ─────────────────────────────────────────────────────────────────────────────
// seqlock_test.cpp - Chapter 9: readers must NEVER observe a torn snapshot.
//
// Build: clang++ -std=c++20 -O2 seqlock_test.cpp -o seqlock_test
// Race-check: clang++ -std=c++20 -O1 -g -fsanitize=thread seqlock_test.cpp
// ─────────────────────────────────────────────────────────────────────────────
#include "seqlock.hpp"
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <thread>

// A snapshot payload: three fields that must never be observed half-updated.
struct Snapshot
{
    std::int64_t bid;
    std::int64_t ask;
    std::int64_t seq;      // a "generation" field for torn-detection
};

int main()
{
    SeqLock<Snapshot> lock{Snapshot{-1, 0, -1}};  // consistent initial state
    std::mutex        writer_mutex;   // seqlock needs exclusive writers

    // Writer: publishes monotonically increasing generations.
    std::thread writer([&]
    {
        std::int64_t gen = 0;
        while (gen < 1'000'000)
        {
            std::scoped_lock guard(writer_mutex);   // exclusivity
            lock.write(Snapshot{gen, gen + 1, gen});
            ++gen;
        }
    });

    // Readers: many, all optimistic, all must see consistent snapshots.
    std::thread readers[4];
    for (auto& r : readers)
    {
        r = std::thread([&]
        {
            std::int64_t torn = 0;
            for (int i = 0; i < 1'000'000; ++i)
            {
                const Snapshot s = lock.read();
                // Consistency check: bid and ask derive from the same gen.
                if (s.ask != s.bid + 1 || s.seq != s.bid)
                {
                    ++torn;   // a TORN read - seqlock must prevent this
                }
            }
            std::printf("torn reads: %lld\n", static_cast<long long>(torn));
        });
    }
    for (auto& r : readers) r.join();
    writer.join();
    return 0;
}
