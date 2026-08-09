# Chapter 16: Capstone — The Lock-Free Order Book

> *"Every tool in this book is here. The pool, the ladder, the SPSC feed,
> the harness - and no locks, because the hot path belongs to one thread
> and one thread only."*

This is the chapter the book has been building toward. The capstone is a
**lock-free order book / matching engine** - the structure at the heart of
every trading system - assembled entirely from the tools of the previous
fifteen chapters: the **price ladder** (Chapter 10's data-oriented design),
the **preallocated pool** with its index free list (Chapter 11), the
**SPSC ring** for the market-data feed (Chapter 9), the **id table** that
makes cancels O(1) without a single allocation (Chapters 5 and 11), and the
**benchmark harness** (Chapter 15) that turns "fast" into a number. The
design is also the interview answer to "how would you build a matching
engine?" - and the code, like every companion in this book, compiles,
runs, and is verified by tests.

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch16_orderbook/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch16_orderbook) in the repository.

## 16.1 The Design, In One Picture

![The capstone: market data flows through an SPSC ring into a single matching thread; the order book is a price-indexed ladder over a preallocated pool with an id->slot table; trades stream out; no locks anywhere on the hot path](../../assets/ch16_order_book.svg)

The diagram encodes the entire architecture - and the entire interview
answer:

1. **One matching thread.** The book is single-writer. This is not a
   limitation; it is the *design*. The matching engine never contends with
   itself, so it needs no locks - and the whole pipeline is engineered to
   feed it without sharing. (Chapters 8-9's lesson, applied.)
2. **The feed is an SPSC ring** (Chapter 9). A producer thread (the market
   data decoder, Chapter 12's I/O stack) pushes `add`/`cancel` messages;
   the matching thread drains them. One release store, one acquire load,
   zero locks, and the happens-before edge is the entire contract.
3. **The ladder is a fixed array indexed by price** (Chapter 10's
   data-oriented design). A bid at price P lives at level `P - kMinPrice`:
   O(1) lookup, contiguous memory, prefetch-friendly. Each level is a FIFO
   (price-time priority) built from pool slots.
4. **Orders live in a preallocated pool** (Chapter 11). 65,536 slots,
   allocated once, with an index free list. "New order" = pop an index;
   "order gone" = push it back. No `malloc`, no ABA, no fragmentation -
   and no reclamation problem, because addresses never return to the OS.
5. **Cancels are O(1) via an id→slot table** (fixed-size open addressing,
   Chapter 11's no-alloc rule). The exchange's id space is unique by
   contract; the book asserts it in debug builds so a misbehaving feed
   aborts instead of corrupting live state.

The full `order_book.hpp` is in the companion (every line commented). The
hot-path shape - the part to hold in your head - is `add()`:

```cpp
// demo: the capstone's add(), condensed (full version in the companion)
std::int64_t add(std::int64_t id, std::uint8_t side,
                 std::int64_t price, std::int64_t qty)
{
    std::int64_t remaining = qty;
    if (side == kBid)                                  // a bid crosses...
    {
        while (remaining > 0 && best_ask_ != kNone && best_ask_ <= price)
        {
            remaining = trade_against_level(best_ask_, remaining);
            if (qty_[best_ask_] == 0)                  // level drained:
            {
                best_ask_ = find_next_ask(best_ask_);  // recompute best
            }
        }
        if (remaining > 0)
        {
            rest(id, side, price, remaining);          // the remainder rests
        }
    }
    // ... the ask branch mirrors this (full code in order_book.hpp) ...
    return remaining;                                  // unfilled quantity
}
```

Three details make it production-shaped, not toy-shaped:

- **Price-time priority is structural.** The FIFO per level is a linked
  list threaded through pool slots; matching always consumes from the
  *front*, so earlier orders at a price fill first - exactly what an
  exchange's rules require, for free.
- **Best-price tracking is incremental.** `best_bid_`/`best_ask_` update on
  rest and on cancel; only when the current best *empties* does the book
  scan for the next non-empty level (amortized O(range) over the life of
  the book).
- **The remainder semantics match reality.** `add()` returns the unfilled
  quantity - 0 for a fully-filled order, positive for a resting one. The
  caller (the exchange gateway) knows exactly what happened, with no
  out-parameters and no exceptions (Chapter 6's style).

## 16.2 The Feed: Chapter 9's SPSC Ring, Carrying Orders

The companion's `benchmark.cpp` wires the full pipeline: a producer thread
pushes `FeedMsg` records (add/cancel pairs) into the ring; the matching
thread drains and applies them. The message is a plain aggregate - Chapter
5's value semantics in action:

```cpp
// demo: the capstone's feed message (a value type, by design)
struct FeedMsg
{
    std::uint8_t  type  = 0;   // 0 = add, 1 = cancel
    std::uint8_t  side  = 0;   // 0 = bid, 1 = ask
    std::int64_t  id    = 0;
    std::int64_t  price = 0;   // integer ticks
    std::int64_t  qty   = 0;
};
```

The pipeline's correctness argument is the book's own thesis, restated:
**name every shared location and its happens-before edge.** The ring's
indices are single-writer; the slot data flows across exactly one
release-store/acquire-load pair (Chapter 9's analysis); the book itself is
never shared. The only other cross-thread object is the `applied` counter
in the benchmark - a plain `int64_t` written only by the matching thread
and read only after `join()`, which is a happens-before edge all by itself
(thread termination). There is not a mutex in the program.

## 16.3 The Tests: Why We Verified

The companion's `order_book_test.cpp` runs seven test groups covering the
book's contract: empty-book behavior, spread formation, crossing at the
resting price, **price-time priority at one price** (two asks at the same
price must fill oldest-first), cancel semantics (quantity returned, best
price refreshed), pool reuse over 10,000 add/cancel cycles, and a deep-FIFO
cross. The tests exist because they caught real bugs while writing this
chapter - a cancel that left `best_bid_` pointing at an emptied level, and
a duplicate-id feed that corrupted the open-addressing table. Both are now
fixed *and* guarded (the cancel recomputes the best; the book asserts
against duplicate rests). That loop - write the invariant as a test, watch
it fail, fix the code, watch it pass - is the entire discipline of Chapters
1 and 15, applied to the capstone.

## 16.4 The Benchmark: What the Number Says

The companion's `benchmark.cpp` (built on Chapter 15's harness) measures
three paths:

| Path | What it measures | What it tells you |
|---|---|---|
| `book: add (crossing, no rest)` | a fully-matched order: ladder walk + FIFO match | the pure matching floor |
| `book: add + cancel (resting)` | pool alloc + insert + remove + pool free | the id-table cost (the hot path's real tax) |
| `feed path: ring -> book (e2e)` | producer → SPSC ring → matching thread → book | the full handoff, including the drain loop |

The numbers on *your* machine are the point - the harness reports ns/op
with `steady_clock`, warmup, and a fixed window, and Chapter 10's
reproducibility rule says the machine and flags must ride along with every
number. On the machine this book was verified on (a 2020-era MacBook,
`clang++ -std=c++20 -O2`), the crossing path lands around 60 ns/op and the
resting path around 180 ns/op; on dedicated HFT hardware with the id-table
size tuned to fit L2, the same code lands far lower. **Do not quote the
book's numbers; produce your own with the harness** - that sentence is the
interview answer to "how do you know it's fast?"

The honest engineering note the benchmark also teaches: the resting path is
slower because the 4 MB id table lives far from the hot ladder - a
cache-hierarchy lesson (Chapter 10) in action. Real trading systems shrink
the table, place it beside the ladder, or give up per-order cancellation
lookups at the far end. The capstone chooses the *simple correct* version
and measures it; optimizing further is exactly the loop of Chapter 15.

## 16.5 What the Capstone Proves

Run the tests, run the benchmark, then read the whole thing once more. What
you have is not a toy: it is the production shape of a matching engine,
built from fifteen chapters of verified primitives, with every design
decision traceable to a chapter and a reason:

- **No locks** - one matching thread + an SPSC feed (Ch. 7-9).
- **No allocation in the hot path** - the pool and the id table (Ch. 11).
- **Cache-shaped** - the price-indexed ladder, contiguous and
  prefetch-friendly (Ch. 10).
- **Bounds and ownership by construction** - fixed arrays, spans, RAII
  everywhere (Ch. 1-6).
- **Measured, not claimed** - the Chapter 15 harness, with the machine
  attached (Ch. 10, 15).

That is the entire book in one paragraph - and it is the answer to the
interview question that started it all: *"can you build a fast, correct,
memory-safe C++ system?"*

## Summary

- The capstone is a **lock-free order book**: one matching thread, an SPSC
  feed, a price-indexed ladder, a preallocated order pool, and an id→slot
  table - no locks, no malloc, no ABA on the hot path.
- **Price-time priority is structural** (per-level FIFO), **best-price
  tracking is incremental**, and **remainder semantics match reality**.
- The **SPSC feed** (Chapter 9) carries `FeedMsg` value types; the
  correctness argument is the book's own: name every shared location and
  its happens-before edge.
- **The tests caught real bugs** (cancel vs. best-price, duplicate ids vs.
  the open-addressing table) - the invariant-first loop of Chapters 1 and
  15, applied.
- **The benchmark** (Chapter 15's harness) measures crossing, resting, and
  feed paths; the numbers are yours to reproduce, not ours to quote.
- The capstone is the whole book in one structure: correct, cache-shaped,
  allocation-free, lock-free, and measured.

**Next:** the epilogue looks forward - where the discipline of this book
goes from here.
