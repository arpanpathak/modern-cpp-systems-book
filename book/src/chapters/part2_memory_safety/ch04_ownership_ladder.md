# Chapter 4: The Ownership Ladder — From Raw Pointers to Smart Pointers

> *"Every pointer in your program is a promise. The smart pointer types are
> how you make the promise visible to the compiler - and to the next
> engineer."*

Chapter 3 gave us the machinery of ownership transfer. This chapter builds
the **ownership ladder** - the hierarchy of pointer-like types that decide,
at compile time, *who owns what*. Climbing the ladder is the core of the
book's memory-safety promise: most C++ memory bugs are not clever; they are
the same two mistakes (freeing too early, freeing twice) repeated through raw
pointers that never said who owned what. The smart pointer types make the
answer impossible to get wrong, and the modern practice is to climb as high
as the situation allows - up to, ideally, owning containers that need no
pointers at all.

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch04_ownership/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch04_ownership) in the repository.

## 4.1 The Ladder at a Glance

![The ownership ladder: raw pointers (borrow), unique_ptr (sole ownership), shared_ptr/weak_ptr (shared ownership), views (borrow with bounds), owning containers (own and manage)](../../assets/ch04_ownership_ladder.svg)

Five rungs, five answers to "who frees this?":

1. **Raw pointers and references** - *borrow*. Someone else owns it; you
   never free it. The type says nothing; the *discipline* must. Used at API
   boundaries, for optional output, for interop.
2. **`std::unique_ptr<T>`** - *sole ownership*. Exactly one owner, move-only,
   zero overhead over a raw pointer (it is a pointer plus a deleter - for
   the default deleter, literally just a pointer). Freeing happens in its
   destructor, automatically.
3. **`std::shared_ptr<T>` / `std::weak_ptr`** - *shared ownership*. A
   reference count decides when the last owner lets go. Costs an atomic
   increment/decrement per copy and a second allocation for the control
   block (unless `make_shared`). Cycles leak - `weak_ptr` breaks them.
4. **`std::span<T>` / `std::string_view`** - *borrow with bounds*. A pointer
   plus a length, for the 99% of cases where your "raw pointer" was really a
   "pointer plus a size" in disguise. Chapter 5 is devoted to them.
5. **Owning containers** (`std::vector`, `std::string`, ...) - *own and
   manage*. The container allocates, grows, and frees; you never see a
   pointer. This is where most heap data should live.

The interview version of this diagram: **know the cost and the contract of
each rung, and be able to justify why a given piece of code is on the rung it
is on.**

## 4.2 Rung 2: `std::unique_ptr` — Ownership, Zero Overhead

`std::unique_ptr<T>` is Chapter 3's `ScopedFile` pattern, standardised and
generalised: a move-only RAII wrapper that owns a `T*`, frees it in its
destructor, and cannot be copied. Its defining properties:

- **Move-only.** Copying is deleted; you cannot accidentally create two
  owners.
- **Zero overhead.** With the default deleter it is the size of one pointer;
  `sizeof(std::unique_ptr<T>) == sizeof(T*)`. No reference count, no
  allocation.
- **Custom deleters.** `std::unique_ptr<T, Deleter>` can own things that
  aren't freed with `delete` - `fclose`, `cudaFree` (Chapter 13),
  `munmap` (Chapter 12) - as long as the deleter is callable and (for the
  no-overhead guarantee) empty.

```cpp
// demo/unique_ptr_usage.cpp - the unique_ptr contract, line by line
#include <memory>      // std::unique_ptr, std::make_unique
#include <cstdio>

struct Order
{
    int id = 0;
    double price = 0.0;
};

// Ownership transfer by value: the function TAKES ownership.
void consume(std::unique_ptr<Order> order)
{
    std::printf("consuming order %d\n", order->id);
    // order is destroyed here; the heap Order is freed automatically.
}

int main()
{
    // make_unique: allocate + construct in ONE step (exception-safe, and
    // never leaks if the constructor throws).
    auto order = std::make_unique<Order>(Order{42, 100.0});

    // `order` is move-only:
    //   auto copy = order;            // COMPILE ERROR: deleted copy ctor
    //   auto copy = std::make_unique<Order>(*order);  // explicit deep copy

    consume(std::move(order));         // transfer ownership, leave `order`
                                       // as a valid-but-empty unique_ptr

    // order is now nullptr. Using it would be a logic error (well-defined,
    // but wrong) - the type enforced single ownership for us.
    std::printf("order is %s\n", order ? "alive" : "null");
    return 0;
}
```

The two habits this rung teaches: **`std::make_unique` over `new`** (one
allocation, exception-safe construction, no `new` in your code at all) and
**owning raw pointers replaced with `unique_ptr`** so that ownership is
visible in the type system. NVIDIA's codebase and every HFT codebase apply
this rule in code review: a raw owning pointer is a rejected PR.

## 4.3 Rung 3: `std::shared_ptr` — Shared Ownership, At a Price

`std::shared_ptr<T>` answers the cases where *no single owner exists*: a
cache entry referenced by several subsystems, a callback captured by several
lambdas, a GPU stream shared across pipeline stages. It owns two things: the
object and a **control block** holding the reference count. Every copy
increments; every destruction decrements; at zero, the object and the
control block are freed.

The cost - and interviewers *will* ask - is threefold:

1. **Atomic refcount operations.** Copying a `shared_ptr` does an atomic
   increment (a locked `add` on x86) on the control block's counter; every
   copy and every destruction touches *shared, cache-line-contended*
   memory. In a multi-threaded hot loop, this is a serialization point -
   which is why trading systems ban `shared_ptr` on the hot path.
2. **A second allocation.** `shared_ptr<T>(new T)` allocates the object *and*
   the control block separately - two mallocs, worse locality.
   `std::make_shared<T>` fuses them into one allocation (and, as a bonus,
   is exception-safe).
3. **Cycle leaks.** A owns B owns A -> neither refcount reaches zero -> both
   leak. `std::weak_ptr<T>` observes without owning: `weak_ptr::lock()`
   returns a `shared_ptr` if the object is still alive, or null if not.
   This is the standard way to break cycles and the standard answer to the
   "how do you avoid shared_ptr leaks" question.

```cpp
// demo/shared_ptr_usage.cpp - shared ownership, weak observers, cycles
#include <memory>
#include <cstdio>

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
    bob.reset();                       // now 0 -> both objects freed:
                                       // the cycle leaked only while both
                                       // strong refs existed. In real code,
                                       // use weak_ptr for the back-edge.
    std::printf("observer: %s\n", observer.lock() ? "alive" : "expired");
    return 0;
}
```

The rule of thumb that the best systems teams apply: **`shared_ptr` is for
ownership you cannot reason about; `unique_ptr` and value types are for
ownership you can.** On the HFT hot path, neither appears - data lives in
preallocated pools owned by one thread (Chapters 9-11).

## 4.4 Raw Pointers Done Right: The Borrowing Contract

Raw pointers are not evil; they are *uninformative*. The discipline that
keeps them safe is a documented **borrowing contract**:

```cpp
// demo/raw_pointer_discipline.cpp - borrowing raw pointers, done right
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
```

Modern practice (and Chapter 5's entire argument): this function should take
`std::span<const int>` instead, carrying `size` with the pointer. The raw
pointer version is shown here because you *will* see it in legacy code, in C
interfaces, and in interview whiteboards - and the discipline is the same:
**never delete a raw pointer you did not create; never outlive the object it
points to.**

## 4.5 Which Rung When? A Decision Procedure

Interviewers love the "should I use a pointer here?" question. The answer is
a decision procedure, not a vibe:

1. **Can the object live on the stack?** Then it does. `Order o;` - no
   pointer at all. (This is most of the win.)
2. **Does it need to outlive the scope, with one owner?**
   `std::unique_ptr`, or better: move it into a container that owns it.
3. **Multiple owners, unknown at compile time?** `std::shared_ptr` - and ask
   yourself whether a `weak_ptr` observer would do.
4. **Just passing data to a function?** `const std::span<T>&` or `const T&`
   - borrow, never own.
5. **An owning container is available?** `std::vector<T>`, `std::string`,
   `std::map<...>` - prefer owning containers over *any* pointer, because
   they manage growth, reallocation and destruction for you.

There is one more rung the diagram leaves for later chapters: **pooled,
non-owning references into preallocated memory** (Chapter 11) and
**lock-free ownership transfer** (Chapters 8-9), where "who owns this" is
decided by the data structure's protocol rather than the type system. The
capstone order book (Chapter 16) lives on those rungs - but only after the
ladder of this chapter has been internalised.

## Summary

- The **ownership ladder** ranks pointer-like types by how much safety they
  encode: raw pointers (borrow), `unique_ptr` (sole owner), `shared_ptr`
  (shared owner), views (borrow with bounds), containers (own + manage).
- **`std::unique_ptr<T>`** is a move-only, zero-overhead RAII owner; use
  `std::make_unique`, never `new`.
- **`std::shared_ptr<T>`** costs an atomic refcount operation per copy, a
  (usually fused) second allocation, and leaks cycles unless `weak_ptr`
  breaks them. Keep it off the hot path.
- **Raw pointers** are a borrowing contract that must be documented;
  never delete what you didn't create.
- Choose rungs by **decision procedure**, not preference; the best pointer is
  often no pointer.

**Next:** Chapter 5 replaces the most dangerous raw-pointer pattern of all -
"pointer plus size" - with `std::span` and `std::string_view`, and makes
bounds a property of the type.
