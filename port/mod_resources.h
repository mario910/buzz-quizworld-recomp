#pragma once
#include <array>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace buzz_mods {
namespace fs = std::filesystem;
inline bool updateArchive(const std::string &name) {
    if (name == "BCES00647_GLOBALSCRIPTS.SDAT")
        return true;
    for (const std::string code : {"POL", "CRO", "CZE", "GRC", "RUS"})
        if (name == "BCES00647_" + code + ".EDAT" || name == "BCES00647_" + code + "SCRIPTS.SDAT")
            return true;
    return false;
}
inline bool archiveName(const std::string &name) {
    return updateArchive(name) || name == "GLOBAL.PAK" || name == "GLOBALSCRIPTS.PAK" ||
           (name.size() == 12 && name.substr(0, 6) == "CHRSND" &&
            name.find_first_not_of("0123456789", 6) == 8 && name.substr(8) == ".PAK");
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
        contract = expected;
        files.clear();
        issue = "Missing resources. Open Mods in Question Studio.";
        std::error_code ec;
        if (!fs::is_regular_file(fs::symlink_status(root / pointer, ec)) || ec ||
            fs::file_size(root / pointer, ec) > 32768)
            return;
        std::ifstream in(root / pointer);
        std::string header, gen, key;
        if (!std::getline(in, header) || header != expected) {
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
            if (!(in >> key >> size >> crc) || !archiveName(key) || !files.insert(key).second || !size ||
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
        if (target != "any") {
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
