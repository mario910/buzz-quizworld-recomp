#pragma once
#include "document.h"
#include "pack_media.h"
#include <QVariantMap>

namespace studio {
struct BuildRequest {
    Document document;
    QString templatePath, outputDirectory, ffmpeg, runtimeRoot, titleId = "BCES00647";
    // The user's own Buzz! Quiz TV copy (disc image, extracted disc folder or its
    // GAME/GLOBALSCRIPTS.PAK). Used only for optional original media.
    QString quizTvSource, introVoice, classicSource;
    QVariantMap hostLines;
    bool narrateMissing = false;
    bool includeQuizTvRoundMedia = false, includeClassicMedia = false;
    int number = 103, categoryBase = 700;
    bool splitMods = false;
    QStringList modIds;
    bool install = false;
    bool skipInvalid = false;
};
struct BuildResult {
    QString error, path, installedPath, backupPath, language, sha256;
    int number = 0, questions = 0, skipped = 0, rounds = 0, categories = 0, pictures = 0, movies = 0;
    bool cancelled = false;
    int quizTvRoundMediaFiles = 0;
    QVariantList excluded;
    bool ok() const { return error.isEmpty(); }
    QVariantMap map() const;
};
struct BuildQuestionIssue {
    QString id, text, reason;
};
struct BuildReadiness {
    int ready = 0, missingLanguage = 0;
    QVector<BuildQuestionIssue> issues;
};
QString preflightBuildProblem(const Question &question);
BuildReadiness checkBuildReadiness(const Document &document);
BuildResult buildPack(const BuildRequest &request, const pack::Progress &progress = {},
                      std::atomic_bool *cancel = nullptr);
BuildResult installPack(const QString &source, const QString &runtimeRoot, const QString &titleId,
                        const pack::Progress &progress = {}, std::atomic_bool *cancel = nullptr, bool bundledMods = false);
QString defaultFfmpeg();
QString templateGameLanguage(const QString &path, const QString &contentLanguage);
QVariantMap suggestBuildSettings(const QString &language);
// A game folder prepared by BuzzSetup (the folder with BuzzQuizWorldRecomp and
// runtime/). Its runtime and PACK0100 templates take precedence in suggestions.
void setGameDirectory(const QString &directory);
QString gameDirectory();
} // namespace studio
