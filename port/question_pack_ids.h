#pragma once
#include <charconv>
#include <istream>
#include <map>
#include <ostream>
#include <set>
#include <string>
#include <vector>

namespace pack_ids {
struct Identity {
    std::string language, sha256;
    auto operator<=>(const Identity &) const = default;
};
using History = std::map<Identity, unsigned>;
using Occupied = std::map<std::string, std::set<unsigned>>;

// Each row is independent. A malformed line must not invalidate other bindings.
inline History read(std::istream &input) {
    History result;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.size() < 72 || line.size() > 73 || line[3] != '\t' || line[68] != '\t')
            continue;
        Identity key{line.substr(0, 3), line.substr(4, 64)};
        if (key.language.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos ||
            key.sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
            continue;
        unsigned id = 0;
        const auto end = line.data() + line.size();
        const auto parsed = std::from_chars(line.data() + 69, end, id);
        if (parsed.ec == std::errc{} && parsed.ptr == end && id >= 101 && id <= 9999)
            result.emplace(key, id);
    }
    return result;
}
inline void write(std::ostream &out, const History &history) {
    for (const auto &[key, number] : history)
        out << key.language << '\t' << key.sha256 << '\t' << number << '\n';
}

struct Request {
    Identity key;
    unsigned original;
    unsigned assigned = 0;
};
// Input order breaks ties only for new packs. Missing files don't block free slots.
inline void assign(std::vector<Request> &requests, Occupied occupied, const History &saved) {
    for (auto &req : requests) {
        const auto found = saved.find(req.key);
        if (found != saved.end() && occupied[req.key.language].insert(found->second).second)
            req.assigned = found->second;
    }
    for (auto &req : requests)
        if (!req.assigned && occupied[req.key.language].insert(req.original).second)
            req.assigned = req.original;
    for (auto &req : requests) {
        if (req.assigned)
            continue;
        auto &used = occupied[req.key.language];
        for (unsigned id = 101; id <= 9999; ++id)
            if (used.insert(id).second) {
                req.assigned = id;
                break;
            }
    }
}
inline void remember(History &history, const Identity &key, unsigned number) {
    // Drop the former owner of a reused slot, including an absent pack.
    std::erase_if(
        history, [&](const auto &row) { return row.first.language == key.language && row.second == number; });
    history[key] = number;
}
} // namespace pack_ids
