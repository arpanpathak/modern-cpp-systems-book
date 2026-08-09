# Chapter 10: The Cache Hierarchy & Data-Oriented Design

> *"The fastest memory access is the one you don't make. The second fastest
> is the one already in the cache. Everything else is DRAM latency with a
> marketing budget."*

Chapters 7-9 made the code *correct* under concurrency. This chapter makes
it *fast* - and the lever is not the CPU, it is the memory hierarchy. A
modern server core executes an instruction in a third of a nanosecond but
waits *three hundred* cycles for DRAM. Between them sits a hierarchy of
caches, and the entire art of low-latency systems programming is arranging
your data so the caches - not DRAM - answer your questions. This chapter
builds the mental model (latency, cache lines, coherence, false sharing)
and the design discipline that follows (**data-oriented design**: shape your
data to your access pattern), which the capstone order book of Chapter 16
depends on.

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch10_data_oriented/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch10_data_oriented) in the repository.

## 10.1 The Numbers That Matter

The diagram is the reference sheet; memorize the orders of magnitude, not
the exact figures:

![The cache hierarchy: L1 ~1 ns, L2 ~4-8 ns, L3 ~15-40 ns, DRAM ~60-100 ns; the 64-byte cache line is the unit of transfer; false sharing and AoS/SoA layout dominate real-world throughput](../../assets/ch10_cache_hierarchy.svg)

| Level | Typical size | Typical latency | Notes |
|---|---|---|---|
| L1 | 32-64 KB/core | ~1 ns (4 cycles) | split instruction/data; the register file is the only faster thing |
| L2 | 0.5-2 MB/core | ~4-8 ns (~14 cycles) | unified, per-core |
| L3 | 16-64 MB | ~15-40 ns (~40-100 cycles) | shared, chip-wide |
| DRAM | 8-512 GB | ~60-100 ns (~300+ cycles) | the wall |

Two derived numbers that do all the explaining:

- **The DRAM gap is ~300 cycles.** A cache miss at 3 GHz costs ~100 ns -
  enough time for the CPU to execute *hundreds* of instructions. This is
  why "just add a cache" is not advice; it is the entire job.
- **Bandwidth is the second constraint.** A modern CPU streams ~50-100
  GB/s from DRAM. A market-data decoder that touches every byte of a 1 KB
  update at 1M updates/s needs 1 GB/s just for reads - *before* computing
  anything. Bandwidth, not CPU, is why zero-copy (Chapter 12) exists.

## 10.2 The Cache Line: The Unit of Everything

> **Primitive - cache line.** The unit of cache transfer: 64 bytes on
> x86-64 and most aarch64 systems. When you read address X, the hardware
> loads the whole 64-byte line containing X into L1. When you write X, the
> line is modified as a whole. Cache *coherence* - the protocol keeping all
> cores' copies consistent (MESI and its friends) - operates at line
> granularity.

Two consequences dominate systems design:

1. **Locality is the only lever.** If your access pattern touches one byte
   per line (a struct-of-arrays layout read one field at a time), you pay
   one line's transfer for every 64 bytes you actually use. If your pattern
   streams lines in order (sequential array reads), every line is fully
   used *and* the hardware prefetcher hides the latency. Sequential > 
   strided > random, in every dimension that matters.
2. **Writes are expensive in shared lines.** Coherence requires that a
   written line be *exclusively owned* by the writing core. Writing a line
   another core holds means an invalidation round-trip - and if two cores
   alternate writes to the *same* line, every write ping-pongs. This is
   **false sharing**:

> **Primitive - false sharing.** Two threads write *different variables*
> that happen to share one cache line. Neither thread races (the variables
> are distinct), yet every write invalidates the other's copy, forcing
> cache-to-cache transfers - performance collapse with a perfectly correct
> program. The fix is padding: `alignas(64)` each hot variable so the
> threads' lines are disjoint. (Chapter 9's ring buffers padded their
> indices for exactly this reason.)

The false-sharing demo in the code companion quantifies it: two threads
incrementing adjacent `int`s in one line run ~10-50x slower than the padded
version. The interview answer to "why is my parallel program slower than
serial?" is usually one of: false sharing, allocation in the hot path, or
random access - and false sharing is the one that *compiles and passes
tests*.

## 10.3 Data-Oriented Design: AoS vs SoA

**Data-oriented design** is the practice of deciding layout by *access
pattern* rather than by class hierarchy. Its founding observation: the CPU
does not read your classes; it reads bytes, in lines, sequentially. The
canonical contrast:

```cpp
// demo/aos_vs_soa.cpp - the layout question, in miniature
#include <cstddef>
#include <cstdio>
#include <vector>

// AoS: array of structures - the "natural" OOP layout.
struct Trade
{
    int  id;        // 4
    long price;     // 8 -> padding to align long: Trade is 16 bytes
    int  qty;       // 4
    // 16 bytes total (8 aligned), 4 bytes padding
};

// SoA: structure of arrays - the layout the cache actually wants
// when you process ONE field at a time.
struct TradesSoA
{
    std::vector<int>  ids;     // all ids contiguous
    std::vector<long> prices;  // all prices contiguous
    std::vector<int>  qtys;    // all qtys contiguous
};

// A hot loop that touches ONLY prices:
//  - with Trade[] (AoS), each iteration loads a 16-byte element to use
//    8 bytes -> 50% of every line is wasted (and the id/qty bytes pollute
//    the line).
//  - with prices[] (SoA), each iteration streams 8-byte elements
//    sequentially -> 100% line utilization + hardware prefetch.
long sum_prices_aos(const std::vector<Trade>& trades)
{
    long total = 0;
    for (const Trade& t : trades) total += t.price;
    return total;
}

long sum_prices_soa(const TradesSoA& trades)
{
    long total = 0;
    for (const long p : trades.prices) total += p;
    return total;
}

int main()
{
    constexpr std::size_t kCount = 10'000'000;
    std::vector<Trade> aos(kCount);       // AoS: 16 bytes per element
    TradesSoA soa;
    soa.prices.resize(kCount);            // SoA: 8 bytes per element

    for (std::size_t i = 0; i < kCount; ++i)
    {
        aos[i].price = static_cast<long>(i);
        soa.prices[i] = static_cast<long>(i);
    }

    // The SoA loop moves ~80 MB through the cache; the AoS loop moves
    // ~160 MB for the same result. (The companion also TIMES them.)
    std::printf("aos=%ld soa=%ld\n",
                sum_prices_aos(aos), sum_prices_soa(soa));
    return 0;
}
```

The general rule, and the one the capstone obeys: **when a hot loop touches
one field of a record across many records, split the fields into parallel
arrays (SoA); when it touches whole records, keep them together (AoS).**
The access pattern decides - that is the entire content of "data-oriented
design".

## 10.4 Prefetching, Batching, and the Branch Tax

Three more levers the systems engineer pulls daily:

1. **Hardware prefetching rewards sequentiality.** The CPU's prefetcher
   detects sequential streams and pulls lines ahead of the access. The
   moment your access becomes random (pointer chasing, hash tables, linked
   lists), prefetching dies and every access is a full DRAM trip. This is
   why the capstone order book uses contiguous arrays and indices, not
   linked nodes and pointers.
2. **Batching amortizes latency.** A single random access costs ~100 ns
   *whether you use 1 byte or 64*. Processing messages in batches - decode
   8, then act - turns 8 × 100 ns of random latency into ~100 ns + 7 × ~0
   (the lines are already there). The SPSC ring of Chapter 9 is the batching
   vehicle: drain it in batches, not one element at a time.
3. **Branches mispredict.** A mispredicted branch costs ~15-20 cycles of
   pipeline flush. In cache-bound code it is a footnote; in branch-bound
   code (decoders!) it is the tax. Prefer branch-free formulations where the
   data is unpredictable (`(x > 0) - (x < 0)` over two branches) - but only
   where profiling says branches are the problem.

## 10.5 The Measurement Discipline

Every claim above is a *measurement* claim, and Chapter 15's benchmark
harness exists because intuition lies. The companion's timing helper is the
whole discipline in miniature:

```cpp
// demo/timer.hpp - the measurement minimum: steady_clock, calibrated
#include <chrono>

struct ScopedTimer
{
    std::chrono::steady_clock::time_point start =
        std::chrono::steady_clock::now();

    ~ScopedTimer()
    {
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();
        std::printf("%.1f ms\n", ns / 1e6);
    }
};
```

Rules that make the numbers *real* (and that Chapter 15 formalizes):
`steady_clock`, not `system_clock` (no wall-clock jumps); warm-up iterations
before timing (page faults and caches must settle); enough iterations to
reach hundreds of ms (clock resolution + OS noise); and results reported
with machine + flags (Chapter 15's reproducibility rule).

## Summary

- **Latency ladder**: L1 ~1 ns → L2 ~4-8 ns → L3 ~15-40 ns → DRAM ~60-100
  ns. The DRAM gap (~300 cycles) is the reason caching is the job.
- The **64-byte cache line** is the unit of transfer; **locality** is the
  only lever, and sequential access unlocks the hardware prefetcher.
- **False sharing** makes a correct parallel program slow: pad hot
  variables to disjoint lines (`alignas(64)`).
- **Data-oriented design**: choose AoS or SoA by access pattern; hot loops
  touching one field want SoA. The capstone uses this everywhere.
- **Batching** amortizes random-access latency; **branchless** code removes
  the mispredict tax where it bites.
- Measure with `steady_clock`, warm-ups, and enough iterations - intuition
  about caches is reliably wrong.

**Next:** Chapter 11 turns from *layout* to *allocation* - why `malloc` is
too slow for the hot path, and the allocators (pools, arenas) that trading
systems and CUDA both use.
