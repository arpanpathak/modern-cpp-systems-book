# Chapter 6: Error Handling Without Exceptions

> *"In a nanosecond world, exceptions are not an error channel - they are a
> failure mode. The error must be a value you can see, check, and propagate
> with the same rigor as the data itself."*

Production HFT systems and NVIDIA's CUDA ecosystem share a hard constraint
that most tutorial code ignores: **exceptions are off**. `-fno-exceptions`
is the default posture in trading systems (where `throw` on the hot path can
add microseconds to a call that must complete in nanoseconds) and a *hard
requirement* in CUDA kernel code (where `throw` is simply not permitted).
This chapter builds the modern, exception-free error-handling toolbox that
the rest of the book - and the capstone order book - uses: **error codes**,
**`std::optional`**, and **`std::expected`** (C++23; backported by
`tl::expected` for C++20), plus the composition idioms (`and_then`,
`transform_error`) that make error propagation read like a pipeline instead
of a `goto` forest.

> 📦 **Code companion:** the complete, buildable code for this chapter lives
> in [`code/ch06_expected/`](https://github.com/arpanpathak/modern-cpp-systems-book/tree/main/code/ch06_expected) in the repository.

## 6.1 Why Not Exceptions?

The diagram summarises the three tools and the *reason* they exist:

![Error handling without exceptions: the three tools - error codes, optional, expected - and the anatomy of std::expected as a value-or-error channel](../../assets/ch06_expected.svg)

The case against exceptions in low-latency systems is not ideological; it is
measurement:

1. **`-fno-exceptions` shrinks the binary and the cold path.** Exception
   support adds an unwind tables + personality-routine tax to every function
   that can be unwound. Disabling it removes the tax.
2. **The throw path is slow.** Throwing involves allocating an exception
   object, walking the stack with unwinder, and running destructors along
   the way - *microseconds* when the happy path is measured in nanoseconds.
3. **CUDA forbids them.** Device code cannot throw, so GPU-facing host code
   must agree on a convention the kernels share - and the convention is
   value-returned errors (Chapter 13's `cudaError_t`).
4. **The error is invisible.** `try/catch` splits the failure from the
   handling site across the stack; a returned error keeps them together and
   keeps the error in the type system.

The trade-off the industry accepts: **exceptions are for program-aborting
conditions** (out of memory, logic bugs) - which you also disable with
`noexcept` and `terminate` policies - and **every recoverable error is a
value**.

## 6.2 The Baseline: `[[nodiscard]]` Error Codes

The cheapest channel is the one C invented: return an integer code, set an
`errno`-style detail. Modern C++ keeps the idea but fixes the "easy to
ignore" weakness with `[[nodiscard]]` - the compiler *warns* (or, with
`-Werror`, refuses) when the caller drops the result:

```cpp
// demo/error_codes.cpp - nodiscard error codes, the baseline channel
#include <cstdio>

enum class ParseErr : int
{
    kOk           = 0,   // success - zero is the convention
    kTooShort     = 1,   // packet shorter than the header
    kBadChecksum  = 2,   // payload checksum mismatch
};

// The [[nodiscard]] attribute: the compiler warns if the caller discards
// the return value. "Cheap" + "hard to ignore" = the baseline channel.
[[nodiscard]] ParseErr parse_packet(const char* packet, std::size_t len)
{
    constexpr std::size_t kHeaderLen = 8;
    if (len < kHeaderLen)
    {
        return ParseErr::kTooShort;
    }
    // ... real parsing would verify the checksum here ...
    return ParseErr::kOk;
}

int main()
{
    char packet[16] = {0};
    const ParseErr err = parse_packet(packet, sizeof packet);
    if (err != ParseErr::kOk)
    {
        std::printf("parse failed: %d\n", static_cast<int>(err));
        return 1;
    }
    std::printf("parse ok\n");
    return 0;
}
```

When to use codes: **the error is expected, cheap, and stateless** - the
callee's contract is "this returns 0 or one of these known failures". When
the error needs *payload* ("what was the offending index?", "which system
call failed and what did errno say?"), codes become insufficient - that is
`std::expected`'s job.

## 6.3 `std::optional<T>`: The Value or Nothing

`std::optional<T>` models "a value, or the absence of a value" - no error
information at all. It is the right channel for lookups, parsing that can
simply *fail without a reason worth carrying*, and any API where `nullptr`
used to be the "not found" answer:

```cpp
// demo/optional_use.cpp - optional: value or nothing
#include <cstdio>
#include <optional>
#include <unordered_map>

// "Not found" is a state, not an error. Optional models it perfectly.
std::optional<double> lookup_price(const std::unordered_map<std::string, double>& book,
                                   const std::string& symbol)
{
    const auto it = book.find(symbol);
    if (it == book.end())
    {
        return std::nullopt;           // no value
    }
    return it->second;                 // a value
}

int main()
{
    std::unordered_map<std::string, double> book = {{"NVDA", 1245.75}};

    // has_value() / operator bool: is there a value?
    if (auto price = lookup_price(book, "NVDA"))
    {
        std::printf("NVDA = %.2f\n", *price);      // operator*: the value
    }

    // value_or: unwrap with a default - the ergonomic one-liner.
    std::printf("AAPL = %.2f\n",
                lookup_price(book, "AAPL").value_or(0.0));
    return 0;
}
```

The cost model worth knowing for interviews: `sizeof(std::optional<T>)` is
`sizeof(T) + padding` (typically one extra byte plus padding to `T`'s
alignment). For small types this is free in practice; for large types the
storage is embedded (no heap), so `optional` never allocates.

## 6.4 `std::expected<T, E>`: The Value *or* the Error, With Payload

`std::expected<T, E>` (C++23; `tl::expected` for C++20) is the exception
replacement *with a payload*. It holds either a `T` (the happy value) or an
`E` (the error, with whatever detail you choose), exactly one of them, and
it cannot be silently ignored if you are disciplined about `[[nodiscard]]`:

```cpp
// demo/expected_use.cpp - expected: value OR error with payload (C++23;
// compile with -std=c++23, or swap in tl::expected for C++20).
#include <cstdint>
#include <cstdio>
#include <expected>      // C++23: std::expected
#include <string>

// The error type carries a category AND a human-readable message. This is
// the "exception with payload" that -fno-exceptions builds still get.
enum class OrderErr
{
    kBadSymbol,      // symbol not in the book
    kBadQuantity,    // quantity not a positive integer
};

struct OrderError
{
    OrderErr   code;
    std::string what;      // detail; a real system would keep this
                           // out of the hot path (lazy stringification)
};

// parse: symbol=quantity -> order ID (the primary key in our book)
[[nodiscard]]
std::expected<std::int64_t, OrderError> parse_order(std::string_view line)
{
    const auto eq = line.find('=');
    if (eq == std::string_view::npos)
    {
        return std::unexpected(OrderError{OrderErr::kBadSymbol,
                                          "missing '='"});
    }
    // strtol-like parse; the full parser is the capstone's job (Ch. 16).
    std::int64_t qty = 0;
    for (char c : line.substr(eq + 1))
    {
        if (c < '0' || c > '9')
        {
            return std::unexpected(OrderError{OrderErr::kBadQuantity,
                                              "non-numeric quantity"});
        }
        qty = qty * 10 + (c - '0');
    }
    if (qty == 0)
    {
        return std::unexpected(OrderError{OrderErr::kBadQuantity,
                                          "zero quantity"});
    }
    return 42;   // (simplified: the real ID comes from a generator)
}

int main()
{
    // Callers MUST check: the result is [[nodiscard]].
    if (auto id = parse_order("NVDA=100"))
    {
        std::printf("order id = %lld\n", static_cast<long long>(*id));
    }
    else
    {
        // error(): the payload - category AND detail.
        std::printf("rejected: %s (%d)\n",
                    id.error().what.c_str(),
                    static_cast<int>(id.error().code));
    }
    return 0;
}
```

The anatomy to remember (and the diagram draws it): `expected` is a tagged
union of `T` and `E`, checked with `operator bool`/`has_value()`, unwrapped
with `operator*`/`value()` (which throws only if you *choose* the throwing
path - in `-fno-exceptions` builds you use `operator*` after checking),
and read with `error()`. There is no hidden state, no stack unwinding, and
no allocation: an `expected<T,E>` costs `max(sizeof(T), sizeof(E)) + 1`
bytes of storage - a value you can pass by value through a hot pipeline.

## 6.5 Composition: `and_then`, `transform`, `transform_error`

The real power of `expected` (and the interview answer to "how do you avoid
nested error checks?") is **composition**. Instead of a pyramid of
`if (failed) return error;`, you chain:

```cpp
// demo/expected_pipeline.cpp - chaining expected-returning steps
#include <cstdint>
#include <cstdio>
#include <expected>

struct Error { int code; };

// Three steps, each returning expected. None of them sees the others'
// error handling; the chain short-circuits on the first failure.
[[nodiscard]] std::expected<int, Error> read_port()   { return 8080; }
[[nodiscard]] std::expected<int, Error> validate(int) { return 200; }
[[nodiscard]] std::expected<std::int64_t, Error>
estimate_latency_us(int port) { return port * 5LL; }

int main()
{
    // and_then: if the left side holds a value, call f with it; if it
    // holds an error, skip f and propagate the error untouched.
    auto latency = read_port()
                   .and_then(validate)
                   .and_then(estimate_latency_us);

    if (latency)
    {
        std::printf("estimated latency = %lld us\n",
                    static_cast<long long>(*latency));
    }
    else
    {
        std::printf("failed with code %d\n", latency.error().code);
    }
    return 0;
}
```

The three combinators, in one line each:

- **`and_then(f)`** - value? run `f` (which also returns `expected`).
  Error? propagate. This is composition of *fallible* steps.
- **`transform(f)`** - value? apply pure `f` to it. Error? propagate. This
  is composition of *infallible* steps.
- **`transform_error(f)`** - error? remap it through `f` (add context,
  convert codes between layers). Value? untouched.

Together they give you exception-style *propagation* (short-circuit on
failure) with value-style *inspection* (the error is a first-class result) -
and none of the runtime cost. This is exactly how the capstone order book
validates orders in Chapter 16.

## 6.6 The Pragmatics: Which Channel, When?

The decision procedure this book uses everywhere:

1. **Can the operation fail at all?** No -> just return the value.
2. **Is "no result" a normal state** (lookup miss, optional field)?
   `std::optional<T>`.
3. **Is failure exceptional-but-recoverable, with payload?**
   `std::expected<T, E>` - the default for new systems code.
4. **Is the error a low-level code** (POSIX errno, `cudaError_t`, `int`)?
   Keep the code, wrap it in a `[[nodiscard]]` type, translate at the
   boundary.
5. **Can the program continue at all?** Out-of-memory, invariant broken,
   checksum disaster -> log, `abort()`/`terminate()`, restart. Even with
   exceptions enabled, these are not "handled" - they are *contained*.

And one more rule that matters more than any of the above: **never swallow
an error you did not understand.** The `[[nodiscard]]` discipline exists
because "we'll never see that error" is how silent data corruption ships. In
the interview, saying *"the error is a value, it flows through the type
system, and the compiler enforces that it is checked"* is the answer they
are listening for.

## Summary

- HFT and CUDA builds compile with **`-fno-exceptions`**: the error channel
  must be a value, not a stack walk.
- **Error codes** with `[[nodiscard]]` are the baseline: cheap, stateless,
  compiler-enforced.
- **`std::optional<T>`** models "value or nothing" for lookups and optional
  fields; zero allocation, ~one byte overhead.
- **`std::expected<T, E>`** models "value or error-with-payload" - the modern
  exception replacement, `max(sizeof(T), sizeof(E)) + 1` bytes, no
  unwinding.
- **`and_then` / `transform` / `transform_error`** compose fallible steps
  into short-circuiting pipelines without nesting.
- Choose the channel by decision procedure; **never swallow an error you
  did not understand.**

**Next:** Part III turns from memory to *time* - the C++ memory model,
races, and the atomics that make lock-free code possible.
