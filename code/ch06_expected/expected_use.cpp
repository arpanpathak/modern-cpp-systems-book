// ─────────────────────────────────────────────────────────────────────────────
// expected_use.cpp - Chapter 6: expected: value OR error with payload.
// std::expected is C++23; compile with -std=c++23 (clang 17+/gcc 13+),
// or swap in tl::expected (C++20) with `#include <tl/expected.hpp>`.
//
// Build: clang++ -std=c++23 expected_use.cpp -o expected_use
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdint>     // std::int64_t
#include <cstdio>
#include <expected>    // C++23: std::expected
#include <string>
#include <string_view>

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
