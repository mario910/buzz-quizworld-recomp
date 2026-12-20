#pragma once
#include "mod_catalog.h"
#include <algorithm>
#include <cstdio>

namespace buzz_mods {
inline bool archiveName(const std::string &name) {
    return name == "GLOBAL.PAK" || name == "GLOBALSCRIPTS.PAK" ||
           (name.size() == 12 && name.substr(0, 6) == "CHRSND" &&
            name.find_first_not_of("0123456789", 6) == 8 && name.substr(8) == ".PAK");
}
inline std::string archiveKey(std::string path) {
    for (auto &c : path)
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
    for (const std::string prefix : {"/DEV_BDVD/PS3_GAME/USRDIR/GAME/", "/APP_HOME/USRDIR/GAME/",
                                     "/APP_HOME/GAME/", "/GAME/", "GAME/"}) {
        if (path.compare(0, prefix.size(), prefix) == 0) {
            const auto name = path.substr(prefix.size());
            return archiveName(name) ? name : "";
        }
    }
    return "";
}
inline std::map<std::string, fs::path> overlays() {
    std::map<std::string, fs::path> files;
    for (const auto &id : order) {
        const auto dir = folder(id) / "assets";
        std::error_code ec;
        if (!fs::is_directory(fs::symlink_status(dir, ec)))
            continue;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const auto bytes = it->path().filename().u8string();
            const std::string name(bytes.begin(), bytes.end());
            if (!archiveName(name) || !fs::is_regular_file(it->symlink_status(ec)))
                continue;
            if (!files.emplace(name, it->path()).second) {
                fprintf(stderr, "[mods] Asset conflict on %s, disabling all overlays\\n", name.c_str());
                return {};
            }
        }
        if (ec)
            return {};
    }
    return files;
}
} // namespace buzz_mods
