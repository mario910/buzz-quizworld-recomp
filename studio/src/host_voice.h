#pragma once

#include "tts.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QPair>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

namespace studio::hostVoice {

struct GpuInfo {
    bool hasNvidia = false;
    bool hasAmd = false;
    QString summary;
};

struct VoiceEntry {
    QString id;
    QString name;
    QString lang;
    QString iso;
    QString modelDir;
    QString reference;
    QString workDir;
    QString reportPath;
    bool trained = false;
    bool hasLora = false;
    bool hasReport = false;
    int s3genSteps = 0;
    int t3Steps = 0;
};

struct LanguageCatalog {
    QVector<VoiceEntry> voices;
    QString lang;
    QString iso;
    QString discLang;
    QString pronunciationPath;
    bool pronunciationExists = false;
    QString error;
};

struct PronunciationPreview {
    QString spoken;
    QString prepared;
    QString numbers;
    QString lang;
    QString iso;
    QString ttsTag;
    QString error;
    QStringList unmatched;
    QStringList problems;
};

struct PronunciationFile {
    QString path;
    QString lang;
    QString iso;
    QString text;
    QString numbers;
    QString error;
    QStringList problems;
    int count = 0;
};

struct HostVoiceSettings {
    QString modelId;
    QString modelDir;
    QString reference;
    QString workDir;
    QString device = QStringLiteral("auto");
    bool verify = true;
    bool master = true;
    bool noMiopen = false;
    // Voice style, Chatterbox's own settings: exaggeration (expressiveness),
    // cfg (pace and adherence; lower is slower) and temperature (variation
    // between takes).
    double exaggeration = 0.5, cfg = 0.5, temperature = 0.8;
    // Random seed of the takes; another seed gives another reading of the same line.
    int seed = 1234;
    // Generate for one question: keep all takes so the user can listen and choose.
    bool keepTakes = false;
    bool ready() const;
};

struct HostVoiceJob {
    QString text;
    QString say;
    QJsonObject pronounce;
    QString destination;
};

struct HostVoiceTake {
    QString path;
    QString heard; // what speech recognition heard (empty without the check)
    double wer = -1; // word error rate, -1 without the check
    bool best = false; // the take the Studio picked
};

struct HostVoiceBatch {
    QVector<qsizetype> written;
    QHash<qsizetype, QVector<HostVoiceTake>> takes; // job index -> every take, when keepTakes
    QStringList errors;
    QString deviceUsed;
    bool cancelled = false;
};

struct SayResult {
    QString text;
    QString prepared;
    QString ttsTag;
    QString error;
    QStringList problems;
    QStringList takes;
    QList<QPair<QString, QString>> realClips;
};

struct TrainOptions {
    QString toolkitDir;
    QString python;
    QString ffmpeg;
    QString discDir;
    QString workDir;
    QString modelName;
    QString lang;
    QString preset = QStringLiteral("standard");
    QString device = QStringLiteral("auto");
    QStringList packs;
    QJsonArray studioLines;
    bool preview = false;
    bool retext = false;
    bool retrainS3gen = false;
    bool retrainT3 = false;
    bool noMiopen = false;
};

struct ReportResult {
    QString path;
    QString text;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

QString packLanguageCode(const QString &language);
QString discLanguageCode(const QString &language);
bool isValidToolkitDir(const QString &dir);
bool isTrustedPair(const QString &toolkit, const QString &python);
bool trustPair(const QString &toolkit, const QString &python);
QString defaultToolkitDir();
QString toolkitDir();
void setToolkitDir(const QString &dir);

GpuInfo detectGpu();
QString detectedVenvPython(const QString &toolkit = {});
QString configuredPython(const QString &toolkit = {});
void setConfiguredPython(const QString &path);
QString anyPython(const QString &toolkit = {});

HostVoiceSettings savedProfile(const QString &language);
void saveProfile(const QString &language, const HostVoiceSettings &settings);
QString defaultTrainingWorkDir(const QString &language, const QString &modelWorkDir = {});
QString defaultDiscDir(const QString &language);
void setSavedDiscDir(const QString &dir);

LanguageCatalog listVoices(const QString &toolkit, const QString &language);
PronunciationPreview previewPronunciation(const QString &toolkit, const QString &language, const QString &text,
                                          const QJsonObject &pronounce, const QString &say);
PronunciationFile loadPronunciationFile(const QString &toolkit, const QString &language);
PronunciationFile savePronunciationFile(const QString &toolkit, const QString &language, const QString &text);

HostVoiceBatch generateSpeech(const QString &toolkit, const QString &python, const QString &ffmpeg,
                              const QString &language, const HostVoiceSettings &settings,
                              const QVector<HostVoiceJob> &jobs, const std::atomic_bool *cancel,
                              const std::function<void(int, int)> &progress);

SayResult testWord(const QString &toolkit, const QString &python, const QString &ffmpeg, const QString &language,
                   const HostVoiceSettings &settings, const QString &text, int takes, bool includeReal,
                   bool showOnly, const std::atomic_bool *cancel = nullptr);

ReportResult buildReport(const QString &toolkit, const QString &language, const QString &modelDir,
                         const QString &workDir, const QJsonArray &studioLines);

SpeechResult runTraining(const TrainOptions &options, const std::atomic_bool &cancel,
                         const std::function<void(const QString &)> &onOutput);

SpeechResult runGpuCheck(const QString &toolkit, const QString &python, const QString &device, bool noMiopen,
                         const std::atomic_bool &cancel, const std::function<void(const QString &)> &onOutput);

SpeechResult setupAmdRuntime(const QString &toolkit, const std::atomic_bool &cancel,
                             const std::function<void(const QString &)> &onOutput);

} // namespace studio::hostVoice
