# Chapter 3: Move Semantics, RAII & Ownership Transfer

> *"Copying duplicates a resource. Moving transfers it. RAII makes the
> transfer automatic. Get these three straight and half of C++'s safety
> story writes itself."*

This is the chapter where the book's central promise - memory-safe systems
programming in C++ - starts to pay off. Chapters 1-2 gave us the object model
and the rules of lifetimes. This chapter gives us the *machinery*: **move
semantics** (transfer a resource without copying it), **RAII** (tie a
resource's release to an object's lifetime), and **ownership transfer** as a
deliberate, type-level decision rather than an accident of pointer passing.
Together they make the two great C++ resource bugs - leaks and double-frees -
structurally impossible in well-written modern code, and they are the
foundation for the smart pointers of Chapter 4.

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch03_move_raii/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch03_move_raii) in the repository.

## 3.1 Why Move?

Chapter 2 ended with the rule of five and a hand-written copy-and-swap. The
problem with copying is cost: copying a 1 MB buffer copies 1 MB. But there is
a whole class of situations where the copy is *pointless* because the source
is about to die: returning a local from a function, inserting a temporary
into a container, re-assigning a variable. For those cases, the language
provides **move semantics**: steal the resource, leave the source in a valid
but unspecified state (conventionally: empty), and pay zero for the transfer.

The diagram shows the one operation that matters - the pointer transfer:

![Move semantics: the heap block's pointer is transferred from source to destination; the source is left empty, so exactly one destructor frees the block](../../assets/ch03_move_semantics.svg)

Read it as a single invariant: **the heap block has exactly one owner at all
times.** The move transfers the owner *token* (the pointer) without copying
the data. The source becomes empty (`nullptr`), so its destructor - which
would free the block - now frees nothing. The destination's destructor frees
it exactly once.

> **Primitive - move.** To move from an object is to transfer the resources
> it owns to another object, leaving the source in a *valid but unspecified*
> state. A moved-from object may be destroyed, reassigned, or used in ways
> that don't depend on its value. Using a moved-from object's *value* is a
> logic error (not UB - it is well-defined, just unspecified).

The italicised clause is interview gold. "Valid but unspecified" means: you
may destroy it, you may assign to it, you may call member functions that
don't read its value - but you may not *depend* on what it contains. The
convention (null pointer, empty size) is a *convention*; the standard
guarantees only validity.

## 3.2 RAII: The One Idea That Makes It All Safe

> **Primitive - RAII (Resource Acquisition Is Initialisation).** A resource
> is acquired in a constructor and released in the corresponding destructor.
> Because the language guarantees the destructor runs when the object's
> lifetime ends - by scope exit, `return`, `break`, or exception - the
> resource cannot leak, and cannot be double-freed, *by construction*.

RAII is not a pattern you apply; it is the *default* behavior of every
correct class that owns a resource. The resource does not have to be heap
memory. The same mechanism manages:

- heap allocations (`std::vector`, `std::string`, `std::unique_ptr`);
- locks (`std::lock_guard`, `std::scoped_lock` - unlock happens at scope
  exit, even on exception);
- file descriptors (`std::fstream`, or your own `FileGuard`);
- CUDA device pointers (Chapter 13 - a `DeviceBuffer` whose destructor calls
  `cudaFree`);
- transactions, tracing spans, timers (the `ScopedTimer` in the code
  companion).

The canonical demonstration of *why* RAII beats manual cleanup is the
exception path:

```cpp
// demo/raii_vs_manual.cpp - the same task, twice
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
```

The version-1 bug is not a typo; it is a *class* of bug. Every manual
`delete` is a promise that you have enumerated every exit path - including
the ones you didn't know existed (an exception from `printf`'s innards, a
future `goto`-less `return` added by a teammate). RAII moves the promise into
the language: **the destructor runs; the resource is released; end of
story.**

## 3.3 Writing a Move-Only Type: The `ScopedFile`

Let's build the pattern that Chapters 4-16 will reuse constantly: a
**move-only RAII wrapper**. Move-only means: no copies (they would duplicate
the resource), moves only (they transfer it). The pattern is *exactly* the
`Buffer` of Chapter 2, applied to a real resource - a file descriptor:

```cpp
// demo/scoped_file.cpp - a move-only RAII wrapper around an fd
#include <fcntl.h>        // POSIX: open(), O_RDONLY, etc.
#include <unistd.h>       // POSIX: close(), read()
#include <cstdio>
#include <utility>        // std::exchange

class ScopedFile
{
public:
    // --- Construction: acquire the resource --------------------------------
    explicit ScopedFile(int fd) noexcept : fd_(fd) {}

    // --- Move: transfer ownership, never duplicate it ----------------------
    // The moved-from object is left holding kInvalidFd (-1), so its
    // destructor closes nothing. Exactly one destructor ever closes the fd.
    ScopedFile(ScopedFile&& other) noexcept
        : fd_(std::exchange(other.fd_, kInvalidFd)) {}

    ScopedFile& operator=(ScopedFile&& other) noexcept
    {
        if (this != &other)            // self-move must be safe
        {
            reset();                   // release what WE held
            fd_ = std::exchange(other.fd_, kInvalidFd);
        }
        return *this;
    }

    // --- No copying: an fd is a unique resource ----------------------------
    ScopedFile(const ScopedFile&)            = delete;
    ScopedFile& operator=(const ScopedFile&) = delete;

    // --- Destruction: release the resource ---------------------------------
    ~ScopedFile() { reset(); }

    // --- Use ---------------------------------------------------------------
    int get() const noexcept { return fd_; }

private:
    static constexpr int kInvalidFd = -1;    // POSIX "no descriptor" value

    void reset() noexcept
    {
        if (fd_ != kInvalidFd)
        {
            close(fd_);                      // POSIX close(); safe to call
            fd_ = kInvalidFd;                // exactly once, by construction
        }
    }

    int fd_ = kInvalidFd;
};
```

Four design decisions here are the *entire* discipline of resource
management in modern C++, and each is an interview question:

1. **Copy = deleted.** An fd cannot be duplicated meaningfully; a copy would
   mean two destructors closing one descriptor. `= delete` turns the mistake
   into a compile error.
2. **Move = noexcept.** The move constructor and assignment are `noexcept`.
   This is not politeness: `std::vector<ScopedFile>` can only use the move
   constructor when reallocating if it is `noexcept` - otherwise it copies
   (and here, copying is deleted, so the vector simply won't compile with
   non-noexcept moves in some paths). `noexcept` on moves is a *correctness*
   requirement.
3. **`std::exchange` atomically swaps-and-resets.** `fd_(std::exchange(other.fd_, -1))`
   takes `other`'s value *and* leaves `other` empty in one expression - the
   classic move idiom. It is also exactly how `std::unique_ptr`'s move is
   implemented.
4. **Self-move is handled.** `if (this != &other)` in move assignment - or,
   equivalently, `reset()` before stealing, which makes self-move a no-op
   that ends with `fd_ = -1`. Self-move must be *safe* (defined), never UB.

## 3.4 The Pimpl / Owning Member Rule: Where Ownership Lives

The move-only pattern above raises the obvious question: does every class
that owns a resource have to hand-write all five special members? The modern
answer is **no** - the rule of zero saves you. If your class's resource-owning
members are themselves RAII types (`std::vector`, `std::unique_ptr`), the
compiler generates correct copy/move/destroy for you:

```cpp
// demo/rule_of_zero.cpp - the modern default: let members do the work
#include <memory>
#include <string>
#include <vector>

class OrderBook
{
    // The compiler-generated copy/move/destroy now delegate to the members:
    //  - destroying an OrderBook destroys orders_ (vector: frees its buffer),
    //    names_ (string), and nothing else.
    //  - moving an OrderBook moves the vector's buffer pointer - O(1).
    //  - copying an OrderBook deep-copies the vector - correct by definition.
    // You wrote ZERO special members. This is the rule of zero.
public:
    OrderBook() = default;

    void add_order(int id, std::string symbol)
    {
        orders_.push_back(id);       // grows, reallocates, frees - all safe
        symbols_.push_back(std::move(symbol));
    }

private:
    std::vector<int> orders_;        // owns a heap buffer (RAII)
    std::vector<std::string> symbols_;
};
```

The discipline this creates is the single most important habit in this book:

> **The owning-member rule.** Never hold a resource through a raw pointer or
> a manual `new`/`delete` pair inside a class, when a standard RAII type can
> hold it for you. When you must own something the standard library does not
> (an fd, a CUDA device pointer), wrap it in a move-only RAII class exactly
> like `ScopedFile`, and let *that* be the class's member.

## 3.5 Ownership Transfer as a Design

Ownership is not just a compiler concern; it is how you design interfaces.
Every function signature is a statement about ownership. Four signatures,
four statements:

```cpp
// demo/ownership_signatures.cpp - what each signature MEANS
#include <memory>
#include <string>

// (1) I will look at your data, I will NOT keep it, I will NOT free it.
void inspect(const std::string& s);

// (2) I will modify your data, I will NOT keep it.
void mutate(std::string& s);

// (3) Give me your data; I take ownership of the heap object.
void consume(std::unique_ptr<std::string> p);

// (4) I will lend you my data for a while; it remains mine. No ownership.
void lend(std::string* p);   // non-owning raw pointer: never delete
```

The rules encoded here are what reviewers at NVIDIA and trading firms check
first, because every violation is a future use-after-free or leak:

- **Non-owning raw pointers and references are fine** - as long as they are
  *never* deleted and their lifetime provably exceeds the callee's use.
  Prefer references; use pointers only when null is a real state.
- **Owning pointers must be smart pointers** (`std::unique_ptr` for unique
  ownership, `std::shared_ptr` for shared - Chapter 4). A raw owning pointer
  is a code smell and a review rejection.
- **Ownership transfer is explicit.** A function that takes
  `std::unique_ptr<T>` by value *says* "I am taking ownership" in its type.
  A function that takes `T*` and deletes it *lies* about its contract.
- **`std::move` marks the transfer site.** `queue.push(std::move(order))`
  tells the reader "after this line, do not use `order`'s value."

This is the discipline that makes the lock-free queues of Chapter 9 and the
order book of Chapter 16 safe: ownership is decided at the type level, at
compile time, not by a runtime convention the next programmer might forget.

## 3.6 The Cost of Moves (and When to Avoid Them)

Moves are cheap - but not free, and not always necessary:

- **`std::move` on a trivial type (`int`, `double`, `T*`) is a copy.** There
  is nothing to steal. Don't write `std::move` on scalars; it adds noise and
  sometimes pessimizes (it can inhibit copy elision).
- **`std::unique_ptr` move is one pointer copy** (plus nulling the source) -
  a few cycles. `std::vector` move is three words. `std::string` (SSO
  strings) may copy up to 15 bytes even when "moved". Know your types.
- **The biggest win is copy elision, not moves.** `auto x = make();` where
  `make()` returns a local is *guaranteed* elided since C++17: no move, no
  copy, the object is constructed directly in `x`. Move semantics is the
  fallback; elision is the prize. Rely on both, in that order.

For the performance chapters (10-12) the deeper lesson is: the *number* of
copies matters more than their cost. A hot loop that copies a 64-byte struct
100 times is doing 6.4 KB of memory traffic per iteration - whether the
copies are "moves" or not. Data-oriented design (Chapter 10) is largely the
art of arranging code so the copies that remain are cache-shaped.

## Summary

- **Move** transfers resources without copying; the source is left valid but
  unspecified. The heap block has exactly one owner at all times.
- **RAII** ties resource release to object lifetime; destructors run at scope
  exit on *every* path, making leaks and double-frees structurally
  impossible.
- A **move-only RAII wrapper** (copy deleted, moves `noexcept`, source left
  empty, self-move safe) is the pattern for any resource the standard
  library doesn't already own.
- **Rule of zero**: when members are RAII types, write no special members at
  all. The **owning-member rule** says never hand-own what the library can
  own.
- **Signatures are ownership contracts**: `const T&` = inspect, `T&` =
  mutate, `std::unique_ptr<T>` = consume, raw pointer = lend (never delete).
- Moves are cheap but not free; prefer **copy elision** over moves, and moves
  over copies.

**Next:** Chapter 4 puts the ladder in place - raw pointers, `std::unique_ptr`,
`std::shared_ptr`, `std::weak_ptr` - and formalises *who owns what* for the
rest of the book.
