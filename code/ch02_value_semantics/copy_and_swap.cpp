// ─────────────────────────────────────────────────────────────────────────────
// copy_and_swap.cpp - Chapter 2: the rule of five via copy-and-swap.
//
// Build: clang++ -std=c++20 copy_and_swap.cpp -o copy_and_swap
// ─────────────────────────────────────────────────────────────────────────────
#include <algorithm>  // std::copy
#include <cstddef>    // std::size_t
#include <cstdio>     // std::printf
#include <utility>    // std::swap

class ByteBuffer
{
public:
    explicit ByteBuffer(std::size_t n)
        : data_(new unsigned char[n]), size_(n) {}

    // Copy ctor: deep copy.
    ByteBuffer(const ByteBuffer& other)
        : data_(new unsigned char[other.size_]), size_(other.size_)
    {
        std::copy(other.data_, other.data_ + size_, data_);
    }

    // Move ctor: steal the source's resource, leave source empty.
    // noexcept matters: std::vector can only use move when reallocating if
    // the move ctor is noexcept - otherwise it falls back to copying.
    ByteBuffer(ByteBuffer&& other) noexcept
        : data_(other.data_), size_(other.size_)
    {
        other.data_ = nullptr;   // source no longer owns anything
        other.size_ = 0;
    }

    // Copy-and-swap: ONE assignment handles copy AND move.
    //  - pass by value: lvalue argument -> copy ctor (deep); rvalue
    //    argument -> move ctor. One function, both cases.
    //  - swap() is noexcept, so the operation is strong-exception-safe:
    //    if anything throws, *this is untouched.
    ByteBuffer& operator=(ByteBuffer other) noexcept
    {
        swap(*this, other);      // exchange our guts with the temporary's
        return *this;            // `other` dies here, freeing the OLD data
    }

    ~ByteBuffer() { delete[] data_; }

    friend void swap(ByteBuffer& a, ByteBuffer& b) noexcept
    {
        using std::swap;         // enable ADL for member swaps
        swap(a.data_, b.data_);  // swapping two pointers: cannot throw
        swap(a.size_, b.size_);
    }

    std::size_t size() const noexcept { return size_; }

private:
    unsigned char* data_ = nullptr;
    std::size_t size_ = 0;
};

int main()
{
    ByteBuffer a(1024);                 // a owns a 1 KB block
    ByteBuffer b = a;                   // copy: b owns its OWN 1 KB block
    ByteBuffer c(std::move(a));         // move: c steals a's block; a empty
    b = std::move(c);                   // move-assign: b drops its old block,
                                        // takes c's; c empty
    std::printf("sizes: b=%zu c=%zu (c is empty after move)\n",
                b.size(), c.size());
    return 0;
}
