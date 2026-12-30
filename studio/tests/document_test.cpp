#include "buzz_import.h"
#include "document.h"
#include "languages.h"
#include "project_media.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

class DocumentTest final : public QObject {
    Q_OBJECT
    QJsonObject validQuestion() const {
        return {{"id", "test"},
                {"question", "Zażółć gęślą jaźń?"},
                {"answers", QJsonArray{"jeden", "dwa", "trzy", "cztery"}},
                {"correct_index", 2},
                {"subject", 235},
                {"category", 237},
                {"difficulty", 2}};
    }
    studio::LoadResult parse(QJsonObject q) const {
        return studio::parseJson(QJsonDocument(QJsonObject{{"questions", QJsonArray{q}}}).toJson());
    }
  private slots:
    void musicImportUsesBothThePromptAndTheMedium() {
        auto q = studio::newQuestion();
        q.answers = {"A", "B", "C", "D"};
        q.text = "Jaki tytuł nosi ten utwór?";
        q.detectMusicRound();
        QVERIFY(q.classicRound().isEmpty());
        q.music = "song.wav";
        q.detectMusicRound();
        QCOMPARE(q.classicRound(), QString("NameThatTune"));
        QVERIFY(q.canAddTuneWarp());
        q.extra.remove("round_type");
        q.text = "What’s the title of this pop hit?";
        q.detectMusicRound();
        QCOMPARE(q.classicRound(), QString("NameThatTune"));
        q.extra.remove("round_type");
        q.text = "Who wrote this song?";
        q.detectMusicRound();
        QVERIFY(q.classicRound().isEmpty());
        QVERIFY(q.canAddTuneWarp());
        q.extra["source_round"] = "NameThatBand_Hard";
        q.detectMusicRound();
        QCOMPARE(q.classicRound(), QString("NameThatArtist"));
        q.extra.remove("round_type");
        q.extra["source_round"] = "VideoStars";
        q.detectMusicRound();
        QVERIFY(q.classicRound().isEmpty());
        q.video = "clip.mp4";
        QVERIFY(!q.canAddTuneWarp());
        q.music.clear();
        q.detectMusicRound();
        QCOMPARE(q.classicRound(), QString("WatchIt"));
        q.extra["round_type"] = "TopRank";
        q.detectMusicRound(true);
        QCOMPARE(q.classicRound(), QString("TopRank"));
    }
    void myBuzzXml() {
        QTemporaryDir tmp;
        QFile file(tmp.filePath("MyQuiz.XML"));
        const QByteArray quiz = R"(<root><round version="1.0" type="standard">
          <question><questiontext>A &amp; B?</questiontext><answerset>
          <answer><answertext>A</answertext><answercorrect>0</answercorrect></answer>
          <answer><answertext>B</answertext><answercorrect>1</answercorrect></answer>
          <answer answercorrect="false"><answertext>C</answertext></answer>
          <answer><answertext>D</answertext></answer></answerset></question></round></root>)";
        auto load = [&](const QByteArray &bytes) {
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) qFatal("fixture");
            file.write(bytes);
            file.close();
            return studio::loadDocument(file.fileName(), "de");
        };
        const auto result = load(quiz);
        const auto langs = studio::inspectLanguages(file.fileName());
        QVERIFY(langs.ok() && langs.codes.contains("hr") && langs.codes.contains("de") && !langs.project);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.language, "de");
        QCOMPARE(result.document.questions.size(), 1);
        const auto &q = result.document.questions.first();
        QCOMPARE(q.text, "A & B?");
        QCOMPARE(q.source, "MyBuzz");
        QVERIFY(result.document.customCategory(q.subjectId));
        QVERIFY(result.document.customCategory(q.categoryId));
        QCOMPARE(q.answers.at(q.correct), "B");
        QVERIFY(!load(QByteArray(quiz).replace(">0<", ">1<")).ok());
        QVERIFY(!load(QByteArray(quiz).replace(">1<", ">0<")).ok());
        QVERIFY(!load(QByteArray(quiz).replace("standard", "picture")).ok());
        QVERIFY(!load(QByteArray(quiz).replace("<answerset>", "<answerset/><answerset>")).ok());
        QVERIFY(!load(QByteArray(quiz).replace("</questiontext>", "</questiontext>more text")).ok());
        QVERIFY(!load(QByteArray(quiz).replace("</answertext>", "</answertext>continued")).ok());
        const auto pair = load(QByteArray(quiz).replace("</round>", "</round>" +
            quiz.mid(quiz.indexOf("<round"), quiz.indexOf("</root>") - quiz.indexOf("<round"))));
        QVERIFY2(pair.ok(), qPrintable(pair.error));
        QCOMPARE(pair.document.questions.size(), 2);
        QVERIFY(pair.document.questions.first().id != pair.document.questions.last().id);
        QVERIFY(!load(quiz.left(quiz.size() - 10)).ok());
        QVERIFY(!load("<!DOCTYPE root>" + quiz).ok());
        QVERIFY(!load(QByteArray(8 * 1024 * 1024, ' ') + quiz).ok());
        QVERIFY(load(QByteArray(quiz).replace("A &amp; B?", "Łódź czy Gdańsk?")).ok());
        const auto polish = studio::loadDocument(file.fileName(), "pl");
        QVERIFY2(polish.ok(), qPrintable(polish.error));
        QCOMPARE(polish.document.questions.size(), 1);
        QCOMPARE(polish.document.questions.first().language, "pl");
        QCOMPARE(polish.document.questions.first().text, QStringLiteral("Łódź czy Gdańsk?"));
    }
    void extraCategoriesSurviveProjectRoundTrip() {
        auto document = studio::exampleDocument();
        auto &q = document.questions.first();
        q.alsoIn = {{175, 224}, {175, 224}, {q.subjectId, q.categoryId}};
        const auto loaded = studio::parseJson(studio::serialize(document));
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        QCOMPARE(loaded.document.questions.first().alsoIn.size(), 1);
        QCOMPARE(loaded.document.questions.first().alsoIn.first(), qMakePair(175, 224));
    }
    void multiplayerOffersAllElevenRoundTypes() {
        const QStringList all{"PointBuilder", "TriggerFinger", "FastestFingerFirst", "OnTheSpot", "PassTheBomb",
                              "PieFight", "Eliminator", "BoilingPoint", "BetIt", "PointStealerMix",
                              "FinalCountdown"};
        studio::Document document;
        document.packExtra["round_plans"] = QJsonObject{{"4p", QJsonArray{"Eliminator", "OnTheSpot", "BoilingPoint"}}};
        QCOMPARE(studio::roundTypesForMode("4p"), all);
        QCOMPARE(studio::roundTypesForMode("8p"), all);
        QCOMPARE(studio::roundTypesForMode("1p").size(), 3);
        const auto plan = document.roundPlans().value("4p");
        QCOMPARE(plan.size(), 3);
        QCOMPARE(plan[0].type, QString("Eliminator"));
    }
    void roundFixKeepsEachRoundsOwnSettings() {
        QCOMPARE(studio::defaultRoundSettings("PassTheBomb"), int(studio::RoundText));
        QCOMPARE(studio::defaultRoundSettings("PieFight"), studio::RoundText | studio::RoundGradual);
        QCOMPARE(studio::defaultRoundSettings("PointBuilder"), studio::roundQuestionKinds);
        studio::Document document;
        auto plans = studio::defaultRoundPlans();
        plans["4p"][0] = {"PassTheBomb", 0, studio::RoundText | studio::RoundPicture | studio::RoundGradual};
        plans["4p"][1].settings = studio::defaultRoundSettings(plans["4p"][1].type); // same as the game: not kept
        plans["8p"][0] = {"PointBuilder", 5, studio::RoundMusic};
        document.setRoundPlans(plans);
        const auto stored = document.packExtra["round_plans"].toObject();
        QCOMPARE(stored["4p"].toArray()[0].toObject()["settings"].toObject(),
                 (QJsonObject{{"text", true}, {"picture", true}, {"music", false}, {"video", false}, {"gradual", true}}));
        QVERIFY(stored["4p"].toArray()[1].isString());
        const auto read = document.roundPlans();
        QCOMPARE(read["4p"][0].settings, studio::RoundText | studio::RoundPicture | studio::RoundGradual);
        QCOMPARE(read["4p"][1].settings, -1);
        QCOMPARE(read["8p"][0].settings, int(studio::RoundMusic));
        QCOMPARE(read["8p"][0].questionCount, 5);
        // No kind of question at all: the game's own settings.
        document.packExtra["round_plans"] = QJsonObject{
            {"4p", QJsonArray{QJsonObject{{"type", "PieFight"}, {"settings", QJsonObject{{"gradual", false}}}}}}};
        QCOMPARE(studio::roundSettings(document.roundPlans()["4p"][0]), studio::RoundText | studio::RoundGradual);
    }
    void preservesUnicodeCorrectAnswerAndUnknownFields() {
        auto q = validQuestion();
        q["editor_note"] = "Zachowaj mnie";
        auto result = parse(q);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.questions[0].correct, 2);
        const auto reloaded = studio::parseJson(studio::serialize(result.document));
        QVERIFY(reloaded.ok());
        QCOMPARE(reloaded.document.questions[0].text, q["question"].toString());
        QCOMPARE(reloaded.document.questions[0].extra["editor_note"].toString(), QString("Zachowaj mnie"));
    }
    void rejectsInvalidAnswerShapesAndIndices() {
        for (const auto &bad : QList<QJsonValue>{-1, 4, 1.5, "zero", true}) {
            auto q = validQuestion();
            q["correct_index"] = bad;
            QVERIFY(!parse(q).ok());
        }
        auto q = validQuestion();
        q["answers"] = QJsonArray{"a", "b", false, "d"};
        QVERIFY(!parse(q).ok());
        q["answers"] = QJsonArray{"a", "b"};
        QVERIFY(!parse(q).ok());
    }
    void rejectsDuplicateIdsAndUnsupportedVersions() {
        const auto q = validQuestion();
        auto result = studio::parseJson(QJsonDocument(QJsonObject{{"questions", QJsonArray{q, q}}}).toJson());
        QVERIFY(!result.ok());
        QVERIFY(result.document.questions.isEmpty());
        result = studio::parseJson(QJsonDocument(QJsonObject{{"format", "buzz-question-studio"},
                                                             {"version", 99},
                                                             {"questions", QJsonArray{q}}})
                                       .toJson());
        QVERIFY(!result.ok());
    }
    void legacyExportRejectsAdditionalCategories() {
        auto result = parse(validQuestion());
        QVERIFY(result.ok());
        auto &q = result.document.questions.first();
        q.alsoIn = {{199, 208}};
        QVERIFY_EXCEPTION_THROWN(studio::serialize(result.document, {}, true), std::runtime_error);
        q.alsoIn = {{10001, 10002}};
        QVERIFY_EXCEPTION_THROWN(studio::serialize(result.document, {}, true), std::runtime_error);
        q.alsoIn = {{q.subjectId, q.categoryId}};
        const auto legacy = QJsonDocument::fromJson(studio::serialize(result.document, {}, true));
        QVERIFY(!legacy["questions"][0].toObject().contains("also_in"));
    }
    void rejectsMalformedAdditionalCategories() {
        auto q = validQuestion();
        q["also_in"] = "199";
        QVERIFY(!parse(q).ok());
        q["also_in"] = QJsonArray{QJsonObject{{"subject", 199}}};
        QVERIFY(!parse(q).ok());
    }
    void legacyExportPlacesCorrectAnswerFirst() {
        auto result = parse(validQuestion());
        QVERIFY(result.ok());
        const auto root = QJsonDocument::fromJson(studio::serialize(result.document, {}, true)).object();
        const auto q = root["questions"].toArray()[0].toObject();
        QCOMPARE(q["answers"].toArray(), (QJsonArray{"trzy", "jeden", "dwa", "cztery"}));
        QVERIFY(!q.contains("correct_index"));
        QCOMPARE(result.document.questions[0].correct, 2);
    }
    void legacyExportRemovesAlternativeCorrectIndex() {
        auto q = validQuestion();
        q.remove("correct_index");
        q["correct"] = 2;
        const auto result = parse(q);
        QVERIFY(result.ok());
        const auto reloaded = studio::parseJson(studio::serialize(result.document, {}, true));
        QVERIFY(reloaded.ok());
        QCOMPARE(reloaded.document.questions[0].correct, 0);
        QCOMPARE(reloaded.document.questions[0].answers[0], QString("trzy"));
    }
    void rebaseRelativeMediaWhenSavingAs() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir().mkpath(temp.path() + "/first");
        QDir().mkpath(temp.path() + "/second");
        QFile image(temp.path() + "/first/picture.png");
        QVERIFY(image.open(QIODevice::WriteOnly));
        image.write("image");
        image.close();
        auto q = validQuestion();
        q["image"] = "picture.png";
        auto result = studio::parseJson(QJsonDocument(QJsonObject{{"questions", QJsonArray{q}}}).toJson(),
                                        temp.path() + "/first");
        QVERIFY(result.ok());
        QString error;
        const auto dest = temp.path() + "/second/test.buzz.json";
        QVERIFY2(studio::saveDocument(result.document, dest, &error), qPrintable(error));
        auto loaded = studio::loadDocument(dest);
        QVERIFY(loaded.ok());
        QCOMPARE(loaded.document.questions[0].image, QDir::cleanPath(image.fileName()));
        QVERIFY(loaded.document.questions[0].problems().isEmpty());
    }
    void kipImportKeepsEditsOnProjectReload() {
        auto q = validQuestion();
        q.remove("question");
        q.remove("answers");
        q.remove("correct_index");
        q["difficulty"] = "EXPERT";
        q["category"] = QJsonArray{"Experience", "Science", "GeneralScience"};
        q["langs"] = QJsonObject{{"pl", QJsonObject{{"question", "Pytanie z KiP?"},
                                                    {"answers", QJsonArray{"A", "B", "C", "D"}},
                                                    {"correct", 3}}}};
        auto result = parse(q);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.questions[0].difficulty, 3);
        QCOMPARE(result.document.questions[0].correct, 3);
        result.document.questions[0].text = "Moja poprawka";
        auto reloaded = studio::parseJson(studio::serialize(result.document));
        QVERIFY(reloaded.ok());
        QCOMPARE(reloaded.document.questions[0].text, QString("Moja poprawka"));
    }
    void invalidSaveDoesNotOverwriteExistingFile() {
        QTemporaryDir temp;
        const auto path = temp.path() + "/test.json";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("original");
        f.close();
        studio::Document doc;
        doc.questions << studio::newQuestion();
        QString error;
        QVERIFY(!studio::saveDocument(doc, path, &error, true));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("original"));
        QVERIFY(!error.isEmpty());
    }
    void rejectsTruncatedNativeInputs() {
        QVERIFY_EXCEPTION_THROWN(studio::decodeHuffman(QByteArray::fromHex("00ff00000001"), {}),
                                 std::runtime_error);
        QTemporaryDir temp;
        const auto path = temp.path() + "/bad.pak";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a zip archive at all");
        f.close();
        auto result = studio::importBuzz(path);
        QVERIFY(!result.ok());
        QVERIFY(result.document.questions.isEmpty());
    }
    void importsQuizTvMultipleCorrectAnswers() {
        const auto path = QFINDTESTDATA("fixtures/native-quiztv.pak");
        QVERIFY(!path.isEmpty());
        auto result = studio::importBuzz(path);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.questions.size(), 2);
        const auto &q = result.document.questions[0];
        QCOMPARE(q.text, QString::fromUtf8("Która litera jest pierwsza?"));
        QCOMPARE(q.topic, QString("Alfabet"));
        QCOMPARE(q.answers, (QStringList{"A", "B", "C", "D"}));
        QCOMPARE(q.correct, 0);
        QCOMPARE(q.subjectId, 235);
        QCOMPARE(q.categoryId, 237);
        // Quiz TV "all that apply": four answers, two correct, kept as they are.
        const auto &multiple = result.document.questions[1];
        QCOMPARE(multiple.id, QString("buzz:1002:991:3"));
        QCOMPARE(multiple.answers, (QStringList{"A", "B", "C", "D"}));
        QVERIFY(multiple.multipleCorrect());
        QCOMPARE(multiple.correctMask, 0b0011);
        QCOMPARE(multiple.correct, 0);
        QCOMPARE(multiple.text, QString::fromUtf8("Która litera jest pierwsza?"));
        QVERIFY(multiple.problems().isEmpty());
        // Round trip through the project format.
        auto document = result.document;
        const auto reloaded = studio::parseJson(studio::serialize(document));
        QVERIFY2(reloaded.ok(), qPrintable(reloaded.error));
        QCOMPARE(reloaded.document.questions[1].correctMask, 0b0011);
        // The picture-answer question has no picture sheet reference, so it is skipped.
        QCOMPARE(result.warnings.size(), 2);
        QVERIFY(result.warnings[0].contains(QString::fromUtf8("Odpowiedzi obrazkowe: 1")));
        QVERIFY(result.warnings[1].startsWith(QString::fromUtf8("Zaimportowano 1 pytań z kilkoma")));
    }
    void correctAnswerMasks() {
        auto q = studio::newQuestion();
        q.answers = QStringList{"A", "B", "C", "D"};
        q.setCorrectAnswers(0b0100);
        QVERIFY(!q.multipleCorrect());
        QCOMPARE(q.correct, 2);
        QCOMPARE(q.writtenAnswerOrder(), (QVector<int>{2, 0, 1, 3}));
        q.setCorrectAnswers(0b1010);
        QVERIFY(q.multipleCorrect());
        QCOMPARE(q.correct, 1);
        QVERIFY(q.isCorrect(3) && !q.isCorrect(0));
        QCOMPARE(q.writtenAnswerOrder(), (QVector<int>{0, 1, 2, 3}));
        const auto localized = q.localized();
        QCOMPARE(localized["correct_indices"].toArray(), (QJsonArray{1, 3}));
        q.setCorrectAnswers(0b0010);
        QVERIFY(!q.localized().contains("correct_indices"));
    }
    void clearingLocalizedFieldsAfterReload() {
        auto q = studio::newQuestion();
        q.language = "en";
        q.answers = {"A", "B", "C", "D"};
        q.setCorrectAnswers(0b1010);
        q.answerImages = {"a.png", "b.png", "c.png", "d.png"};
        q.video = "clip.mp4";
        q.music = "music.wav";
        q.extra = q.localized();
        q.extra["custom_field"] = "preserved";
        q.translations["pl"] = q.localized();
        q.setCorrectAnswers(0b1000);
        q.answerImages.clear();
        q.video.clear();
        q.music.clear();
        auto saved = q.json();
        QCOMPARE(saved["correct_index"].toInt(), 3);
        QCOMPARE(saved["custom_field"].toString(), "preserved");
        const auto variants = saved["translations"].toObject();
        for (auto key : {"correct_indices", "answer_images", "video", "music"}) {
            QVERIFY(!saved.contains(key));
            QVERIFY(!variants["en"].toObject().contains(key));
            QVERIFY(variants["pl"].toObject().contains(key));
        }
    }
    void retainsAndEditsEveryKipLanguage() {
        auto q = validQuestion();
        auto pl = q;
        auto en = q;
        en["question"] = "Which answer?";
        en["answers"] = QJsonArray{"one", "two", "three", "four"};
        en["correct_index"] = 1;
        q["langs"] = QJsonObject{{"pl", pl}, {"en", en}};
        const auto bytes = QJsonDocument(QJsonObject{{"questions", QJsonArray{q}}}).toJson();
        auto result = studio::parseJson(bytes, {}, "en");
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.language, QString("en"));
        auto &question = result.document.questions[0];
        QCOMPARE(question.text, QString("Which answer?"));
        QCOMPARE(question.correct, 1);
        question.text = "Edited English?";
        question.speech = "/tmp/English.wav";
        result.document.switchLanguage("pl");
        QCOMPARE(question.text, pl["question"].toString());
        QCOMPARE(question.correct, 2);
        QVERIFY(question.speech.isEmpty());
        question.text = "Poprawiony polski tekst";
        const auto saved = studio::serialize(result.document);
        auto reloaded = studio::parseJson(saved);
        QVERIFY2(reloaded.ok(), qPrintable(reloaded.error));
        QCOMPARE(reloaded.document.questions[0].text, QString("Poprawiony polski tekst"));
        reloaded.document.switchLanguage("en");
        QCOMPARE(reloaded.document.questions[0].text, QString("Edited English?"));
        QCOMPARE(reloaded.document.questions[0].speech, QString("/tmp/English.wav"));
        QCOMPARE(reloaded.document.questions[0].correct, 1);
    }
    void sourceImportSkipsQuestionsWithoutSelectedLanguage() {
        auto q = validQuestion();
        q["langs"] = QJsonObject{{"pl", validQuestion()}};
        auto other = q;
        other["id"] = "other";
        auto en = validQuestion();
        en["question"] = "English question?";
        other["langs"] = QJsonObject{{"en", en}};
        const auto bytes = QJsonDocument(QJsonObject{{"questions", QJsonArray{q, other}}}).toJson();
        auto result = studio::parseJson(bytes, {}, "en");
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.questions.size(), 1);
        QCOMPARE(result.document.questions[0].id, QString("other"));
        QCOMPARE(result.document.questions[0].text, QString("English question?"));
        QVERIFY(!result.warnings.isEmpty());
        auto polish = studio::parseJson(bytes, {}, "pl");
        QVERIFY(polish.ok());
        QCOMPARE(polish.document.questions.size(), 1);
        QCOMPARE(polish.document.questions[0].id, QString("test"));
        QVERIFY(!studio::parseJson(bytes, {}, "de").ok());
    }
    void rebasesMediaInInactiveLanguages() {
        QTemporaryDir temp;
        auto result = parse(validQuestion());
        auto &doc = result.document;
        doc.questions[0].image = temp.filePath("polski.png");
        doc.switchLanguage("en");
        doc.questions[0].image = temp.filePath("english.png");
        QDir().mkpath(temp.filePath("project"));
        QString error;
        const auto path = temp.filePath("project/multi.buzz.json");
        QVERIFY2(studio::saveDocument(doc, path, &error), qPrintable(error));
        auto reloaded = studio::loadDocument(path);
        QVERIFY(reloaded.ok());
        QCOMPARE(reloaded.document.questions[0].image, temp.filePath("english.png"));
        reloaded.document.switchLanguage("pl");
        QCOMPARE(reloaded.document.questions[0].image, temp.filePath("polski.png"));
    }
    void selectsNativeLanguageAndRejectsMissingOne() {
        const auto path = QFINDTESTDATA("fixtures/native-multilingual.pak");
        const auto source = studio::inspectLanguages(path);
        QVERIFY(source.ok());
        QCOMPARE(source.codes, (QStringList{"en", "pl"}));
        auto result = studio::loadDocument(path, "ENG");
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.language, QString("en"));
        QCOMPARE(result.document.questions[0].language, QString("en"));
        QCOMPARE(result.document.questions[0].text, QString("Which letter comes first?"));
        QVERIFY(!studio::loadDocument(path, "de").ok());
    }
    void versionOneMigratesAndLegacyExportsOnlyActiveLanguage() {
        auto q = validQuestion();
        const auto bytes =
            QJsonDocument(
                QJsonObject{{"format", "buzz-question-studio"}, {"version", 1}, {"questions", QJsonArray{q}}})
                .toJson();
        auto loaded = studio::parseJson(bytes);
        QVERIFY(loaded.ok());
        loaded.document.switchLanguage("en");
        auto &current = loaded.document.questions[0];
        current.text = "Question?";
        current.answers = QStringList{"a", "b", "c", "d"};
        current.correct = 3;
        const auto exported = QJsonDocument::fromJson(studio::serialize(loaded.document, {}, true)).object();
        const auto exportedQuestion = exported["questions"].toArray()[0].toObject();
        QVERIFY(!exportedQuestion.contains("translations"));
        QCOMPARE(exportedQuestion["answers"].toArray()[0].toString(), QString("d"));
        QCOMPARE(exported["pack"].toObject()["language"].toString(), QString("en"));
        QCOMPARE(QJsonDocument::fromJson(studio::serialize(loaded.document)).object()["version"].toInt(), 2);
    }
    void legacyExportChecksOnlyTheActiveTranslationForUnconvertedMedia() {
        auto loaded = parse(validQuestion());
        QVERIFY(loaded.ok());
        auto &doc = loaded.document;
        auto &q = doc.questions[0];
        auto active = q.localized();
        active["source_media"] = QJsonArray{QJsonObject{{"type", 2}, {"file", "POL/image.sdi"}}};
        q.translations[q.language] = active;
        QVERIFY_EXCEPTION_THROWN(studio::serialize(doc, {}, true), std::runtime_error);
        doc.switchLanguage("en");
        doc.questions[0].text = "Question?";
        doc.questions[0].answers = QStringList{"A", "B", "C", "D"};
        const auto json = QJsonDocument::fromJson(studio::serialize(doc, {}, true)).object();
        QCOMPARE(json["questions"].toArray().size(), 1);
    }
    void legacyMediaStaysWithItsOriginalLanguageAfterReload() {
        auto q = validQuestion();
        const QJsonArray media{QJsonObject{{"type", 1}, {"file", "POL/only-polish.sdi"}}};
        q["source_media"] = media;
        auto loaded = studio::parseJson(QJsonDocument(QJsonObject{{"format", "buzz-question-studio"},
                                                                  {"version", 1},
                                                                  {"pack", QJsonObject{{"language", "pl"}}},
                                                                  {"questions", QJsonArray{q}}})
                                            .toJson());
        QVERIFY(loaded.ok());
        loaded.document.switchLanguage("en");
        auto &english = loaded.document.questions[0];
        english.text = "English question?";
        english.answers = QStringList{"a", "b", "c", "d"};
        const auto saved = studio::serialize(loaded.document);
        auto reloaded = studio::parseJson(saved);
        QVERIFY(reloaded.ok());
        const auto active = reloaded.document.questions[0].localized();
        QVERIFY(active["source_media"].toArray().isEmpty());
        QVERIFY(reloaded.document.questions[0].extra["source_media"].toArray().isEmpty());
        reloaded.document.switchLanguage("pl");
        QCOMPARE(reloaded.document.questions[0].localized()["source_media"].toArray(), media);
    }
    void migratesLegacyBuzzIdentityToItsGameNamespace() {
        auto q = validQuestion();
        q["id"] = "buzz:991:1";
        q["source"] = "Buzz! Quiz TV";
        auto result = parse(q);
        QVERIFY(result.ok());
        QCOMPARE(result.document.questions[0].id, QString("buzz:1002:991:1"));
        q["source"] = "Buzz! Quiz World";
        result = parse(q);
        QVERIFY(result.ok());
        QCOMPARE(result.document.questions[0].id, QString("buzz:1003:991:1"));
    }
    void normalizesLanguageCodesAndRejectsInvalidTags() {
        QCOMPARE(studio::languageCode("POL"), QString("pl"));
        QCOMPARE(studio::languageCode("ENG"), QString("en"));
        QCOMPARE(studio::languageCode("PRT"), QString("pt"));
        QCOMPARE(studio::languageCode("pt_BR"), QString("pt-BR"));
        QCOMPARE(studio::languageCode("en-GB"), QString("en-GB"));
        QVERIFY(studio::languageCode("x").isEmpty());
        QVERIFY(studio::languageCode("../../en").isEmpty());
    }
    void regionalQuestionsAndSharedMediaSurvivePortableExport() {
        QTemporaryDir temp;
        const auto imagePath = temp.filePath("tree.png");
        QFile image(imagePath);
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write("image"), 5);
        image.close();

        auto document = studio::exampleDocument("en");
        document.switchLanguage("en-US");
        auto shared = studio::exampleDocument("en").questions.first();
        shared.language = "en-US";
        shared.sharedMedia["image"] = imagePath;
        auto regional = studio::newQuestion();
        regional.language = "en-US";
        regional.includedLanguages = {"pl"};
        regional.switchLanguage("pl");
        regional.text = "Pytanie regionalne";
        regional.switchLanguage("en-US");
        document.questions = {regional, shared};

        const auto archive = temp.filePath("Christmas.buzzproject");
        const auto packed = studio::exportProjectArchive(document, archive);
        QVERIFY2(packed.ok(), qPrintable(packed.error));
        QVERIFY(QFile::remove(imagePath));
        auto restored = studio::openProjectArchive(archive);
        QVERIFY2(restored.ok(), qPrintable(restored.error));
        QCOMPARE(restored.document.language, QString("en-US"));
        QCOMPARE(restored.document.questions.size(), 2);
        QVERIFY(!restored.document.questions.first().includedIn("en-US"));
        auto localized = restored.document.questions.last();
        QVERIFY(localized.image.isEmpty());
        localized.resolveSharedMedia();
        QVERIFY(QFileInfo::exists(localized.image));

        const auto exported = QJsonDocument::fromJson(studio::serialize(restored.document, {}, true))
                                  .object()["questions"].toArray();
        QCOMPARE(exported.size(), 1);
        QCOMPARE(exported[0].toObject()["image"].toString(), localized.image);
        restored.document.switchLanguage("pl");
        QCOMPARE(restored.document.questions.first().text, QString("Pytanie regionalne"));
    }

    // Every interface catalog (English plus the other Buzz! game languages)
    // translates every message and keeps placeholders and file filters.
    void interfaceCatalogsAreCompleteAndKeepPlaceholdersAndFileFilters() {
        const QDir folder(QFileInfo(QFINDTESTDATA("../i18n/studio_en.ts")).absolutePath());
        const auto catalogs = folder.entryList({"studio_*.ts"}, QDir::Files);
        QCOMPARE(catalogs.size(), 15);
        const QRegularExpression tokens("%[1-9][0-9]*|%n|\\*\\.[a-zA-Z0-9.]+");
        auto placeholders = [&](const QString &text) {
            QStringList values;
            auto matches = tokens.globalMatch(text);
            while (matches.hasNext())
                values << matches.next().captured();
            values.sort();
            return values;
        };
        int english = -1;
        for (const auto &name : catalogs) {
            QFile catalog(folder.filePath(name));
            QVERIFY(catalog.open(QIODevice::ReadOnly));
            QXmlStreamReader xml(&catalog);
            QString source, translated;
            bool unfinished = false;
            int messages = 0;
            while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isStartElement() && xml.name() == QStringLiteral("message")) {
                    source.clear();
                    translated.clear();
                    unfinished = false;
                } else if (xml.isStartElement() && xml.name() == QStringLiteral("source")) {
                    source = xml.readElementText();
                } else if (xml.isStartElement() && xml.name() == QStringLiteral("translation")) {
                    unfinished = xml.attributes().value("type") == QStringLiteral("unfinished");
                    translated = xml.readElementText();
                } else if (xml.isEndElement() && xml.name() == QStringLiteral("message")) {
                    QVERIFY2(!unfinished && !translated.isEmpty(), qPrintable(name + ": " + source));
                    QVERIFY2(placeholders(source) == placeholders(translated), qPrintable(name + ": " + translated));
                    ++messages;
                }
            }
            QVERIFY2(!xml.hasError(), qPrintable(name));
            QVERIFY(messages > 200);
            if (name == "studio_en.ts")
                english = messages;
        }
        // The other catalogs are made from the English one's message list.
        for (const auto &name : catalogs) {
            QFile catalog(folder.filePath(name));
            QVERIFY(catalog.open(QIODevice::ReadOnly));
            QCOMPARE(catalog.readAll().count("<message>"), qsizetype(english));
        }
    }
};
QTEST_GUILESS_MAIN(DocumentTest)
#include "document_test.moc"
