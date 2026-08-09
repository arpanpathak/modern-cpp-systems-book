# Chapter 9: Lock-Free Data Structures — SPSC, MPMC & Seqlocks

> *"The SPSC queue is the ring buffer that taught a generation of engineers
> that 'correct without locks' is possible - if you respect the memory
> model's one rule: each index, one writer."*

This is the chapter that every HFT interview is secretly about. The
**SPSC (single-producer, single-consumer) ring buffer** is the backbone of
market-data pipelines, the **seqlock** is how trading systems publish
snapshots and clocks without blocking readers, and the **MPMC queue** is
what happens when you need many-to-many. All three are built from Chapter
7's memory model and Chapter 8's primitives, and all three demonstrate the
book's deepest engineering lesson: **the design of a concurrent structure is
the design of its happens-before edges.**

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch09_lockfree_structures/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch09_lockfree_structures) in the repository.

## 9.1 The SPSC Ring Buffer: Zero Locks, One Writer Per Index

The insight that makes SPSC correct without locks is almost absurdly simple:
**every shared location is written by exactly one thread.** The producer
writes `write_ptr_`; the consumer writes `read_ptr_`; neither thread ever
writes the other's index, so there is no write-write race on the indices.
The slot data is written by the producer *before* publishing the new
`write_ptr_` and read by the consumer *after* observing it - a release/
acquire pair from Chapter 7.

![The SPSC ring buffer: a fixed preallocated ring, a producer advancing write_ptr with a release store, a consumer advancing read_ptr, and the happens-before edge that makes the slot data safe to read](../../assets/ch09_spsc_ring.svg)

The bounded design also *sidesteps the ABA problem* (Chapter 8): we compare
**indices**, not pointers, and the ring's capacity makes wrap-around
monotonic - there is no allocation, no reuse, no ABA to begin with.

The implementation is short enough to hold in your head - and it *must* be,
because it is the capstone's market-data channel (Chapter 16):

```cpp
// demo/spsc_ring.hpp - the SPSC ring buffer, complete
#pragma once
#include <atomic>
#include <cstddef>
#include <utility>

// SPSCRing<T, N>: fixed-capacity ring buffer.
// Contract: exactly ONE producer thread calls push(), exactly ONE consumer
// thread calls pop(). Violating that contract is a data race by definition.
template <typename T, std::size_t Capacity>
class SPSCRing
{
    // Capacity must be a power of two so the modulo can be a mask.
    static_assert((Capacity & (Capacity - 1)) == 0,
                  "Capacity must be a power of two");

public:
    // --- Producer side ------------------------------------------------------
    bool push(T value) noexcept
    {
        // Reserve the write slot by reading the (relaxed) write pointer.
        const std::size_t wr = write_.load(std::memory_order_relaxed);
        // The ring is full if the consumer hasn't consumed the slot one
        // full lap behind us. read_ is read relaxed: stale is fine, the
        // worst case is a spurious "full" - never an overwrite.
        const std::size_t rd = read_.load(std::memory_order_relaxed);
        if (wr - rd >= Capacity)
        {
            return false;                 // full: caller decides policy
        }

        // 1. Write the DATA first, into our private slot. No one else can
        //    touch slot[wr % Capacity] until we publish the index below.
        slots_[wr & kMask] = std::move(value);

        // 2. PUBLISH: release-store the new write pointer. Everything we
        //    wrote to the slot happens-before any consumer that observes
        //    this store (Ch. 7's synchronizes-with edge).
        write_.store(wr + 1, std::memory_order_release);
        return true;
    }

    // --- Consumer side ------------------------------------------------------
    bool pop(T& out) noexcept
    {
        // Acquire-load the write pointer: any slot data published before
        // this value becomes visible to us NOW.
        const std::size_t wr = write_.load(std::memory_order_acquire);
        const std::size_t rd = read_.load(std::memory_order_relaxed);
        if (rd == wr)
        {
            return false;                 // empty
        }

        // Read the slot. Safe: the producer's release store synchronizes
        // with the acquire load above.
        out = std::move(slots_[rd & kMask]);

        // Advance OUR pointer (relaxed: we are the only writer of read_).
        read_.store(rd + 1, std::memory_order_relaxed);
        return true;
    }

    // Wait-free-ish fast paths for benchmarks: non-blocking checks.
    bool empty() const noexcept
    {
        return read_.load(std::memory_order_relaxed) ==
               write_.load(std::memory_order_relaxed);
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;  // power-of-two mask

    // PADDING: read_ and write_ must not share a cache line (Ch. 10's
    // false sharing). A char[64] pad between them and around the struct.
    alignas(64) std::atomic<std::size_t> read_{0};
    char      pad1_[64 - sizeof(std::atomic<std::size_t>)];
    alignas(64) std::atomic<std::size_t> write_{0};
    char      pad2_[64 - sizeof(std::atomic<std::size_t>)];

    alignas(64) T slots_[Capacity];
};
```

Every line earns its comment. Note in particular:

- **The order of operations is the algorithm.** Write data, *then* publish
  index (producer); read index, *then* read data (consumer). Swap either
  order and the structure becomes racy.
- **Relaxed where possible, ordered where it matters.** Both indices are
  relaxed for their owners' private updates; the *cross-thread* visibility
  is carried by exactly one release store and one acquire load.
- **`alignas(64)` padding** anticipates Chapter 10: the two hot indices on
  one cache line would serialize the entire queue through cache-coherence
  traffic.

> **A note on TSan and the relaxed-index pattern.** If you run the code
> companion under ThreadSanitizer on some platforms, TSan reports a data
> race on the *slot* - and the report is a **false positive**. The design
> above is the canonical Vyukov SPSC used in production systems, and it is
> correct: the consumer's acquire load of `write_` reads a value from the
> producer's release sequence, which orders the slot write before the slot
> read (Chapter 7's transitivity). TSan's happens-before tracking does not
> always follow *release sequences* through relaxed reads, so it can fail
> to see the edge. Two honest engineering responses: (1) prove the
> ordering on paper (above) and ship the fast version, or (2) use
> sequentially-consistent ordering on the indices - still correct, slightly
> slower on weakly-ordered hardware, and TSan-clean. Both are in the code
> companion (`spsc_ring.hpp` vs `spsc_ring_seqcst.hpp`). This is exactly
> the kind of subtlety a systems interview wants to hear you reason about:
> *know what the tool reports, and know why.*

- **Bounds make ABA disappear.** Indices wrap monotonically; there is no
  pointer to reuse.

## 9.2 The Seqlock: Optimistic Reads

The seqlock (sequence lock) answers a different pattern: **many readers, rare
writers, data too large to make atomic** (a snapshot, a clock, a
configuration table). The writer bumps a sequence number to odd, writes the
data, bumps it to even. Readers sample the sequence before and after; if the
two samples match and are even, the read was *consistent*:

![The seqlock: the writer toggles a sequence number around its writes; readers optimistically sample it before and after copying, retrying on any mismatch or odd value - no reader ever takes a lock](../../assets/ch09_seqlock_mpmc.svg)

```cpp
// demo/seqlock.hpp - a seqlock for a copyable payload
#pragma once
#include <atomic>
#include <cstddef>

// SeqLock<T>: readers are lock-free and wait-free; the writer is exclusive.
// T must be trivially copyable and small enough to copy in one go (or
// explicitly designed for multi-field torn-detection - see the notes).
template <typename T>
class SeqLock
{
public:
    // --- Writer: exclusive; guard with a mutex if writers can collide ------
    void write(const T& value) noexcept
    {
        seq_.fetch_add(1, std::memory_order_acq_rel);   // odd: writing
        data_ = value;                                  // plain write
        seq_.fetch_add(1, std::memory_order_release);   // even: done
    }

    // --- Reader: optimistic, never blocks -----------------------------------
    T read() const noexcept
    {
        T copy;
        std::size_t s1, s2;
        do
        {
            s1 = seq_.load(std::memory_order_acquire);   // sample BEFORE
            copy = data_;                                // plain read
            s2 = seq_.load(std::memory_order_acquire);   // sample AFTER
            // Consistent iff: no wrap (s1 == s2) and not mid-write (!(s1&1)).
        } while (s1 != s2 || (s1 & 1));
        return copy;
    }

private:
    alignas(64) std::atomic<std::size_t> seq_{0};
    alignas(64) T data_{};
};
```

The correctness story, told as the interview expects: the reader can read a
**stale** value (a writer wrote between two readers - fine, the sequence is
unchanged) but never a **torn** value (the sequence changed between the two
samples - retry). Under a writer's contention the reader simply retries;
without contention the read is two loads and a copy - *no lock, no syscall,
no cache-line contention beyond the sequence counter*. That is why seqlocks
are the standard for clock publication (`TSC` samples, timestamps) and
market snapshots in trading systems, and why Linux's kernel uses them
(`seqlock_t`) for `gettimeofday`-class data.

Two caveats to know cold: **a seqlock needs exclusive writers** (add a
mutex or CAS around the write if writers can collide - or accept the
writer-writer race, which is a bug), and **the payload must be copyable in
one pass**; a reader that retries after reading *part* of a multi-word
payload must re-copy the whole thing (the loop above does this naturally).

> **A second TSan note, in the opposite direction.** Here TSan is *right*:
> the plain `data_ = value` / `copy = data_` accesses are a formal data
> race under the C++ memory model - a race the seqlock's sequence check
> renders benign *in practice*. The standard does not bless it; the
> hardware does (aligned word loads/stores do not tear), and every
> production seqlock - including the Linux kernel's - relies on it. When
> TSan flags it, expect exactly this: reads/writes of the payload, not the
> sequence counter. The formal fixes (atomic payload, volatile
> READ_ONCE/WRITE_ONCE-style access) cost the seqlock's elegance; most
> systems ship the benign race with a comment. Knowing *why* it is benign -
> and being able to say so - is the interview answer.

## 9.3 MPMC: When Many Meet Many

SPSC's trick - one writer per index - dies the moment producers multiply.
The standard fix is to make *slot claiming* atomic instead: **CAS the index
to reserve a slot, then write only your reserved slot.** The classic
bounded MPMC queue (Maged Michael & Michael Scott's ring, and the
Vyukov-style ring) works like this:

```cpp
// demo/mpmc_ring.hpp - bounded MPMC ring: CAS to claim, private slot write
#pragma once
#include <atomic>
#include <cstddef>
#include <cstring>

template <typename T, std::size_t Capacity>
class MPSCRing   // multi-producer, single-consumer ring (the common case)
{
    static_assert((Capacity & (Capacity - 1)) == 0, "power of two");

public:
    bool push(T value) noexcept
    {
        // CAS the write index forward, claiming OUR slot. On failure,
        // `expected` is reloaded with the current value and we retry.
        std::size_t expected = write_.load(std::memory_order_relaxed);
        std::size_t slot;
        do
        {
            slot = expected & kMask;
            // Full if the consumer hasn't released this slot yet (one
            // full lap behind). Compare indices, not pointers: no ABA.
            if (expected - read_.load(std::memory_order_relaxed) >= Capacity)
            {
                return false;
            }
        } while (!write_.compare_exchange_weak(
                     expected, expected + 1,
                     std::memory_order_acq_rel,   // claim (RMW: needs acq_rel)
                     std::memory_order_relaxed));

        // The slot is OURS: only we write it for this lap. No race.
        slots_[slot] = std::move(value);
        // Publish this slot's "filled" state. The consumer checks this
        // flag with acquire; the release store publishes our data.
        filled_[slot].store(1, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept
    {
        const std::size_t rd = read_.load(std::memory_order_relaxed);
        const std::size_t slot = rd & kMask;
        if (filled_[slot].load(std::memory_order_acquire) == 0)
        {
            return false;             // slot not yet filled: empty
        }
        out = std::move(slots_[slot]);
        filled_[slot].store(0, std::memory_order_relaxed);   // release slot
        read_.store(rd + 1, std::memory_order_relaxed);
        return true;
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    alignas(64) std::atomic<std::size_t> write_{0};
    char pad1_[64 - sizeof(std::atomic<std::size_t>)];
    alignas(64) std::atomic<std::size_t> read_{0};
    char pad2_[64 - sizeof(std::atomic<std::size_t>)];

    alignas(64) T                 slots_[Capacity];
    std::atomic<unsigned char>    filled_[Capacity];  // per-slot "ready"
};
```

The pattern to internalise: **contention moves from the data to the claim.**
Producers contend only on the `write_` CAS (a single cache line); once a
slot is claimed, the write is private. This is why real trading systems
prefer this shape to a mutex: contention is amortized into one atomic RMW
per *operation*, not one lock acquisition per *message*.

For **full MPMC** (many consumers too), the consumer side mirrors the
producer: CAS `read_` to claim a slot for popping. Every slot still has one
writer (the producer that claimed it) and one reader (the consumer that
claims it) *per lap*, and the per-slot `filled_` flag carries the HB edge.

## 9.4 Hazard Pointers & Epoch Reclamation (The Missing Piece)

The ring buffers above sidestep reclamation entirely by preallocating. The
moment a lock-free structure **allocates and frees nodes** (a lock-free
stack or queue), you face the reclamation problem: *when is it safe to free
a node another thread might still be reading?* The two standard answers -
and the interview's "how do you safely free memory in lock-free code?"

1. **Hazard pointers.** A reader announces ("hazards") the nodes it is
   about to dereference, in a per-thread slot. Reclamation walks all hazard
   slots and skips announced nodes. A node can never be freed while
   announced - so its address can never be reused under a concurrent CAS.
   Cost: an announcement (a store) per dereference, and a scan per free.
2. **Epoch-based reclamation (EBR).** Global epoch counter; threads register
   their "safe" epoch; nodes are freed only when every thread has passed the
   epoch in which they were retired. Cheaper per operation than hazard
   pointers, harder to bound, and the basis of `crossbeam_epoch` (Rust) and
   many C++ libraries.

The capstone (Chapter 16) avoids the problem the way the best trading
systems do: **all hot-path memory is preallocated into pools**, and "freeing"
is returning an index to a pool - no `free()`, no reuse hazard, no ABA.
That is Chapter 11's subject, and it is why the order book can be lock-free
*and* leak-free.

## 9.5 The Interview Playbook for Lock-Free Questions

The questions come in a small number of shapes; the answers follow a
structure:

1. **"Design a lock-free queue."** Start with SPSC (one writer per index),
   then generalize to MPMC (CAS the claim). Name the HB edge for each shared
   location. Mention bounded ring vs. unbounded node lists and why bounded
   avoids ABA.
2. **"What's the danger of lock-free code?"** Memory reclamation (hazard
   pointers/epochs), ABA (tagged pointers/bounds), memory ordering bugs
   (TSan + acquire/release discipline), and *livelock* under contention.
3. **"Mutex vs. lock-free?"** Cost structure (Chapter 8's table), then:
   lock-free for per-message hot paths, mutexes for rare coarse operations,
   seqlock for readers-heavy snapshots.
4. **"How do you prove it's correct?"** Enumerate the shared locations;
   for each, name its writers; for each cross-thread data flow, name the
   release/acquire pair. Then run TSan under stress. If you can't do that,
   the design is not finished.

## Summary

- **SPSC ring**: one writer per index + a single release/acquire pair =
   correct without locks, no allocation, no ABA. The workhorse of market
   data.
- **Seqlock**: writers toggle a sequence around writes; readers sample
   before/after and retry on mismatch. Stale-but-consistent reads, zero
   reader locks - the snapshot/clock pattern.
- **MPMC**: CAS the index to *claim* a slot; the slot write is then private.
   Contention moves from data to a single atomic claim.
- **Reclamation** is the missing piece of allocating lock-free structures:
   hazard pointers and epoch-based reclamation; preallocated pools (Ch. 11)
   avoid it entirely.
- The universal proof method: enumerate shared locations, name the writers,
   name the HB edges - then TSan under stress.

**Next:** Part IV turns from correctness to speed - the cache hierarchy and
data-oriented design, where most "free" performance actually lives.
