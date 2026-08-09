# Chapter 2: Value Semantics & Object Lifetimes

> *"C++ is the only language where the question 'what happens when this
> variable goes out of scope?' has a 200-page answer."*

Chapter 1 established the object model: objects live in storage, have types,
and - critically - have lifetimes. This chapter makes that model useful. It
covers the two ideas that separate C++ from every language that followed it:
**value semantics** (objects *are* their values; copying an object copies its
data, and the compiler keeps no hidden shared identity unless you ask for it)
and the **rule of zero / three / five** (the precise set of special member
functions every class type owns, and when you must write them yourself). If
you master this chapter, Chapters 3 and 4 (move semantics and smart pointers)
become consequences rather than a list of rules - and the memory-safety story
of the whole book becomes *"the compiler frees memory because the language
guarantees destructors run at the right time."*

## 2.1 Value Semantics: What a Variable *Is*

> **Primitive - value semantics.** An object of class type *contains* its
> data. Copying the object copies the data; destroying the object destroys
> the data. There is no hidden indirection, no reference counting, no shared
> identity - unless the class's author deliberately builds one.

Contrast with Java/Python/JavaScript: in those languages, `var b = a;` copies
a *reference*; both names point at the same object, and mutating `b` mutates
`a`. In C++, `Buffer b = a;` runs a **copy constructor** and produces a
second, independent object. The two objects have the same value, but no
shared state.

```cpp
// demo/value_semantics.cpp - objects ARE their values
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
```

Why does this matter for systems programming? Because **value semantics is
the default contract of every type you write**, and it is what makes stack
allocation safe: a local `Point` lives on the stack, is copied by value into
containers, and dies when the scope ends - no `free()`, no `delete`, no leak,
no double-free. The entire memory-safety story of modern C++ is: *make
everything behave like `int`*.

## 2.2 The Special Member Functions

Every class type has up to **six special member functions** that the compiler
may generate implicitly (or that you may declare):

1. **Default constructor** - `T()`
2. **Copy constructor** - `T(const T&)`
3. **Move constructor** - `T(T&&)`
4. **Copy assignment** - `T& operator=(const T&)`
5. **Move assignment** - `T& operator=(T&&)`
6. **Destructor** - `~T()`

The rules governing them are called the **rule of zero**, the **rule of
three**, and the **rule of five** - and they are the most-asked trivia in
systems interviews, because they encode real safety properties.

> **Primitive - the rule of zero.** If a class manages no resource (no raw
> ownership, no manual allocation), write *none* of the six: let the compiler
> generate them all. Correctness follows from the members' correctness.

> **Primitive - the rule of three.** If you must write *any one of* the
> destructor, copy constructor, or copy assignment - you are managing a
> resource - you must write all three. (Why: if you wrote a destructor to
> free a resource, the compiler-generated copy would duplicate the pointer,
> and the first destructor to run would free the other's resource too:
> double-free UB.)

> **Primitive - the rule of five.** If you also need move semantics (usually:
> yes), write all five. Move transfers the resource instead of copying it.

The classic failure mode - the one interviews love - is the **shallow copy**:

```cpp
// demo/shallow_copy.cpp - THE bug the rule of three exists to prevent
#include <cstddef>
#include <cstdio>

struct Buffer
{
    int* data = nullptr;   // raw owning pointer (we will fix this in Ch. 3-4)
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
    // ... when a and b die, the generated destructors BOTH free it
    // (double free), or worse: a frees it while b is still used (UAF).
    return 0;
}
```

The compiler-generated copy is *valid C++* - and it is a time bomb. The
moment you introduce any resource (a heap allocation, a file handle, a CUDA
device pointer), you must decide who owns it and how copies behave. The modern
answer - the one this book teaches - is: **never own a resource with a raw
member and hand-written rules**. Use `std::vector`, `std::unique_ptr` (Ch. 4),
or a resource guard, and the rule of zero takes over: the members do the
work, and your class needs no special members at all.

## 2.3 The Lifetime Rules, Precisely

From Chapter 1: a lifetime **begins** when storage of the right size and
alignment is obtained *and* initialization completes; it **ends** when the
destructor runs (for class types) and the storage is released or reused. The
diagram shows all three storage durations on one timeline:

![Object lifetimes: automatic objects live and die with their scope, dynamic objects live between new and delete, static objects live for the whole program](../../assets/ch02_object_lifetime.svg)

The practical consequences are the ones that matter in interviews and in
production:

1. **A local object's destructor runs at scope exit - no matter how the scope
   is exited.** `return`, falling off the end, `break`, `continue`, *and
   exceptions* all run destructors. This is the single most important safety
   property in the language. It is called **stack unwinding** for exceptions,
   and it is why RAII (Chapter 3) can make resource leaks *impossible*.
2. **The order of destruction is the reverse of construction.** Locals
   declared after `a` are destroyed before `a`. This matters for members:
   members are destroyed in reverse declaration order. A class holding
   `std::mutex m; std::vector<T> v;` destroys `v` first, then `m` - correct
   order for a class whose methods lock `m` to touch `v`.
3. **A `static` local is initialized once, on first use, thread-safely.**
   `static Logger& log() { static Logger l; return l; }` - the "Meyers
   singleton" - is thread-safe in C++11 and later *because* the standard
   guarantees the magic static is initialized under a guard. Worth knowing
   for the interview, and worth avoiding in hot paths: the guard is a branch
   on every call.
4. **Heap objects have no automatic lifetime.** `new` and `delete` must be
   matched by hand - which is why the rest of this book is, in a sense, a
   campaign to make you stop using them directly.

## 2.4 Copying, Assigning, and the "Copy-and-Swap" Idiom

Copy *construction* and copy *assignment* look similar but have a crucial
difference: assignment must deal with an *existing* object - and with the
resource that object already holds. Consider a class that owns a heap buffer
and writes its copy operations by hand (we'll show the modern no-raw-owning
alternative in Chapter 4, but the idiom is classic interview material):

```cpp
// demo/copy_and_swap.cpp - safe copy assignment via copy-and-swap
#include <algorithm>
#include <cstddef>
#include <utility>

class ByteBuffer
{
public:
    explicit ByteBuffer(std::size_t n)
        : data_(new unsigned char[n]), size_(n) {}

    // Rule of five, written with copy-and-swap.
    ByteBuffer(const ByteBuffer& other)            // copy ctor: deep copy
        : data_(new unsigned char[other.size_]), size_(other.size_)
    {
        std::copy(other.data_, other.data_ + size_, data_);
    }

    // Move ctor: steal the source's resource, leave source empty.
    // noexcept matters: std::vector can only move elements if the move
    // ctor is noexcept - otherwise it falls back to copying.
    ByteBuffer(ByteBuffer&& other) noexcept
        : data_(other.data_), size_(other.size_)
    {
        other.data_ = nullptr;   // source no longer owns anything
        other.size_ = 0;
    }

    // Copy-and-swap: ONE assignment handles copy AND move.
    //  - pass by value: for an lvalue argument this makes a copy (deep);
    //    for an rvalue argument the move ctor runs instead - one function,
    //    both cases, no duplication.
    //  - swap() must not throw (noexcept), so the operation is
    //    strong-exception-safe: if anything throws, *this is untouched.
    ByteBuffer& operator=(ByteBuffer other) noexcept
    {
        swap(*this, other);      // exchange our guts with the temporary's
        return *this;            // `other` dies here, freeing the OLD data
    }

    ~ByteBuffer() { delete[] data_; }

    friend void swap(ByteBuffer& a, ByteBuffer& b) noexcept
    {
        using std::swap;         // enable ADL for member swaps
        swap(a.data_, b.data_);  // swapping two pointers: cannot throw
        swap(a.size_, b.size_);
    }

private:
    unsigned char* data_ = nullptr;
    std::size_t size_ = 0;
};
```

Why copy-and-swap instead of a hand-written assignment? Because a hand-written
assignment must free the old resource *and* copy the new one, and if the copy
throws, you have destroyed the old data for nothing (basic guarantee at best).
With copy-and-swap, the copy happens *before* anything is touched, so an
exception leaves `*this` untouched. The cost: one extra move in the common
case, which the compiler usually elides. This is the kind of reasoning
interviewers want to hear - not the idiom's name, but *why it is safe*.

## 2.5 `const`, References, and the Aliasing Trap

Value semantics is a promise; **aliasing** is the way you break it. Two
names for the same object (`int& r = x; int* p = &x;`) create aliases, and
the moment you have aliases, "copying" can be self-referential, and mutation
can surprise.

The tools for taming aliasing:

1. **`const` is the default interface.** Prefer `const T&` parameters for
   read-only access to large objects: it avoids a copy *and* promises no
   mutation. `T&` says "I will mutate it"; `T&&` says "I will take its
   resources"; `T` (by value) says "give me my own copy."
2. **References are not pointers.** A reference cannot be null (well-formed
   code), cannot be rebound, and - from the optimizer's view - is an alias it
   must assume. This is why `const T&` is the *correct* way to pass large
   read-only data: it documents "this is *not* mine, and I will not take it."
3. **Restrict-like promises.** In C++ there is no portable `restrict`, but
   `__restrict__` exists in both GCC and Clang, and it is legal to use on
   raw pointers when you can prove no aliasing. Interviewers love this:
   "why is `restrict` unsafe?" - because if you lie to it, the optimizer
   produces code that assumes two pointers don't alias, and the results are
   UB.

The aliasing trap is the hidden engine behind many "impossible" bugs: a
function reads and writes through aliased pointers, the compiler reorders
based on the *no-alias* assumption it is allowed to make (or not), and the
program produces different results at different optimization levels. This is
exactly why Chapter 5 will push you toward `std::span<T>` and why Chapter 10
(data-oriented design) cares about how objects sit in memory.

## 2.6 Aggregate Initialization and the `= default` Tool

Two modern conveniences worth locking in early:

- **Aggregates**: a type with no user-declared or inherited constructors, no
  private/protected non-static data members, no virtual functions, and (C++20)
  no user-declared or inherited constructors at all - can be initialized with
  braces: `Point p{3, 4};`. This is how the capstone's small value types
  (prices, quantities, order IDs) will be written: plain data, value
  semantics, zero ceremony.
- **`= default`**: explicitly *requesting* a generated special member -
  `~Buffer() = default;`. It documents intent ("the generated one is fine"),
  and in the case of the destructor, keeps the class trivially destructible
  when all members are too. `= delete` does the opposite: `Buffer(const
  Buffer&) = delete;` makes copying a *compile-time* error. This is the tool
  that turns ownership mistakes into compilation failures, and it is the
  backbone of the move-only types of Chapter 3.

## Summary

- C++ has **value semantics** by default: objects contain their data; copies
  are independent. This is what makes stack allocation safe.
- Every class owns six **special member functions**. The **rule of zero**
  (write none when you manage no resource), **rule of three** (write all of
  dtor/copy-ctor/copy-assign when you manage one), and **rule of five** (add
  moves) encode real safety properties - the shallow-copy bug is what they
  exist to prevent.
- **Lifetimes** end at scope exit (automatic), program exit (static), or
  `delete` (dynamic). Destructors run at scope exit *no matter how* the scope
  is exited - the foundation of RAII.
- **Copy-and-swap** assignment is the safe pattern for hand-written copy
  assignment: strong exception safety, no duplicated logic.
- **Aliasing** is how value semantics breaks; `const`, references, and
  `__restrict__` are how you control it.
- `= default` and `= delete` turn ownership mistakes into compile-time
  errors.

**Next:** Chapter 3 puts move semantics to work - RAII, the rule of five in
production form, and ownership transfer as a *design*, not an accident.
