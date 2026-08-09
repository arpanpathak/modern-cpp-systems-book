// ─────────────────────────────────────────────────────────────────────────────
// raw_pointer_discipline.cpp - Chapter 4: borrowing raw pointers, done right.
//
// Build: clang++ -std=c++20 raw_pointer_discipline.cpp -o raw_pointer_discipline
// ─────────────────────────────────────────────────────────────────────────────
#include <cstddef>   // std::size_t
#include <cstdio>

// Borrowing contract: the caller owns `data`; we do not free it, and we
// promise not to keep it past our own call. Returns an index.
std::size_t find_first(const int* data, std::size_t size, int needle)
{
    // Bounds are explicit because the contract says the caller guarantees
    // [data, data+size) is valid for the whole call.
    for (std::size_t i = 0; i < size; ++i)
    {
        if (data[i] == needle)
        {
            return i;
        }
    }
    return size;   // "not found" = past-the-end index
}

int main()
{
    int values[] = {3, 1, 4, 1, 5};
    const std::size_t found = find_first(values, 5, 4);
    std::printf("found at %zu\n", found);
    return 0;
}
