#pragma once
#include "common.h"
#include <QJsonObject>
#include <QJsonArray>

namespace prepare {
QString gameForTitle(const QString &title);
QString discFamily(const QString &title, const QString &digest);
QJsonArray desktopGames();
QJsonObject desktopGame(const QString &id);
bool usesDesktopAdapter(const QString &id);
QStringList updateLanguages(const QString &title);
QJsonObject desktopProfile(const QString &title, const QByteArray &digest);
QJsonObject verifyGeneration(const QString &dir, const QString &family, const QString &project);
bool matchesDesktopProfile(const QString &title, const QByteArray &digest);
QString executableFamily(const QString &game, const QString &title, const QString &digest);
QByteArray catalogCommand(const QStringList &args);
void quizTvCodegen(const QStringList &args);
QJsonObject generateDesktopSources(const QString &elf, const QString &out, const QString &port = {},
                           const QString &firmware = {}, const Cancel &cancel = {}, const QString &title = {});
}
