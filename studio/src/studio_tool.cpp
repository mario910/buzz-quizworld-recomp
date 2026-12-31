#include "../../port/mod_resources.h"
#include "mods.h"
#include "pack_codec.h"
#include "ps3_source.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUuid>
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <map>
#include <cstdio>
#include <zlib.h>

namespace studio::mods {
QByteArray runWasm(QByteArray, const QByteArray &);
namespace {
using namespace pack;
using Hash = QCryptographicHash;
struct Worker {
    QString root;
    Archive &package;
    QJsonObject inputs;
    Document document;
    QByteArray text;
    buzz_mods::ResourceSet previous;
    bool hasPrevious = false, retarget = false;
    QTemporaryDir tmp;
    QElapsedTimer clock;
    std::map<QString, std::unique_ptr<Archive>> opened;
    std::map<QString, std::unique_ptr<ArchiveWriter>> writers;
    qsizetype bytes = 0;
    quint64 output = 0, reads = 0;
    unsigned ticks = 0;
    bool building = false, api6 = false;
    unsigned calls = 0, progressEvents = 0;
    Worker(QString r, Archive &p) : root(r), package(p) { clock.start(); }
    static void *allocate(void *ptr, void *old, size_t prev, size_t next) {
        auto &w = *static_cast<Worker *>(ptr);
        if (!old)
            prev = 0;
        if (!next) {
            free(old);
            w.bytes -= prev;
            return nullptr;
        }
        if (next > 512ull * 1024 * 1024 || w.bytes - prev + next > 512ull * 1024 * 1024)
            return nullptr;
        auto p = realloc(old, next);
        if (p)
            w.bytes += qsizetype(next) - qsizetype(prev);
        return p;
    }
    static Worker &self(lua_State *L) {
        void *ptr = nullptr;
        lua_getallocf(L, &ptr);
        return *static_cast<Worker *>(ptr);
    }
    static void limit(lua_State *L, lua_Debug *) {
        auto &w = self(L);
        if (++w.ticks > (w.building ? 50000u : 500u) || w.clock.elapsed() > (w.building ? 120000 : 3000))
            luaL_error(L, "Studio script exceeded its budget");
    }
    static QByteArray arg(lua_State *L, int n) {
        size_t len;
        const char *s = luaL_checklstring(L, n, &len);
        return QByteArray::fromRawData(s, qsizetype(len));
    }
    static int push(lua_State *L, const QByteArray &v) {
        lua_pushlstring(L, v.constData(), size_t(v.size()));
        return 1;
    }
    static void json(lua_State *L, QJsonValue value, int depth = 0) {
        if (depth > 32 || !lua_checkstack(L, 5))
            luaL_error(L, "JSON nesting");
        if (value.isObject()) {
            lua_newtable(L);
            auto obj = value.toObject();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                json(L, it.value(), depth + 1);
                lua_setfield(L, -2, it.key().toUtf8());
            }
        } else if (value.isArray()) {
            auto a = value.toArray();
            lua_createtable(L, int(a.size()), 0);
            int i = 0;
            for (auto v : a) {
                json(L, v, depth + 1);
                lua_rawseti(L, -2, ++i);
            }
        } else if (value.isString())
            push(L, value.toString().toUtf8());
        else if (value.isBool())
            lua_pushboolean(L, value.toBool());
        else if (value.isDouble())
            lua_pushnumber(L, value.toDouble());
        else
            lua_pushnil(L);
    }
    Archive &archive(QString id, QString name) {
        if (!building || (id != "game" && id != "previous" && !inputs.contains(id)) || opened.size() > 96)
            fail("Invalid archive handle");
        auto &a = opened[id + ":" + name];
        if (!a) {
            if (id == "previous") {
                if (!previous.issue.empty() || !previous.files.count(name.toStdString()))
                    fail("Previous resources unavailable or incompatible. Choose Replace to rebuild.");
                a = std::make_unique<Archive>(
                    QDir(QString::fromStdU16String(previous.dir.u16string())).filePath(name));
            } else if (id == "game") {
                if (!buzz_mods::archiveName(name.toStdString()))
                    fail("Invalid game archive");
                auto path = buzz_mods::updateArchive(name.toStdString())
                                ? "dev_hdd0/game/" + name.left(9) + "/USRDIR/Patched/" + name.mid(10) + ".dec"
                                : "disc/PS3_GAME/USRDIR/GAME/" + name;
                a = std::make_unique<Archive>(QDir(root).filePath(path));
            } else if (name.endsWith(".PAK")) {
                a = ps3::openDiscArchive(inputs[id].toString(), name.chopped(4));
            }
        }
        if (!a)
            fail("Missing archive: " + name);
        return *a;
    }
    static int call(lua_State *L) {
        auto &w = self(L);
        try {
            auto op = lua_tointeger(L, lua_upvalueindex(1));
            if (op == 0) {
                auto doc = QJsonDocument::fromJson(arg(L, 1));
                if (doc.isNull())
                    fail("Invalid JSON");
                json(L, doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()));
                return 1;
            }
            if (op == 1)
                return push(L, Hash::hash(arg(L, 1), Hash::Sha1).toHex());
            if (op == 2) {
                auto b = arg(L, 1);
                if (u32(b, 0, true) > 64 * 1024 * 1024)
                    fail("Compressed block too large");
                uLongf len = u32(b, 0, true);
                QByteArray raw(int(len), Qt::Uninitialized);
                if (uncompress(reinterpret_cast<Bytef *>(raw.data()), &len,
                               reinterpret_cast<const Bytef *>(b.constData() + 4),
                               uLong(b.size() - 4)) != Z_OK ||
                    len != u32(b, 0, true))
                    fail("Invalid compressed block");
                return push(L, raw);
            }
            if (op==11 || op==12) {
                if (!w.api6 || !w.building) fail("Compression requires an API 6 build");
                auto data=arg(L,1);
                if (data.size()>65536 || (w.reads+=65536)>4ull*1024*1024*1024)
                    fail("Invalid DEFLATE block");
                QByteArray buf(66000,Qt::Uninitialized);
                z_stream z{};
                z.next_in=reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
                z.avail_in=uInt(data.size());
                z.next_out=reinterpret_cast<Bytef*>(buf.data());
                z.avail_out=uInt(buf.size());
                bool compress=op==12;
                if ((compress ? deflateInit2(&z,5,Z_DEFLATED,-15,8,Z_DEFAULT_STRATEGY)
                              : inflateInit2(&z,-15))!=Z_OK) fail("Cannot initialize DEFLATE");
                int rc=compress ? deflate(&z,Z_FINISH) : inflate(&z,Z_FINISH);
                if (compress) deflateEnd(&z); else inflateEnd(&z);
                if (rc!=Z_STREAM_END || z.avail_in || (!compress && z.total_out>65536))
                    fail("Invalid DEFLATE data");
                buf.resize(z.total_out);
                return push(L,buf);
            }
            auto id = QString::fromUtf8(arg(L, 1));
            if (op == 3) {
                if (!id.startsWith("studio/") || !id.endsWith(".lua") || id.contains("..") ||
                    w.package.entries.value(id).size > 256 * 1024)
                    fail("Invalid include");
                auto b = w.package.read(id);
                if (luaL_loadbufferx(L, b.constData(), b.size(), id.toUtf8(), "t"))
                    return lua_error(L);
                lua_call(L, 0, 1);
                return 1;
            }
            if (!w.building)
                fail("No input access during registration");
            if (op == 13) {
                auto items = w.result["items"].toArray();
                if (w.run || items.size() >= 128 ||
                    !QRegularExpression("^[A-Za-z0-9_-]{1,48}$").match(id).hasMatch())
                    fail("Invalid preview item");
                for (auto entry : items)
                    if (entry.toObject()["id"] == id)
                        fail("Duplicate preview item");
                QJsonObject item{{"id", id},
                                 {"available", bool(lua_toboolean(L, 2))},
                                 {"installed", bool(lua_toboolean(L, 3))}};
                if (lua_isstring(L, 4)) {
                    auto pixels = arg(L, 4);
                    if (pixels.size() != 64 * 64 * 4)
                        fail("Expected 64x64 RGBA");
                    item["rgba"] = QString::fromLatin1(pixels.toBase64());
                }
                if (lua_isstring(L, 5))
                    item["source"] = QString::fromUtf8(arg(L, 5)).left(64);
                items.append(item);
                w.result["items"] = items;
                return 0;
            }
            if (op == 14) {
                auto done = lua_tointeger(L, 2), total = lua_tointeger(L, 3);
                if (!w.run || ++w.progressEvents > 4096 || total < 1 || total > 100000 || done < 0 ||
                    done > total)
                    fail("Invalid progress");
                auto line =
                    QJsonDocument(QJsonObject{{"label", id.left(96)}, {"percent", int(done * 100 / total)}})
                        .toJson(QJsonDocument::Compact);
                std::fprintf(stderr, "BUZZ_PROGRESS %s\n", line.constData());
                std::fflush(stderr);
                return 0;
            }
            if (op == 10) {
                if (!w.api6 || ++w.calls > 512 || w.clock.elapsed()>120000 ||
                    !QRegularExpression(R"(^studio/(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+[.]wasm\z)").match(id).hasMatch() ||
                    !w.package.entries.contains(id) || w.package.entries.value(id).size > 4*1024*1024)
                    fail("Invalid or over-budget WASM tool");
                return push(L,runWasm(w.package.read(id),arg(L,2)));
            }
            if (op == 4) {
                QFile f(w.inputs[id].toString());
                if (!f.open(QIODevice::ReadOnly) || f.size() > 512 * 1024 * 1024)
                    fail("Missing or oversized input: " + id);
                auto data = f.readAll();
                if ((w.reads += data.size()) > 4ull * 1024 * 1024 * 1024)
                    fail("Read limit");
                if (lua_gettop(L) > 1 && Hash::hash(data, Hash::Sha256).toHex() != arg(L, 2))
                    fail("Wrong file version: " + id);
                return push(L, data);
            }
            if (op == 8) {
                if (w.document.questions.size() >= 10000 || id.size() > 1024)
                    fail("Question limit");
                Question q;
                q.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                q.text = id;
                luaL_checktype(L, 2, LUA_TTABLE);
                for (int i = 1; i <= 4; ++i) {
                    lua_rawgeti(L, 2, i);
                    q.answers << QString::fromUtf8(arg(L, -1)).left(500);
                    lua_pop(L, 1);
                }
                q.correct = int(luaL_checkinteger(L, 3)) - 1;
                if (q.correct < 0 || q.correct > 3)
                    fail("Answer index must be 1..4");
                q.language = QString::fromUtf8(luaL_optstring(L, 4, "pl")).left(10);
                if (!w.document.questions.isEmpty() && q.language != w.document.language)
                    fail("Mixed languages");
                w.document.language = q.language;
                q.topic = QString::fromUtf8(luaL_optstring(L, 5, "")).left(256);
                if (!lua_isnoneornil(L, 6)) {
                    luaL_checktype(L, 6, LUA_TTABLE);
                    auto field = [&](const char *key) {
                        lua_getfield(L,6,key);
                        auto value = QString::fromUtf8(luaL_optstring(L,-1,""));
                        lua_pop(L,1);
                        return value;
                    };
                    auto type = field("type");
                    if (!QRegularExpression("^[A-Za-z][A-Za-z0-9._-]{0,59}$").match(type).hasMatch())
                        fail("Invalid question type");
                    auto fields = QJsonDocument::fromJson(field("fields").toUtf8());
                    if (!fields.isObject() || fields.toJson().size()>65536)
                        fail("Invalid question fields");
                    q.extra["mod_question"]=QJsonObject{{"type",type},{"fields",fields.object()}};
                    const auto mask = field("mask").toInt();
                    if (mask) {
                        if (mask<1 || mask>=15 || !(mask & (1<<q.correct)))
                            fail("Invalid answer mask");
                        if (mask & (mask-1)) {
                            q.correctMask=mask;
                            q.extra["round_type"]="AllThatApply";
                        }
                    }
                }
                w.document.questions.append(q);
                return 0;
            }
            if (op == 9) {
                auto data = arg(L, 1);
                if (data.size() + w.text.size() > 16 * 1024 * 1024)
                    fail("Text output too large");
                w.text += data;
                return 0;
            }
            // An absent provider is a first import. A damaged installed generation
            // must never silently turn an incremental import into a replacement.
            if ((op == 5 || op == 7) && id == "previous" && w.hasPrevious && !w.previous.issue.empty())
                fail(QString::fromStdString(w.previous.issue));
            auto name = QString::fromUtf8(arg(L, 2));
            if (op == 7) {
                Archive *a = nullptr;
                try {
                    a = &w.archive(id, name);
                } catch (const std::exception &) {
                    lua_newtable(L);
                    return 1;
                }
                lua_createtable(L, int(a->entries.size()), 0);
                int n = 0;
                for (auto it = a->entries.cbegin(); it != a->entries.cend(); ++it) {
                    push(L, it.key().toUtf8());
                    lua_rawseti(L, -2, ++n);
                }
                return 1;
            }
            if (op == 5) {
                auto key = QString::fromUtf8(arg(L, 3));
                QByteArray b;
                try {
                    auto &a = w.archive(id, name);
                    if (!a.entries.contains(key))
                        return 0;
                    b = a.read(key);
                } catch (const std::exception &) {
                    return 0;
                }
                if ((w.reads += b.size()) > 4ull * 1024 * 1024 * 1024)
                    fail("Read limit");
                return push(L, b);
            }
            if (!w.run) fail("Preview cannot write resources");
            auto b = arg(L, 3);
            if (!buzz_mods::archiveName(id.toStdString()) || name.isEmpty() || name.size() > 500 ||
                name.startsWith('/') || name.contains("..") || name.contains(':') || name.contains('\\') ||
                name.contains(QChar(0)) || b.isEmpty() || (w.output += b.size()) > 1024ull * 1024 * 1024)
                fail("Invalid resource");
            auto &out = w.writers[id];
            if (!out)
                out = std::make_unique<ArchiveWriter>(w.tmp.filePath(id));
            out->add(name, b);
            return 0;
        } catch (const std::exception &e) {
            lua_pushstring(L, e.what());
        }
        return lua_error(L);
    }
    static int start(lua_State *L) {
        auto &w = self(L);
        for (auto lib : {luaL_Reg{"_G", luaopen_base},
                         {"string", luaopen_string},
                         {"table", luaopen_table},
                         {"math", luaopen_math},
                         {"utf8", luaopen_utf8}}) {
            luaL_requiref(L, lib.name, lib.func, 1);
            lua_pop(L, 1);
        }
        for (const auto *k : {"dofile", "loadfile", "load", "print", "warn", "collectgarbage", "pcall",
                              "xpcall", "setmetatable", "getmetatable"}) {
            lua_pushnil(L);
            lua_setglobal(L, k);
        }
        lua_newtable(L);
        int i = 0;
        for (const char *k : {"json", "sha1", "inflate", "include", "file", "read", "write", "members",
                              "question", "print", "wasm", "inflateRaw", "deflateRaw", "item", "progress"}) {
            if (i==10 && !w.api6) break;
            lua_pushinteger(L, i++);
            lua_pushcclosure(L, call, 1);
            lua_setfield(L, -2, k);
        }
        lua_pushboolean(L, w.hasPrevious);
        lua_setfield(L, -2, "hasPrevious");
        if (w.api6) {
            lua_pushboolean(L, w.retarget);
            lua_setfield(L, -2, "retarget");
            const auto game = buzz_mods::gameTarget(QDir(w.root).filesystemAbsolutePath());
            if (game.edition) {
                QJsonArray languages;
                for (const auto &lang : game.edition->languages)
                    languages.append(QString::fromStdString(lang));
                json(L, QJsonObject{{"title", QString::fromLatin1(game.edition->title)},
                                    {"updated", game.updated}, {"languages", languages}});
                lua_setfield(L, -2, "game");
            }
        }
        lua_setglobal(L, "Studio");
        if (luaL_dostring(L, "Studio.tools={register=function(t) return t end}"))
            return lua_error(L);
        lua_sethook(L, limit, LUA_MASKCOUNT, 10000);
        const auto src = arg(L, 1);
        if (luaL_loadbufferx(L, src.constData(), src.size(), "studio", "t"))
            return lua_error(L);
        lua_call(L, 0, 1);
        luaL_checktype(L, -1, LUA_TTABLE);
        lua_getfield(L, -1, "sources");
        luaL_checktype(L, -1, LUA_TTABLE);
        auto count = lua_rawlen(L, -1);
        if (count > 32)
            return luaL_error(L, "Too many sources");
        QJsonArray fields;
        QSet<QString> ids;
        for (size_t n = 1; n <= count; ++n) {
            lua_rawgeti(L, -1, n);
            luaL_checktype(L, -1, LUA_TTABLE);
            QJsonObject item;
            for (auto key : {"id", "label", "kind", "default", "options", "titles", "match", "gallery"}) {
                lua_getfield(L, -1, key);
                if (lua_isstring(L, -1))
                    item[key] = QString::fromUtf8(arg(L, -1)).left(256);
                lua_pop(L, 1);
            }
            auto id = item["id"].toString();
            if (!QRegularExpression("^[a-z][a-z0-9_-]{0,59}$").match(id).hasMatch() || id == "game" ||
                id == "previous" || ids.contains(id))
                return luaL_error(L, "Bad input id");
            const auto kind = item["kind"].toString();
            if (kind == "choice") {
                const auto options = item["options"].toString().split('|');
                if (options.contains(QString()) || (item.contains("default") &&
                    !options.contains(item["default"].toString())))
                    return luaL_error(L, "Invalid choice options");
                if (!item.contains("default")) item["default"] = options.first();
            } else if (kind == "check") {
                if (!item.contains("default")) item["default"] = "0";
                if (item["default"] != "0" && item["default"] != "1")
                    return luaL_error(L, "Invalid checkbox default");
            } else if (kind != "text" && kind != "file" && kind != "disc") {
                return luaL_error(L, "Unknown input kind");
            }
            ids.insert(id);
            fields.append(item);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        w.result["sources"] = fields;
        lua_getfield(L,-1,"preview");
        const bool preview=w.api6 && lua_isfunction(L,-1);
        lua_pop(L,1);
        if (preview) w.result["preview"]=true;
        if ((preview && !w.request.isEmpty()) || w.run) {
            for (auto it = w.request.constBegin(); it != w.request.constEnd(); ++it)
                if (!ids.contains(it.key()) || !it.value().isString())
                    return luaL_error(L, "Unknown input or non-string value");
            w.building = true;
            lua_getfield(L, -1, w.run ? "build" : "preview");
            lua_newtable(L);
            for (auto v : fields) {
                auto f = v.toObject();
                auto id = f["id"].toString();
                const auto kind = f["kind"].toString();
                const bool path = kind == "file" || kind == "disc";
                // File handles must always originate in a user selection.
                if (!w.request.contains(id) && (path || !f.contains("default"))) continue;
                auto input = w.request.value(id).toString(f.value("default").toString());
                if (kind == "choice" && !f["options"].toString().split('|').contains(input))
                    return luaL_error(L, "Invalid choice");
                if (kind == "check" && input != "0" && input != "1")
                    return luaL_error(L, "Invalid checkbox");
                if (!path) {
                    push(L, input.toUtf8());
                } else {
                    if (input.isEmpty()) continue;
                    w.inputs[id] = input;
                    push(L, id.toUtf8());
                }
                lua_setfield(L, -2, id.toUtf8());
            }
            lua_call(L, 1, 1);
            if (lua_isstring(L, -1))
                w.result["report"] = QString::fromUtf8(arg(L, -1)).left(4096);
        }
        return 0;
    }
    bool run = false;
    QJsonObject request, result;
};
} // namespace
QJsonObject runStudioTool(const QString &runtime, Archive &package, const QJsonObject &manifest,
                          QByteArray contract, QJsonObject inputs, QString out, QString sourceDir) {
    const auto spec = contract;
    Worker w(runtime, package);
    w.api6 = manifest["apiVersion"].toInt()==6;
    if (!w.tmp.isValid())
        fail("No temporary storage");
    w.run = !out.isEmpty();
    if ((w.run || !inputs.isEmpty()) && !contract.isEmpty()) {
        QDir root(runtime + "/mods/" + manifest["id"].toString());
        if (!sourceDir.isEmpty()) {
            w.retarget = w.hasPrevious = true;
            const QDir source(sourceDir);
            w.previous.dir = source.filesystemAbsolutePath();
            for (const auto &name : source.entryList(QDir::Files | QDir::NoSymLinks))
                if (buzz_mods::archiveName(name.toStdString()))
                    w.previous.files.insert(name.toStdString());
        } else {
            w.hasPrevious = root.exists("current");
            w.previous.verify(root.filesystemAbsolutePath(), contract.toStdString());
            if (!w.run && !w.previous.issue.empty()) w.hasPrevious=false;
        }
        if (w.run) {
            contract = QByteArray::fromStdString(buzz_mods::resolveContract(
                QDir(runtime).filesystemAbsolutePath(), contract.toStdString()));
            if (contract.isEmpty()) fail("Cannot identify the prepared Quiz World edition");
        }
    }
    w.request = inputs;
    auto src = package.read(manifest["studio"].toObject()["entry"].toString());
    std::unique_ptr<lua_State, decltype(&lua_close)> state(lua_newstate(Worker::allocate, &w), lua_close);
    auto L = state.get();
    if (!L)
        fail("Cannot start Lua");
    lua_pushcfunction(L, Worker::start);
    Worker::push(L, src);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        auto msg = lua_tostring(L, -1);
        fail(msg ? QString::fromUtf8(msg) : QString("Studio Lua error"));
    }
    if (!w.run)
        return w.result;
    if (manifest["type"] == "studio") {
        if (manifest["studio"].toObject()["output"] == "questions") {
            QString error;
            w.document.title = manifest["name"].toString();
            if (w.document.questions.isEmpty())
                fail("No questions");
            if (!saveDocument(w.document, out, &error))
                fail(error);
        } else {
            QSaveFile f(out);
            if (!f.open(QIODevice::WriteOnly) || f.write(w.text) != w.text.size() || !f.commit())
                fail(out);
        }
        return w.result;
    }
    if (w.writers.empty())
        fail("No compatible resources");
    for (const auto &v : QString::fromLatin1(contract).split(' ').mid(3))
        if (!w.writers.count(v))
            fail("Missing resource: " + v);
    ArchiveWriter pack(out);
    auto meta = QJsonObject{{"owner", manifest["id"]},
                            {"contract", QString::fromLatin1(contract)},
                            {"report", w.result["report"]}};
    QJsonObject inventory;
    for (auto &[key, writer] : w.writers) {
        if (!buzz_mods::matchesTarget(spec.toStdString(), contract.toStdString(), key.toStdString()))
            fail("Archive does not match the game edition: " + key);
        writer->commit();
        QFile f(w.tmp.filePath(key));
        if (!f.open(QIODevice::ReadOnly) || f.size() > MaxArchiveEntryBytes)
            fail(key);
        auto data = f.readAll();
        if (data.size() != f.size())
            fail(key);
        inventory[key] = QString::fromLatin1(Hash::hash(data, Hash::Sha256).toHex());
        pack.add("assets/" + key, data);
    }
    meta["files"] = inventory;
    pack.add("resources.json", QJsonDocument(meta).toJson());
    pack.commit();
    if (w.progressEvents) {
        std::fputs("BUZZ_PROGRESS {\"label\":\".buzzresources\",\"percent\":100}\n",stderr);
        std::fflush(stderr);
    }
    return w.result;
}
} // namespace studio::mods
