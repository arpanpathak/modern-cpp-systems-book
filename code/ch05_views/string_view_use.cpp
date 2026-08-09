// ─────────────────────────────────────────────────────────────────────────────
// string_view_use.cpp - Chapter 5: views over string data, no allocation.
//
// Build: clang++ -std=c++20 string_view_use.cpp -o string_view_use
// ─────────────────────────────────────────────────────────────────────────────
#include <cstddef>     // std::size_t
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>     // std::pair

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
