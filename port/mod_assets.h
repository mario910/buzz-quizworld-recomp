#pragma once
#include "mod_catalog.h"
#include <algorithm>
#include <cstdio>

namespace buzz_mods {
inline std::string archiveKey(std::string path) {
    for (auto &c : path)
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
    const std::string update = "/DEV_HDD0/GAME/";
    if (path.compare(0, update.size(), update) == 0) {
        const std::string suffix = "/USRDIR/PATCHED/";
        if (path.size() < update.size() + 9 || path.compare(update.size() + 9, suffix.size(), suffix) != 0)
            return "";
        const auto key = path.substr(update.size(), 9) + "_" + path.substr(update.size() + 9 + suffix.size());
        return updateArchive(key) ? key : "";
    }
    for (const std::string prefix : {"/DEV_BDVD/PS3_GAME/USRDIR/GAME/", "/APP_HOME/USRDIR/GAME/",
                                     "/APP_HOME/GAME/", "/GAME/", "GAME/"}) {
        if (path.compare(0, prefix.size(), prefix) == 0) {
            const auto name = path.substr(prefix.size());
            return !updateArchive(name) && archiveName(name) ? name : "";
        }
    }
    return "";
}
using OverlayMap = std::map<std::string, fs::path>;
using Sources = std::vector<fs::path>;
inline void block(const std::string &id, const std::string &reason) {
    auto &mod = catalog.at(id);
    mod.active = false;
    mod.reason = reason;
    fprintf(stderr, "[mods] %s inactive: %s\n", id.c_str(), reason.c_str());
}
inline void pruneDependencies() {
    // Activation order is topological.
    for (const auto &id : order)
        if (catalog.at(id).active)
            for (const auto &dep : catalog.at(id).deps)
                if (!catalog.at(dep).active) {
                    block(id, "Missing dependency: " + dep);
                    break;
                }
    order.erase(std::remove_if(order.begin(), order.end(), [](const auto &id) {
        return !catalog.at(id).active;
    }), order.end());
}

template<class Combine> OverlayMap overlays(Combine combine) {
    std::map<std::string, std::vector<std::string>> owners;
    for (const auto &id : order) {
        if (!catalog.at(id).patches.empty()) {
            for (const auto &p : catalog.at(id).patches) {
                auto &ids = owners[p.archive];
                if (ids.empty() || ids.back() != id) ids.push_back(id);
            }
            continue;
        }
        const auto &set = catalog.at(id).resources;
        if (!set.contract.empty()) {
            for (const auto &name : set.files) owners[name].push_back(id);
            continue;
        }
        const auto dir = folder(id) / "assets";
        std::error_code ec;
        const auto status = fs::symlink_status(dir, ec);
        if (status.type() == fs::file_type::not_found) continue;
        if (ec || !fs::is_directory(status)) {
            block(id, "Cannot read assets");
            continue;
        }
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const auto bytes = it->path().filename().u8string();
            const std::string name(bytes.begin(), bytes.end());
            if (!archiveName(name) || !fs::is_regular_file(it->symlink_status(ec))) {
                block(id, "Invalid asset: " + name);
                break;
            }
            owners[name].push_back(id);
        }
        if (ec) block(id, "Cannot read assets");
    }
    for (;;) {
        pruneDependencies();
        OverlayMap files;
        bool retry = false;
        for (const auto &[name, ids] : owners) {
            Sources paths;
            bool sparse=false;
            std::string participants;
            for (const auto &id : ids) {
                if (!catalog.at(id).active) continue;
                const auto &set = catalog.at(id).resources;
                if (!set.contract.empty()) {
                    paths.push_back(set.dir / name);
                    sparse = true;
                } else if (catalog.at(id).patches.empty()) paths.push_back(folder(id) / "assets" / name);
                if (!participants.empty()) participants += ", ";
                participants += id;
            }
            if (participants.empty()) continue;
            try {
                for (const auto &path : paths)
                    if (!fs::file_size(path)) throw std::runtime_error("empty source");
                const bool patched = std::any_of(ids.begin(), ids.end(), [](const auto &id) {
                    const auto &m = catalog.at(id);
                    return m.active && !m.patches.empty();
                });
                files[name] = paths.size() == 1 && !patched && !sparse ? paths.front() : combine(name, paths);
            } catch (const std::exception &e) {
                const auto reason = name + " (" + participants + "): " + e.what();
                for (const auto &id : ids)
                    if (catalog.at(id).active) block(id, reason);
                retry = true;
                break;
            }
        }
        if (!retry) {
            assetsResolved = true;
            return files;
        }
    }
}
inline OverlayMap overlays() {
    return overlays([](const std::string &, const Sources &) -> fs::path {
        throw std::runtime_error("no disc merger");
    });
}
} // namespace buzz_mods
