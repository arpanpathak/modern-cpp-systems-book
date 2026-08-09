// ─────────────────────────────────────────────────────────────────────────────
// timer.hpp - Chapter 10: the measurement minimum.
// steady_clock, RAII scope timing. warm-up + enough iterations = the rule.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <chrono>
#include <cstdio>

struct ScopedTimer
{
    std::chrono::steady_clock::time_point start =
        std::chrono::steady_clock::now();

    explicit ScopedTimer(const char* label) : label_(label) {}

    ~ScopedTimer()
    {
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();
        std::printf("%-28s %8.2f ms\n", label_, ns / 1e6);
    }

private:
    const char* label_;
};
