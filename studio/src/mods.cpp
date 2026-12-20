#include "mods.h"
#include "../../port/mod_version.h"
#include "languages.h"
#include "pack_codec.h"
#include <QDir>
#include <QSet>
#include <QDirIterator>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <functional>
#include <memory>

namespace studio::mods {
using namespace pack;
namespace {
void require(bool ok, const QString &msg) {
    if (!ok)
        fail("BuzzMod: " + msg);
}
void mkdir(const QString &path) {
    require(!QFileInfo(path).isSymLink() && QDir().mkpath(path), path);
}
void save(const QString &file, const QByteArray &data) {
    QSaveFile f(file);
    require(f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit(), file);
}
void copy(const QString &src, const QString &dst) {
    QFile f(src);
    QSaveFile out(dst);
    require(f.open(QIODevice::ReadOnly) && out.open(QIODevice::WriteOnly), dst);
    while (!f.atEnd()) {
        auto bytes = f.read(1024 * 1024);
        require(!bytes.isEmpty() && out.write(bytes) == bytes.size(), dst);
    }
    require(out.commit(), dst);
}
QJsonObject object(Archive &a, const QString &key) {
    require(a.entries.contains(key) && a.entries.value(key).size <= 8 * 1024 * 1024, key);
    auto obj = QJsonDocument::fromJson(a.read(key)).object();
    const int api = obj.value("apiVersion").toInt();
    require(api == 1 || api == 2 || (api == 3 && (obj["type"] == "frontend" || obj["type"] == "gameplay" || obj["type"] == "scriptPatch")), "unsupported API in " + key);
    return obj;
}
QString validId(const QString &id) {
    static const QRegularExpression safe("^[a-z][a-z0-9_-]*(?:[.][a-z0-9_-]+)*$");
    require(id != "packs" && id.size() <= 60 && safe.match(id).hasMatch(), "invalid ID " + id);
    return id;
}
QStringList strings(QJsonValue v, bool identifiers = true) {
    QStringList result;
    require(v.isUndefined() || v.isArray(), "expected array");
    for (const auto &item : v.toArray()) {
        auto id = item.toString();
        if (identifiers)
            validId(id);
        else
            require(QRegularExpression("^[A-Za-z][A-Za-z0-9_]{0,31}$").match(id).hasMatch(),
                    "invalid round " + id);
        require(!result.contains(id), "duplicate " + id);
        result << id;
    }
    return result;
}
QString dir(const QString &root) {
    const QDir runtime(root);
    const bool prepared =
        QFileInfo(runtime.filePath("EBOOT.elf")).isFile() && QDir(runtime.filePath("disc/PS3_GAME")).exists();
    require(!root.isEmpty() && (prepared || QDir(runtime.filePath("dev_hdd0")).exists()),
            "select a game runtime");
    const auto path = QDir(root).absoluteFilePath("mods");
    mkdir(path);
    return path;
}
QString variant(const QString &code) {
    require(code == "all" || (!code.isEmpty() && languageCode(code) == code), "invalid locale " + code);
    return code;
}
QString modFile(const QString &base, const QString &id, const QString &code) {
    return base + "/" + validId(id) + "." + variant(code) + ".buzzmod";
}
struct Mod {
    QJsonObject data;
    QString id, code, event, entry;
    QStringList hooks;
    QByteArray patches;
    QStringList deps, types, assets;
    QMap<QString, QString> minimums;
    std::shared_ptr<Archive> zip;
    explicit Mod(const QString &path) {
        require(QFileInfo(path).isFile() && !QFileInfo(path).isSymLink(), "missing " + path);
        zip = std::make_shared<Archive>(path);
        data = object(*zip, "manifest.json");
        id = validId(data["id"].toString());
        code = variant(data["language"].toString("all"));
        if (data["type"] == "scriptPatch") {
            require(data["apiVersion"].toInt() == 3 && code == "all", "expected API 3 script patches");
            const auto list = data["patches"].toArray();
            require(!list.isEmpty() && list.size() <= 128, "invalid patch count");
            for (auto v : list) {
                const auto p = v.toObject();
                for (const auto &field : {"archive", "target", "operation", "find", "replace"})
                    require(!p.contains(field) || p.value(field).isString(),
                            QString("expected a string for patch %1").arg(field));
                auto archive = p["archive"].toString("GLOBALSCRIPTS.PAK");
                auto target = p["target"].toString(), op = p["operation"].toString();
                auto find = p["find"].toString().toUtf8(), value = p["replace"].toString().toUtf8();
                int count = p.contains("expectedMatches") ? p["expectedMatches"].toInt(0) : 1;
                require((archive == "GLOBALSCRIPTS.PAK" || archive == "GLOBAL.PAK") &&
                            QRegularExpression(R"(^[A-Za-z0-9_][A-Za-z0-9_./ -]*\.(lua|clu|xml|txt|cfg|ini|json|csv)\z)")
                                .match(target).hasMatch() && !target.contains("..") && target.size() <= 512,
                        "invalid patch target " + target);
                require((op == "remove" ? value.isEmpty() :
                         (op == "replace" || op == "insertBefore" || op == "insertAfter") && !value.isEmpty()) &&
                            !find.isEmpty() && count >= 1 && count <= 1024, "invalid patch " + target);
                patches += "@patch " + archive.toLatin1() + " " + target.toLatin1().toHex() + " " +
                           op.toLatin1() + " " + QByteArray::number(count) + " " + find.toHex() + " " + value.toHex() + "\n";
                require(patches.size() <= 512 * 1024, "patch set too large");
            }
        } else if (data.value("type") == "assets") {
            require(data.value("apiVersion").toInt() == 2 && code == "all", "expected global asset package");
            static const QRegularExpression allowed(
                "^(GLOBAL(SCRIPTS)?[.]PAK|CHRSND[0-9]{2}[.]PAK)\\z");
            quint64 total = 0;
            for (const auto &key : zip->entries.keys()) {
                if (key == "manifest.json")
                    continue;
                const auto name = key.mid(7);
                require(key.startsWith("assets/") && allowed.match(name).hasMatch(), "invalid asset " + key);
                const auto size = zip->entries[key].size;
                total += size;
                require(size && total <= 1024ull * 1024 * 1024, "invalid asset size");
                assets << name;
            }
            require(!assets.isEmpty(), "empty overlay");
        } else if (data["type"] == "frontend") {
            require(data["apiVersion"].toInt() == 3 && code == "all", "expected global frontend mod");
            entry = data["entry"].toString();
            require(entry.startsWith("scripts/") && entry.endsWith(".lua") &&
                    zip->entries.contains(entry) && zip->entries[entry].size > 0, "missing frontend entry");
            require(data.value("state").isUndefined() || data.value("state").isArray(), "expected state array");
        } else if (data.value("apiVersion").toInt() >= 2) {
            require(data.value("type") == "gameplay" && code == "all", "expected global gameplay add-on");
            entry = data["entry"].toString();
            event = data["event"].toString();
            if (data["apiVersion"].toInt() == 3) {
                static const QRegularExpression targetName(R"(^[A-Za-z_]\w*(?:[.][A-Za-z_]\w*)*\z)");
                const QStringList kinds{"before", "after", "around", "replace", "modifyArgs", "modifyReturn"};
                require(data.value("hooks").isUndefined() || data.value("hooks").isArray(), "expected hooks array");
                for (auto v : data.value("hooks").toArray()) {
                    auto h = v.toObject();
                    auto kind = h["kind"].toString(), target = h["target"].toString();
                    auto canonical = target;
                    while (canonical.startsWith("_G."))
                        canonical.remove(0, 3);
                    require(!canonical.startsWith("BuzzGameplay.") && canonical != "IncludeScript",
                            "reserved hook target " + target);
                    auto key = kind + ":" + target;
                    require(kinds.contains(kind) && target.size() <= 100 && targetName.match(target).hasMatch()
                                && !hooks.contains(key) && hooks.size() < 128, "invalid hook " + key);
                    hooks << key;
                }
            }
            require((!hooks.isEmpty() && event.isEmpty()) || event == "round.support" || event == "pie.scoring" || event == "eliminator.no_answers", "unknown event");
            require(entry.startsWith("scripts/") && entry.endsWith(".lua") &&
                        zip->entries.contains(entry) && zip->entries[entry].size > 0, "missing entry script");
        }
        const auto dependencies = data.value("requires");
        require(dependencies.isUndefined() || dependencies.isArray(), "expected requires array");
        for (const auto &item : dependencies.toArray()) {
            const bool versioned = item.isObject() && data["apiVersion"].toInt() == 3;
            const auto dep = validId(versioned ? item.toObject()["id"].toString() : item.toString());
            require(!deps.contains(dep), "duplicate " + dep);
            deps << dep;
            if (versioned) {
                const auto minimum = item.toObject()["minVersion"].toString();
                require(minimum.size() <= 120 && buzz_mods::versionAtLeast(minimum.toStdString(), "0.0.0"),
                        "invalid minVersion for " + dep);
                minimums.insert(dep, minimum);
            }
        }
        if (data["apiVersion"].toInt() == 3) {
            require(!strings(data.value("loadAfter")).contains(id), "loadAfter includes self");
            int priority = data.value("priority").toInt(10001);
            require(data.value("priority").isUndefined() || (priority >= -10000 && priority <= 10000),
                    "priority must be an integer in -10000..10000");
        }
        types = strings(data.value("rounds"), false);
        require(
            !data["name"].toString().trimmed().isEmpty() &&
                QRegularExpression("^[0-9]+[.][0-9]+[.][0-9]+$").match(data["version"].toString()).hasMatch(),
            "invalid name/version for " + id);
        for (const auto &type : types) {
            require(zip->entries.contains("rounds/" + type + "/register.lua"),
                    "missing registration for " + type);
        }
        QSet<QString> seen;
        for (const auto &key : zip->entries.keys()) {
            require(!key.contains("..") && !key.startsWith('/') && !key.contains('\\') &&
                        !key.contains(':') && !key.contains(QChar::Null) && !seen.contains(key.toLower()),
                    "invalid entry " + key);
            seen.insert(key.toLower());
            if (key.endsWith(".lua"))
                require(zip->entries[key].size <= 256 * 1024, key);
        }
    }
};
QString locate(const QString &base, const QString &id, const QString &code) {
    auto path = modFile(base, id, code);
    return QFileInfo::exists(path) ? path : modFile(base, id, "all");
}
QList<Mod> resolve(const QString &base, const Mod &root, const QString &code) {
    QMap<QString, QString> versions;
    auto checkMinimum = [&](const Mod &parent, const QString &dep) {
        const auto minimum = parent.minimums.value(dep);
        const auto installed = versions.value(dep);
        require(minimum.isEmpty() || buzz_mods::versionAtLeast(installed.toStdString(), minimum.toStdString()),
                parent.id + " requires " + dep + " >= " + minimum + " (installed " + installed + ")");
    };
    QList<Mod> ordered;
    QSet<QString> visiting, done, names;
    std::function<void(QString)> visit = [&](QString id) {
        if (done.contains(id))
            return;
        require(!visiting.contains(id) && visiting.size() < 64, "dependency cycle: " + id);
        visiting.insert(id);
        Mod mod(locate(base, id, code));
        require(mod.id == id && (mod.code == code || mod.code == "all"), "wrong variant " + id);
        versions.insert(id, mod.data["version"].toString());
        for (const auto &dep : mod.deps) {
            visit(dep);
            checkMinimum(mod, dep);
        }
        for (const auto &type : mod.types) {
            require(!names.contains(type), "round conflict: " + type);
            names.insert(type);
        }
        done.insert(id);
        visiting.remove(id);
        ordered << mod;
    };
    for (const auto &id : root.deps) {
        visit(id);
        checkMinimum(root, id);
    }
    return ordered;
}
QString catalog(const QString &base, const QString &id) {
    const auto path = base + "/" + validId(id);
    mkdir(path);
    return path;
}
void publish(const QString &base, const Mod &mod) {
    auto field = [](QString text) {
        require(!text.contains('\n') && !text.contains('\r') && !text.contains('\t') && text.size() <= 120,
                "invalid menu text");
        return text.toUtf8();
    };
    QByteArray info = field(mod.data["name"].toString()) + "\n" + field(mod.data["version"].toString()) +
                      "\n" + mod.deps.join(',').toLatin1() + "\n";
    for (auto it = mod.minimums.cbegin(); it != mod.minimums.cend(); ++it)
        info += "@min " + it.key().toLatin1() + " " + it.value().toLatin1() + "\n";
    QSet<QString> keys;
    for (auto v : mod.data["menu"].toArray()) {
        auto item = v.toObject();
        auto id = validId(item["id"].toString());
        require(!keys.contains(id) && !item["label"].toString().isEmpty(), "invalid menu option " + id);
        keys.insert(id);
        info += id.toLatin1() + "\t" + (item["default"].toBool() ? "1" : "0") + "\t" +
                field(item["label"].toString()) + "\n";
    }
    const auto folder = catalog(base, mod.id);
    save(folder + "/menu.lua",
         mod.zip->entries.contains("menu.lua") ? mod.zip->read("menu.lua") : QByteArray());
    // Compile extensions independently in the guest. Only publish a callback
    // after its script has run successfully and returned a function.
    QByteArray gameplay;
    if (!mod.event.isEmpty())
        info += "@event " + mod.event.toLatin1() + "\n";
    if (mod.data["apiVersion"].toInt() == 3) {
        info += "@priority " + QByteArray::number(mod.data.value("priority").toInt()) + "\n";
        for (const auto &dep : strings(mod.data.value("loadAfter")))
            info += "@after " + dep.toLatin1() + "\n";
    }
    info += mod.patches;
    QByteArray frontend;
    if (mod.data["type"] == "frontend") {
        for (auto v : mod.data["state"].toArray()) {
            const auto item = v.toObject();
            const auto key = validId(item["id"].toString());
            require(!keys.contains(key), "duplicate state key " + key);
            keys.insert(key);
            info += "@state " + key.toLatin1() + "\t" + field(item["label"].toString()) + "\n";
        }
        frontend = "BuzzFrontend.register('" + mod.id.toLatin1() + "',function(Buzz)\n" +
                   mod.zip->read(mod.entry) + "\nend)\n";
        require(frontend.size() <= 256 * 1024, "frontend script too large");
    } else if (!mod.entry.isEmpty() && mod.data["apiVersion"].toInt() == 3) {
        QByteArray declarations;
        for (const auto &hook : mod.hooks) {
            declarations += "['" + hook.toLatin1() + "']=true,";
            info += "@hook " + hook.toLatin1() + "\n";
        }
        gameplay = "BuzzGameplay.extension('" + mod.id.toLatin1() + "','" + mod.event.toLatin1() +
                   "',{" + declarations + "},function(Buzz)\n" + mod.zip->read(mod.entry) + "\nend)\n";
        require(gameplay.size() <= 256 * 1024, "gameplay script too large");
    } else if (!mod.entry.isEmpty()) {
        gameplay = "local api = assert(BuzzGameplay)\n"
                   "if api.loaded('" + mod.id.toLatin1() + "') then return end\n"
                   "if api.begin and not api.begin('" + mod.id.toLatin1() + "', '" + mod.event.toLatin1() +
                   "') then return end\n"
                   "local function entry(Buzz)\n" + mod.zip->read(mod.entry) +
                   "\nend\napi.register('" + mod.id.toLatin1() + "', '" + mod.event.toLatin1() +
                   "', entry(api.context('" + mod.id.toLatin1() + "')))\n";
        require(gameplay.size() <= 256 * 1024, "gameplay script too large");
    }
    save(folder + "/frontend.lua", frontend);
    save(folder + "/gameplay.lua", gameplay);
    save(folder + "/info", info);
}
void installOne(const QString &base, const QString &file) {
    Mod mod(file);
    const auto path = modFile(base, mod.id, mod.code);
    for (const auto &key : mod.zip->entries.keys())
        mod.zip->read(key); // verify CRC before publishing
    require(!mod.deps.contains(mod.id), "circular dependency");
    for (const auto &dep : resolve(base, mod, mod.code))
        require(dep.id != mod.id, "dependency cycle");
    QTemporaryDir tmp(base + "/.update-XXXXXX");
    require(tmp.isValid(), base);
    // Variants share one menu and activation record. Restore that record
    // even if the failed update was the first install for this language.
    const auto folder = catalog(base, mod.id);
    QStringList indexFiles{"info", "menu.lua", "gameplay.lua", "frontend.lua"};
    for (const auto &name : indexFiles)
        if (QFileInfo::exists(folder + "/" + name))
            copy(folder + "/" + name, tmp.filePath(name));
    const auto backup = tmp.filePath("previous");
    const bool replacing = QFileInfo::exists(path);
    if (replacing)
        copy(path, backup);
    try {
        if (QFileInfo(file) != QFileInfo(path))
            copy(file, path);
        const auto live = folder + "/assets";
        const auto staged = tmp.filePath("assets");
        const auto old = tmp.filePath("old");
        if (!mod.assets.isEmpty()) {
            mkdir(staged);
            for (const auto &name : mod.assets)
                save(staged + "/" + name, mod.zip->read("assets/" + name));
        }
        publish(base, mod);
        const bool hadAssets = QFileInfo::exists(live);
        if (hadAssets)
            require(!QFileInfo(live).isSymLink() && QDir().rename(live, old), live);
        if (!mod.assets.isEmpty() && !QDir().rename(staged, live)) {
            if (hadAssets && !QDir().rename(old, live))
                tmp.setAutoRemove(false);
            fail("Cannot publish assets");
        }
    } catch (...) {
        for (const auto &name : indexFiles) {
            const auto target = folder + "/" + name;
            if (QFileInfo::exists(tmp.filePath(name)))
                copy(tmp.filePath(name), target);
            else
                QFile::remove(target);
        }
        if (replacing) {
            copy(backup, path);
        } else {
            QFile::remove(path);
        }
        throw;
    }
}
} // namespace

QJsonArray list(const QString &runtime) {
    QJsonArray rows;
    auto base = dir(runtime);
    for (const auto &file : QDir(base).entryList({"*.buzzmod"}, QDir::Files | QDir::NoSymLinks)) {
        Mod mod(base + "/" + file);
        mod.data["enabled"] = !QFileInfo::exists(base + "/" + mod.id + "/disabled");
        rows.append(mod.data);
    }
    return rows;
}

void install(const QString &runtime, const QString &file) {
    const auto base = dir(runtime);
    QLockFile lock(runtime + "/.question-studio-install.lock");
    require(lock.tryLock(0), "installation busy");
    if (!QFileInfo(file).isDir())
        return installOne(base, file);
    QTemporaryDir temp;
    require(temp.isValid(), "temporary directory");
    const auto path = temp.filePath("local.buzzmod");
    ArchiveWriter w(path);
    QDirIterator iter(QDir(file).absolutePath(), QDir::Files | QDir::NoSymLinks,
                      QDirIterator::Subdirectories);
    while (iter.hasNext()) {
        QFile f(iter.next());
        require(f.size() <= MaxArchiveEntryBytes && f.open(QIODevice::ReadOnly), f.fileName());
        w.add(QDir(file).relativeFilePath(f.fileName()), f.readAll());
    }
    w.commit();
    installOne(base, path);
}

// All language variants share an activation record. Remove them together
// so a cached EDAT never picks up a different variant by accident.
void uninstall(const QString &runtime, const QString &id) {
    const auto base = dir(runtime);
    QLockFile lock(runtime + "/.question-studio-install.lock");
    require(lock.tryLock(0), "installation busy");
    const auto folder = catalog(base, id);
    QTemporaryDir tmp(base + "/.remove-XXXXXX");
    require(tmp.isValid(), base);
    QStringList names;
    for (auto file : QDir(base).entryList({id + ".*.buzzmod"}, QDir::Files | QDir::NoSymLinks))
        if (Mod(base + "/" + file).id == id)
            names << file;
    require(!names.isEmpty(), "not installed " + id);
    QStringList moved;
    try {
        for (auto file : names) {
            require(QFile::rename(base + "/" + file, tmp.filePath(file)), file);
            moved << file;
        }
        const auto assets = folder + "/assets";
        const bool overlay = QFileInfo::exists(assets);
        if (overlay)
            require(!QFileInfo(assets).isSymLink() && QDir().rename(assets, tmp.filePath("assets")), assets);
        if (!QFile::remove(folder + "/info")) {
            if (overlay && !QDir().rename(tmp.filePath("assets"), assets))
                tmp.setAutoRemove(false);
            fail(id);
        }
        QFile::remove(folder + "/menu.lua");
        QFile::remove(folder + "/frontend.lua");
        QFile::remove(folder + "/gameplay.lua");
    } catch (...) {
        for (auto file : moved)
            if (!QFile::rename(tmp.filePath(file), base + "/" + file))
                tmp.setAutoRemove(false);
        throw;
    }
}
void enable(const QString &runtime, const QString &id, bool enabled) {
    const auto base = dir(runtime);
    const auto path = catalog(base, id);
    require(QFileInfo::exists(path + "/info"), "not installed " + id);
    if (!enabled)
        save(path + "/disabled", "1");
    else if (QFileInfo::exists(path + "/disabled"))
        require(QFile::remove(path + "/disabled"), id);
}
} // namespace studio::mods
