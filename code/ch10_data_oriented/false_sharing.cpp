// ─────────────────────────────────────────────────────────────────────────────
// false_sharing.cpp - Chapter 10: two threads, two variables, ONE cache
// line = cache ping-pong. The padded version runs dramatically faster.
//
// Build: clang++ -std=c++20 -O2 false_sharing.cpp -o false_sharing
// Run:   ./false_sharing
// ─────────────────────────────────────────────────────────────────────────────
#include "timer.hpp"
#include <atomic>
#include <cstdio>
#include <thread>

// The BAD layout: a and b share one 64-byte cache line.
struct BadPair
{
    std::atomic<int> a{0};
    std::atomic<int> b{0};     // 4 bytes into the same line as a
};

// The GOOD layout: alignas(64) forces each into its own line.
struct alignas(64) GoodPair
{
    std::atomic<int> a{0};
    char pad[60];              // fill the rest of line 0
    std::atomic<int> b{0};
};

template <typename Pair>
void hammer(Pair& pair, std::atomic<int>& slot)
{
    for (int i = 0; i < 20'000'000; ++i)
    {
        slot.fetch_add(1, std::memory_order_relaxed);
    }
    (void)pair;
}

int main()
{
    {
        BadPair pair;
        ScopedTimer t("FALSE SHARING (one line)");
        std::thread t1(hammer<BadPair>, std::ref(pair), std::ref(pair.a));
        std::thread t2(hammer<BadPair>, std::ref(pair), std::ref(pair.b));
        t1.join();
        t2.join();
    }
    {
        GoodPair pair;
        ScopedTimer t("PADDED (separate lines)");
        std::thread t1(hammer<GoodPair>, std::ref(pair), std::ref(pair.a));
        std::thread t2(hammer<GoodPair>, std::ref(pair), std::ref(pair.b));
        t1.join();
        t2.join();
    }
    std::printf("\nthe padded version is typically 5-20x faster: every\n");
    std::printf("unpadded write invalidated the other core's line copy\n");
    return 0;
}
