// ─────────────────────────────────────────────────────────────────────────────
// optional_use.cpp - Chapter 6: optional: value or nothing.
//
// Build: clang++ -std=c++20 optional_use.cpp -o optional_use
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <optional>
#include <string>
#include <unordered_map>

// "Not found" is a state, not an error. Optional models it perfectly.
std::optional<double> lookup_price(
    const std::unordered_map<std::string, double>& book,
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
