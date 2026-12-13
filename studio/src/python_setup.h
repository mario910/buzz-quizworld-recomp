#pragma once

#include <QDir>
#include <QProcess>
#include <atomic>

namespace studio::pythonSetup {
struct CommandResult {
    bool ok = false;
    QByteArray output;
};
QString environmentPython(const QDir &environment);
CommandResult run(const QString &program, const QStringList &arguments, const QDir &root,
                  const QProcessEnvironment &environment, const std::atomic_bool &cancel, int timeoutMs = -1);
CommandResult downloadUv(const QString &destination, const std::atomic_bool &cancel);
} // namespace studio::pythonSetup
