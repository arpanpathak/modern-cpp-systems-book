# Chapter 7: The C++ Memory Model — Races, Atomics & Memory Ordering

> *"A data race is not 'a bug that might happen'. It is a program that does
> not exist. The memory model is the contract that makes multithreaded
> programs real."*

Chapters 1-6 built memory safety for a single thread. This chapter and the
next two extend it to many threads, and this is where the interview stakes
get highest: every serious systems interview - NVIDIA, trading, databases -
contains at least one question that is secretly about the **C++ memory
model**. Why can a compiler reorder your code? Why is `std::atomic<int>`
slow on ARM but nearly free on x86? What does `acquire/release` actually
*mean*? What makes a lock-free queue correct? All of it reduces to the
concepts in this chapter: **happens-before**, **synchronizes-with**, the
**three memory orders**, and the **atomic operations** that carry them.

## 7.1 The Problem: Threads Share Memory, But Not Time

Two threads on two cores may read and write the same memory, but the
hardware has no global clock. The compiler reorders instructions; the CPU
executes them out of order; the cache hierarchy (Chapter 10) keeps per-core
copies that sync at their own pace. If two threads access the *same
non-atomic object* and at least one access is a write, and there is no
synchronization between them, the C++ standard declares the program to have
**undefined behavior** - the same UB bucket as an out-of-bounds read
(Chapter 1).

> **Primitive - data race.** Two conflicting accesses (at least one write)
> to the same memory location, by different threads, with no synchronization
> between them. A data race is undefined behavior - *not* "the result is
> nondeterministic". A racy program's compiler is licensed to assume the
> race never happens.

The diagram is the whole chapter in one picture: thread A publishes, thread
B consumes, and the *only* thing connecting them is an atomic operation
that creates a **happens-before** edge:

![Happens-before: a release store in thread A synchronizes-with an acquire load in thread B, making the prior writes visible - and without it, the accesses are a data race and UB](../../assets/ch07_happens_before.svg)

## 7.2 Happens-Before and Synchronizes-With

> **Primitive - happens-before (HB).** A partial order over operations. If
> operation X happens-before operation Y, then any effect of X (on the same
> or other memory locations) is visible to Y. Built from: sequenced-before
> within a thread, synchronizes-with across threads, and transitivity.

> **Primitive - synchronizes-with (SW).** An atomic store with *release*
> semantics to location M synchronizes-with an atomic load with *acquire*
> semantics from M that reads the stored value. Everything that happened
> *before* the release store is then guaranteed visible after the acquire
> load.

The producer/consumer pair in the diagram is the *canonical* use:

```cpp
// demo/pub_sub_atomic.cpp - the canonical release/acquire pair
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
```

The key insight - and the interview answer - is the *direction* of the
ordering: **release orders everything before it; acquire orders everything
after it.** A release store does not stop *other* stores from being
reordered before it; an acquire load does not stop *other* loads from being
reordered after it. What the pair guarantees is the *one-way* visibility
edge between them. This is why release/acquire is the workhorse of every
lock-free structure in Chapter 9: it is exactly the "publish data, then
signal" pattern, and it costs almost nothing on x86 (where the hardware is
already strongly ordered) and one barrier on ARM.

## 7.3 The Three Memory Orders (and the Fourth, Default)

Every atomic operation takes a `std::memory_order` argument. There are six
named values, but they reduce to three semantic classes - and knowing this
reduction is the difference between reciting and understanding:

| Order | What it guarantees | x86 cost | ARM cost |
|---|---|---|---|
| `memory_order_relaxed` | atomicity only; **no ordering at all** | ~0 | ~0 |
| `memory_order_acquire` (loads) / `release` (stores) / `acq_rel` (RMW) | one-way HB edge; the publish/consume pair | ~0 (compiler-only) | one `dmb ishld`/`dmb ish` |
| `memory_order_seq_cst` (**default**) | acquire+release *plus* a single total order across all seq_cst operations | ~0 on loads/stores; `mfence`/`lock` on RMW | two barriers; strongest |

The **default is `seq_cst`** - and that is a trap as well as a convenience.
It is the easiest to reason about (a single global order) and the most
expensive on weakly-ordered machines. The HFT discipline: **use relaxed
where you can prove it suffices (counters, sequence numbers), acquire/release
where you need the publish/consume edge (the 90% case), and seq_cst only
where you need a total order - then prove you do.**

One more operation class deserves its name in the interview:
**read-modify-write (RMW)** operations - `fetch_add`, `compare_exchange_*`,
`exchange` - are atomic *and* ordered, and they are the only way to perform
"check and update" without a race. They are the primitive of Chapter 8.

## 7.4 Atomics Are Not `volatile`

The single most common misconception in C++ concurrency: `volatile` is not
atomic. `volatile` tells the compiler "don't cache this in a register, read
it fresh each time" - it does *nothing* about multi-core atomicity,
ordering, or RMW. `std::atomic<T>` is a different species entirely:

- **Atomicity**: loads/stores/RMW are indivisible; no torn reads.
- **Ordering**: the memory-order parameter participates in the memory model.
- **Optimization freedom**: the compiler may *not* reorder or elide atomic
  operations the way it may for `volatile` (whose accesses are not
  observable-behavior-protected in the same way).

The rule that ends the debate: **`volatile` is for memory-mapped hardware
registers; `std::atomic` is for threads.** Using `volatile` for
synchronization is the classic "it worked on my laptop" bug.

## 7.5 What Atomics Cost (and Why It Differs by Machine)

The performance story, which interviews love to probe:

- On **x86-64**, the hardware's TSO (Total Store Order) model is *already*
  sequentially consistent for loads and stores - so plain atomic loads and
  stores with any order (including seq_cst) compile to ordinary `mov`
  instructions. Only **RMW operations** need a `lock`-prefixed instruction
  (a full cache-line lock) or `mfence`.
- On **ARM/aarch64**, memory is weakly ordered: the CPU and caches may
  reorder freely, so acquire/release compile to explicit `dmb`/`ldar`/`stlr`
  barrier instructions, and seq_cst costs more still.
- The **shared cache line** is the real tax. Every atomic op on a line
  another core also touches forces cache-coherence traffic (Chapter 10's
  false-sharing discussion). A contended `std::atomic<int>` in a hot loop is
  a serialization point even when the instruction itself is cheap.

The practical consequence for the rest of the book: **atomics are not free,
but they are far cheaper than locks** (a mutex is an atomic RMW *plus* a
futex syscall when contended). The queue designs of Chapter 9 exploit
exactly this: a handful of carefully-placed atomics replace a lock on every
operation.

## 7.6 `std::atomic_ref` and the Object it Refers To

C++20 added `std::atomic_ref<T>`: atomic operations on a *non-atomic*
object, without copying it. Two uses matter for systems code:

1. **Sharing a hot object with a specific thread** - one thread owns the
   object, another occasionally reads it atomically, without the object
   itself being an atomic type (e.g. an `int64_t` timestamp written
   non-atomically by the owner and read atomically by observers).
2. **`std::atomic<std::shared_ptr<T>>`** (C++20): atomic load/store of a
   `shared_ptr` - the long-awaited fix for the "shared_ptr is not
   thread-safe" question. The control block's refcounts are already atomic,
   but the *pointer* itself was not; the specialization makes the whole
   object safely shareable.

The lifetime rule for both: the referred-to object must outlive every atomic
reference to it, exactly like a view (Chapter 5) - and the object must not
be concurrently modified *non-atomically* while atomic accesses happen.

## 7.7 The Discipline: What the Memory Model Buys You

The memory model is not an abstraction you memorize; it is a contract you
design to. The discipline that Chapters 8-9 and the capstone follow:

1. **Every shared mutable location is either atomic or guarded by a
   happens-before edge.** Plain non-atomic shared data is legal *only* when
   the writer's release and the reader's acquire provably order it.
2. **State your memory orders.** `flag.store(1, std::memory_order_release)`
   with a comment saying which data it publishes. A bare `.store(1)` is
   seq_cst by default - the most expensive promise, and usually not the one
   you meant.
3. **Proof > hope.** A lock-free structure is correct if you can name the
   synchronizes-with edge for *every* shared location. If you cannot name
   it, the structure is racy - regardless of how many times it passed the
   tests. TSan (Thread Sanitizer, `-fsanitize=thread`) is the tool that
   catches what tests miss.
4. **Never use `volatile` for synchronization.** Atom only.

## Summary

- A **data race** is undefined behavior: two conflicting accesses with no
  synchronization. Racy programs do not exist from the compiler's point of
  view.
- **Happens-before** is the ordering relation; **synchronizes-with** is the
  atomic edge (release store → acquire load reading it) that creates it
  across threads.
- **Three orders**: `relaxed` (atomicity only), `acquire`/`release`
  (one-way HB edge - the workhorse), `seq_cst` (total order, the default,
  the most expensive).
- **`std::atomic<T>`** is for threads; **`volatile`** is for hardware
  registers. Never conflate them.
- Atomics are cheap on x86 (hardware is already ordered) but RMW ops and
  contended lines still serialize; on ARM the barriers are explicit.
- `std::atomic_ref` and `std::atomic<std::shared_ptr<T>>` extend atomics to
  non-atomic objects and shared pointers.
- The discipline: every shared location is atomic or HB-guarded; name your
  memory orders; prove the edges.

**Next:** Chapter 8 applies the model - mutexes and their cost, spinlocks,
and the lock-free primitives (CAS, fetch_add) that the rest of the book
builds on.
