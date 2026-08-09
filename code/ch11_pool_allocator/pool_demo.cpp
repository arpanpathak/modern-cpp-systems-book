// ─────────────────────────────────────────────────────────────────────────────
// pool_demo.cpp - Chapter 11: the pool allocator in action.
//
// Build: clang++ -std=c++20 -O2 pool_demo.cpp -o pool_demo
// Run:   ./pool_demo
//
// Compare: a "trade" alloc/dealloc via the pool is an index push/pop;
// via malloc it is heap metadata + (often) a lock. The pool wins on
// latency, predictability, and locality - and never fragments.
// ─────────────────────────────────────────────────────────────────────────────
#include "pool.hpp"
#include "pool_handle.hpp"
#include <cstdint>
#include <cstdio>

struct Trade
{
    std::int64_t id;
    std::int64_t price;   // 16 bytes: 2 slots per 64-byte line
    std::int64_t qty;
};

int main()
{
    ObjectPool<Trade> pool(1024);         // 1024 slots, one allocation

    // Acquire a slot with RAII; the handle returns it on scope exit.
    {
        PoolHandle<Trade> t(pool, Trade{42, 124575, 100});
        std::printf("trade id=%lld price=%lld qty=%lld\n",
                    static_cast<long long>(t->id),
                    static_cast<long long>(t->price),
                    static_cast<long long>(t->qty));
        // t goes out of scope here: slot returned to the pool.
    }

    // The pool is reusable: acquire again - the SAME slot address.
    PoolHandle<Trade> t2(pool, Trade{43, 124576, 50});
    std::printf("reused slot: id=%lld\n", static_cast<long long>(t2->id));

    // Hot-path invariant: allocate() never touches the system allocator
    // after construction. This is why the capstone (Ch. 16) uses pools
    // for every per-order object.
    std::printf("pool capacity (free slots) = %zu\n", pool.capacity());
    return 0;
}
