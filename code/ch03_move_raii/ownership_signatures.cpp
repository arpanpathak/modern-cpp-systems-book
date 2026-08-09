// ─────────────────────────────────────────────────────────────────────────────
// ownership_signatures.cpp - Chapter 3: every function signature is a
// statement about ownership. Four signatures, four statements.
//
// Build: clang++ -std=c++20 ownership_signatures.cpp -o ownership_signatures
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <memory>
#include <string>

// (1) I will look at your data, I will NOT keep it, I will NOT free it.
void inspect(const std::string& s)
{
    std::printf("inspect: %s\n", s.c_str());
}

// (2) I will modify your data, I will NOT keep it.
void mutate(std::string& s)
{
    s += "!";
}

// (3) Give me your data; I take ownership of the heap object.
void consume(std::unique_ptr<std::string> p)
{
    std::printf("consume: %s\n", p->c_str());
    // p is destroyed here: the heap object is freed BY DESIGN.
}

// (4) I will lend you my data for a while; it remains mine. No ownership.
void lend(std::string* p)   // non-owning raw pointer: never delete
{
    if (p != nullptr)        // null is a real state for a raw pointer
    {
        std::printf("lend: %s\n", p->c_str());
    }
}

int main()
{
    std::string name = "NVDA";

    inspect(name);                     // const&: borrow, read-only
    mutate(name);                      // &: borrow, modify in place
    lend(&name);                       // T*: borrow, may be null

    // Ownership transfer: build a heap object, hand it over.
    auto owned = std::make_unique<std::string>("order-12345");
    consume(std::move(owned));         // after this line `owned` is empty

    std::printf("final: %s\n", name.c_str());
    return 0;
}
