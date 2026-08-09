// ─────────────────────────────────────────────────────────────────────────────
// value_semantics.cpp - Chapter 2: objects ARE their values.
//
// Build: clang++ -std=c++20 value_semantics.cpp -o value_semantics
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>

struct Point
{
    int x = 0;   // default member initializer: x starts at 0
    int y = 0;
};

int main()
{
    Point a{3, 4};   // aggregate init: x=3, y=4 (a is an aggregate: no
                     // user-declared ctors, no private members, no bases)
    Point b = a;     // COPY: b gets its own {3, 4}
    b.x = 99;        // mutating b does NOT touch a
    std::printf("a=(%d,%d) b=(%d,%d)\n", a.x, a.y, b.x, b.y);
    // prints: a=(3,4) b=(99,4)
    return 0;
}
