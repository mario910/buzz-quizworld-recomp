#pragma once

#include "session.h"

namespace prepare {
bool hasNativeBuildTools(const QString &prefix);
#ifdef Q_OS_WIN
void checkWindowsBuildTools(const QString &project, const Log &log = {}, const Cancel &cancel = {});
#endif
QJsonObject buildGame(const Inputs &inputs, const QString &project, const QString &prefix,
                      const QString &worker, const QString &session, bool resume,
                      const Log &log = {}, const Cancel &cancel = {});
bool rebuildGame(const QString &project, const QString &prefix, const QString &worker, int jobs,
                 const Inputs &selection = {}, const Log &log = {}, const Cancel &cancel = {});
} // namespace prepare
