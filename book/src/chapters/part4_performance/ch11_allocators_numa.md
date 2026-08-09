# Chapter 11: Memory Management at Scale — Allocators, NUMA, Huge Pages

> *"`malloc` is not a memory allocator. It is a tax on the hot path, with
> the receipt hidden in the profiler."*

Chapter 10 arranged *layout*; this chapter arranges *allocation*. The
default allocator (`malloc`/`new`) is a general-purpose service: correct for
every pattern, optimal for none, and *contended* - a global heap shared by
every thread in the process. In low-latency systems the hot path does not
allocate at all: memory is **preallocated into pools and arenas** at
startup, and "allocation" is an O(1) index pop from a per-thread free list.
This chapter builds that machinery - the **pool allocator** (fixed-size
slots, no free() in the hot path, no ABA, no fragmentation), the **arena**
(bump allocation for batches), the allocator-aware containers it plugs
into, and the two OS-level levers that compound it: **NUMA affinity** (own
your socket's memory) and **huge pages** (own your TLB).

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch11_pool_allocator/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch11_pool_allocator) in the repository.

## 11.1 Why `malloc` Is Banned in the Hot Path

The costs are structural, not incidental:

1. **A global lock (or sharded locks).** Every allocation and free touches
   shared heap metadata. Two threads allocating concurrently contend -
   and the contention is on a *cache line* (Chapter 10), so it hits every
   core in the process.
2. **Free-list traversal.** Finding a suitably sized block means walking
   size-class free lists. Fast for the common case, but *unpredictable* -
   and predictability matters more than the mean in a nanosecond budget.
3. **Cache-hostile placement.** General-purpose allocators interleave
   blocks from different threads and different sizes, defeating the
   locality Chapter 10 fought for. Your per-message object lands on a cold
   line no matter what you do.
4. **Syscall tail risk.** The first allocations and the big ones go to
   `mmap`/`brk` - kernel round-trips, page-fault latency on first touch.

The measured consequence: `malloc`/`free` of a small object runs ~50-200 ns
uncontended - and *microseconds* under contention. The pool replaces it
with a few nanoseconds and zero contention:

![The pool allocator: one arena allocation at startup, fixed-size slots, an O(1) index free list; NUMA binding and huge pages compound the win](../../assets/ch11_pool_allocator.svg)

## 11.2 The Pool Allocator

The pool (also: *object pool*, *fixed-block allocator*) is the workhorse of
trading systems and CUDA alike (Chapter 13's `cudaMallocAsync` pools are
the same idea). Design: allocate one big arena once; carve it into
fixed-size, aligned slots; keep a **free list** of slot indices. Allocate =
pop an index; free = push it back. Everything is O(1), lock-free per
thread (each thread owns its pool), and *deterministic*:

```cpp
// demo/pool.hpp - the pool allocator, complete
#pragma once
#include <cstddef>
#include <memory>
#include <vector>

// ObjectPool<T>: fixed-capacity pool of T. One thread's private pool =
// no locks, no ABA, no fragmentation. "Freeing" returns an index.
template <typename T>
class ObjectPool
{
    // Align T so every slot starts at a natural boundary: prevents
    // misaligned access and lets the compiler use vector ops on T.
    static constexpr std::size_t kAlign = alignof(T);
    static constexpr std::size_t kSlotSize =
        (sizeof(T) + kAlign - 1) / kAlign * kAlign;   // rounded up

public:
    explicit ObjectPool(std::size_t capacity)
        : storage_(capacity * kSlotSize)
    {
        // Build the free list: every slot is free at startup.
        free_list_.reserve(capacity);
        for (std::size_t i = 0; i < capacity; ++i)
        {
            free_list_.push_back(i);
        }
    }

    // --- Allocate: O(1) pop from the free list -----------------------------
    // Returns a pointer to a slot, or nullptr if the pool is exhausted.
    // The slot's bytes are UNINITIALIZED (like malloc) - placement-new
    // constructs the object; see acquire() below for the RAII wrapper.
    T* allocate() noexcept
    {
        if (free_list_.empty())
        {
            return nullptr;                 // pool exhausted
        }
        const std::size_t index = free_list_.back();
        free_list_.pop_back();
        // storage_ is a raw byte buffer; slot address = base + index*slot.
        return reinterpret_cast<T*>(storage_.data() + index * kSlotSize);
    }

    // --- Free: O(1) push back to the free list -----------------------------
    // Does NOT run T's destructor (call it first), and does NOT free
    // memory: the slot stays in the arena for the pool's lifetime.
    void deallocate(T* ptr) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(
            (reinterpret_cast<unsigned char*>(ptr) - storage_.data()) /
            kSlotSize);
        free_list_.push_back(index);
    }

    std::size_t capacity() const noexcept { return free_list_.size(); }

private:
    std::vector<unsigned char> storage_;    // the arena (one allocation)
    std::vector<std::size_t>   free_list_;  // stack of free slot indices
};
```

The properties that make this *the* hot-path allocator:

- **One allocation total.** The arena is `mmap`'d (or `new[]`'d) once; after
  that, the hot path never talks to the system allocator.
- **No fragmentation.** All slots are the same size; "holes" cannot form.
- **No ABA, no use-after-free hazard** (the Chapter 9 worry): a slot's
  address is never returned to the OS while the pool lives, so a recycled
  index cannot alias a node another thread still references - *within a
  single-threaded pool*. The instant multiple threads share one pool, you
  need Chapter 9's reclamation machinery again - which is why production
  systems give each thread its own pool (the "per-thread pool" pattern).
- **Deterministic latency.** Pop/push is two vector operations. The
  worst-case cost equals the best-case cost.

## 11.3 The RAII Wrapper: `PoolHandle<T>`

Raw `allocate`/`deallocate` is C-style. The modern wrapper - the one the
capstone uses - is an RAII handle that returns its slot to the pool in its
destructor (Chapter 3's rule, applied to pools):

```cpp
// demo/pool_handle.hpp - RAII handle over a pool slot
#pragma once
#include <utility>

template <typename T>
class ObjectPool;

// Owns one slot of an ObjectPool; returns it on destruction.
template <typename T>
class PoolHandle
{
public:
    // Acquire: allocate a slot and construct T into it.
    PoolHandle(ObjectPool<T>& pool, T value)
        : pool_(&pool), ptr_(pool.allocate())
    {
        if (ptr_ != nullptr)
        {
            new (ptr_) T(std::move(value));   // placement-new: construct
        }
    }

    // No copying: a slot has one owner (move-only, Chapter 3's ScopedFile).
    PoolHandle(const PoolHandle&)            = delete;
    PoolHandle& operator=(const PoolHandle&) = delete;

    PoolHandle(PoolHandle&& other) noexcept
        : pool_(other.pool_), ptr_(other.ptr_)
    {
        other.ptr_ = nullptr;               // moved-from owns nothing
    }

    // Release: destroy T, then return the slot to the pool.
    ~PoolHandle()
    {
        if (ptr_ != nullptr)
        {
            ptr_->~T();                      // destructor first
            pool_->deallocate(ptr_);         // then recycle the slot
        }
    }

    T* operator->() const noexcept { return ptr_; }
    T& operator*()  const noexcept { return *ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    ObjectPool<T>* pool_;
    T*             ptr_ = nullptr;
};
```

This is the same shape as `std::unique_ptr`, with one difference: the
"deleter" returns the slot to a *pool* instead of calling `free`. Everything
Chapter 3 taught about move-only RAII applies unchanged - and the interview
point to make is that **the allocator choice is a deleter choice**: plug a
pool into `std::unique_ptr<T, PoolDeleter<T>>` and the standard smart
pointer itself becomes pool-backed.

## 11.4 Arenas and Allocator-Aware Containers

Where the pool serves fixed-size *objects*, the **arena** serves *batches*:
grab a big block, bump a pointer forward for each allocation, and reset the
pointer when the batch is done (or free the arena wholesale). No free
list at all - just `ptr += size; return ptr - size;`. Cost: individual
frees are impossible; you free *the whole batch*. That fits message
processing perfectly: decode a burst of market data into an arena, process,
discard the arena - zero per-message overhead, perfect locality (Chapter
10), and it is exactly how `std::pmr` (polymorphic memory resources, C++17)
makes `std::vector<T, MonotonicBufferResource>` allocation-free for a
burst. `std::pmr` is the *standard* way to inject arenas and pools into the
containers you already use:

```cpp
// demo/pmr_arena.cpp - std::pmr: standard containers with custom memory
#include <cstdio>
#include <memory_resource>   // std::pmr
#include <vector>

int main()
{
    // A monotonic (bump) buffer: allocation = pointer bump. Frees are
    // no-ops; everything is released when the buffer dies. Perfect for
    // request-scoped data.
    char buffer[4096];
    std::pmr::monotonic_buffer_resource arena(buffer, sizeof buffer);

    // This vector allocates from the ARENA, not the global heap.
    std::pmr::vector<int> prices(&arena);
    for (int i = 0; i < 100; ++i)
    {
        prices.push_back(i);        // bump-allocated, no malloc
    }

    std::printf("sum of prices = %lld\n",
                static_cast<long long>(
                    [&]{ long long s = 0; for (int v : prices) s += v; return s; }()));
    return 0;
}
```

For the interview, the one-liner: **`std::pmr` is how you give the standard
containers a pool or arena without forking the containers** - and
`monotonic_buffer_resource` is the arena, `unsynchronized_pool_resource` is
a thread-unsafe pool, `synchronized_pool_resource` is the thread-safe pool
(the one that still takes a lock - so the HFT posture is one
`unsynchronized_pool_resource` per thread, no sharing).

## 11.5 NUMA: Own Your Socket's Memory

> **Primitive - NUMA (Non-Uniform Memory Access).** On multi-socket
> servers, each CPU socket owns a slice of DRAM. Accessing "local" memory
> (your socket's) is fast; accessing "remote" memory (another socket's) is
> slower - the interconnect round-trip. The ratio is typically 1.5-2x on
> latency and bandwidth.

Two rules make NUMA a *win* instead of a tax:

1. **First-touch placement.** Physical memory is assigned to a page on its
   *first* write - by whichever thread touches it first. A pool allocated
   by thread 0 but hammered by thread 8 lives on socket 0's DRAM. Fix:
   have each worker thread allocate-and-touch its *own* pools.
2. **Bind the thread, then touch.** `pthread_setaffinity_np` pins a thread
   to a core (and hence a socket); allocate + touch from that thread, and
   the memory follows. The capstone's benchmark harness (Chapter 15) does
   exactly this for reproducible numbers.

The practical shape in a trading system: per-socket, per-thread pools; the
market-data thread touches its decode buffers; the order-matching thread
touches its order pool; cross-socket sharing is *designed out* (which is
also why Chapter 9's SPSC - not shared memory - carries cross-thread data).

## 11.6 Huge Pages: Own Your TLB

The **TLB** (translation lookaside buffer) caches virtual→physical
translations. A 4 KB page means a 64 MB working set needs *16,384*
translations - far more than the TLB holds - so every access misses the TLB
and the hardware walks page tables: 10-30 cycles *per access* on top of
everything else. **Huge pages** (2 MB on x86-64) shrink the translation
count to 32 entries:

| Page size | Entries for 64 MB working set | TLB behaviour |
|---|---|---|
| 4 KB | 16,384 | constantly evicting - misses everywhere |
| 2 MB | 32 | fits in most TLBs - ~zero misses |

Linux offers them via `mmap(MAP_HUGETLB)` (requires pre-reserved huge
pages) or transparent huge pages (THP, automatic, but with a background
defragmentation thread - trading firms often disable THP and reserve
explicitly for determinism). The systems-programmer's answer to "why are
my cache-friendly loops still slow": **the memory was cache-friendly, but
the page tables were not.** Pool + arena + huge pages + NUMA-first-touch
is the full stack; the capstone uses the portable parts, and Chapter 12's
`mmap` discussion returns to huge pages for I/O.

## Summary

- **`malloc` is banned in the hot path**: global contention, free-list
  traversal, cache-hostile placement, syscall tail risk.
- The **pool allocator**: one arena, fixed slots, O(1) index free list -
  no fragmentation, no ABA within a thread, deterministic latency.
- **RAII handles** (`PoolHandle<T>`, or a pool as `unique_ptr`'s deleter)
  make pool memory safe; per-thread pools remove locking entirely.
- **`std::pmr`** gives standard containers pools/arenas without forking
  them; `monotonic_buffer_resource` is the arena, per-thread pool resources
  are the HFT posture.
- **NUMA**: first-touch placement + thread affinity make each thread own
  its socket's memory; design cross-socket sharing out.
- **Huge pages** cut TLB misses by 512x per page; explicit reservations
  beat transparent huge pages for determinism.
- Pools also *remove* the reclamation problem of Chapter 9: addresses
  never return to the OS, so indices cannot alias live nodes.

**Next:** Chapter 12 takes the same discipline to the kernel boundary -
mmap, epoll, io_uring, and the zero-copy path from the network to your
caches.
