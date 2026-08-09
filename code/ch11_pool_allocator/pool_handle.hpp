// ─────────────────────────────────────────────────────────────────────────────
// pool_handle.hpp - Chapter 11: RAII handle over a pool slot.
// Move-only, like ScopedFile (Ch. 3): the slot returns to the pool in the
// destructor. No leaks, no double-return - by construction.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <utility>

template <typename T>
class ObjectPool;

// Owns one slot of an ObjectPool; returns it on destruction.
template <typename T>
class PoolHandle
{
public:
    // Acquire: allocate a slot and construct T into it.
    PoolHandle(ObjectPool<T>& pool, T value)
        : pool_(&pool), ptr_(pool.allocate())
    {
        if (ptr_ != nullptr)
        {
            new (ptr_) T(std::move(value));   // placement-new: construct
        }
    }

    // No copying: a slot has one owner (move-only, Chapter 3's ScopedFile).
    PoolHandle(const PoolHandle&)            = delete;
    PoolHandle& operator=(const PoolHandle&) = delete;

    PoolHandle(PoolHandle&& other) noexcept
        : pool_(other.pool_), ptr_(other.ptr_)
    {
        other.ptr_ = nullptr;               // moved-from owns nothing
    }

    // Release: destroy T, then return the slot to the pool.
    ~PoolHandle()
    {
        if (ptr_ != nullptr)
        {
            ptr_->~T();                      // destructor first
            pool_->deallocate(ptr_);         // then recycle the slot
        }
    }

    T* operator->() const noexcept { return ptr_; }
    T& operator*()  const noexcept { return *ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    ObjectPool<T>* pool_;
    T*             ptr_ = nullptr;
};
