#pragma once
// Text operations for the reviewed optimization adapters. They follow the
// semantics of the original Python generators: str.count counts
// non-overlapping occurrences, replacement templates expand \N, and patterns
// keep their inline flags ((?m), (?s)) so each pin and anchor reads the same.
#include "common.h"
#include <QDir>
#include <QRegularExpression>
#include <QStringList>
#include <functional>
#include <optional>
#include <set>

namespace prepare::opt {
using Match = QRegularExpressionMatch;
using Replace = std::function<QString(const Match &)>;

QString sha256(const QByteArray &bytes);
inline QString sha256(const QString &text) { return sha256(text.toUtf8()); }

const QRegularExpression &rx(const QString &pattern);
std::optional<Match> search(const QString &pattern, const QString &text, qsizetype from = 0);
QList<Match> finditer(const QString &pattern, const QString &text);
// Python re.findall: the whole match without groups, else group 1.
QStringList findall(const QString &pattern, const QString &text);
// Python re.sub/subn. count == 0 replaces every match.
QString sub(const QString &pattern, const Replace &replace, const QString &text, int count = 0, int *made = nullptr);
QString sub(const QString &pattern, const QString &templ, const QString &text, int count = 0, int *made = nullptr);
QString expand(const Match &match, const QString &templ);
std::set<int> registers(const QString &pattern, const QString &text);

int count(const QString &text, const QString &needle);
QString replace(QString text, const QString &before, const QString &after, int count = -1);
qsizetype index(const QString &text, const QString &needle, qsizetype from = 0);
QString includes(const QString &source);
QString strip(const QString &text, const QString &chars);
QString lstrip(const QString &text, const QString &chars);
QString hex(quint32 value, int width = 0);

// Lifted SPU text with the reference lifter's banner, so pins recorded on the
// reference lift apply to the identical native lift. Output keeps BuzzPrepare's.
QString readLift(const QString &path);
QByteArray liftBytes(const QString &path);
QString readText(const QString &path);
void writeText(const QString &path, const QString &text);
void copyFile(const QString &from, const QString &to);
} // namespace prepare::opt
