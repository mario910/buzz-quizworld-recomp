#pragma once
#include "unzip.h"
#include "mod_catalog.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// Full PAK replacements are snapshots relative to the disc, never to the
// preceding mod. Compare decompressed entries, not ZIP offsets or timestamps.
namespace buzz_mods::merge {
namespace fs = std::filesystem;
using Bytes = std::optional<std::string>; // nullopt denotes a missing member
inline void check(bool ok, const std::string &message) {
    if (!ok) throw std::runtime_error(message);
}

inline bool textFile(const std::string &s) {
    if (s.size() > 2 * 1024 * 1024) return false;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i++];
        if (c < 128) {
            if ((c < 32 && c != '\r' && c != '\n' && c != '\t') || c == 127) return false;
            continue;
        }
        if (c < 0xc2 || c > 0xf4) return false;
        int n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (i + n > s.size()) return false;
        unsigned char next = s[i];
        if ((c == 0xe0 && next < 0xa0) || (c == 0xed && next >= 0xa0) ||
            (c == 0xf0 && next < 0x90) || (c == 0xf4 && next >= 0x90)) return false;
        while (n--) if ((s[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}
using Lines = std::vector<std::string>;
inline Lines lines(const std::string &s) {
    Lines out;
    for (size_t i = 0; i < s.size();) {
        const auto end = s.find('\n', i);
        const auto next = end == s.npos ? s.size() : end + 1;
        out.push_back(s.substr(i, next - i));
        i = next;
    }
    return out;
}
struct Edit {
    size_t end;
    std::string replacement;
};
inline std::string mergeText(const std::string &name, const std::string &base, const std::vector<Bytes> &versions) {
    const auto dot = name.rfind('.');
    static const std::set<std::string> types{".lua", ".clu", ".txt", ".csv", ".ini", ".cfg", ".xml", ".json"};
    check(dot != name.npos && types.count(name.substr(dot)) && textFile(base), name);
    const auto original = lines(base);
    std::map<size_t, Edit> edits;
    auto add = [&](size_t start, size_t end, std::string replacement) {
        auto [it, fresh] = edits.emplace(start, Edit{end, replacement});
        if (!fresh && (it->second.end != end || it->second.replacement != replacement))
            throw std::runtime_error(name + " line " + std::to_string(start + 1));
    };
    for (const auto &version : versions) {
        check(version && textFile(*version), name);
        const auto changed = lines(*version);
        if (original.size() == changed.size()) {
            for (size_t i = 0; i < original.size(); ++i)
                if (original[i] != changed[i]) add(i, i + 1, changed[i]);
        } else {
            // Conservatively treat everything between the matching prefix
            // and suffix as one hunk when a mod inserts or deletes lines.
            size_t a = 0, b = original.size(), c = changed.size();
            while (a < b && a < c && original[a] == changed[a]) ++a;
            while (b > a && c > a && original[b-1] == changed[c-1]) { --b; --c; }
            std::string replacement;
            for (size_t i = a; i < c; ++i) replacement += changed[i];
            add(a, b, std::move(replacement));
        }
    }
    std::string out;
    size_t pos = 0;
    for (const auto &[start, edit] : edits) {
        check(start >= pos, name + " line " + std::to_string(start + 1));
        while (pos < start) out += original[pos++];
        out += edit.replacement;
        pos = edit.end;
    }
    while (pos < original.size()) out += original[pos++];
    return out;
}

// All literal matches use the same unmodified source. No cascading substitutions.
inline std::string patchText(const std::string &name, const std::string &source, const std::vector<Patch> &patches) {
    check(textFile(source), name + " requires text source");
    std::map<size_t, Edit> edits;
    size_t budget = 0;
    for (const auto &p : patches) {
        check(!p.find.empty() && textFile(p.value) && (p.op == "replace" || p.op == "remove" ||
              p.op == "insertBefore" || p.op == "insertAfter"), name);
        size_t pos = 0, hits = 0;
        while ((pos = source.find(p.find, pos)) != source.npos) {
            check(++hits <= p.count, name + " ambiguous patch");
            size_t end = pos + p.find.size();
            auto replacement = p.value;
            if (p.op == "insertBefore") replacement += p.find;
            if (p.op == "insertAfter") replacement = p.find + replacement;
            auto [it, fresh] = edits.emplace(pos, Edit{end, replacement});
            check(fresh || (it->second.end == end && it->second.replacement == replacement),
                  name + " conflicting patch");
            if (fresh) budget += replacement.size();
            check(budget <= 2 * 1024 * 1024, name + " patch too large");
            pos = end;
        }
        check(hits == p.count, name + " missing patch match");
    }
    std::string out;
    size_t pos = 0;
    for (const auto &[start, edit] : edits) {
        check(start >= pos, name + " overlapping patches");
        out.append(source, pos, start-pos);
        out += edit.replacement;
        pos = edit.end;
    }
    out.append(source, pos);
    check(textFile(out), name + " invalid result");
    return out;
}

// Stream the result as ZIP32, keeping the 16-byte alignment used by Studio.
class Writer {
    std::ofstream file;
    std::string directory;
    unsigned count = 0;
    static void put(std::string &s, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) s += char(v >> (8*i));
    }
public:
    explicit Writer(const fs::path &path) : file(path, std::ios::binary) {
        file.exceptions(std::ios::badbit | std::ios::failbit);
    }
    void add(const std::string &name, const std::string &data) {
        const auto pos = uint64_t(file.tellp());
        check(pos + data.size() < 0xf0000000ULL && count < 65534, "merged PAK too large");
        const auto pad = (16 - (pos + 30 + name.size()) % 16) % 16;
        std::string head;
        put(head, 20, 2);
        put(head, 0, 4);
        put(head, 0x00210000, 4);
        put(head, ::crc32(0, reinterpret_cast<const Bytef *>(data.data()), unsigned(data.size())), 4);
        put(head, uint32_t(data.size()), 4);
        put(head, uint32_t(data.size()), 4);
        put(head, uint32_t(name.size()), 2);
        put(head, 0, 2);
        file << std::string(pad, '\0') << "PK\003\004" << head << name << data;
        directory += "PK\001\002";
        put(directory, 20, 2);
        directory += head;
        directory.append(10, '\0');
        put(directory, uint32_t(pos + pad), 4);
        directory += name;
        ++count;
    }
    void finish() {
        check(count && directory.size() <= 16 * 1024 * 1024, "invalid merged directory");
        std::string end("PK\005\006");
        put(end, 0, 4);
        put(end, count, 2);
        put(end, count, 2);
        put(end, uint32_t(directory.size()), 4);
        put(end, uint32_t(file.tellp()), 4);
        put(end, 0, 2);
        file << directory << end;
        file.close();
    }
};

template<class Archive> struct Reader {
    Archive archive;
    std::map<std::string, unz64_file_pos> index;
    Reader(const fs::path &path, std::vector<std::string> &names, std::map<std::string, std::string> &known)
        : archive(path) {
        auto z = archive.zip;
        int status = unzGoToFirstFile(z);
        uint64_t bytes = 0;
        while (status == UNZ_OK) {
            unz_file_info64 info{};
            unz64_file_pos pos{};
            char raw[1024]{};
            check(unzGetCurrentFileInfo64(z, &info, raw, sizeof(raw), nullptr, 0, nullptr, 0) == UNZ_OK &&
                  info.size_filename && info.size_filename < sizeof(raw) &&
                  info.uncompressed_size <= 512ULL * 1024 * 1024 &&
                  unzGetFilePos64(z, &pos) == UNZ_OK, "invalid PAK member");
            bytes += info.uncompressed_size;
            const std::string key(raw, info.size_filename);
            check(bytes <= 1024ULL * 1024 * 1024 && key.front() != '/' &&
                  key.find('\0') == key.npos && key.find("..") == key.npos &&
                  key.find_first_of("\\:") == key.npos && index.emplace(key, pos).second, "invalid PAK directory");
            auto folded = key;
            for (auto &ch : folded) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
            auto [it, fresh] = known.emplace(folded, key);
            check(known.size() <= 65534 && it->second == key, "ambiguous PAK member");
            if (fresh) names.push_back(key);
            status = unzGoToNextFile(z);
        }
        check(status == UNZ_END_OF_LIST_OF_FILE && !index.empty(), "invalid PAK");
    }
    Bytes read(const std::string &key) {
        auto it = index.find(key);
        if (it == index.end()) return {};
        auto z = archive.zip;
        unz_file_info64 info{};
        check(unzGoToFilePos64(z, &it->second) == UNZ_OK &&
              unzGetCurrentFileInfo64(z, &info, nullptr, 0, nullptr, 0, nullptr, 0) == UNZ_OK &&
              unzOpenCurrentFile(z) == UNZ_OK, key);
        std::string data(static_cast<size_t>(info.uncompressed_size), '\0');
        size_t used = 0;
        while (used < data.size()) {
            int n = unzReadCurrentFile(z, data.data()+used, unsigned(data.size()-used));
            if (n <= 0) break;
            used += size_t(n);
        }
        check(unzCloseCurrentFile(z) == UNZ_OK && used == data.size(), key);
        return data;
    }
};

template<class Archive>
void combine(const fs::path &basePath, const std::vector<fs::path> &mods, const fs::path &output,
             const std::vector<Patch> &patches = {}, const std::set<fs::path> &sparse = {}) {
    std::vector<std::string> names;
    std::map<std::string, std::string> known;
    // A mod can introduce a new voice bank. All other overlays require a
    // real base archive so an unreadable disc never becomes an empty base.
    std::unique_ptr<Reader<Archive>> base;
    if (!basePath.empty())
        base = std::make_unique<Reader<Archive>>(basePath, names, known);
    else
        check(!mods.empty() && patches.empty() && std::all_of(mods.begin(), mods.end(),
              [&](const auto &path) { return sparse.count(path); }), "missing base archive");
    std::vector<std::unique_ptr<Reader<Archive>>> readers;
    check(mods.size() <= 64, "too many PAKs");
    for (const auto &p : mods) readers.push_back(std::make_unique<Reader<Archive>>(p, names, known));
    std::map<std::string, std::vector<Patch>> changes;
    for (const auto &patch : patches) {
        check(base && base->index.count(patch.target), "missing patch target: " + patch.target);
        changes[patch.target].push_back(patch);
    }
    Writer writer(output);
    for (const auto &name : names) {
        auto original = base ? base->read(name) : Bytes{};
        std::vector<Bytes> versions;
        size_t size = 0;
        for (size_t r = 0; r < readers.size(); ++r) {
            auto v = readers[r]->read(name);
            if (!v && sparse.count(mods[r])) continue;
            // Missing members may mean a different disc revision or an
            // incomplete archive. Never infer a deletion from absence.
            check(!original || v.has_value(), "missing original member: " + name);
            if (v == original) continue;
            if (std::find(versions.begin(), versions.end(), v) != versions.end()) continue;
            size += v ? v->size() : 0;
            check(versions.empty() || (original && size <= 32 * 1024 * 1024), name);
            versions.push_back(std::move(v));
        }
        if (changes.count(name)) {
            auto patched = patchText(name, *original, changes.at(name));
            if (patched != *original && std::find(versions.begin(), versions.end(), patched) == versions.end())
                versions.emplace_back(std::move(patched));
        }
        if (versions.size() > 1) writer.add(name, mergeText(name, *original, versions));
        else if (const auto &v = versions.empty() ? original : versions.front(); v) writer.add(name, *v);
    }
    writer.finish();
}
} // namespace buzz_mods::merge
