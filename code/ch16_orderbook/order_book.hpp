// ─────────────────────────────────────────────────────────────────────────────
// order_book.hpp - Chapter 16: the lock-free order book (the capstone).
//
// Design (every idea from the book, applied):
//   - PRICE LADDER: a fixed array indexed by price (Ch. 10's SoA/data-oriented
//     design): O(1) level lookup, contiguous, prefetch-friendly.
//   - ORDER POOL: preallocated slots + a free list (Ch. 11): no malloc, no
//     ABA, no fragmentation anywhere on the hot path.
//   - FIFO per level: price-time priority; matching consumes from the front.
//   - id -> slot table: fixed-size open addressing (Ch. 11's no-alloc rule).
//   - ONE matching thread: the book itself is single-writer, fed by the SPSC
//     ring (Ch. 9) - the classic HFT design. No locks anywhere.
//
// Prices are integer ticks: price P maps to level (P - kMinPrice).
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cassert>

class OrderBook
{
public:
    // --- Tuning constants (named, per the CODING_STANDARDS) -----------------
    static constexpr std::int64_t kMinPrice  = 0;            // lowest tick
    static constexpr std::int64_t kLevels    = 1 << 12;      // 4096 levels
    static constexpr std::int64_t kMaxOrders = 1 << 16;      // 65536 live
    static constexpr std::int64_t kIdTableSize = 1 << 18;    // 262144
    static constexpr std::int64_t kNone      = -1;           // "no slot/level"

    // A live order, stored in the pool. The linkage (prev/next) builds the
    // FIFO within one price level.
    struct Order
    {
        std::int64_t id    = kNone;
        std::int64_t price = 0;
        std::int64_t qty   = 0;
        std::int64_t prev  = kNone;   // pool index of previous at level
        std::int64_t next  = kNone;   // pool index of next at level
        std::uint8_t side  = 0;       // 0 = bid, 1 = ask
        bool         live  = false;
    };

    // --- Construction: preallocate EVERYTHING (Ch. 11) -----------------------
    OrderBook()
    {
        for (auto& f : first_) f = kNone;
        for (auto& l : last_)  l = kNone;
        for (auto& q : qty_)   q = 0;
        for (auto& e : id_table_) e.id = kNone;   // empty marker
        for (std::int64_t i = 0; i < kMaxOrders; ++i)
        {
            free_next_[i] = i + 1;               // build the free list chain
        }
        free_next_[kMaxOrders - 1] = kNone;
        free_head_ = 0;
    }

    // --- Add a limit order. Returns the UNFILLED quantity (rested) ----------
    // If the order crosses, it trades at price-time priority against the
    // opposite book; the remainder (if any) rests in the ladder.
    std::int64_t add(std::int64_t id, std::uint8_t side,
                     std::int64_t price, std::int64_t qty)
    {
        assert(qty > 0);
        assert(price >= kMinPrice && price < kMinPrice + kLevels);

        std::int64_t remaining = qty;
        if (side == kBid)
        {
            // A bid crosses while the best ask is <= its price.
            while (remaining > 0 && best_ask_ != kNone && best_ask_ <= price)
            {
                remaining = trade_against_level(best_ask_, remaining);
                if (qty_[best_ask_] == 0)
                {
                    best_ask_ = find_next_ask(best_ask_);   // level emptied
                }
            }
            if (remaining > 0)
            {
                rest(id, side, price, remaining);
            }
        }
        else
        {
            // An ask crosses while the best bid is >= its price.
            while (remaining > 0 && best_bid_ != kNone && best_bid_ >= price)
            {
                remaining = trade_against_level(best_bid_, remaining);
                if (qty_[best_bid_] == 0)
                {
                    best_bid_ = find_next_bid(best_bid_);
                }
            }
            if (remaining > 0)
            {
                rest(id, side, price, remaining);
            }
        }
        return remaining;
    }

    // --- Cancel a resting order by id. Returns the cancelled quantity. ------
    std::int64_t cancel(std::int64_t id)
    {
        const std::int64_t slot = id_table_find(id);
        if (slot == kNone)
        {
            return 0;                            // unknown id: nothing to do
        }
        Order& o = orders_[slot];
        const std::int64_t cancelled = o.qty;
        const std::int64_t level = price_to_level(o.price);
        qty_[level] -= o.qty;
        // If this cancel empties the current best level, recompute it -
        // otherwise best_bid_/best_ask_ would point at an empty level.
        if (o.side == kBid)
        {
            if (best_bid_ == o.price && qty_[level] == 0)
            {
                best_bid_ = find_next_bid(level);
            }
        }
        else
        {
            if (best_ask_ == o.price && qty_[level] == 0)
            {
                best_ask_ = find_next_ask(level);
            }
        }
        unlink_and_free(slot);
        return cancelled;
    }

    // --- Market queries ------------------------------------------------------
    std::int64_t best_bid() const noexcept { return best_bid_; }
    std::int64_t best_ask() const noexcept { return best_ask_; }
    std::int64_t spread()  const noexcept
    {
        return (best_bid_ != kNone && best_ask_ != kNone)
                   ? best_ask_ - best_bid_
                   : -1;
    }
    std::int64_t trades()        const noexcept { return trades_; }
    std::int64_t last_trade()    const noexcept { return last_trade_price_; }

private:
    static constexpr std::uint8_t kBid = 0;
    static constexpr std::uint8_t kAsk = 1;

    // --- Level indexing ------------------------------------------------------
    static std::int64_t price_to_level(std::int64_t price) noexcept
    {
        return price - kMinPrice;
    }
    static std::int64_t level_to_price(std::int64_t level) noexcept
    {
        return level + kMinPrice;
    }

    // --- Pool: allocate / free an order slot (Ch. 11's index free list) -----
    std::int64_t alloc_slot()
    {
        assert(free_head_ != kNone);            // pool exhausted
        const std::int64_t slot = free_head_;
        free_head_ = free_next_[slot];
        return slot;
    }

    void free_slot(std::int64_t slot) noexcept
    {
        free_next_[slot] = free_head_;
        free_head_ = slot;
    }

    // --- id -> slot table: fixed-size open addressing (no allocation) -------
    // Linear probing with BACKWARD-SHIFT deletion (tombstone-free).
    static std::size_t hash_id(std::int64_t id) noexcept
    {
        std::uint64_t h = static_cast<std::uint64_t>(id);
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        return static_cast<std::size_t>(h) & (kIdTableSize - 1);
    }

    void id_table_insert(std::int64_t id, std::int64_t slot) noexcept
    {
        std::size_t i = hash_id(id);
        while (id_table_[i].id != kNone)
        {
            i = (i + 1) & (kIdTableSize - 1);   // linear probe
        }
        id_table_[i] = {id, slot};
    }

    std::int64_t id_table_find(std::int64_t id) const noexcept
    {
        std::size_t i = hash_id(id);
        while (id_table_[i].id != kNone)
        {
            if (id_table_[i].id == id)
            {
                return id_table_[i].slot;
            }
            i = (i + 1) & (kIdTableSize - 1);
        }
        return kNone;
    }

    void id_table_remove(std::int64_t id) noexcept
    {
        std::size_t i = hash_id(id);
        while (id_table_[i].id != id)
        {
            i = (i + 1) & (kIdTableSize - 1);   // find it first
        }
        // Backward-shift deletion: move later entries back over the hole
        // so lookups that hashed past it still find them.
        std::size_t j = i;
        for (;;)
        {
            j = (j + 1) & (kIdTableSize - 1);
            if (id_table_[j].id == kNone)
            {
                break;
            }
            const std::size_t home = hash_id(id_table_[j].id);
            if ((j > i && (home <= i || home > j)) ||
                (j < i && (home <= i && home > j)))
            {
                id_table_[i] = id_table_[j];
                i = j;
            }
        }
        id_table_[i].id = kNone;
    }

    // --- Rest an order: append to its level's FIFO, update best ------------
    void rest(std::int64_t id, std::uint8_t side,
              std::int64_t price, std::int64_t qty)
    {
        const std::int64_t slot = alloc_slot();
        Order& o = orders_[slot];
        o = Order{id, price, qty, kNone, kNone, side, true};

        const std::int64_t level = price_to_level(price);
        if (last_[level] == kNone)               // level was empty
        {
            first_[level] = last_[level] = slot;
        }
        else
        {
            orders_[last_[level]].next = slot;
            o.prev = last_[level];
            last_[level] = slot;
        }
        qty_[level] += qty;
        // DUPLICATE-ID GUARD: resting with an id already in the book would
        // corrupt the open-addressing table. The exchange's id space is
        // unique by contract; assert it so a misbehaving feed aborts in
        // debug builds instead of corrupting live state.
        assert(id_table_find(id) == kNone);
        id_table_insert(id, slot);

        // Track the new best (price-time priority: best price only).
        if (side == kBid)
        {
            if (best_bid_ == kNone || price > best_bid_) best_bid_ = price;
        }
        else
        {
            if (best_ask_ == kNone || price < best_ask_) best_ask_ = price;
        }
    }

    // --- Unlink an order from its level and return its slot to the pool -----
    void unlink_and_free(std::int64_t slot) noexcept
    {
        Order& o = orders_[slot];
        const std::int64_t level = price_to_level(o.price);
        if (o.prev != kNone) orders_[o.prev].next = o.next;
        else                 first_[level] = o.next;
        if (o.next != kNone) orders_[o.next].prev = o.prev;
        else                 last_[level] = o.prev;
        id_table_remove(o.id);
        o.live = false;
        free_slot(slot);
    }

    // --- Match incoming quantity against one level, FIFO (price-time) ------
    std::int64_t trade_against_level(std::int64_t level, std::int64_t remaining)
    {
        while (remaining > 0)
        {
            const std::int64_t slot = first_[level];
            if (slot == kNone)
            {
                break;                           // level drained
            }
            Order& o = orders_[slot];
            const std::int64_t traded = std::min(o.qty, remaining);
            o.qty    -= traded;
            remaining -= traded;
            qty_[level] -= traded;
            trades_      += traded;
            last_trade_price_ = level_to_price(level);
            if (o.qty == 0)
            {
                unlink_and_free(slot);           // fully filled: remove
            }
        }
        return remaining;
    }

    // --- Recompute best levels after one empties (amortized O(range)) --------
    std::int64_t find_next_ask(std::int64_t from) const noexcept
    {
        for (std::int64_t l = from + 1; l < kLevels; ++l)
        {
            if (qty_[l] > 0) return l;
        }
        return kNone;
    }
    std::int64_t find_next_bid(std::int64_t from) const noexcept
    {
        for (std::int64_t l = from - 1; l >= 0; --l)
        {
            if (qty_[l] > 0) return l;
        }
        return kNone;
    }

    // --- State (padded for cache-line isolation, Ch. 10) ---------------------
    struct alignas(64) IdEntry { std::int64_t id = kNone; std::int64_t slot = kNone; };

    std::array<Order, kMaxOrders>    orders_;
    std::array<std::int64_t, kMaxOrders> free_next_;
    std::int64_t free_head_ = kNone;

    // SoA-style ladder arrays (Ch. 10): contiguous, prefetch-friendly.
    alignas(64) std::array<std::int64_t, kLevels>     first_;
    alignas(64) std::array<std::int64_t, kLevels>     last_;
    alignas(64) std::array<std::int64_t, kLevels>     qty_;

    alignas(64) std::array<IdEntry, kIdTableSize>     id_table_;

    alignas(64) std::int64_t best_bid_ = kNone;
    alignas(64) std::int64_t best_ask_ = kNone;
    alignas(64) std::int64_t trades_   = 0;
    std::int64_t last_trade_price_ = kNone;
};
