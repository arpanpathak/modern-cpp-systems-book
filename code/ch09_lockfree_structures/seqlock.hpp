// ─────────────────────────────────────────────────────────────────────────────
// seqlock.hpp - Chapter 9: a seqlock for a copyable payload.
//
// Readers are lock-free and wait-free; the writer is exclusive (guard with a
// mutex if writers can collide). T must be trivially copyable.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <atomic>
#include <cstddef>

template <typename T>
class SeqLock
{
public:
    // Construct with a consistent initial payload. IMPORTANT: a
    // zero-initialized multi-field payload may violate the application's
    // invariants (e.g. "ask == bid + 1") and be mistaken for a torn read.
    explicit SeqLock(const T& initial = T{}) noexcept : data_(initial) {}

    // --- Writer: exclusive; guard with a mutex if writers can collide ------
    void write(const T& value) noexcept
    {
        seq_.fetch_add(1, std::memory_order_acq_rel);   // odd: writing
        data_ = value;                                  // plain write
        seq_.fetch_add(1, std::memory_order_release);   // even: done
    }

    // --- Reader: optimistic, never blocks -----------------------------------
    T read() const noexcept
    {
        T copy;
        std::size_t s1, s2;
        do
        {
            s1 = seq_.load(std::memory_order_acquire);   // sample BEFORE
            copy = data_;                                // plain read
            s2 = seq_.load(std::memory_order_acquire);   // sample AFTER
            // Consistent iff: no wrap (s1 == s2) and not mid-write (!(s1&1)).
        } while (s1 != s2 || (s1 & 1));
        return copy;
    }

private:
    alignas(64) std::atomic<std::size_t> seq_{0};
    alignas(64) T data_{};
};
