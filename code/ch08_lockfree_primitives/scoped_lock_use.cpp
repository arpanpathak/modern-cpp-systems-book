// ─────────────────────────────────────────────────────────────────────────────
// scoped_lock_use.cpp - Chapter 8: mutex + RAII, the correct default.
//
// Build: clang++ -std=c++20 -O2 scoped_lock_use.cpp -o scoped_lock_use
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

class Counter
{
public:
    void increment()
    {
        // scoped_lock: acquire in ctor, release in dtor - on EVERY path.
        std::scoped_lock lock(mutex_);
        ++value_;
    }

    int value() const
    {
        std::scoped_lock lock(mutex_);
        return value_;
    }

private:
    mutable std::mutex mutex_;   // mutable: locking in a const method is ok
    int value_ = 0;
};

int main()
{
    Counter counter;
    std::vector<std::thread> workers;
    for (int i = 0; i < 8; ++i)          // 8 threads x 100k increments
    {
        workers.emplace_back([&counter]
        {
            for (int j = 0; j < 100000; ++j)
            {
                counter.increment();
            }
        });
    }
    for (auto& t : workers) t.join();
    std::printf("value = %d (expected 800000)\n", counter.value());
    return 0;
}
