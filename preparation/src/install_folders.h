#pragma once

#include <QDir>
#include <QFileInfo>
#include "game_catalog.h"

namespace prepare {
inline QString desktopExe(const QString& game) {
    const auto binary = desktopGame(game)["binary"].toString();
    require(!binary.isEmpty(), "Unknown desktop game binary.");
    return binary + ".exe";
}
inline QString installRoot(const QDir& sources) {
    return sources.dirName() == "build-files" && sources.exists("release-sources.json")
        ? QFileInfo(sources.absolutePath()).absolutePath() : sources.absolutePath();
}

inline QString launcherData(const QDir& sources) {
    const auto data = qEnvironmentVariable("RECOMPLAUNCHER_DATA");
    if (QDir::isAbsolutePath(data)) return data;
    const auto standard = QDir(installRoot(sources)).filePath("recompdata");
    return QFileInfo(QDir(standard).filePath("game")).isDir() ? standard : QString();
}

inline QString gameDirectory(const QDir& sources, const QString& executable) {
    const auto install = installRoot(sources);
    const auto legacy = sources.filePath("dist");
    const auto portable = install == sources.absolutePath() ? legacy : QDir(install).filePath("game");
    const auto data = launcherData(sources);
    for (auto item : desktopGames()) {
        const auto game = item.toObject();
        if (game.contains("binary") && game["binary"].toString() + ".exe" == executable)
            return QDir(data.isEmpty() ? install : data).filePath("game-" + game["game"].toString());
    }
    const auto preferred = data.isEmpty() ? portable : QDir(data).filePath("game");
    const QStringList candidates{preferred, portable, legacy};
    for (const auto& candidate : candidates)
        if (QFileInfo(QDir(candidate).filePath(executable)).isFile()) return candidate;
    for (const auto& candidate : candidates) {
        const QFileInfo entry(candidate);
        if (entry.exists() || entry.isSymLink()) return candidate;
    }
    return preferred;
}

inline QString logsDirectory(const QDir& sources) {
    const auto data = launcherData(sources);
    return QDir(data.isEmpty() ? installRoot(sources) : data).filePath("logs");
}
} // namespace prepare
