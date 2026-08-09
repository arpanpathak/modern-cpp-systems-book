# Foreword

Systems programming is the art of being fast *and* correct at the same time,
in a language that gives you full control and full responsibility. C++ is
where that art is practised at its highest level - and where its failures are
most expensive.

For fifty years, the C++ programmer's contract with the machine was simple:
you may touch any byte, you decide when memory is freed, and the compiler
believes everything you tell it. That contract made C++ the language of
operating systems, databases, game engines, GPU drivers - and, increasingly,
of the financial systems that move trillions of dollars in microseconds. It
also made C++ the language where a single misunderstood pointer can corrupt a
system silently, or worse, *appear* to work until the worst possible moment.

This book is about the modern answer to that contract. C++20 and C++23 give
us the tools to write systems code that is fast *and* memory-safe *by
construction*: ownership types that make leaks impossible, views that carry
their bounds with them, a memory model precise enough to reason about
concurrency, and atomics expressive enough to build lock-free data structures
that are actually correct. These are not academic toys. They are the daily
tools of NVIDIA systems engineers tuning CUDA launch latencies and of HFT
engineers shaving nanoseconds off order paths.

## Why This Book Exists

Interview preparation is usually a dump of facts: memorize the twenty ways to
implement a singleton, recite the difference between a mutex and a semaphore,
and hope the interviewer asks about the one thing you actually know. That
approach fails the moment the interviewer asks *why*. Why is
`std::atomic<int>` slower than `int`? Why does a lock-free queue beat a mutex
queue at low contention but lose at high contention? Why does reordering
struct fields double your throughput? Why does a CUDA kernel launch take a
microsecond when the kernel itself takes ten?

You cannot answer *why* from a list of facts. You can answer it from a *model*:
a picture of the machine - the memory hierarchy, the instruction pipeline, the
memory model - that lets you derive the answer on a whiteboard. This book
builds that model, layer by layer, the way the best systems books do: every
primitive defined before it is used, every claim accompanied by reasoning,
every line of code commented, every idea drawn.

## What You Will Build

Every chapter builds toward one project: **a complete lock-free order book /
matching engine**, the kind of structure that sits at the heart of every
high-frequency trading system. It ingests market data through a lock-free
SPSC ring buffer, maintains price levels in a cache-friendly ladder, matches
orders with no locks on the hot path, and is measured with a nanosecond
benchmark harness built in Chapter 15.

You will not build a toy. You will build the same structure an HFT desk would
ship, using the same disciplines NVIDIA requires of its systems engineers:
RAII for every resource, views instead of raw pointers, atomics with
justified memory orders, custom allocators where `malloc` is too slow, and
reproducible benchmarks. When you have finished, you will be able to look at
any C++ systems codebase - including the ones inside the libraries and
drivers you already use - and explain, line by line, what it does, why it is
safe, and why it is fast.

## Who This Book Is For

You should read this book if:

- You are preparing for a **systems programming interview** - at NVIDIA, at a
  trading firm, or anywhere the questions involve pointers, memory, atomics,
  and caches.
- You can write C++ that compiles, but you suspect your mental model of the
  language and the machine has holes - and you want those holes filled from
  first principles, not with folklore.
- You have written a lock-free queue, seen it produce garbage, and had no
  idea whether the bug was in your memory ordering, your ABA handling, or
  your cache-line padding.
- You write CUDA but treat the driver, the streams, and the memory
  management as a magic box - and you want to understand the systems layer
  underneath the kernels.
- You ship software whose performance budget is measured in nanoseconds and
  whose correctness budget is zero.

You do not need to know C++20 already - but you need to be willing to sit
with the object model and the memory model. This book does not hand-wave
either one. Every term is defined when it first appears; every primitive is
described before it is used; every number comes with the reasoning behind it.

## The Structure

The book is organised into six parts:

**Part I - Modern C++ Foundations** (Chapters 1-3) covers the abstract
machine and undefined behavior, value semantics and object lifetimes, and
move semantics with RAII. Everything else in the book is an application of
these three chapters; read them carefully.

**Part II - Memory Safety by Construction** (Chapters 4-6) builds the safety
layer: the ownership ladder from raw pointers to smart pointers, bounds
safety with `std::span` and `std::string_view`, and error handling without
exceptions - because exceptions are turned off in most production HFT and
CUDA code.

**Part III - Concurrency & The Memory Model** (Chapters 7-9) is the heart of
the book: the C++ memory model, happens-before, atomics and memory ordering,
then locks and lock-free primitives, and finally the lock-free data
structures - SPSC queues, MPMC queues, seqlocks - that the capstone builds
on.

**Part IV - Performance & Low-Latency Systems** (Chapters 10-12) covers the
machine: the cache hierarchy and data-oriented design, memory management at
scale (custom allocators, NUMA, huge pages), and low-latency I/O with mmap,
epoll, io_uring and kernel bypass.

**Part V - NVIDIA Systems Programming** (Chapters 13-14) turns to the GPU:
CUDA from a systems perspective - the driver API, streams, pinned and
unified memory, virtual memory management - plus CUDA Graphs and the NVIDIA
tools ecosystem (NVTX, Nsight, Sanitizer).

**Part VI - The Interview & The Capstone** (Chapters 15-16) closes the loop:
the interview playbook of mental models and whiteboarding patterns, and the
capstone order book that uses every tool from the previous five parts.

## A Note on Platforms

Most of the code in this book is portable C++20/23 and runs anywhere. The
I/O chapters (12) and parts of the performance chapters (10-11) target Linux,
because that is where low-latency trading happens; the NVIDIA chapters (13-14)
require the CUDA toolkit and an NVIDIA GPU, and the cloud providers give away
enough free compute to follow along. Where code is platform-specific, the
book says so explicitly and explains the portable alternative.

The machine this book assumes as its running example is a modern Linux x86-64
server (a 2-3 GHz Skylake-or-newer Xeon or AMD EPYC, 64-byte cache lines, a
40+ Gb/s network) with an NVIDIA GPU for Part V. The numbers differ between
generations, but the structure - and the reasoning - does not.

Welcome. Let's build the model, and then let's build the machine.
