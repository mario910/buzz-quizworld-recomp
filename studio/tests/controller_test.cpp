#include "host_voice.h"
#include "controller.h"
#include "pack_codec.h"
#include "media_tools.h"
#include "omnivoice.h"
#include "omnivoice_runtime.h"
#include "pack_builder.h"
#include "pack_media.h"
#include "tts.h"
#include <QAbstractItemModelTester>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <QtTest>

class ControllerTest final : public QObject {
    Q_OBJECT
  private slots:
    // Mod refined-media: narration clips out to a folder and back by question id (undoable).
    void exportsAndImportsClipsByQuestionId() {
        StudioController c;
        c.newProject(true, "pl");
        const auto id = c.current()["id"].toString();
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        // A plain 16-bit PCM WAV needs no FFmpeg.
        auto wave = [](const QString &path) {
            QByteArray pcm(1600, '\0');
            QByteArray head("RIFF");
            auto u32 = [&head](quint32 v) { for (int i = 0; i < 4; ++i) head += char((v >> (8 * i)) & 0xFF); };
            auto u16 = [&head](quint16 v) { head += char(v & 0xFF); head += char(v >> 8); };
            u32(36 + pcm.size());
            head += "WAVEfmt ";
            u32(16); u16(1); u16(1); u32(8000); u32(16000); u16(2); u16(16);
            head += "data";
            u32(pcm.size());
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(head + pcm) == head.size() + pcm.size();
        };
        const QDir in(temp.filePath("in"));
        QVERIFY(QDir().mkpath(in.path()));
        QVERIFY(wave(in.filePath("My new take [" + QString(id).replace(' ', '_') + "].wav")));
        QVERIFY(wave(in.filePath("no such question [nothing].wav")));
        const auto imported = c.importClips(in.path(), false);
        QVERIFY2(imported.error.isEmpty(), qPrintable(imported.error));
        QCOMPARE(imported.imported, 1);
        QCOMPARE(imported.unmatched, 1);
        c.select(id);
        QVERIFY(c.current()["speech"].toString().endsWith("].wav"));
        c.undo();
        c.select(id);
        QVERIFY(c.current()["speech"].toString().isEmpty());
        c.redo();
        // The same clip again is "unchanged".
        QCOMPARE(c.importClips(in.path(), false).unchanged, 1);
        const auto out = c.exportClips(temp.filePath("out"), false);
        QVERIFY2(out.error.isEmpty(), qPrintable(out.error));
        QCOMPARE(out.exported, 1);
        QCOMPARE(out.missing, c.totalCount() - 1);
        QFile list(out.list);
        QVERIFY(list.open(QIODevice::ReadOnly));
        QVERIFY(list.readAll().contains("file,status,id,language,question,answers,narration_text"));
        const auto files = QDir(temp.filePath("out")).entryList({"*.wav"});
        QCOMPARE(files.size(), 1);
        QVERIFY(files[0].endsWith("[" + QString(id).replace(' ', '_') + "].wav"));
        // Exported clips come back as the same questions' clips.
        QCOMPARE(c.importClips(temp.filePath("out"), false).imported, 1);
        QVERIFY(wave(in.filePath("custom,track.wav")));
        QFile csv(in.filePath("music-clips.csv"));
        QVERIFY(csv.open(QIODevice::WriteOnly));
        csv.write("file,status,id,language,question\r\n\"custom,track.wav\",exported,\"" +
                  id.toUtf8() + "\",pl,\"two\nlines\"\r\n");
        csv.close();
        QCOMPARE(c.importClips(in.path(), true).imported, 1);
        c.select(id);
        QVERIFY(c.current()["music"].toString().endsWith("custom,track.wav"));
        c.undo();
        c.select(id);
        QVERIFY(c.current()["music"].toString().isEmpty());
        c.setPackLanguage("en");
        c.select(id);
        const auto before = c.current();
        for (const auto &wrong : {c.importClips(in.path(), true), c.importClips(temp.filePath("out"), false)}) {
            QVERIFY(!wrong.error.isEmpty());
            QCOMPARE(wrong.imported, 0);
            QCOMPARE(c.current(), before);
        }
    }
    void initTestCase() {
        QCoreApplication::setOrganizationName("BuzzStudioTests");
        QCoreApplication::setApplicationName("ControllerTests");
        QStandardPaths::setTestModeEnabled(true);
    }
    void bulkAssignmentCanTargetOnlyTheLatestImportAndKeepsSourceSections() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto document = studio::exampleDocument();
        document.questions.resize(1);
        auto &question = document.questions.first();
        question.id = "earlier";
        question.source = "Imported game";
        question.category = "Original section";
        const auto firstPath = temp.filePath("first.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(document, firstPath, &error), qPrintable(error));
        question.id = "latest";
        const auto secondPath = temp.filePath("second.buzz.json");
        QVERIFY2(studio::saveDocument(document, secondPath, &error), qPrintable(error));

        StudioController c;
        c.openFile(QUrl::fromLocalFile(firstPath));
        QTRY_VERIFY(!c.busy());
        c.updateCurrent({{"subject", 199}, {"category", 208}, {"category_name", "Film"}});
        c.openFile(QUrl::fromLocalFile(secondPath), true);
        QTRY_VERIFY(!c.busy());
        QCOMPARE(c.importedSections(false).size(), 1);
        QCOMPARE(c.importedSections(false).first().questions, 2);
        QCOMPARE(c.importedSections(true).first().questions, 1);

        const int subject = c.addPackSubject({{"pl", "Własny temat"}, {"en", "Custom topic"}});
        QVERIFY(subject > 0);
        const int child = c.packCategories().last().toMap()["id"].toInt();
        QCOMPARE(c.assignImportedSection("Imported game", {"Original section"}, subject, child, {}, true), 1);
        c.select("earlier");
        QCOMPARE(c.current()["category"].toInt(), 208);
        c.select("latest");
        QCOMPARE(c.current()["category"].toInt(), child);
        QCOMPARE(c.importedSections(false).first().path, QStringList{"Original section"});
        QCOMPARE(c.assignImportedSection("Imported game", {"Original section"}, subject, child, {}, true), 0);
        c.undo();
        QCOMPARE(c.current()["category"].toInt(), 237);
        c.redo();
        QCOMPARE(c.current()["category"].toInt(), child);
        const auto saved = temp.filePath("saved.buzz.json");
        QVERIFY(c.saveFile(QUrl::fromLocalFile(saved)));
        c.openFile(QUrl::fromLocalFile(saved));
        QTRY_VERIFY(!c.busy());
        QCOMPARE(c.importedSections(false).first().path, QStringList{"Original section"});
        QCOMPARE(c.importedSections(false).first().questions, 2);
    }
    void narrationDoesNotChangeTheQuestionContentType() {
        StudioController controller;
        controller.newProject(true);
        controller.updateCurrent({{"speech", "voice.wav"}});
        controller.setFilter({}, {}, "audio");
        auto *questions = controller.questions();
        QCOMPARE(questions->rowCount(), 1);
        const auto row = questions->index(0, 0);
        QVERIFY(row.data(QuestionModel::Audio).toBool());
        QCOMPARE(row.data(QuestionModel::ContentType).toInt(), int(studio::QuestionContentType::Text));
        controller.updateCurrent({{"music", "clip.wav"}});
        QVERIFY(controller.current()["music"].toString().endsWith("clip.wav"));
        QCOMPARE(controller.musicCount(), 1);
        controller.updateCurrent({{"music", QString()}});
        QCOMPARE(controller.musicCount(), 0);
        controller.updateCurrent({{"image", "picture.png"}});
        QCOMPARE(questions->index(0, 0).data(QuestionModel::ContentType).toInt(), int(studio::QuestionContentType::Picture));
        controller.updateCurrent({{"video", "clip.mp4"}});
        QCOMPARE(questions->index(0, 0).data(QuestionModel::ContentType).toInt(), int(studio::QuestionContentType::Video));
        QVERIFY(questions->index(0, 0).data(QuestionModel::Audio).toBool());

        auto imported = studio::newQuestion();
        imported.speech = "voice.rsf";
        imported.extra["source_media"] = QJsonArray{QJsonObject{{"type", 1}}};
        QCOMPARE(imported.contentType(), studio::QuestionContentType::Text);
        imported.extra["source_media"] = QJsonArray{QJsonObject{{"type", "ps2-picture"}}};
        QCOMPARE(imported.contentType(), studio::QuestionContentType::Picture);
        imported.extra["source_media"] = QJsonArray{QJsonObject{{"type", 2}}};
        QCOMPARE(imported.contentType(), studio::QuestionContentType::Video);
    }
    void reimportRecoversMissingPictureWithoutReplacingEdits() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto makePack = [&](const QString &file, int picture) {
            using namespace studio::pack;
            QVector<RoundQuestion> questions;
            for (int i = 1; i <= 3; ++i)
                questions << RoundQuestion{quint32(i), 0, QString("Question %1?").arg(i), {},
                                           {"A", "B", "C", "D"}, 2, 235, 237, picture};
            const auto round = writeRound("original", "ENG", 100, 1, 1, questions);
            writeArchive(file, {{"ENG/ROUNDS/original.qak", round.little}, {"ENG/ROUNDS/original.hdr", round.header},
                                {"ENG/ROUNDS/original.hst", round.stream}});
        };
        const auto original = temp.filePath("original.pak"), refreshed = temp.filePath("refreshed.pak");
        makePack(original, 0);
        makePack(refreshed, 1);
        const auto custom = temp.filePath("custom.png");
        QImage image(4, 4, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(custom));

        StudioController c;
        c.openFile(QUrl::fromLocalFile(original), false, "en");
        QTRY_COMPARE(c.totalCount(), 3);
        c.select("buzz:1003:100:2");
        c.updateCurrent({{"image", custom}});
        c.select("buzz:1003:100:3");
        c.updateCurrent({{"question", "Edited question?"}});
        QSignalSpy imported(&c, &StudioController::importFinished);
        c.openFile(QUrl::fromLocalFile(refreshed), true, "en");
        QTRY_COMPARE(imported.size(), 1);
        QCOMPARE(c.totalCount(), 3);
        QCOMPARE(c.sourceMediaStatus("en", true).visualRecoverable, 1);
        c.select("buzz:1003:100:1");
        QCOMPARE(c.current()["question"].toString(), QString("Question 1?"));
        c.select("buzz:1003:100:2");
        QCOMPARE(c.current()["image"].toString(), custom);
        c.select("buzz:1003:100:3");
        QCOMPARE(c.current()["question"].toString(), QString("Edited question?"));
        c.undo();
        QCOMPARE(c.sourceMediaStatus("en", true).visualRecoverable, 0);
    }
    void musicFilterAndRecoveryForOneQuestion() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto document = studio::exampleDocument("en");
        auto &question = document.questions.first();
        const auto source = temp.filePath("music.pak");
        const auto clip = QByteArray::fromHex("06000200bb800006000001800000018000000180000001800000000000000000") +
                          QByteArray(384, 'm');
        studio::pack::writeArchive(source, {{studio::pack::musicEntry("ENG", 42), clip}});
        for (int i : {0, 2}) {
            auto &q = document.questions[i];
            auto localized = q.localized();
            localized["source_archive"] = source;
            localized["source_round"] = "ENG/ROUNDS/q_music";
            localized["source_media"] = QJsonArray{QJsonObject{{"type", 1}, {"asset", 42}}};
            q.translations["en"] = localized;
        }
        document.questions[1].speech = "narration.wav";
        QFile file(temp.filePath("music.buzz.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(studio::serialize(document, temp.path())) > 0);
        file.close();

        StudioController controller;
        controller.openFile(QUrl::fromLocalFile(file.fileName()));
        QTRY_COMPARE(controller.totalCount(), document.questions.size());
        QCOMPARE(controller.musicCount(), 2);
        QCOMPARE(controller.audioCount(), 1);
        controller.setFilter({}, {}, "music");
        auto *questions = controller.questions();
        QCOMPARE(questions->rowCount(), 2);
        const auto row = questions->index(0, 0);
        QCOMPARE(row.data(QuestionModel::Uid).toString(), question.id);
        QCOMPARE(row.data(QuestionModel::ContentType).toInt(), int(studio::QuestionContentType::Text));
        QVERIFY(row.data(QuestionModel::Music).toBool());
        QVERIFY(!row.data(QuestionModel::Audio).toBool());
        QSignalSpy recovered(&controller, &StudioController::currentMusicRecovered);
        controller.select(question.id);
        QVERIFY(controller.current()["canRecoverMusic"].toBool());
        controller.recoverCurrentMusic();
        QTRY_COMPARE(recovered.size(), 1);
        QFile recoveredClip(recovered.first().first().toString());
        QVERIFY(recoveredClip.open(QIODevice::ReadOnly));
        QCOMPARE(recoveredClip.readAll(), clip);
        QVERIFY(controller.current()["hasMusicClip"].toBool());
        controller.select(document.questions[2].id);
        QVERIFY(controller.current()["music"].toString().isEmpty());
        controller.undo();
        QCOMPARE(controller.current()["id"].toString(), question.id);
        QVERIFY(!controller.current()["hasMusicClip"].toBool());
    }
    void editsUndoDeleteAndSave() {
        StudioController c;
        QAbstractItemModelTester modelTester(c.questions(),
                                             QAbstractItemModelTester::FailureReportingMode::QtTest);
        c.newProject(true);
        QCOMPARE(c.totalCount(), 5);
        QVERIFY(!c.dirty());
        const auto original = c.current()["question"].toString();
        c.updateCurrent({{"question", "Zmienione pytanie?"}, {"correct_index", 2}});
        QCOMPARE(c.current()["question"].toString(), QString("Zmienione pytanie?"));
        QVERIFY(c.dirty());
        c.undo();
        QCOMPARE(c.current()["question"].toString(), original);
        QVERIFY(!c.dirty());
        c.redo();
        c.duplicateCurrent();
        QCOMPARE(c.totalCount(), 6);
        const auto duplicated = c.current()["id"].toString();
        c.deleteCurrent();
        QCOMPARE(c.totalCount(), 5);
        c.undo();
        QCOMPARE(c.current()["id"].toString(), duplicated);
        QTemporaryDir temp;
        const auto path = temp.path() + "/project.buzz.json";
        QVERIFY(c.saveFile(QUrl::fromLocalFile(path)));
        QVERIFY(!c.dirty());
        auto result = studio::loadDocument(path);
        QVERIFY(result.ok());
        QCOMPARE(result.document.questions.size(), 6);
        QCOMPARE(result.document.questions[1].correct, 2);
    }
#ifdef Q_OS_WIN
    void findsWingetAndFfmpegWithAnUnrefreshedPath() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto restore = qScopeGuard([path = qgetenv("PATH"), localAppData = qgetenv("LOCALAPPDATA")] {
            qputenv("PATH", path);
            qputenv("LOCALAPPDATA", localAppData);
        });
        // The executable names are discoverable, but this test runs neither program.
        const auto winget = temp.filePath("winget.exe");
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), winget));
        const auto links = temp.filePath("Microsoft/WinGet/Links");
        QVERIFY(QDir().mkpath(links));
        const auto ffmpeg = QDir(links).filePath("ffmpeg.exe");
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), ffmpeg));
        qputenv("PATH", QDir::toNativeSeparators(temp.path()).toLocal8Bit());
        qputenv("LOCALAPPDATA", QDir::toNativeSeparators(temp.path()).toLocal8Bit());
        const auto installer = studio::ffmpegInstallation();
        QCOMPARE(installer.program, winget);
        QVERIFY(installer.arguments.contains("Gyan.FFmpeg"));
        QVERIFY(installer.arguments.contains("user"));
        if (!QFileInfo::exists(QDir(QCoreApplication::applicationDirPath()).filePath("ffmpeg.exe")))
            QCOMPARE(studio::findMediaFfmpeg(), ffmpeg);
    }
#endif
    void decodesAllClipsOnceAndUndoesAttachments() {
        const auto ffmpeg = studio::configuredMediaFfmpeg();
        if (ffmpeg.isEmpty())
            QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto mpeg = temp.filePath("sample.mpg");
        studio::pack::runMedia(ffmpeg, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=160x120:rate=25",
                                  "-f", "lavfi", "-i", "sine=frequency=640", "-t", "0.5",
                                  "-c:v", "mpeg1video", "-c:a", "mp2", "-f", "mpeg", mpeg}, nullptr);
        QFile input(mpeg);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QByteArray movie(2048, '\0');
        movie.replace(64, 8, "SDIVIDEO");
        movie += input.readAll();
        studio::pack::patch(movie, 40, 2048, 4, true);
        studio::pack::patch(movie, 48, movie.size(), 4, true);
        const auto pak = temp.filePath("test.pak");
        const QString entry = "ENG/QUESTIONASSETS/VIDEO/1000123.sdi";
        studio::pack::writeArchive(pak, {{entry, movie}});
        const auto file = temp.filePath("test.buzz.json");
        studio::Document doc;
        doc.title = "Clip batch";
        doc.language = "en";
        for (int i = 0; i < 3; ++i) {
            auto q = studio::newQuestion();
            q.id = QString::number(i);
            q.language = "en";
            q.text = QString("Question %1?").arg(i);
            q.answers = QStringList{"A", "B", "C", "D"};
            auto localized = q.localized();
            localized["source_media"] = QJsonArray{QJsonObject{{"type", 2}, {"entry", entry}, {"archive", pak}}};
            q.translations["en"] = localized;
            if (i == 2)
                q.video = mpeg;
            doc.questions << q;
        }
        QString error;
        QVERIFY2(studio::saveDocument(doc, file, &error), qPrintable(error));
        StudioController c;
        c.openFile(QUrl::fromLocalFile(file));
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QSignalSpy progress(&c, &StudioController::sourceMediaProgress);
        QSignalSpy failures(&c, &StudioController::errorOccurred);
        QVERIFY(c.recoverSourceMedia());
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 20000);
        QCOMPARE(failures.size(), 0);
        QCOMPARE(progress.size(), 1);
        c.select("0");
        const auto decoded = c.current()["video"].toString();
        QVERIFY(QFileInfo::exists(decoded));
        c.select("1");
        QCOMPARE(c.current()["video"].toString(), decoded);
        c.select("2");
        QCOMPARE(c.current()["video"].toString(), mpeg);
        QVERIFY(!c.recoverSourceMedia());
        c.undo();
        c.select("0");
        QVERIFY(c.current()["video"].toString().isEmpty());
        c.select("2");
        QCOMPARE(c.current()["video"].toString(), mpeg);
        // Cancel at the start signal, before the worker is scheduled.
        connect(&c, &StudioController::busyChanged, &c, [&c] {
            if (c.sourceMediaRecoveryActive())
                c.cancelSourceMediaRecovery();
        });
        QVERIFY(c.recoverSourceMedia());
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(failures.size(), 0);
        QCOMPARE(progress.size(), 1);
        c.select("0");
        QVERIFY(c.current()["video"].toString().isEmpty());
    }
    void recoversStillsInAnEditedProject() {
        const auto ffmpeg = studio::configuredMediaFfmpeg();
        if (ffmpeg.isEmpty())
            QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto image = temp.filePath("picture.png");
        QImage picture(64, 64, QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(image));
        QFile pictureTemplate(QFINDTESTDATA("fixtures/build-sheet-template.sdi"));
        QVERIFY(pictureTemplate.open(QIODevice::ReadOnly));
        const auto sheet = studio::pack::pictureSheet(pictureTemplate.readAll(), {image}, ffmpeg, nullptr);
        const auto pak = temp.filePath("test.pak");
        studio::pack::writeArchive(pak, {{"ENG/QUESTIONASSETS/VIDEO/PICS001.SDI", sheet}});

        studio::Document doc;
        doc.language = "en";
        for (int id = 0; id < 3; ++id) {
            auto q = studio::newQuestion();
            q.id = QString::number(id);
            q.language = "en";
            q.text = "Question as edited";
            q.answers = QStringList{"A", "B", "C", "D"};
            if (id == 1)
                q.image = image;
            auto variant = q.localized();
            variant["source_archive"] = pak;
            variant["source_round"] = "ENG/ROUNDS/round";
            variant["source_media"] = QJsonArray{QJsonObject{{"type", 3}, {"slot", id == 2 ? 0 : 1}}};
            q.translations["en"] = variant;
            doc.questions << q;
        }
        const auto path = temp.filePath("test.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(doc, path, &error), qPrintable(error));
        StudioController c;
        c.openFile(QUrl::fromLocalFile(path));
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(c.unresolvedMediaQuestions().size(), 2);
        QSignalSpy finished(&c, &StudioController::sourceMediaRecoveryFinished);
        QVERIFY(c.recoverSourceMedia());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        QVERIFY2(finished.first().first().toStringList().isEmpty(),
                 qPrintable(finished.first().first().toStringList().join('\n')));
        QCOMPARE(c.unresolvedMediaQuestions().size(), 1);
        QCOMPARE(c.unresolvedMediaQuestions().first().toMap()["id"].toString(), QString("2"));
        c.select("0");
        QCOMPARE(c.current()["question"].toString(), QString("Question as edited"));
        QVERIFY(QFileInfo::exists(c.current()["image"].toString()));
        c.select("1");
        QCOMPARE(c.current()["image"].toString(), image);
        c.undo();
        QCOMPARE(c.unresolvedMediaQuestions().size(), 2);
    }
    void importsNarrationOnlyForMatchingPromptsWithoutAudio() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto voice = temp.filePath("source.rsf"), replacement = temp.filePath("replacement.rsf");
        for (const auto &path : {voice, replacement}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.write("audio") > 0);
        }
        auto original = studio::exampleDocument();
        original.questions.resize(3);
        auto edited = original;
        edited.questions[1].text += " Edited.";
        edited.questions[2].speech = replacement;
        for (auto &q : original.questions)
            q.speech = voice;
        const auto project = temp.filePath("project.buzz.json"), source = temp.filePath("source.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(edited, project, &error), qPrintable(error));
        QVERIFY2(studio::saveDocument(original, source, &error), qPrintable(error));
        StudioController c;
        c.openFile(QUrl::fromLocalFile(project));
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        c.openFile(QUrl::fromLocalFile(source), true);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        c.select(edited.questions[0].id);
        QCOMPARE(c.current()["speech"].toString(), voice);
        c.select(edited.questions[1].id);
        QVERIFY(c.current()["speech"].toString().isEmpty());
        QCOMPARE(c.current()["question"].toString(), edited.questions[1].text);
        c.select(edited.questions[2].id);
        QCOMPARE(c.current()["speech"].toString(), replacement);
        c.undo();
        c.select(edited.questions[0].id);
        QVERIFY(c.current()["speech"].toString().isEmpty());
    }
    void addingSubjectNeedsSpaceForItsFirstSubcategory() {
        StudioController c;
        c.newProject(false);
        QVariantList list;
        for (int i = 0; i < studio::maxPackCategories - 2; ++i)
            list << QVariantMap{{"id", 10001 + i}, {"parent", i ? 10001 : 0},
                                {"names", QVariantMap{{"pl", QString::number(i)}}}};
        c.setPackCategories(list);
        QCOMPARE(c.packCategories().size(), studio::maxPackCategories - 2);
        QVERIFY(c.addPackSubject({{"pl", "Nowy"}}) > 0);
        QCOMPARE(c.packCategories().size(), studio::maxPackCategories);
        c.undo();
        list << QVariantMap{{"id", 10999}, {"parent", 10001}};
        c.setPackCategories(list);
        QCOMPARE(c.addPackSubject({{"pl", "Za duży"}}), 0);
        QCOMPARE(c.packCategories().size(), studio::maxPackCategories - 1);
    }
    void customCategoriesAreEditedRemovedAndUndone() {
        StudioController c;
        c.newProject(true);
        const int subject = c.addPackSubject({{"pl", QString::fromUtf8("Święta")}});
        QVERIFY(subject >= 10001);
        auto list = c.packCategories();
        QCOMPARE(list.size(), 2);
        const int sub = list[1].toMap()["id"].toInt();
        QCOMPARE(list[1].toMap()["parent"].toInt(), subject);
        c.updateCurrent({{"subject", subject}, {"category", sub}});
        QCOMPARE(c.current()["category"].toInt(), sub);
        // Renaming shows the new name on the question.
        list[0] = QVariantMap{{"id", subject}, {"parent", 0}, {"names", QVariantMap{{"pl", "Boże Narodzenie"}}}};
        c.setPackCategories(list);
        QCOMPARE(c.current()["category_name"].toString(), QString("Boże Narodzenie"));
        // Removing the subject unmaps its questions; undo brings both back.
        c.setPackCategories({});
        QCOMPARE(c.current()["subject"].toInt(), 0);
        QVERIFY(c.packCategories().isEmpty());
        c.undo();
        QCOMPARE(c.current()["subject"].toInt(), subject);
        QCOMPARE(c.packCategories().size(), 2);
        // A subcategory without its subject is refused.
        c.setPackCategories({QVariantMap{{"id", 10050}, {"parent", 10049}, {"names", QVariantMap{{"pl", "x"}}}}});
        QCOMPARE(c.packCategories().size(), 2);
    }
    void failedImportPreservesUnsavedWork() {
        StudioController c;
        c.newProject(true);
        c.updateCurrent({{"question", "Nie zgub tej edycji"}});
        QTemporaryDir temp;
        QFile file(temp.path() + "/bad.json");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{broken");
        file.close();
        QSignalSpy errors(&c, &StudioController::errorOccurred);
        c.openFile(QUrl::fromLocalFile(file.fileName()));
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(errors.count(), 1);
        QCOMPARE(c.totalCount(), 5);
        QCOMPARE(c.current()["question"].toString(), QString("Nie zgub tej edycji"));
        QVERIFY(c.dirty());
    }
    void extraCategoriesFilterAndUndo() {
        StudioController c;
        c.newProject(true);
        const QVariantMap pair{{"subject", 175}, {"category", 224}};
        c.updateCurrent({{"also_in", QVariantList{pair, pair}}});
        QCOMPARE(c.current()["also_in"].toList().size(), 1);
        c.setFilter({}, "Muzyka", {});
        QCOMPARE(c.visibleCount(), 2);
        c.undo();
        QCOMPARE(c.visibleCount(), 1);
        c.redo();
        QCOMPARE(c.visibleCount(), 2);
    }
    void importsMergeByIdentityAndCanBeUndone() {
        StudioController c;
        c.newProject(true);
        auto incoming = studio::exampleDocument();
        incoming.questions[0].id = c.current()["id"].toString();
        QTemporaryDir temp;
        QString error;
        const auto path = temp.path() + "/incoming.json";
        QVERIFY(studio::saveDocument(incoming, path, &error));
        c.openFile(QUrl::fromLocalFile(path), true);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(c.totalCount(), 9);
        QVERIFY(!c.importWarnings().isEmpty());
        c.undo();
        QCOMPARE(c.totalCount(), 5);
        c.redo();
        QCOMPARE(c.totalCount(), 9);
        c.setFilter("Jowisz", {}, {});
        QCOMPARE(c.visibleCount(), 1);
        c.setFilter({}, "Muzyka", {});
        QCOMPARE(c.visibleCount(), 2);
    }
    void speechFailurePreservesExistingOutput() {
        QTemporaryDir temp;
        const auto path = temp.filePath("existing.wav");
        QFile output(path);
        QVERIFY(output.open(QIODevice::WriteOnly));
        output.write("keep existing audio");
        output.close();
        QVERIFY(!studio::synthesizeSpeech("", "pl", 0, path).ok());
        QVERIFY(!studio::synthesizeSpeech("Pytanie?", "", 0, path).ok());
        QVERIFY(!studio::synthesizeSpeech("Pytanie?", "studio-nonexistent-voice", 0, path).ok());
        QVERIFY(output.open(QIODevice::ReadOnly));
        QCOMPARE(output.readAll(), QByteArray("keep existing audio"));
    }
    void omniVoiceProfilesAndMissingCountsFollowQuestionLanguage() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto cleanup = qScopeGuard([] { QSettings().remove("omnivoice"); });
        const auto wav = temp.filePath("game-narration.wav");
        QFile recording(wav);
        QVERIFY(recording.open(QIODevice::WriteOnly));
        QVERIFY(recording.write("reference sample") > 0);
        recording.close();

        auto document = studio::exampleDocument();
        auto &question = document.questions.first();
        question.source = "Buzz! Quiz World";
        question.speech = wav;
        const auto id = question.id;
        const auto project = temp.filePath("source.buzz.json");
        QString saveError;
        QVERIFY2(studio::saveDocument(document, project, &saveError), qPrintable(saveError));
        StudioController c;
        c.openFile(QUrl::fromLocalFile(project));
        QTRY_VERIFY(!c.busy());
        const int missingInPolish = c.missingNarrationCount("pl");
        c.setPackLanguage("en");
        c.select(id);
        c.updateCurrent({{"question", "Which city is the capital?"}});
        QCOMPARE(c.missingNarrationCount("en"), 1);
        QCOMPARE(c.missingNarrationCount("pl"), missingInPolish);
        QCOMPARE(c.missingNarrationCount("hr"), 0);
        QVERIFY(c.omniVoiceQuestion("pl"));
        QCOMPARE(c.omniVoiceQuestion("pl")->speech, wav);
        const auto gameNarrator = c.omniVoiceSourceQuestion("pl");
        QVERIFY(gameNarrator);
        QCOMPARE(studio::omniVoiceReference(*gameNarrator).path, wav);
        QVERIFY(!c.omniVoiceSourceQuestion("en"));

        const auto polish = studio::saveOmniVoiceProfile("pl", {wav, "Pytanie po polsku."});
        const auto english = studio::saveOmniVoiceProfile("en", {wav, "Question in English."});
        QVERIFY(polish.ok() && english.ok());
        QCOMPARE(polish.path, english.path);
        QVERIFY(polish.path != wav && QFileInfo(polish.path).isFile());
        QCOMPARE(studio::omniVoiceProfile("pl").transcript, QString("Pytanie po polsku."));
        QCOMPARE(studio::omniVoiceProfile("en").transcript, QString("Question in English."));
        QVERIFY(!studio::omniVoiceProfile("hr").ready());
        QVERIFY(!c.startOmniVoice("hr", studio::omniVoiceProfile("hr"), StudioController::NarrationScope::Missing));
    }
    void omniVoiceBatchAttachesOnlyMissingTargetLanguage() {
        const auto python = qEnvironmentVariable("BUZZ_TEST_OMNIVOICE_PYTHON");
        const auto reference = QDir::fromNativeSeparators(qEnvironmentVariable("BUZZ_TEST_OMNIVOICE_REFERENCE"));
        if (python.isEmpty() || reference.isEmpty())
            QSKIP("Set OmniVoice Python and reference WAV to exercise the local model.");
        const auto cleanup = qScopeGuard([] { QSettings().remove("omnivoice"); });
        const auto profile = studio::saveOmniVoiceProfile(
            "pl", {reference, "This is a clear sample for testing the quiz narrator. Listen carefully to the next question."});
        QVERIFY2(profile.ok(), qPrintable(profile.error));
        studio::setOmniVoicePython(python);

        StudioController c;
        c.newProject(true);
        const auto id = c.current()["id"].toString();
        c.addQuestion();
        const auto missingId = c.current()["id"].toString();
        c.updateCurrent({{"question", "Ile boków ma sześciokąt?"}, {"tts_text", "Ile boków ma sześciokąt?"}});
        auto *questions = c.questions();
        for (int i = 0; i < questions->rowCount(); ++i) {
            const auto rowId = questions->index(i, 0).data(QuestionModel::Uid).toString();
            if (rowId != missingId) {
                c.select(rowId);
                c.updateCurrent({{"speech", reference}});
            }
        }
        c.setPackLanguage("en");
        c.select(missingId);
        c.updateCurrent({{"question", "How many sides has a hexagon?"}});
        QCOMPARE(c.missingNarrationCount("en"), 1);
        QCOMPARE(c.missingNarrationCount("pl"), 1);

        QSignalSpy done(&c, &StudioController::omniVoiceFinished);
        const auto polishProfile = studio::omniVoiceProfile("pl");
        QVERIFY(c.startOmniVoice("pl", polishProfile, StudioController::NarrationScope::Missing));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 180000);
        const auto result = done.first();
        QVERIFY2(result[4].toStringList().isEmpty(), qPrintable(result[4].toStringList().join('\n')));
        QCOMPARE(result[1].toInt(), 1);
        QCOMPARE(result[2].toInt(), 1);
        QVERIFY(c.current()["speech"].toString().isEmpty());
        QVERIFY(QFileInfo(c.omniVoiceQuestion("pl")->speech).size() > 44);
        QCOMPARE(c.missingNarrationCount("pl"), 0);
        c.undo();
        QCOMPARE(c.missingNarrationCount("pl"), 1);
        c.redo();
        QCOMPARE(c.missingNarrationCount("pl"), 0);
        c.select(id);
        QCOMPARE(c.omniVoiceQuestion("pl")->speech, reference);

        QVERIFY(c.startOmniVoice("pl", polishProfile, StudioController::NarrationScope::Preview, "To jest próbka głosu."));
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 2, 180000);
        const auto preview = done.last();
        QVERIFY2(preview[4].toStringList().isEmpty(), qPrintable(preview[4].toStringList().join('\n')));
        QVERIFY(QFileInfo(preview[0].toString()).size() > 44);
        QVERIFY(QFile::remove(preview[0].toString()));
        QCOMPARE(c.omniVoiceQuestion("pl")->speech, reference);
    }
    void omniVoiceRocmHardwareDetection() {
        using namespace studio::omnivoice;
        QVERIFY(supportsWindowsRadeon("AMD Radeon RX 9070 XT", {}));
        QVERIFY(supportsWindowsRadeon("AMD Radeon PRO W7900 Dual Slot", {}));
        QVERIFY(supportsWindowsRadeon("AMD Radeon(TM) 890M Graphics", "AMD Ryzen AI 9 HX 370"));
        QVERIFY(!supportsWindowsRadeon("AMD Radeon RX 6600 XT", {}));
        QVERIFY(!supportsWindowsRadeon("AMD Radeon RX 7700 XT", "AMD Ryzen 7 7700X"));
        QVERIFY(!supportsWindowsRadeon("AMD Radeon(TM) Graphics", "AMD Ryzen 7 7700X"));
        QVERIFY(supportsLinuxRadeon("vendor_id 4098\ngfx_target_version 120001\n"));
        QVERIFY(supportsLinuxRadeon("gfx_target_version 110000\nvendor_id 4098\n"));
        QVERIFY(!supportsLinuxRadeon("gfx_target_version 103003\nvendor_id 4098\n"));
        QVERIFY(!supportsLinuxRadeon("gfx_target_version 120001\nvendor_id 4318\n"));
        QVERIFY(!supportsLinuxRadeon("vendor_id 4098\ngfx_target_version 0\n"));
    }
    void omniVoiceSetupAndPreparedGame() {
        const auto game = qEnvironmentVariable("BUZZ_TEST_OMNIVOICE_GAME_DIR");
        const auto language = qEnvironmentVariable("BUZZ_TEST_OMNIVOICE_GAME_LANGUAGE");
        if (game.isEmpty() || language.isEmpty())
            QSKIP("Set the prepared game directory and language to exercise OmniVoice setup and game audio.");
        if (qEnvironmentVariableIsSet("BUZZ_TEST_OMNIVOICE_INSTALL_FOR_STUDIO")) {
            QStandardPaths::setTestModeEnabled(false);
            QCoreApplication::setOrganizationName("BuzzRecomp");
            QCoreApplication::setApplicationName("QuestionStudio");
        }
        studio::setGameDirectory(game);
        const auto reset = qScopeGuard([] {
            studio::setGameDirectory({});
            QCoreApplication::setOrganizationName("BuzzStudioTests");
            QCoreApplication::setApplicationName("ControllerTests");
            QStandardPaths::setTestModeEnabled(true);
        });
        const auto profile = studio::omniVoiceInstalledProfile(language);
        QVERIFY(profile.ready());
        qInfo() << "Found prepared game narration:" << QFileInfo(profile.recording).suffix();
        const std::atomic_bool cancel(false);
        const auto progress = [](int stage) { qInfo() << "Setup stage:" << stage; };
        const bool expectFallback = qEnvironmentVariableIsSet("BUZZ_TEST_OMNIVOICE_EXPECT_ROCM_FALLBACK");
        const auto engine = expectFallback
            ? studio::omnivoice::installRuntime(cancel, progress, studio::omnivoice::Backend::Rocm)
            : studio::installOmniVoice(cancel, progress);
        QVERIFY2(engine.ok() && !engine.path.isEmpty(), qPrintable(engine.error));
        QCOMPARE(studio::managedOmniVoicePython(), engine.path);
        qInfo() << "Selected OmniVoice backend:" << studio::managedOmniVoiceBackend();
        if (expectFallback)
            QCOMPARE(studio::managedOmniVoiceBackend(), QString("cpu"));
        const QTemporaryDir output;
        QVERIFY(output.isValid());
        const auto wave = output.filePath("voice.wav");
        const auto ffmpeg = studio::managedMediaFfmpeg();
        QVERIFY(studio::verifyMediaFfmpeg(ffmpeg));
        const auto question = studio::exampleDocument(language).questions.first().text;
        const auto result = studio::generateOmniVoice(engine.path, ffmpeg, language, profile,
                                                       {{question, wave}}, &cancel, {});
        QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join('\n')));
        QCOMPARE(result.written.size(), 1);
        QVERIFY(QFileInfo(wave).size() > 44);
        QVERIFY(!studio::pack::encodeSpeech(wave, ffmpeg, 0, &cancel).isEmpty());
    }
    void generatesWaveWithInstalledLocalVoiceAndSupportsUndo() {
        const auto voices = studio::speechVoices();
        if (voices.isEmpty())
            QSKIP("No local TTS voices installed; provider integration test unavailable.");
        StudioController c;
        c.newProject(true);
        QTemporaryDir temp;
        const auto path = temp.filePath("polskie nagranie.wav");
        QSignalSpy errors(&c, &StudioController::errorOccurred);
        const auto text = QString::fromUtf8("Zażółć gęślą jaźń. Która odpowiedź jest poprawna?");
        c.generateAudio(QUrl::fromLocalFile(path), text, voices[0].toMap()["id"].toString(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 20000);
        QCOMPARE(errors.count(), 0);
        QFile output(path);
        QVERIFY(output.open(QIODevice::ReadOnly));
        QVERIFY(output.size() > 44);
        QCOMPARE(output.read(4), QByteArray("RIFF"));
        output.seek(8);
        QCOMPARE(output.read(4), QByteArray("WAVE"));
        QCOMPARE(c.current()["speech"].toString(), path);
        QCOMPARE(c.current()["tts_text"].toString(), text);
        c.undo();
        QVERIFY(c.current()["speech"].toString().isEmpty());
        c.redo();
        QCOMPARE(c.current()["speech"].toString(), path);
    }
    void switchesProjectLanguageWithoutLosingEditsAndCanUndo() {
        StudioController c;
        c.newProject(true);
        const auto polish = c.current()["question"].toString();
        c.setPackLanguage("en");
        QCOMPARE(c.packLanguage(), QString("en"));
        QVERIFY(c.current()["question"].toString().isEmpty());
        c.updateCurrent({{"question", "My English question"}});
        c.setPackLanguage("pl");
        QCOMPARE(c.current()["question"].toString(), polish);
        c.undo();
        QCOMPARE(c.packLanguage(), QString("en"));
        QCOMPARE(c.current()["question"].toString(), QString("My English question"));
        c.redo();
        QCOMPARE(c.packLanguage(), QString("pl"));
        c.addQuestion();
        QCOMPARE(c.current()["language"].toString(), QString("pl"));
    }
    void editsAvailabilityAndOverridesSharedMediaInTheActiveLanguage() {
        StudioController c;
        c.newProject(false);
        c.addQuestion();
        const auto regional = c.current()["id"].toString();
        c.updateCurrent({{"question", "Wigilia"}});
        c.setQuestionLanguages({"pl"});
        QCOMPARE(c.current()["included_languages"].toStringList(), QStringList{"pl"});

        c.addQuestion();
        const auto common = c.current()["id"].toString();
        QTemporaryDir temp;
        const auto image = temp.filePath("tree.png");
        const auto override = temp.filePath("ornament.png");
        const auto polishSpeech = temp.filePath("voice-pl.wav");
        const auto englishSpeech = temp.filePath("voice-en-US.wav");
        c.updateCurrent({{"image", image}, {"speech", polishSpeech}});
        c.setSharedMedia("image", true);
        c.setPackLanguage("en-US");
        QCOMPARE(c.visibleCount(), 1);
        QCOMPARE(c.current()["id"].toString(), common);
        QCOMPARE(c.current()["image"].toString(), image);
        QVERIFY(c.current()["speech"].toString().isEmpty());
        c.select(regional);
        QCOMPARE(c.current()["id"].toString(), common);
        c.updateCurrent({{"image", override}});
        QCOMPARE(c.current()["image"].toString(), override);
        c.undo();
        QCOMPARE(c.current()["image"].toString(), image);
        c.updateCurrent({{"speech", englishSpeech}});
        c.setPackLanguage("pl");
        QCOMPARE(c.current()["speech"].toString(), polishSpeech);
        c.select(regional);
        QCOMPARE(c.current()["question"].toString(), QString("Wigilia"));
        c.setPackLanguage("en-US");
        QCOMPARE(c.current()["speech"].toString(), englishSpeech);
    }

    void importLanguageProbeCanBeCancelledWithoutChangingProject() {
        StudioController c;
        c.newProject(true);
        QSignalSpy requested(&c, &StudioController::importLanguageRequested);
        const auto path = QFINDTESTDATA("fixtures/native-multilingual.pak");
        c.prepareImport(QUrl::fromLocalFile(path));
        QTRY_COMPARE_WITH_TIMEOUT(requested.count(), 1, 5000);
        QCOMPARE(c.totalCount(), 5);
        c.cancelImport();
        QVERIFY(!c.dirty());
        c.prepareImport(QUrl::fromLocalFile(path));
        QTRY_COMPARE_WITH_TIMEOUT(requested.count(), 2, 5000);
        c.finishImport("en");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(c.totalCount(), 1);
        QCOMPARE(c.packLanguage(), QString("en"));
        QCOMPARE(c.current()["question"].toString(), QString("Which letter comes first?"));
    }
    void mergesLanguagesByIdentityWithoutOverwritingTranslations() {
        StudioController c;
        const auto path = QFINDTESTDATA("fixtures/native-multilingual.pak");
        c.openFile(QUrl::fromLocalFile(path), false, "pl");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        c.updateCurrent({{"question", "Moja polska poprawka"}});
        c.openFile(QUrl::fromLocalFile(path), true, "en");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(c.totalCount(), 1);
        QCOMPARE(c.current()["question"].toString(), QString("Moja polska poprawka"));
        c.setPackLanguage("en");
        QCOMPARE(c.current()["question"].toString(), QString("Which letter comes first?"));
        c.updateCurrent({{"question", "My correction"}});
        c.openFile(QUrl::fromLocalFile(path), true, "en");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(c.current()["question"].toString(), QString("My correction"));
        c.undo(); // A duplicate import leaves the last actual edit at the top of the undo stack.
        QCOMPARE(c.current()["question"].toString(), QString("Which letter comes first?"));
        c.setPackLanguage("pl");
        QCOMPARE(c.current()["question"].toString(), QString("Moja polska poprawka"));
    }
    void exportingNativePkgLeavesSavedModProjectClean() {
        StudioController c;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto old = qgetenv("BUZZ_STUDIO_PKG_KEY_FILE");
        auto restore = qScopeGuard([&] {
            if (old.isNull()) qunsetenv("BUZZ_STUDIO_PKG_KEY_FILE");
            else qputenv("BUZZ_STUDIO_PKG_KEY_FILE", old);
            QSettings().remove("build/savePkg");
        });
        QFile key(tmp.filePath("sample.key"));
        QVERIFY(key.open(QIODevice::WriteOnly));
        QCOMPARE(key.write(QByteArray(16, 0x42)), 16);
        key.close();
        qputenv("BUZZ_STUDIO_PKG_KEY_FILE", key.fileName().toUtf8());
        c.openFile(QUrl::fromLocalFile(QFINDTESTDATA("fixtures/build-source-en.json")));
        QTRY_VERIFY(!c.busy());
        c.updateCurrent({{"round_type", "TopRank"}});
        QVERIFY(c.saveFile(QUrl::fromLocalFile(tmp.filePath("project.buzz.json"))));
        QVERIFY(!c.dirty());
        const auto original = c.current();
        const auto title = c.packTitle();
        const QVariantMap options{{"templatePath", QFINDTESTDATA("fixtures/build-template.pak")},
                                  {"outputDirectory", tmp.filePath("packs")}, {"titleId", "BCES00647"},
                                  {"number", 104}, {"categoryBase", 800}, {"packName", "Console copy"},
                                  {"saveCopy", false}, {"savePkg", true}, {"nativePkg", true}};
        c.buildPack(options, false);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 15000);
        const auto result = c.lastBuild();
        QVERIFY2(result["error"].toString().isEmpty(), qPrintable(result["error"].toString()));
        QVERIFY(result["nativePkg"].toBool());
        const auto loaded = studio::loadDocument(result["pkgPath"].toString(), "en");
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        QCOMPARE(studio::modQuestionCount(loaded.document), 0);
        QVERIFY(!c.dirty());
        QCOMPARE(c.packTitle(), title);
        QCOMPARE(c.current(), original);
        QVERIFY(c.mediaNeeds()["rounds"].toStringList().contains("TopRank"));
    }

    void buildsAndInstallsAsynchronouslyWithBackupAndCancellation() {
        StudioController c;
        QTemporaryDir temp;
        QVERIFY(QDir().mkpath(temp.filePath("runtime/dev_hdd0")));
        c.openFile(QUrl::fromLocalFile(QFINDTESTDATA("fixtures/build-source-en.json")));
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        auto options = c.buildSettings();
        options["templatePath"] = QFINDTESTDATA("fixtures/build-template.pak");
        options["outputDirectory"] = temp.filePath("packs");
        options["runtimeRoot"] = temp.filePath("runtime");
        options["titleId"] = "BCES00647";
        options["automaticNumber"] = false;
        options["number"] = 103;
        options["categoryBase"] = 700;
        QSignalSpy done(&c, &StudioController::packFinished);
        QSignalSpy errors(&c, &StudioController::errorOccurred);
        c.buildPack(options, true);
        QVERIFY(c.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 10000);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(done.count(), 1);
        const auto generated = c.lastBuild()["path"].toString();
        const auto installed = c.lastBuild()["installedPath"].toString();
        QVERIFY(QFileInfo::exists(generated));
        QVERIFY(QFileInfo::exists(installed));
        c.installPack(QUrl::fromLocalFile(generated), temp.filePath("runtime"), "BCES00647");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 10000);
        QCOMPARE(done.count(), 2);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(c.lastBuild()["installedPath"].toString(), installed);
        QVERIFY(c.lastBuild()["backupPath"].toString().isEmpty());

        // Reinstalling identical bytes is a no-op. Only a changed pack needs a backup.
        QFile original(installed);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const auto previous = original.readAll();
        original.close();
        options["packName"] = "Revised quiz";
        c.buildPack(options, true);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 10000);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(done.count(), 3);
        QCOMPARE(c.lastBuild()["installedPath"].toString(), installed);
        QFile backup(c.lastBuild()["backupPath"].toString());
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), previous);
        QVERIFY(original.open(QIODevice::ReadOnly));
        QVERIFY(original.readAll() != previous);
        // Keep the job queued until cancellation; a tiny fixture may otherwise
        // finish before the calling thread gets scheduled again.
        auto *pool = QThreadPool::globalInstance();
        const int previousLimit = pool->maxThreadCount();
        pool->waitForDone();
        pool->setMaxThreadCount(1);
        QSemaphore started, release;
        auto blocker = QtConcurrent::run([&] {
            started.release();
            release.acquire();
        });
        const bool queued = started.tryAcquire(1, 5000);
        if (queued) {
            c.buildPack(options, false);
            c.cancelBuild();
        }
        release.release();
        blocker.waitForFinished();
        pool->setMaxThreadCount(previousLimit);
        QVERIFY(queued);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 10000);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(done.count(), 3);
        QVERIFY(c.lastBuild()["cancelled"].toBool());
        QVERIFY(QFileInfo::exists(installed));
    }
    void fillsAnEmptyTranslationAfterProjectReload() {
        StudioController c;
        const auto path = QFINDTESTDATA("fixtures/native-multilingual.pak");
        c.openFile(QUrl::fromLocalFile(path), false, "en");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        c.setPackLanguage("pl");
        QTemporaryDir temp;
        const auto project = QUrl::fromLocalFile(temp.filePath("missing.buzz.json"));
        QVERIFY(c.saveFile(project));
        c.openFile(project);
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QVERIFY(c.current()["question"].toString().isEmpty());
        c.openFile(QUrl::fromLocalFile(path), true, "pl");
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 5000);
        QCOMPARE(c.totalCount(), 1);
        QCOMPARE(c.current()["question"].toString(), QString::fromUtf8("Która litera jest pierwsza?"));
        c.undo();
        QVERIFY(c.current()["question"].toString().isEmpty());
        c.setPackLanguage("en");
        QCOMPARE(c.current()["question"].toString(), QString("Which letter comes first?"));
    }
    void updatesQuestionPronunciationAcrossLanguagesWithUndoAndProjectLines() {
        StudioController c;
        c.newProject(true, "pl");
        c.updateCurrent({{"question", "Kto napisał Wiedźmina?"}, {"answers", QStringList{"Sapkowski", "Lem", "Zajdel", "Dukaj"}}});
        c.updateQuestionPronunciation("pl", "Kto napisał Wiedź-mina?", {{"Wiedźmina", "Wiedź-mina"}});
        QCOMPARE(c.current()["tts_text"].toString(), QString("Kto napisał Wiedź-mina?"));
        QCOMPARE(c.current()["pronounce"].toMap().value("Wiedźmina").toString(), QString("Wiedź-mina"));

        c.setPackLanguage("el");
        c.updateCurrent({{"question", QString::fromUtf8("Ποιος έγραψε το The Witcher;")},
                         {"answers", QStringList{"a", "b", "c", "d"}}});
        c.setPackLanguage("pl");

        c.updateQuestionPronunciation("el", QString::fromUtf8("Ποιος έγραψε το Γουίτσερ;"),
                                      {{QString::fromUtf8("Witcher"), QString::fromUtf8("Γουίτσερ")}});
        const auto elBeforeUndo = c.hostVoiceQuestion("el");
        QVERIFY(elBeforeUndo.has_value());
        QCOMPARE(elBeforeUndo->ttsText, QString::fromUtf8("Ποιος έγραψε το Γουίτσερ;"));
        QCOMPARE(elBeforeUndo->pronounce.value(QString::fromUtf8("Witcher")).toString(),
                 QString::fromUtf8("Γουίτσερ"));

        c.undo();
        const auto elAfterUndo = c.hostVoiceQuestion("el");
        QVERIFY(elAfterUndo.has_value());
        QVERIFY(elAfterUndo->pronounce.isEmpty());
        c.redo();

        c.setPackLanguage("el");
        QCOMPARE(c.current()["tts_text"].toString(), QString::fromUtf8("Ποιος έγραψε το Γουίτσερ;"));
        QCOMPARE(c.current()["pronounce"].toMap().value(QString::fromUtf8("Witcher")).toString(),
                 QString::fromUtf8("Γουίτσερ"));

        const auto lines = c.hostVoiceProjectLines("pl");
        QVERIFY(!lines.isEmpty());
        QCOMPARE(lines.first().toObject().value("say").toString(), QString("Kto napisał Wiedź-mina?"));
        QCOMPARE(lines.first().toObject().value("pronounce").toObject().value("Wiedźmina").toString(),
                 QString("Wiedź-mina"));

        c.setPackLanguage("pl");
        QCOMPARE(c.current()["pronounce"].toMap().value("Wiedźmina").toString(), QString("Wiedź-mina"));
    }
    void hostVoiceHelpersAndBridgeWorkWithToolkitAndSupportUndo() {
        QSettings().remove("hostVoice");
        const auto cleanup = qScopeGuard([] { QSettings().remove("hostVoice"); });

        QCOMPARE(studio::hostVoice::packLanguageCode("en"), QString("GBR"));
        QCOMPARE(studio::hostVoice::discLanguageCode("en"), QString("INE"));
        QCOMPARE(studio::hostVoice::packLanguageCode("el"), QString("GRC"));
        QCOMPARE(studio::hostVoice::discLanguageCode("el"), QString("GRC"));

        studio::hostVoice::HostVoiceSettings saved;
        saved.modelId = "model:buzz_host_GRC";
        saved.modelDir = "C:/mock/voice_models/buzz_host_GRC";
        saved.reference = "C:/mock/voice_models/buzz_host_GRC/reference.wav";
        saved.device = "cpu";
        saved.verify = false;
        saved.master = false;
        saved.noMiopen = true;
        studio::hostVoice::saveProfile("el", saved);
        const auto loadedProfile = studio::hostVoice::savedProfile("el");
        QCOMPARE(loadedProfile.modelId, saved.modelId);
        QCOMPARE(loadedProfile.device, QString("cpu"));
        QCOMPARE(loadedProfile.verify, false);
        QCOMPARE(loadedProfile.master, false);
        QCOMPARE(loadedProfile.noMiopen, true);

        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QDir tk(temp.filePath("BuzzToolkit"));
        QVERIFY(QDir().mkpath(tk.filePath("voice_trainer")));
        QVERIFY(QDir().mkpath(tk.filePath("voice_models/buzz_host_GRC/t3_lora")));
        QVERIFY(QDir().mkpath(tk.filePath("pronunciation")));

        const auto writeText = [](const QString &path, const QByteArray &content) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(content) == content.size();
        };
        QVERIFY(!studio::hostVoice::isValidToolkitDir(tk.path()));
        QVERIFY(writeText(tk.filePath("buzz_voice.py"), "# mock buzz_voice\n"));
        QVERIFY(writeText(tk.filePath("voice_trainer/__init__.py"), ""));
        QVERIFY(writeText(tk.filePath("voice_trainer/run.py"), "import sys\nprint('mock train ok')\n"));
        QVERIFY(studio::hostVoice::isValidToolkitDir(tk.path()));

        QVERIFY(writeText(tk.filePath("buzz_pronounce.py"),
                          "import os, re, unicodedata\n"
                          "ROOT = os.path.dirname(os.path.abspath(__file__))\n"
                          "FOLDER = os.path.join(ROOT, 'pronunciation')\n"
                          "ISO = {'GBR': 'en', 'INE': 'en', 'GRC': 'el', 'POL': 'pl', 'CZE': 'cs', 'CRO': 'hr'}\n"
                          "_CACHE = {}\n"
                          "def path_for(code):\n"
                          "    return os.path.join(FOLDER, code.upper() + '.txt')\n"
                          "class Rules:\n"
                          "    def __init__(self):\n"
                          "        self.words, self.letters, self.numbers, self.problems, self.files = {}, {}, True, [], []\n"
                          "    def apply_words(self, text):\n"
                          "        for k, v in self.words.items():\n"
                          "            text = re.sub(r'(?<!\\w)' + re.escape(k) + r'(?!\\w)', v, text, flags=re.I)\n"
                          "        return text\n"
                          "    def apply_letters(self, text):\n"
                          "        for k, v in self.letters.items():\n"
                          "            text = text.replace(k, v)\n"
                          "        return text\n"
                          "    def numbers_on(self, iso):\n"
                          "        return self.numbers\n"
                          "    def count(self):\n"
                          "        return len(self.words) + len(self.letters)\n"
                          "def rules(iso):\n"
                          "    r = Rules()\n"
                          "    for code, code_iso in ISO.items():\n"
                          "        if code_iso == iso:\n"
                          "            p = path_for(code)\n"
                          "            if os.path.isfile(p):\n"
                          "                sec = 'words'\n"
                          "                for n, raw in enumerate(open(p, encoding='utf-8-sig'), 1):\n"
                          "                    line = raw.split('#', 1)[0].strip()\n"
                          "                    if not line: continue\n"
                          "                    if line.lower() in ('[words]', '[letters]'): sec = line[1:-1].lower(); continue\n"
                          "                    if '=' not in line: r.problems.append(f'line {n}: missing ='); continue\n"
                          "                    k, v = (s.strip() for s in line.split('=', 1))\n"
                          "                    if k.lower() == 'numbers': r.numbers = (v.lower() == 'words'); continue\n"
                          "                    (r.words if sec == 'words' else r.letters)[k] = v\n"
                          "    return r\n"));
        QVERIFY(writeText(tk.filePath("buzz_numbers.py"),
                          "def spell_numbers(text, iso):\n"
                          "    return text.replace('2024', 'two thousand twenty four')\n"));
        QVERIFY(writeText(tk.filePath("buzz_respell.py"),
                          "RESPELL = {'cs': 'pl', 'hr': 'pl'}\n"
                          "def respell(text, iso):\n"
                          "    return text\n"
                          "def prepare(text, iso):\n"
                          "    import buzz_pronounce, buzz_numbers\n"
                          "    r = buzz_pronounce.rules(iso)\n"
                          "    t = r.apply_words(text)\n"
                          "    if r.numbers_on(iso): t = buzz_numbers.spell_numbers(t, iso)\n"
                          "    return r.apply_letters(t), RESPELL.get(iso, iso)\n"));
        QVERIFY(writeText(tk.filePath("voice_trainer/data.py"),
                          "def pick_device():\n"
                          "    return 'cpu'\n"));
        QVERIFY(writeText(tk.filePath("buzz_tts_clone.py"),
                          "class _Model:\n"
                          "    sr = 24000\n"
                          "    def prepare_conditionals(self, ref, exaggeration=0.5):\n"
                          "        self.ref = ref\n"
                          "def load(model_dir=None, device=None, lang=None):\n"
                          "    return _Model()\n"
                          "def generate(model, text, opts, take=0):\n"
                          "    return [0.0, 0.1, -0.1, 0.0] * 100\n"));
        QVERIFY(writeText(tk.filePath("voice_trainer/report.py"),
                          "def pack_lines(lang):\n"
                          "    return ['base line'], 1\n"
                          "def build(model_dir):\n"
                          "    return 'VOICE REPORT\\n' + model_dir\n"));
        QVERIFY(writeText(tk.filePath("voice_trainer/say.py"),
                          "def real_clips(work, text, n=3):\n"
                          "    return []\n"));
        QVERIFY(writeText(tk.filePath("voice_trainer/gpu_check.py"),
                          "def gpu():\n    return 0\n"
                          "def cpu():\n    return 0\n"));

        // Write a tiny valid reference WAV and model metadata.
        {
            QFile ref(tk.filePath("voice_models/buzz_host_GRC/reference.wav"));
            QVERIFY(ref.open(QIODevice::WriteOnly));
            QByteArray wav(44 + 64, '\0');
            wav.replace(0, 4, "RIFF");
            wav.replace(8, 4, "WAVE");
            QVERIFY(ref.write(wav) == wav.size());
        }
        QVERIFY(writeText(tk.filePath("voice_models/buzz_host_GRC/s3gen_flow.pt"), "stub"));
        QVERIFY(writeText(tk.filePath("voice_models/buzz_host_GRC/info.json"), "{\"lang\": \"GRC\"}"));
        QVERIFY(writeText(tk.filePath("pronunciation/GRC.txt"), "numbers = words\n[words]\nZeus = Zyoos\n[letters]\n"));

        const auto py = studio::hostVoice::anyPython(tk.path());
        if (py.isEmpty())
            QSKIP("No Python interpreter available for bridge test.");

        QVERIFY(!studio::hostVoice::listVoices(tk.path(), "el").error.isEmpty());
        QVERIFY(studio::hostVoice::trustPair(tk.path(), py));
        QVERIFY(!studio::hostVoice::isTrustedPair(tk.path(), QCoreApplication::applicationFilePath()));
        const auto cat = studio::hostVoice::listVoices(tk.path(), "el");
        QVERIFY2(cat.error.isEmpty(), qPrintable(cat.error));
        QCOMPARE(cat.lang, QString("GRC"));
        QCOMPARE(cat.voices.size(), 1);
        QCOMPARE(cat.voices.first().id, QString("model:buzz_host_GRC"));
        QVERIFY(cat.voices.first().trained);
        QVERIFY(cat.voices.first().hasLora);

        const auto prev = studio::hostVoice::previewPronunciation(
            tk.path(), "el", "Zeus in 2024", QJsonObject{{"missingWord", "foo"}}, {});
        QVERIFY2(prev.error.isEmpty(), qPrintable(prev.error));
        QCOMPARE(prev.prepared, QString("Zyoos in two thousand twenty four"));
        QCOMPARE(prev.unmatched, QStringList{"missingWord"});

        const auto savedPron = studio::hostVoice::savePronunciationFile(
            tk.path(), "el", "numbers = digits\n[words]\nZeus = Dias\n");
        QVERIFY2(savedPron.error.isEmpty(), qPrintable(savedPron.error));
        QCOMPARE(savedPron.numbers, QString("digits"));
        QCOMPARE(savedPron.count, 1);

        const auto rep = studio::hostVoice::buildReport(
            tk.path(), "el", tk.filePath("voice_models/buzz_host_GRC"), {}, QJsonArray{"Extra Studio line"});
        QVERIFY2(rep.ok(), qPrintable(rep.error));
        QVERIFY(rep.text.contains("VOICE REPORT"));

        StudioController c;
        c.newProject(true, "el");
        c.updateCurrent({{"question", "Zeus 2024"}, {"answers", QStringList{"a", "b", "c", "d"}}});
        studio::hostVoice::HostVoiceSettings synthSettings;
        synthSettings.modelId = cat.voices.first().id;
        synthSettings.modelDir = cat.voices.first().modelDir;
        synthSettings.reference = cat.voices.first().reference;
        synthSettings.device = "cpu";
        synthSettings.verify = false;
        synthSettings.master = false;

        QSignalSpy finished(&c, &StudioController::hostVoiceFinished);
        QVERIFY(c.startHostVoice(tk.path(), py, "el", synthSettings, StudioController::NarrationScope::Question,
                                 QString("Zeus override"), QJsonObject{{"override", "oh-ver-ride"}}));
        QTRY_VERIFY_WITH_TIMEOUT(!c.busy(), 10000);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.first().at(1).toInt(), 1);
        QCOMPARE(finished.first().at(2).toInt(), 1);
        QVERIFY(finished.first().at(4).toStringList().isEmpty());
        const auto generatedSpeech = c.current()["speech"].toString();
        QVERIFY(QFileInfo(generatedSpeech).size() > 44);
        QCOMPARE(c.current()["tts_text"].toString(), QString("Zeus override"));
        QCOMPARE(c.current()["pronounce"].toMap().value("override").toString(), QString("oh-ver-ride"));

        c.undo();
        QVERIFY(c.current()["speech"].toString().isEmpty());
        c.redo();
        QCOMPARE(c.current()["speech"].toString(), generatedSpeech);
    }
};
QTEST_GUILESS_MAIN(ControllerTest)
#include "controller_test.moc"
