// ─────────────────────────────────────────────────────────────────────────────
// span_find_first.cpp - Chapter 5: the same function, span-ified.
//
// Build: clang++ -std=c++20 span_find_first.cpp -o span_find_first
// ─────────────────────────────────────────────────────────────────────────────
#include <array>       // std::array
#include <cstddef>     // std::size_t
#include <cstdio>
#include <span>        // std::span
#include <vector>

// Before (Ch. 4): (const int*, size_t) - bounds could drift.
// After: span<const int> - the bounds ARE the type.
std::size_t find_first(std::span<const int> data, int needle)
{
    // data.size() is authoritative; there is no second argument.
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        if (data[i] == needle)
        {
            return i;
        }
    }
    return data.size();   // "not found" = size(), never an OOB index
}

int main()
{
    // Any contiguous range converts implicitly to span<const int>:
    int   c_array[] = {3, 1, 4, 1, 5};          // C array
    std::vector<int> vec = {3, 1, 4, 1, 5};     // vector
    std::array<int, 5> arr = {3, 1, 4, 1, 5};   // std::array

    std::printf("c-array:  %zu\n", find_first(c_array, 4));
    std::printf("vector:   %zu\n", find_first(vec, 4));
    std::printf("std::arr: %zu\n", find_first(arr, 4));
    return 0;
}
