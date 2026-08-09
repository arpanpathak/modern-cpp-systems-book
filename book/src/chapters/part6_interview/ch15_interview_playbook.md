# Chapter 15: The Interview Playbook — Systems Design & Mental Models

> *"An interviewer is not testing what you know. They are testing whether
> you can derive what you don't know - from models, not memory."*

Every chapter so far built a model: the object model, the memory model, the
cache hierarchy, the allocator, the I/O stack. This chapter turns those
models into interview answers. The thesis: **systems interviews are won by
mental models, not memorized facts** - because every question is a
*derivation* problem in disguise. "Why is my parallel program slow?" is a
derivation from the cache model. "Design a lock-free queue" is a derivation
from the happens-before model. "Should we use a mutex here?" is a derivation
from the cost model. This chapter gives you the four models, the answer
framework, and a catalog of the question shapes with their derivations -
plus the benchmark harness (used by Chapter 16's capstone) that turns
claims into measurements.

## 15.1 The Four Mental Models

The diagram organizes the whole book into four model clusters:

![The four interview mental models: the memory model, the latency ladder, the ownership model, and the systems loop - and the what/why/tradeoff answer framework](../../assets/ch15_interview.svg)

**Model 1 - The memory model (Chapters 1, 7-9).** Every shared location:
who writes it, who reads it, what is the happens-before edge, and is it
ordered? With this model, the classic questions derive themselves:

- *"Why is `std::atomic<int>` slower on ARM?"* - x86's TSO hardware is
  already sequentially consistent for loads/stores, so atomics compile to
  plain `mov`; ARM's weak ordering requires explicit `dmb` barriers.
  Derived from the model, not memorized.
- *"What makes a lock-free queue correct?"* - each index has one writer;
  one release store synchronizes-with one acquire load; everything else is
  transitivity (Chapter 7). If you can name the edge, you can design the
  queue.

**Model 2 - The latency ladder (Chapters 10-12).** The orders of magnitude,
as a *scale* you interpolate from, not a table you recite: register ~0.3 ns,
L1 ~1 ns, L2 ~5 ns, L3 ~25 ns, DRAM ~100 ns, syscall ~1 µs, contended lock
~1-5 µs. The derivations: *"is a mutex too slow here?"* - compare the
critical-section length to the ladder. *"Why is this loop slow?"* - count
DRAM trips. *"How fast could a feed handler be?"* - add the ladder rungs
the data must cross.

**Model 3 - The ownership model (Chapters 2-6).** Who owns it, who frees it,
when, and what does the *signature* say? Derived answers: *"should we take
`T`, `const T&`, or `unique_ptr<T>`?"* - the ownership contract question.
*"How do we prevent leaks and double-frees?"* - RAII + rule of zero +
smart pointers. Every code-review question in the interview is this model.

**Model 4 - The systems loop (Chapters 1, 10, 14).** Hypothesis → measure →
fix → re-measure, with sanitizers before profilers and profilers before
intuition. Derived answers: *"how would you debug a 2x slowdown?"* - measure
first (Chapter 10's rules), then hypothesize from the ladder, then fix,
then re-measure. The interview's "tell me about a hard bug" question is
graded on whether your story *contains* this loop.

## 15.2 The Answer Framework: What / Why / Tradeoff

Every answer, whatever the question, follows the same three beats - and
saying the third beat *before being asked* is what signals systems
thinking:

1. **What does it do?** The mechanism, precisely. (No vague "it makes things
   faster".)
2. **Why is it designed this way?** The derivation from first principles -
   the constraint that produced the design. (The memory model produced
   acquire/release; the launch tax produced CUDA graphs; the DRAM gap
   produced caches.)
3. **What does it cost, and when does it lose?** The tradeoff - every tool
   in this book has one: mutexes lose at contention, lock-free loses at
   complexity, pools lose at flexibility, seq_cst loses on ARM, graphs lose
   at one-shot pipelines. Naming the tradeoff unprompted is the strongest
   signal an interviewer can get.

Practice format: for every chapter's headline tool, write the three beats
in one minute each. By the time you have done the sixteen chapters, the
answers are derivations, not rehearsals.

## 15.3 The Question Catalog (with Derivations)

The shapes repeat across NVIDIA, HFT, and general systems interviews:

| Question shape | Derivation | Chapter(s) |
|---|---|---|
| "What happens when this code runs?" | Follow the object model: lifetimes, value categories, UB rules | 1-2 |
| "Design a lock-free queue" | SPSC (one writer per index) → MPMC (CAS the claim); name the HB edge; bounded avoids ABA | 7-9 |
| "Mutex or lock-free?" | Cost ladder: ~20 ns vs ~1-5 µs contended; contention profile decides | 8 |
| "Why is my parallel code slow?" | False sharing, allocation in the loop, random access - then *measure* | 10-11 |
| "Design a low-latency data path" | Pin a core, pool memory, SPSC feed, zero-copy I/O, batch | 9-12 |
| "How do you manage GPU memory?" | RAII DeviceBuffer, pools, streams, graphs; driver vs runtime | 13-14 |
| "How do you debug X?" | Sanitizers first, profilers second, intuition last | 1, 10, 14 |
| "What are the costs of X?" | The tradeoff beat - always volunteered | everywhere |

The meta-answer for every row: **state the model, derive the answer, name
the tradeoff.** Interviewers hear "I memorized this" and "I understand
this" differently in about two sentences.

## 15.4 The Benchmark Harness: Claims Become Measurements

Chapter 10 promised reproducible measurement; Chapter 16's capstone needs
it. The harness below is the minimal-but-honest version - and it is the
same shape as the ones used in production:

```cpp
// demo/bench.hpp - the benchmark harness used by the capstone
#pragma once
#include <chrono>
#include <cstdio>

// Calibrated iteration count: run until we have enough samples that OS
// noise is averaged out, with a warm-up pass to settle caches and TLB.
template <typename Fn>
void bench(const char* name, int warmup_ms, int measure_ms, Fn fn)
{
    // Warm-up: caches, page tables, branch predictors settle here.
    const auto t0 = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t0).count() < warmup_ms)
    {
        fn();
    }

    // Measure: count iterations in a fixed wall-clock window.
    std::int64_t iters = 0;
    const auto t1 = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t1).count() < measure_ms)
    {
        fn();
        ++iters;
    }
    const double ns_per_op = static_cast<double>(measure_ms) * 1e6 / iters;
    std::printf("%-32s %8.1f ns/op  (%lld ops)\n", name, ns_per_op,
                static_cast<long long>(iters));
}
```

The rules embedded in the harness are Chapter 10's, made executable:
`steady_clock` (no wall-clock jumps), a warm-up window (settle caches), a
fixed measurement window (average out noise), and the report line that
always accompanies the number. Chapter 16's capstone uses exactly this
harness to answer "how many orders per second can this book process?" -
and the answer is a *measured* number with the machine and flags attached
(the reproducibility rule of Chapter 10 and the CODING_STANDARDS).

## 15.5 The Day-Before Checklist

The final prep is not more facts; it is the calibration of the four models:

1. **Write the latency ladder from memory** (register → L1 → L2 → L3 →
   DRAM → syscall → lock). If you can write it, you can interpolate any
   performance question.
2. **Write the ownership ladder** (raw → unique → shared → views →
   containers) and one line on when each is right.
3. **Draw the happens-before diagram** (release store → acquire load →
   visible data) from memory, and the SPSC ring's one-writer-per-index
   invariant.
4. **Pick your best bug story** and check it against the systems loop:
   hypothesis, measurement, fix, re-measurement - no skipped beats.
5. **Know the what/why/tradeoff of the capstone** (Chapter 16) cold -
   because "tell me about something you built" is where the interview
   actually goes deepest, and the capstone is the thing you built.

## Summary

- Systems interviews test **derivation from models**, not recall of facts.
- Four models cover the book: **memory model** (HB edges), **latency
  ladder** (orders of magnitude), **ownership model** (who frees what),
  **systems loop** (measure, fix, re-measure).
- The answer framework: **what / why / tradeoff** - volunteer the tradeoff
  before being asked.
- The **benchmark harness** turns claims into measurements; use it for
  every performance claim you make in the interview.
- The day-before checklist calibrates the four models, not the trivia.

**Next:** Chapter 16 builds the capstone - the lock-free order book that
uses every tool in this book, and the benchmark that proves it.
