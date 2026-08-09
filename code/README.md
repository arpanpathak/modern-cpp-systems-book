# Code Companion for "Modern C++ Memory-Safe Systems Programming"

Every runnable code block in the book lives here, organised by chapter. The
files are the exact code printed in the book, including the line-by-line
comments; each directory builds standalone.

## Chapter map

| Directory | Chapter | What it contains | Build with |
|---|---|---|---|
| [`ch01_abstract_machine/`](ch01_abstract_machine/) | Ch 1 - The Abstract Machine & UB | Signed overflow UB, observed at -O0/-O2/UBSan | `clang++ -std=c++20 ub_overflow.cpp -o ub_overflow` |
| [`ch02_value_semantics/`](ch02_value_semantics/) | Ch 2 - Value Semantics & Lifetimes | Value semantics, the shallow-copy bug (ASan!), copy-and-swap | `clang++ -std=c++20 -O2 value_semantics.cpp -o vs` |
| [`ch03_move_raii/`](ch03_move_raii/) | Ch 3 - Move Semantics & RAII | RAII vs manual cleanup, move-only `ScopedFile`, rule of zero, ownership signatures | `clang++ -std=c++20 -O2 scoped_file.cpp -o scoped_file` |
| [`ch04_ownership/`](ch04_ownership/) | Ch 4 - The Ownership Ladder | `unique_ptr` contract, `shared_ptr`/`weak_ptr`, raw-pointer discipline | `clang++ -std=c++20 -O2 unique_ptr_usage.cpp -o up` |
| [`ch05_views/`](ch05_views/) | Ch 5 - Bounds Safety & Views | `span`, `string_view`, packet slicing, ranges pipelines | `clang++ -std=c++20 -O2 span_find_first.cpp -o sff` |
| [`ch06_expected/`](ch06_expected/) | Ch 6 - Error Handling Without Exceptions | `[[nodiscard]]` codes, `optional`, `expected` (C++23), pipelines | `clang++ -std=c++23 -O2 expected_use.cpp -o eu` |
| [`ch07_memory_model/`](ch07_memory_model/) | Ch 7 - The C++ Memory Model | The release/acquire publish-consume pair | `clang++ -std=c++20 -O2 pub_sub_atomic.cpp -o psa` |
| [`ch08_lockfree_primitives/`](ch08_lockfree_primitives/) | Ch 8 - Locks & Lock-Free Primitives | `scoped_lock`, a correct spinlock, the CAS retry loop | `clang++ -std=c++20 -O2 spinlock.cpp -o spin` |
| [`ch09_lockfree_structures/`](ch09_lockfree_structures/) | Ch 9 - SPSC, MPMC & Seqlocks | SPSC ring (+ TSan-clean variant), seqlock, MPMC ring, stress tests | `clang++ -std=c++20 -O2 spsc_ring_test.cpp -o spsc_test` |
| [`ch10_data_oriented/`](ch10_data_oriented/) | Ch 10 - Cache & Data-Oriented Design | AoS vs SoA benchmark, false sharing demo, RAII timer | `clang++ -std=c++20 -O2 aos_vs_soa.cpp -o aos` |
| [`ch11_pool_allocator/`](ch11_pool_allocator/) | Ch 11 - Allocators, NUMA, Huge Pages | The pool allocator, RAII pool handle, `std::pmr` arena | `clang++ -std=c++20 -O2 pool_demo.cpp -o pool` |
| [`ch12_low_latency_io/`](ch12_low_latency_io/) | Ch 12 - Low-Latency I/O | epoll (Linux), mmap shared memory (POSIX), io_uring skeleton (Linux) | `clang++ -std=c++20 mmap_shared.cpp -o mmap` |
| [`ch13_cuda_systems/`](ch13_cuda_systems/) | Ch 13 - CUDA from a Systems Perspective | RAII `DeviceBuffer`, two-stream overlap pipeline | `nvcc -std=c++20 -arch=sm_90 streams.cu -o streams` |
| [`ch14_cuda_graphs/`](ch14_cuda_graphs/) | Ch 14 - CUDA Graphs & Tools | The graph lifecycle, NVTX ranges | `nvcc -std=c++20 -arch=sm_90 graph_workflow.cu` |
| [`ch15_benchmark/`](ch15_benchmark/) | Ch 15 - The Interview Playbook | The Chapter 15 benchmark harness | `clang++ -std=c++20 -O2 bench_demo.cpp -o bd` |
| [`ch16_orderbook/`](ch16_orderbook/) | Ch 16 - Capstone: The Order Book | The lock-free order book, correctness tests, end-to-end benchmark | `clang++ -std=c++20 -O2 order_book_test.cpp -o test` |

## Requirements

- **A C++20 compiler** (`clang++` 15+ or `g++` 11+) for the CPU targets.
- **C++23 support** (`clang++` 17+ / `g++` 13+) for the `std::expected`
  examples (Ch 6); the `tl::expected` backport compiles them on C++20.
- **Linux** for the epoll (Ch 12) examples; io_uring needs Linux 5.1+ and
  `liburing`. The mmap example is portable POSIX (macOS included).
- **CUDA Toolkit 12.x + an NVIDIA GPU** for Chapters 13-14 (`nvcc`).
  No GPU? Use a free cloud instance (see the README's table in the
  GPU-parallel book; the same providers work here).

## Verification notes

- Every CPU-target file was compiled with
  `clang++ -std=c++20 -Wall -Wextra -Werror -O2` and run before the book
  was published; the tests and benchmarks in `ch16_orderbook` all pass.
- `ch02_value_semantics/shallow_copy.cpp` is **intentionally buggy** (it
  demos the double-free): run it only under ASan.
- The Chapter 9 ring stress tests are TSan-clean except for the documented
  relaxed-index false positive (see `spsc_ring.hpp`); the
  `spsc_ring_seqcst.hpp` variant is TSan-clean everywhere.
- The seqlock payload access is the classic benign data race - TSan flags
  it by design; the chapter explains exactly why it is safe in practice.
