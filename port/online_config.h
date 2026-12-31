#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

// The provider is configured outside the source and build trees. Both the
// launcher and the game fail closed if the endpoint is absent or invalid.
namespace buzz_revival {
using Address = std::array<uint8_t, 4>;
inline std::optional<Address> parse(std::string_view text) {
    Address ip{};
    for (unsigned i = 0; i < ip.size(); ++i) {
        const auto dot = text.find('.');
        if ((dot == text.npos) != (i == 3)) return {};
        const auto part = text.substr(0, dot);
        if (part.empty() || part.size() > 3 || (part.size() > 1 && part.front() == '0')) return {};
        const auto end = part.data() + part.size();
        auto result = std::from_chars(part.data(), end, ip[i]);
        if (result.ec != std::errc{} || result.ptr != end) return {};
        if (i != 3) text.remove_prefix(dot + 1);
    }
    if (!ip[0] || ip[0] >= 224) return {};
    return ip;
}

inline std::optional<Address> endpoint() {
#if defined(BUZZ_REVIVAL) && !defined(__ANDROID__)
    if (!std::getenv("BUZZ_ONLINE_DISABLED"))
        if (auto text = std::getenv("BUZZ_REVIVAL_IPV4")) return parse(text);
#endif
    return {};
}

inline bool attached() {
    return endpoint().has_value() && std::getenv("BUZZ_RPCN_PIPE");
}
}
