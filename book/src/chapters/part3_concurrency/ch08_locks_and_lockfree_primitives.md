# Chapter 8: Locks, Spinlocks & Lock-Free Primitives

> *"A lock is a serialization point wearing a hat. Before you add one, count
> how many nanoseconds your hot path can spend standing still."*

Chapter 7 gave us the memory model; this chapter gives us the tools that use
it. We start with **mutexes** - the simplest correct answer - and their
cost, which is why HFT systems avoid them on the hot path. Then we build
**spinlocks** (the lock that never sleeps), and finally the **lock-free
primitives**: `fetch_add`, `exchange`, and the king of them all,
**compare-exchange (CAS)**, with its faithful companion, the **ABA
problem**. These primitives are the bricks of Chapter 9's lock-free data
structures and the capstone order book.

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch08_lockfree_primitives/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch08_lockfree_primitives) in the repository.

## 8.1 Mutexes: Correct, Simple, and (Sometimes) Slow

> **Primitive - mutex.** A mutual-exclusion object. `lock()` blocks until the
> mutex is free, then claims it; `unlock()` releases it. The critical section
> between them has *mutual exclusion* and *happens-before* between the
> unlocking and the next locking thread - the same HB machinery as Chapter 7.

The modern idiom is RAII (Chapter 3): `std::lock_guard` or `std::scoped_lock`
locks in its constructor and unlocks in its destructor - correct on every
exit path, including exceptions:

```cpp
// demo/scoped_lock_use.cpp - mutex + RAII, the correct default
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
```

The cost structure - the numbers every HFT engineer carries in their head:

| Operation | Typical cost |
|---|---|
| Uncontended `lock_guard` (fast path) | ~15-25 ns (an atomic RMW + a branch) |
| Contended mutex (thread must wait) | **~1-5 µs** - the kernel's futex wakes the waiter via syscall |
| `std::atomic` CAS (no lock at all) | ~1-5 ns |

The jump from ~20 ns to microseconds is the entire reason lock-free
programming exists: **a lock that makes a syscall on contention turns a
nanosecond-scale hot path into a microsecond-scale stall.** Mutexes are the
right answer for *rare, coarse* critical sections (configuration changes,
bookkeeping); they are the wrong answer for per-message data flow.

## 8.2 Spinlocks: The Lock That Never Sleeps

A **spinlock** busy-waits on an atomic flag instead of sleeping. When the
critical section is shorter than the wake-up cost, spinning wins; the danger
is burning CPU while holding nothing productive. The classic implementation
(the one interviews ask you to write on a whiteboard):

```cpp
// demo/spinlock.cpp - a correct spinlock, worth writing from memory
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
```

The interview version of this class answers three questions: *why
`exchange` and not `test_and_set`* (exchange is the RMW that does the atomic
claim; a load-then-exchange would race), *why acquire/release* (the lock's
HB contract - a lock without memory orders is a race detector's dream), and
*what's wrong with a naive spinlock* (unbounded spinning wastes the core and
starves other threads; real spinlocks add exponential backoff and a
`futex` fallback after N spins - which is exactly what `std::mutex` does
internally).

## 8.3 The Lock-Free Primitives

> **Primitive - lock-free.** A data structure is lock-free if at least one
> thread always makes progress, regardless of scheduling and contention. No
> thread can be blocked forever by another thread's failure. (A stronger
> property, *wait-free*, bounds every thread's progress per operation.)

The primitives, from weakest to strongest:

1. **`load` / `store`** - atomic reads and writes. The base of everything.
2. **`fetch_add(k)`** - atomic `+= k`, returns the old value. Perfect for
   counters and ticket-taking; `relaxed` suffices for a unique-token
   counter (atomicity only, no ordering needed).
3. **`exchange(v)`** - atomically store `v`, return the old value. The
   spinlock's claim operation; also the "take everything" operator for
   draining queues.
4. **`compare_exchange_weak / strong(expected, desired)`** - the king. If
   the location equals `expected`, store `desired` and succeed; otherwise
   load the current value into `expected` and fail. The difference: *weak*
   may fail spuriously (on ARM, a rare lost reservation) and is meant for
   retry loops; *strong* never fails spuriously. Both are atomic, both are
   RMWs.

The diagram shows the CAS contract and its shadow:

![Compare-and-swap: the atomic conditional store, its retry-loop idiom, the ABA problem, and why lock-free beats locks on the hot path](../../assets/ch08_cas.svg)

## 8.4 The CAS Retry Loop

The universal lock-free idiom is the **retry loop**: read `expected`, build
`desired` from it, CAS; if the CAS fails (someone else changed the
location), loop. The canonical example - a lock-free counter using CAS where
`fetch_add` would do (the loop shows the *pattern*; real code uses
`fetch_add` for this case):

```cpp
// demo/cas_counter.cpp - the CAS retry loop, step by step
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
```

Three details to master (all interview bait):

1. **Why `weak` in a loop.** On weakly-ordered hardware, `weak` can fail
   without a concurrent write (a lost reservation). In a retry loop the
   spurious failure is harmless - so `weak` is *correct* and cheaper.
   `strong` belongs in loops you cannot retry.
2. **Two memory orders.** The success order (applies when the CAS succeeds)
   and the failure order (when it fails - only `relaxed` or `acquire` are
   legal there; you cannot release a store that didn't happen).
3. **The loop is the algorithm.** Every lock-free structure in Chapter 9 is
   a retry loop with a fancier `desired`.

## 8.5 The ABA Problem

The CAS retry loop hides a subtle bug that *will* be asked about:

> **Primitive - the ABA problem.** Thread T reads location as value A.
> Another thread changes A → B → A. T's CAS(A → C) then *succeeds* - but the
> location's *identity* changed while its *value* did not. If the value was
> a pointer (a list head, a queue node), T has now dereferenced or clobbered
> memory that another thread freed and reused.

The classic occurrence is a lock-free stack: pop reads `head = A`, another
thread pops A (freeing it) and pushes a new node that happens to land at
address A; the first thread's `CAS(head, A → B)` succeeds on a node that is
no longer the one it read. The fixes, in increasing sophistication:

1. **Tagged pointers.** Pack a monotonically increasing counter into the
   pointer's unused low bits (or a 64-bit word: pointer + tag). ABA becomes
   impossible because the tag never repeats while the pointer value does.
2. **Hazard pointers** (Chapter 9). Threads *announce* the nodes they are
   about to dereference; reclamation skips announced nodes. A node can never
   be freed while another thread holds a reference to it - so its address
   cannot be reused underneath a CAS.
3. **Epoch/reclamation-based reclamation** (Chapter 9's `ReclaimQueue`): free
   nodes only after every thread has passed a safe point.

For the interview, the winning answer structure is: state ABA in one
sentence (value repeats, identity doesn't), give the stack example, and name
tagged pointers + hazard pointers as the fixes - then point out that
**bounded arrays** (ring buffers, Chapter 9) sidestep ABA entirely because
indices, not pointers, are compared.

## 8.6 When Lock-Free, When Locked? The Decision

Lock-free is not "always better"; it is *better at what it is good at*.
The decision procedure the capstone and real systems use:

- **Low contention, short critical sections, real-time-ish latency**
  (per-message processing): lock-free. A contended mutex's syscall is the
  end of the world at 100 ns budgets.
- **Rare, coarse, complex operations** (reconfiguration, resizing,
  failover): mutexes. Lock-free versions of complex invariants are where
  subtle bugs go to live forever.
- **Readers >> writers with occasional updates** (market snapshots):
  seqlock (Chapter 9) - optimistic reads, no reader locking.
- **You cannot prove the lock-free version correct**: use the lock. A slow
  correct system beats a fast racy one - and the interviewers will ask you
  *why* you chose it.

## Summary

- **Mutexes** are the correct default: RAII (`scoped_lock`), HB on
  acquisition. Uncontended ~20 ns; contended ~1-5 µs (futex syscall) - the
  gap that motivates everything else.
- **Spinlocks** busy-wait on `exchange`/`store` with acquire/release; naive
  spinning wastes cores - backoff and futex fallback are the fixes.
- **Lock-free** means at least one thread always progresses; no thread is
  blocked by another's failure.
- The primitives: `load`/`store`, `fetch_add`, `exchange`, and
  **`compare_exchange_weak/strong`** - the CAS retry loop is the universal
  lock-free idiom.
- The **ABA problem**: value repeats, identity doesn't; fixes are tagged
  pointers, hazard pointers, epoch reclamation - and bounded-array designs
  that compare indices instead of pointers.
- Choose locks vs. lock-free by contention profile and provable
  correctness; never by fashion.

**Next:** Chapter 9 assembles the primitives into the data structures every
trading system is built from - the SPSC ring buffer, the MPMC queue, and the
seqlock.
