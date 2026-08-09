// ─────────────────────────────────────────────────────────────────────────────
// spsc_ring_seqcst.hpp - Chapter 9: TSan-clean variant of the SPSC ring.
//
// Identical structure to spsc_ring.hpp, but every atomic operation uses the
// default sequentially-consistent ordering. This is:
//   - still correct (seq_cst implies acquire/release),
//   - TSan-clean on platforms where TSan misses the release sequence,
//   - slightly slower on weakly-ordered hardware (extra barriers).
//
// When the relaxed-index version is correct (it is, per the C++ memory
// model) and you have proven the release/acquire edge on paper, the fast
// version is the one to ship; keep this one for tooling validation and as
// the "belt and suspenders" fallback.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <atomic>
#include <cstddef>
#include <utility>

template <typename T, std::size_t Capacity>
class SPSCRingSeqCst
{
    static_assert((Capacity & (Capacity - 1)) == 0, "power of two");

public:
    bool push(T value) noexcept
    {
        const std::size_t wr = write_.load();   // seq_cst
        const std::size_t rd = read_.load();    // seq_cst
        if (wr - rd >= Capacity)
        {
            return false;
        }
        slots_[wr & kMask] = std::move(value);
        write_.store(wr + 1);                   // seq_cst
        return true;
    }

    bool pop(T& out) noexcept
    {
        const std::size_t wr = write_.load();   // seq_cst
        const std::size_t rd = read_.load();    // seq_cst
        if (rd == wr)
        {
            return false;
        }
        out = std::move(slots_[rd & kMask]);
        read_.store(rd + 1);                    // seq_cst
        return true;
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    alignas(64) std::atomic<std::size_t> read_{0};
    char pad1_[64 - sizeof(std::atomic<std::size_t>)];
    alignas(64) std::atomic<std::size_t> write_{0};
    char pad2_[64 - sizeof(std::atomic<std::size_t>)];

    alignas(64) T slots_[Capacity];
};
