#include <QUrl>
#include "mods.h"
#include "document.h"
#include "mod_lua.h"
#include "../../port/mod_resources.h"
#include <QUuid>
#include "disc_image.h"
#include "ps2_media.h"
#include <QtEndian>
#include "languages.h"
#include "pack_codec.h"
#include <QCryptographicHash>
#include "../../port/mod_version.h"
#include <QDir>
#include <QSet>
#include <QDirIterator>
#include <QJsonDocument>
#include <QLockFile>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <functional>
#include <memory>

namespace studio::mods {
using namespace pack;
namespace {
const QString spec = "BUZZ/dependencies.json";
const QString expansion = "buzz.classic-expansion";
const QStringList resources{"rounds.lua", "scene.txt", "effects.bin", "discs.bc1", "clips.tsv", "rounds.adpcm"};
const QString globeId = "buzz.globetrotter.audio";
const QString tv = "buzz.quiz-tv", classic = "buzz.classic-rounds";
const QMap<QString, QString> scripts{{"AllThatApply", "buzzallthatapplyroundstart.clu"},
                                     {"PointStealer", "buzzpointstealerroundstart.clu"},
                                     {"TopRank", "buzzclassictoprank.clu"},
                                     {"FactOrFiction", "buzzclassicfactorfiction.clu"},
                                     {"HigherLower", "buzzclassichigherlower.clu"},
                                     {"Globetrotter", "buzzclassicglobetrotter.clu"},
                                     {"Rollover", "buzzclassicrollover.clu"},
                                     {"Virus", "buzzclassicvirus.clu"},
                                     {"PicturePerfect", "buzzclassicpictureperfect.clu"},
                                     {"TuneWarp", "buzzclassictunewarp.clu"},
                                     {"WatchIt", "buzzclassicwatchit.clu"},
                                     {"NameThatTune", "buzzclassicnamethattune.clu"},
                                     {"NameThatArtist", "buzzclassicnamethatartist.clu"}};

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
QByteArray json(const QJsonObject &o) {
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}
QJsonObject object(Archive &a, const QString &key) {
    require(a.entries.contains(key) && a.entries.value(key).size <= 8 * 1024 * 1024, key);
    auto obj = QJsonDocument::fromJson(a.read(key)).object();
    const int api = obj.value("apiVersion").toInt();
    const auto type = obj["type"].toString();
    const bool lua = type == "frontend" || type == "gameplay" || type == "roundLibrary";
    require(api == 1 || api == 2 || (api == 3 && (lua || type == "scriptPatch")) ||
            (api == 4 && lua) || ((api == 5 || api == 6) && (lua || type == "assets" || type == "studio")), "unsupported API in " + key);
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
QString provider(const QString &type) {
    return type == "AllThatApply" || type == "PointStealer" ? tv : classic;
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
    LuaBundle lua;
    QStringList hooks;
    QByteArray contract;
    bool api4() const { return data["apiVersion"].toInt() >= 4 && data["type"] != "assets" && data["type"] != "studio"; }
    QByteArray script() const { return api4() ? lua.source : zip->read(entry); }
    QByteArray patches;
    QStringList deps, types, assets;
    QMap<QString, QString> minimums;
    std::shared_ptr<Archive> zip;
    explicit Mod(const QString &path) {
        require(QFileInfo(path).isFile() && !QFileInfo(path).isSymLink(), "missing " + path);
        zip = std::make_shared<Archive>(path);
        validate();
    }
    explicit Mod(const QByteArray &bytes) : zip(std::make_shared<Archive>(bytes)) { validate(); }
    void validate() {
        data = object(*zip, "manifest.json");
        id = validId(data["id"].toString());
        code = variant(data["language"].toString("all"));
        require(id != expansion || data["type"] == "roundLibrary", "reserved expansion ID");
        if (data["apiVersion"].toInt() >= 5) {
            require(code == "all", "API 5 uses global packages");
            const auto resourceSpec = data.value("resources").toObject();
            if (data.contains("resources") || data["type"] == "assets") {
                require(!resourceSpec.contains("required") || resourceSpec["required"].isArray(),
                        "expected required archive array");
                const auto schema = resourceSpec["schema"].toInt();
                const auto target = resourceSpec["target"].toString("any");
                require(schema > 0 && QRegularExpression(R"(^(any|quizworld|[A-Z]{4}[0-9]{5})\z)").match(target).hasMatch(),
                        "invalid resource schema or target");
                contract = validId(resourceSpec["id"].toString()).toLatin1() + " " + QByteArray::number(schema) + " " + target.toLatin1();
                for (auto v : resourceSpec["required"].toArray()) {
                    auto name = v.toString();
                    require(buzz_mods::archiveName(name.toStdString()), "invalid required archive");
                    contract += " " + name.toLatin1();
                }
            }
            if (data.contains("studio")) {
                require(data["type"] == "studio" || !contract.isEmpty(),
                        "game tools require a resource contract");
                auto toolPath = data["studio"].toObject()["entry"].toString();
                require(toolPath.startsWith("studio/") && toolPath.endsWith(".lua") && !toolPath.contains("..") &&
                        zip->entries.contains(toolPath) && zip->entries[toolPath].size <= 256 * 1024, "invalid Studio entry");
            }
        }
        if (api4()) {
            require(!data.contains("event") && !data.contains("events") && !data.contains("hooks"), "API 4 declares events and hooks in Lua");
            lua.build(*zip, data["entry"].toString(), data["type"].toString());
            require(!lua.events.contains("frontend.home") || data["apiVersion"].toInt()>=5,"frontend.home requires API 5");
            data["events"] = QJsonArray::fromStringList(lua.events);
        }
        if (data["type"] == "roundLibrary") {
            entry = data["entry"].toString();
            require(data["apiVersion"].toInt() >= 3 && code == "all" && entry.endsWith(".lua") &&
                    zip->entries.contains(entry) && zip->entries[entry].size > 0 &&
                    zip->entries[entry].size <= 256 * 1024, "invalid round library");
            auto names = strings(data["provides"], false);
            require(!names.isEmpty() && names.size() <= 64, "invalid round library");
            const auto layout = data.value("presentation").toObject();
            const auto discs = strings(layout["discs"], false);
            const auto cues = strings(layout["reactions"], false);
            require(discs.size() + cues.size() <= 255, "too many sound cues");
            for (const auto &type : discs)
                require(names.contains(type), "unknown disc " + type);
            require(!layout["legacyDefault"].toBool() || id == expansion, "reserved legacy launcher");
            require(data.value("packFiles").isUndefined() || data.value("packFiles").isArray(), "expected packFiles array");
            for (auto v : data.value("packFiles").toArray())
                require(QRegularExpression("^[a-z0-9_-]{1,55}[.](clu|sdi|rsf)\\z").match(v.toString()).hasMatch(),
                        "invalid pack file");
            const auto bundled = data.value(data["apiVersion"].toInt()>=5 ? "bundledResources" : "resources");
            require(bundled.isUndefined() || bundled.isArray(), "expected bundled resource array");
            for (auto v : bundled.toArray()) {
                const auto file = v.toString();
                require(resources.mid(1).contains(file) && zip->entries.value(file).size > 0 &&
                        zip->entries.value(file).size <= (file == "scene.txt" ? 8 : 64) * 1024 * 1024, "invalid resource " + file);
            }
            if (!discs.isEmpty())
                require(zip->entries.value("discs.bc1").size == discs.size() * 131072, "invalid disc atlas");
            if (id == expansion) {
                names.sort();
                auto legacy = scripts.keys();
                legacy.removeIf([](const QString &type) { return isMusicRound(type); });
                auto sortedDiscs = discs;
                sortedDiscs.sort();
                require((names == legacy || names == scripts.keys()) && sortedDiscs == names &&
                        zip->entries.value("scene.txt").size > 0 &&
                        zip->entries.value("effects.bin").size > 0 &&
                        zip->entries.contains("clips.tsv") == zip->entries.contains("rounds.adpcm"),
                        "incomplete Classic Rounds");
            }
        } else if (data["type"] == "scriptPatch") {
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
        } else if (data.value("type")=="studio" && data["apiVersion"].toInt()>=5) {
            const auto output=data["studio"].toObject()["output"].toString();
            require(contract.isEmpty() && (output=="questions" || output=="text"),"expected Studio output format");
        } else if (data.value("type") == "assets" && !contract.isEmpty()) {
            require(!data.contains("entry"), "asset providers have no game entry");
        } else if (data.value("type") == "assets") {
            require(data.value("apiVersion").toInt() == 2 && code == "all", "expected global asset package");
            quint64 total = 0;
            for (const auto &key : zip->entries.keys()) {
                if (key == "manifest.json")
                    continue;
                const auto name = key.mid(7);
                require(key.startsWith("assets/") && buzz_mods::archiveName(name.toStdString()), "invalid asset " + key);
                const auto size = zip->entries[key].size;
                total += size;
                require(size && total <= 1024ull * 1024 * 1024, "invalid asset size");
                assets << name;
            }
            require(!assets.isEmpty(), "empty overlay");
        } else if (data["type"] == "frontend") {
            require(data["apiVersion"].toInt() >= 3 && code == "all", "expected global frontend mod");
            entry = data["entry"].toString();
            require(entry.startsWith("scripts/") && entry.endsWith(".lua") &&
                    zip->entries.contains(entry) && zip->entries[entry].size > 0, "missing frontend entry");
            require(data.value("state").isUndefined() || data.value("state").isArray(), "expected state array");
        } else if (data.value("apiVersion").toInt() >= 2) {
            require(data.value("type") == "gameplay" && code == "all", "expected global gameplay add-on");
            entry = data["entry"].toString();
            event = data.value("event").toString();
            if (data["apiVersion"].toInt() >= 3) {
                static const QRegularExpression targetName(R"(^[A-Za-z_]\w*(?:[.][A-Za-z_]\w*)*\z)");
                const QStringList kinds{"before", "after", "around", "replace", "modifyArgs", "modifyReturn"};
                require(data.value("hooks").isUndefined() || data.value("hooks").isArray(), "expected hooks array");
                if (api4()) {
                    QJsonArray derived;
                    for (const auto &key : lua.hooks)
                        derived.append(QJsonObject{{"kind", key.section(':', 0, 0)}, {"target", key.section(':', 1)}});
                    data["hooks"] = derived;
                }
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
            require(api4() || (!hooks.isEmpty() && event.isEmpty()) || event == "round.support" || event == "pie.scoring" || event == "eliminator.no_answers", "unknown event");
            require(entry.startsWith("scripts/") && entry.endsWith(".lua") &&
                        zip->entries.contains(entry) && zip->entries[entry].size > 0, "missing entry script");
        }
        const auto dependencies = data.value("requires");
        require(dependencies.isUndefined() || dependencies.isArray(), "expected requires array");
        for (const auto &item : dependencies.toArray()) {
            const bool versioned = item.isObject() && data["apiVersion"].toInt() >= 3;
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
        if (data["apiVersion"].toInt() >= 3) {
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
            require(!scripts.contains(type) || id == provider(type), "reserved round " + type);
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
QList<Mod> resolve(const QString &base, const QStringList &ids, const QString &code, const Mod *root = nullptr) {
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
    for (const auto &id : ids) {
        visit(id);
        if (root) checkMinimum(*root, id);
    }
    return ordered;
}
QString owner(const QString &key) {
    if (key.contains("/CLASSIC/")) {
        // Bank 7 contains explanations tied to individual Fact or Fiction questions.
        if (key.contains("/CLASSIC/FOF/") && key.section('/', -1).startsWith('7'))
            return {};
        const auto code = key.section('/', 2, 2);
        return code == "TR" ? "TopRank" : code == "FOF" ? "FactOrFiction" :
               code == "GT" ? "Globetrotter" : code == "VI" ? "Virus" :
               code == "PP" ? "PicturePerfect" : code == "RO" ? "Rollover" : "HigherLower";
    }
    const auto leaf = key.section('/', -1);
    if (key.contains("/SCRIPTS/")) {
        if (leaf.startsWith("buzzqtvpointstealer"))
            return "PointStealer";
        return scripts.key(leaf);
    }
    if (key.contains("/QUESTIONASSETS/"))
        return {};
    if (leaf == "BQC-RoundBumper.rsf")
        return "common";
    if (leaf == "BCL-MX_ATA.sdi")
        return "AllThatApply";
    if (leaf == "BCL-MX_PS.sdi")
        return "PointStealer";
    if (leaf == "BCL-MX_GT.sdi" || leaf == "BCL-BL_GT.rsf") return "Globetrotter";
    if (leaf == "BCL-MX_RO.sdi" || leaf == "BCL-BL_RO.rsf") return "Rollover";
    if (leaf == "BCL-MX_VI.sdi" || leaf == "BCL-BL_VI.rsf") return "Virus";
    if (leaf == "BCL-MX_TW.sdi") return "TuneWarp";
    if (leaf == "BCL-MX_WI.sdi") return "WatchIt";
    if (leaf == "BCL-MX_NT.sdi") return "NameThatTune";
    if (leaf == "BCL-MX_NA.sdi") return "NameThatArtist";
    if (leaf == "BCL-MX_PP.sdi" || leaf == "BCL-BL_PP.rsf") return "PicturePerfect";
    if (leaf.startsWith("BCL-"))
        return leaf.contains("_TR.") ? "TopRank" : leaf.contains("_FOF.") ? "FactOrFiction" : "HigherLower";
    if (leaf.startsWith("BQC-") || leaf.startsWith("90239450000") || leaf.startsWith("90239190000"))
        return leaf.contains("_PS.") || leaf.startsWith("90239190000") ? "PointStealer" : "AllThatApply";
    return {};
}
} // namespace

QString split(const QString &source, const QString &out, const QString &content, const QStringList &extra,
              bool narrated) {
    require(!out.isEmpty(), "missing output directory");
    const auto name = QFileInfo(source).fileName();
    require(QRegularExpression("^[A-Z]{3}PACK[0-9]{4}\\.edat$").match(name).hasMatch(), name);
    const auto slot = name.left(3), pack = name.mid(3, 8), num = QString::number(pack.right(4).toInt());
    const auto code = variant(content.isEmpty() ? languageCode(slot) : languageCode(content));
    const auto dest = out + "/" + pack + "/" + name, base = out + "/mods";
    mkdir(out + "/" + pack);
    mkdir(base);
    require(QFileInfo(source) != QFileInfo(dest), "choose another export folder");
    Archive a(source);
    const auto design = slot + "/SCRIPTS/GENERATED/buzzroundtypes.clu";
    require(!a.entries.contains(spec) && a.entries.contains(design), "expected a mixed Studio pack");
    auto lua = a.read(design);
    require(lua.contains("CreateGamePlanDesign("), "unknown game plan");
    // Older Studio packs embedded scripts and original soundtrack names.
    // Normalize those to the same portable launchers produced by new builds.
    lua.replace("'BQC-BL_ATA'", "RoundThemeTuneNames.BoilingPoint");
    lua.replace("'BQC-BL_PS'", "RoundThemeTuneNames.PointStealer");
    for (auto loop : {"'BCL-BL_TR'", "'BCL-BL_FOF'", "'BCL-BL_WSO'", "'BCL-BL_GT'", "'BCL-BL_RO'",
                      "'BCL-BL_VI'", "'BCL-BL_PP'"})
        lua.replace(loop, "RoundThemeTuneNames.PointBuilder");
    ArchiveWriter packOut(dest);
    QMap<QString, QStringList> media;
    QStringList optional;
    for (const auto &key : a.entries.keys()) {
        const auto type = owner(key);
        if (key == design) {
            packOut.add(key, lua);
        } else if (type.isEmpty() || narrated) {
            packOut.add(key, a.read(key));
        } else if (key.contains("/SCRIPTS/")) {
            if (!key.endsWith("/" + scripts[type]))
                continue; // obsolete imported bytecode
            const auto bytes = a.read(key);
            const auto id = provider(type) + ".media";
            if (!optional.contains(id))
                optional << id;
            const auto marker = provider(type) == tv ? "local themes = {" : "local solutions = {";
            const auto begin = bytes.indexOf(marker);
            const auto end = bytes.indexOf("\n}\n", begin);
            require(begin >= 0 && end > begin, "missing question context " + key);
            auto data = bytes.mid(begin, end + 3 - begin);
            data += "IncludeScript('@buzz-port/rounds','buzz.classic-expansion')\nBuzzStartRound('" + type.toLatin1() + "','BC" +
                    num.toLatin1() + "_" + type.toLatin1() + "',";
            data += provider(type) == tv ? "{},themes," : "solutions,{},";
            data += "--@presentation\n'',false,'" + code.toLatin1() + "')\n";
            packOut.add(key, data);
        } else {
            const auto id = (type == "common" ? tv : provider(type)) + ".media";
            media[id] << key;
        }
    }
    for (const auto &id : media.keys()) {
        const auto path = modFile(base, id, code);
        ArchiveWriter w(path);
        for (const auto &key : media[id])
            w.add("media/" + (key.startsWith(slot + "/") ? "local" + key.mid(3) : key), a.read(key));
        w.add("manifest.json",
              json({{"apiVersion", 1},
                    {"id", id},
                    {"language", code},
                    {"name", id == tv + ".media" ? "Quiz TV • Audio & video" : "Classic • Audio & video"},
                    {"version", "1.0.0"}}));
        w.commit();
    }
    packOut.add(spec, json({{"apiVersion", 1},
                            {"language", code},
                            {"optional", QJsonArray::fromStringList(optional)},
                            {"requires", QJsonArray::fromStringList(extra)}}));
    packOut.commit();
    return dest;
}

namespace {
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
    for (const auto &key : {"description", "descriptionPl"}) {
        const auto text = mod.data[key].toString().simplified().left(120);
        if (!text.isEmpty()) info += "@" + QByteArray(key) + " " + field(text) + "\n";
    }
    const auto translations = mod.data["translations"].toObject();
    require(translations.size() <= 64, "too many translations");
    for (auto lang = translations.begin(); lang != translations.end(); ++lang) {
        const auto code = validId(lang.key().toLower()).toLatin1();
        const auto labels = lang.value().toObject();
        require(labels.size() <= 128, "too many translated options");
        for (auto it = labels.begin(); it != labels.end(); ++it) {
            const auto text = field(it.value().toString());
            if (!text.isEmpty())
                info += "@locale " + code + "\t" + validId(it.key()).toLatin1() + "\t" + text + "\n";
        }
    }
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
    if (mod.id == globeId) {
        require(mod.code == "all" && mod.zip->entries.contains("travel.bin"), "missing travel bank");
        const auto bank = mod.zip->read("travel.bin");
        require(bank.startsWith("BGT1") && bank.size() <= 64 * 1024 * 1024, "invalid travel bank");
        save(folder + "/travel.bin", bank);
    }
    save(folder + "/menu.lua",
         mod.zip->entries.contains("menu.lua") ? mod.zip->read("menu.lua") : QByteArray());
    // The guest stages each registration until the entire entry succeeds.
    QByteArray gameplay;
    QByteArray eventSet;
    if (mod.api4()) {
        info += "@api " + QByteArray::number(mod.data["apiVersion"].toInt()) + "\n";
        for (const auto &name : mod.lua.events) {
            info += "@event " + name.toLatin1() + "\n";
            eventSet += "['" + name.toLatin1() + "']=true,";
        }
    }
    if (!mod.event.isEmpty())
        info += "@event " + mod.event.toLatin1() + "\n";
    if (mod.data["apiVersion"].toInt() >= 3) {
        info += "@priority " + QByteArray::number(mod.data.value("priority").toInt()) + "\n";
        for (const auto &dep : strings(mod.data.value("loadAfter")))
            info += "@after " + dep.toLatin1() + "\n";
    }
    if (mod.data["type"]=="studio") info+="@studio-only\n";
    if (!mod.contract.isEmpty()) info += "@resources " + mod.contract + "\n";
    info += mod.patches;
    QByteArray frontend, api;
    if (mod.data["apiVersion"].toInt()>=5 && !mod.entry.isEmpty()) {
        QFile sdk(":/mods/api5.lua");
        require(sdk.open(QIODevice::ReadOnly),"missing API 5 adapters");
        if (mod.data["type"]=="roundLibrary")
            api="local Buzz={id='"+mod.id.toLatin1()+"'}\n";
        api+=sdk.readAll()+"\n";
        if (mod.data["type"]!="frontend") {
            for(auto v:mod.data["state"].toArray()){
                auto item=v.toObject();
                auto key=validId(item["id"].toString());
                require(!keys.contains(key),"duplicate state");
                keys.insert(key);
                info+="@state "+key.toLatin1()+"\t"+field(item["label"].toString())+"\n";
            }
        }
    }
    if (mod.data["type"] == "roundLibrary") {
        info += "@library\n";
        require(api.size()+mod.script().size()<=256*1024,"round library too large");
        save(folder + "/rounds.lua", api+mod.script());
        const auto layout = mod.data.value("presentation").toObject();
        if (layout["legacyDefault"].toBool()) info += "@default-library\n";
        for (auto type : strings(mod.data["provides"], false)) info += "@type " + type.toLatin1() + "\n";
        for (auto type : strings(layout["discs"], false)) info += "@disc " + type.toLatin1() + "\n";
        for (auto cue : strings(layout["reactions"], false)) info += "@cue " + cue.toLatin1() + "\n";
        for (auto file : mod.data.value("packFiles").toArray()) info += "@pin " + file.toString().toLatin1() + "\n";
        for (const auto &name : resources.mid(1)) {
            if (mod.zip->entries.contains(name))
                save(folder + "/" + name, mod.zip->read(name));
            else if (QFileInfo::exists(folder + "/" + name))
                require(QFile::remove(folder + "/" + name), name);
        }
    } else if (mod.data["type"] == "frontend") {
        for (auto v : mod.data["state"].toArray()) {
            const auto item = v.toObject();
            const auto key = validId(item["id"].toString());
            require(!keys.contains(key), "duplicate state key " + key);
            keys.insert(key);
            info += "@state " + key.toLatin1() + "\t" + field(item["label"].toString()) + "\n";
        }
        frontend = "BuzzFrontend.register('" + mod.id.toLatin1() + "',function(Buzz)\n" +
                   api + mod.script() + "\nend" + (mod.api4() ? ",{" + eventSet + "}" : QByteArray()) + ")\n";
        require(frontend.size() <= 256 * 1024, "frontend script too large");
    } else if (!mod.entry.isEmpty() && mod.data["apiVersion"].toInt() >= 3) {
        QByteArray declarations;
        for (const auto &hook : mod.hooks) {
            declarations += "['" + hook.toLatin1() + "']=true,";
            info += "@hook " + hook.toLatin1() + "\n";
        }
        const auto provider = mod.api4() ? "{" + eventSet + "}" : "'" + mod.event.toLatin1() + "'";
        gameplay = "BuzzGameplay.extension('" + mod.id.toLatin1() + "'," + provider +
                   ",{" + declarations + "},function(Buzz)\n" + api + mod.script() + "\nend)\n";
        require(gameplay.size() <= 256 * 1024, "gameplay script too large");
    } else if (!mod.entry.isEmpty()) {
        gameplay = "local api = assert(BuzzGameplay)\n"
                   "if api.loaded('" + mod.id.toLatin1() + "') then return end\n"
                   "if api.begin and not api.begin('" + mod.id.toLatin1() + "', '" + mod.event.toLatin1() +
                   "') then return end\n"
                   "local function entry(Buzz)\n" + mod.script() +
                   "\nend\napi.register('" + mod.id.toLatin1() + "', '" + mod.event.toLatin1() +
                   "', entry(api.context('" + mod.id.toLatin1() + "')))\n";
        require(gameplay.size() <= 256 * 1024, "gameplay script too large");
    }
    save(folder + "/frontend.lua", frontend);
    save(folder + "/gameplay.lua", gameplay);
    save(folder + "/info", info);
}
void compose(const QString &base, const QString &src, const QString &dest) {
    Archive a(src);
    const auto cfg = object(a, spec);
    const auto code = variant(cfg["language"].toString());
    const auto wanted = strings(cfg["rounds"], false);
    const auto pack = QFileInfo(src).fileName();
    require(QRegularExpression("^[A-Z]{3}PACK[0-9]{4}\\.edat$").match(pack).hasMatch(), pack);
    auto slot = pack.left(3);
    auto number = QByteArray::number(pack.mid(7, 4).toInt());
    const auto root = slot + "/SCRIPTS/";
    const auto design = root + "GENERATED/buzzroundtypes.clu";
    const auto reg = root + "register.clu";
    auto plan = a.read(design);
    ArchiveWriter out(dest);
    QSet<QString> seen;
    auto put = [&](QString key, const QByteArray &data) {
        require(!seen.contains(key.toLower()), "asset conflict: " + key);
        seen.insert(key.toLower());
        out.add(key, data);
    };
    QMap<QString, QByteArray> presentation;
    QSet<QByteArray> movies;
    for (const auto &id : strings(cfg["optional"])) {
        require(id == tv + ".media" || id == classic + ".media", "unknown optional media");
        const auto path = locate(base, id, code);
        if (!QFileInfo::exists(path))
            continue;
        Mod mod(path);
        require(mod.id == id && mod.types.isEmpty(), "invalid presentation mod");
        const auto enabled = "IncludeScript('@buzz-port/mod','" + id.toLatin1() + "')";
        for (const auto &key : mod.zip->entries.keys()) {
            if (!key.startsWith("media/"))
                continue;
            auto dst = key.mid(6);
            if (dst.startsWith("local/"))
                dst = slot + dst.mid(5);
            const auto type = owner(dst);
            if (type.isEmpty() || dst.contains("/SCRIPTS/") ||
                (type != "common" && !a.entries.contains(root + scripts[type])))
                continue;
            put(dst, mod.zip->read(key));
            const auto filename = dst.section('/', -1);
            // Presentation filenames are interpolated as Lua string literals.
            if (filename.startsWith("BCL-"))
                require(QRegularExpression("^[A-Za-z0-9_.-]+$").match(filename).hasMatch(), "invalid media name");
            const auto leaf = filename.toLatin1();
            if (leaf.startsWith("BQC-MX_"))
                movies.insert(leaf);
            if (leaf.startsWith("BQC-MX_Default_"))
                presentation[type] = "''," + enabled;
            if (leaf.startsWith("BCL-MX_"))
                presentation[type] = enabled + " and '" + leaf + "' or '',false";
            if (leaf.startsWith("BCL-BL_") || leaf == "BQC-BL_PS.rsf" || leaf == "BQC-BL_ATA.rsf") {
                const auto start = plan.indexOf("AddRoundType(" +
                                                QByteArray::number(type == "AllThatApply"    ? 20
                                                                   : type == "PointStealer"  ? 21
                                                                   : type == "TopRank"       ? 22
                                                                   : type == "FactOrFiction" ? 23
                                                                   : type == "Globetrotter"  ? 25
                                                                   : type == "Rollover"      ? 26
                                                                   : type == "Virus"         ? 27
                                                                   : type == "PicturePerfect"? 28
                                                                                             : 24) +
                                                ",");
                if (start < 0)
                    continue;
                const auto music = plan.indexOf("RoundThemeTuneNames.", start);
                if (music > start && music < plan.indexOf(")\n", start))
                    plan.insert(music, enabled + " and '" + leaf.chopped(4) + "' or ");
            }
        }
    }
    for (const auto &key : a.entries.keys())
        if (key != reg && key != design && key != spec) {
            auto bytes = a.read(key);
            const auto type = owner(key);
            if (key.startsWith(root) && presentation.contains(type)) {
                // A media mod can originate from a pack with different subjects.
                if (provider(type) == tv) {
                    const auto suffix = type == "PointStealer" ? "_PS.sdi" : "_ATA.sdi";
                    for (QByteArray theme : {"music", "sports", "TVCinema", "Lifestyle", "Knowledge"})
                        if (!movies.contains("BQC-MX_" + theme + suffix))
                            bytes.replace("] = '" + theme + "',", "] = 'Default',");
                }
                bytes.replace("--@presentation\n'',false", presentation[type]);
            }
            put(key, bytes);
        }
    QByteArray launch;
    for (const auto &script : scripts)
        if (a.entries.contains(root + script) && a.read(root + script).contains("@buzz-port/rounds")) {
            launch = classicGuard;
            break;
        }
    QByteArray registrations = "IncludeScript('RoundThemeNames')\n";
    QStringList supplied;
    QSet<int> roundIds;
    static const QRegularExpression declaration("AddRoundType\\(\\s*([0-9]+),\\s*'([A-Za-z0-9_]+)'");
    // Older third-party mods may use 25–28. Accept those IDs only when the
    // selected pack leaves the corresponding built-in slots free.
    auto registered = declaration.globalMatch(QString::fromUtf8(plan));
    while (registered.hasNext())
        roundIds.insert(registered.next().captured(1).toInt());
    for (const auto &mod : resolve(base, strings(cfg["requires"]), code)) {
        launch += "if not IncludeScript('@buzz-port/mod','" + mod.id.toLatin1() + "') then return end\n";
        for (const auto &key : mod.zip->entries.keys())
            if (key.startsWith("common/Global/") && !key.endsWith('/'))
                put(key.mid(7), mod.zip->read(key));
        for (const auto &type : mod.types) {
            if (scripts.contains(type) && !wanted.contains(type))
                continue;
            const auto prefix = "rounds/" + type + "/";
            auto definition = mod.zip->read(prefix + "register.lua").replace("@PACK@", number);
            const auto match = declaration.match(QString::fromUtf8(definition));
            const int id = match.captured(1).toInt();
            require(match.captured(2) == type && id >= (scripts.contains(type) ? 20 : 25) && id < 256 &&
                        !roundIds.contains(id),
                    "invalid or conflicting round " + type);
            roundIds.insert(id);
            supplied << type;
            registrations += definition + "\n";
            for (const auto &key : mod.zip->entries.keys()) {
                if (!key.startsWith(prefix) || key.endsWith('/') || key == prefix + "register.lua")
                    continue;
                auto target = key.mid(prefix.size());
                require(target.startsWith("local/") || target.startsWith("Global/"), target);
                if (target.startsWith("local/"))
                    target = slot + target.mid(5);
                auto bytes = mod.zip->read(key);
                if (target.endsWith(".clu") && !bytes.startsWith("\x1bLua")) {
                    bytes.replace("@PACK@", number);
                    bytes.replace("--@BUZZ_CONTEXT@\n", cfg["bindings"].toObject()[type].toString().toUtf8());
                }
                put(target, bytes);
            }
        }
    }
    for (const auto &type : wanted)
        require(supplied.contains(type), "missing round " + type);
    put(design, registrations + plan);
    put(reg, launch + "IncludeScript('Generated/QuestionCategories')\nIncludeScript('Generated/"
                      "BuzzRoundTypes')\nIncludeScript('Generated/AddPackInfo')\n");
    out.commit();
}
QString stamp(const QString &path) {
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    require(f.open(QIODevice::ReadOnly) && h.addData(&f), path);
    return h.result().toHex();
}
void remember(const QString &base, const QString &src, const QString &dest) {
    const auto title = QFileInfo(dest).dir().absoluteFilePath("../..");
    const auto folder = base + "/packs/" + QDir(QDir::cleanPath(title)).dirName();
    mkdir(base + "/packs");
    mkdir(folder);
    const auto file = folder + "/" + QFileInfo(src).fileName();
    copy(src, file);
    save(file + ".sha256", stamp(dest).toLatin1());
}
void refresh(const QString &base, const Mod &mod) {
    const QDir packs(base + "/packs");
    if (!packs.exists())
        return;
    for (const auto &title : packs.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        require(QRegularExpression("^[A-Z]{4}[0-9]{5}$").match(title).hasMatch(), title);
        QDir files(packs.filePath(title));
        for (auto file : files.entryList({"???PACK????.edat"}, QDir::Files | QDir::NoSymLinks)) {
            const auto src = files.filePath(file);
            Archive a(src);
            auto cfg = object(a, spec);
            if ((!strings(cfg["requires"]).contains(mod.id) && !strings(cfg["optional"]).contains(mod.id)) ||
                (mod.code != "all" && cfg["language"].toString() != mod.code))
                continue;
            const auto dest = base + "/../dev_hdd0/game/" + title + "/USRDIR/" + file.mid(3, 8) + "/" + file;
            QFile expected(src + ".sha256");
            if (!QFileInfo::exists(dest) || !expected.open(QIODevice::ReadOnly) ||
                stamp(dest) != QString::fromLatin1(expected.readAll()))
                continue;
            expected.close();
            compose(base, src, dest);
            save(src + ".sha256", stamp(dest).toLatin1());
        }
    }
}
void installOne(const QString &base, const QString &file) {
    Mod mod(file);
    const auto path = modFile(base, mod.id, mod.code);
    for (const auto &key : mod.zip->entries.keys())
        mod.zip->read(key); // verify CRC before publishing
    require(!mod.deps.contains(mod.id), "circular dependency");
    for (const auto &dep : resolve(base, mod.deps, mod.code, &mod))
        require(dep.id != mod.id, "dependency cycle");
    QTemporaryDir tmp(base + "/.update-XXXXXX");
    require(tmp.isValid(), base);
    // Variants share one menu and activation record. Restore that record
    // even if the failed update was the first install for this language.
    const auto folder = catalog(base, mod.id);
    QStringList indexFiles{"disabled", "info", "menu.lua", "gameplay.lua", "frontend.lua"};
    indexFiles += resources;
    if (mod.id == expansion) indexFiles << "globe.txt";
    if (mod.id == globeId) indexFiles << "travel.bin";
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
        if (!mod.contract.isEmpty()) {
            const auto prior = replacing ? Mod(backup).contract : QByteArray{};
            if (prior.isEmpty() || (prior != mod.contract && prior.toStdString() !=
                buzz_mods::resolveContract(QDir(base).filesystemAbsolutePath().parent_path(), mod.contract.toStdString())))
                save(folder + "/disabled","1");
        }
        publish(base, mod);
        if (mod.id == expansion) QFile::remove(folder + "/globe.txt");
        refresh(base, mod);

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
            Mod old(path);
            refresh(base, old);
        } else {
            QFile::remove(path);
        }
        throw;
    }
}
} // namespace

QJsonObject tool(const QString &runtime, const QString &id, QJsonObject inputs, QString out) {
    auto base=dir(runtime);
    Mod m(modFile(base,validId(id),"all"));
    require(m.data["apiVersion"].toInt()>=5 && m.data.contains("studio"), "no Studio tool");
    const auto suffix=m.data["type"]=="studio" ?
        (m.data["studio"].toObject()["output"]=="questions" ? ".buzz.json" : ".txt") : ".buzzresources";
    require(out.isEmpty() || (out.endsWith(suffix,Qt::CaseInsensitive) && (m.data["type"]=="studio" || !m.contract.isEmpty())),
            "wrong output file extension");
    return runStudioTool(runtime, *m.zip, m.data, m.contract, inputs, out);
}

QJsonArray list(const QString &runtime) {
    QJsonArray rows;
    auto base = dir(runtime);
    for (const auto &file : QDir(base).entryList({"*.buzzmod"}, QDir::Files | QDir::NoSymLinks)) {
        Mod mod(base + "/" + file);
        mod.data["enabled"] = !QFileInfo::exists(base + "/" + mod.id + "/disabled");
        if (!mod.contract.isEmpty()) {
            buzz_mods::ResourceSet set;
            set.verify(QDir(base + "/" + mod.id).filesystemAbsolutePath(), mod.contract.toStdString());
            mod.data["rollbackAvailable"] = QFileInfo::exists(base + "/" + mod.id + "/previous");
            if (!set.issue.empty()) {
                mod.data["blocked"] = QString::fromStdString(set.issue);
                mod.data["enabled"] = false;
            }
        }
        if (mod.data["type"]=="studio") {
            mod.data["enabled"]=false;
            mod.data["blocked"]="Studio";
        }
        rows.append(mod.data);
    }
    return rows;
}

void exportClassic(const QString &path) {
    ArchiveWriter writer(path);
    QDirIterator entries(":/classic", QDir::Files, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto name = entries.next().mid(QString(":/classic/").size());
        QFile f(":/classic/" + name);
        require(f.open(QIODevice::ReadOnly), name);
        writer.add(name, f.readAll());
    }
    require(QFileInfo::exists(":/classic/rounds.lua"), "Classic Rounds resources missing");
    writer.commit();
}

void installClassic(const QString &runtime) {
    QTemporaryDir tmp;
    require(tmp.isValid(), "temporary directory");
    const auto path = tmp.filePath("ClassicRounds.buzzmod");
    exportClassic(path);
    install(runtime, path);
}

QString githubRepository(QString input) {
    static const QRegularExpression pattern(
        R"(\A(?:https://github\.com/)?([a-z0-9][a-z0-9-]{0,38}/[a-z0-9_][a-z0-9_.-]{0,99}?)(?:\.git)?(?:/releases(?:/latest)?)?/?\z)",
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(input.trimmed()).captured(1);
}

static bool validRepository(const QString &slug) {
    return !slug.isEmpty() && githubRepository(slug) == slug;
}

QString catalogUrl(const QString &repository, const QJsonObject &release) {
    if (!validRepository(repository))
        return {};
    for (auto v : release["assets"].toArray()) {
        auto asset = v.toObject();
        if (asset["name"] == "catalog.json") {
            const auto tag = release["tag_name"].toString();
            require(QRegularExpression(R"(^[a-zA-Z0-9_][a-zA-Z0-9_.+-]{0,127}\z)").match(tag).hasMatch(),
                    "Invalid catalog release tag");
            return "https://github.com/" + repository + "/releases/download/" + tag + "/catalog.json";
        }
    }
    return {};
}

QJsonArray releaseAssets(const QString &repository, const QJsonObject &release) {
    QJsonArray result;
    if (!validRepository(repository))
        return result;
    const auto prefix = "https://github.com/" + repository + "/releases/download/";
    for (const auto &v : release["assets"].toArray()) {
        auto asset = v.toObject();
        const auto url = asset["browser_download_url"].toString();
        if (asset["name"].toString().endsWith(".buzzmod", Qt::CaseInsensitive) &&
            url.startsWith(prefix, Qt::CaseInsensitive) &&
            QUrl(url)
                .adjusted(QUrl::NormalizePathSegments)
                .toString()
                .startsWith(prefix, Qt::CaseInsensitive))
            result.append(QJsonObject{{"name", asset["name"]},
                                      {"size", asset["size"]},
                                      {"browser_download_url", url},
                                      {"digest", asset["digest"]}});
    }
    return result;
}

QJsonArray catalogAssets(const QJsonObject &catalog) {
    return catalogAssets(officialRepository, catalog);
}

// Only construct URLs below this repository's release path. The catalog
// cannot supply arbitrary URLs or opt out of verifying a package digest.
QJsonArray catalogAssets(const QString &repository, const QJsonObject &catalog) {
    if (!validRepository(repository))
        return {};
    const auto tag = catalog["tag"].toString();
    const auto mods = catalog["mods"].toArray();
    static const QRegularExpression version(R"(^[a-zA-Z0-9_][a-zA-Z0-9_.+-]{0,127}\z)");
    static const QRegularExpression filename(R"(^[A-Za-z0-9_-]+\.buzzmod\z)");
    static const QRegularExpression hash(R"(^[0-9a-f]{64}\z)");
    if (catalog["schema"].toInt() != 1 || !version.match(tag).hasMatch() || mods.size() > 256)
        return {};
    QSet<QString> ids;
    QJsonArray assets;
    for (const auto &entry : mods) {
        auto mod = entry.toObject();
        const auto file = mod["file"].toString();
        const auto digest = mod["sha256"].toString();
        const auto id = mod["id"].toString();
        if (!filename.match(file).hasMatch() || !hash.match(digest).hasMatch() ||
            mod["size"].toInteger() <= 0 || mod["size"].toInteger() > 256LL * 1024 * 1024 || id.isEmpty() ||
            ids.contains(id) || mod["version"].toString().isEmpty())
            return {};
        ids.insert(id);
        mod.remove("gitBlob");
        if (mod.contains("configure") ||
            (mod.contains("apiVersion") && (mod["apiVersion"].toInt() < 1 || mod["apiVersion"].toInt() > 6)))
            continue;
        mod["browser_download_url"] =
            QString("https://github.com/") + repository + "/releases/download/" + tag + "/" + file;
        mod["digest"] = "sha256:" + digest;
        assets.append(mod);
    }
    return assets;
}

QJsonArray treeAssets(const QString &repository, const QJsonObject &tree) {
    if (!validRepository(repository) || tree["truncated"].toBool(true))
        return {};
    static const QRegularExpression objectId(R"(^[0-9a-f]{40}\z)");
    QJsonArray result;
    for (auto v : tree["tree"].toArray()) {
        const auto entry = v.toObject();
        const auto path = entry["path"].toString();
        const auto parts = path.split('/');
        const auto size = entry["size"].toInteger();
        const auto sha = entry["sha"].toString();
        if (!path.endsWith(".buzzmod", Qt::CaseInsensitive) || path.size() > 1024 || parts.contains("") ||
            parts.contains(".") || parts.contains("..") || path.contains('\\') || entry["type"] != "blob" ||
            (entry["mode"] != "100644" && entry["mode"] != "100755") || !objectId.match(sha).hasMatch() ||
            size <= 0 || size > 256LL * 1024 * 1024)
            continue;
        result.append(QJsonObject{
            {"name", parts.last()},
            {"description", path},
            {"size", size},
            {"gitBlob", sha},
            {"browser_download_url", QString("https://raw.githubusercontent.com/") + repository + "/HEAD/" +
                                         QString::fromLatin1(QUrl::toPercentEncoding(path, "/"))}});
    }
    return result;
}

// Never merge arbitrary manifest keys into network metadata (URL, size, digest).
QJsonObject packageMetadata(const QJsonObject &asset, const QByteArray &bytes) {
    require(verifyDownload(asset, bytes), "Download verification failed");
    const Mod package(bytes);
    const auto &m = package.data;
    require(!m.contains("configure"), "External configuration tools are unsupported");
    require(!asset.contains("id") ||
                (asset["id"] == m["id"] && asset["version"] == m["version"] &&
                 (!asset.contains("apiVersion") || asset["apiVersion"] == m["apiVersion"])),
            "Package does not match the catalog");
    auto result = asset;
    result["language"] = package.code;
    for (auto key : {"id", "name", "version", "description", "translations", "apiVersion"})
        if (m.contains(key))
            result[key] = m[key];
    return result;
}

bool verifyDownload(const QJsonObject &asset, const QByteArray &bytes) {
    if (asset.contains("gitBlob")) {
        if (bytes.isEmpty() || bytes.size() != asset["size"].toInteger())
            return false;
        QCryptographicHash hash(QCryptographicHash::Sha1);
        hash.addData("blob " + QByteArray::number(bytes.size()) + '\0');
        hash.addData(bytes);
        return hash.result().toHex() == asset["gitBlob"].toString().toLatin1();
    }
    const auto digest = asset["digest"].toString();
    return !bytes.isEmpty() && bytes.size() == asset["size"].toInteger() &&
           (digest.isEmpty() || digest == "sha256:" + QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QJsonObject inspect(const QString &path) {
    return Mod(path).data;
}

QString officialVersion() {
    QFile f(":/classic/manifest.json");
    require(f.open(QIODevice::ReadOnly), "missing Classic Rounds manifest");
    return QJsonDocument::fromJson(f.readAll()).object()["version"].toString();
}

// Never reinstall a removed library, downgrade a newer one or reset user settings.
static bool updateLibrary(const QString &base, bool required) {
    const auto folder = base + "/" + expansion;
    QFile info(folder + "/info");
    if (info.open(QIODevice::ReadOnly)) {
        info.readLine();
        const auto installed = info.readLine().trimmed().toStdString();
        const auto bundled = officialVersion().toStdString();
        if (buzz_mods::versionAtLeast(installed, bundled) &&
            (!buzz_mods::versionAtLeast(bundled, installed) ||
             (QFileInfo(folder + "/rounds.lua").size() > 0 && QFileInfo(folder + "/scene.txt").size() > 0)))
            return false;
        info.close();
    } else if (!required) {
        return false;
    }
    QTemporaryDir tmp;
    require(tmp.isValid(), "temporary directory");
    const auto path = tmp.filePath("ClassicRounds.buzzmod");
    exportClassic(path);
    installOne(base, path);
    return true;
}

bool updateOfficial(const QString &runtime) {
    const auto base = dir(runtime);
    QLockFile lock(runtime + "/.question-studio-install.lock");
    require(lock.tryLock(0), "installation busy");
    return updateLibrary(base, false);
}

void ensureClassicLocked(const QString &runtime) {
    const auto base = dir(runtime);
    const auto folder = base + "/" + expansion;
    require(!QFileInfo::exists(folder + "/disabled"), "Enable Classic Rounds in Mods first");
    updateLibrary(base, true);
}

QString installGlobeAudio(const QString &runtime, const QString &disc) {
    DiscImage image(disc);
    require(image.contains("SLOTSOUN.PAK"), "Buzz! Mega Quiz – SLOTSOUN.PAK");
    auto music = openPs2Archive(disc, "SLOTSOUN.PAK");
    QByteArray bank("BGT1");
    auto add = [&](Archive &archive, const QString &entry, QByteArray name) {
        QFile wav(ps2RoundAudio(archive, entry));
        require(wav.open(QIODevice::ReadOnly) && wav.size() > 44 && wav.size() <= 4*1024*1024, entry);
        const auto data = wav.readAll();
        require(data.size() == wav.size() && name.size() < 32, entry);
        bank.append(name.leftJustified(32, '\0'));
        const auto size = qToLittleEndian<quint32>(data.size());
        bank.append(reinterpret_cast<const char *>(&size), sizeof(size));
        bank.append(data);
        require(bank.size() <= 64*1024*1024, "travel bank too large");
    };
    const auto countries = QStringLiteral(
        "AR Argentina AU Australia AT Austria BE Belgium BR Brazil CA Canada CL Chile CN China "
        "CR Costa-Rica HR Croatia CU Cuba CY Cyprus CZ Czech-Republic DK Denmark EG Egypt FI Finland "
        "FR France DE Germany GR Greece IS Iceland IN India IR Iran IQ Iraq IE Ireland IT Italy JM Jamaica "
        "JP Japan MY Malaysia MX Mexico NL Netherlands NZ New-Zealand NG Nigeria NO Norway PK Pakistan "
        "PL Poland PT Portugal RO Romania RU Russia SA Saudi-Arabia SG Singapore ZA South-Africa ES Spain "
        "SE Sweden CH Switzerland TH Thailand TR Turkey GB UK US USA VN Vietnam ZW Zimbabwe").split(' ');
    int anthems = 0, lines = 0;
    for (int i=0; i+1<countries.size(); i+=2) {
        const auto entry = "Sound/BQ2-Anthem-" + countries[i+1] + ".vgp";
        if (!music->entries.contains(entry)) continue;
        add(*music, entry, countries[i].toLatin1());
        ++anthems;
    }
    require(anthems > 0, "Buzz! Mega Quiz – BQ2-Anthem");
    QStringList languages;
    const QRegularExpression take("^Sound/902(35860[0-7]|358700|358800|388800|388900|388400)_([0-9]{3})[.]vgp$");
    for (const auto &path : image.files().keys()) {
        if (!path.endsWith("SPEAK.PAK")) continue;
        const auto lang = legacyLanguageCode(path.section('/',0,0));
        if (lang.isEmpty() || languages.contains(lang)) continue;
        auto speech = openPs2Archive(disc, path);
        int before = lines;
        for (const auto &entry : speech->entries.keys()) {
            const auto match = take.match(entry);
            if (!match.hasMatch()) continue;
            add(*speech, entry, (lang + "/" + match.captured(1) + "/" + match.captured(2)).toLatin1());
            ++lines;
        }
        if (lines > before) languages << lang;
    }
    QTemporaryDir tmp;
    require(tmp.isValid(), "temporary directory");
    const auto path = tmp.filePath("globetrotter.buzzmod");
    ArchiveWriter writer(path);
    writer.add("travel.bin", bank);
    const auto summary = QString("Globetrotter • %1 audio • %2 VO (%3)").arg(anthems).arg(lines).arg(languages.join(", "));
    writer.add("manifest.json", json({{"apiVersion",1},{"id",globeId},{"version","1.0.0"},
                                     {"language","all"},{"name",summary}}));
    writer.commit();
    install(runtime, path);
    return summary;
}

// Publish one immutable generation. Only a successful import changes the pointer.
static void importResources(const QString &runtime, const QString &base, const QString &file, bool allowConversion = true) {
    Archive pack(file);
    require(pack.entries.value("resources.json").size<=128*1024,"oversized resource manifest");
    const auto meta = QJsonDocument::fromJson(pack.read("resources.json")).object();
    const auto inventory = meta["files"].toObject();
    const auto id = validId(meta["owner"].toString());
    Mod mod(modFile(base, id, "all"));
    const auto resolved = QByteArray::fromStdString(buzz_mods::resolveContract(
        QDir(runtime).filesystemAbsolutePath(), mod.contract.toStdString()));
    const auto source = meta["contract"].toString().toUtf8();
    const bool convert = source != resolved;
    require(!resolved.isEmpty() && (!convert ||
            (allowConversion && mod.data["apiVersion"].toInt() == 6 &&
             mod.data["studio"].toObject()["retarget"].toBool() &&
             buzz_mods::compatibleSource(mod.contract.toStdString(), source.toStdString()))),
            "incompatible resources");
    const auto root = catalog(base, id);
    const auto gen = QUuid::createUuid().toString(QUuid::Id128);
    const auto dest = root + "/gen-" + gen;
    const bool firstInstall = !QFileInfo::exists(root + "/current");
    require(QDir().mkdir(dest), dest);
    try {
        auto files = pack.entries.keys();
        files.removeOne("resources.json");
        require(!files.isEmpty() && files.size() == inventory.size() && files.size() <= 128, "empty or oversized resource pack");
        auto info = resolved + "\n" + gen.toLatin1() + "\n" + QByteArray::number(files.size()) + "\n";
        quint64 total = 0;
        for (auto key : files) {
            auto name = key.mid(7);
            require(key.startsWith("assets/") && buzz_mods::matchesTarget(
                mod.contract.toStdString(), source.toStdString(), name.toStdString()), key);
            auto data = pack.read(key);
            require(inventory.value(name).toString().toLatin1()==QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex(),
                    "resource digest mismatch: "+name);
            require((total += data.size()) <= 1024ull*1024*1024, "resource limit");
            Archive archive(data);
            require(!archive.entries.isEmpty(), name);
            quint64 expanded = 0;
            for (const auto &member : archive.entries.keys()) {
                require(!member.isEmpty() && !member.startsWith('/') && !member.contains("..") &&
                        !member.contains(':') && !member.contains('\\') && !member.contains(QChar(0)) &&
                        (expanded += archive.entries[member].size) <= 1024ull*1024*1024, member);
                archive.read(member);
            }
            save(dest + "/" + name, data);
            info += name.toLatin1() + " " + QByteArray::number(data.size()) + " " +
                    QByteArray::number(pack.entries[key].crc) + "\n";
        }
        for (auto v : QString::fromLatin1(source).split(' ').mid(3))
            require(files.contains("assets/" + v), "missing " + v);
        if (convert) {
            // Only execute the installed provider. Its previous input is the
            // verified staging area, never the active generation or external code.
            QTemporaryDir tmp;
            require(tmp.isValid(), "no conversion workspace");
            const auto out = tmp.filePath("local.buzzresources");
            runStudioTool(runtime, *mod.zip, mod.data, mod.contract, {}, out, dest);
            require(QDir(dest).removeRecursively(), "cannot clean conversion workspace");
            return importResources(runtime, base, out, false);
        }
        auto current=root + "/current";
        buzz_mods::ResourceSet old;
        old.verify(QDir(root).filesystemAbsolutePath(),mod.contract.toStdString());
        if (old.issue.empty()) copy(current,root+"/previous");
        save(current,info);
        // Keep explicit on/off choices across subsequent imports. A failed
        // first verification must leave a retry eligible for auto-activation.
        if (firstInstall) {
            try {
                enable(runtime, id, true);
            } catch (...) {
                require(QFile::remove(current), current);
                throw;
            }
        }
    } catch (...) {
        QDir(dest).removeRecursively();
        throw;
    }
}

void install(const QString &runtime, const QString &file) {
    const auto base = dir(runtime);
    QLockFile lock(runtime + "/.question-studio-install.lock");
    require(lock.tryLock(0), "installation busy");
    if (file.endsWith(".buzzresources", Qt::CaseInsensitive)) return importResources(runtime, base, file);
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
        for (const auto &name : resources) QFile::remove(folder + "/" + name);
        if (id == expansion) QFile::remove(folder + "/globe.txt");
        if (id == globeId) QFile::remove(folder + "/travel.bin");
    } catch (...) {
        for (auto file : moved)
            if (!QFile::rename(tmp.filePath(file), base + "/" + file))
                tmp.setAutoRemove(false);
        throw;
    }
}
void rollbackResources(const QString &runtime, const QString &id) {
    auto base=dir(runtime);
    QLockFile lock(runtime + "/.question-studio-install.lock");
    require(lock.tryLock(0),"installation busy");
    const auto root=catalog(base,id);
    Mod mod(modFile(base,id,"all"));
    require(!mod.contract.isEmpty(),"no resource provider");
    buzz_mods::ResourceSet set;
    set.verify(QDir(root).filesystemAbsolutePath(),mod.contract.toStdString(),"previous");
    require(set.issue.empty(),QString::fromStdString(set.issue));
    copy(root+"/previous",root+"/current");
}

void enable(const QString &runtime, const QString &id, bool enabled) {
    const auto base = dir(runtime);
    const auto path = catalog(base, id);
    require(QFileInfo::exists(path + "/info"), "not installed " + id);
    if (enabled) {
        const auto src = modFile(base, id, "all");
        if (QFileInfo::exists(src)) {
            Mod m(src);
            require(m.data["type"]!="studio","Studio tool has no game component");
            if (!m.contract.isEmpty()) {
                buzz_mods::ResourceSet set;
                set.verify(QDir(path).filesystemAbsolutePath(), m.contract.toStdString());
                require(set.issue.empty(), QString::fromStdString(set.issue));
            }
        }
    }
    if (!enabled)
        save(path + "/disabled", "1");
    else if (QFileInfo::exists(path + "/disabled"))
        require(QFile::remove(path + "/disabled"), id);
}
QStringList rounds(const QString &runtime, const QStringList &ids, const QString &code) {
    QStringList result;
    if (!ids.isEmpty())
        for (const auto &mod : resolve(dir(runtime), ids, code))
            for (const auto &type : mod.types)
                if (!scripts.contains(type))
                    result << type;
    return result;
}
void deploy(const QString &runtime, const QString &source, const QString &destination, bool bundled) {
    const auto base = dir(runtime);
    Archive a(source);
    auto cfg = object(a, spec);
    const auto code = variant(cfg["language"].toString());
    for (auto id : strings(cfg["requires"]) + strings(cfg["optional"])) {
        const auto file = locate(QFileInfo(source).dir().absoluteFilePath("../mods"), id, code);
        if (!bundled || !QFileInfo::exists(file))
            continue;
        Mod incoming(file);
        require(incoming.id == id && (incoming.code == code || incoming.code == "all"),
                "incorrect bundled mod " + id);
        const auto installed = locate(base, id, code);
        if (!QFileInfo::exists(installed)) {
            installOne(base, file);
            continue;
        }
        // Never replace an installed implementation just because another
        // question set ships with it. Add missing built-in round types only.
        if (id != tv && id != classic)
            continue;
        Mod current(installed);
        QStringList added = incoming.types;
        for (const auto &type : current.types)
            added.removeAll(type);
        if (added.isEmpty())
            continue;
        QTemporaryDir tmp(base + "/.merge-XXXXXX");
        require(tmp.isValid(), base);
        const auto merged = tmp.filePath("merged.buzzmod");
        ArchiveWriter w(merged);
        current.data["rounds"] = QJsonArray::fromStringList(current.types + added);
        w.add("manifest.json", json(current.data));
        for (const auto &key : current.zip->entries.keys())
            if (key != "manifest.json")
                w.add(key, current.zip->read(key));
        for (const auto &key : incoming.zip->entries.keys())
            if ((key.startsWith("common/") ||
                 (key.startsWith("rounds/") && added.contains(key.section('/', 1, 1)))) &&
                !current.zip->entries.contains(key))
                w.add(key, incoming.zip->read(key));
        w.commit();
        installOne(base, merged);
    }
    compose(base, source, destination);
    remember(base, source, destination);
}
} // namespace studio::mods
