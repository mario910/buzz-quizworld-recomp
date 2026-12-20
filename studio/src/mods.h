#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

namespace studio::mods {
QJsonArray list(const QString &runtime);
void install(const QString &runtime, const QString &file);
void uninstall(const QString &runtime, const QString &id);
void enable(const QString &runtime, const QString &id, bool enabled);
} // namespace studio::mods
