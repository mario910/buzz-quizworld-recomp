#pragma once
#include "common.h"
#include <QJsonObject>

namespace prepare {
QJsonObject generateGameSources(const QByteArray &executable, const QString &title,
                                const QString &firmware, const QString &portSources,
                                const QString &directory, const Log &log = {}, const Cancel &cancel = {});
} // namespace prepare
