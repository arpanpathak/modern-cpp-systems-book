# Chapter 12: Low-Latency I/O — mmap, epoll, io_uring & Kernel Bypass

> *"The network does not care about your programming language. It cares
> about how many times your bytes change hands between the wire and your
> cache."*

Chapters 10-11 made the *compute* path fast. This chapter makes the *I/O*
path fast - and for trading systems, I/O *is* the product: a market data
packet arrives, must be decoded, and must influence an order before the
competition's. The stack between the network wire and your code is the
battleground, and every layer offers a trade: **mmap** (zero-copy mapping),
**epoll** (scalable readiness notification), **io_uring** (batched,
syscall-amortized async I/O), and **kernel bypass** (the NIC talking
directly to your ring buffers). This chapter is Linux-focused - that is
where low-latency trading happens - and every technique here is an
interview answer waiting to be asked.

## 12.1 The I/O Cost Stack

![The I/O stack: kernel path with a copy per packet, mmap zero-copy, io_uring batched async, and kernel bypass with userspace polling - and the latency ladder each delivers](../../assets/ch12_io_stack.svg)

The four rungs, and what each one buys:

1. **The default kernel path** (`socket` + `recvfrom`): the NIC interrupts
   the CPU, the driver DMA's the packet into a *kernel* buffer, `epoll`
   wakes your thread, `recvfrom` **copies** the bytes into your buffer, and
   one syscall was spent per packet. Total: ~2-10 µs of latency and jitter,
   plus the memcpy bandwidth tax.
2. **`mmap`**: map the file (or a device's buffer) into your address space;
   the kernel's page cache *is* your buffer. Reads touch your pages
   directly - no `read()` copy. This is how huge files are parsed without
   loading them, and how shared memory (IPC) is built.
3. **`io_uring`** (Linux 5.1+): submission and completion *rings* shared
   with the kernel. You post a batch of operations into the submission
   queue; one `io_uring_enter` syscall submits the whole batch; completions
   land in the completion queue. Syscalls amortize to near-zero per op, and
   registered buffers give true zero-copy.
4. **Kernel bypass** (Solarflare Onload, DPDK, NVIDIA DOCA): the NIC DMA's
   packets *directly into ring buffers your process owns*. Userspace polls
   a doorbell - no interrupts, no syscalls, no copies. Latency drops to
   sub-microsecond, at the price of owning the NIC yourself (no TCP offload
   for free, no kernel security, CPU pinning mandatory).

## 12.2 epoll: Readiness, Done Scalably

`epoll` is the workhorse of high-concurrency servers: a single thread
monitors thousands of sockets for readiness, then handles whichever are
ready. (Its predecessor, `select`/`poll`, scanned the *whole* set every
call - O(n) per event; epoll is O(1) per *ready* event.)

```cpp
// demo/epoll_echo.cpp - epoll: register, wait, dispatch (Linux only)
#include <sys/epoll.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>

// Build (Linux): g++ -std=c++20 epoll_echo.cpp -o epoll_echo
// A minimal, commented skeleton of the epoll pattern.
int main()
{
    // 1. Create the epoll instance. The size hint is ignored by modern
    //    kernels (they grow dynamically) but must be > 0.
    const int ep = epoll_create1(0);
    if (ep < 0) { perror("epoll_create1"); return 1; }

    // 2. Register a file descriptor (here: standard input) for READ events.
    struct epoll_event ev {};
    ev.events   = EPOLLIN;            // we care about readable data
    ev.data.fd  = 0;                  // fd 0 = stdin
    if (epoll_ctl(ep, EPOLL_CTL_ADD, 0, &ev) < 0)
    {
        perror("epoll_ctl"); return 1;
    }

    // 3. Wait: the kernel returns ONLY the events that are ready.
    struct epoll_event ready[8];
    const int n = epoll_wait(ep, ready, 8, -1);   // -1 = block forever
    if (n < 0) { perror("epoll_wait"); return 1; }

    for (int i = 0; i < n; ++i)
    {
        char buf[128];
        const ssize_t got = read(ready[i].data.fd, buf, sizeof buf);
        if (got > 0)
        {
            std::printf("epoll fired: read %zd bytes\n", got);
        }
    }
    close(ep);
    return 0;
}
```

The performance rules that make epoll systems fast (and the interview
talking points): **one event loop thread per NUMA socket** (Chapter 11),
**edge-triggered (`EPOLLET`) + nonblocking sockets** (so a single readiness
notification is drained until `EAGAIN`, avoiding wakeup storms), and
**zero allocation in the loop** (preallocate the event array and buffers -
Chapter 11's pools). The epoll *pattern* - a wait, a dispatch, a handler -
is also exactly how the capstone's data path is shaped, minus the sockets.

## 12.3 mmap: The File That Is Your Memory

`mmap` maps a file (or an anonymous region, or a device buffer) into your
address space. Two uses dominate systems programming:

**Reading large files without loading them.** The page cache is your
buffer; `mmap` just points your address space at it. Sequential parsing
faults pages in on demand (Chapter 11's huge pages make this cheap), and
`madvise(MADV_SEQUENTIAL)` tells the kernel to prefetch aggressively. This
is how order books replay days of historical market data at full speed.

**Shared memory IPC.** `mmap(MAP_SHARED)` gives two processes the same
pages. Combined with Chapter 9's SPSC ring (laid on top of the shared
region), it is the zero-copy channel between processes - the exact pattern
feed handlers and matching engines use:

```cpp
// demo/mmap_shared.cpp - shared memory with mmap (POSIX; macOS/Linux)
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <cstdint>

int main()
{
    const std::size_t kBytes = 4096;    // one page

    // Create (or open) a shared, named memory region of kBytes.
    const int fd = shm_open("/demo_ring", O_CREAT | O_RDWR, 0600);
    if (fd < 0) { perror("shm_open"); return 1; }
    ftruncate(fd, static_cast<off_t>(kBytes));   // set its size

    // Map it into OUR address space, shared, read-write.
    void* p = mmap(nullptr, kBytes, PROT_READ | PROT_WRITE,
                   MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { perror("mmap"); return 1; }

    // The bytes are shared: another process mapping the same name sees
    // what we write here (in production: an SPSC ring lives on top).
    *static_cast<std::int64_t*>(p) = 42;
    std::printf("wrote 42 into shared memory at %p\n", p);

    munmap(p, kBytes);                 // unmap (RAII wrapper in Ch. 3 style)
    close(fd);
    shm_unlink("/demo_ring");          // remove the named region
    return 0;
}
```

The discipline: `mmap` is a *view* (Chapter 5) at the OS level - the mapping
must outlive the pointers you hand out, and unmapping while others use it
is the OS-level use-after-free. RAII wrappers (`MappedFile` owning the
`munmap`) apply Chapter 3 unchanged.

## 12.4 io_uring: Syscall Amortization

`io_uring` is the modern answer to "syscalls are the tax": a pair of rings
in *shared memory* with the kernel. You post operations (`SQE`s) into the
submission queue; the kernel drains them asynchronously and posts
completions (`CQE`s) into the completion queue. One `io_uring_enter`
submits *the whole batch* - thousands of I/Os per syscall. The 5.x-era
numbers: ~5-10x fewer syscalls than epoll+read for the same workload, and
true zero-copy with registered buffers.

The core pattern, in skeleton (full code in the companion; requires Linux
5.1+ and `liburing`):

```cpp
// demo/uring_skeleton.cpp - io_uring: the shape of async I/O (Linux only)
#include <cstdio>
// Full API via <liburing.h> (liburing); the skeleton shows the pattern:
//   1. io_uring_init: create the two rings (SQ + CQ) in shared memory.
//   2. io_uring_get_sqe: grab a submission entry, fill it (op, fd, buf).
//   3. io_uring_submit: one syscall submits the whole batch of SQEs.
//   4. io_uring_wait_cqe / io_uring_peek_cqe: drain completions.
//   5. io_uring_cq_advance: release consumed completions.
//
// The rings are just two atomic-indexed arrays in memory the kernel
// maps into your process - the same "shared ring" idea as Chapter 9's
// SPSC, with the kernel as the other thread.
int main()
{
    std::printf("io_uring: submission ring (SQ) + completion ring (CQ)\n");
    std::printf("post N ops, call enter() once, drain CQ - syscalls amortized\n");
    return 0;
}
```

For the interview, the two points that matter: **io_uring moves the cost
from per-op to per-batch** (amortization), and **the rings are lock-free
SPSC structures between you and the kernel** - which is exactly why
Chapter 9's skills transfer to kernel programming. When the interviewer
asks "how would you build a low-latency feed handler?", the answer is: pin
a core, `io_uring` or kernel-bypass receive, zero-copy decode into a pool
(Chapter 11), publish into an SPSC ring (Chapter 9) for the matching
thread.

## 12.5 Kernel Bypass: The NIC Is Yours

The final rung is where the *real* HFT arms race lives: bypass the kernel
entirely. Solarflare's Onload and TCPDirect, DPDK, and NVIDIA's DOCA let
the NIC DMA packets straight into ring buffers your process owns, and
userspace *polls* a doorbell for arrivals - no interrupt, no syscall, no
copy. The consequences, honestly stated:

- **Latency**: sub-microsecond end-to-end, and - the real prize - *near-zero
  jitter*. Trading cares about the p99.999, not the mean.
- **Costs**: you own the NIC (no kernel TCP for free), you must implement
  or license the stack, you burn a core polling, and you lose the kernel's
  protection model. DPDK's own docs call it "kernel bypass, not for the
  faint of heart".
- **NVIDIA angle**: DOCA (and GPUDirect) extends this to the GPU - NIC DMA
  straight into *device* memory, which Chapter 13's CUDA systems
  programming builds on. The skills here and the skills there are the same
  systems skills.

The interview framing: kernel bypass is a *portfolio decision* - it wins
where microseconds are money, and it is overkill (and a liability)
everywhere else. Being able to say *when* each rung wins is the answer.

## Summary

- The I/O cost stack: **kernel+epoll** (~2-10 µs, copy per packet) →
  **mmap** (zero-copy mapping) → **io_uring** (batched, syscall-amortized)
  → **kernel bypass** (NIC → your ring buffers, ~0.5-2 µs).
- **epoll** is O(1)-per-ready-event readiness notification; the fast shape
  is one loop per NUMA socket, edge-triggered, nonblocking, zero
  allocation in the loop.
- **mmap** turns files and shared regions into your address space: page
  cache as buffer, `MAP_SHARED` for zero-copy IPC - an SPSC ring on shared
  memory is the classic pattern.
- **io_uring** shares lock-free submission/completion rings with the
  kernel: post a batch, one `enter()`, drain the CQ. Syscalls amortize to
  near-zero.
- **Kernel bypass** (Onload/DPDK/DOCA) is the HFT final rung: zero
  copies, zero syscalls, sub-microsecond jitter - for a price in ownership
  and safety. Choose the rung by the business, not the fashion.
- Every rung is the same two ideas: **copy less, syscall less** - and the
  shared-ring skills of Chapter 9 apply to the kernel too.

**Next:** Part V turns to NVIDIA - CUDA from the systems perspective: the
driver, streams, and memory management that Chapter 12's I/O story
parallels on the GPU.
