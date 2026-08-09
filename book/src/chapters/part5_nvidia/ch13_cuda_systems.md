# Chapter 13: CUDA from a Systems Perspective

> *"The GPU is not a fast CPU. It is a different machine, with a different
> address space, a different scheduler, and a driver that is doing systems
> programming on your behalf. Interviewers want to know you understand the
> driver."*

Chapters 1-12 built the full CPU systems stack: memory, concurrency, caches,
allocators, I/O. This chapter crosses to the GPU and applies *every one of
those skills* to CUDA. The NVIDIA systems programming interview is not about
kernel math - it is about the systems layer around kernels: the **driver
API** vs the **runtime API**, **streams** and their ordering, **pinned
memory** and the transfer path, **unified memory** and its page-migration
tax, and the **virtual memory management (VMM) API** that gives you
allocator-grade control over device memory. The GPU book's capstone wrote
kernels; this chapter is about the machine that launches them.

## 13.1 Two APIs, One Driver

CUDA presents two levels of API, and the interview distinction is classic:

- **The runtime API** (`cudaMalloc`, `cudaMemcpy`, `cudaLaunchKernel`) is
  the convenient layer: it manages contexts, module loading, and error
  checking for you. Most tutorials live here.
- **The driver API** (`cuMemCreate`, `cuMemMap`, `cuLaunchKernel`,
  `cuModuleLoad`) is the systems layer: *you* own the CUcontext, the module,
  and the memory handles. The runtime is a wrapper around it.

The systems view treats the runtime as sugar and the driver as truth.
NVIDIA's own high-performance libraries (cuBLAS, cuDNN) call the driver
API; the runtime's convenience costs a thin layer of indirection and,
historically, the ability to control context lifetime precisely. For the
interview, the answer to "runtime or driver?" is: *runtime for shipping
apps, driver for frameworks, pools, and anything where you must control
context and memory lifecycle* - and knowing *why* (the diagram below).

![CUDA from a systems perspective: the host/device split, the runtime wrapping the driver, the memory hierarchy, and the latency numbers a systems engineer carries](../../assets/ch13_cuda_systems.svg)

## 13.2 Streams: The Ordering Engine

> **Primitive - stream.** An ordered queue of work on the device. Operations
> enqueued on the same stream execute in order; operations on *different*
> streams may execute concurrently. The default stream (stream 0) is
> implicitly synchronized with the host on many operations - the classic
> source of "why is my CUDA code serialized?"

The systems properties of streams are exactly Chapter 9's ideas applied to
the GPU:

- **Same stream = sequenced.** Kernel B enqueued after kernel A on the same
  stream starts only after A finishes (they share the stream's ordering
  edge).
- **Different streams = concurrent.** This is how you overlap transfer and
  compute: a copy stream and a kernel stream run simultaneously - the GPU's
  copy engines and SMs are independent resources.
- **Events** are stream-relative synchronization points (Chapter 7's
  happens-before, made explicit): `cudaEventRecord` on one stream,
  `cudaStreamWaitEvent` on another, creates a cross-stream dependency
  without host round-trips.

```cpp
// demo/streams.cpp - two streams overlapping copy and compute
#include <cuda_runtime.h>
#include <cstdio>

// CHECK: every CUDA call can fail; systems code checks every one.
#define CHECK(call)                                                       \
    do {                                                                  \
        const cudaError_t err_ = (call);                                  \
        if (err_ != cudaSuccess)                                          \
        {                                                                 \
            std::fprintf(stderr, "CUDA error %s at %s:%d\n",              \
                         cudaGetErrorString(err_), __FILE__, __LINE__);   \
            std::abort();                                                 \
        }                                                                 \
    } while (0)

__global__ void saxpy_kernel(float a, const float* x, float* y, int n)
{
    // One thread per element; guard the tail of a non-multiple-of-256 n.
    const int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < n)
    {
        y[i] = a * x[i] + y[i];   // the classic SAXPY
    }
}

int main()
{
    constexpr int kSize = 1 << 20;             // 1M floats
    constexpr int kThreads = 256;

    // Pinned host memory: DMA-able, no staged copy (see 13.4).
    float* h_x;  float* h_y;
    CHECK(cudaMallocHost(&h_x, kSize * sizeof(float)));
    CHECK(cudaMallocHost(&h_y, kSize * sizeof(float)));

    float* d_x;  float* d_y;
    CHECK(cudaMalloc(&d_x, kSize * sizeof(float)));
    CHECK(cudaMalloc(&d_y, kSize * sizeof(float)));

    // Two streams: one for the (slow) copy engine, one for kernels.
    cudaStream_t copy_stream, kernel_stream;
    CHECK(cudaStreamCreate(&copy_stream));
    CHECK(cudaStreamCreate(&kernel_stream));

    // Stage 1 on the copy stream: H->D transfers, in order.
    CHECK(cudaMemcpyAsync(d_x, h_x, kSize * sizeof(float),
                          cudaMemcpyHostToDevice, copy_stream));
    CHECK(cudaMemcpyAsync(d_y, h_y, kSize * sizeof(float),
                          cudaMemcpyHostToDevice, copy_stream));

    // Stage 2 on the kernel stream: waits for the copies via an event.
    cudaEvent_t copied;
    CHECK(cudaEventCreate(&copied));
    CHECK(cudaEventRecord(copied, copy_stream));          // mark "copies done"
    CHECK(cudaStreamWaitEvent(kernel_stream, copied, 0)); // kernel stream waits

    const int blocks = (kSize + kThreads - 1) / kThreads;
    saxpy_kernel<<<blocks, kThreads, 0, kernel_stream>>>(2.0f, d_x, d_y, kSize);

    // Stage 3 back on the copy stream: D->H after the kernel event.
    cudaEvent_t computed;
    CHECK(cudaEventCreate(&computed));
    CHECK(cudaEventRecord(computed, kernel_stream));
    CHECK(cudaStreamWaitEvent(copy_stream, computed, 0));
    CHECK(cudaMemcpyAsync(h_y, d_y, kSize * sizeof(float),
                          cudaMemcpyDeviceToHost, copy_stream));

    // The whole pipeline is asynchronous; this is the only sync point.
    CHECK(cudaStreamSynchronize(kernel_stream));
    CHECK(cudaStreamSynchronize(copy_stream));

    std::printf("streamed SAXPY done: y[0] = %f\n", h_y[0]);

    // Teardown: reverse order, every resource released (RAII in Ch. 14).
    cudaEventDestroy(computed);
    cudaEventDestroy(copied);
    cudaStreamDestroy(kernel_stream);
    cudaStreamDestroy(copy_stream);
    cudaFree(d_y); cudaFree(d_x);
    cudaFreeHost(h_y); cudaFreeHost(h_x);
    return 0;
}
```

Read the ordering as Chapter 7's happens-before graph: the copy stream's
work happens-before the kernel (via the event edge), and the kernel
happens-before the D→H copy. The host is *not* in the loop - the device
schedules itself. This is the entire secret of overlap.

## 13.3 The Launch Path: What Actually Happens

A `kernel<<<grid, block, 0, stream>>>(...)` is not a function call; it is a
**message to the driver**. The systems sequence, which interviews love:

1. The compiler (`nvcc`) compiles the kernel to **PTX** (a virtual ISA);
   the driver JITs (or uses precompiled) **SASS** (the real ISA) for your
   GPU's architecture.
2. The launch packages grid/block config, kernel address, and arguments -
   and enqueues it on the *stream*.
3. The launch **returns immediately** (~3-10 µs) - the work runs later,
   asynchronously, while the host continues. This is the GPU's version of
   Chapter 12's async I/O: *issue, don't wait*.
4. On the device, the work distributor assigns blocks to SMs; the SM
   schedules warps (Chapter 2 of the GPU book). `__syncthreads()` is the
   GPU's barrier; shared memory is the GPU's scratchpad.

The systems consequence: **launch overhead is real**. A kernel that runs in
1 µs with a 5 µs launch is 83% overhead - which is exactly the problem
**CUDA Graphs** (Chapter 14) solve by capturing the whole launch sequence
and replaying it as one operation.

## 13.4 Memory: Pinned, Managed, and the Transfer Path

The GPU's memory hierarchy parallels Chapter 10's - with one big
difference: the *host↔device* boundary is a real bus with real latency.
Four kinds of memory, four contracts:

| Kind | Allocator | Contract |
|---|---|---|
| **Device** | `cudaMalloc` | GPU DRAM only; kernels access directly; must be transferred to/from host |
| **Host pageable** | `malloc` | DMA *cannot* read this directly - the driver stages through a pinned bounce buffer (extra copy!) |
| **Host pinned** | `cudaMallocHost` | Non-pageable host memory; DMA-able directly - no staging copy, and `cudaMemcpyAsync` becomes possible |
| **Unified (UM)** | `cudaMallocManaged` | One pointer, host and device; the driver migrates pages on demand (a latency tax, but zero-copy for simple patterns) |

The systems rules (and interview answers):

- **Pin your transfer buffers.** Pageable memory forces the runtime to
  allocate a pinned staging buffer and copy *twice*. `cudaMallocHost` +
  `cudaMemcpyAsync` gives one DMA, asynchronous, overlappable with kernels.
  (This is why every serious CUDA pipeline, including the GPU book's
  capstone, pins its buffers.)
- **Unified memory is a convenience, not a free lunch.** Every migration
  is a fault handled by the driver; scattered access patterns thrash. The
  HFT/NVIDIA systems answer: *know your access pattern, place memory
  explicitly, use UM where the pattern is migration-friendly*.
- **The VMM API (`cuMemCreate`/`cuMemMap`) is device memory for systems
  programmers**: you allocate *physical* memory handles and *map* them into
  virtual address ranges - Chapter 11's allocator control, applied to the
  GPU. `cudaMallocAsync` (stream-ordered memory pools) builds a pool
  allocator *into the runtime* - the same idea as Chapter 11's pool, with
  the stream as the ordering domain.

The unifying theme for the interview: **every CPU systems concept in this
book has a CUDA counterpart** - pools (`cudaMallocAsync`), zero-copy
(pinned + async), async I/O (streams), happens-before (events), graphs
(Chapter 14) - because the GPU is a computer, not an accelerator library.

## 13.5 The Systems Interview at NVIDIA: What They Probe

The NVIDIA systems interview questions are the ones this chapter (and this
book) exist for. The answer shapes:

- **"Why is my CUDA program slow?"** - launch overhead (graphs), transfers
  (pin + async + overlap), memory access patterns (coalescing, the GPU
  book's Ch. 7), occupancy, and synchronization. Never "the GPU is slow".
- **"Runtime vs driver API?"** - convenience vs control; frameworks and
  pools use the driver; the runtime wraps it.
- **"How do you manage device memory?"** - RAII `DeviceBuffer` (below),
  pools, `cudaMallocAsync`, VMM for fine control; never raw `cudaMalloc`
  in hot code.
- **"How do you make kernels overlap?"** - streams + events, the
  happens-before edges, one sync point at the end.
- **"How do you debug?"** - Compute Sanitizer (races/UAF on device),
  Nsight (timelines), NVTX ranges (Chapter 14), the same sanitizer-first
  discipline as Chapter 1.

And the RAII discipline of Chapter 3 applies verbatim - the companion's
`DeviceBuffer` is Chapter 3's `ScopedFile` with `cudaFree` as the deleter:

```cpp
// demo/device_buffer.hpp - RAII device memory (Chapter 3, applied to CUDA)
#pragma once
#include <cuda_runtime.h>
#include <cstddef>
#include <stdexcept>

class DeviceBuffer
{
public:
    explicit DeviceBuffer(std::size_t bytes)
    {
        // The constructor acquires the device allocation.
        const cudaError_t err = cudaMalloc(&ptr_, bytes);
        if (err != cudaSuccess)
        {
            throw std::runtime_error(cudaGetErrorString(err));
        }
    }

    // Move-only: a device allocation has exactly one owner (Ch. 3).
    DeviceBuffer(DeviceBuffer&& other) noexcept
        : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    DeviceBuffer(const DeviceBuffer&)            = delete;
    DeviceBuffer& operator=(const DeviceBuffer&) = delete;

    ~DeviceBuffer() { if (ptr_) cudaFree(ptr_); }   // release, exactly once

    void* get() const noexcept { return ptr_; }

private:
    void* ptr_ = nullptr;
};
```

## Summary

- CUDA has **two APIs**: the runtime (convenience) wrapping the driver
  (control). Frameworks and pools use the driver.
- **Streams** are ordered queues; same stream = sequenced, different
  streams = concurrent; **events** create cross-stream happens-before edges
  without host round-trips.
- A **launch is a message, not a call**: asynchronous, ~3-10 µs of host
  overhead - the problem CUDA Graphs exist to solve.
- **Pinned memory** (`cudaMallocHost`) removes the staging copy and enables
  async, overlapped transfers; **unified memory** migrates pages on demand
  (a tax); the **VMM API** and `cudaMallocAsync` give allocator-grade
  control.
- Every CPU systems skill in this book transfers: RAII (`DeviceBuffer`),
  pools, zero-copy, async ordering - the GPU is a computer, not a library.
- NVIDIA interviews probe launch overhead, transfers, overlap, and memory
  management - exactly this chapter's topics.

**Next:** Chapter 14 closes the NVIDIA story - CUDA Graphs for sub-microsecond
replay, NVTX for profiler-visible tracing, and the tools that turn these
techniques into measured systems.
