// Relocate Studio's stored ZIP without decoding or recompressing media.
// Layouts mirror studio/src/pack_codec.cpp and pack_builder.cpp.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "unzip.h"
#include <bit>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <zlib.h>

namespace relocation {
using std::string;
using std::to_string;
using IDs = std::set<unsigned>;
inline void require(bool ok) {
    if (!ok)
        throw std::runtime_error("unsupported or inconsistent Studio pack metadata");
}
inline unsigned get(const string &s, size_t p, int width = 4, bool big = true) {
    unsigned v = 0;
    for (int i = 0; i < width; ++i)
        v = (v << 8) | (unsigned char)s.at(p + (big ? i : width - 1 - i));
    return v;
}
inline void put(string &s, size_t p, unsigned v, int width = 4, bool big = true) {
    for (int i = 0; i < width; ++i, v >>= 8)
        s.at(p + (big ? width - 1 - i : i)) = char(v);
    require(!v);
}
inline string word(unsigned v, int width = 4, bool big = true) {
    string s(width, 0);
    put(s, 0, v, width, big);
    return s;
}
inline string folder(unsigned id) {
    return "PACK" + to_string(10000 + id).substr(1);
}
inline string hash(const string &key) {
    return to_string(
        int32_t(crc32(0, (const Bytef *)key.data(), (uInt)key.size()) ^ 0xffffffffu ^ 0xfabcdef7u));
}

// Flat Lua 5.1 chunks emitted by Studio. Constants can be shared by pack
// IDs, category IDs and question counts. Retarget individual LOADKs only.
struct Chunk {
    string prefix, tail;
    std::vector<string> constants;
    size_t code, count;
    explicit Chunk(const string &data) {
        require(data.compare(0, 12, "\x1bLua\x51\0\0\4\4\4\4\0", 12) == 0);
        code = 32ull + get(data, 12);
        count = get(data, code - 4);
        size_t pos = code + count * 4;
        const unsigned n = get(data, pos);
        require(n < 262144);
        prefix = data.substr(0, pos);
        pos += 4;
        for (unsigned i = 0; i < n; ++i) {
            const size_t start = pos;
            switch (data.at(pos++)) {
            case 0:
                break;
            case 1:
                ++pos;
                break;
            case 3:
                pos += 4;
                break;
            case 4:
                pos += 4ull + get(data, pos);
                break;
            default:
                require(false);
            }
            require(pos <= data.size());
            constants.push_back(data.substr(start, pos - start));
        }
        require(get(data, pos) == 0);
        tail = data.substr(pos);
    }
    template <class F> void arguments(F visit) {
        string fn;
        for (size_t i = 0; i < count; ++i) {
            const auto pos = code + i * 4;
            const auto op = get(prefix, pos);
            if ((op & 63) == 5)
                fn = constants.at(op >> 14).substr(5);
            if ((op & 63) != 1)
                continue;
            const auto &c = constants.at(op >> 14);
            if (c.front() != 3)
                continue;
            const float old = std::bit_cast<float>(get(c, 1));
            const float value = visit(fn.c_str(), (op >> 6) & 255, old);
            if (old == value)
                continue;
            require(constants.size() < 262144);
            put(prefix, pos, (op & 0x3fff) | (unsigned(constants.size()) << 14));
            constants.push_back("\3" + word(std::bit_cast<unsigned>(value)));
        }
    }
    IDs categories(unsigned pack) {
        IDs result;
        unsigned registrations = 0;
        arguments([&](std::string_view fn, unsigned arg, float v) {
            require(fn == "AddQuestionCategoryItem");
            if (arg == 1)
                require(v >= 500 && v <= 999 && unsigned(v) == v && result.insert(unsigned(v)).second);
            if (arg == 7) {
                require(v == pack);
                ++registrations;
            }
            return v;
        });
        require(!result.empty() && registrations == result.size());
        return result;
    }
    string bytes() const {
        string s = prefix + word(unsigned(constants.size()));
        for (auto &c : constants)
            s += c;
        return s + tail;
    }
};

struct Mapping {
    unsigned from, to;
    std::map<unsigned, unsigned> cats;
    std::map<string, string> hashes;
    string rename(string name) const {
        for (const string &prefix :
             {"@buzz/pool/p" + to_string(from) + "_", "BuzzRoundFix_p" + to_string(from) + "PackGame", "p" + to_string(from) + "_", "p" + to_string(from) + "PackGame",
              "PackTitlePk" + to_string(from) + "Pack", "PackDescPk" + to_string(from) + "Pack",
              "CAT_PK" + to_string(from) + "_"}) {
            if (name.starts_with(prefix))
                return name.replace(prefix.find(to_string(from)), to_string(from).size(), to_string(to));
        }
        return name == folder(from) ? folder(to) : name;
    }
    string script(const string &data) {
        Chunk chunk(data);
        // Studio registers each local history bank as IncludeScript(path,
        // concatenated ten-digit speech IDs). Retarget only its LOADK pair,
        // never other numeric strings or user text in the constant table.
        std::set<unsigned> rewritten;
        for (size_t i = 1; i < chunk.count; ++i) {
            const auto arg = get(chunk.prefix, chunk.code + i * 4);
            if ((arg & 0x3fff) != (1 | (2 << 6))) continue;
            const auto path = get(chunk.prefix, chunk.code + (i - 1) * 4);
            if ((path & 0x3fff) != (1 | (1 << 6))) continue;
            const auto &key = chunk.constants.at(path >> 14);
            if (key.front() != 4 || key.compare(5, 11, "@buzz/pool/")) continue;
            if (!rewritten.insert(arg >> 14).second) continue;
            auto &ids = chunk.constants.at(arg >> 14);
            require(ids.front() == 4 && ids.size() >= 16 && (ids.size() - 6) % 10 == 0);
            for (size_t j = 5; j + 10 < ids.size(); j += 10) {
                require(ids.compare(j, 5, "6" + folder(from).substr(4)) == 0);
                ids.replace(j, 5, "6" + folder(to).substr(4));
            }
        }
        for (auto &c : chunk.constants) {
            if (c.front() != 4)
                continue;
            require(c.size() >= 6 && !c.back());
            const auto name = c.substr(5, c.size() - 6), replacement = rename(name);
            if (name == replacement)
                continue;
            hashes[hash(name)] = hash(replacement);
            c = "\4" + word(unsigned(replacement.size() + 1)) + replacement + '\0';
        }
        // The compact template has seven arguments. The full game puts
        // a version field first, then repeats the ID in slots two and three.
        bool compact = false;
        for (size_t i = 0; i < chunk.count; ++i) {
            const auto op = get(chunk.prefix, chunk.code + i * 4);
            if ((op & 63) == 28) {
                compact = (op >> 23) == 8;
                break;
            }
        }
        chunk.arguments([&](std::string_view fn, unsigned arg, float v) -> float {
            if (fn == "AddQuestionCategoryItem" && (arg == 1 || arg == 4) && v != 0) {
                require(v >= 500 && v <= 999 && unsigned(v) == v);
                return float(cats.at(unsigned(v)));
            }
            if ((fn == "AddQuestionCategoryItem" && arg == 7) ||
                (fn == "AddPackInfo" && (compact ? arg == 1 : (arg == 2 || arg == 3)))) {
                require(v == from);
                return float(to);
            }
            // Extra round IDs use 32 slots per category beyond the normal pack blocks.
            if (fn == "AddRoundNew" && arg == 1 && v >= 10000000) {
                // A mixed pack can register over 32 tickets per category
                // across both multiplayer plans. Keep the legacy range intact.
                const unsigned base = v >= 10100000 ? 10100000 : 10000000;
                require(v < base + 32000 && unsigned(v) == v);
                const auto offset = unsigned(v) - base;
                return float(base + cats.at(offset / 32) * 32 + offset % 32);
            }
            if ((fn == "AddGame" && arg == 2) || (fn == "AddRoundNew" && arg == 1)) {
                require(v >= from * 1000 && v < (from + 1) * 1000);
                return (v - from * 1000) + to * 1000;
            }
            return v;
        });
        return chunk.bytes();
    }
    string namedText(const string &data) const {
        require(data.starts_with("\xef\xbb\xbf"));
        string result = data.substr(0, 3);
        std::set<string> seen;
        for (size_t pos = 3; pos < data.size();) {
            const auto space = data.find(' ', pos), end = data.find('\n', pos);
            require(space < end && end != string::npos);
            auto key = data.substr(pos, space - pos);
            if (hashes.count(key))
                key = hashes.at(key);
            require(seen.insert(key).second);
            result += key + data.substr(space, end + 1 - space);
            pos = end + 1;
        }
        require(seen.count(hash("PackTitlePk" + to_string(to) + "Pack")));
        return result;
    }
    unsigned question(unsigned id) const {
        require(id / 100000 == from);
        return to * 100000 + id % 100000;
    }
    unsigned media(unsigned id) const {
        constexpr unsigned movies = 20000, music = movies + 9899 * 512, extended = music + 9899 * 65536;
        if (id < movies)
            return id; // local image slot
        unsigned base = id < music ? movies : id < extended ? music : extended;
        unsigned stride = id < music ? 512 : id < extended ? 65536 : 1536;
        require((id - base) / stride == from - 101);
        return base + (to - 101) * stride + (id - base) % stride;
    }
    void round(string &data, bool big) const {
        auto read = [&](size_t p, int n = 4) { return get(data, p, n, big); };
        auto write = [&](size_t p, unsigned v, int n = 4) { put(data, p, v, n, big); };
        require(read(0, 2) == 0xfffe && read(4, 2) == 1003 && read(8) == 11 && read(12) == 0x17c &&
                read(18, 2) == from);
        write(18, to, 2);
        auto name = rename(data.substr(20, 24));
        require(name.size() <= 24 || name.at(24) == 0);
        name.resize(24, 0);
        data.replace(20, 24, name);
        for (unsigned section : {0, 1, 3, 5, 7, 8, 9}) {
            const size_t row = 0x17c + 8 * section, p = read(row), n = read(row + 4, 2);
            require(data.at(row + 6) == section);
            if (!n)
                continue;
            if (section < 7) {
                for (size_t i = 0; i < n; ++i) {
                    if (section == 0) {
                        for (auto off : {0, 4})
                            write(p + i * 16 + off, media(read(p + i * 16 + off)));
                    } else if (section == 5)
                        write(p + i * 2, cats.at(read(p + i * 2, 2)), 2);
                    else {
                        const auto q = p + i * (section == 1 ? 36 : 8);
                        write(q, question(read(q)));
                    }
                }
                continue;
            }
            // Sorted keys, lower/upper bounds and bucket keys all move together.
            auto key = [&](size_t at) {
                const auto v = read(at);
                write(at, section == 7 ? media(v) : section == 8 ? question(v) : cats.at(v));
            };
            if (!read(p + 16))
                continue;
            key(p);
            key(p + 4);
            for (auto off : {8, 16}) {
                const size_t entries = read(p + off), start = read(p + off + 4);
                require(entries <= 65535 && start + entries * 8 <= data.size());
                for (size_t i = 0; i < entries; ++i)
                    key(start + 8 * i);
            }
        }
    }
    string path(const string &name) const {
        const auto start = name.rfind('/') + 1;
        auto file = name.substr(start);
        if (name.find("/ROUNDS/") != string::npos)
            file = rename(file);
        else if (file.ends_with(".rsf") || (file.ends_with(".sdi") && file.starts_with("1"))) {
            const bool speech = name.find("/SPEECH/") != string::npos;
            require(file.size() > 5 && file.front() == (speech ? '6' : '1'));
            unsigned v = 0;
            auto last = file.data() + file.size() - 4;
            auto parsed = std::from_chars(file.data() + 1, last, v);
            require(parsed.ec == std::errc{} && parsed.ptr == last);
            auto digits = to_string(speech ? question(v) : media(v));
            const size_t width = speech ? 9 : 6;
            if (digits.size() < width)
                digits.insert(0, width - digits.size(), '0');
            file = file.substr(0, 1) + digits + file.substr(file.size() - 4);
        }
        return name.substr(0, start) + file;
    }
};

inline string metadata(unzFile zip, unsigned size) {
    require(size <= 16 * 1024 * 1024 && unzOpenCurrentFile(zip) == UNZ_OK);
    string data(size, 0);
    int n = unzReadCurrentFile(zip, data.data(), size);
    require(unzCloseCurrentFile(zip) == UNZ_OK && n == int(size));
    return data;
}

// Keep media streaming and preserve the engine's 16-byte alignment.
inline void copyArchive(unzFile zip, Mapping &map, const std::filesystem::path &destination) {
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(destination, std::ios::binary);
    std::set<string> names;
    string central;
    std::array<char, 65536> buffer;
    auto le = [](unsigned n, int width = 4) { return word(n, width, false); };
    std::map<string, string> scripts;
    for (int pass = 0; pass < 2; ++pass) {
        int status = unzGoToFirstFile(zip);
        for (; status == UNZ_OK; status = unzGoToNextFile(zip)) {
            unz_file_info64 info{};
            char raw[512]{};
            require(unzGetCurrentFileInfo64(zip, &info, raw, sizeof raw, nullptr, 0, nullptr, 0) == UNZ_OK &&
                    info.size_filename < sizeof raw && info.size_filename == strlen(raw) &&
                    !info.compression_method && info.uncompressed_size <= UINT32_MAX);
            const string original(raw);
            unsigned size = unsigned(info.uncompressed_size), crc = info.crc;
            if (!pass) {
                if (original.ends_with(".clu"))
                    scripts[original] = map.script(metadata(zip, size));
                continue;
            }
            const auto name = map.path(original);
            require(names.size() < 65534 && names.insert(name).second);
            string data;
            if (scripts.count(original))
                data = scripts.at(original);
            else if (name.ends_with(".qak") || name.ends_with(".kaq")) {
                data = metadata(zip, size);
                map.round(data, name.ends_with(".kaq"));
            } else if (name.ends_with("/NAMEDTEXT/default.ndx"))
                data = map.namedText(metadata(zip, size));
            if (!data.empty()) {
                size = unsigned(data.size());
                crc = crc32(0, (const Bytef *)data.data(), size);
            }
            const uint64_t pos = uint64_t(out.tellp());
            const unsigned pad = (-(pos + 30 + name.size())) & 15;
            require(pos + pad + 30 + name.size() + size <= UINT32_MAX);
            const string fields = le(20, 2) + string(8, 0) + le(crc) + le(size) + le(size) +
                                  le(unsigned(name.size()), 2) + le(0, 2);
            out << string(pad, 0) << le(0x04034b50) << fields << name;
            central += le(0x02014b50) + le(20, 2) + fields + string(10, 0) + le(unsigned(pos + pad)) + name;
            if (!data.empty())
                out << data;
            else {
                require(unzOpenCurrentFile(zip) == UNZ_OK);
                while (size) {
                    const int n =
                        unzReadCurrentFile(zip, buffer.data(), std::min<unsigned>(size, sizeof buffer));
                    require(n > 0);
                    out.write(buffer.data(), n);
                    size -= n;
                }
                require(unzCloseCurrentFile(zip) == UNZ_OK);
            }
        }
        require(status == UNZ_END_OF_LIST_OF_FILE);
    }
    const auto offset = uint64_t(out.tellp());
    require(offset + central.size() + 22 <= UINT32_MAX);
    const auto count = le(unsigned(names.size()), 2);
    out << central << le(0x06054b50) << le(0) << count << count << le(unsigned(central.size()))
        << le(unsigned(offset)) << le(0, 2);
    out.close();
}
} // namespace relocation
