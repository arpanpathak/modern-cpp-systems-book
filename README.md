# Modern C++ Memory-Safe Systems Programming

> A comprehensive, no-fluff guide to writing **fast, concurrent, memory-safe
> C++ systems software** from first principles: the C++ object model and
> memory model, ownership and RAII, lock-free data structures, low-latency
> I/O, NVIDIA CUDA systems programming - all wrapped around a complete
> **lock-free order book** capstone, and tuned for the **NVIDIA systems
> programming interview and the HFT interview**.

<div align="center">

[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white&style=for-the-badge)](https://en.cppreference.com/w/cpp/20)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white&style=for-the-badge)](https://en.cppreference.com/w/cpp/23)
[![NVIDIA CUDA](https://img.shields.io/badge/CUDA-12.x-76B900?logo=nvidia&logoColor=white&style=for-the-badge)](https://developer.nvidia.com/cuda-toolkit)
[![Linux](https://img.shields.io/badge/Linux-x86__64--aarch64-FCC624?logo=linux&logoColor=black&style=for-the-badge)](https://www.kernel.org/)

[![mdBook](https://img.shields.io/badge/mdBook-v0.5.x-3B7DD8?logo=rust&logoColor=white)](https://rust-lang.github.io/mdBook/)
[![GitHub Pages](https://img.shields.io/github/deployments/arpanpathak/modern-cpp-systems-book/github-pages?label=GitHub%20Pages&logo=githubpages&logoColor=white)](https://arpanpathak.github.io/modern-cpp-systems-book/)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](https://opensource.org/licenses/MIT)
[![Contributor Covenant](https://img.shields.io/badge/Contributor%20Covenant-2.1-4baaaa.svg)](CODE_OF_CONDUCT.md)

</div>

## Read the book

**https://arpanpathak.github.io/modern-cpp-systems-book/**

## What is inside

- **Part I - Modern C++ Foundations** (Chapters 1-3): the abstract machine and
  undefined behavior, value semantics and object lifetimes, move semantics and
  RAII - the three ideas that make every other chapter possible.
- **Part II - Memory Safety by Construction** (Chapters 4-6): the ownership
  ladder from raw pointers to smart pointers, bounds safety with
  `std::span`/`std::string_view`/ranges, and error handling without
  exceptions (`std::expected`, `std::variant`, error codes).
- **Part III - Concurrency & The Memory Model** (Chapters 7-9): the C++
  memory model, happens-before and races, atomics and memory ordering,
  mutexes and spinlocks, and lock-free data structures - SPSC queues, MPMC
  queues, seqlocks - the heart of any HFT system.
- **Part IV - Performance & Low-Latency Systems** (Chapters 10-12): the cache
  hierarchy and data-oriented design, custom allocators/NUMA/huge pages, and
  low-latency I/O with mmap, epoll, io_uring and kernel bypass.
- **Part V - NVIDIA Systems Programming** (Chapters 13-14): CUDA from a
  systems perspective - the driver API, streams, pinned and unified memory,
  virtual memory management - plus CUDA Graphs, multi-stream pipelines and
  the NVIDIA tools ecosystem (NVTX, Nsight).
- **Part VI - The Interview & The Capstone** (Chapters 15-16): the interview
  playbook of mental models and whiteboarding patterns, and the capstone: a
  complete lock-free order book / matching engine built from the primitives
  of the earlier chapters.

Plus a foreword, an epilogue, and three appendices (C++ systems API
reference, latency & notation reference, recommended reading & tools).

## Highlights

- Every concept explained from first principles; every primitive (type,
  function, API call, memory order) defined before use.
- Every code block fully commented, with the reasoning for each design
  decision - the same discipline expected in an HFT or NVIDIA code review.
- A complete capstone: a **lock-free order book** with SPSC market-data
  ingestion, a lock-free order queue, a priority-queue price ladder, and a
  nanosecond benchmark harness.
- 2D and 3D SVG diagrams for every chapter: the abstract machine, the
  ownership ladder, happens-before graphs, cache hierarchies, ring buffers,
  CUDA stream timelines, order-book price ladders.
- A Night Owl inspired dark theme (bluish-black, easy on the eyes) with full
  support for printing.

## Repository layout

```
modern-cpp-systems-book/
├── LICENSE                      # MIT license
├── CODE_OF_CONDUCT.md           # Contributor Covenant 2.1
├── CONTRIBUTING.md              # How to contribute (read this first)
├── SECURITY.md                  # How to report vulnerabilities
├── CODING_STANDARDS.md          # The book's constitution
├── .github/workflows/
│   └── deploy-pages.yml         # GitHub Actions -> GitHub Pages
├── book/
│   ├── book.toml                # mdBook configuration
│   ├── custom.css               # Night Owl dark theme
│   └── src/                     # Markdown source of the book
└── code/                        # Buildable companions, one per chapter
```

## Building locally

Requires [mdBook](https://rust-lang.github.io/mdBook/) v0.5.x:

```bash
mdbook build book       # compile to book/book/
mdbook serve book       # live preview at http://localhost:3000
```

The C++ companions need a C++20 compiler (`clang++` or `g++` 11+); the CUDA
companions need the CUDA Toolkit 12.x and an NVIDIA GPU or a cloud instance.

## Contributing

Corrections, clarifications and missing concepts are all welcome. Please read
[CONTRIBUTING.md](CONTRIBUTING.md) and
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) first. If you find a bug in a data
structure, a formula, or a number, open an issue - the book is a living
document.

## License

MIT. See [LICENSE](LICENSE) for details.
