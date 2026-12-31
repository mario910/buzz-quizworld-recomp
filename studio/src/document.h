#pragma once
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QVector>
#include <utility>

namespace studio {
inline constexpr int maxPackCategories = 499;
enum class QuestionContentType { Text, Picture, Video };

inline bool isMusicRound(const QString &type) {
    return type == "TuneWarp" || type == "WatchIt" || type == "NameThatTune" || type == "NameThatArtist";
}

struct Question {
    QString id, text, category, topic, image, speech, video, music, ttsText, source, language = QStringLiteral("pl");
    QStringList answers;
    // `correct` is the first correct answer. `correctMask` (bit i = answer i) is
    // set only when two or more answers are correct ("all that apply" questions).
    int correct = 0, correctMask = 0, difficulty = 2, subjectId = 0, categoryId = 0;
    // Four pictures shown instead of the answer texts (Quiz TV Point Stealer
    // style); empty for ordinary questions.
    QStringList answerImages;
    QJsonObject pronounce;
    QJsonObject extra;
    QJsonObject translations;
    bool multipleCorrect() const { return correctMask != 0; }
    bool revealRound() const {
        return extra["round_type"] == "Virus" || extra["round_type"] == "PicturePerfect";
    }
    bool musicRound() const { return isMusicRound(extra.value("round_type").toString()); }
    bool choiceRound() const {
        return extra["round_type"] == "Globetrotter" || extra["round_type"] == "Rollover";
    }
    QString classicRound() const {
        const auto type = extra.value("round_type").toString();
        return type == "TopRank" || type == "FactOrFiction" || type == "HigherLower" ||
               revealRound() || choiceRound() || isMusicRound(type) ? type : QString();
    }
    bool allThatApply() const;
    bool pictureAnswers() const { return !answerImages.isEmpty() || extra["round_type"].toString() == "PointStealer"; }
    bool isCorrect(int answer) const {
        return correctMask ? (correctMask >> answer) & 1 : answer == correct;
    }
    // Answer order in a built pack: the correct answer first, like the original
    // games (the game shuffles it), or the project order for All That Apply.
    QVector<int> writtenAnswerOrder() const {
        if (allThatApply() || !classicRound().isEmpty())
            return {0, 1, 2, 3};
        QVector<int> order{correct};
        for (int i = 0; i < 4; ++i)
            if (i != correct)
                order << i;
        return order;
    }
    // Sets the correct answers from a bit mask; one bit keeps a plain question.
    void setCorrectAnswers(int mask);
    // Additional subject and subcategory pairs shared by all translations.
    QVector<QPair<int, int>> alsoIn;
    QStringList includedLanguages; // Empty means all project languages, including future additions.
    QJsonObject sharedMedia;
    static constexpr std::pair<const char *, QString Question::*> mediaFields[] = {
        {"image", &Question::image}, {"speech", &Question::speech},
        {"video", &Question::video}, {"music", &Question::music}};
    bool includedIn(const QString &code) const;
    void resolveSharedMedia();
    QJsonArray sourceMedia() const;
    QJsonObject sourceMusic() const;
    bool usesMusic() const;
    bool canAddTuneWarp() const;
    void detectMusicRound(bool musicVideo = false);
    QuestionContentType contentType() const;
    bool hasUnresolvedMusic() const;
    bool hasUnresolvedVisualMedia() const;
    bool hasUnresolvedSourceMedia() const;
    QStringList problems() const;
    QJsonObject json(const QString &baseDir = {}) const;
    QJsonObject localized(const QString &baseDir = {}) const;
    void loadLocalized(const QJsonObject &value);
    // Reads correct_indices and answer_images of a localized object.
    void loadAnswerExtras(const QJsonObject &value);
    void switchLanguage(const QString &code);
    QStringList languages() const;
    QStringList sourceCategoryPath() const;
};
// The project's own subjects and subcategories (ids from firstCustomCategory up,
// never Quiz World ids). A subject has parent 0; a subcategory's parent is one of
// the project's subjects. Names are per content language.
constexpr int firstCustomCategory = 10000;
constexpr int customCategoryNameLimit = 40;
inline bool isCustomCategory(int id) { return id >= firstCustomCategory; }
struct CustomCategory {
    int id = 0, parent = 0;
    QJsonObject names; // language code -> name
    QString sourceKey{}, sourceName{};
    QString name(const QString &language) const { return names.value(language).toString(sourceName); }
    bool operator==(const CustomCategory &other) const {
        return id == other.id && parent == other.parent && names == other.names &&
               sourceKey == other.sourceKey && sourceName == other.sourceName;
    }
};
struct RoundPlanEntry {
    QString type;
    int questionCount = 0; // Use the pack's default for this round type.
    // RoundSetting flags, or -1 for the round type's own settings in the game.
    int settings = -1;
    bool operator==(const RoundPlanEntry &other) const {
        return type == other.type && questionCount == other.questionCount && settings == other.settings;
    }
};
// Stored as a bit mask in Generated/RoundFix. Keep in sync with port/frontend_policy.cpp.
enum RoundSetting { RoundText = 1, RoundPicture = 2, RoundMusic = 4, RoundVideo = 8, RoundGradual = 16 };
constexpr int roundQuestionKinds = RoundText | RoundPicture | RoundMusic | RoundVideo;
// The game's own settings of a round type (roundtypes.clu): text only or every kind of question,
// and gradual answers in Pie Fight and Eliminator.
int defaultRoundSettings(const QString &type);
int roundSettings(const RoundPlanEntry &round);
// Pack scripts store numbers as 32-bit floats.
constexpr int maxRoundQuestionCount = 1 << 24;
using RoundPlans = QMap<QString, QList<RoundPlanEntry>>;
const RoundPlans &defaultRoundPlans();
QStringList roundTypesForMode(const QString &mode);

struct Document {
    // Title and description of the active language; other languages in titles/descriptions.
    QString title = QStringLiteral("Moja paczka"), description, language = QStringLiteral("pl");
    QStringList languageCodes;
    QJsonObject packExtra, rootExtra, titles, descriptions;
    QVector<CustomCategory> categories;
    QVector<Question> questions;
    QStringList languages() const;
    RoundPlans roundPlans() const;
    void setRoundPlans(const RoundPlans &plans);
    void switchLanguage(const QString &code);
    const CustomCategory *customCategory(int id) const;
    // Display name of a Quiz World or custom category in the active language.
    QString categoryLabel(int id) const;
    // Questions in custom subjects show their subject's name in the active language.
    void refreshCategoryNames();
};
struct LoadResult {
    Document document;
    QString error;
    QStringList warnings;
    // Content ID of a PS3 package that needs the user's .rap license file.
    QString license;
    // Where the project lives when it differs from the opened file (.buzzproject).
    QString projectPath;
    int duplicates = 0;
    int sourcePacks = 0;
    bool gameImport = false;
    bool ok() const { return error.isEmpty(); }
};
int modQuestionCount(const Document &document);
LoadResult convertToQuizWorld(LoadResult input);
// Build only the already selected language on a working copy.
bool convertActiveForQuizWorld(Question &question);
QString categoryName(int id);
// Valid, distinct extra category pairs other than the question's own pair.
QVector<QPair<int, int>> cleanAlsoIn(const QVector<QPair<int, int>> &pairs, int subject, int category);
QVector<QPair<int, int>> alsoInFromJson(const QJsonValue &value);
// Adds another project's custom categories (same names reuse an existing one);
// returns the incoming id -> id in `into`.
QMap<int, int> mergeCustomCategories(Document &into, const QVector<CustomCategory> &incoming);
int nextCustomCategoryId(const Document &document);
int retainGameCategories(Document &document, qsizetype firstQuestion, const QString &sourceLanguage,
                         QStringList &warnings);
QString localPath(const QString &value, const QString &baseDir = {});
LoadResult parseJson(const QByteArray &bytes, const QString &baseDir = {}, const QString &language = {});
LoadResult loadDocument(const QString &path, const QString &language = {});
bool saveDocument(const Document &document, const QString &path, QString *error, bool legacy = false);
QByteArray serialize(const Document &document, const QString &baseDir = {}, bool legacy = false);
Question newQuestion();
// Retain the source's correctness while adapting text answers to the four-choice format.
bool adaptImportedAnswers(Question &question, const QList<int> &correctAnswers);
QString adaptedAnswersWarning(int count);
QString unsupportedAnswersWarning(int count);
Document exampleDocument(const QString &language = QStringLiteral("pl"));
} // namespace studio
