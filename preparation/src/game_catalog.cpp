#include "game_catalog.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>

// Force the catalog resource into executables linked against the static core.
static QByteArray catalogBytes() {
    Q_INIT_RESOURCE(buzz_profiles);
    QFile file(":/buzz/game-profiles.json");
    prepare::require(file.open(QIODevice::ReadOnly), "Missing executable catalog");
    return file.readAll();
}

namespace prepare {
namespace {
QString sha(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

struct Catalog {
    const QByteArray bytes = catalogBytes();
    const QJsonObject data = QJsonDocument::fromJson(bytes).object();
    const QJsonObject profiles = data["executables"].toObject();
    const QJsonObject sets = data["spu_sets"].toObject();
    const QJsonArray games = data["games"].toArray();
    Catalog() {
        require(data["schema"].toInt() == 1 && !games.isEmpty(), "Unsupported game catalog");
        for (auto g : games) {
            for (auto e : g.toObject()["editions"].toArray()) {
                for (auto p : e.toObject()["profiles"].toArray()) {
                    auto profile = profiles[p.toString()].toObject();
                    require(p.toString().startsWith(g.toObject()["game"].toString() + "-") &&
                            profile["elf_sha256"].toString().size() == 64 &&
                            sets.contains(profile["spu_set"].toString()), "Invalid executable catalog entry");
                }
            }
        }
    }

    QJsonArray matches(const QString &digest, const QString &title = {}, const QString &game = {}) const {
        QJsonArray result;
        for (auto g : games) {
            const auto key = g.toObject()["game"].toString();
            if (!game.isEmpty() && key != game) continue;
            for (auto e : g.toObject()["editions"].toArray()) {
                const auto edition = e.toObject();
                if (!title.isEmpty() && edition["title"] != title) continue;
                for (auto p : edition["profiles"].toArray()) {
                    const auto exe = profiles[p.toString()].toObject();
                    if (exe["elf_sha256"] == digest && exe["buildable"].toBool())
                        result.append(QJsonObject{{"game", key}, {"title", edition["title"]}, {"family", p},
                                                  {"version", exe["version"]}, {"regions", edition["regions"]}});
                }
            }
        }
        return result;
    }

    QJsonArray programs(const QString &family) const {
        require(profiles.contains(family), "Unknown executable " + family);
        return sets[profiles[family].toObject()["spu_set"].toString()].toArray();
    }
};

const Catalog &catalog() {
    static const Catalog instance;
    return instance;
}

void verifyMedia(const QDir &dir, const QJsonObject &media) {
    auto check = [&](const QString &file, const QString &fn, const QJsonArray &expected) {
        const auto text = QString::fromUtf8(readFile(dir.filePath(file)));
        const QRegularExpression pattern("buzz::media::" + fn + "\\s*<([^>]+)>");
        auto it = pattern.globalMatch(text);
        const auto message = "PPU binding mismatch for " + fn + " in " + dir.path();
        require(it.hasNext(), message);
        const auto values = it.next().captured(1).split(',');
        require(!it.hasNext() && values.size() == expected.size(), message);
        for (int i = 0; i < values.size(); ++i) {
            auto token = values[i].trimmed();
            if (token.endsWith('u', Qt::CaseInsensitive)) token.chop(1);
            bool ok = false;
            const auto address = token.toUInt(&ok, 0);
            require(ok && address == expected[i].toInteger(), message);
        }
    };
    QJsonArray returns{media["inflate_return"]};
    if (media.contains("inflate_alternate")) returns.append(media["inflate_alternate"]);
    check("edge_decompress.cpp", "inflate_item", returns);
    check("video_queue.cpp", "push", media["video_push_returns"].toArray());
    check("video_queue.cpp", "register_video_queue", {media["video_init_return"]});
}

void verifySpu(const QDir &dir, const QDir &images, const QString &family) {
    QMap<int, QString> names;
    QMap<int, QList<QByteArray>> groups;
    const auto source = QString::fromUtf8(readFile(dir.filePath("port/spu/jobmods_register.c")));
    const QRegularExpression pattern(R"rx(^spu_workload_register_img\(\s*0x([0-9a-fA-F]{16})ULL,\s*(\w+)_spu_func_00000010,\s*(\d+),\s*"(\w+)"\s*\);$)rx");
    for (const auto &line : source.split('\n')) {
        if (!line.contains("spu_workload_register_img(") || line.contains("extern ")) continue;
        const auto m = pattern.match(line.trimmed());
        require(m.hasMatch() && m.captured(2) == m.captured(4), "Malformed SPU workload registration");
        const int id = m.captured(3).toInt();
        require(!names.contains(id) || names[id] == m.captured(2), "Conflicting SPU registration");
        names[id] = m.captured(2);
        groups[id].append(QByteArray::fromHex(m.captured(1).toLatin1()));
    }
    auto files = images.entryList({"spu_*.elf"}, QDir::Files);
    for (auto entry : catalog().programs(family)) {
        const auto program = entry.toObject();
        const int id = program["image"].toInt();
        const auto name = program["name"].toString();
        const auto error = "SPU profile mismatch for " + family + " image " + QString::number(id);
        QByteArray bytes;
        if (program["kind"] == "elf") {
            auto file = name + ".elf";
            // Brain editions contain the same images at different ELF offsets.
            if (name.size() == 8) {
                const auto candidates = files.filter(QRegularExpression("^" + name + "_at_[0-9A-Fa-f]{8}\\.elf$"));
                require(candidates.size() == 1, error);
                file = candidates.first();
            }
            require(files.removeOne(file) && name.mid(4,4).toInt() + 1 == id, error);
            bytes = readFile(images.filePath(file));
        } else {
            require(program["kind"] == "registrations" && names.take(id) == name, error);
            auto values = groups.take(id);
            std::sort(values.begin(), values.end());
            for (const auto &value : values) bytes += value;
        }
        require(sha(bytes) == program["sha256"].toString(), error);
    }
    require(files.isEmpty() && groups.isEmpty(), "Unexpected additional SPU programs");
}

QJsonObject inspect(const QDir &dir, const QString &family, const QString &project, bool verify) {
    QJsonObject game;
    for (auto entry : catalog().games) {
        auto candidate = entry.toObject();
        if (!QFileInfo::exists(dir.filePath(candidate["manifest"].toString()))) continue;
        require(game.isEmpty(), "Mixed generation manifests in " + dir.path());
        game = candidate;
    }
    require(!game.isEmpty(), "Missing generation manifest in " + dir.path());
    const auto manifest = game["manifest"].toString();
    const auto report = QJsonDocument::fromJson(readFile(dir.filePath(manifest))).object();
    const auto digest = report["elf_sha256"].toString();
    const auto key = game["game"].toString();
    const auto title = report["title_id"].toString();
    require(!report.contains("title_id") || !title.isEmpty(), "Invalid title ID");
    auto matches = catalog().matches(digest, title, key);
    require(matches.size() == 1, "Unsupported or ambiguous executable in " + dir.path());
    auto info = matches[0].toObject();
    const auto selected = info["family"].toString();
    require(family.isEmpty() || selected == family, "Wrong generation family for " + family);
    if (key == "quizworld")
        require(report["format"] == "buzz-native-game-sources" && report["version"].toInt() == 1 &&
                !title.isEmpty() && report["family"] == selected, "Invalid Quiz World generation manifest");
    require(!report.contains("game_version") || report["game_version"] == info["version"], "Wrong game version");
    const auto exe = catalog().profiles[selected].toObject();
    info["root"] = dir.absolutePath();
    info["manifest"] = manifest;
    info["sha256"] = digest;
    for (const auto &k : {"media", "formats", "optimizations", "native_job_profile", "common_vulkan_defaults"})
        info[k] = exe[k];
    if (verify) {
        if (exe["adapter"] == "brain") {
            bool complete = false;
            for (const auto &job : report["jobs"].toArray())
                if (job.toObject()["image_id"] == 36 && job.toObject()["code_end"] == 0xBB8)
                    complete = true;
            require(complete, "Regenerate the Brain sources with the complete job 36 fallback.");
        }
        const auto location = exe["bindings"].toString();
        verifyMedia(QDir((location.startsWith("analysis/") ? dir : QDir(project)).filePath(location)),
                    exe["media"].toObject());
        verifySpu(dir, QDir(dir.filePath(game["images"].toString())), selected);
        info["verified"] = true;
    }
    return info;
}

QJsonObject compare(const QString &a, const QString &b) {
    const auto left = catalog().programs(a), right = catalog().programs(b);
    QJsonArray pairs;
    for (auto x : left) for (auto y : right) {
        auto p = x.toObject(), q = y.toObject();
        if (p["kind"] == q["kind"] && p["sha256"] == q["sha256"])
            pairs.append(QJsonObject{{"kind", p["kind"]}, {"first", p["image"]},
                                     {"second", q["image"]}, {"sha256", p["sha256"]}});
    }
    const auto first = catalog().profiles[a].toObject(), second = catalog().profiles[b].toObject();
    QJsonObject result{{"first", a}, {"second", b}, {"matching_fingerprints", pairs},
                       {"same_media_bindings", first["media"] == second["media"]}};
    for (auto field : {"formats", "optimizations"}) {
        QJsonArray common;
        for (auto value : first[field].toArray())
            if (second[field].toArray().contains(value)) common.append(value);
        result[QString("common_") + field] = common;
    }
    return result;
}
} // namespace

QJsonArray desktopGames() { return catalog().games; }

QJsonObject desktopGame(const QString &id) {
    for (auto item : desktopGames())
        if (item.toObject()["game"] == id) return item.toObject();
    return {};
}

bool usesDesktopAdapter(const QString &id) {
    return !desktopGame(id)["binary"].toString().isEmpty();
}

QStringList updateLanguages(const QString &title) {
    for (const auto &game : catalog().games)
        for (const auto &edition : game.toObject()["editions"].toArray())
            if (edition.toObject()["title"] == title)
                return edition.toObject()["update_languages"].toVariant().toStringList();
    return {};
}

QString gameForTitle(const QString &title) {
    QString result;
    for (const auto &game : catalog().games) {
        for (const auto &edition : game.toObject()["editions"].toArray()) {
            if (edition.toObject()["title"] != title) continue;
            for (const auto &id : edition.toObject()["profiles"].toArray()) {
                if (!catalog().profiles[id.toString()].toObject()["buildable"].toBool()) continue;
                require(result.isEmpty(), "Ambiguous disc title ID.");
                result = game.toObject()["game"].toString();
                break;
            }
        }
    }
    return result;
}

QString discFamily(const QString &title, const QString &digest) {
    const auto game = gameForTitle(title);
    require(!game.isEmpty(), "Unsupported disc title ID.");
    return executableFamily(game, title, digest);
}

QJsonObject verifyGeneration(const QString &dir, const QString &family, const QString &project) {
    return inspect(QDir(dir), family, project, true);
}

QJsonObject desktopProfile(const QString &title, const QByteArray &digest) {
    const auto found = catalog().matches(QString::fromLatin1(digest), title);
    if (found.size() != 1) return {};
    auto match = found.first().toObject();
    const auto profile = catalog().profiles[match["family"].toString()].toObject();
    const auto adapter = profile["adapter"].toString();
    if (adapter != "quiztv-100" && adapter != "brain" && adapter != "music") return {};
    match["adapter"] = adapter;
    match["media"] = profile["media"];
    return match;
}

bool matchesDesktopProfile(const QString &title, const QByteArray &digest) {
    return !title.isEmpty() && !desktopProfile(title, digest).isEmpty();
}

QString executableFamily(const QString &game, const QString &title, const QString &digest) {
    const auto found = catalog().matches(digest, title, game);
    require(!title.isEmpty() && found.size() == 1, "Unsupported title/executable SHA-256. Hash guards cannot be bypassed.");
    return found[0].toObject()["family"].toString();
}

QByteArray catalogCommand(const QStringList &args) {
    const auto mode = args.value(0);
    QJsonDocument doc;
    if (mode == "list" && args.size() == 1) doc.setObject(catalog().data);
    else if (mode == "hash" && args.size() == 1) return sha(catalog().bytes).toLatin1();
    else if (mode == "versions" && args.size() == 2) {
        const auto prefix = args[1] + "-";
        QStringList versions;
        for (const auto &name : catalog().profiles.keys())
            if (name.startsWith(prefix) && catalog().profiles[name].toObject()["buildable"].toBool())
                versions << name.mid(prefix.size());
        require(!versions.isEmpty(), "Unknown game");
        return versions.join(';').toUtf8();
    } else if (mode == "identify" && (args.size() == 2 || args.size() == 3)) {
        auto found = catalog().matches(sha(readFile(args[1])), args.value(2));
        require(!found.isEmpty(), "Unknown game executable");
        doc.setArray(found);
    } else if (mode == "compare" && args.size() == 3) doc.setObject(compare(args[1], args[2]));
    else if (mode == "scan" && (args.size() == 2 || args.size() == 3)) {
        QDir library(args[1]);
        require(library.exists(), "Missing game library");
        QJsonArray result;
        for (const auto &name : library.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QDir dir(library.filePath(name));
            for (auto game : catalog().games) {
                if (QFileInfo::exists(dir.filePath(game.toObject()["manifest"].toString()))) {
                    result.append(inspect(dir, {}, args.value(2), args.size() == 3));
                    break;
                }
            }
        }
        doc.setArray(result);
    } else if (mode == "describe" && args.size() == 3) doc.setObject(inspect(QDir(args[2]), args[1], {}, false));
    else if (mode == "verify" && args.size() == 5) {
        const auto info = inspect(QDir(args[2]), args[1], args[4], true);
        require(info["title"] == args[3], "Title changed, reconfigure the parent build");
        return args[3].toUtf8();
    } else fail("Expected --catalog list, versions, identify, compare, describe, verify or scan");
    return doc.toJson(QJsonDocument::Compact);
}
} // namespace prepare
