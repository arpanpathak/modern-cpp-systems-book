// ─────────────────────────────────────────────────────────────────────────────
// spinlock.cpp - Chapter 8: a correct spinlock, worth writing from memory.
//
// Build: clang++ -std=c++20 -O2 spinlock.cpp -o spinlock
// Stress-check: clang++ -std=c++20 -O1 -fsanitize=thread spinlock.cpp
// ─────────────────────────────────────────────────────────────────────────────
#include <atomic>
#include <thread>

class SpinLock
{
public:
    void lock() noexcept
    {
        // acquire semantics: once we see the lock free (0), everything we
        // do after must be ordered after this point - and the previous
        // owner's critical section becomes visible to us.
        while (flag_.exchange(1, std::memory_order_acquire) == 1)
        {
            // exchange returns the OLD value. 1 = someone holds it: spin.
            // A pause hint (x86 _mm_pause) reduces power and memory traffic
            // while spinning - omit the intrinsic for portability here.
        }
    }

    void unlock() noexcept
    {
        // release semantics: everything before this store is published to
        // the next thread that acquires the lock.
        flag_.store(0, std::memory_order_release);
    }

private:
    std::atomic<int> flag_{0};   // 0 = free, 1 = held
};

int main()
{
    SpinLock lock;
    int shared = 0;

    std::thread t1([&]
    {
        for (int i = 0; i < 100000; ++i)
        {
            lock.lock();
            ++shared;
            lock.unlock();
        }
    });
    std::thread t2([&]
    {
        for (int i = 0; i < 100000; ++i)
        {
            lock.lock();
            ++shared;
            lock.unlock();
        }
    });
    t1.join();
    t2.join();
    // shared == 200000, guaranteed: mutual exclusion + HB edges.
    return shared == 200000 ? 0 : 1;
}
