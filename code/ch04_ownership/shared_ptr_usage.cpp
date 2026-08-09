// ─────────────────────────────────────────────────────────────────────────────
// shared_ptr_usage.cpp - Chapter 4: shared ownership, weak observers, cycles.
//
// Build: clang++ -std=c++20 shared_ptr_usage.cpp -o shared_ptr_usage
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <memory>

struct Trader
{
    int id = 0;
    std::shared_ptr<Trader> partner;   // cycle hazard: see main()
};

int main()
{
    // make_shared: ONE allocation for object + control block.
    auto alice = std::make_shared<Trader>(Trader{1, nullptr});
    auto bob   = std::make_shared<Trader>(Trader{2, nullptr});

    // weak_ptr observes without owning: no refcount increment on copy.
    std::weak_ptr<Trader> observer = alice;

    alice->partner = bob;              // cycle: alice -> bob -> ...
    bob->partner   = alice;            // ... bob -> alice -> leak!

    // lock() promotes to a shared_ptr only if the object is still alive.
    if (auto sp = observer.lock())
    {
        std::printf("alice alive, id=%d\n", sp->id);
    }

    alice.reset();                     // refcount 1 (bob->partner holds it)
    bob.reset();                       // now 0 -> both freed
    std::printf("observer: %s\n", observer.lock() ? "alive" : "expired");
    return 0;
}
