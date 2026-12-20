#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

namespace studio::mods {
// A project exports its source EDAT and reusable archives side by side.
// Only the deployed game cache has to satisfy the original EBOOT layout.
QString split(const QString &source, const QString &out, const QString &content,
              const QStringList &extra = {}, bool narrated = false);
QJsonArray list(const QString &runtime);
QString installGlobeAudio(const QString &runtime, const QString &disc);
void install(const QString &runtime, const QString &file);
void uninstall(const QString &runtime, const QString &id);
void enable(const QString &runtime, const QString &id, bool enabled);
QStringList rounds(const QString &runtime, const QStringList &ids, const QString &code);
void deploy(const QString &runtime, const QString &source, const QString &destination, bool bundled);
} // namespace studio::mods
