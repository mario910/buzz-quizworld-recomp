#pragma once
#include <array>
#include <cstdint>
#include <span>

// Read the typed fields returned by RPCN, retaining the original signed bytes
// and the guest's big-endian representation. Never manufacture ticket data.
namespace buzz_rpcn {
using Bytes = std::span<const uint8_t>;
inline uint32_t be(Bytes bytes) {
    uint32_t value = 0;
    for (auto byte : bytes) value = value * 256 + byte;
    return value;
}
inline bool parse(Bytes raw, std::array<Bytes, 10>& params) {
    if (raw.size() < 16 || be(raw.first(4)) != 0x21010000 ||
        be(raw.subspan(4,4)) != raw.size()-8) return false;
    auto node = [](Bytes& source, unsigned expected, Bytes& data) {
        if (source.size() < 4 || be(source.first(2)) != expected) return false;
        size_t length = be(source.subspan(2,2));
        if (length > source.size()-4) return false;
        data = source.subspan(4, length);
        source = source.subspan(4+length);
        return true;
    };
    raw = raw.subspan(8);
    Bytes body, signature;
    if (!node(raw, 0x3000, body) || !node(raw, 0x3002, signature) || !raw.empty()) return false;
    constexpr unsigned types[] = {8,1,7,7,2,4,8,4,8,1};
    constexpr unsigned sizes[] = {20,4,8,8,8,32,4,4,24,4};
    for (size_t i=0; i<params.size(); ++i)
        if (!node(body, types[i], params[i]) || params[i].size()!=sizes[i]) return false;
    unsigned extra = 0;
    while (!body.empty()) {
        Bytes field;
        if (body.size()<4 || !node(body, be(body.first(2)), field)) return false;
        ++extra;
    }
    return extra >= 2;
}
}
