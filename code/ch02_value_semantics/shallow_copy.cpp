// ─────────────────────────────────────────────────────────────────────────────
// shallow_copy.cpp - Chapter 2: THE bug the rule of three exists to prevent.
//
// WARNING: this program is INTENTIONALLY buggy. It compiles cleanly and then
// crashes (double free) or corrupts memory. Do NOT run it outside a sandbox.
// Run it under ASan to see the bug diagnosed for you:
//
//   clang++ -std=c++20 -fsanitize=address shallow_copy.cpp -o shallow_copy
//   ./shallow_copy
//
// The lesson: when a class owns a resource, the compiler-generated copy
// duplicates the OWNER TOKEN (the pointer), not the resource. The rule of
// three exists because of this.
// ─────────────────────────────────────────────────────────────────────────────
#include <cstddef>   // std::size_t
#include <cstdio>

struct Buffer
{
    int* data = nullptr;   // raw owning pointer
    std::size_t size = 0;

    explicit Buffer(std::size_t n) : data(new int[n]), size(n) {}

    // NO user-declared destructor/copy... so the compiler generates:
    //   Buffer(const Buffer& o) : data(o.data), size(o.size) {}
    // That copies the POINTER, not the 4*size bytes it owns.
};

int main()
{
    Buffer a(1024);   // a.data points at a 4 KB allocation
    Buffer b = a;     // b.data now points at THE SAME allocation
    std::printf("a.data=%p b.data=%p (same pointer!)\n",
                (void*)a.data, (void*)b.data);
    // When a and b die, BOTH generated destructors free the SAME block:
    // double free -> undefined behavior -> crash (or worse, silent corruption).
    return 0;
}
