#pragma once

#include "session.h"
#include <QVersionNumber>

namespace prepare {
QVersionNumber releaseVersion(const QString &tag);
bool hasNativeBuildTools(const QString &prefix);
QStringList windowsBuildToolsCheckArguments(const QString &project, bool offerInstall);
#ifdef Q_OS_WIN
void checkWindowsBuildTools(const QString &project, bool offerInstall, const Log &log = {}, const Cancel &cancel = {});
#endif
QJsonObject buildGame(const Inputs &inputs, const QString &project, const QString &prefix,
                      const QString &worker, const QString &session, bool resume,
                      const Log &log = {}, const Cancel &cancel = {}, const QString &expectedGame = {});
// Android: imports the inputs into ROOT/session, then publishes ROOT/workspace
// (generated sources + ARM64 adapters) and ROOT/runtime (game data).
QJsonObject prepareAndroidGame(const Inputs &inputs, const QString &portSources, const QString &root,
                               const Log &log = {}, const Cancel &cancel = {});
bool rebuildGame(const QString &project, const QString &prefix, const QString &worker, int jobs,
                 const Inputs &selection = {}, const Log &log = {}, const Cancel &cancel = {});
} // namespace prepare
