// ─────────────────────────────────────────────────────────────────────────────
// pub_sub_atomic.cpp - Chapter 7: the canonical release/acquire pair.
//
// Build: clang++ -std=c++20 -O2 pub_sub_atomic.cpp -o pub_sub_atomic
// Stress-check for races: clang++ -std=c++20 -O1 -fsanitize=thread ...
// ─────────────────────────────────────────────────────────────────────────────
#include <atomic>
#include <cstdio>
#include <thread>

int main()
{
    int            data = 0;        // plain (non-atomic) int: guarded by flag
    std::atomic<int> flag{0};       // the synchronization channel

    std::thread producer([&]
    {
        data = 42;                                  // 1. plain write
        flag.store(1, std::memory_order_release);   // 2. publish (release)
    });

    std::thread consumer([&]
    {
        // 3. wait until the publish is visible (acquire)
        while (flag.load(std::memory_order_acquire) == 0) { /* spin */ }
        // 4. safe to read: the release store synchronizes-with this load,
        //    so `data = 42` happened-before this read.
        std::printf("data = %d\n", data);
    });

    producer.join();
    consumer.join();
    return 0;
}
