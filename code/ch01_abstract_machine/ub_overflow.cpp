// ─────────────────────────────────────────────────────────────────────────────
// ub_overflow.cpp - Chapter 1: signed overflow is undefined behavior.
//
// Compile and observe how the OUTPUT CHANGES with optimization level:
//
//   clang++ -std=c++20 -O0 ub_overflow.cpp -o ub_overflow   # wraps (hardware)
//   clang++ -std=c++20 -O2 ub_overflow.cpp -o ub_overflow   # compiler assumes
//                                                            # overflow never
//                                                            # happens
//   clang++ -std=c++20 -O1 -fsanitize=undefined ub_overflow.cpp -o ub_overflow
//                                                            # UBSan reports it
//
// Both outputs are CORRECT for a program with undefined behavior. That is the
// point: once the program steps outside the standard's rules, no output is
// wrong. This is why we build the rest of the book on types and idioms that
// keep us inside the rules.
// ─────────────────────────────────────────────────────────────────────────────
#include <climits>    // INT_MAX: the largest value of type int
#include <cstdio>     // std::printf

int main()
{
    int x = INT_MAX;      // x holds the largest representable int
    x += 1;               // UB: signed integer overflow (INT_MAX + 1)

    // The compiler may reason "x + 1 never overflows, therefore x != INT_MAX"
    // and fold this branch to the else side... or not. Either is legal.
    if (x == INT_MAX)
    {
        std::printf("x is INT_MAX (the compiler assumed no overflow)\n");
    }
    else
    {
        std::printf("x == %d (the hardware wrapped)\n", x);
    }
    return 0;
}
