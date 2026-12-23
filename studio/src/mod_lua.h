#pragma once
#include "pack_codec.h"
#include <QRegularExpression>
#include <QSet>

namespace studio::mods {
// API 4 has one source of truth. Index the source while assembling the installed
// chunk, without running third-party Lua or looking outside the mod archive.
struct LuaBundle {
    QByteArray source;
    QStringList events, hooks;

    void build(pack::Archive &archive, const QString &entry, const QString &type) {
        append(archive, entry, 0);
        const bool front = type == "frontend";
        const QStringList allowed = front
            ? QStringList{"frontend.boot", "frontend.locale", "frontend.buzzers",
                          "frontend.menu", "frontend.home", "frontend.settings", "frontend.save"}
            : QStringList{"eliminator.no_answers", "pie.scoring", "round.support"};
        for (const auto &name : events)
            if (type == "roundLibrary" || !allowed.contains(name))
                error("invalid " + type + " event " + name);
        if (!hooks.isEmpty() && type != "gameplay") error("hooks require gameplay");
        if (type != "roundLibrary" && events.isEmpty() && hooks.isEmpty())
            error("missing Buzz.on or Buzz.hook registration");
    }

private:
    QSet<QString> seen;
    qsizetype total = 0;
    [[noreturn]] static void error(const QString &message) {
        pack::fail("BuzzMod Lua: " + message);
    }

    // Only tokenize the small declaration grammar. Skip Lua 5.1 comments and
    // strings (including [=[...]=]) so example code never registers a hook.
    static QByteArray token(const QByteArray &s, qsizetype &i) {
        auto at = [&](qsizetype pos) { return pos < s.size() ? s[pos] : '\0'; };
        while (i < s.size()) {
            const auto start = i;
            const char c = s[i++];
            if (c == ' ' || (c >= '\t' && c <= '\r')) continue;
            const bool comment = c == '-' && at(i) == '-';
            if (comment) ++i;
            const auto bracket = comment ? i : start;
            if (at(bracket) == '[') {
                auto p = bracket + 1;
                while (at(p) == '=') ++p;
                if (at(p) == '[') {
                    const auto end = QByteArray("]") + QByteArray(p-bracket-1, '=') + ']';
                    const auto close = s.indexOf(end, p+1);
                    if (close < 0) error("unterminated long string or comment");
                    i = close + end.size();
                    if (comment) continue;
                    return "[[...]]";
                }
            }
            if (comment) {
                while (i < s.size() && s[i] != '\n' && s[i] != '\r') ++i;
                continue;
            }
            if (c == '\'' || c == '"') {
                while (i < s.size()) {
                    if (s[i] == '\\') { i += 2; continue; }
                    if (s[i++] == c) return s.mid(start, i-start);
                }
                error("unterminated string");
            }
            auto word = [](char v) { return (v >= 'a' && v <= 'z') || (v >= 'A' && v <= 'Z')
                                      || (v >= '0' && v <= '9') || v == '_'; };
            if (word(c)) while (word(at(i))) ++i;
            return s.mid(start, i-start);
        }
        return {};
    }

    void append(pack::Archive &archive, const QString &path, int depth) {
        static const QRegularExpression file(R"(\A(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\.lua\z)");
        if (depth > 32 || seen.size() >= 128 || seen.contains(path) || !file.match(path).hasMatch()
            || !archive.entries.contains(path) || !archive.entries.value(path).size)
            error("missing, invalid or repeated file " + path);
        seen.insert(path);
        total += archive.entries.value(path).size;
        if (total > 256 * 1024) error("source exceeds 256 KiB");
        const auto s = archive.read(path);
        if (s.contains('\0')) error("binary script " + path);
        qsizetype from = 0, i = 0;
        while (i < s.size()) {
            if (token(s,i) != "Buzz") continue;
            const auto start = i - 4;
            auto p = i;
            if (token(s,p) != ".") continue;
            const auto op = token(s,p);
            if (op != "hook" && op != "on" && op != "include") continue;
            auto expect = [&](const char *v) {
                if (token(s,p) != v) error(path + ": expected " + v + " in Buzz." + op);
            };
            QString kind;
            if (op == "hook") {
                expect(".");
                kind = QString::fromLatin1(token(s,p));
            }
            expect("(");
            auto text = token(s,p);
            if (!text.startsWith('\'') && !text.startsWith('"'))
                error(path + ": expected a literal name in Buzz." + op);
            auto name = QString::fromLatin1(text.mid(1, text.size()-2));
            if (op == "include") {
                expect(")");
                source += s.mid(from, start-from) + '\n';
                append(archive, name, depth+1);
                source += '\n';
                from = p;
            } else {
                expect(",");
                if (op == "on") {
                    if (events.size() >= 7 || events.contains(name)) error("duplicate event " + name);
                    events << name;
                } else {
                    if (hooks.size() >= 128) error("too many hooks");
                    hooks << kind + ":" + name;
                }
            }
            i = p;
        }
        source += s.mid(from);
        if (source.size() > 256 * 1024) error("compiled source exceeds 256 KiB");
    }
};
} // namespace studio::mods
