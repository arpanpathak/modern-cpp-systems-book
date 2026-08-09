# Chapter 5: Bounds Safety & the View Family — span, string_view, ranges

> *"The most dangerous line in C++ is not `*p = x`. It is
> `process(data, size)` - where the caller and the callee each think the
> other checked `size`."*

Chapter 4's ladder put ownership in the type system. This chapter fixes the
second great C++ memory bug: **bounds**. The classic raw-pointer interface -
`(T* data, size_t size)` - separates the pointer from its length, and every
call site must re-verify a contract the type system refused to encode.
`std::span<T>` (C++20) and `std::string_view` (C++17) are the fix: a pointer
*with* its bounds, as one type. The bounds can no longer drift, and the
borrowing contract is enforced by construction. We close with the modern
**ranges** layer (C++20) that composes views without copying - the zero-copy
idiom that low-latency systems rely on.

## 5.1 The View Family

> **Primitive - view.** A non-owning reference to a contiguous range of
> objects. A view stores a pointer (or iterator) and a length, never the
> data. Destroying a view destroys nothing; the underlying data's lifetime
> is the caller's responsibility.

Three members of the family, by element type:

| View | Elements | Since | From |
|---|---|---|---|
| `std::span<T>` | any `T` | C++20 | any contiguous range (`std::vector`, C arrays, `std::array`) |
| `std::string_view` | `char` | C++17 | `std::string`, string literals, `char*` |
| `std::span<const std::byte>` | bytes | C++20 | raw memory buffers |

The design is deliberately minimal - the diagram shows the whole idea:

![std::span: one type carrying a pointer and its length, borrowing from an owned buffer; the old (T*, size_t) pair is shown as the drift-prone alternative](../../assets/ch05_span.svg)

The properties that make views safe in *interfaces* (and hot topics in
interviews):

1. **They cannot be null.** A view is *always* a valid range: an empty view
   has `size() == 0` and a valid (possibly dangling) data pointer. The
   "null pointer" class of bugs disappears from the interface.
2. **The length is always right.** `span.size()` is the truth. There is no
   second argument to forget, swap, or miscalculate.
3. **They never free.** A view has no destructor that touches the data.
   Passing a view is a pure borrow - no ownership transfer, no refcount,
   no copy of the elements.
4. **They are trivially copyable and cheap.** `sizeof(std::span<T>)` is two
   words (pointer + length). Pass by value - that *is* the fast path.

## 5.2 Rewriting the Classic: `find_first` with `span`

Chapter 4's `find_first(const int* data, size_t size, int needle)` is the
exact pattern this chapter exists to retire:

```cpp
// demo/span_find_first.cpp - the same function, span-ified
#include <cstddef>     // std::size_t
#include <cstdio>
#include <span>        // std::span

// Before (Ch. 4): (const int*, size_t) - bounds could drift.
// After: span<const int> - the bounds ARE the type.
std::size_t find_first(std::span<const int> data, int needle)
{
    // data.size() is authoritative; there is no second argument.
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        if (data[i] == needle)
        {
            return i;
        }
    }
    return data.size();   // "not found" = size(), never an OOB index
}

int main()
{
    // Any contiguous range converts implicitly to span<const int>:
    int   c_array[] = {3, 1, 4, 1, 5};          // C array
    std::vector<int> vec = {3, 1, 4, 1, 5};     // vector
    std::array<int, 5> arr = {3, 1, 4, 1, 5};   // std::array

    std::printf("c-array:  %zu\n", find_first(c_array, 4));
    std::printf("vector:   %zu\n", find_first(vec, 4));
    std::printf("std::arr: %zu\n", find_first(arr, 4));
    return 0;
}
```

Notice what changed at the call sites: *nothing* needs a second argument, and
every container type works. This is the single highest-leverage refactor in
systems code: replacing `(T*, size_t)` with `std::span<T>` across an
interface removes an entire class of off-by-one and dangling-size bugs at
zero runtime cost.

## 5.3 `string_view`: The String That Never Copies

`std::string_view` is the same idea for character data. Its signature
advantage over `const std::string&` is that it accepts *any* string-like
input - `std::string`, `"literal"`, `char*` - without constructing a
temporary. A `const std::string&` parameter implicitly converts a string
literal into a temporary `std::string` (a heap allocation, if the literal is
longer than the SSO buffer). A `string_view` parameter does not allocate at
all - the literal's bytes are already in the binary's read-only data.

```cpp
// demo/string_view_use.cpp - views over string data, no allocation
#include <cstdio>
#include <string>
#include <string_view>

// Parse a "symbol=value" pair without copying either half.
// Returns a view into the ORIGINAL buffer - zero-copy by construction.
std::pair<std::string_view, std::string_view> split_kv(std::string_view line)
{
    // find returns npos ("not found") - always check before use.
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos)
    {
        return {line, {}};             // no '=': whole line is the key
    }
    return {line.substr(0, eq),            // key: view into `line`
            line.substr(eq + 1)};          // value: view into `line`
}

int main()
{
    const char* wire_data = "NVDA=1245.75";   // bytes from the network
    const auto [symbol, price] = split_kv(wire_data);   // no allocation
    std::printf("symbol=%s price=%s\n",
                std::string(symbol).c_str(),
                std::string(price).c_str());
    return 0;
}
```

**The one rule to remember about views** (and it is the interview answer to
"what's the danger of string_view?"): *a view does not own its data, so the
data must outlive the view.* Returning a `string_view` into a local
`std::string` is a dangling reference in disguise:

```cpp
std::string_view bad()   // DANGLING: the string dies at return
{
    std::string local = "temp";
    return local;        // view points at freed memory
}
```

Same lifetime discipline as a raw pointer, but now with bounds attached. The
safe version either returns the owning `std::string` or a view into storage
whose lifetime exceeds the caller's (a `static` literal, a parameter, a
member of a longer-lived object).

## 5.4 Slicing, Subspans, and `std::mdspan`

`span` is composable: `subspan(offset, count)`, `first(n)`, `last(n)` all
produce new spans with adjusted bounds - no pointer arithmetic, no risk.
This is the tool the HFT market-data decoders use to walk a packet:

```cpp
// demo/span_slicing.cpp - walking a packet with spans, safely
#include <cstdio>
#include <span>

struct QuoteHeader
{
    char   symbol[4];      // 4 bytes
    int    bid;            // 4 bytes
    int    ask;            // 4 bytes
};

// Decode a raw packet: first the header, then a tail of unknown length.
void decode(std::span<const std::byte> packet)
{
    // reinterpret the first sizeof(QuoteHeader) bytes (alignas check elided
    // for brevity - a real decoder would use memcpy or memcpy-like load).
    if (packet.size() < sizeof(QuoteHeader))
    {
        std::printf("packet too short\n");
        return;
    }
    const QuoteHeader* h =
        reinterpret_cast<const QuoteHeader*>(packet.data());

    // The tail is whatever is left - its length is KNOWN, so the next
    // stage can never read past the packet.
    const std::span<const std::byte> tail = packet.subspan(sizeof(QuoteHeader));
    std::printf("symbol=%.4s bid=%d ask=%d tail=%zu bytes\n",
                h->symbol, h->bid, h->ask, tail.size());
}

int main()
{
    QuoteHeader h{{'N', 'V', 'D', 'A'}, 1245, 1246};
    std::byte   extra[8] = {};
    // Build a fake packet: header bytes followed by 8 extra bytes.
    const auto* hb = reinterpret_cast<const std::byte*>(&h);
    std::byte   packet[sizeof(QuoteHeader) + 8];
    std::copy(hb, hb + sizeof(QuoteHeader), packet);
    decode(packet);      // array decays to span<const byte> implicitly
    return 0;
}
```

(For fixed-size multidimensional buffers, C++23's `std::mdspan` - the
successor to `std::span` for grids - adds extents and strides; the GPU
chapters' matrices use the same idea, and Chapter 10 returns to layout.)

## 5.5 Ranges: Composing Views Without Copying

C++20's **ranges** library generalises views into a *pipeline* model:
`v | std::views::filter(...) | std::views::transform(...)` produces a lazy
view chain that visits the underlying data exactly once, copying nothing.
For systems code the payoff is twofold: the intermediate storage that
`std::transform` chains used to allocate disappears, and the pipeline
expresses the data flow the way a fast path actually behaves.

```cpp
// demo/ranges_pipeline.cpp - lazy view pipeline, zero copies
#include <algorithm>   // ranges algorithms
#include <cstdio>
#include <ranges>
#include <vector>

int main()
{
    const std::vector<double> prices = {100.5, 99.0, 101.25, 98.75, 102.0};

    // Pipeline: keep prices >= 100, round to 2 decimals, take the first 3.
    // Nothing is materialised; each element flows through on demand.
    auto best = prices
              | std::views::filter([](double p) { return p >= 100.0; })
              | std::views::transform([](double p) { return p * 100.0; })
              | std::views::take(3);

    for (const double cents : best)
    {
        std::printf("%.0f cents\n", cents);
    }
    return 0;
}
```

For the interview, the two things to know about ranges are *laziness* (the
pipeline computes elements on demand - `take(3)` stops early, the filter
never over-runs) and *lifetime* (the pipeline borrows the source; the source
must outlive the range, exactly like `span`). Ranges are the modern
successor to hand-rolled loops; the capstone uses them in the benchmark
harness and the market-data decoder.

## 5.6 Views in the Hot Path: The Rules

When performance matters (and in this book it always does), the view rules
become concrete engineering choices:

1. **Pass views by value.** `void f(std::span<const T> s)` - two words,
   registers, no indirection. Never `const std::span<T>&` (a reference to a
   cheap type is pessimisation).
2. **`operator[]` is unchecked; `.at()` is checked.** Know which you are
   using. Hot decoders use `[]` after *proving* the index in range (often
   with a single upfront length check - exactly what `subspan`'s contract
   provides); debugging paths use `.at()`.
3. **Avoid `std::string` in decoders.** `string_view` into the packet, and
   convert only at the API boundary. A hot market-data path that builds a
   `std::string` per quote is a bug report waiting to happen.
4. **Views are not owners.** The owning side keeps the buffer alive; the
   view's lifetime never exceeds the buffer's. Enforce with RAII on the
   owner, discipline on the view.

## Summary

- **Views** (`std::span<T>`, `std::string_view`) are non-owning pointer +
   length pairs: never null, always correctly sized, never freeing, cheap to
   copy.
- **`span`** replaces the `(T*, size_t)` interface - the highest-leverage
   bounds-safety refactor in systems code, at zero runtime cost.
- **`string_view`** accepts any string-like input without allocation - but
   the data must outlive the view (the classic dangling-view interview
   question).
- **Slicing** (`subspan`, `first`, `last`) makes walking packets safe;
   `std::mdspan` extends the idea to N dimensions.
- **Ranges** compose lazy, zero-copy pipelines; laziness and lifetime are
   the two properties to master.
- Views are **borrows**; the owner keeps the buffer alive. RAII on the
   owner, discipline on the view.

**Next:** Chapter 6 turns to the third pillar of memory-safe systems code -
error handling without exceptions, the standard practice in HFT and CUDA
builds.
