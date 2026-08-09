// ─────────────────────────────────────────────────────────────────────────────
// mpmc_ring.hpp - Chapter 9: bounded multi-producer, single-consumer ring.
//
// Producers CAS the write index to CLAIM a slot; the slot write is then
// private to the claiming producer. The consumer reads a per-slot "filled"
// flag with acquire before reading the payload.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <atomic>
#include <cstddef>
#include <utility>

template <typename T, std::size_t Capacity>
class MPSCRing   // multi-producer, single-consumer ring (the common case)
{
    static_assert((Capacity & (Capacity - 1)) == 0, "power of two");

public:
    bool push(T value) noexcept
    {
        // CAS the write index forward, claiming OUR slot. On failure,
        // `expected` is reloaded with the current value and we retry.
        std::size_t expected = write_.load(std::memory_order_relaxed);
        std::size_t slot;
        do
        {
            slot = expected & kMask;
            // Full if the consumer hasn't released this slot yet (one
            // full lap behind). Compare indices, not pointers: no ABA.
            if (expected - read_.load(std::memory_order_relaxed) >= Capacity)
            {
                return false;
            }
        } while (!write_.compare_exchange_weak(
                     expected, expected + 1,
                     std::memory_order_acq_rel,   // claim (RMW: needs acq_rel)
                     std::memory_order_relaxed));

        // The slot is OURS: only we write it for this lap. No race.
        slots_[slot] = std::move(value);
        // Publish this slot's "filled" state. The consumer checks this
        // flag with acquire; the release store publishes our data.
        filled_[slot].store(1, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept
    {
        const std::size_t rd = read_.load(std::memory_order_relaxed);
        const std::size_t slot = rd & kMask;
        if (filled_[slot].load(std::memory_order_acquire) == 0)
        {
            return false;             // slot not yet filled: empty
        }
        out = std::move(slots_[slot]);
        filled_[slot].store(0, std::memory_order_relaxed);   // release slot
        read_.store(rd + 1, std::memory_order_relaxed);
        return true;
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    alignas(64) std::atomic<std::size_t> write_{0};
    char pad1_[64 - sizeof(std::atomic<std::size_t>)];
    alignas(64) std::atomic<std::size_t> read_{0};
    char pad2_[64 - sizeof(std::atomic<std::size_t>)];

    alignas(64) T                 slots_[Capacity];
    std::atomic<unsigned char>    filled_[Capacity];  // per-slot "ready"
};
