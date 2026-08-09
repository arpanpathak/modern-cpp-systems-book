# Epilogue — The Road Ahead

The book opened with a promise: that C++ systems programming - fast,
concurrent, memory-safe - is learnable from first principles, and that the
same principles power the NVIDIA driver stack and the HFT matching engine
alike. Sixteen chapters later, the promise has a shape. You have built the
abstract machine, the memory model, the cache hierarchy, the allocator, the
I/O stack, the CUDA systems layer, and a complete lock-free order book -
each one verified, each one measured, each one built from primitives you
can now define from memory.

## What You Now Know (and Can Derive)

The real inventory is not the topics; it is the **derivations**. You can
now answer, from models rather than memory:

- *Why* a data race is undefined behavior, and *how* happens-before repairs
  it (Chapters 1, 7).
- *Why* a lock-free queue is correct, and *what* its one release/acquire
  edge protects (Chapter 9).
- *Why* SoA beats AoS for one-field loops, and *how* false sharing eats
  correct programs (Chapter 10).
- *Why* the hot path never allocates, and *how* pools make that true
  (Chapter 11).
- *Why* launch overhead is a real tax, and *how* CUDA graphs pay it once
  (Chapters 13-14).
- *How* to take any systems question and walk it through the
  what/why/tradeoff framework (Chapter 15).

That last one is the skill the interviews test. The book's thesis - stated
in the foreword and proven by the capstone - is that **fast and safe are
not in tension in modern C++; they are the same discipline applied to
different layers of the machine.**

## Where the Discipline Goes From Here

Every chapter ends with the same implicit instruction: *apply this to
something real*. The natural next steps, in order of leverage:

1. **Rewrite something you maintain** with the ownership ladder (Chapter 4)
   and views (Chapter 5). The highest-leverage refactor in this book is
   replacing `(T*, size_t)` with `std::span`.
2. **Take a lock-protected structure in your codebase and ask**: is it
   hot? If yes, measure it (Chapter 15's harness), then consider the SPSC
   or seqlock shape (Chapter 9) - only where the contention profile
   justifies it (Chapter 8's decision procedure).
3. **Run the sanitizer discipline on everything** (Chapters 1, 7): ASan +
   UBSan in CI, TSan in a nightly stress job. The bugs it finds are the
   ones interviews ask about.
4. **Build the next capstone**: the capstone order book proves the pattern;
   extend it - a real network feed (Chapter 12), a CUDA-accelerated
   risk check (Chapters 13-14), or a replay harness that validates the
   book against recorded exchange data (Chapter 12's mmap).
5. **Teach it.** The strongest test of a model is explaining it to someone
   else - on a whiteboard, to a mentee, or in the interview itself.

## The Interview, One Last Time

You are in the room. The interviewer asks, "Design a low-latency matching
system." You draw the diagram from Chapter 16: a feed thread pushing into
an SPSC ring; a single matching thread with a price-indexed ladder over a
preallocated pool; an id table for cancels; a benchmark harness with the
machine attached. You name the happens-before edges. You say why there are
no locks and no mallocs. You volunteer the tradeoffs: the id table costs
cache, the single thread caps throughput at one core, the fixed ladder caps
the price range.

Then you say the sentence this book has been practicing: *"Let me show you
the code and the benchmark."*

Good luck - and go build something.
