#pragma once
#include "common.h"
#include <QJsonObject>
#include <QJsonArray>

namespace prepare {
bool matchesQuizTv(const QString &title, const QByteArray &digest);
QString executableFamily(const QString &game, const QString &title, const QString &digest);
QByteArray catalogCommand(const QStringList &args);
void quizTvCodegen(const QStringList &args);
QJsonObject generateQuizTv(const QString &elf, const QString &out, const QString &port = {},
                           const QString &firmware = {}, const Cancel &cancel = {});
}
