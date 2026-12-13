#include "pack_builder.h"
#include "mods.h"
#include "classic_round.h"
#include "classic_media.h"
#include "media_tools.h"
#include "buzz_import.h"
#include "disc_image.h"
#include "languages.h"
#include "pack_codec.h"
#include "ps3_source.h"
#include "psp_media.h"
#include "ps2_media.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <future>
#include <utility>

namespace studio {
using namespace pack;
namespace {
QString directoryName(int number) { return QString("PACK%1").arg(number, 4, 10, QLatin1Char('0')); }
QString internalName(int number, const QString &name) { return QString("p%1_%2").arg(number).arg(name); }
// "OwnA", "OwnB", … "OwnAA": letters only, as round file names keep only letters.
QString customInternalName(int id) {
    QString letters;
    for (int n = id - firstCustomCategory; n > 0; n /= 26) {
        --n;
        letters.prepend(QChar('A' + n % 26));
    }
    return "Own" + letters;
}
int slotPreference(const QString &slot, const QString &contentCode) {
    const auto code = languageCode(slot);
    if (code == contentCode)
        return 3;
    const auto base = code.section('-', 0, 0);
    if (base == contentCode.section('-', 0, 0))
        return 2;
    return base == "en" ? 1 : 0;
}
QString languageFolder(const Archive &archive, const QString &code) {
    QString result;
    int best = -1;
    for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it) {
        const auto folder = it.key().section('/', 0, 0);
        if (folder.size() != 3 || it.key() != folder + "/SCRIPTS/GENERATED/questioncategories.clu")
            continue;
        const auto preference = slotPreference(folder, code);
        if (preference > best) {
            result = folder;
            best = preference;
        }
    }
    if (result.isEmpty())
        fail(QCoreApplication::translate("PackBuilder", "To nie jest obsługiwany szablon Quiz World PACK0100."));
    return result;
}
QString digestFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        fail(file.errorString());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        fail(file.errorString());
    return QString::fromLatin1(hash.result().toHex());
}
void atomicCopy(const QString &source, const QString &destination, const QString &expectedHash = {},
                const std::atomic_bool *cancel = nullptr) {
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly))
        fail(in.errorString());
    QSaveFile out(destination);
    if (!out.open(QIODevice::WriteOnly))
        fail(out.errorString());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!in.atEnd()) {
        checkCancelled(cancel);
        const auto block = in.read(1024 * 1024);
        if (block.isEmpty() && in.error() != QFileDevice::NoError)
            fail(in.errorString());
        hash.addData(block);
        if (out.write(block) != block.size())
            fail(out.errorString());
    }
    if (!expectedHash.isEmpty() && QString::fromLatin1(hash.result().toHex()) != expectedHash)
        fail(QCoreApplication::translate("PackBuilder", "Plik paczki zmienił się podczas kopiowania."));
    checkCancelled(cancel);
    if (!out.commit())
        fail(out.errorString());
}
Qt::CaseSensitivity pathCase() {
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}
bool inside(const QString &root, const QString &path) {
    return path.compare(root, pathCase()) == 0 ||
           path.startsWith(root.endsWith('/') ? root : root + "/", pathCase());
}
QString checkedPath(const QString &root, const QString &path) {
    auto current = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QStringList suffix;
    const auto requested = QDir::fromNativeSeparators(current);
    while (!QFileInfo::exists(current)) {
        suffix.prepend(QFileInfo(current).fileName());
        const auto parent = QFileInfo(current).absolutePath();
        if (parent == current)
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawna ścieżka instalacji."));
        current = parent;
    }
    current = QFileInfo(current).canonicalFilePath();
    for (const auto &part : suffix)
        current = QDir(current).filePath(part);
    current = QDir::fromNativeSeparators(QDir::cleanPath(current));
    if (!inside(root, current))
        fail(QCoreApplication::translate(
            "PackBuilder", "Ścieżka instalacji wychodzi poza wybrany katalog runtime (łącze symboliczne)."));
    if (current.compare(requested, pathCase()) != 0)
        fail(QCoreApplication::translate("PackBuilder", "Katalog paczki nie może być łączem symbolicznym."));
    return current;
}
QVector<Category> validatedCategories(Archive &archive, const QString &language) {
    auto categories = readCategories(archive.read(language + "/SCRIPTS/GENERATED/questioncategories.clu"));
    QSet<int> ids;
    QSet<QString> names;
    for (const auto &c : categories) {
        if (c.id < 1 || c.id > 999 || ids.contains(c.id) || names.contains(c.name))
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawne lub powtórzone kategorie paczki."));
        ids.insert(c.id);
        names.insert(c.name);
    }
    for (const auto &c : categories)
        if (c.parent && !ids.contains(c.parent))
            fail(QCoreApplication::translate("PackBuilder",
                                             "Kategoria wskazuje niezarejestrowanego rodzica."));
    return categories;
}
void validateFile(Archive &archive, const QString &name, const QByteArray &bytes, const QString &language,
                  int number) {
    if (!name.startsWith(language + "/"))
        return;
    // Lua source scripts (round types added by Studio) are compiled by the title.
    if (name.endsWith(".clu") && bytes.startsWith("\x1bLua") && writeLua(readLua(bytes)) != bytes)
        fail(QCoreApplication::translate("PackBuilder", "Walidacja skryptu CLU nie powiodła się."));
    if (name.endsWith(".sdi"))
        validateSdi(bytes);
    if (name.endsWith(".rsf") && name.contains("/SPEECH/"))
        validateRsfSpeech(bytes);
    if (name.endsWith(".rsf") && name.contains("/MUSIC/STREAMED/") && !isStreamedMusic(bytes))
        fail(QCoreApplication::translate("PackBuilder", "Plik klipu muzycznego RSF jest uszkodzony."));
    if (!name.endsWith(".qak"))
        return;
    QMap<QString, int> pictureCounts;
    if (u16(bytes, 18) != number || bytes.mid(0x174, 3) != language.toLatin1())
        fail(QCoreApplication::translate("PackBuilder", "Niepoprawny numer paczki w bazie pytań."));
    if (swapRound(bytes) != archive.read(name.left(name.size() - 4) + ".kaq"))
        fail(QCoreApplication::translate("PackBuilder", "Niepoprawna para baz QAK/KAQ."));
    const auto table = u32(bytes, 12), sections = u32(bytes, 8);
    for (quint32 i = 0; i < sections; ++i) {
        const auto row = table + i * 8, offset = u32(bytes, row);
        const auto count = u16(bytes, row + 4);
        const auto kind = quint8(bytes[row + 6]);
        if (kind == 3) {
            check(bytes, offset, quint64(count) * 8);
            for (int j = 0; j < count; ++j) {
                const auto file = language + "/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/" +
                                  QString::number(6000000000ll + u32(bytes, offset + j * 8)) + ".rsf";
                if (!archive.entries.contains(file))
                    fail(QCoreApplication::translate("PackBuilder",
                                                     "Brak nagrania wskazanego przez pytanie."));
            }
        }
        if (kind == 0) {
            check(bytes, offset, quint64(count) * 16);
            for (int j = 0; j < count; ++j) {
                const auto p = offset + j * 16;
                const int type = quint8(bytes[p + 12]);
                const auto file = type == 1 ? musicEntry(language, u32(bytes, p + 4))
                    : language + "/QUESTIONASSETS/VIDEO/" + (type == 3 ? QString("pics001.sdi")
                              : QString::number(1000000ll + u32(bytes, p + 4)) + ".sdi");
                if (!archive.entries.contains(file))
                    fail(QCoreApplication::translate("PackBuilder", "Brak mediów wskazanych przez pytanie."));
                if (type == 3) {
                    if (!pictureCounts.contains(file))
                        pictureCounts[file] = u32(archive.read(file), 52, true);
                    const auto slot = u16(bytes, p + 10);
                    if (!slot || slot >= pictureCounts[file])
                        fail(QCoreApplication::translate("PackBuilder",
                                                         "Brak mediów wskazanych przez pytanie."));
                }
            }
        }
    }
}
bool missingBuildLanguage(const Question &q) {
    if (!q.text.trimmed().isEmpty() || !q.speech.isEmpty() || !q.image.isEmpty() || !q.video.isEmpty() || !q.music.isEmpty() ||
        !q.ttsText.isEmpty() || q.hasUnresolvedSourceMedia())
        return false;
    for (const auto &a : q.answers)
        if (!a.trimmed().isEmpty())
            return false;
    return true;
}
QString buildContentProblem(const Question &question) {
    const auto problems = question.problems();
    if (!problems.isEmpty())
        return problems.join(' ');
    const auto text = QStringList{question.text, question.topic} + question.answers;
    if (std::any_of(text.cbegin(), text.cend(), [](const QString &line) {
            return std::any_of(line.cbegin(), line.cend(), unsupportedPackCharacter);
        }))
        return QCoreApplication::translate("PackBuilder", "Tekst zawiera znak nieobsługiwany przez grę (np. emoji).");
    return {};
}
void validateGenerated(const QString &path, const QString &language, const QVector<Question> &source,
                       const QMap<QString, quint32> &ids, int expectedPack, const std::atomic_bool *cancel) {
    Archive archive(path);
    const auto categories = validatedCategories(archive, language);
    for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it) {
        checkCancelled(cancel);
        const auto bytes = archive.read(it.key()); // Full ZIP CRC validation before publishing/installing.
        validateFile(archive, it.key(), bytes, language, expectedPack);
    }
    const auto imported = importBuzz(path, languageCode(language), false);
    if (!imported.ok() || imported.document.questions.size() != source.size())
        fail(QCoreApplication::translate("PackBuilder", "Walidacja zapisanej paczki nie powiodła się: ") +
             imported.error);
    QMap<quint32, Question> byId;
    for (const auto &q : imported.document.questions)
        byId[q.extra["source_question_id"].toDouble()] = q;
    for (const auto &q : source) {
        const auto actual = byId.value(ids.value(q.id));
        QStringList expected;
        int expectedMask = 0, actualMask = 0;
        const auto order = q.writtenAnswerOrder();
        for (int i = 0; i < 4; ++i) {
            // Picture answers are media rows; the import leaves their texts empty.
            expected << (q.pictureAnswers() ? QString() : q.answers[order[i]]);
            if (q.isCorrect(order[i]))
                expectedMask |= 1 << i;
            if (actual.isCorrect(i))
                actualMask |= 1 << i;
        }
        if (actual.text != q.text || actual.answers.size() != 4 || actual.answers != expected ||
            actual.difficulty != q.difficulty || actualMask != expectedMask ||
            actual.classicRound() != q.classicRound() || actual.pictureAnswers() != q.pictureAnswers() ||
            actual.allThatApply() != q.allThatApply() ||
            (q.classicRound() == "FactOrFiction" &&
             actual.extra.value("explanation").toString() != q.extra.value("explanation").toString()))
            fail(QCoreApplication::translate("PackBuilder",
                                             "Treść lub poprawna odpowiedź zmieniła się podczas zapisu."));
        if (!q.music.isEmpty() && actual.sourceMusic().isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "W zapisanym pytaniu brakuje odwołania do klipu muzycznego."));
    }
    Q_UNUSED(categories);
}
enum class RoundKind { Ordinary, AllThatApply, PictureAnswers, TopRank, FactOrFiction, HigherLower };
const QMap<RoundKind, QString> classicNames{{RoundKind::TopRank, "TopRank"},
                                            {RoundKind::FactOrFiction, "FactOrFiction"},
                                            {RoundKind::HigherLower, "HigherLower"}};
RoundKind kindOf(const Question &q) {
    if (!q.classicRound().isEmpty())
        return classicNames.key(q.classicRound());
    return q.pictureAnswers()    ? RoundKind::PictureAnswers
           : q.allThatApply() ? RoundKind::AllThatApply
                                 : RoundKind::Ordinary;
}
// Question files of one subject; an empty name means none of that kind.
struct RoundFiles {
    QString ordinary, allThatApply, pictureAnswers;
    QMap<QString, QString> classic;
};
// Round types added by a pack. Quiz World keeps the Quiz TV "all that apply"
// scripts but registers no such type; the picture-answer Point Stealer round
// comes from the user's Quiz TV copy under its own script names.
const QString AllThatApplyType = QStringLiteral("AllThatApply");
const QString PictureAnswersType = QStringLiteral("PointStealer");
const QString PictureRoundStart = QStringLiteral("BuzzQtvPointStealerRoundStart");
const QString PictureRound = QStringLiteral("BuzzQtvPointStealerRound");
const QString PictureRoundWrapper = QStringLiteral("BuzzPointStealerRoundStart");
// The overview frame of a picture-answer question: its four pictures in a 2x2 grid.
void answerOverview(const QStringList &paths, const QString &output) {
    QImage canvas(640, 360, QImage::Format_RGB32);
    canvas.fill(Qt::black);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int i = 0; i < 4; ++i) {
        QImageReader reader(paths[i]);
        reader.setAutoTransform(true);
        const auto image = reader.read();
        if (image.isNull())
            fail(QCoreApplication::translate("PackBuilder", "Nie można odczytać obrazka: ") + paths[i]);
        const QRect cell((i % 2) * 320 + 2, (i / 2) * 180 + 2, 316, 176);
        const auto scaled = image.scaled(cell.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawImage(cell.x() + (cell.width() - scaled.width()) / 2,
                          cell.y() + (cell.height() - scaled.height()) / 2, scaled);
    }
    painter.end();
    if (!canvas.save(output, "PNG"))
        fail(QCoreApplication::translate("PackBuilder", "Nie można zapisać obrazu roboczego."));
}
// Quiz TV's Point Stealer round scripts (bytecode from the user's copy), renamed
// so they never replace a Quiz World script of the same name.
QMap<QString, QByteArray> pointStealerScripts(const QString &source) {
    if (source.isEmpty())
        fail(QCoreApplication::translate(
            "PackBuilder",
            "Pytania z obrazkami w odpowiedziach potrzebują skryptów rundy z Twojej kopii Buzz! Quiz TV. "
            "Wskaż obraz płyty, rozpakowaną płytę lub plik GAME/GLOBALSCRIPTS.PAK."));
    QByteArray bytes;
    const QString inside = "PS3_GAME/USRDIR/GAME/GLOBALSCRIPTS.PAK";
    if (QFileInfo(source).isDir()) {
        QFile file(QDir(source).filePath(inside));
        if (!file.open(QIODevice::ReadOnly))
            fail(QCoreApplication::translate("PackBuilder", "Nie znaleziono pliku %1 w kopii Buzz! Quiz TV.")
                     .arg(inside));
        bytes = file.readAll();
    } else if (DiscImage::isDiscImage(source)) {
        DiscImage disc(source);
        if (!disc.contains(inside))
            fail(QCoreApplication::translate("PackBuilder", "Nie znaleziono pliku %1 w kopii Buzz! Quiz TV.")
                     .arg(inside));
        bytes = disc.read(inside);
    } else {
        QFile file(source);
        if (!file.open(QIODevice::ReadOnly))
            fail(file.errorString());
        bytes = file.readAll();
    }
    Archive archive(bytes);
    QMap<QString, QByteArray> out;
    const QMap<QString, QString> names{{"pointstealerroundstart.clu", PictureRoundStart.toLower() + ".clu"},
                                       {"pointstealerround.clu", PictureRound.toLower() + ".clu"}};
    for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it) {
        const auto leaf = it.key().section('/', -1).toLower();
        if (!names.contains(leaf) || !it.key().contains("/SCRIPTS/", Qt::CaseInsensitive))
            continue;
        auto proto = readLua(archive.read(it.key()));
        replaceConstants(proto, {{"PointStealerRound", PictureRound}, {"PrintRoundScores", "RoundEnd"}}, -1, -1);
        out[names[leaf]] = writeLua(proto);
    }
    if (out.size() != 2)
        fail(QCoreApplication::translate("PackBuilder",
                                         "Wskazana kopia nie zawiera skryptów rundy Point Stealer z Buzz! Quiz TV."));
    return out;
}
QByteArray movieHeaderSource(Archive &archive, const QString &language, std::atomic_bool *cancel, bool required = true) {
    const auto prefix = language + "/QUESTIONASSETS/VIDEO/";
    QByteArray movieTemplate;
    for (auto it = archive.entries.lowerBound(prefix);
         it != archive.entries.cend() && it.key().startsWith(prefix); ++it) {
        checkCancelled(cancel);
        if (!it.key().endsWith(".sdi") || !it.key().at(prefix.size()).isDigit())
            continue;
        auto sourceMovie = archive.read(it.key());
        if (isMovieTemplate(sourceMovie)) {
            movieTemplate = std::move(sourceMovie);
            break;
        }
    }
    if (required && movieTemplate.isEmpty())
        fail(QCoreApplication::translate(
            "PackBuilder", "Wybrany szablon Quiz World nie zawiera zgodnego nagłówka filmu SDI."));
    return movieTemplate;
}
QByteArray quizTvTheme(const RoundFiles &f) {
    const auto subject = f.ordinary.section('_', 1);
    return subject == "music" ? "music"
                           : subject == "sport" ? "sports"
                           : subject == "movies" || subject == "tv" ? "TVCinema"
                           : subject == "leisure" ? "Lifestyle" : "Knowledge";
}

// Read individual entries from the disc/PAK, not the entire language archive
// (POL.PAK alone is nearly 1 GB). Only copy known round presentation assets.
int copyQuizTvRoundMedia(ArchiveWriter &writer, QString source, const QString &language, const QString &contentCode,
                         bool multiple, bool pictures, const QString &ffmpeg, std::atomic_bool *cancel,
                         Archive &archive, const QMap<int, RoundFiles> &files) {
    if (!multiple && !pictures)
        return 0;
    if (QFileInfo(source).isDir())
        source = QDir(source).filePath("PS3_GAME/PARAM.SFO");
    else if (QFileInfo(source).fileName().compare("GLOBALSCRIPTS.PAK", Qt::CaseInsensitive) == 0)
        source = QFileInfo(source).dir().absoluteFilePath("../../PARAM.SFO");
    auto candidates = mediaLanguageFolders(contentCode);
    if (languageCode(language) == contentCode) {
        candidates.removeAll(language);
        candidates.prepend(language);
    }
    QString sourceLanguage;
    auto sourcePak = ps3::openGameLanguageArchive(source, candidates, sourceLanguage);
    if (!sourcePak)
        fail(QStringLiteral("--quiztv-round-media: no Quiz TV recording for %1 (GAME: %2).")
                 .arg(contentCode, candidates.join(", ")));
    const QString bed = "global/audio/music/streamed/bqc-roundbumper.rsf";
    QSet<QString> wanted{bed};
    QMap<QString, QString> voices;
    QMap<QString, QByteArray> audio;
    QMap<QString, QString> films;
    QList<QByteArray> themes{"Default"};
    for (const auto &file : files) {
        const auto theme = quizTvTheme(file);
        if (!themes.contains(theme))
            themes.append(theme);
    }
    for (const QString &suffix : {QStringLiteral("ATA"), QStringLiteral("PS")}) {
        if (suffix == "ATA" ? !multiple : !pictures)
            continue;
        voices[suffix] = language.toLower() + "/audio/commentary/ondemand/" +
                         (suffix == "ATA" ? "90239450000.rsf" : "90239190000.rsf");
        wanted.insert(voices[suffix]);
        for (const auto *theme : {"Default", "Knowledge", "Lifestyle", "Music", "Sports", "TVCinema"})
            wanted.insert(QString("%1/VIDEO/BQC-RB_%2_%3.sdi").arg(language, theme, suffix).toLower());
        wanted.insert(QString("Global/Audio/MUSIC/STREAMED/BQC-BL_%1.rsf").arg(suffix).toLower());
    }
    if (multiple)
        wanted.insert("global/audio/music/streamed/bqc-bl_ata_clock.rsf");
    int copied = 0;
    for (auto it = sourcePak->entries.cbegin(); it != sourcePak->entries.cend(); ++it) {
        auto target = it.key();
        if (target.startsWith(sourceLanguage + "/", Qt::CaseInsensitive))
            target.replace(0, sourceLanguage.size(), language);
        const auto key = target.toLower();
        if (!wanted.remove(key))
            continue;
        checkCancelled(cancel);
        const auto data = sourcePak->read(it.key());
        if (key == bed || voices.values().contains(key))
            audio.insert(key, data);
        if (key.endsWith(".sdi"))
            films.insert(key, it.key());
        writer.add(target, data);
        ++copied;
    }
    if (!wanted.isEmpty())
        fail(QStringLiteral("--quiztv-round-media: missing %1").arg(QStringList(wanted.values()).join(", ")));
    const auto model = movieHeaderSource(archive, language, cancel);
    for (auto it = voices.cbegin(); it != voices.cend(); ++it) {
        const auto adx = quizTvIntroMusic(audio[bed], audio[it.value()], ffmpeg, cancel);
        for (const auto &theme : themes) {
            checkCancelled(cancel);
            const auto tail = QString("_%1_%2.sdi").arg(QString::fromLatin1(theme), it.key());
            const auto prefix = language + "/VIDEO/BQC-";
            const auto film = sourcePak->read(films.value((prefix + "RB" + tail).toLower()));
            writer.add(prefix + "MX" + tail, quizTvMovie(film, adx, model, ffmpeg, cancel));
        }
    }
    return copied;
}
// Lua source run at registration: registers the extra round types and adds them
// to the pack game plan. Fixed text, no project data.
QByteArray routeManifest(const QString &dir, const QMap<int, RoundFiles> &files) {
    QString lua = "BuzzPackRoundFiles = BuzzPackRoundFiles or {}\n";
    for (const auto &f : files) {
        lua += QStringLiteral("BuzzPackRoundFiles['%1'] = {").arg((dir + "/" + f.ordinary).toLower());
        if (!f.allThatApply.isEmpty())
            lua += QStringLiteral("AllThatApply='%1',").arg(f.allThatApply);
        if (!f.pictureAnswers.isEmpty())
            lua += QStringLiteral("PointStealer='%1',").arg(f.pictureAnswers);
        for (auto it = f.classic.begin(); it != f.classic.end(); ++it)
            lua += QStringLiteral("%1='%2',").arg(it.key(), it.value());
        lua += "}\n";
    }
    return lua.toUtf8();
}
const QStringList mixedPhaseOne{"Eliminator", "BoilingPoint", "PieFight", "FastestFingerFirst"};
const QStringList mixedPhaseTwo{"PassTheBomb", "PointStealerMix", "FastestFingerFirst", "TriggerFinger"};
QByteArray roundTypesScript(int number, bool allThatApply, bool pictureAnswers, bool multiEverywhere,
                           bool picturesEverywhere, bool roundMedia, const QMap<QString, int> &classic, int subjects,
                           const QMap<QString, ClassicMedia> &media) {
    QString lua = QStringLiteral(
        "-- Buzz! Question Studio: round types for questions Quiz World's own plans lack.\n"
        "IncludeScript('RoundThemeNames')\n");
    // AddRoundType(id, name, display key, intro id, start script, question plan,
    // answer order, scoring, judgement, mode, theme tune, music loop, speech,
    // then the numeric tail of a comparable Quiz World type). Ids 20 and 21
    // follow the title's 19 types.
    if (allThatApply)
        lua += QStringLiteral(
            "AddRoundType(20, 'AllThatApply', 'BC%2_AllThatApply', 10, 'BuzzAllThatApplyRoundStart',\n"
            "  'RoundPlanNonAsset', 'AnswerOrderRANDOM', 'PointsBased', 'AllThatApply', 'Normal',\n"
            "  %1, 'MusicStartAllBP',\n"
            "  '802442203', 8, 0, 1, 0, 2, 1, 2)\n")
                   .arg(roundMedia ? "'BQC-BL_ATA'" : "RoundThemeTuneNames.AllThatApply or RoundThemeTuneNames.BoilingPoint").arg(number);
    if (pictureAnswers)
        // Numeric argument 16 is the minimum contestant count (round type
        // offset 0xec in EU 1.02). The stock Mix requires three. Our picture
        // round can steal from one rival; with 3 the planner drops this slot
        // entirely from an otherwise valid two-buzzer match.
        lua += QStringLiteral(
            "AddRoundType(21, 'PointStealer', 'BC%3_PointStealer', 27, '%1',\n"
            "  'RoundPlanNonAsset', 'AnswerOrderUNSHUFFLED', 'PointsBased', 'PointStealer', 'Normal',\n"
            "  %2, 'MusicStartPS', '802442209', 8, 0, 2, 0, 2, 1, 3)\n")
                   .arg(PictureRoundWrapper, roundMedia ? "'BQC-BL_PS'" : "RoundThemeTuneNames.PointStealer").arg(number);
    QStringList fixed, optional;
    int id = 21;
    for (const auto &name : classicNames) {
        ++id;
        if (!classic.contains(name))
            continue;
        lua += QStringLiteral(
            "AddRoundType(%1, '%2', 'BC%7_%2', 17, 'BuzzClassic%2',\n"
            "  '%3', '%4', 'PointsBased', 'Normal', 'Normal',\n"
            "  %6, 'Music-Loop-PB', '802442208', %5, 0, 2, 0, 2, 1, 2)\n")
                   .arg(id).arg(name, name == "HigherLower" ? "RoundPlanPreferAssets" : "RoundPlanNonAsset",
                                name == "TopRank" ? "AnswerOrderRANDOM" : "AnswerOrderUNSHUFFLED")
                   .arg(name == "HigherLower" ? 8 : 6)
                   .arg(media.value(name).loop.isEmpty() ? "RoundThemeTuneNames.PointBuilder" :
                        "'" + media.value(name).loop + "'").arg(number);
        (classic.value(name) == subjects ? fixed : optional) << name;
    }
    // Keep the retail six-round structure without redefining the shared DLC
    // design. Reserve a slot only if every subject can supply that format;
    // otherwise leave it in the corresponding pool of phased candidates.
    const auto phase = [](const QStringList &types, const QString &extra) {
        QString out;
        for (const auto &type : types)
            out += QStringLiteral("AddGamePlanDesignPhasedRound('%1')\n").arg(type);
        if (!extra.isEmpty())
            out += QStringLiteral("AddGamePlanDesignPhasedRound('%1')\n").arg(extra);
        return out;
    };
    lua += QStringLiteral("CreateGamePlanDesign('GAMEPLAN_BUZZ_QTV_%1')\nAddGamePlanDesignChoice('SUBJECT')\n"
                          "CreateGamePlanPhaseSet(1)\n").arg(number);
    lua += phase(mixedPhaseOne + optional,
                 allThatApply && !multiEverywhere ? AllThatApplyType : QString());
    lua += QStringLiteral("CreateGamePlanPhaseSet(2)\n");
    lua += phase(mixedPhaseTwo,
                 pictureAnswers && !picturesEverywhere ? PictureAnswersType : QString());
    lua += "AddGamePlanDesignRound('PointBuilder', 0)\n";
    QStringList roundSlots{"", multiEverywhere ? AllThatApplyType : QString(),
                      multiEverywhere ? QString("TriggerFinger") : QString(),
                      picturesEverywhere ? PictureAnswersType : QString()};
    for (int i : {0, 2, 1, 3})
        if (!fixed.isEmpty() && (roundSlots[i].isEmpty() || roundSlots[i] == "TriggerFinger"))
            roundSlots[i] = fixed.takeFirst();
    roundSlots += fixed;
    for (int i = 0; i < roundSlots.size(); ++i)
        lua += roundSlots[i].isEmpty() ? QStringLiteral("AddGamePlanDesignPhase(%1, 0)\n").arg(i < 2 ? 1 : 2)
                                  : QStringLiteral("AddGamePlanDesignRound('%1', 0)\n").arg(roundSlots[i]);
    lua += QStringLiteral("AddGamePlanDesignRound('FinalCountdown', 3)\nSaveGamePlanDesign()\n");
    return lua.toUtf8();
}
// Keep the subject-specific movie for audio and the non-native video path.
QByteArray quizTvIntro(const QByteArray &suffix, const QMap<int, RoundFiles> &files, int number, bool media, const QString &movie) {
    QByteArray lua = "local themes = {\n";
    for (const auto &f : files) {
        const auto theme = quizTvTheme(f);
        for (const auto &file : {f.ordinary, f.allThatApply, f.pictureAnswers})
            if (!file.isEmpty())
                lua += "  ['" + file.toLatin1() + "'] = '" + theme + "',\n";
    }
    lua += "}\nlocal suffix = '" + suffix + "'\nlocal withMedia = " +
           (media ? "true" : "false") + "\nlocal titleKey = 'BC" + QByteArray::number(number) + "_" +
           (suffix == "ATA" ? AllThatApplyType : PictureAnswersType).toLatin1() + "'\n";
    lua += "local ownMovie = '" + movie.toLatin1() + "'\n";
    return lua + roundBumperScript + R"lua(
local function playQuizTvIntro()
  local multiple = suffix == 'ATA'
  local round = multiple and 'AllThatApply' or 'PointStealer'
  local studio = multiple and 'BoilingPoint' or 'PointStealerMix'
  local movie = ownMovie or ''
  if withMedia and Video and Video.SetScreensToFmv and Video.SetScreensToOff and
     Video.OpenStreamLocalised and Video.PlayStream and Video.CloseStream and
     Video.IsStreamDisplaying and Video.IsStreamPlaying and Video.IsStreamErrored then
    local file = GetCurrentRoundPackageInfo and GetCurrentRoundPackageInfo(1)
    local theme = themes[string.lower(file or '')] or 'Default'
    movie = 'BQC-MX_' .. theme .. '_' .. suffix .. '.sdi'
  end
  local title = Text and Text.GetTextFromNamedString(titleKey)
  return playBumper(studio,round,titleKey,title,movie)
end
local originalIntro = DoRoundIntroduction
if originalIntro then
  DoRoundIntroduction = function(name, ...)
    DoRoundIntroduction = originalIntro
    if not (DoBriefRoundIntroduction and ResumePauseMenuOverUnsafePeriod and playQuizTvIntro()) then
      return originalIntro(name, ...)
    end
    GLOBAL_RoundName = name
    ResumePauseMenuOverUnsafePeriod()
    DoBriefRoundIntroduction()
    CameraAngles.InitCameraAngles()
  end
end
)lua";
}
// Quiz World's theme, studio lighting and round bumper tables are keyed by round
// type and know no Quiz TV types; the title stops on a missing entry. This adds
// aliases to comparable Quiz World rounds, also after a round reloads them.
QByteArray roundTableAliases(const QVector<QPair<QString, QString>> &aliases,
                            const QByteArray &extraAliases = {}) {
    QByteArray lua =
        "local function alias(t, to, from)\n"
        "  if type(t) == 'table' and t[to] == nil and t[from] ~= nil then t[to] = t[from] end\n"
        "end\n"
        "function BuzzAliasRoundTables()\n";
    for (const auto &[type, like] : aliases) {
        const auto pair = QStringLiteral("'%1', '%2'").arg(type, like).toUtf8();
        const auto intro = QStringLiteral("'%1Intro', '%2Intro'").arg(type, like).toUtf8();
        lua += "  if SetTheme then alias(SetTheme.Resources, " + pair + ") end\n"
               "  if Mix_Studio_Lighting then\n"
               "    alias(Mix_Studio_Lighting.CutsceneNames, " + pair + ")\n"
               "    alias(Mix_Studio_Lighting.CutsceneNames, " + intro + ")\n"
               "  end\n"
               "  if RoundBumperOverlays then alias(RoundBumperOverlays.Rounds, " + pair + ") end\n";
    }
    lua += extraAliases;
    lua += "end\n"
           "BuzzAliasRoundTables()\n"
           "if not BuzzIncludeHooked then\n"
           "  BuzzIncludeHooked = true\n"
           "  local include = IncludeScript\n"
           "  IncludeScript = function(name, ...)\n"
           "    local results = {include(name, ...)}\n"
           "    BuzzAliasRoundTables()\n"
           "    return unpack(results)\n"
           "  end\n"
           "end\n";
    return lua;
}
// Start script of the all-that-apply round: Quiz World still ships the Quiz TV
// round (AllThatApplyRoundStart/AllThatApplyRound); this supplies the helpers it
// calls that Quiz World dropped, then hands over to it.
QByteArray allThatApplyStartScript(const QByteArray &intro) {
    // QuizSupportCode_Wait creates a new Wait table on load. Install the alias
    // after every include, including nested ones, just like the round tables.
    return roundTableAliases({{AllThatApplyType, "BoilingPoint"}},
                             "  alias(Wait, 'ForJudgementEnd_DisplayingTimesForTopRank', "
                             "'ForJudgementEnd_DisplayingAnsweredContestantViewportsAndTimes')\n"
                             R"lua(
  -- The old reveal gates its scoring on animated mini-answer icons. A QW
  -- avatar with no icons can still have a valid native buzzer selection.
  local ui = UI_AvatarInterface
  if ui and ui.DoCumulativeScoringOnMultipleAnswers and
      ui.DoCumulativeScoringOnMultipleAnswers ~= BuzzScoringReveal then
    local reveal = ui.DoCumulativeScoringOnMultipleAnswers
    BuzzScoringReveal = function(...)
      local counts = {}
      for i = 1, GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
        if not HasContestantLeftGame(i) then
          local count = 0
          for j = 1, GetNumberOfAnswers() do
            if DidContestantPickAnswerButtonX(i, j) then count = count + 1 end
          end
          counts[i] = count
        end
      end
      -- Keep the original reveal, avatar update and running-total commit
      -- together. SetContestantIterationScore ADDS to the round total:
      -- writing a "corrected" score after the reveal can award it twice.
      local gave = ContestantGaveAnswer
      local icons = AvatarInteraction.GetNumberOfMiniAnswers
      ContestantGaveAnswer = function(i) return (counts[i] or 0) > 0 or gave(i) end
      AvatarInteraction.GetNumberOfMiniAnswers = function(i)
        return math.max(counts[i] or 0, icons(i))
      end
      reveal(...)
      AvatarInteraction.GetNumberOfMiniAnswers = icons
      ContestantGaveAnswer = gave
    end
    ui.DoCumulativeScoringOnMultipleAnswers = BuzzScoringReveal
  end
)lua") + intro +
           QByteArrayLiteral(
               "if AmDoingSofaVsSofaGame == nil then AmDoingSofaVsSofaGame = function() return false end end\n"
               "if CurrentRoundMayContainAssets == nil then CurrentRoundMayContainAssets = function() return false end end\n"
               "IncludeScript('QuizSupportCode_Wait')\n"
               "IncludeScript('AllThatApplyRoundStart')\n");
}
QByteArray pictureRoundStartScript(const QByteArray &movie) {
    // Original Quiz TV choreography expects the old studio and speech helper.
    // A ripple returns a duration, not a boolean: the round uses it in timers.
    return roundTableAliases({{PictureAnswersType, "PointStealerMix"}}, R"lua(
  alias(CameraAngles, 'StaticAssetCameras', 'SetAssetCameras')
  alias(CameraAngles, 'AnimateAssetCameras', 'SetAssetCameras')
  alias(AssetPresentation, 'StartClockTickingIfNonAudioContainingAsset', 'StartClockTicking')
  -- Quiz TV requests a steal via the SECOND argument of ShowResultsScreen.
  -- Quiz World ignores it; its own Point Stealer calls the interface directly.
  if ShowResultsScreen and ShowResultsScreen ~= BuzzPictureResults then
    local results = ShowResultsScreen
    BuzzPictureResults = function(show, steal)
      if steal then
        if not PointStealer then IncludeScript('QuizSupportCode_PointStealer') end
        local thief = GetActiveContestantIndex()
        DisableTauntingForAllContestants()
        -- Native judgement transfers the points. Use QW's choice UI but not
        -- its full Mix-round results choreography on the Quiz TV scene.
        PointStealer.DoPointStealingInterfaceFlashFloorLightInSeatOrder(thief)
        PointStealer.DisplayQuestionBarWithPointStealingText(thief)
        PointStealer.RunPointStealingJudgement(GetContestantSeatIndex(thief), nil)
        PointStealer.HideQuestionBarWithPointStealingText()
        -- Judgement changes the native totals, not the text on the avatar
        -- panels. Refresh from those totals; never apply a second score delta.
        UI_AvatarInterface.SynchronizeAllScores()
        for i=1,GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
          if i ~= thief then PointStealer.turnOffSpecificRiserFloor(i) end
        end
        EnableTauntingForAllContestants()
        ReAnalyseIterationForComments()
      end
      return results(show)
    end
    ShowResultsScreen = BuzzPictureResults
  end
  -- QW has SetNextFrame but not Quiz TV's manual buffer-swap API.
  -- Defer each requested frame until the same callback that switches
  -- the buzzer judgement. A cancelled flip must not reveal the next answer.
  if Video and Video.SetNextFrame and not Video.EnableManualFlip then
    local seek, pending = Video.SetNextFrame, {}
    Video.EnableManualFlip = function(stream) pending[stream] = false end
    Video.SetNextFrame = function(stream, frame)
      if pending[stream] ~= nil then pending[stream] = frame else seek(stream, frame) end
    end
    Video.DoManualFlip = function(stream)
      local frame = pending[stream]
      pending[stream] = nil
      if frame then seek(stream, frame) end
    end
    Video.DoManualFlipWithoutBufferSwap = function(stream) pending[stream] = nil end
  end
)lua") + movie + R"lua(
local function noop() end
Cleanup = Cleanup or noop
DotMatrixBoards = DotMatrixBoards or {}
DotMatrixBoards.TurnOnQuestionMarks = DotMatrixBoards.TurnOnQuestionMarks or noop
DotMatrixBoards.TurnOnStars = DotMatrixBoards.TurnOnStars or noop
StartQuick360RippleOfMiddleScreens = StartQuick360RippleOfMiddleScreens or function() return 0 end
ResetPointStealingCommentaryStats = ResetPointStealingCommentaryStats or noop
LoadQuestionSpeechIntoSlot3 = LoadQuestionSpeechIntoSlot3 or function()
  return LoadQuestionSpeech()
end
OpenFixedSpeechIntoSpecificSlot = OpenFixedSpeechIntoSpecificSlot or function(_, speechId)
  return OpenFixedSpeech(speechId)
end
)lua" + "IncludeScript('" + PictureRoundStart.toUtf8() + "')\nlocal intro = startScript\n"
       + "IncludeScript('" + PictureRound.toUtf8() + "')\nlocal play = startScript\n" + R"lua(
-- The two retail entry points only create a coroutine and assign it to
-- coroutineScript. Run their bodies on ONE title-owned coroutine: a DLC
-- IncludeScript resolves the imported code, whereas a native follow-on
-- lookup can leave the previous pack coroutine in place. Do not change
-- coroutine.create on the shared standard library or across a yield.
local function body(entry)
  local env = getfenv(entry)
  local factory = setmetatable({coroutine = {create = function(fn) return fn end}}, {__index = env})
  setfenv(entry, factory)
  local ok, err = pcall(entry)
  setfenv(entry, env)
  if not ok then error(err) end
  return setfenv(assert(factory.coroutineScript), env)
end
startScript = function()
  local introduction, questionLoop = body(intro), body(play)
  coroutineScript = coroutine.create(function()
    introduction()
    -- The imported start passes nil for Quiz World's asset-stage flag.
    -- The steal camera expects the rotated stage, including the lit podiums.
    Mix_Studio.RotateStageForAssets()
    questionLoop()
    Host.DisableIdling()
    Host.SetToDefaultPosition()
    Mix_Studio.RotatePodiumsToFaceAudience()
    Host.RotateStageOut()
    CameraAngles.ReturnFromAssetCamera()
  end)
end
)lua";
}
QVector<Call> roundSetup(int number, const QString &dir, const QMap<QString, QString> &games,
                         const QVector<QPair<QString, RoundFiles>> &categories, const RoundPlans &plans,
                         bool mixedDesign, const QStringList &modRounds) {
    const QMap<QString, QString> kinds{
        {"1p", "1PPACKSPECIFIC"}, {"4p", "4PPACKSPECIFIC"}, {"8p", "8PPACKSPECIFIC"}};
    const QMap<QString, QString> maxPlayers{
        {"1p", "Max1Player"}, {"4p", "Max4Players"}, {"8p", "Max8Players"}};
    const QMap<QString, QString> channels{{"Music", "Music"},
                                          {"Movies", "TVCinema"},
                                          {"TV", "TVCinema"},
                                          {"Sport", "Sport"},
                                          {"Leisure", "Lifestyle"}};
    QVector<Call> calls;
    int i = 0;
    for (const auto &mode : {QString("1p"), QString("4p"), QString("8p")})
        calls << Call{{"AddGame"},
                      {games[mode], number * 1000 + i++, kinds[mode], maxPlayers[mode], 0, -1, 1, 0, 4}};
    for (const auto &mode : {QString("1p"), QString("4p"), QString("8p")})
        for (const auto &round : plans[mode]) {
            // Zero lets Quiz World use the round's rules. Keep the stock pack finale's explicit limit.
            const int count = round.questionCount > 0 ? round.questionCount : (round.type == "FinalCountdown" ? 8 : 0);
            calls << Call{{"AddGamePlanRounds"}, {games[mode], round.type, count}};
        }
    int roundId = number * 1000 + 300;
    for (const auto &category : categories)
        for (const auto &mode : {QString("1p"), QString("4p"), QString("8p")}) {
            QSet<QString> seen;
            const auto channel = channels.value(category.first, "Knowledge");
            const auto name = internalName(number, category.first);
            auto registerOrdinary = [&](const QString &type) {
                if (seen.contains(type))
                    return;
                seen.insert(type);
                calls << Call{{"AddRoundNew"}, {roundId++, games[mode], channel, type, name, dir,
                                                category.second.ordinary}};
            };
            for (const auto &round : plans[mode])
                registerOrdinary(round.type);
            if (mixedDesign && mode == "4p") {
                // The named pack uses its own design, not the editable plan.
                // Every phase candidate needs a ticket for this subject.
                for (const auto &type : modRounds) registerOrdinary(type);
                registerOrdinary("PointBuilder");
                registerOrdinary("FinalCountdown");
                for (const auto &type : mixedPhaseOne) registerOrdinary(type);
                for (const auto &type : mixedPhaseTwo) registerOrdinary(type);
            }
            // The extra round types join the four-player pack plan only.
            if (mode != "4p")
                continue;
            const auto &classic = category.second.classic;
            for (auto it = classic.begin(); it != classic.end(); ++it)
                calls << Call{{"AddRoundNew"}, {roundId++, games[mode], channel, it.key(), name, dir, it.value()}};
            if (!category.second.allThatApply.isEmpty())
                calls << Call{{"AddRoundNew"}, {roundId++, games[mode], channel, AllThatApplyType, name, dir,
                                                category.second.allThatApply}};
            if (!category.second.pictureAnswers.isEmpty())
                calls << Call{{"AddRoundNew"}, {roundId++, games[mode], channel, PictureAnswersType, name, dir,
                                                category.second.pictureAnswers}};
        }
    return calls;
}
QString &configuredGameDirectory() {
    static QString value;
    return value;
}
// BuzzSetup's dist/runtime holds EBOOT.elf and the disc; the game creates
// dev_hdd0 on its first start.
bool preparedRuntime(const QDir &runtime) {
    return QFileInfo(runtime.filePath("EBOOT.elf")).isFile() && QDir(runtime.filePath("disc/PS3_GAME")).exists();
}
bool usableRuntime(const QDir &runtime) {
    return QDir(runtime.filePath("dev_hdd0")).exists() || preparedRuntime(runtime);
}
bool isSupportedTitleId(const QString &titleId) {
    static const QSet<QString> titleIds{"BCES00647", "BCES00644", "BCES00645", "BCUS98209"};
    return titleIds.contains(titleId);
}
} // namespace
QString templateGameLanguage(const QString &path, const QString &contentLanguage) {
    if (QFileInfo(path).isFile()) {
        try {
            return languageCode(languageFolder(Archive(path), languageCode(contentLanguage)));
        } catch (const std::runtime_error &) {
            // The builder reports the specific archive error when the user builds.
        }
    }
    return {};
}
QVariantMap BuildResult::map() const {
    return {{"error", error},
            {"path", path},
            {"installedPath", installedPath},
            {"backupPath", backupPath},
            {"language", language},
            {"sha256", sha256},
            {"number", number},
            {"questions", questions},
            {"skipped", skipped},
            {"excluded", excluded},
            {"rounds", rounds},
            {"categories", categories},
            {"pictures", pictures},
            {"movies", movies},
            {"quizTvRoundMediaFiles", quizTvRoundMediaFiles},
            {"cancelled", cancelled}};
}
QString preflightBuildProblem(const Question &question) {
    if (const auto problem = buildContentProblem(question); !problem.isEmpty())
        return problem;
    // The source keys can be resolved against a Quiz World template during the build.
    const bool allowsFallback = !question.extra["category_override"].toBool();
    const bool lacksSubject = question.subjectId <= 0 &&
                              (!allowsFallback || question.extra["source_subject_key"].toString().isEmpty());
    const bool lacksCategory = question.categoryId <= 0 &&
                               (!allowsFallback || question.extra["source_category_key"].toString().isEmpty());
    return lacksSubject || lacksCategory
               ? QCoreApplication::translate("PackBuilder", "Wybierz kategorię i podkategorię dla tego pytania.")
               : QString();
}

BuildReadiness checkBuildReadiness(const Document &document) {
    BuildReadiness result;
    const auto language = languageCode(document.language);
    QSet<QString> identities;
    for (auto question : document.questions) {
        question.switchLanguage(language);
        if (missingBuildLanguage(question)) {
            ++result.missingLanguage;
            continue;
        }
        const auto reason = identities.contains(question.id)
                                ? QCoreApplication::translate("PackBuilder", "Powtórzony identyfikator pytania: ") + question.id
                                : preflightBuildProblem(question);
        if (!reason.isEmpty()) {
            result.issues << BuildQuestionIssue{question.id, question.text, reason};
            continue;
        }
        identities.insert(question.id);
        ++result.ready;
    }
    return result;
}

BuildResult buildPack(const BuildRequest &request, const Progress &progress,
                      std::atomic_bool *externalCancel) {
    BuildResult result;
    result.number = request.number;
    std::atomic_bool localCancel{false};
    auto *cancel = externalCancel ? externalCancel : &localCancel;
    auto report = [&](int percent, const QString &message) {
        if (progress)
            progress(percent, message);
    };
    auto exclude = [&](const Question &question, const QString &reason) {
        if (!request.skipInvalid)
            fail(QCoreApplication::translate("PackBuilder", "Pytanie %1: %2").arg(question.id, reason));
        result.excluded << QVariantMap{{"id", question.id}, {"text", question.text}, {"reason", reason}};
    };
    auto requireQuestions = [&](const QVector<Question> &questions) {
        if (!questions.isEmpty())
            return;
        if (!result.excluded.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Żadne pytanie nie jest gotowe do zbudowania paczki."));
        fail(QCoreApplication::translate("PackBuilder", "Brak pytań w wybranym języku do zbudowania."));
    };
    try {
        checkCancelled(cancel);
        report(1, QCoreApplication::translate("PackBuilder", "Sprawdzanie projektu i szablonu…"));
        if (request.number < 101 || request.number > 9999 || request.categoryBase < 500 ||
            request.categoryBase > 999)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Numer własnej paczki: 101–9999; baza kategorii: 500–999."));
        if (request.outputDirectory.isEmpty() || request.templatePath.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Wybierz szablon gry i katalog wyjściowy."));
        Archive archive(request.templatePath);
        const auto code = languageCode(request.document.language);
        if (code.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawny język projektu."));
        const auto language = languageFolder(archive, code);
        result.language = language;
        const auto gen = language + "/SCRIPTS/GENERATED";
        const auto sourceCategories = validatedCategories(archive, language);
        QMap<int, Category> cats;
        QMap<QString, int> keys;
        QSet<QString> templateNames;
        for (const auto &c : sourceCategories) {
            cats[c.id] = c;
            keys[c.key] = c.id;
            templateNames.insert(c.name);
        }
        // The project's own categories: ASCII internal names, display names in NAMEDTEXT.
        for (const auto &own : request.document.categories) {
            Category c;
            c.id = own.id;
            c.parent = own.parent;
            c.pack = request.number;
            c.round = 1000 + own.id; // After the template's subjects.
            c.name = customInternalName(own.id);
            c.key = QString("CAT_PK%1_OWN%2").arg(request.number).arg(own.id - firstCustomCategory);
            if (!isCustomCategory(own.id) || templateNames.contains(c.name) ||
                (own.parent && !request.document.customCategory(own.parent)))
                fail(QCoreApplication::translate("PackBuilder", "Niepoprawne lub powtórzone kategorie paczki."));
            cats[c.id] = c;
        }
        auto info = readLua(archive.read(gen + "/addpackinfo.clu"));
        const auto dir = directoryName(request.number);
        QMap<QString, QString> games{{"1p", QString("p%1PackGame1p").arg(request.number)},
                                     {"4p", QString("p%1PackGame4p").arg(request.number)},
                                     {"8p", QString("p%1PackGame8p").arg(request.number)}};
        QVector<Question> questions;
        QSet<QString> identities;
        for (auto q : request.document.questions) {
            checkCancelled(cancel);
            q.switchLanguage(code);
            if (missingBuildLanguage(q)) {
                ++result.skipped;
                continue;
            }
            if (identities.contains(q.id)) {
                exclude(q, QCoreApplication::translate("PackBuilder", "Powtórzony identyfikator pytania: ") + q.id);
                continue;
            }
            if (!q.extra["category_override"].toBool()) {
                if (!cats.contains(q.subjectId) || cats[q.subjectId].parent)
                    q.subjectId = keys.value(q.extra["source_subject_key"].toString());
                if (!cats.contains(q.categoryId) || cats[q.categoryId].parent != q.subjectId)
                    q.categoryId = keys.value(q.extra["source_category_key"].toString());
            }
            if (const auto problem = buildContentProblem(q); !problem.isEmpty()) {
                exclude(q, problem);
                continue;
            }
            if (!cats.contains(q.subjectId) || cats[q.subjectId].parent || !cats.contains(q.categoryId) ||
                cats[q.categoryId].parent != q.subjectId) {
                exclude(q, QCoreApplication::translate(
                    "PackBuilder", "Pytanie %1 wymaga mapowania kategorii na wybrany szablon Quiz World.").arg(q.id));
                continue;
            }
            identities.insert(q.id);
            questions << q;
        }
        requireQuestions(questions);

        const auto ffmpeg = request.ffmpeg.isEmpty() ? defaultFfmpeg() : request.ffmpeg;
        const double gain = request.document.packExtra["speech_gain_db"].toDouble(0);
        if (!std::isfinite(gain) || gain < -24 || gain > 24)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Wzmocnienie nagrań musi mieścić się w zakresie −24…24 dB."));
        report(5, QCoreApplication::translate("PackBuilder", "Kodowanie nagrań…"));
        recoverClassicNarrations(questions, cancel);
        const auto sourceNarrationErrors = recoverPspNarrationsForBuild(questions, cancel);
        if (!sourceNarrationErrors.isEmpty()) {
            questions.removeIf([&](const Question &q) {
                const auto error = sourceNarrationErrors.constFind(q.id);
                if (error == sourceNarrationErrors.constEnd())
                    return false;
                exclude(q, *error);
                return true;
            });
            requireQuestions(questions);
        }
        const auto pending = std::as_const(questions).constData();
        const int questionCount = questions.size();
        std::vector<QByteArray> audio(questionCount);
        std::vector<QString> audioErrors(questionCount);
        std::atomic_int nextJob{0}, done{0};
        std::atomic_bool stopJobs{false};
        const int workers = std::min(questionCount, std::clamp(QThread::idealThreadCount() - 1, 1, 8));
        std::vector<std::future<void>> tasks;
        for (int w = 0; w < workers; ++w)
            tasks.push_back(std::async(std::launch::async, [&] {
                while (!cancel->load() && !stopJobs.load()) {
                    const int i = nextJob.fetch_add(1);
                    if (i >= questionCount)
                        return;
                    try {
                        if (!pending[i].speech.isEmpty())
                            audio[i] = encodeSpeech(pending[i].speech, ffmpeg, gain, cancel);
                    } catch (const MediaEnvironmentError &) {
                        stopJobs.store(true);
                        throw;
                    } catch (const std::runtime_error &e) {
                        checkCancelled(cancel);
                        audioErrors[i] = QString::fromUtf8(e.what());
                        if (!request.skipInvalid)
                            stopJobs.store(true);
                    }
                    const int complete = done.fetch_add(1) + 1;
                    report(5 + 55 * complete / questionCount,
                           QCoreApplication::translate("PackBuilder", "Nagrania: %1 / %2")
                               .arg(complete).arg(questionCount));
                }
            }));
        for (auto &task : tasks)
            task.get();
        checkCancelled(cancel);
        QHash<QString, QByteArray> audioById;
        QVector<Question> withAudio;
        for (int i = 0; i < questionCount; ++i) {
            if (!audioErrors[i].isEmpty()) {
                exclude(questions[i], audioErrors[i]);
                continue;
            }
            if (!audio[i].isEmpty())
                audioById.insert(questions[i].id, std::move(audio[i]));
            withAudio << std::move(questions[i]);
        }
        questions = std::move(withAudio);
        requireQuestions(questions);

        if (!QDir().mkpath(request.outputDirectory))
            fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu wyjściowego."));
        const auto outputRoot =
            QDir::fromNativeSeparators(QFileInfo(request.outputDirectory).canonicalFilePath());
        if (outputRoot.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu wyjściowego."));
        if (QRegularExpression("/(dev_hdd0|dev_bdvd|PS3_GAME/USRDIR)(/|$)",
                               QRegularExpression::CaseInsensitiveOption)
                .match(outputRoot)
                .hasMatch())
            fail(QCoreApplication::translate(
                "PackBuilder",
                "Buduj poza katalogami danych gry. Do instalacji użyj instalatora z kopią zapasową."));
        QTemporaryDir temporary(QDir(outputRoot).filePath(".studio-build-XXXXXX"));
        if (!temporary.isValid())
            fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu roboczego paczki."));
        auto candidate = temporary.filePath(language + dir + ".edat");
        ArchiveWriter writer(candidate);
        Entries entries;
        QHash<QString, QByteArray> musicClips;
        QHash<QString, QString> musicErrors;
        questions.removeIf([&](const Question &q) {
            if (q.music.isEmpty())
                return false;
            checkCancelled(cancel);
            if (!musicClips.contains(q.music) && !musicErrors.contains(q.music)) {
                try {
                    musicClips.insert(q.music, encodeMusic(q.music, ffmpeg, cancel));
                } catch (const MediaEnvironmentError &) {
                    throw;
                } catch (const std::exception &e) {
                    checkCancelled(cancel);
                    musicErrors.insert(q.music, QString::fromUtf8(e.what()));
                }
            }
            if (musicClips.contains(q.music))
                return false;
            exclude(q, musicErrors.value(q.music));
            return true;
        });
        requireQuestions(questions);
        QStringList moviePaths, movies;
        QSet<QString> seenMovies;
        for (const auto &q : questions) {
            if (!q.video.isEmpty() && !seenMovies.contains(q.video)) {
                seenMovies.insert(q.video);
                moviePaths << q.video;
            }
        }
        auto movieAsset = [&](const QString &path) {
            return FirstMovieAsset + (request.number - 101) * MovieAssetsPerPack + movies.indexOf(path);
        };
        if (!moviePaths.isEmpty()) {
            const auto prefix = language + "/QUESTIONASSETS/VIDEO/";
            const auto movieTemplate = movieHeaderSource(archive, language, cancel);
            QHash<QString, QString> invalidMovies;
            for (qsizetype i = 0; i < moviePaths.size(); ++i) {
                checkCancelled(cancel);
                const auto &path = moviePaths[i];
                const auto rejectMovie = [&](const QString &message) {
                    const auto reason = QFileInfo(path).fileName() + ": " + message;
                    if (!request.skipInvalid)
                        fail(reason);
                    invalidMovies.insert(path, reason);
                };
                if (movies.size() >= MovieAssetsPerPack) {
                    rejectMovie(QCoreApplication::translate("PackBuilder", "Paczka zawiera za dużo różnych filmów do pytań."));
                    continue;
                }
                report(60 + int(12 * i / moviePaths.size()),
                       QCoreApplication::translate("PackBuilder", "Kodowanie filmu do pytania %1 z %2…")
                           .arg(i + 1).arg(moviePaths.size()));
                QByteArray bytes;
                try {
                    bytes = encodeMovie(movieTemplate, path, ffmpeg, cancel);
                } catch (const MediaEnvironmentError &) {
                    throw;
                } catch (const std::runtime_error &error) {
                    checkCancelled(cancel);
                    rejectMovie(QString::fromUtf8(error.what()));
                    continue;
                }
                movies << path;
                writer.add(prefix + QString::number(1000000ll + movieAsset(path)) + ".sdi", bytes);
            }
            questions.removeIf([&](const Question &q) {
                const auto it = invalidMovies.constFind(q.video);
                if (it == invalidMovies.cend())
                    return false;
                exclude(q, it.value());
                return true;
            });
        }
        QStringList images;
        QSet<QString> seenImages;
        for (const auto &q : questions) {
            if (q.video.isEmpty() && !q.image.isEmpty() && !seenImages.contains(q.image)) {
                seenImages.insert(q.image);
                images << q.image;
            }
            // Answer pictures also get pics001 slots: their QAK media rows need one.
            for (const auto &path : q.answerImages)
                if (!seenImages.contains(path)) {
                    seenImages.insert(path);
                    images << path;
                }
        }
        if (!images.isEmpty()) {
            report(73, QCoreApplication::translate("PackBuilder", "Tworzenie planszy obrazków…"));
            const auto sheet = language + "/QUESTIONASSETS/VIDEO/pics002.sdi";
            QHash<QString, QString> invalidImages;
            const bool pairs = std::any_of(questions.cbegin(), questions.cend(), [](const Question &q) {
                return q.classicRound() == "HigherLower";
            });
            auto bytes = pictureSheet(archive.read(sheet), images, ffmpeg, cancel,
                                      request.skipInvalid ? &invalidImages : nullptr, pairs);
            if (!bytes.isEmpty())
                entries << qMakePair(language + "/QUESTIONASSETS/VIDEO/pics001.sdi", std::move(bytes));
            images.removeIf([&](const QString &path) { return invalidImages.contains(path); });
            questions.removeIf([&](const Question &q) {
                auto it = invalidImages.constFind(q.image);
                for (const auto &path : q.answerImages)
                    if (it == invalidImages.cend())
                        it = invalidImages.constFind(path);
                if ((!q.video.isEmpty() && !q.pictureAnswers()) || it == invalidImages.cend())
                    return false;
                exclude(q, it.value());
                return true;
            });
        }
        requireQuestions(questions);
        QVector<const Question *> pictureAnswerQuestions;
        QMap<QString, int> classic;
        QJsonObject explanations;
        QByteArray reveal;
        bool hasAllThatApply = false;
        for (const auto &q : questions) {
            if (q.pictureAnswers())
                pictureAnswerQuestions << &q;
            hasAllThatApply |= q.allThatApply();
            if (!q.classicRound().isEmpty())
                classic.insert(q.classicRound(), 0);
        }
        const auto modRounds = mods::rounds(request.runtimeRoot, request.modIds, code);
        const bool mixedDesign = !modRounds.isEmpty() || !classic.isEmpty() || hasAllThatApply || !pictureAnswerQuestions.isEmpty();
        if (mixedDesign)
            games["4p"] = QString("p%1QtvPackGame4p").arg(request.number);
        if (replaceConstants(info,
                             {{"PACK0100", dir},
                              {"PackTitlePk100Pack", QString("PackTitlePk%1Pack").arg(request.number)},
                              {"PackDescPk100Pack", QString("PackDescPk%1Pack").arg(request.number)},
                              {"p100PackGame1p", games["1p"]},
                              {"p100PackGame4p", games["4p"]},
                              {"p100PackGame8p", games["8p"]}},
                             100, request.number) != 7)
            fail(QCoreApplication::translate("PackBuilder",
                                             "To nie jest obsługiwany szablon Quiz World PACK0100."));
        // pics002.sdi: frame 0 placeholder, then five frames per question.
        if (pictureAnswerQuestions.size() > 85)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Paczka może zawierać najwyżej 85 pytań z obrazkami w odpowiedziach."));
        QMap<QString, QByteArray> quizTvScripts;
        QTemporaryDir overviews;
        if (!pictureAnswerQuestions.isEmpty()) {
            if (request.quizTvSource.isEmpty() && request.splitMods)
                quizTvScripts = mods::pointScripts(request.runtimeRoot, code);
            if (quizTvScripts.isEmpty())
                quizTvScripts = pointStealerScripts(request.quizTvSource);
            report(74, QCoreApplication::translate("PackBuilder", "Tworzenie planszy obrazków odpowiedzi…"));
            if (!overviews.isValid())
                fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu roboczego mediów."));
            QStringList frames;
            for (int i = 0; i < pictureAnswerQuestions.size(); ++i) {
                QStringList paths;
                for (int a : pictureAnswerQuestions[i]->writtenAnswerOrder())
                    paths << pictureAnswerQuestions[i]->answerImages[a];
                const auto overview = overviews.filePath(QString("overview%1.png").arg(i));
                answerOverview(paths, overview);
                frames << overview << paths;
            }
            entries << qMakePair(language + "/QUESTIONASSETS/VIDEO/pics002.sdi",
                                 pictureSheet(archive.read(language + "/QUESTIONASSETS/VIDEO/pics002.sdi"), frames,
                                              ffmpeg, cancel));
        }
        QSet<int> roots;
        for (const auto &q : questions)
            roots.insert(q.subjectId);
        for (int root : roots)
            if (std::none_of(questions.begin(), questions.end(), [&](const Question &q) {
                    return q.subjectId == root && kindOf(q) == RoundKind::Ordinary &&
                           ((classic.isEmpty() && !hasAllThatApply && pictureAnswerQuestions.isEmpty()) ||
                            (q.image.isEmpty() && q.video.isEmpty() && q.music.isEmpty()));
                }))
                fail(QCoreApplication::translate(
                         "PackBuilder",
                         "Do finału w kategorii %1 dodaj pytania z jedną poprawną odpowiedzią, bez obrazów, filmów i muzyki.")
                         .arg(cats[root].name));
        auto usedRoots = roots.values();
        std::sort(usedRoots.begin(), usedRoots.end(), [&](int a, int b) {
            return cats[a].round == cats[b].round ? a < b : cats[a].round < cats[b].round;
        });
        QMap<int, int> remap, roundOf;
        QVector<int> categoryOrder;
        int nextCategory = request.categoryBase;
        for (int r : usedRoots) {
            remap[r] = nextCategory++;
            roundOf[r] = roundOf.size() + 1;
            categoryOrder << r;
            QSet<int> children;
            for (const auto &q : questions)
                if (q.subjectId == r)
                    children.insert(q.categoryId);
            auto list = children.values();
            std::sort(list.begin(), list.end());
            for (int c : list) {
                remap[c] = nextCategory++;
                categoryOrder << c;
            }
        }
        if (nextCategory > 1000 || remap.size() > 99)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Kategorie paczki nie mieszczą się w rejestrze 1–999."));
        QVector<QPair<QString, QString>> ownTexts;
        for (int id : categoryOrder) {
            if (!isCustomCategory(id))
                continue;
            const auto name = request.document.customCategory(id)->name(code).simplified();
            if (name.isEmpty())
                fail(QCoreApplication::translate("PackBuilder",
                                                 "Kategoria własna nie ma nazwy w języku %1. Uzupełnij ją w "
                                                 "oknie Kategorie paczki.")
                         .arg(languageName(code)));
            ownTexts << qMakePair(cats[id].key, name);
        }
        for (auto id : remap)
            if (cats.contains(id))
                fail(QCoreApplication::translate("PackBuilder", "Baza kategorii koliduje z szablonem gry."));
        const auto speechBase = language + "/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/";
        QMap<QString, quint32> speech;
        bool silence = false;
        for (int i = 0; i < questions.size(); ++i) {
            const auto &id = questions[i].id;
            const auto recording = audioById.take(id);
            speech[id] = request.number * 100000 + (recording.isEmpty() ? 0 : i + 1);
            if (recording.isEmpty())
                silence = true;
            else
                entries << qMakePair(speechBase + QString::number(6000000000ll + speech[id]) + ".rsf", recording);
        }
        if (silence)
            entries << qMakePair(speechBase + QString::number(6000000000ll + request.number * 100000) +
                                     ".rsf",
                                 silentSpeech());
        QHash<QString, int> musicAssets;
        for (const auto &q : questions) {
            if (q.music.isEmpty() || musicAssets.contains(q.music))
                continue;
            checkCancelled(cancel);
            if (musicAssets.size() >= MusicAssetsPerPack)
                fail(QCoreApplication::translate("PackBuilder", "Paczka zawiera za dużo różnych klipów muzycznych."));
            const int asset = FirstMusicAsset + (request.number - 101) * MusicAssetsPerPack + musicAssets.size();
            musicAssets.insert(q.music, asset);
            entries << qMakePair(musicEntry(language, asset), musicClips.take(q.music));
        }
        report(78, QCoreApplication::translate("PackBuilder", "Zapisywanie pytań i planów rund…"));
        QMap<int, QPair<int, int>> counts;
        QMap<int, RoundFiles> files;
        QMap<QString, quint32> ids;
        QVector<Call> packages;
        int nextQuestion = request.number * 100000;
        QSet<QString> filenames;
        // Special questions get their own files, played only by their round type:
        // "all that apply" (several correct answers) and Quiz TV picture answers.
        // Their round numbers follow the subject rounds.
        int nextRoundNumber = usedRoots.size();
        QVector<QPair<QString, QVector<RoundQuestion>>> roundFiles;
        QVector<int> roundNumbers;
        for (int root : usedRoots) {
            QString plain = cats[root].name.toLower();
            plain.remove(QRegularExpression("[^a-z]"));
            for (const auto kind : {RoundKind::Ordinary, RoundKind::AllThatApply, RoundKind::PictureAnswers,
                                    RoundKind::TopRank, RoundKind::FactOrFiction, RoundKind::HigherLower}) {
                QVector<Question> group;
                for (const auto &q : questions)
                    if (q.subjectId == root && kindOf(q) == kind)
                        group << q;
                if (group.isEmpty())
                    continue;
                const auto name = QString("p%1%2_%3")
                                      .arg(request.number)
                                      .arg(kind == RoundKind::Ordinary       ? ""
                                           : kind == RoundKind::AllThatApply ? "a"
                                                                             : kind == RoundKind::TopRank ? "t"
                                           : kind == RoundKind::FactOrFiction ? "f"
                                           : kind == RoundKind::HigherLower ? "h" : "s")
                                      .arg(plain)
                                      .left(24);
                if (filenames.contains(name))
                    fail(QCoreApplication::translate("PackBuilder", "Powtórzona nazwa pliku rundy."));
                filenames.insert(name);
                if (classicNames.contains(kind)) {
                    files[root].classic[classicNames[kind]] = name;
                    ++classic[classicNames[kind]];
                } else if (kind == RoundKind::Ordinary)
                    files[root].ordinary = name;
                else if (kind == RoundKind::AllThatApply)
                    files[root].allThatApply = name;
                else
                    files[root].pictureAnswers = name;
                std::stable_sort(group.begin(), group.end(), [](const Question &a, const Question &b) {
                    return (!a.image.isEmpty() || !a.video.isEmpty() || !a.music.isEmpty()) &&
                             b.image.isEmpty() && b.video.isEmpty() && b.music.isEmpty();
                });
                QVector<RoundQuestion> round;
                for (const auto &q : group) {
                    const auto order = q.writtenAnswerOrder();
                    QStringList answers;
                    int mask = 0;
                    for (int i = 0; i < 4; ++i) {
                        answers << q.answers[order[i]];
                        if (q.isCorrect(order[i]))
                            mask |= 1 << i;
                    }
                    const int movie = q.video.isEmpty() ? 0 : movieAsset(q.video);
                    const int slot = movie || q.image.isEmpty() ? 0 : images.indexOf(q.image) + 1;
                    const int music = musicAssets.value(q.music);
                    const auto id = quint32(++nextQuestion);
                    ids[q.id] = id;
                    if (kind == RoundKind::FactOrFiction) {
                        const auto explanation = q.extra.value("explanation").toString();
                        if (!explanation.isEmpty())
                            explanations.insert(QString::number(id), explanation);
                        // Only numeric escapes cross the Lua source boundary, including edited strings.
                        const auto literal = [](const QString &text) {
                            QByteArray out("'");
                            for (unsigned char c : text.toUtf8())
                                out += "\\" + QByteArray::number(c).rightJustified(3, '0');
                            return out + "'";
                        };
                        reveal += "[" + literal(q.text) + "]=" + literal(explanation) + ",\n";
                    }
                    RoundQuestion written{
                        id,          speech[q.id],
                        q.text,      q.topic.isEmpty() ? request.document.packExtra["topic"].toString() : q.topic,
                        answers,     q.difficulty,
                        remap[root], remap[q.categoryId],
                        slot,        movie,
                        music};
                    written.correctMask = mask == 1 ? 0 : mask;
                    if (q.pictureAnswers()) {
                        for (int a : order)
                            written.answerPictures << images.indexOf(q.answerImages[a]) + 1;
                        written.answerSheet = 2;
                        for (int g = 0; g < pictureAnswerQuestions.size(); ++g)
                            if (pictureAnswerQuestions[g]->id == q.id)
                                written.answerGroup = g + 1;
                    }
                    round << written;
                    for (int c : {root, q.categoryId}) {
                        if (slot || movie || music || q.pictureAnswers())
                            ++counts[c].first;
                        else
                            ++counts[c].second;
                    }
                }
                roundFiles << qMakePair(name, round);
                roundNumbers << (kind == RoundKind::Ordinary ? roundOf[root] : ++nextRoundNumber);
            }
        }
        for (int i = 0; i < roundFiles.size(); ++i) {
            const auto &name = roundFiles[i].first;
            const auto data = writeRound(name, language, request.number, roundNumbers[i], roundFiles.size(),
                                         roundFiles[i].second);
            const auto base = language + "/ROUNDS/" + name;
            entries << qMakePair(base + ".hdr", data.header) << qMakePair(base + ".hst", data.stream)
                    << qMakePair(base + ".qak", data.little) << qMakePair(base + ".kaq", data.big);
            packages << Call{{"PackageData", "NewPackage"}, {name}}
                     << Call{{"PackageData", "AddRoundFile"}, {roundNumbers[i], 0, name, name}};
        }
        QVector<Call> categoryCalls;
        QVector<QPair<QString, RoundFiles>> roundCategories;
        for (int id : categoryOrder) {
            const auto &c = cats[id];
            const int root = c.parent ? c.parent : id;
            categoryCalls << Call{{"AddQuestionCategoryItem"},
                                  {remap[id], internalName(request.number, c.name), c.key,
                                   c.parent ? remap[c.parent] : 0, counts[id].first, counts[id].second,
                                   request.number, roundOf[root]}};
            roundCategories << qMakePair(c.name, files[root]);
        }
        entries << qMakePair(gen + "/questioncategories.clu", script(categoryCalls));
        entries << qMakePair(gen + "/roundsetup.clu",
                             script(roundSetup(request.number, dir, games, roundCategories,
                                               request.document.roundPlans(), mixedDesign, modRounds)));
        packages.prepend(Call{{"IncludeScript"}, {"Generated/RoundSetup"}});
        entries << qMakePair(gen + "/roundpackages.clu", script(packages))
                << qMakePair(gen + "/addpackinfo.clu", writeLua(info));
        QVector<Call> registration{Call{{"IncludeScript"}, {"Generated/QuestionCategories"}}};
        QMap<QString, ClassicMedia> media;
        auto introTypes = classic.keys();
        if (!request.introVoice.isEmpty()) {
            if (request.includeQuizTvRoundMedia)
                fail("Choose either local narration or Quiz TV media");
            if (hasAllThatApply) introTypes << "AllThatApply";
            if (!pictureAnswerQuestions.isEmpty()) introTypes << "PointStealer";
        }
        if (!introTypes.isEmpty() && !ffmpeg.isEmpty()) {
            const auto model = movieHeaderSource(archive, language, cancel, false);
            if (!model.isEmpty() && qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
                for (const auto &type : introTypes) {
                    report(85, classicTitle(type, code));
                    media[type] = exportClassicMedia(writer, questions, type, language, code, model, ffmpeg, cancel, request.introVoice);
                }
            }
        }
        if (!request.introVoice.isEmpty() && media.size() != introTypes.size())
            fail("Local narration requires FFmpeg and a Quiz World video template");
        if (request.includeQuizTvRoundMedia)
            result.quizTvRoundMediaFiles = copyQuizTvRoundMedia(
                writer, request.quizTvSource, language, code, hasAllThatApply, !pictureAnswerQuestions.isEmpty(),
                ffmpeg, cancel, archive, files);
        // Round types the Quiz World plans lack (Lua source; the title compiles it).
        if (mixedDesign) {
            entries << qMakePair(gen + "/buzzroutes" + dir.right(4) + ".clu", routeManifest(dir, files));
            auto design = roundTypesScript(request.number, hasAllThatApply, !pictureAnswerQuestions.isEmpty(),
                                     std::all_of(files.cbegin(), files.cend(), [](const RoundFiles &f) { return !f.allThatApply.isEmpty(); }),
                                     std::all_of(files.cbegin(), files.cend(), [](const RoundFiles &f) { return !f.pictureAnswers.isEmpty(); }),
                                     request.includeQuizTvRoundMedia, classic, files.size(), media);
            for (const auto &type : modRounds)
                design.replace("AddGamePlanDesignRound('FinalCountdown', 3)",
                               "AddGamePlanDesignRound('" + type.toLatin1() + "', 0)\nAddGamePlanDesignRound('FinalCountdown', 3)");
            entries << qMakePair(gen + "/buzzroundtypes.clu", design);
            registration << Call{{"IncludeScript"}, {"Generated/BuzzRoundTypes"}};
        }
        if (!classic.isEmpty()) {
            entries << qMakePair(gen + "/classic.json", QJsonDocument(explanations).toJson(QJsonDocument::Compact));
            // The title can report a different name during transitions. Bind the mode
            // to its start script. The frontend resolves it on the active pack mount.
            for (const auto &type : classic.keys()) {
                const auto scriptName = QString("/SCRIPTS/buzzclassic%1.clu").arg(type.toLower());
                const auto notes = type == "FactOrFiction" ? reveal : QByteArray();
                entries << qMakePair(language + scriptName,
                                     roundTableAliases({{"TopRank", "PointBuilder"}, {"FactOrFiction", "PointBuilder"},
                                                        {"HigherLower", "PointBuilder"}}) +
                                     "local mode = '" + type.toUtf8() + "'\nlocal solutions = {\n" +
                                     notes + "}\nlocal movie = '" + media.value(type).movie.toLatin1() +
                                     "'\nlocal titleKey = 'BC" +
                                     QByteArray::number(request.number) + "_" + type.toLatin1() +
                                     "'\nlocal titleText = Text.GetTextFromNamedString(titleKey)\n" + roundBumperScript + classicScript);
            }
        }
        if (hasAllThatApply)
            entries << qMakePair(language + "/SCRIPTS/buzzallthatapplyroundstart.clu", allThatApplyStartScript(
                quizTvIntro("ATA", files, request.number, request.includeQuizTvRoundMedia, media.value("AllThatApply").movie)));
        if (!pictureAnswerQuestions.isEmpty())
            entries << qMakePair(language + "/SCRIPTS/" + PictureRoundWrapper.toLower() + ".clu",
                                 pictureRoundStartScript(quizTvIntro("PS", files, request.number, request.includeQuizTvRoundMedia, media.value("PointStealer").movie)));
        for (auto it = quizTvScripts.cbegin(); it != quizTvScripts.cend(); ++it)
            entries << qMakePair(language + "/SCRIPTS/" + it.key(), it.value());
        registration << Call{{"IncludeScript"}, {"Generated/AddPackInfo"}};
        entries << qMakePair(language + "/SCRIPTS/register.clu", script(registration));
        const auto named = language + "/NAMEDTEXT/default";
        auto texts = decodeHuffman(archive.read(named + ".hdr"), archive.read(named + ".hst"));
        QStringList lines;
        QSet<qint32> hashes;
        for (const auto &line :
             QString::fromUtf8(archive.read(named + ".ndx")).remove(QChar(0xfeff)).split('\n'))
            if (!line.trimmed().isEmpty()) {
                lines << line.trimmed();
                hashes.insert(line.simplified().section(' ', 0, 0).toInt());
            }
        QVector<QPair<QString, QString>> extra{
            {QString("PackTitlePk%1Pack").arg(request.number), request.document.title},
            {QString("PackDescPk%1Pack").arg(request.number),
             request.document.description.isEmpty() ? request.document.title : request.document.description},
            {games["1p"], request.document.title},
            {games["4p"], request.document.title},
            {games["8p"], request.document.title}};
        extra << ownTexts;
        auto bumperTypes = classic.keys();
        if (hasAllThatApply)
            bumperTypes << AllThatApplyType;
        if (!pictureAnswerQuestions.isEmpty())
            bumperTypes << PictureAnswersType;
        for (const auto &type : bumperTypes) {
            const QString title = classicTitle(type, code);
            extra << qMakePair(QString("BC%1_").arg(request.number) + type, title);
        }
        for (const auto &item : extra) {
            const auto hash = qint32(crc32(item.first.toUtf8()) ^ 0xffffffffu ^ 0xfabcdef7u);
            if (hashes.contains(hash))
                fail(QCoreApplication::translate("PackBuilder",
                                                 "Klucz tekstowy nowej paczki koliduje z szablonem."));
            hashes.insert(hash);
            texts << item.second;
            lines << QString("%1 %2").arg(hash).arg(texts.size());
        }
        const auto encoded = encodeHuffman(texts);
        entries << qMakePair(named + ".hdr", encoded.header) << qMakePair(named + ".hst", encoded.stream)
                << qMakePair(named + ".ndx", namedIndex(lines));
        for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it)
            if (it.key().startsWith(language + "/") && it.key().contains("/DATA/"))
                entries << qMakePair(it.key(), archive.read(it.key()));
        checkCancelled(cancel);
        const auto folder = QDir(outputRoot).filePath(dir);
        if (!QDir().mkpath(folder))
            fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu paczki."));
        const auto path = checkedPath(outputRoot, QDir(folder).filePath(language + dir + ".edat"));
        if (QFileInfo(path).exists() &&
            QFileInfo(path).canonicalFilePath() == QFileInfo(request.templatePath).canonicalFilePath())
            fail(QCoreApplication::translate("PackBuilder", "Katalog wyjściowy nadpisałby szablon gry."));
        report(85, QCoreApplication::translate("PackBuilder", "Zapisywanie archiwum EDAT…"));
        for (const auto &entry : entries) {
            checkCancelled(cancel);
            writer.add(entry.first, entry.second);
        }
        writer.commit();
        report(90, QCoreApplication::translate("PackBuilder", "Walidacja zapisanej paczki…"));
        validateGenerated(candidate, language, questions, ids, request.number, cancel);
        checkCancelled(cancel);
        if (mixedDesign && (request.splitMods || !request.modIds.isEmpty()))
            candidate = mods::split(candidate, outputRoot, code, request.modIds);
        result.sha256 = digestFile(candidate);
        if (candidate != path)
            atomicCopy(candidate, path, result.sha256, cancel);
        result.path = path;
        result.questions = questions.size();
        result.rounds = roundFiles.size();
        result.categories = remap.size();
        result.pictures = images.size();
        result.movies = movies.size();
        if (request.install) {
            const auto installed = installPack(path, request.runtimeRoot, request.titleId, progress, cancel, request.splitMods);
            result.installedPath = installed.installedPath;
            result.backupPath = installed.backupPath;
            if (!installed.ok()) {
                result.error = installed.error;
                result.cancelled = installed.cancelled;
                return result;
            }
        }
        report(100, QCoreApplication::translate("PackBuilder", "Paczka gotowa."));
    } catch (const std::exception &e) {
        result.error = QString::fromUtf8(e.what());
        result.cancelled = cancel->load();
    }
    return result;
}
BuildResult installPack(const QString &source, const QString &runtimeRoot, const QString &titleId,
                        const Progress &progress, std::atomic_bool *cancel, bool bundledMods) {
    BuildResult result;
    result.path = source;
    try {
        checkCancelled(cancel);
        if (!isSupportedTitleId(titleId))
            fail(QCoreApplication::translate("PackBuilder",
                                             "Wybierz obsługiwany identyfikator gry Quiz World."));
        const auto root = QDir::fromNativeSeparators(QFileInfo(runtimeRoot).canonicalFilePath());
        if (!root.isEmpty() && !QDir(QDir(root).filePath("dev_hdd0")).exists() && preparedRuntime(QDir(root)))
            QDir(root).mkpath("dev_hdd0"); // A prepared copy that has not been started yet.
        if (root.isEmpty() || !QDir(QDir(root).filePath("dev_hdd0")).exists())
            fail(QCoreApplication::translate("PackBuilder", "Wybierz katalog runtime zawierający dev_hdd0."));
        QLockFile lock(QDir(root).filePath(".question-studio-install.lock"));
        if (!lock.tryLock(0))
            fail(lock.error() == QLockFile::PermissionError
                     ? QCoreApplication::translate("PackBuilder", "Brak prawa zapisu w wybranym runtime.")
                     : QCoreApplication::translate("PackBuilder", "Inna instalacja paczki jest w toku."));
        const auto match =
            QRegularExpression("^([A-Z]{3})PACK([0-9]{4})\\.edat$").match(QFileInfo(source).fileName());
        if (!match.hasMatch())
            fail(QCoreApplication::translate("PackBuilder",
                                             "Nazwa paczki musi mieć postać LANGPACKnnnn.edat."));
        const auto language = match.captured(1);
        const int number = match.captured(2).toInt();
        if (number < 101)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Instalator obsługuje własne paczki o numerach od 101."));
        result.language = language;
        result.number = number;
        if (progress)
            progress(94, QCoreApplication::translate("PackBuilder",
                                                     "Sprawdzanie kolizji z zainstalowanymi paczkami…"));
        result.sha256 = digestFile(source);
        Archive archive(source);
        const auto categories = validatedCategories(archive, language);
        QSet<int> categoryIds;
        QSet<QString> categoryNames;
        for (const auto &c : categories) {
            if (c.id < 500)
                fail(QCoreApplication::translate("PackBuilder",
                                                 "Własna paczka używa kategorii zarezerwowanych dla gry."));
            categoryIds.insert(c.id);
            categoryNames.insert(c.name);
            if (c.pack != number)
                fail(QCoreApplication::translate("PackBuilder", "Niepoprawny numer paczki w bazie pytań."));
        }
        const auto imported = importBuzz(source, languageCode(language), false);
        if (!imported.ok() || imported.document.questions.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawna paczka pytań: ") + imported.error);
        for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it) {
            checkCancelled(cancel);
            const auto bytes = archive.read(it.key());
            validateFile(archive, it.key(), bytes, language, number);
        }
        const auto destination = checkedPath(root, QDir(root).filePath("dev_hdd0/game/" + titleId +
                                                                       "/USRDIR/" + directoryName(number) +
                                                                       "/" + QFileInfo(source).fileName()));
        if (QFileInfo(source).canonicalFilePath().compare(QFileInfo(destination).canonicalFilePath(),
                                                          pathCase()) == 0)
            fail(QCoreApplication::translate("PackBuilder", "Paczka znajduje się już w miejscu instalacji."));
        for (const auto &title : QSet<QString>{titleId, "BCES00195"}) {
            const auto usrdir = checkedPath(root, QDir(root).filePath("dev_hdd0/game/" + title + "/USRDIR"));
            for (const auto &folder :
                 QDir(usrdir).entryInfoList({"PACK????"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
                const auto installed = checkedPath(
                    root, QDir(folder.absoluteFilePath()).filePath(language + folder.fileName() + ".edat"));
                if (!QFileInfo::exists(installed) || installed.compare(destination, pathCase()) == 0)
                    continue;
                if (folder.fileName() == directoryName(number))
                    fail(QCoreApplication::translate(
                        "PackBuilder", "Ta paczka jest już zainstalowana w drugim katalogu gry."));
                Archive other(installed);
                const auto otherCategories = validatedCategories(other, language);
                for (const auto &c : otherCategories) {
                    if (categoryNames.contains(c.name))
                        fail(QCoreApplication::translate(
                                 "PackBuilder",
                                 "Kolizja nazw kategorii z paczką %1. Wybierz inny numer paczki.")
                                 .arg(folder.fileName()));
                    if (categoryIds.contains(c.id))
                        fail(QCoreApplication::translate(
                                 "PackBuilder",
                                 "Kolizja kategorii %1 z paczką %2. Zmień bazę kategorii i zbuduj ponownie.")
                                 .arg(c.id)
                                 .arg(folder.fileName()));
                }
            }
        }
        if (!QDir().mkpath(QFileInfo(destination).absolutePath()))
            fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu instalacji."));
        if (QFileInfo::exists(destination)) {
            const auto oldHash = digestFile(destination);
            const auto backups = checkedPath(
                root, QDir(root).filePath("pack-backups/" + titleId + "/" + directoryName(number)));
            if (!QDir().mkpath(backups))
                fail(QCoreApplication::translate("PackBuilder",
                                                 "Nie można utworzyć kopii zapasowej starej paczki."));
            const auto backup = checkedPath(
                root, QDir(backups).filePath(QFileInfo(source).fileName() + "." +
                                             QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") +
                                             "-" + oldHash.left(12) + ".bak"));
            atomicCopy(destination, backup, oldHash, cancel);
            result.backupPath = backup;
        }
        if (progress)
            progress(98, QCoreApplication::translate("PackBuilder", "Instalowanie paczki…"));
        if (archive.entries.contains("BUZZ/dependencies.json"))
            mods::deploy(root, source, destination, bundledMods);
        else
            atomicCopy(source, destination, result.sha256, cancel);
        result.installedPath = destination;
        result.questions = imported.document.questions.size();
        result.categories = categories.size();
        if (progress)
            progress(100, QCoreApplication::translate("PackBuilder",
                                                      "Paczka zainstalowana. Uruchom grę ponownie."));
    } catch (const std::exception &e) {
        result.error = QString::fromUtf8(e.what());
        result.cancelled = cancel && cancel->load();
    }
    return result;
}
QString defaultFfmpeg() { return findMediaFfmpeg(); }
void setGameDirectory(const QString &directory) {
    configuredGameDirectory() = directory.isEmpty() ? QString() : QDir(directory).absolutePath();
}
QString gameDirectory() { return configuredGameDirectory(); }
QVariantMap suggestBuildSettings(const QString &language) {
    QSettings settings;
    QVariantMap options{{"number", settings.value("build/number", 103)},
                        {"categoryBase", settings.value("build/categoryBase", 700)},
                        {"templatePath", settings.value("build/templatePath", QString())},
                        {"outputDirectory",
                         settings.value("build/outputDirectory", QDir(QStandardPaths::writableLocation(
                                                                          QStandardPaths::DocumentsLocation))
                                                                     .filePath("BuzzPacks"))},
                        {"runtimeRoot", settings.value("build/runtimeRoot", QString())},
                        {"quizTvSource", settings.value("build/quizTvSource", QString())},
                        {"titleId", settings.value("build/titleId", "BCES00647")},
                        {"ffmpeg", settings.value("build/ffmpeg", defaultFfmpeg())}};
    // Forget remembered paths that no longer exist (moved or deleted copies).
    if (!QFileInfo(options["templatePath"].toString()).isFile())
        options["templatePath"] = QString();
    if (!QFileInfo(options["runtimeRoot"].toString()).isDir())
        options["runtimeRoot"] = QString();
    if (!QFileInfo(options["ffmpeg"].toString()).isFile())
        options["ffmpeg"] = defaultFfmpeg();
    const auto contentCode = languageCode(language);
    bool gameTemplateFound = false;
    const auto offerTemplates = [&](const QString &folder, bool fromGame) {
        if (gameTemplateFound)
            return;
        const QDir dir(folder);
        const auto current = options["templatePath"].toString();
        int best = current.isEmpty() || (fromGame && QFileInfo(current).absoluteDir() != dir)
                       ? -1 : slotPreference(QFileInfo(current).fileName().left(3), contentCode);
        for (const auto &file : dir.entryInfoList({"*PACK0100.PAK"}, QDir::Files, QDir::Name)) {
            const auto preference = slotPreference(file.fileName().left(3), contentCode);
            if (preference > best) {
                best = preference;
                options["templatePath"] = file.absoluteFilePath();
            }
            gameTemplateFound = fromGame;
        }
    };
    // The game BuzzSetup started us for wins over remembered settings.
    const auto game = gameDirectory();
    if (!game.isEmpty()) {
        const QDir runtime(QDir(game).filePath("runtime"));
        if (usableRuntime(runtime)) {
            options["runtimeRoot"] = runtime.absolutePath();
            offerTemplates(runtime.filePath("disc/PS3_GAME/USRDIR/PACK0100"), true);
        }
    }
    QDir base(QCoreApplication::applicationDirPath());
    for (int i = 0; i < 4; ++i, base.cdUp()) {
        // Developer checkout (runtime/), prepared copy (dist/runtime) and the
        // release package (build-files/dist/runtime).
        for (const auto &relative : {QStringLiteral("runtime"), QStringLiteral("dist/runtime"),
                                     QStringLiteral("build-files/dist/runtime")}) {
            const QDir runtime(base.filePath(relative));
            if (relative == "runtime" ? !QDir(runtime.filePath("dev_hdd0")).exists() : !preparedRuntime(runtime))
                continue;
            if (options["runtimeRoot"].toString().isEmpty())
                options["runtimeRoot"] = runtime.absolutePath();
            offerTemplates(runtime.filePath("disc/PS3_GAME/USRDIR/PACK0100"), false);
        }
        QFile config(base.filePath("buzz-paths.json"));
        if (!config.open(QIODevice::ReadOnly))
            continue;
        const auto root = QJsonDocument::fromJson(config.readAll()).object()["game_root"].toString();
        if (!root.isEmpty())
            offerTemplates(QDir(root).filePath("PS3_GAME/USRDIR/PACK0100"), false);
    }
    const auto runtimeRoot = options["runtimeRoot"].toString();
    if (!runtimeRoot.isEmpty()) {
        const auto titleId = ps3::readTitleId(QDir(runtimeRoot).filePath("disc/PS3_GAME/PARAM.SFO"));
        if (isSupportedTitleId(titleId))
            options["titleId"] = titleId;
    }
    return options;
}
} // namespace studio
