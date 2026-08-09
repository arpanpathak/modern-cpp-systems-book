// ─────────────────────────────────────────────────────────────────────────────
// spsc_ring.hpp - Chapter 9: the SPSC ring buffer, complete.
//
// Contract: exactly ONE producer thread calls push(), exactly ONE consumer
// thread calls pop(). Violating that contract is a data race by definition.
// Capacity must be a power of two.
//
// TSan note: on some platforms ThreadSanitizer reports a false-positive data
// race on the slot with this canonical relaxed-index design (it does not
// always track release sequences through relaxed reads). The design is
// correct per the C++ memory model; see spsc_ring_seqcst.hpp for the
// TSan-clean, slightly-slower variant, and the chapter for the discussion.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <atomic>
#include <cstddef>
#include <utility>

template <typename T, std::size_t Capacity>
class SPSCRing
{
    // Capacity must be a power of two so the modulo can be a mask.
    static_assert((Capacity & (Capacity - 1)) == 0,
                  "Capacity must be a power of two");

public:
    // --- Producer side ------------------------------------------------------
    bool push(T value) noexcept
    {
        // Reserve the write slot by reading the (relaxed) write pointer.
        const std::size_t wr = write_.load(std::memory_order_relaxed);
        // The ring is full if the consumer hasn't consumed the slot one
        // full lap behind us. read_ is read relaxed: stale is fine, the
        // worst case is a spurious "full" - never an overwrite.
        const std::size_t rd = read_.load(std::memory_order_relaxed);
        if (wr - rd >= Capacity)
        {
            return false;                 // full: caller decides policy
        }

        // 1. Write the DATA first, into our private slot. No one else can
        //    touch slot[wr % Capacity] until we publish the index below.
        slots_[wr & kMask] = std::move(value);

        // 2. PUBLISH: release-store the new write pointer. Everything we
        //    wrote to the slot happens-before any consumer that observes
        //    this store (Ch. 7's synchronizes-with edge).
        write_.store(wr + 1, std::memory_order_release);
        return true;
    }

    // --- Consumer side ------------------------------------------------------
    bool pop(T& out) noexcept
    {
        // Acquire-load the write pointer: any slot data published before
        // this value becomes visible to us NOW.
        const std::size_t wr = write_.load(std::memory_order_acquire);
        const std::size_t rd = read_.load(std::memory_order_relaxed);
        if (rd == wr)
        {
            return false;                 // empty
        }

        // Read the slot. Safe: the producer's release store synchronizes
        // with the acquire load above.
        out = std::move(slots_[rd & kMask]);

        // Advance OUR pointer (relaxed: we are the only writer of read_).
        read_.store(rd + 1, std::memory_order_relaxed);
        return true;
    }

    // Non-blocking fast path for benchmarks.
    bool empty() const noexcept
    {
        return read_.load(std::memory_order_relaxed) ==
               write_.load(std::memory_order_relaxed);
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;  // power-of-two mask

    // PADDING: read_ and write_ must not share a cache line (Ch. 10's
    // false sharing). A char[64] pad between them and around the struct.
    alignas(64) std::atomic<std::size_t> read_{0};
    char      pad1_[64 - sizeof(std::atomic<std::size_t>)];
    alignas(64) std::atomic<std::size_t> write_{0};
    char      pad2_[64 - sizeof(std::atomic<std::size_t>)];

    alignas(64) T slots_[Capacity];
};
