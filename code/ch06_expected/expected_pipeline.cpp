// ─────────────────────────────────────────────────────────────────────────────
// expected_pipeline.cpp - Chapter 6: chaining expected-returning steps.
// C++23 std::expected; compile with -std=c++23 (or use tl::expected on 20).
//
// Build: clang++ -std=c++23 expected_pipeline.cpp -o expected_pipeline
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdint>     // std::int64_t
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
