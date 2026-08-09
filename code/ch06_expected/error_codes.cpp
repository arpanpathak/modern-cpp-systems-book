// ─────────────────────────────────────────────────────────────────────────────
// error_codes.cpp - Chapter 6: nodiscard error codes, the baseline channel.
//
// Build: clang++ -std=c++20 error_codes.cpp -o error_codes
// ─────────────────────────────────────────────────────────────────────────────
#include <cstddef>     // std::size_t
#include <cstdio>

enum class ParseErr : int
{
    kOk           = 0,   // success - zero is the convention
    kTooShort     = 1,   // packet shorter than the header
    kBadChecksum  = 2,   // payload checksum mismatch
};

// The [[nodiscard]] attribute: the compiler warns if the caller discards
// the return value. "Cheap" + "hard to ignore" = the baseline channel.
[[nodiscard]] ParseErr parse_packet(const char* /*packet*/, std::size_t len)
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
