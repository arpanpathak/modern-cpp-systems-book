// ─────────────────────────────────────────────────────────────────────────────
// pool.hpp - Chapter 11: the pool allocator, complete.
// One arena allocation, fixed-size slots, O(1) index free list.
// One thread's private pool = no locks, no ABA, no fragmentation.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <cstddef>
#include <vector>

template <typename T>
class ObjectPool
{
    // Align T so every slot starts at a natural boundary.
    static constexpr std::size_t kAlign = alignof(T);
    static constexpr std::size_t kSlotSize =
        (sizeof(T) + kAlign - 1) / kAlign * kAlign;   // rounded up

public:
    explicit ObjectPool(std::size_t capacity)
        : storage_(capacity * kSlotSize)
    {
        // Build the free list: every slot is free at startup.
        free_list_.reserve(capacity);
        for (std::size_t i = 0; i < capacity; ++i)
        {
            free_list_.push_back(i);
        }
    }

    // --- Allocate: O(1) pop from the free list -----------------------------
    // Returns a pointer to a slot, or nullptr if the pool is exhausted.
    // The slot's bytes are UNINITIALIZED (like malloc) - placement-new
    // constructs the object; see pool_handle.hpp for the RAII wrapper.
    T* allocate() noexcept
    {
        if (free_list_.empty())
        {
            return nullptr;                 // pool exhausted
        }
        const std::size_t index = free_list_.back();
        free_list_.pop_back();
        // storage_ is a raw byte buffer; slot address = base + index*slot.
        return reinterpret_cast<T*>(storage_.data() + index * kSlotSize);
    }

    // --- Free: O(1) push back to the free list -----------------------------
    // Does NOT run T's destructor (call it first), and does NOT free
    // memory: the slot stays in the arena for the pool's lifetime.
    void deallocate(T* ptr) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(
            (reinterpret_cast<unsigned char*>(ptr) - storage_.data()) /
            kSlotSize);
        free_list_.push_back(index);
    }

    std::size_t capacity() const noexcept { return free_list_.size(); }

private:
    std::vector<unsigned char> storage_;    // the arena (one allocation)
    std::vector<std::size_t>   free_list_;  // stack of free slot indices
};
