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
    bool addTuneWarp = false;
    bool includeQuizTvRoundMedia = false, includeClassicMedia = false;
    int number = 103, categoryBase = 700;
    bool splitMods = false;
    QStringList modIds;
    bool saveCopy = true;
    bool savePkg = false;
    bool nativePkg = true; // Applies only to the PKG, never to the desktop copy or installation.
    bool install = false;
    bool skipInvalid = false;
    bool namedOutput = false;
    bool automaticNumber = false;
    bool automaticCategoryBase = false;
    bool replaceInstalled = true;
};
struct BuildResult {
    QString error, path, installedPath, backupPath, language, sha256, pkgPath;
    int number = 0, questions = 0, skipped = 0, rounds = 0, categories = 0, pictures = 0, movies = 0;
    int categoryBase = 0;
    bool cancelled = false;
    int quizTvRoundMediaFiles = 0;
    int pkgQuestions = 0;
    bool nativePkg = false;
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
struct InstalledPack {
    QString path, title, language, titleId, removalError;
    QStringList verificationIssues;
    int number = 0;
};
struct InstalledPackList {
    QVector<InstalledPack> packs;
    QString error;
};
QString preflightBuildProblem(const Question &question);
BuildReadiness checkBuildReadiness(const Document &document);
BuildResult buildPack(const BuildRequest &request, const pack::Progress &progress = {},
                      std::atomic_bool *cancel = nullptr);
BuildResult installPack(const QString &source, const QString &runtimeRoot, const QString &titleId,
                        const pack::Progress &progress = {}, std::atomic_bool *cancel = nullptr,
                        bool replaceInstalled = true, bool bundledMods = false);
InstalledPackList installedPacks(const QString &runtimeRoot, const QString &titleId);
// Moves one installed language variant to a backup with its original EDAT filename.
QString removeInstalledPack(const QString &runtimeRoot, const QString &titleId, const QString &fileName,
                            QString *error);
QString defaultFfmpeg();
QString templateLanguageSlot(const QString &path, const QString &contentLanguage);
QString installFileName(const QString &source);
QString packFileName(const QString &languageSlot, int number);
bool hasInstalledPack(const QString &runtimeRoot, const QString &titleId, const QString &fileName);
int nextAvailablePackNumber(const QString &outputDirectory, const QString &runtimeRoot,
                            const QString &titleId, const QString &languageSlot);
QVariantMap suggestBuildSettings(const QString &language, const QString &applicationDir = {});
// A game folder prepared by BuzzSetup (the folder with BuzzQuizWorldRecomp and
// runtime/). Its runtime and PACK0100 templates take precedence in suggestions.
void setGameDirectory(const QString &directory);
QString gameDirectory();
} // namespace studio
