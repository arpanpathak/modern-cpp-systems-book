// ─────────────────────────────────────────────────────────────────────────────
// cas_counter.cpp - Chapter 8: the CAS retry loop, step by step.
//
// Build: clang++ -std=c++20 -O2 cas_counter.cpp -o cas_counter
// ─────────────────────────────────────────────────────────────────────────────
#include <atomic>
#include <cstdio>

class CasCounter
{
public:
    // Increment and return the previous value - via CAS retry loop.
    int increment() noexcept
    {
        int expected = value_.load(std::memory_order_relaxed);
        int desired;
        do
        {
            desired = expected + 1;   // build the value we want to store
            // CAS: if value_ == expected, store desired and return true.
            // On failure, value_ is reloaded into `expected` automatically.
        } while (!value_.compare_exchange_weak(
                     expected, desired,
                     std::memory_order_relaxed,   // success order
                     std::memory_order_relaxed)); // failure order
        return expected;
    }

private:
    std::atomic<int> value_{0};
};

int main()
{
    CasCounter c;
    std::printf("prev=%d\n", c.increment());   // prev=0
    std::printf("prev=%d\n", c.increment());   // prev=1
    std::printf("prev=%d\n", c.increment());   // prev=2
    return 0;
}
