# Appendix C — Recommended Reading & Tools

The books, papers, and tools that shaped this one. Each entry is paired
with the chapter it extends.

## Books

- **Bjarne Stroustrup**, *A Tour of C++* (3rd ed.) - the language in one
  sitting. Extends Chapters 1-5.
- **Scott Meyers**, *Effective Modern C++* - the 42 rules, each with its
  *why*. Extends Chapters 2-4.
- **Nicolai Josuttis**, *C++17 - The Complete Guide* and *C++20 - The
  Complete Guide* - the standard library in depth. Extends Chapters 5-6.
- **Anthony Williams**, *C++ Concurrency in Action* (2nd ed.) - the memory
  model and lock-free programming, chapter by chapter. Extends Chapters
  7-9.
- **Herb Sutter**, *atomic<> Weapons* (talks and notes) - the memory
  model's sharp edges, in video form. Extends Chapters 7-9.
- **Dmitry Vyukov's 1024cores.net** - the SPSC/MPMC ring buffers and the
  failure models behind them. Extends Chapters 9.
- **Ulrich Drepper**, *What Every Programmer Should Know About Memory* - the
  definitive cache/memory deep dive. Extends Chapters 10-11.
- **Denis Bakhvalov et al.**, *Performance Analysis and Tuning on Modern
  CPUs* - measurement discipline beyond this book's harness. Extends
  Chapters 10, 15.
- **The CUDA Programming Guide** (NVIDIA docs) - streams, graphs, VMM in
  authoritative detail. Extends Chapters 13-14.
- **John L. Hennessy & David A. Patterson**, *Computer Architecture: A
  Quantitative Approach* - the machine model under everything. Extends
  Chapters 10, 13.

## Papers & Standards

- **C++ standard working drafts** (open-std.org) - [intro.memory],
  [intro.multithread], [atomics], [basic.life]: the actual rules Chapters
  1-9 rest on.
- **Paul E. McKenney**, *Memory Barriers: a Hardware View for Software
  Hackers* - what the barriers actually do. Extends Chapter 7.
- **H.-J. Boehm & S. Adve**, *Foundations of the C++ Concurrency Memory
  Model* (PLDI 2008) - the paper the C++ memory model came from.
- **M. Michael & M. Scott**, *Simple, Fast, and Practical Non-Blocking and
  Blocking Concurrent Queue Algorithms* (PODC 1996) - the MPMC queue.
- **Jens Axboe**, *io_uring* documentation and talks - the design that
  ended the syscall tax. Extends Chapter 12.
- **DPDK / Solarflare Onload / NVIDIA DOCA** documentation - kernel bypass,
  honestly priced. Extends Chapter 12.

## Tools

| Tool | Use | Where it appears |
|---|---|---|
| `clang++` / `g++` with `-Wall -Wextra -Werror` | compile-time hygiene | throughout |
| `clang-tidy`, `-fanalyzer` | static analysis | Chapter 1 |
| ASan / UBSan / TSan (`-fsanitize=...`) | runtime memory + race checking | Chapters 1, 7, 9 |
| `perf`, flame graphs | CPU + cache profiling | Chapter 10 |
| `valgrind` (cachegrind) | cache simulation | Chapter 10 |
| Nsight Systems / Compute / Sanitizer | GPU timelines, kernel analysis, device memory | Chapters 13-14 |
| `nsys`, NVTX | profiler-visible tracing | Chapter 14 |
| mdBook | this book's toolchain | README |
| The Chapter 15 harness | honest benchmarking | Chapters 15-16 |

## The Rule That Ties Them Together

Every tool in this appendix answers one question: **does the code do what
the model says?** The model comes from the standards and the hardware
books; the tools check the fit; the code is where they meet. That loop -
model, build, check, measure - is the whole discipline of this book, and it
is the one skill no interview can fake.
