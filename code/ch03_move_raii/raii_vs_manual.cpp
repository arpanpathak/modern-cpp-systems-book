// ─────────────────────────────────────────────────────────────────────────────
// raii_vs_manual.cpp - Chapter 3: RAII vs manual cleanup, same task twice.
//
// Build: clang++ -std=c++20 raii_vs_manual.cpp -o raii_vs_manual
//
// Run both branches; observe that manual_cleanup(true) LEAKS (valgrind or
// ASan's LeakSanitizer will report it) while raii_cleanup(true) does not.
//   clang++ -std=c++20 -fsanitize=address raii_vs_manual.cpp -o raii_vs_manual
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>

// Version 1: manual cleanup. Correct only if you remember EVERY return path.
void manual_cleanup(bool early_out)
{
    int* p = new int(42);            // acquire
    if (early_out)
    {
        return;                      // BUG: p leaks on this path
    }
    std::printf("%d\n", *p);
    delete p;                        // release - only reached on one path
}

// Version 2: RAII. The compiler closes every path for you.
struct IntOwner
{
    int* p;                          // owns a single int

    explicit IntOwner(int v) : p(new int(v)) {}   // acquire in ctor
    ~IntOwner() { delete p; }                     // release in dtor
    // (No copy: the implicit copy would duplicate p. Rule of five -
    //  Chapter 2. For a one-liner demo we simply never copy it.)
};

void raii_cleanup(bool early_out)
{
    IntOwner owner(42);              // acquire
    if (early_out)
    {
        return;                      // dtor runs: no leak, ever
    }
    std::printf("%d\n", *owner.p);
}                                    // dtor runs again: no leak

int main()
{
    std::printf("manual early-out (leaks):\n");
    manual_cleanup(true);
    std::printf("raii early-out (clean):\n");
    raii_cleanup(true);
    return 0;
}
