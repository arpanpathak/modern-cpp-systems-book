# Appendix A — C++ Systems API Reference

A compact reference for the primitives this book uses, organized by
chapter. Full details are in the standard (cppreference is the reliable
web mirror); this is the *systems* cheat sheet.

## A.1 Object Model & Values (Chapters 1-3)

| Primitive | Location | Notes |
|---|---|---|
| `std::move(x)` | `<utility>` | casts to rvalue; enables move, never copies by itself |
| `std::exchange(x, v)` | `<utility>` | set `x = v`, return the old value - the move-ctor idiom |
| `std::swap` | `<utility>` | noexcept for pointers; the copy-and-swap backbone |
| `noexcept` | language | moves must be noexcept for `std::vector` to use them |
| `= default` / `= delete` | language | turn ownership mistakes into compile errors |

## A.2 Ownership (Chapters 3-5)

| Type | Since | Contract |
|---|---|---|
| `std::unique_ptr<T>` | C++11 | sole owner; move-only; `sizeof == sizeof(T*)` with default deleter |
| `std::make_unique<T>(...)` | C++14 | one allocation, exception-safe |
| `std::shared_ptr<T>` | C++11 | shared owner; atomic refcount; `std::make_shared` fuses allocations |
| `std::weak_ptr<T>` | C++11 | observer; `lock()` promotes or returns null; breaks cycles |
| `std::span<T>` | C++20 | pointer + bounds; `subspan`, `first`, `last` |
| `std::string_view` | C++17 | view over char data; the data must outlive the view |
| `std::atomic_ref<T>` | C++20 | atomics over a non-atomic object |

## A.3 Error Handling (Chapter 6)

| Type | Since | Use |
|---|---|---|
| `std::optional<T>` | C++17 | value or nothing |
| `std::expected<T, E>` | C++23 | value or error with payload; `and_then`, `transform`, `transform_error` |
| `[[nodiscard]]` | C++17 | compiler-enforced "you must check this" |

## A.4 Concurrency (Chapters 7-9)

| Primitive | Notes |
|---|---|
| `std::atomic<T>` | load/store/RMW with `memory_order`; default `seq_cst` |
| `memory_order_relaxed` | atomicity only |
| `memory_order_acquire` / `release` / `acq_rel` | one-way HB edge (the publish/consume pair) |
| `memory_order_seq_cst` | total order; the default; most expensive on ARM |
| `compare_exchange_weak/strong` | the CAS; weak for retry loops |
| `fetch_add`, `exchange` | RMW workhorses |
| `std::mutex` / `std::scoped_lock` | the correct default lock; ~20 ns uncontended, ~1-5 µs contended |
| `std::jthread` | C++20: joinable on destruction |
| `std::atomic<std::shared_ptr<T>>` | C++20: safely shareable shared_ptr |

## A.5 Memory & Performance (Chapters 10-11)

| Primitive | Notes |
|---|---|
| `alignas(N)` | force alignment - the false-sharing fix (`alignas(64)`) |
| `std::pmr::monotonic_buffer_resource` | the arena (bump allocator) |
| `std::pmr::unsynchronized_pool_resource` | the pool (one thread) |
| `std::pmr::synchronized_pool_resource` | the pool (thread-safe; still locks) |
| `mmap` / `munmap` | POSIX: zero-copy mapping, shared memory |
| `madvise(MADV_SEQUENTIAL)` | Linux: hint the kernel to prefetch |

## A.6 CUDA (Chapters 13-14)

| Call | Layer | Notes |
|---|---|---|
| `cudaMalloc` / `cudaFree` | runtime | device memory (raw; wrap in RAII) |
| `cudaMallocHost` / `cudaFreeHost` | runtime | pinned host memory - DMA-able, enables async |
| `cudaMemcpyAsync` | runtime | async transfer on a stream |
| `cudaStreamCreate` / `cudaStreamWaitEvent` | runtime | ordering + overlap |
| `cudaGraphCreate` / `cudaGraphInstantiate` / `cudaGraphLaunch` | runtime | capture-once-replay-many |
| `cuMemCreate` / `cuMemMap` | driver | VMM: physical/virtual split for allocator-grade control |
| `cudaMallocAsync` | runtime | stream-ordered memory pools (Ch. 11's idea, built in) |
| NVTX (`nvtx3::scoped_range`) | tools | named ranges for Nsight |
