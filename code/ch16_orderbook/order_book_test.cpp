// ─────────────────────────────────────────────────────────────────────────────
// order_book_test.cpp - Chapter 16: correctness tests for the order book.
//
// Build: clang++ -std=c++20 -O2 order_book_test.cpp -o order_book_test
// Run:   ./order_book_test       (asserts; silent exit = all green)
// Race-check: (single matching thread by design - no shared state)
// ─────────────────────────────────────────────────────────────────────────────
#include "order_book.hpp"
#include <cstdio>
#include <memory>

// A tiny test harness: count failures, report at the end.
static int g_failures = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond))                                                       \
        {                                                                  \
            std::printf("FAIL: %s (line %d)\n", msg, __LINE__);            \
            ++g_failures;                                                  \
        }                                                                  \
    } while (0)

int main()
{
    // The book is ~8 MB of preallocated state: heap-allocate it (Ch. 11).
    auto book = std::make_unique<OrderBook>();

    // --- Test 1: empty book has no best prices ------------------------------
    CHECK(book->best_bid() == OrderBook::kNone, "no best bid when empty");
    CHECK(book->best_ask() == OrderBook::kNone, "no best ask when empty");

    // --- Test 2: resting orders form a spread -------------------------------
    book->add(1, 0, 100, 50);            // bid 50 @ 100
    book->add(2, 1, 120, 60);            // ask 60 @ 120
    CHECK(book->best_bid() == 100, "best bid = 100");
    CHECK(book->best_ask() == 120, "best ask = 120");
    CHECK(book->spread()  == 20,  "spread = 20");
    CHECK(book->trades()  == 0,   "no trades yet");

    // --- Test 3: a crossing bid trades at the ask price, FIFO ---------------
    book->add(3, 0, 150, 30);            // bid 30 @ 150 CROSSES the ask 120
    CHECK(book->trades() == 30, "30 traded");
    CHECK(book->last_trade() == 120, "trade price = 120 (the resting ask)");
    CHECK(book->best_ask() == 120, "ask partially filled: still 30 @ 120");
    // The bid was FULLY filled (30 vs the ask's 60) - nothing rests.
    // The crossing bid was fully filled; the test-2 bid (50 @ 100)
    // still rests - so the best bid is unchanged.
    CHECK(book->best_bid() == 100, "test-2 bid still the best bid");

    // --- Test 4: price-time priority at the same price ----------------------
    book->add(4, 1, 120, 40);            // second ask at 120 (behind id=2)
    book->add(5, 0, 200, 100);           // big bid crosses everything
    CHECK(book->trades() == 100, "30 + 30 + 40 = 100 traded total");
    CHECK(book->best_ask() == OrderBook::kNone, "all asks consumed");
    CHECK(book->best_bid() == 200, "bid remainder (30) rests at 200");

    // --- Test 5: cancel removes quantity and updates the book ---------------
    const std::int64_t cancelled = book->cancel(5);   // the resting bid
    CHECK(cancelled == 30, "cancel returns the order's remaining quantity");
    CHECK(book->best_bid() == 100, "test-2 bid still resting after cancel");
    CHECK(book->cancel(999) == 0, "cancelling an unknown id is a no-op");

    // --- Test 6: pool reuse (Ch. 11) - add/cancel cycles stay bounded --------
    // NOTE: ids must be UNIQUE and not reuse live ids (a real feed guarantees
    // this; the id table is open addressing, so duplicates would corrupt it).
    for (int i = 10000; i < 20000; ++i)
    {
        book->add(i, 0, 1000 + i % 100, 1);
        book->cancel(i);
    }
    CHECK(book->best_bid() == 100, "only the test-2 bid remains");

    // --- Test 7: deep FIFO (price-time) ordering -----------------------------
    book->add(101, 1, 500, 10);          // ask A (first)
    book->add(102, 1, 500, 10);          // ask B (second)
    book->add(103, 0, 600, 15);          // bid crosses 15 of the 20 ask qty
    // FIFO: A's 10 fills first, then 5 of B's. A is fully gone.
    CHECK(book->best_ask() == 500, "level still exists");
    CHECK(book->trades() == 115, "100 earlier + 10 (A) + 5 (B) = 115");

    std::printf(g_failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURES\n",
                g_failures);
    return g_failures == 0 ? 0 : 1;
}
