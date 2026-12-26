#pragma once
#include "common.h"
#include <QJsonObject>
#include <QMap>

namespace prepare {
QString bindDiscFrontend(QString source, const QMap<QString, QString> &lua,
                         quint32 reference, quint32 stringAddress, quint32 opd, quint32 code);
QJsonObject generateGameSources(const QByteArray &executable, const QString &title,
                                const QString &firmware, const QString &portSources,
                                const QString &directory, const Log &log = {}, const Cancel &cancel = {});
} // namespace prepare
