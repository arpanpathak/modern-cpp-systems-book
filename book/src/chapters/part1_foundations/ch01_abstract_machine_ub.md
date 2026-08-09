# Chapter 1: The Abstract Machine & Undefined Behavior

> *"The compiler is not your enemy, and it is not your friend. It is a lawyer
> who believes everything you tell it - and will hold you to every word."*

Every systems interview - at NVIDIA, at a trading firm, anywhere - eventually
turns on one question: *what does this code actually do?* Not what you meant
it to do. Not what it did on your laptop last Tuesday. What the language
guarantees, what the compiler is allowed to assume, and what the hardware
finally executes. These three things live in three different worlds, and the
gap between them is where every interesting bug - and every interesting
interview question - lives.

This chapter builds the foundation the whole book stands on: the **abstract
machine** the C++ standard describes, the **object model** (what an object
is, where it lives, how long it lives), **value categories** (the five-way
split that governs how expressions behave), and **undefined behavior** - the
single most important, most misunderstood idea in the language. Every later
chapter - RAII, smart pointers, atomics, lock-free queues - is a tool for
staying inside the safe zone this chapter maps.

We assume C++20 throughout, with C++23 called out explicitly where it
matters. The reference implementation used for examples is `clang++ 17+` or
`g++ 13+` on Linux x86-64; everything here is portable.

## 1.1 Three Worlds: Source, Abstract Machine, Hardware

When you write C++, you are writing for an imaginary computer. The C++
standard describes it in precise, often tedious detail: it has an unbounded
memory, an infinite number of objects, and no cache, no pipelining, no
out-of-order execution. This imaginary computer is called the **abstract
machine**.

> **Primitive - the abstract machine.** The platform the C++ standard
> describes. All semantic rules (object lifetime, sequencing, races) are
> stated in terms of it. It is *not* your real computer.

The compiler's job is to translate your program so that it runs on the
**real hardware** - with its 64-byte cache lines, its out-of-order cores, its
speculative execution - while producing the same **observable behavior** the
abstract machine would. The rule that makes this legal is the **as-if rule**:

> **Primitive - the as-if rule.** A translation is valid if it preserves the
> program's observable behavior: reads and writes to volatile objects, and
> the order of reads/writes to atomic objects (§7). Everything else may be
> reordered, elided, or replaced, as long as the observable results match.

The as-if rule is why `a + b + c` might become `(a + b) + c` or be computed
at compile time, why a loop may be fully unrolled, why a function call may
disappear entirely. It is also why undefined behavior is dangerous: the
compiler is *allowed* to assume it never happens, and optimize accordingly.

The diagram shows the three worlds and the trap between the second and the
third:

![The three worlds of C++: source code defines rules for an abstract machine, which the compiler maps to real hardware; programs that violate the rules fall into the undefined-behavior zone](../../assets/ch01_abstract_machine.svg)

Read the diagram top to bottom on the left: your source is judged against the
rules of the abstract machine; the compiler then maps the abstract machine to
the hardware under the as-if rule. On the right is the pit: any program whose
execution steps outside the rules has **undefined behavior**, and from that
moment the compiler owes it nothing.

## 1.2 The Object Model

> **Primitive - object.** A region of storage (a set of bytes) with a type, a
> value, and a **lifetime**. An object is created by its initializer, and its
> lifetime ends when its storage is reused or released.

The object model is the answer to the question *"what is a variable,
really?"*. Four ideas do all the work:

1. **Objects live in storage.** An object is a region of memory. `int x = 5;`
   creates an object of type `int` whose storage holds the value `5`. That
   region has an address (obtainable with `&x`) and a size
   (`sizeof(int)`, typically 4 bytes on x86-64/aarch64).
2. **Every object has a lifetime.** The lifetime begins when storage with the
   correct alignment and size is obtained and initialization completes; it
   ends when the destructor runs (for class types) and the storage is
   released or reused. Using an object outside its lifetime is undefined
   behavior - this is the formal basis of the "use after free" bug.
3. **Objects have alignment.** Each type has an *alignment requirement* - the
   address (modulo the alignment) at which objects of that type may be
   placed. `alignof(int)` is 4 on x86-64, `alignof(double)` is 8, and
   `alignof(std::max_align_t)` is 16. Misaligned access is UB or, on some
   architectures, a hardware fault.
4. **Objects have storage duration.** The lifetime rules are governed by
   where the object lives:

   - **Automatic** - local variables; lifetime is the enclosing block.
   - **Static** - namespace-scope variables and `static` locals; lifetime is
     the whole program.
   - **Thread-local** (`thread_local`) - one object per thread; lifetime is
     the thread's.
   - **Dynamic** - created by a *new-expression*, destroyed by a
     *delete-expression*; lifetime is under your control. This is the one the
     book spends Chapters 2-4 teaching you to manage safely.

An interview-level way to think about storage duration: it answers "when
does this object's memory get reclaimed, and who does it?" Automatic
storage: the compiler, at block exit. Static: the runtime, at program exit.
Dynamic: *you* - and forgetting is a leak, while doing it twice is a crash.

## 1.3 Value Categories

Value categories are the most underrated concept in the language. They decide
which expressions can appear on the left of an assignment, which overloads
are selected, and whether a "move" happens at all. C++ has (since C++11)
*five* categories, usually drawn as a tree:

```
                 expression
                /          \
            glvalue        rvalue
           /       \      /       \
       lvalue    xvalue  prvalue   (xvalue is both glvalue and rvalue)
```

- **lvalue** ("locator value") - an expression that refers to an object or
  function that *has a name or address*. `x`, `*p`, `arr[3]`, `obj.member`.
- **prvalue** ("pure rvalue") - an expression that *computes a value* and has
  no identity: `42`, `a + b`, `std::string("hi")` (the temporary).
- **xvalue** ("expiring value") - an expression that refers to an object that
  is *about to be destroyed*: `std::move(x)` produces an xvalue.
- **glvalue** = lvalue or xvalue ("generalized lvalue") - has identity.
- **rvalue** = prvalue or xvalue - can bind to `T&&`, and (for class types)
  can be *moved from* rather than copied.

Why does this matter for systems programming? Because the **move** - the
transfer of a resource without copying it - is triggered by rvalues. When you
write `return std::vector<Order>{...};` the vector is an rvalue, so the
compiler moves (or elides) it instead of copying it. When you write
`auto b = a;` where `a` is an lvalue, you get a copy - unless you
deliberately say `std::move(a)`. Getting this wrong in hot code means copying
megabytes you meant to move; getting it wrong in interview code means
explaining why your "move constructor" was never called. Chapter 3 builds on
this.

## 1.4 Undefined Behavior: The Contract You Did Not Sign

> **Primitive - undefined behavior (UB).** Behavior for which the standard
> imposes no requirements. Anything may happen: a wrong value, a crash, a
> security hole - or, most insidiously, a program that works today and breaks
> when the compiler is upgraded, the flags change, or the input changes.

The C++ standard classifies behavior into three buckets:

- **Defined** - the standard specifies exactly what happens.
- **Implementation-defined** - the standard allows the implementation to
  choose, but it must document the choice (`sizeof(int)`, the result of
  right-shifting a negative number).
- **Undefined** - no requirements at all.

The canonical UB list (each item is a classic interview question):

| Category | Example | Why it is UB |
|---|---|---|
| Out-of-bounds access | `a[i]` with `i >= size` | Arrays have no runtime bounds; the abstract machine defines `a[i]` as `*(a+i)` for `i` in `[0, size)` |
| Null / dangling dereference | `*p` after `delete p` | The object no longer exists; §1.2 lifetime rules |
| Signed integer overflow | `INT_MAX + 1` | Mathematically undefined in C++ (unlike `unsigned`, which wraps) |
| Data race | two threads access one non-atomic object, one writes | The memory model (Ch. 7) forbids it outright |
| Invalid pointer arithmetic | `p + n` outside the array `p` points into | Pointer arithmetic is only defined within one array |
| `delete` twice / wrong kind | `delete` a `new[]`'d block | The deallocation function's behavior is undefined |
| `reinterpret_cast` to wrong type then use | reading a `float` as `int` | Objects may only be accessed through their dynamic type (strict aliasing) |

**Why does UB exist at all?** Three reasons, all about performance:

1. **Bounds checks are expensive.** `a[i]` maps to one machine instruction.
   A checked version would add a compare-and-branch to *every* array access.
2. **The compiler must be free to optimize.** If `int x = INT_MAX; x++;`
   had to "do something" on overflow, the compiler could not assume `x > 0`
   after `x++` and fold `if (x > 0)` to always-true. UB is what licenses
   the aggressive transformations that make C++ fast.
3. **The hardware is not the abstract machine.** The abstract machine has no
   cache, no speculation, no instruction reordering. The rules must leave
   room for the real machine to be different - or every program would have
   to carry the abstract machine's semantics into every hardware cycle.

This is the deep point an interviewer is probing: **UB is not a bug in your
program, it is a permission slip you hand the compiler.** The moment your
program enters UB, the compiler is licensed to reason about a program that
does not exist. The classic demonstration:

```cpp
// demon/ub_overflow.cpp - signed overflow lets the compiler assume anything
#include <climits>
#include <cstdio>

int main()
{
    int x = INT_MAX;     // x holds the largest representable int
    x += 1;              // UB: signed overflow (see the table above)
    // The compiler may reason: "x+1 never overflows, so x != INT_MAX",
    // and may fold any branch that checks x == INT_MAX to false.
    std::printf("x == %d\n", x);
    return 0;
}
```

Compile this with `-O2` and observe: the `printf` may print `INT_MIN`
(wrapping, what the hardware does) or `2147483647` (the compiler's reasoning
"overflows don't happen, so x is still what it was" - in fact, `clang -O2`
often prints the original value because it optimizes the whole thing away).
*Both* are correct behavior for a program with UB. That is the entire point:
once you step out of the rules, **no output is wrong**.

## 1.5 The As-If Rule in Action: What the Compiler May Do

The flip side of UB is the as-if rule's license to optimize. Two classic
patterns show how the abstract machine and the real machine diverge - and
both are interview gold.

**Example 1: dead code elimination assumes no UB.** A compiler may delete a
loop entirely if it can prove the result is unused *and* the loop has no
observable behavior. But a loop that would hit UB (say, an out-of-bounds
write that never happens because the loop is deleted) was already UB - the
compiler was fine either way.

**Example 2: speculation and reordering are the hardware's as-if.** The CPU
executes instructions out of order, speculates past branches, and forwards
stores - all while *appearing* to execute the abstract-machine order. The
illusion holds only if the program never races and never reads
out-of-bounds. That is why Chapters 7-9 spend so long on the memory model:
the hardware's reordering is invisible *only* to programs that follow the
rules.

The practical rule for systems code - and the one this book will enforce in
every chapter:

> **The memory-safety rule.** Never write code whose correctness depends on
> what the hardware "actually does" with an out-of-bounds access, an overflow,
> a dangling pointer, or a race. If the standard does not define it, it is a
> bug - even if the test passes.

## 1.6 How the Toolchain Enforces the Rules

Modern compilers give you *detectors*, not just warnings. Every systems
engineer should know the four levels of defense - in increasing strength:

1. **Compiler warnings** (`-Wall -Wextra -Wconversion -Wshadow`): catch
   obvious slips at compile time. Treat warnings as errors in CI
   (`-Werror`).
2. **Static analysis** (`clang-tidy`, `-fanalyzer` in GCC): find bugs across
   translation units and idioms - uninitialized reads, null dereferences,
   leaks.
3. **Dynamic analysis at runtime** (sanitizers): compile with
   `-fsanitize=address,undefined,thread` and run your tests. These are the
   workhorses:

   - **ASan** (Address Sanitizer) - catches out-of-bounds and use-after-free
     with a shadow memory map and a typical 1.5-2x slowdown.
   - **UBSan** (Undefined Behavior Sanitizer) - catches overflow, misaligned
     access, invalid casts, at near-zero cost.
   - **TSan** (Thread Sanitizer) - catches data races with vector-clock
     tracking.
4. **Hardware isolation** (ASLR, stack canaries, CHERI on experimental
   hardware): the OS and silicon's last line of defense.

The interview takeaway: a systems engineer does not *hope* the code is safe;
they *prove* it with the toolchain. When an interviewer asks "how would you
debug a use-after-free," the answer is not "stare at the code" - it is
"reproduce under ASan, then read the stack trace it prints."

## 1.7 Modern C++ vs. the C Heritages

C++ inherits C's memory model - and C's willingness to trust the programmer.
The difference this book exploits is that **modern C++ gives you tools to
make the trust unnecessary**:

- `std::array<T,N>` and `std::vector<T>` instead of raw arrays - bounds are
  known, `at()` is checked, `operator[]` is unchecked-but-honest about it.
- `std::span<T>` instead of `(T* data, size_t n)` pairs - the bounds travel
  with the data (Ch. 5).
- Smart pointers instead of raw owning pointers - the ownership is in the
  type (Ch. 4).
- `std::atomic<T>` instead of `volatile` - the memory model, made explicit
  (Ch. 7).
- Sanitizers and `-fno-exceptions -fno-rtti` builds that the trading and GPU
  worlds actually ship (Ch. 6).

Each of these is a chapter in this book. The unifying idea is the one this
chapter opened with: **the abstract machine's rules are the contract; the
modern library is how you keep it.** Every later chapter is a tool for
staying on the left side of the diagram - in the world of defined behavior.

## Summary

- C++ programs execute on an **abstract machine**; the **as-if rule** lets
  the compiler map that machine onto real hardware as long as **observable
  behavior** is preserved.
- An **object** is typed storage with a **lifetime**, governed by its
  **storage duration** (automatic, static, thread-local, dynamic).
- **Value categories** (lvalue/prvalue/xvalue) decide copying vs. moving -
  the basis of Chapter 3.
- **Undefined behavior** is the compiler's license to assume your program is
  well-behaved. Out-of-bounds, use-after-free, signed overflow, and data
  races are UB - with no obligation to fail loudly.
- The toolchain gives four levels of defense: warnings, static analysis,
  **sanitizers**, and hardware isolation. Use all of them.
- Modern C++'s standard library is a campaign to make memory safety the
  *default*, so that the UB zone shrinks to the places you deliberately
  leave it.

**Next:** Chapter 2 takes the object model and makes it useful - value
semantics, constructors and destructors, and the precise rules of object
lifetimes that RAII (Chapter 3) builds on.
