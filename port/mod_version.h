#pragma once
#include <array>
#include <string_view>

namespace buzz_mods {
// Compare decimal components without narrowing long version strings to integers.
inline bool versionAtLeast(std::string_view actual, std::string_view minimum) {
    using Parts = std::array<std::string_view, 3>;
    auto split = [](std::string_view s, Parts &out) {
        for (size_t i = 0; i < out.size(); ++i) {
            auto dot = s.find('.');
            if ((dot == s.npos) != (i == 2)) return false;
            auto part = s.substr(0, dot);
            if (part.empty() || part.find_first_not_of("0123456789") != part.npos) return false;
            while (part.size() > 1 && part.front() == '0') part.remove_prefix(1);
            out[i] = part;
            if (dot != s.npos) s.remove_prefix(dot + 1);
        }
        return true;
    };
    Parts a, b;
    if (!split(actual, a) || !split(minimum, b)) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].size() != b[i].size()) return a[i].size() > b[i].size();
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return true;
}
} // namespace buzz_mods
