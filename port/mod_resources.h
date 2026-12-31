#pragma once
#include <array>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace buzz_mods {
namespace fs = std::filesystem;
// Keep the supported title/language pairs in sync with launcher/game_profiles.py.
struct Edition {
    const char *title;
    std::set<std::string> languages;
};
inline const Edition editions[] = {
    {"BCES00647", {"CRO", "CZE", "GRC", "POL", "RUS"}},
    {"BCES00644", {"DEU", "FRA", "INE", "ITA", "NLD"}},
    {"BCES00645", {"ESP", "INE", "PRT"}},
    {"BCES00440", {"AUS", "GBR", "INE"}},
    {"BCES00646", {"DNK", "FIN", "INE", "NOR", "SWE"}},
    {"BCUS98209", {"USA"}},
};
inline bool updateArchive(const std::string &name) {
    if (name.size() < 18 || name[9] != '_') return false;
    for (const auto &edition : editions) {
        if (name.compare(0, 9, edition.title) != 0) continue;
        const auto file = name.substr(10);
        return file == "GLOBALSCRIPTS.SDAT" ||
               (edition.languages.count(file.substr(0, 3)) &&
                (file.substr(3) == ".EDAT" || file.substr(3) == "SCRIPTS.SDAT"));
    }
    return false;
}
inline bool archiveName(const std::string &name) {
    if (name.size() >= 7 && (name.substr(3) == ".PAK" || name.substr(3) == "SCRIPTS.PAK"))
        for (const auto &edition : editions)
            if (edition.languages.count(name.substr(0, 3))) return true;
    return updateArchive(name) || name == "GLOBAL.PAK" || name == "GLOBALSCRIPTS.PAK" ||
           (name.size() == 12 && name.substr(0, 6) == "CHRSND" &&
            name.find_first_not_of("0123456789", 6) == 8 && name.substr(8) == ".PAK");
}
inline fs::path updatePath(const std::string &title) {
    return fs::path("dev_hdd0/game") / title / "USRDIR/Patched";
}
struct GameTarget {
    const Edition *edition = nullptr;
    bool updated = false;
};
inline GameTarget gameTarget(const fs::path &runtime) {
    GameTarget result;
    std::error_code ec;
    for (const auto &edition : editions) {
        if (!fs::is_directory(runtime / "disc/PS3_GAME/USRDIR/GAME" / edition.title, ec)) continue;
        if (result.edition) return {};
        result.edition = &edition;
        const auto patch = runtime / updatePath(edition.title);
        result.updated = fs::is_regular_file(patch / "GLOBALSCRIPTS.SDAT.dec", ec);
        if (!result.updated && fs::exists(patch / "GLOBALSCRIPTS.SDAT", ec)) return {};
    }
    return result;
}
// Bind portable tools to one concrete game when exporting resources. Preserve
// the existing 1.02 header so installed packs remain usable after upgrading.
inline std::string editionContract(const GameTarget &game, const std::string &spec) {
    std::istringstream in(spec);
    std::string id, schema, target;
    if (!(in >> id >> schema >> target) || target != "quizworld") return spec;
    if (!game.edition) return {};
    std::string title = game.edition->title;
    auto header = id + " " + schema + " " + title + (game.updated ? "" : "-disc");
    std::string file;
    while (in >> file) {
        header += " " + file;
        if (game.updated && file == "GLOBALSCRIPTS.PAK") header += " " + title + "_GLOBALSCRIPTS.SDAT";
    }
    return header;
}
inline std::string resolveContract(const fs::path &runtime, const std::string &spec) {
    if (spec.find(" quizworld") == std::string::npos) return spec;
    return editionContract(gameTarget(runtime), spec);
}
// Only the edition may differ. The provider, schema and required archive list
// must match the installed tool before it can read a foreign resource pack.
inline bool compatibleSource(const std::string &spec, const std::string &source) {
    if (source.empty() || source == spec) return false;
    for (const auto &edition : editions)
        for (bool updated : {false, true})
            if (editionContract({&edition, updated}, spec) == source) return true;
    return false;
}
// A dynamic tool may only supply localised overlays for its selected edition.
inline bool matchesTarget(const std::string &spec, const std::string &resolved, const std::string &file) {
    if (!archiveName(file)) return false;
    if (spec == resolved) return true;
    std::istringstream input(resolved);
    std::string id, schema, target;
    if (!(input >> id >> schema >> target)) return false;
    if (updateArchive(file)) return file.compare(0, 9, target) == 0;
    if (file == "GLOBAL.PAK" || file == "GLOBALSCRIPTS.PAK" || file.compare(0, 6, "CHRSND") == 0)
        return true;
    for (const auto &edition : editions)
        if (target == std::string(edition.title) + "-disc")
            return edition.languages.count(file.substr(0, 3)) != 0;
    return false;
}
// Independent of Qt and minizip so tools and game use the same activation check.
// CRC detects damaged local data. It does not authenticate the publisher.
inline uint64_t resourceCRC(const fs::path &file) {
    static const auto table = [] {
        std::array<uint32_t, 256> entries{};
        for (unsigned i = 0; i < 256; ++i) {
            uint32_t v = i;
            for (int j = 0; j < 8; ++j)
                v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
            entries[i] = v;
        }
        return entries;
    }();
    std::ifstream in(file, std::ios::binary);
    char block[32768];
    uint32_t crc = ~0u;
    while (in) {
        in.read(block, sizeof block);
        for (std::streamsize i = 0; i < in.gcount(); ++i)
            crc = table[(crc ^ uint8_t(block[i])) & 255] ^ (crc >> 8);
    }
    return in.eof() && !in.bad() ? uint64_t(uint32_t(~crc)) : UINT64_MAX;
}
struct ResourceSet {
    std::string contract, issue;
    fs::path dir;
    std::set<std::string> files;
    void verify(const fs::path &root, const std::string &expected, const char *pointer="current") {
        const auto runtime = root.parent_path().parent_path();
        contract = resolveContract(runtime, expected);
        files.clear();
        issue = "Missing resources. Open Mods in Question Studio.";
        std::error_code ec;
        if (!fs::is_regular_file(fs::symlink_status(root / pointer, ec)) || ec ||
            fs::file_size(root / pointer, ec) > 32768)
            return;
        std::ifstream in(root / pointer);
        std::string header, gen, key;
        if (!std::getline(in, header) || contract.empty() || header != contract) {
            issue = "Resource format changed. Rebuild in Question Studio.";
            return;
        }
        issue = "Invalid resources. Repair in Question Studio.";
        if (!std::getline(in, gen) || gen.size() != 32 ||
            gen.find_first_not_of("0123456789abcdef") != gen.npos)
            return;
        dir = root / ("gen-" + gen);
        if (!fs::is_directory(fs::symlink_status(dir, ec)) || ec)
            return;
        uint64_t bytes = 0, size = 0, crc = 0;
        size_t count = 0;
        if (!(in >> count) || !count || count > 128)
            return;
        for (size_t n = 0; n < count; ++n) {
            if (!(in >> key >> size >> crc) || !matchesTarget(expected, contract, key) ||
                !files.insert(key).second || !size ||
                size > 512u * 1024 * 1024 || (bytes += size) > 1024u * 1024 * 1024)
                return;
            const auto path = dir / key;
            if (!fs::is_regular_file(fs::symlink_status(path, ec)) || ec || fs::file_size(path, ec) != size ||
                ec || crc > UINT32_MAX || resourceCRC(path) != crc) {
                issue = "Missing or damaged: " + key + ". Repair in Question Studio.";
                return;
            }
        }
        std::istringstream requirements(header);
        std::string id, target;
        int schema;
        if (!(requirements >> id >> schema >> target) || schema <= 0)
            return;
        // Dynamic contracts already verified the disc and update in resolveContract.
        if (contract == expected && target != "any") {
            if (target.size() != 9 ||
                target.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") != target.npos ||
                !fs::is_directory(
                    root.parent_path().parent_path() / "dev_hdd0/game" / target / "USRDIR/Patched", ec)) {
                issue = "Requires game update: " + target;
                return;
            }
        }
        while (requirements >> key)
            if (!files.count(key))
                return;
        if (!(in >> key))
            issue.clear();
    }
};
} // namespace buzz_mods
