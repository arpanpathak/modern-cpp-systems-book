// ─────────────────────────────────────────────────────────────────────────────
// span_slicing.cpp - Chapter 5: walking a packet with spans, safely.
//
// Build: clang++ -std=c++20 span_slicing.cpp -o span_slicing
// ─────────────────────────────────────────────────────────────────────────────
#include <algorithm>   // std::copy
#include <cstddef>     // std::size_t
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
    // reinterpret the first sizeof(QuoteHeader) bytes (a real decoder would
    // memcpy to avoid alignment/strict-aliasing traps; simplified here).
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
    // Build a fake packet: header bytes followed by 8 extra bytes.
    std::byte   packet[sizeof(QuoteHeader) + 8];
    const auto* hb = reinterpret_cast<const std::byte*>(&h);
    std::copy(hb, hb + sizeof(QuoteHeader), packet);
    decode(packet);      // array decays to span<const byte> implicitly
    return 0;
}
