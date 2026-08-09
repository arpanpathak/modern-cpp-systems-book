# Appendix B — Latency & Notation Reference

The numbers a systems engineer interpolates from. **Orders of magnitude on
typical hardware** - measure yours; the point is the scale, not the digit.

## B.1 The Latency Ladder

| Operation | Order of magnitude | Chapter |
|---|---|---|
| register access | ~0.3 ns | 10 |
| L1 hit | ~1 ns (~4 cycles) | 10 |
| L2 hit | ~5 ns (~14 cycles) | 10 |
| L3 hit | ~25 ns (~40-100 cycles) | 10 |
| DRAM | ~60-100 ns (~300+ cycles) | 10 |
| `malloc`/`free` (small, uncontended) | ~50-200 ns | 11 |
| atomic CAS (uncontended) | ~1-5 ns | 8 |
| mutex lock (uncontended / contended) | ~20 ns / ~1-5 µs | 8 |
| syscall (`read`, `epoll_wait`) | ~0.5-2 µs | 12 |
| kernel network path (NIC → user) | ~2-10 µs | 12 |
| kernel bypass (NIC → your buffer) | ~0.5-2 µs | 12 |
| CUDA kernel launch (host side) | ~3-10 µs | 13 |
| CUDA graph replay (whole DAG) | ~1-2 µs | 14 |
| thread context switch | ~1-10 µs | 8 |

## B.2 Derived Facts Worth Carrying

- **The DRAM gap is ~300 cycles** - the reason caching is the entire job.
- **A 3 GHz core executes ~300 instructions per DRAM miss.** Cache misses
  are the hidden multiplier on every algorithm.
- **64-byte cache lines** (x86-64, most aarch64): touching 1 byte transfers
  64. Sequential access unlocks the hardware prefetcher.
- **Page sizes**: 4 KB default; 2 MB huge pages cut TLB misses ~512x.
- **Refcounts are shared cache lines**: copying a `shared_ptr` touches
  memory every thread can see - why HFT bans it on the hot path.
- **Pinned host memory** removes the staging copy on CUDA transfers -
  pageable memory forces a double copy.

## B.3 Notation

| Symbol | Meaning |
|---|---|
| \( \text{ns}, \mu\text{s}, \text{ms} \) | nanoseconds (\(10^{-9}\) s), microseconds (\(10^{-6}\) s), milliseconds (\(10^{-3}\) s) |
| 1 µs | 1000 ns; 1 ms = 1000 µs |
| ns/op | nanoseconds per operation - the unit of every benchmark in this book |
| \( \text{p50}/\text{p99}/\text{p99.999} \) | percentiles: the median / 99th / 99.999th percentile latency - trading cares about the tail, not the mean |
| \( O(1) \) etc. | asymptotic complexity - used for pool ops, ladder lookups, id-table probes |
| `1 << 20` | bit shift notation = 1,048,576 - powers of two throughout |
| \( \text{GB/s} \) | gigabytes per second (10^9 B/s unless noted) |
| tick | the smallest price increment in an integer price model (Chapter 16) |

## B.4 The Reproducibility Rule

Every benchmark in this book is accompanied by: **the machine** (CPU,
caches, NUMA topology), **the compiler and flags** (`clang++ -std=c++20
-O2`), **the measurement method** (`steady_clock`, warmup, fixed window -
the Chapter 15 harness), and **the date**. A number without its context is
a claim; with it, it is a result.
