#include "ps3_pkg_export.h"
#include "pack_builder.h"
#include "mods.h"
#include "omnivoice.h"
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
#include <tuple>
#include <utility>

namespace studio {
using namespace pack;
namespace {
QString directoryName(int number) { return QString("PACK%1").arg(number, 4, 10, QLatin1Char('0')); }
QString namedDirectory(const QString &directory, const QString &title) {
    static const QRegularExpression unsafe(R"([<>:"/\\|?*\p{Cc}])");
    static const QRegularExpression trailing(R"([.\s]+$)");
    auto name = title.simplified().replace(unsafe, "_").left(64);
    if (!name.isEmpty() && name.back().isHighSurrogate())
        name.chop(1);
    name.remove(trailing);
    return name.isEmpty() ? directory : directory + " - " + name;
}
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
QString categoryEntry(const QString &language) { return language + "/SCRIPTS/GENERATED/questioncategories.clu"; }
QStringList categoryLanguageSlots(const Archive &archive) {
    QStringList languages;
    for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it) {
        const auto language = it.key().section('/', 0, 0);
        if (language.size() == 3 && it.key() == categoryEntry(language))
            languages << language;
    }
    return languages;
}
QString languageFolder(const Archive &archive, const QString &code) {
    QString result;
    int best = -1;
    for (const auto &folder : categoryLanguageSlots(archive)) {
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
    auto categories = readCategories(archive.read(categoryEntry(language)));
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
                const auto asset = u32(bytes, p + 4);
                const auto file = type == 3 ? language + "/QUESTIONASSETS/VIDEO/pics001.sdi"
                    : type == 1 ? musicEntry(language, asset) : existingMovieEntry(archive, language, asset);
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
        !q.ttsText.isEmpty() || !q.sourceMedia().isEmpty())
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
enum class RoundKind { Ordinary, AllThatApply, PictureAnswers, TopRank, FactOrFiction, HigherLower,
                       Globetrotter, Rollover, Virus, PicturePerfect,
                       TuneWarp, WatchIt, NameThatTune, NameThatArtist };
const QMap<RoundKind, QString> classicNames{{RoundKind::TopRank, "TopRank"},
                                            {RoundKind::FactOrFiction, "FactOrFiction"},
                                            {RoundKind::HigherLower, "HigherLower"},
                                            {RoundKind::Globetrotter, "Globetrotter"},
                                            {RoundKind::Rollover, "Rollover"},
                                            {RoundKind::Virus, "Virus"},
                                            {RoundKind::PicturePerfect, "PicturePerfect"},
                                            {RoundKind::TuneWarp, "TuneWarp"},
                                            {RoundKind::WatchIt, "WatchIt"},
                                            {RoundKind::NameThatTune, "NameThatTune"},
                                            {RoundKind::NameThatArtist, "NameThatArtist"}};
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
// Native extensions registered for the compatible subjects in this pack.
const QString AllThatApplyType = QStringLiteral("AllThatApply");
const QString PictureAnswersType = QStringLiteral("PointStealer");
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
const QStringList widePhaseOne{"BoilingPoint", "FastestFingerFirst"};
const QStringList widePhaseTwo{"FastestFingerFirst", "TriggerFinger"};
const QStringList mixedPhaseTwo{"PassTheBomb", "PointStealerMix", "FastestFingerFirst", "TriggerFinger"};
QByteArray roundTypesScript(int number, bool allThatApply, bool pictureAnswers, bool multiEverywhere,
                           bool picturesEverywhere, bool roundMedia, const QMap<QString, int> &classic, int subjects,
                           const QMap<QString, int> &musicLimits, const QMap<QString, ClassicMedia> &media) {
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
                   .arg(id).arg(name, (name == "HigherLower" || name == "Virus" || name == "PicturePerfect") ? "RoundPlanPreferAssets" : "RoundPlanNonAsset",
                                (name == "TopRank" || name == "Virus" || name == "PicturePerfect") ? "AnswerOrderRANDOM" : "AnswerOrderUNSHUFFLED")
                   // Rollover gives only one player a turn per card.
                   .arg((name == "HigherLower" || name == "Rollover") ? 8 : name == "PicturePerfect" ? 2 : musicLimits.value(name, 6))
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
    QStringList roundSlots{"", multiEverywhere ? AllThatApplyType : QString(),
                      multiEverywhere ? QString("TriggerFinger") : QString(),
                      picturesEverywhere ? PictureAnswersType : QString()};
    for (int i : {0, 2, 1, 3})
        if (!fixed.isEmpty() && (roundSlots[i].isEmpty() || roundSlots[i] == "TriggerFinger"))
            roundSlots[i] = fixed.takeFirst();
    roundSlots += fixed;
    // Open on the video wall when all subjects have Watch It. After the
    // stock Point Builder opening the wall can stay dark for the whole clip.
    // Swap fixed slots only, preserving phase indices and the ordinary round.
    QString opener = "PointBuilder";
    const auto watch = roundSlots.indexOf("WatchIt");
    if (watch >= 0) opener.swap(roundSlots[watch]);
    for (bool wide : {false, true}) {
        lua += QStringLiteral("CreateGamePlanDesign('GAMEPLAN_BUZZ_QTV_%1%2')\nAddGamePlanDesignChoice('SUBJECT')\n"
                              "CreateGamePlanPhaseSet(1)\n").arg(number).arg(wide ? "_8P" : "");
        lua += phase((wide ? widePhaseOne : mixedPhaseOne) + optional,
                     allThatApply && !multiEverywhere ? AllThatApplyType : QString());
        lua += QStringLiteral("CreateGamePlanPhaseSet(2)\n");
        lua += phase(wide ? widePhaseTwo : mixedPhaseTwo,
                     pictureAnswers && !picturesEverywhere ? PictureAnswersType : QString());
        lua += QStringLiteral("AddGamePlanDesignRound('%1', 0)\n").arg(opener);
        for (int i = 0; i < roundSlots.size(); ++i)
            lua += roundSlots[i].isEmpty() ? QStringLiteral("AddGamePlanDesignPhase(%1, 0)\n").arg(i < 2 ? 1 : 2)
                                          : QStringLiteral("AddGamePlanDesignRound('%1', 0)\n").arg(roundSlots[i]);
        lua += QStringLiteral("AddGamePlanDesignRound('FinalCountdown', 3)\nSaveGamePlanDesign()\n");
    }
    return lua.toUtf8();
}
// The port owns the implementations. Only data varies between packs.
QByteArray builtinStart(const QString &type, int number, const QMap<int, RoundFiles> &files,
                        const QByteArray &solutions, const QString &movie, bool original, const QString &locale) {
    QByteArray lua = "local themes = {\n";
    if (type == AllThatApplyType || type == PictureAnswersType) {
        for (const auto &f : files)
            for (const auto &file : {f.ordinary, f.allThatApply, f.pictureAnswers})
                if (!file.isEmpty())
                    lua += "  ['" + file.toLatin1() + "'] = '" + quizTvTheme(f) + "',\n";
    }
    lua += "}\nlocal solutions = {\n" + solutions + "}\n";
    lua += "IncludeScript('@buzz-port/rounds','buzz.classic-expansion')\n";
    lua += "BuzzStartRound('" + type.toLatin1() + "','BC" + QByteArray::number(number) + "_" +
           type.toLatin1() + "',solutions,themes,'" + movie.toLatin1() + "'," +
           (original ? "true" : "false") + ",'" + languageCode(locale).toLatin1() + "')\n";
    return lua;
}
QVector<Call> roundSetup(int number, const QString &dir, const QMap<QString, QString> &games,
                         const QVector<QPair<QString, RoundFiles>> &categories, const RoundPlans &plans,
                         bool mixedDesign, const QStringList &modRounds, int categoryBase, bool hasSettings) {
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
    if (hasSettings)
        calls << Call{{"IncludeScript"}, {"Generated/RoundFix"}};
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
    int categoryId = categoryBase;
    for (const auto &category : categories) {
        int slot = 0;
        auto nextRoundId = [&] {
            if (roundId < (number + 1) * 1000) return roundId++;
            const int index = slot++;
            return (index < 32 ? 10000000 : 10100000) + categoryId * 32 + index % 32;
        };
        for (const auto &mode : {QString("1p"), QString("4p"), QString("8p")}) {
            QSet<QString> seen;
            const auto channel = channels.value(category.first, "Knowledge");
            const auto name = internalName(number, category.first);
            auto registerOrdinary = [&](const QString &type) {
                if (seen.contains(type))
                    return;
                seen.insert(type);
                calls << Call{{"AddRoundNew"}, {nextRoundId(), games[mode], channel, type, name, dir,
                                                category.second.ordinary}};
            };
            for (const auto &round : plans[mode])
                registerOrdinary(round.type);
            if (mixedDesign && mode != "1p") {
                // The named pack uses its own design, not the editable plan.
                // Every phase candidate needs a ticket for this subject.
                if (mode == "4p")
                    for (const auto &type : modRounds) registerOrdinary(type);
                registerOrdinary("PointBuilder");
                registerOrdinary("FinalCountdown");
                for (const auto &type : (mode == "8p" ? widePhaseOne : mixedPhaseOne)) registerOrdinary(type);
                for (const auto &type : (mode == "8p" ? widePhaseTwo : mixedPhaseTwo)) registerOrdinary(type);
            }
            if (mode == "1p")
                continue;
            const auto &classic = category.second.classic;
            for (auto it = classic.begin(); it != classic.end(); ++it)
                calls << Call{{"AddRoundNew"}, {nextRoundId(), games[mode], channel, it.key(), name, dir, it.value()}};
            if (!category.second.allThatApply.isEmpty())
                calls << Call{{"AddRoundNew"}, {nextRoundId(), games[mode], channel, AllThatApplyType, name, dir,
                                                category.second.allThatApply}};
            if (!category.second.pictureAnswers.isEmpty())
                calls << Call{{"AddRoundNew"}, {nextRoundId(), games[mode], channel, PictureAnswersType, name, dir,
                                                category.second.pictureAnswers}};
        }
        ++categoryId;
    }
    return calls;
}
// One global per game (BuzzRoundFix_<game>) stores ordered Type=flags pairs.
QByteArray roundFixSettings(const QMap<QString, QString> &games, const RoundPlans &plans) {
    LuaProto p;
    p.vararg = 2;
    p.stack = 2;
    for (const auto &mode : {QString("4p"), QString("8p")}) {
        QStringList rounds;
        for (const auto &round : plans[mode])
            rounds << QStringLiteral("%1=%2").arg(round.type).arg(roundSettings(round));
        const auto k = int(p.constants.size());
        p.constants << QVariant(rounds.join(',')) << QVariant("BuzzRoundFix_" + games[mode]);
        p.code << quint32(1 | (0 << 6) | (k << 14))        // LOADK r0, settings
               << quint32(7 | (0 << 6) | ((k + 1) << 14)); // SETGLOBAL r0, name
    }
    p.code << quint32(30 | (1 << 23)); // RETURN
    return writeLua(p);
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
    static const QSet<QString> titleIds{"BCES00647", "BCES00644", "BCES00645", "BCES00440", "BCUS98209"};
    return titleIds.contains(titleId);
}
const QString sharedTitleId = QStringLiteral("BCES00195");
constexpr auto installLockName = ".question-studio-install.lock";
void lockInstallDirectory(QLockFile &lock) {
    if (!lock.tryLock(0))
        fail(lock.error() == QLockFile::PermissionError
                 ? QCoreApplication::translate("PackBuilder", "Brak prawa zapisu w wybranym runtime.")
                 : QCoreApplication::translate("PackBuilder", "Inna instalacja paczki jest w toku."));
}
QString packBackupDirectory(const QString &root, const QString &titleId, int number) {
    const auto path = checkedPath(root, QDir(root).filePath("pack-backups/" + titleId + "/" + directoryName(number)));
    if (!QDir().mkpath(path))
        fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć kopii zapasowej starej paczki."));
    return path;
}
void validateCustomPackCategories(const QVector<Category> &categories, int number) {
    for (const auto &category : categories) {
        if (category.id < 500)
            fail(QCoreApplication::translate("PackBuilder", "Własna paczka używa kategorii zarezerwowanych dla gry."));
        if (category.pack != number)
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawny numer paczki w bazie pytań."));
    }
}
QVector<Category> customPackCategories(Archive &archive, const QString &language, int number) {
    const auto categories = validatedCategories(archive, language);
    validateCustomPackCategories(categories, number);
    return categories;
}
struct PackIdentity {
    QString language;
    int number;
    QVector<Category> categories;
};
PackIdentity identifyPack(Archive &archive) {
    const auto slotsFound = categoryLanguageSlots(archive);
    static const QRegularExpression languagePattern("^[A-Z]{3}$");
    if (slotsFound.size() != 1 || !languagePattern.match(slotsFound.first()).hasMatch())
        fail(QCoreApplication::translate("PackBuilder", "Nie udało się ustalić języka i numeru paczki."));
    const auto language = slotsFound.first();
    const auto categories = validatedCategories(archive, language);
    const int number = categories.isEmpty() ? 0 : categories.first().pack;
    if (number < 101 || number > 9999 || !buzzPackRegisters(archive, language, number, directoryName(number)))
        fail(QCoreApplication::translate("PackBuilder", "Niepoprawny numer paczki w bazie pytań."));
    validateCustomPackCategories(categories, number);
    return {language, number, categories};
}
QRegularExpressionMatch matchPackFileName(const QString &fileName) {
    static const QRegularExpression pattern("^([A-Z]{3})PACK([0-9]{4})\\.edat$");
    return pattern.match(fileName);
}
QString installPath(const QString &root, const QString &titleId, int number, const QString &fileName) {
    return QDir(root).filePath("dev_hdd0/game/" + titleId + "/USRDIR/" + directoryName(number) + "/" + fileName);
}
QList<QFileInfo> installedPackCandidates(const QDir &usrdir) {
    static const QRegularExpression packFolder("^PACK([0-9]{4})$", QRegularExpression::CaseInsensitiveOption);
    auto folders = usrdir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    folders.prepend(QFileInfo(usrdir.absolutePath()));
    QList<QFileInfo> files;
    for (const auto &folder : folders) {
        const int folderNumber = packFolder.match(folder.fileName()).captured(1).toInt();
        for (const auto &file : QDir(folder.absoluteFilePath()).entryInfoList({"*.edat"}, QDir::Files)) {
            const auto match = matchPackFileName(file.completeBaseName().toUpper() + ".edat");
            if (folderNumber >= 101 || match.captured(2).toInt() >= 101)
                files << file;
        }
    }
    return files;
}
void verifyInstalledPack(InstalledPack &info, const QString &root, const QFileInfo &file) {
    try {
        Archive archive(checkedPath(root, info.path));
        if (!archive.entries.contains(categoryEntry(info.language))) {
            const auto languages = categoryLanguageSlots(archive);
            if (languages.size() != 1)
                fail(QCoreApplication::translate("PackBuilder", "Nie udało się ustalić języka i numeru paczki."));
            info.language = languages.first();
        }
        const auto categories = validatedCategories(archive, info.language);
        const int number = categories.first().pack;
        if (number < 101 || number > 9999)
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawny numer paczki w bazie pytań."));
        validateCustomPackCategories(categories, number);
        info.number = number;
        const auto folder = directoryName(number);
        const auto name = packFileName(info.language, number);
        if (file.fileName() != name || file.dir().dirName() != folder) {
            info.removalError = QCoreApplication::translate(
                "PackBuilder", "Archiwum ma numer %1 i powinno znajdować się pod ścieżką %2.")
                                    .arg(number).arg(folder + "/" + name);
            info.verificationIssues << info.removalError;
        }
        try {
            if (!buzzPackRegisters(archive, info.language, number, folder))
                info.verificationIssues << QCoreApplication::translate(
                    "PackBuilder", "Wewnętrzna rejestracja paczki nie zgadza się z numerem %1.").arg(number);
        } catch (const std::runtime_error &error) {
            info.verificationIssues << QString::fromUtf8(error.what());
        }
        try {
            const auto title = buzzPackTitle(archive, info.language, number).simplified();
            if (!title.isEmpty())
                info.title = title;
        } catch (const std::runtime_error &) {
            // The filename is enough to identify a pack with damaged display text.
        }
    } catch (const std::runtime_error &error) {
        info.removalError = QString::fromUtf8(error.what());
        info.verificationIssues << info.removalError;
    }
}
struct NumberedPack {
    int number;
    QString path;
};
QVector<NumberedPack> numberedPacks(const QString &directory, const QString &languageSlot, bool namedFolders) {
    if (directory.isEmpty())
        return {};
    static const QRegularExpression saved(R"(^PACK([0-9]{4})(?: - .+)?$)");
    static const QRegularExpression installed(R"(^PACK([0-9]{4})$)");
    const auto &pattern = namedFolders ? saved : installed;
    const auto prefix = languageSlot.isEmpty() ? QString("???") : languageSlot;
    QVector<NumberedPack> packs;
    for (const auto &folder : QDir(directory).entryInfoList({"PACK*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto match = pattern.match(folder.fileName());
        const int number = match.captured(1).toInt();
        if (number < 101)
            continue;
        QStringList names{packFileName(prefix, number)};
        if (namedFolders)
            names << prefix + directoryName(number) + ".pkg";
        const auto files = QDir(folder.absoluteFilePath()).entryInfoList(names, QDir::Files);
        for (const auto &file : files)
            packs << NumberedPack{number, file.absoluteFilePath()};
    }
    return packs;
}
QVector<NumberedPack> packsInUse(const QString &outputDirectory, const QString &runtimeRoot,
                                 const QString &titleId, const QString &languageSlot) {
    auto packs = numberedPacks(outputDirectory, languageSlot, true);
    if (!runtimeRoot.isEmpty() && isSupportedTitleId(titleId)) {
        const QDir games(QDir(runtimeRoot).filePath("dev_hdd0/game"));
        for (const auto &title : {titleId, sharedTitleId})
            packs += numberedPacks(games.filePath(title + "/USRDIR"), languageSlot, false);
    }
    return packs;
}
int availableCategoryBase(const QVector<NumberedPack> &packs, const QString &language, int number, int count,
                          const QMap<int, Category> &templateCategories) {
    QSet<int> occupied;
    for (const auto &pack : packs) {
        if (pack.number == number) continue; // Rebuilding this slot may reuse its own IDs.
        try {
            Archive archive(pack.path);
            for (const auto &category : validatedCategories(archive, language))
                occupied.insert(category.id);
        } catch (const std::runtime_error &) {
            // An unreadable saved pack does not provide category IDs. The installer validates installed packs.
        }
    }
    const int preferred = number <= 105 ? 500 + (number - 101) * 100 : 500;
    const auto available = [&](int base) {
        if (base > 1000 - count)
            return false;
        for (int id = base; id < base + count; ++id)
            if (occupied.contains(id) || templateCategories.contains(id))
                return false;
        return true;
    };
    if (available(preferred))
        return preferred;
    for (int base = 500; base <= 1000 - count; ++base)
        if (available(base))
            return base;
    fail(QCoreApplication::translate("PackBuilder", "Brak wolnych identyfikatorów kategorii dla tej paczki."));
}
} // namespace
QString templateLanguageSlot(const QString &path, const QString &contentLanguage) {
    if (QFileInfo(path).isFile()) {
        try {
            return languageFolder(Archive(path), languageCode(contentLanguage));
        } catch (const std::runtime_error &) {
            // The builder reports the specific archive error when the user builds.
        }
    }
    return {};
}
QString packFileName(const QString &languageSlot, int number) {
    return languageSlot + directoryName(number) + ".edat";
}
QString installFileName(const QString &source) {
    try {
        Archive archive(source);
        const auto info = identifyPack(archive);
        return packFileName(info.language, info.number);
    } catch (const std::exception &) {
        return {}; // installPack reports the validation error in the worker.
    }
}
InstalledPackList installedPacks(const QString &runtimeRoot, const QString &titleId) {
    InstalledPackList result;
    const auto root = QFileInfo(runtimeRoot).canonicalFilePath();
    if (root.isEmpty() || !usableRuntime(QDir(root))) {
        result.error = QCoreApplication::translate("PackBuilder", "Wybierz katalog runtime zawierający dev_hdd0.");
        return result;
    }
    if (!isSupportedTitleId(titleId)) {
        result.error = QCoreApplication::translate("PackBuilder", "Wybierz obsługiwany identyfikator gry Quiz World.");
        return result;
    }
    const QDir games(QDir(root).filePath("dev_hdd0/game"));
    QMap<QPair<QString, int>, int> slotsInUse;
    for (const auto &title : {titleId, sharedTitleId}) {
        for (const auto &file : installedPackCandidates(QDir(games.filePath(title + "/USRDIR")))) {
            const auto match = matchPackFileName(file.completeBaseName().toUpper() + ".edat");
            InstalledPack info;
            info.path = file.absoluteFilePath();
            info.title = file.fileName();
            info.language = match.captured(1);
            info.titleId = title;
            verifyInstalledPack(info, root, file);
            if (info.number)
                ++slotsInUse[{info.language, info.number}];
            result.packs << std::move(info);
        }
    }
    for (auto &pack : result.packs)
        if (pack.number && slotsInUse.value({pack.language, pack.number}) > 1)
            pack.verificationIssues << QCoreApplication::translate(
                "PackBuilder", "Więcej niż jedna paczka w tym języku używa numeru %1.").arg(pack.number);
    std::sort(result.packs.begin(), result.packs.end(), [](const InstalledPack &a, const InstalledPack &b) {
        return std::make_tuple(!a.number, a.number, a.language, a.path) <
               std::make_tuple(!b.number, b.number, b.language, b.path);
    });
    return result;
}
QString removeInstalledPack(const QString &runtimeRoot, const QString &titleId, const QString &fileName,
                            QString *error) {
    try {
        const auto root = QFileInfo(runtimeRoot).canonicalFilePath();
        if (root.isEmpty() || !QDir(QDir(root).filePath("dev_hdd0")).exists())
            fail(QCoreApplication::translate("PackBuilder", "Wybierz katalog runtime zawierający dev_hdd0."));
        if (!isSupportedTitleId(titleId) && titleId != sharedTitleId)
            fail(QCoreApplication::translate("PackBuilder", "Wybierz obsługiwany identyfikator gry Quiz World."));
        const auto match = matchPackFileName(fileName);
        const int number = match.captured(2).toInt();
        if (number < 101)
            fail(QCoreApplication::translate("PackBuilder", "Nazwa paczki musi mieć postać LANGPACKnnnn.edat."));
        QLockFile lock(QDir(root).filePath(installLockName));
        lockInstallDirectory(lock);
        const auto source = checkedPath(root, installPath(root, titleId, number, fileName));
        {
            Archive archive(source);
            customPackCategories(archive, match.captured(1), number);
        }
        const auto backups = packBackupDirectory(root, titleId, number);
        QTemporaryDir removed(QDir(backups).filePath("removed-XXXXXX"));
        if (!removed.isValid())
            fail(removed.errorString());
        QFile pack(source);
        const auto backup = removed.filePath(fileName);
        if (!pack.rename(backup))
            fail(pack.errorString());
        removed.setAutoRemove(false);
        return backup;
    } catch (const std::exception &exception) {
        if (error)
            *error = QString::fromUtf8(exception.what());
        return {};
    }
}
bool hasInstalledPack(const QString &runtimeRoot, const QString &titleId, const QString &fileName) {
    const auto match = matchPackFileName(fileName);
    const int number = match.captured(2).toInt();
    return !runtimeRoot.isEmpty() && isSupportedTitleId(titleId) && number >= 101 &&
           QFileInfo(installPath(runtimeRoot, titleId, number, fileName)).isFile();
}
int nextAvailablePackNumber(const QString &outputDirectory, const QString &runtimeRoot,
                            const QString &titleId, const QString &languageSlot) {
    QSet<int> occupied;
    for (const auto &pack : packsInUse(outputDirectory, runtimeRoot, titleId, languageSlot))
        occupied.insert(pack.number);
    for (int number = 101; number <= 9999; ++number)
        if (!occupied.contains(number))
            return number;
    return 0;
}
QVariantMap BuildResult::map() const {
    return {{"error", error},
            {"path", path},
            {"installedPath", installedPath},
            {"pkgPath", pkgPath},
            {"pkgQuestions", pkgQuestions},
            {"nativePkg", nativePkg},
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
        if (!question.includedIn(language))
            continue;
        question.switchLanguage(language);
        if (missingBuildLanguage(question)) {
            ++result.missingLanguage;
            continue;
        }
        question.resolveSharedMedia();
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

static BuildResult buildVariant(BuildRequest request, bool native, const Progress &progress,
                                std::atomic_bool *externalCancel) {
    if (native) {
        request.modIds.clear();
        request.splitMods = false;
        request.includeClassicMedia = request.includeQuizTvRoundMedia = false;
        request.introVoice.clear();
        request.hostLines.clear();
    }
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
        if (request.number < 101 || request.number > 9999 ||
            (!request.automaticNumber && !request.automaticCategoryBase &&
             (request.categoryBase < 500 || request.categoryBase > 999)))
            fail(QCoreApplication::translate("PackBuilder",
                                             "Numer własnej paczki: 101–9999; baza kategorii: 500–999."));
        if (!request.saveCopy && !request.install && !request.savePkg)
            fail(QCoreApplication::translate("PackBuilder", "Wybierz zapis kopii lub instalację paczki."));
        if ((request.saveCopy || request.savePkg) &&
            (request.outputDirectory.isEmpty() || request.templatePath.isEmpty()))
            fail(QCoreApplication::translate("PackBuilder", "Wybierz szablon gry i katalog wyjściowy."));
        if (request.install && request.runtimeRoot.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Wybierz katalog runtime zawierający dev_hdd0."));
        ps3::GameKey pkgKey;
        if (request.savePkg) {
            if (!isSupportedTitleId(request.titleId)) fail("Unsupported title ID");
            pkgKey = ps3::packageKey();
        }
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
        const auto validPair = [&cats](int subject, int category) {
            const auto root = cats.constFind(subject), child = cats.constFind(category);
            return root != cats.cend() && !root->parent && child != cats.cend() && child->parent == subject;
        };
        for (auto q : request.document.questions) {
            checkCancelled(cancel);
            if (!q.includedIn(code))
                continue;
            q.switchLanguage(code);
            if (missingBuildLanguage(q)) {
                ++result.skipped;
                continue;
            }
            q.resolveSharedMedia();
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
            if (request.narrateMissing && !q.speech.isEmpty() && !QFileInfo(q.speech).isFile() &&
                (!q.text.trimmed().isEmpty() || !q.ttsText.trimmed().isEmpty()))
                q.speech.clear();
            if (const auto problem = buildContentProblem(q); !problem.isEmpty()) {
                exclude(q, problem);
                continue;
            }
            if (native) {
                if (!convertActiveForQuizWorld(q)) {
                    exclude(q, unsupportedAnswersWarning(1));
                    continue;
                }
                if (const auto problem = buildContentProblem(q); !problem.isEmpty()) {
                    exclude(q, problem);
                    continue;
                }
            }
            if (!validPair(q.subjectId, q.categoryId)) {
                exclude(q, QCoreApplication::translate(
                    "PackBuilder", "Pytanie %1 wymaga mapowania kategorii na wybrany szablon Quiz World.").arg(q.id));
                continue;
            }
            const auto invalid = std::find_if(q.alsoIn.cbegin(), q.alsoIn.cend(), [&](const auto &pair) {
                return !validPair(pair.first, pair.second);
            });
            if (invalid != q.alsoIn.cend()) {
                exclude(q, QCoreApplication::translate("PackBuilder", "Niepoprawna dodatkowa kategoria %1 / %2.")
                               .arg(invalid->first).arg(invalid->second));
                continue;
            }
            q.alsoIn = cleanAlsoIn(q.alsoIn, q.subjectId, q.categoryId);
            identities.insert(q.id);
            questions << q;
        }
        requireQuestions(questions);

        // Count physical entries before allocating copies. With skipInvalid, media
        // failures can still remove whole questions and all of their assignments.
        const auto checkQuestionLimit = [&questions] {
            qsizetype entries = questions.size();
            for (const auto &q : questions) {
                entries += q.alsoIn.size();
                if (entries >= 99999)
                    fail(QCoreApplication::translate("PackBuilder", "Paczka zawiera za dużo pytań."));
            }
        };
        if (!request.skipInvalid)
            checkQuestionLimit();

        const auto ffmpeg = request.ffmpeg.isEmpty() ? defaultFfmpeg() : request.ffmpeg;
        const double gain = request.document.packExtra["speech_gain_db"].toDouble(0);
        if (!std::isfinite(gain) || gain < -24 || gain > 24)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Wzmocnienie nagrań musi mieścić się w zakresie −24…24 dB."));
        report(5, QCoreApplication::translate("PackBuilder", "Kodowanie nagrań…"));
        recoverClassicNarrations(questions, cancel, request.narrateMissing);
        const auto sourceNarrationErrors = recoverPspNarrationsForBuild(questions, cancel);
        if (!sourceNarrationErrors.isEmpty()) {
            questions.removeIf([&](const Question &q) {
                const auto error = sourceNarrationErrors.constFind(q.id);
                if (error == sourceNarrationErrors.constEnd() ||
                    (request.narrateMissing && q.speech.isEmpty() &&
                     (!q.text.trimmed().isEmpty() || !q.ttsText.trimmed().isEmpty())))
                    return false;
                exclude(q, *error);
                return true;
            });
            requireQuestions(questions);
        }
        // Cache by the actual reference, transcript, locale and spoken line.
        // Generated files are local to Studio and never replace project recordings.
        VoiceProfile host;
        QString referenceKey;
        const auto narrate = [&](const QStringList &lines, int stage) {
            QStringList files;
            if (lines.isEmpty()) return files;
            if (referenceKey.isEmpty()) {
                host = omniVoiceInstalledProfile(code, request.templatePath, request.runtimeRoot);
                if (!host.ready()) host = omniVoiceProfile(code);
                if (!host.ready()) fail("OmniVoice: no Quiz World recording or saved profile for " + code);
                referenceKey = digestFile(host.recording) + "/" + code + "/" + host.transcript;
            }
            const auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
            const auto dir = QDir(root).filePath("host-voice-v1");
            if (root.isEmpty() || !QDir().mkpath(dir)) fail("Cannot create OmniVoice cache");
            QSet<QString> queued;
            QVector<VoiceJob> jobs;
            for (const auto &line : lines) {
                if (line.trimmed().isEmpty()) fail("Missing host text for " + code);
                const auto key = QCryptographicHash::hash((referenceKey + QChar(0) + line).toUtf8(),
                                                          QCryptographicHash::Sha256).toHex();
                const auto path = QDir(dir).filePath(QString::fromLatin1(key) + ".wav");
                files << path;
                if (queued.contains(path)) continue;
                QFile cached(path);
                if (cached.open(QIODevice::ReadOnly) && cached.size() > 44) {
                    const auto header = cached.read(12);
                    if (header.startsWith("RIFF") && header.endsWith("WAVE") &&
                        quint64(u32(header, 4, false)) + 8 == quint64(cached.size()))
                        continue;
                }
                queued.insert(path);
                jobs << VoiceJob{line, path};
            }
            if (!jobs.isEmpty()) {
                const auto batch = generateOmniVoice(omniVoicePython(), ffmpeg, code, host, jobs, cancel,
                    [&](int done, int total) { report(stage, QString("OmniVoice %1/%2").arg(done).arg(total)); });
                checkCancelled(cancel);
                if (batch.written.size() != jobs.size()) fail("OmniVoice: " + batch.errors.join("\n"));
            }
            return files;
        };
        if (request.narrateMissing) {
            QStringList lines;
            QVector<int> indices;
            for (int i = 0; i < questions.size(); ++i) {
                const auto &q = questions.at(i);
                if (!q.speech.isEmpty()) continue;
                const auto line = q.ttsText.trimmed().isEmpty() ? q.text.trimmed() : q.ttsText.trimmed();
                if (line.isEmpty()) continue;
                indices << i;
                lines << line;
            }
            const auto files = narrate(lines, 5);
            for (int i = 0; i < indices.size(); ++i) questions[indices[i]].speech = files[i];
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
        // Add an export-only deck after narration recovery. The original
        // records, translations and clean clips remain available as before.
        QHash<QString, QString> warpSource;
        if (request.addTuneWarp && !native) {
            for (qsizetype i = 0, count = questions.size(); i < count; ++i) {
                if (!questions[i].canAddTuneWarp() || questions[i].music.isEmpty()) continue;
                auto copy = questions[i];
                copy.id += "#warp";
                while (identities.contains(copy.id)) copy.id += "_";
                identities.insert(copy.id);
                warpSource.insert(copy.id, questions[i].id);
                copy.extra.remove("shared_rollover");
                copy.extra["round_type"] = "TuneWarp";
                questions << copy;
            }
            if (!request.skipInvalid) checkQuestionLimit();
        }
        requireQuestions(questions);

        QString outputRoot;
        if (request.saveCopy || request.savePkg) {
            if (!QDir().mkpath(request.outputDirectory))
                fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu wyjściowego."));
            outputRoot = QDir::fromNativeSeparators(QFileInfo(request.outputDirectory).canonicalFilePath());
            if (outputRoot.isEmpty())
                fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu wyjściowego."));
            if (QRegularExpression("/(dev_hdd0|dev_bdvd|PS3_GAME/USRDIR)(/|$)",
                                   QRegularExpression::CaseInsensitiveOption)
                    .match(outputRoot)
                    .hasMatch())
                fail(QCoreApplication::translate(
                    "PackBuilder",
                    "Buduj poza katalogami danych gry. Do instalacji użyj instalatora z kopią zapasową."));
        }
        const QDir stagingRoot(request.saveCopy || request.savePkg ? outputRoot : QDir::tempPath());
        QTemporaryDir temporary(stagingRoot.filePath(".studio-build-XXXXXX"));
        if (!temporary.isValid())
            fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu roboczego paczki."));
        const auto fileName = packFileName(language, request.number);
        auto candidate = temporary.filePath(fileName);
        ArchiveWriter writer(candidate);
        Entries entries;
        // A single recording may occur in multiple rounds. Never replace the
        // clean version with the warped variant, even when both share a path.
        const auto warp = [](const Question &q) {
            return q.classicRound() == "TuneWarp" && !q.extra["warped_clip"].toBool();
        };
        const auto clipKey = [&](const Question &q) {
            return (warp(q) ? QStringLiteral("warp:") : QStringLiteral("clean:")) + q.music;
        };
        QHash<QString, QByteArray> musicClips;
        QHash<QString, QString> musicErrors;
        questions.removeIf([&](const Question &q) {
            if (q.music.isEmpty())
                return false;
            checkCancelled(cancel);
            if (!musicClips.contains(clipKey(q)) && !musicErrors.contains(clipKey(q))) {
                try {
                    musicClips.insert(clipKey(q), encodeMusic(q.music, ffmpeg, cancel, warp(q)));
                } catch (const MediaEnvironmentError &) {
                    throw;
                } catch (const std::exception &e) {
                    checkCancelled(cancel);
                    musicErrors.insert(clipKey(q), QString::fromUtf8(e.what()));
                }
            }
            if (musicClips.contains(clipKey(q)))
                return false;
            exclude(q, musicErrors.value(clipKey(q)));
            return true;
        });
        requireQuestions(questions);
        QStringList moviePaths;
        QHash<QString, int> movies;
        QSet<QString> seenMovies;
        for (const auto &q : questions) {
            if (!q.video.isEmpty() && !seenMovies.contains(q.video)) {
                seenMovies.insert(q.video);
                moviePaths << q.video;
            }
        }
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
                    rejectMovie(QCoreApplication::translate("PackBuilder",
                        "Paczka może zawierać najwyżej %1 różnych filmów do pytań.").arg(MovieAssetsPerPack));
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
                const int asset = movieAssetId(request.number, movies.size());
                movies.insert(path, asset);
                writer.add(movieEntry(language, asset), bytes);
            }
            questions.removeIf([&](const Question &q) {
                const auto it = invalidMovies.constFind(q.video);
                if (it == invalidMovies.cend())
                    return false;
                exclude(q, it.value());
                return true;
            });
        }
        // A reveal uses consecutive intra frames, so it works with the native
        // video wall. The last frame is the original still for reimport.
        QHash<QString, QString> revealStart;
        QStringList images;
        for (const auto &q : questions) {
            if (!q.revealRound()) continue;
            QImageReader reader(q.image);
            reader.setAutoTransform(true);
            auto original = reader.read();
            if (original.isNull()) continue; // pictureSheet handles skipInvalid
            original = original.scaled(640, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            const int start = images.size();
            for (int step = 0; step < 12; ++step) {
                QImage frame;
                if (q.classicRound() == "Virus") {
                    int width = 6 + step * step;
                    frame = original.scaledToWidth(width, Qt::SmoothTransformation).scaled(original.size());
                } else {
                    frame = original.convertToFormat(QImage::Format_RGB32);
                    QPainter paint(&frame);
                    static const int order[] = {5,2,8,7,0,10,3,9,4,11,1,6};
                    for (int n = step; n < 12; ++n) {
                        const int x = order[n] % 4, y = order[n] / 4;
                        const QRect tile(QPoint(x*frame.width()/4,y*frame.height()/3),
                                         QPoint((x+1)*frame.width()/4-1,(y+1)*frame.height()/3-1));
                        paint.fillRect(tile, QColor("#172042"));
                        paint.fillRect(tile.adjusted(2,2,-2,-2), QColor("#5848bc"));
                        // The CLI can build packs without any system fonts installed.
                        paint.setPen(Qt::NoPen);
                        paint.setBrush(QColor("#9689f1"));
                        const int radius = std::min(tile.width(), tile.height()) / 10;
                        paint.drawEllipse(tile.center(), radius, radius);
                    }
                }
                auto path = temporary.filePath(QString("reveal-%1-%2.png").arg(start).arg(step));
                if (!frame.save(path)) fail("Could not write reveal frame");
                if (!step) revealStart.insert(q.id,path);
                images << path;
            }
            images << q.image;
        }
        QSet<QString> seenImages;
        for (const auto &q : questions) {
            if (q.classicRound() != "HigherLower" && !revealStart.contains(q.id) &&
                q.video.isEmpty() && !q.image.isEmpty() && !seenImages.contains(q.image)) {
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
        // The resource-based planner excludes pictures already used this round.
        // Give every comparison its own frame even if the board is reused.
        const int firstComparison = images.size();
        for (const auto &q : questions) {
            if (q.classicRound() != "HigherLower" || q.image.isEmpty())
                continue;
            images << q.image;
        }
        if (!images.isEmpty()) {
            report(73, QCoreApplication::translate("PackBuilder", "Tworzenie planszy obrazków…"));
            const auto sheet = language + "/QUESTIONASSETS/VIDEO/pics002.sdi";
            QHash<QString, QString> invalidImages;
            auto bytes = pictureSheet(archive.read(sheet), images, ffmpeg, cancel,
                                      request.skipInvalid ? &invalidImages : nullptr, firstComparison);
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
        if (request.skipInvalid)
            checkQuestionLimit();
        // Copies share one speech ID, including when a dedicated silent clip is needed.
        QHash<QString, QString> copyOf;
        QSet<QString> sharedNarration;
        for (qsizetype i = 0, originals = questions.size(); i < originals; ++i) {
            const auto source = questions[i];
            int n = 0;
            for (const auto &[subject, category] : source.alsoIn) {
                auto copy = source;
                do {
                    copy.id = source.id + QStringLiteral("#also") + QString::number(++n);
                } while (identities.contains(copy.id) || copyOf.contains(copy.id));
                copy.subjectId = subject;
                copy.categoryId = category;
                copy.alsoIn.clear();
                copyOf.insert(copy.id, source.id);
                sharedNarration.insert(source.id);
                questions << copy;
            }
        }
        // Resolve indices after unreadable images have been removed.
        QHash<QString, int> comparisonSlots;
        int slot = images.size() - std::count_if(questions.cbegin(), questions.cend(), [&](const Question &q) {
            return q.classicRound() == "HigherLower" && !copyOf.contains(q.id);
        });
        for (const auto &q : questions) {
            if (q.classicRound() == "HigherLower" && !copyOf.contains(q.id))
                comparisonSlots.insert(q.id, ++slot);
        }
        QVector<const Question *> pictureAnswerQuestions;
        QMap<QString, int> classic;
        QJsonObject explanations;
        QByteArray reveal;
        QMap<QString, QByteArray> decks;
        QSet<int> sharedRollover;
        bool hasAllThatApply = false;
        for (const auto &q : questions) {
            if (q.pictureAnswers())
                pictureAnswerQuestions << &q;
            hasAllThatApply |= q.allThatApply();
            if (!q.classicRound().isEmpty())
                classic.insert(q.classicRound(), 0);
            else if (q.extra["shared_rollover"].toBool() && kindOf(q) == RoundKind::Ordinary)
                sharedRollover.insert(q.subjectId);
        }
        // An explicitly authored deck takes precedence over shared PSP trivia.
        if (classic.contains("Rollover")) sharedRollover.clear();
        if (!sharedRollover.isEmpty()) classic.insert("Rollover", 0);
        const auto modRounds = mods::rounds(request.runtimeRoot, request.modIds, code);
        const bool mixedDesign = !modRounds.isEmpty() || !classic.isEmpty() || hasAllThatApply || !pictureAnswerQuestions.isEmpty();
        if (native && mixedDesign)
            fail("PKG: unexpected mod dependency after Quiz World conversion");
        if (mixedDesign) {
            games["4p"] = QString("p%1QtvWideGame4p").arg(request.number);
            games["8p"] = QString("p%1QtvWideGame8p").arg(request.number);
        }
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
        QTemporaryDir overviews;
        if (!pictureAnswerQuestions.isEmpty()) {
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
        // A subject needs one default QAK for the native rounds. Music modes
        // already contain ordinary four-choice rows and streamed song IDs.
        // Reuse a whole bank so rebuilding/importing never duplicates cards.
        QMap<int, RoundKind> defaultBank;
        for (int root : roots) {
            QMap<RoundKind, int> songs;
            bool ordinary = false, text = false;
            for (const auto &q : questions) {
                if (q.subjectId != root) continue;
                const auto kind = kindOf(q);
                if (kind == RoundKind::Ordinary) {
                    ordinary = true;
                    if (q.image.isEmpty() && q.video.isEmpty() && q.music.isEmpty()) text = true;
                }
                if ((kind == RoundKind::Ordinary || kind == RoundKind::NameThatTune ||
                     kind == RoundKind::NameThatArtist || kind == RoundKind::TuneWarp) &&
                    !q.music.isEmpty() && q.image.isEmpty() && q.video.isEmpty())
                    ++songs[kind];
            }
            auto bank = RoundKind::Ordinary;
            if (!ordinary) {
                for (auto kind : {RoundKind::NameThatTune, RoundKind::NameThatArtist})
                    if (songs.value(kind) > songs.value(bank)) bank = kind;
                if (!songs.value(bank) && songs.value(RoundKind::TuneWarp)) bank = RoundKind::TuneWarp;
            }
            defaultBank.insert(root, bank);
            if (!text && !songs.value(bank) &&
                (!ordinary || !classic.isEmpty() || hasAllThatApply || !pictureAnswerQuestions.isEmpty()))
                fail(QCoreApplication::translate(
                         "PackBuilder",
                         "Do finału w kategorii %1 dodaj zwykłe pytania tekstowe lub muzyczne z jedną poprawną odpowiedzią.")
                         .arg(cats[root].name));
        }
        auto usedRoots = roots.values();
        std::sort(usedRoots.begin(), usedRoots.end(), [&](int a, int b) {
            return cats[a].round == cats[b].round ? a < b : cats[a].round < cats[b].round;
        });
        QMap<int, int> remap, roundOf;
        QVector<int> categoryOrder;
        for (int r : usedRoots) {
            roundOf[r] = roundOf.size() + 1;
            categoryOrder << r;
            QSet<int> children;
            for (const auto &q : questions)
                if (q.subjectId == r)
                    children.insert(q.categoryId);
            auto list = children.values();
            std::sort(list.begin(), list.end());
            categoryOrder << list;
        }
        const int count = categoryOrder.size();
        if (count > studio::maxPackCategories)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Kategorie paczki nie mieszczą się w rejestrze 1–999."));
        const int categoryBase = request.automaticNumber || request.automaticCategoryBase
            ? availableCategoryBase(packsInUse(outputRoot, request.runtimeRoot, request.titleId, language),
                                    language, request.number, count, cats)
            : request.categoryBase;
        if (categoryBase + count > 1000)
            fail(QCoreApplication::translate("PackBuilder",
                                             "Kategorie paczki nie mieszczą się w rejestrze 1–999."));
        for (int i = 0; i < count; ++i)
            remap[categoryOrder[i]] = categoryBase + i;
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
        // A single card per subject has no alternative to draw. Preserve
        // the stock layout for these packs and for native console builds.
        const bool trackHistory = !native && (mixedDesign || questions.size() > roots.size() ||
            std::any_of(questions.cbegin(), questions.cend(), [](const Question &q) { return !q.music.isEmpty(); }));
        QMap<QString, quint32> speech;
        bool silence = false;
        for (int i = 0; i < questions.size(); ++i) {
            const auto &id = questions[i].id;
            if (const auto original = copyOf.constFind(id); original != copyOf.cend()) {
                speech[id] = speech.value(*original);
                continue;
            }
            // The game exposes speech IDs to Lua, including for silent cards.
            // Alternate routes must identify the original even in other VMs.
            if (warpSource.contains(id) && speech.contains(warpSource.value(id))) {
                speech[id] = speech.value(warpSource.value(id));
                continue;
            }
            const auto recording = audioById.take(warpSource.value(id, id));
            const bool own = trackHistory || !recording.isEmpty() || sharedNarration.contains(id);
            speech[id] = request.number * 100000 + (own ? i + 1 : 0);
            if (!own)
                silence = true;
            else
                entries << qMakePair(speechBase + QString::number(6000000000ll + speech[id]) + ".rsf",
                                     recording.isEmpty() ? silentSpeech() : recording);
        }
        if (silence)
            entries << qMakePair(speechBase + QString::number(6000000000ll + request.number * 100000) +
                                     ".rsf",
                                 silentSpeech());
        QHash<QString, int> musicAssets;
        for (const auto &q : questions) {
            if (q.music.isEmpty() || musicAssets.contains(clipKey(q)))
                continue;
            checkCancelled(cancel);
            if (musicAssets.size() >= MusicAssetsPerPack)
                fail(QCoreApplication::translate("PackBuilder", "Paczka zawiera za dużo różnych klipów muzycznych."));
            const int asset = FirstMusicAsset + (request.number - 101) * MusicAssetsPerPack + musicAssets.size();
            musicAssets.insert(clipKey(q), asset);
            entries << qMakePair(musicEntry(language, asset), musicClips.take(clipKey(q)));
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
        QMap<QString, int> musicLimits;
        int nextRoundNumber = usedRoots.size();
        QVector<QPair<QString, QVector<RoundQuestion>>> roundFiles;
        QVector<int> roundNumbers;
        for (int root : usedRoots) {
            QString plain = cats[root].name.toLower();
            plain.remove(QRegularExpression("[^a-z]"));
            for (const auto kind : {RoundKind::Ordinary, RoundKind::AllThatApply, RoundKind::PictureAnswers,
                                    RoundKind::TopRank, RoundKind::FactOrFiction, RoundKind::HigherLower,
                                    RoundKind::Globetrotter, RoundKind::Rollover, RoundKind::Virus, RoundKind::PicturePerfect,
                                    RoundKind::TuneWarp, RoundKind::WatchIt, RoundKind::NameThatTune, RoundKind::NameThatArtist}) {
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
                                           : kind == RoundKind::HigherLower ? "h"
                                           : kind == RoundKind::Globetrotter ? "g"
                                           : kind == RoundKind::Rollover ? "r"
                                           : kind == RoundKind::Virus ? "v"
                                           : kind == RoundKind::TuneWarp ? "tw"
                                           : kind == RoundKind::WatchIt ? "wi"
                                           : kind == RoundKind::NameThatTune ? "nt"
                                           : kind == RoundKind::NameThatArtist ? "na"
                                           : kind == RoundKind::PicturePerfect ? "p" : "s")
                                      .arg(plain)
                                      .left(24);
                if (filenames.contains(name))
                    fail(QCoreApplication::translate("PackBuilder", "Powtórzona nazwa pliku rundy."));
                filenames.insert(name);
                if (classicNames.contains(kind)) {
                    files[root].classic[classicNames[kind]] = name;
                    ++classic[classicNames[kind]];
                    // The title shares one default per round type across all subjects.
                    // A short legacy deck must not cycle back to the same cards.
                    if (group.first().musicRound()) {
                        const auto type = classicNames[kind];
                        musicLimits[type] = std::min(musicLimits.value(type, 6), int(group.size()));
                    }
                } else if (kind == RoundKind::AllThatApply)
                    files[root].allThatApply = name;
                else if (kind == RoundKind::PictureAnswers)
                    files[root].pictureAnswers = name;
                std::stable_sort(group.begin(), group.end(), [](const Question &a, const Question &b) {
                    return (!a.image.isEmpty() || !a.video.isEmpty() || !a.music.isEmpty()) &&
                             b.image.isEmpty() && b.video.isEmpty() && b.music.isEmpty();
                });
                QVector<RoundQuestion> round;
                QByteArray deck, rollover;
                for (const auto &q : group) {
                    const auto order = q.writtenAnswerOrder();
                    QStringList answers;
                    int mask = 0;
                    for (int i = 0; i < 4; ++i) {
                        answers << q.answers[order[i]];
                        if (q.isCorrect(order[i]))
                            mask |= 1 << i;
                    }
                    const int movie = movies.value(q.video);
                    const int slot = movie || q.image.isEmpty() ? 0
                                     : q.revealRound() ? images.indexOf(revealStart.value(copyOf.value(q.id,q.id))) + 1
                                     : kind == RoundKind::HigherLower ? comparisonSlots.value(copyOf.value(q.id,q.id))
                                                                     : images.indexOf(q.image) + 1;
                    const int music = musicAssets.value(clipKey(q));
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
                    // The player selects a card independently of the QAK cursor.
                    // Keep media on that card, using pack-local frame and stream IDs.
                    const bool shared = kind == RoundKind::Ordinary && sharedRollover.contains(root) &&
                                        q.extra["shared_rollover"].toBool();
                    if (q.choiceRound() || q.musicRound() || shared || (classic.contains("PicturePerfect") &&
                        kind == RoundKind::Ordinary && !slot && !movie && !music)) {
                        const auto quote = [](QString value) {
                            QByteArray out("'");
                            for (auto c : value.simplified().toUtf8()) {
                                const auto v = static_cast<unsigned char>(c);
                                if (v < 32 || v == 39 || v == 92)
                                    out += "\\" + QByteArray::number(v).rightJustified(3, '0');
                                else out += c;
                            }
                            return out + "'";
                        };
                        const auto topic = q.topic.trimmed().isEmpty() ? q.category : q.topic;
                        QByteArray row = "{" + quote(topic) + "," + quote(q.text);
                        for (const auto &answer : q.answers) row += "," + quote(answer);
                        row += "," + QByteArray::number(q.correct+1);
                        if (slot || movie || music) {
                            const auto stream = [](int asset) -> QByteArray {
                                return asset ? "'" + questionAssetStem(asset).toLatin1() + "'" : QByteArray("nil");
                            };
                            row += "," + QByteArray::number(slot) + "," + stream(movie) + "," + stream(music);
                        }
                        row += ",history='" + QByteArray::number(6000000000ll + speech[q.id]) + "'},\n";
                        if (shared) {
                            rollover += row;
                            explanations.insert("rollover_" + QString::number(id), true);
                        }
                        if (q.choiceRound() || q.musicRound() || (classic.contains("PicturePerfect") && !slot && !movie && !music)) deck += row;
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
                if (!rollover.isEmpty()) {
                    files[root].classic["Rollover"] = name;
                    ++classic["Rollover"];
                    decks["Rollover"] += "['" + name.toLatin1() + "']={\n" + rollover + "},\n";
                }
                if (!deck.isEmpty()) {
                    auto type = kind == RoundKind::Ordinary ? QString("PicturePerfect") : classicNames[kind];
                    decks[type] += "['" + name.toLatin1() + "']={\n" + deck + "},\n";
                }
                roundFiles << qMakePair(name, round);
                if (kind == defaultBank[root]) files[root].ordinary = name;
                roundNumbers << (kind == defaultBank[root] ? roundOf[root] : ++nextRoundNumber);
            }
        }
        int nextMusicRef = musicAssets.size();
        for (int i = 0; i < roundFiles.size(); ++i) {
            const auto &name = roundFiles[i].first;
            const auto base = language + "/ROUNDS/" + name;
            auto slotsForGame = roundFiles[i].second;
            // The native picker consumes physical rows even on a redraw. Once
            // depleted it returns blank placeholders. Give small native banks
            // complete extra passes without cloning audio or mod deck entries.
            const int unique = slotsForGame.size();
            if (trackHistory && roundNumbers[i] <= usedRoots.size() && unique > 0 && unique < 64) {
                const int passes = (64 + unique - 1) / unique;
                if (nextQuestion % 100000 + (passes - 1) * unique < 99999) {
                    entries << qMakePair(base + ".slots", QByteArray::number(unique));
                    for (int pass = 1; pass < passes; ++pass)
                        for (auto row : roundFiles[i].second) {
                            row.id = ++nextQuestion;
                            if (row.music && nextMusicRef < MusicAssetsPerPack)
                                row.musicReference = FirstMusicAsset + (request.number - 101) * MusicAssetsPerPack + nextMusicRef++;
                            slotsForGame << row;
                        }
                }
            }
            const auto data = writeRound(name, language, request.number, roundNumbers[i], roundFiles.size(),
                                         slotsForGame);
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
        // Preserve the original pack format when the game's own settings suffice.
        auto plans = request.document.roundPlans();
        // The editable recomp plans normally request text in Final Countdown
        // and several other rounds. In an audio-only pack music is the only
        // possible resource. Leave mixed projects and native exports alone.
        if (!mixedDesign && !native && std::all_of(questions.cbegin(), questions.cend(),
                                                   [](const Question &q) { return !q.music.isEmpty(); })) {
            for (const auto &mode : {QString("4p"), QString("8p")})
                for (auto &round : plans[mode])
                    round.settings = (roundSettings(round) & ~roundQuestionKinds) | RoundMusic;
        }
        const auto customized = [](const RoundPlanEntry &round) {
            return roundSettings(round) != defaultRoundSettings(round.type);
        };
        bool hasSettings = false;
        for (const auto &mode : {QString("4p"), QString("8p")}) {
            const auto &plan = plans[mode];
            hasSettings |= std::any_of(plan.cbegin(), plan.cend(), customized);
        }
        if (hasSettings)
            entries << qMakePair(gen + "/roundfix.clu", roundFixSettings(games, plans));
        auto setup = roundSetup(request.number, dir, games, roundCategories, plans, mixedDesign,
                                modRounds, categoryBase, hasSettings);
        if (trackHistory) {
            for (const auto &[name, rows] : roundFiles) {
                QMap<int, QString> pools;
                for (const auto &row : rows) {
                    const int kind = row.music ? 1 : row.movie ? 2 : row.picture ? 3 : 0;
                    pools[kind] += QString::number(6000000000ll + row.speech);
                }
                for (auto it = pools.cbegin(); it != pools.cend(); ++it)
                    setup << Call{{"IncludeScript"}, {"@buzz/pool/" + name + "/" + QString::number(it.key()), it.value()}};
            }
        }
        entries << qMakePair(gen + "/roundsetup.clu", script(setup));
        packages.prepend(Call{{"IncludeScript"}, {"Generated/RoundSetup"}});
        entries << qMakePair(gen + "/roundpackages.clu", script(packages))
                << qMakePair(gen + "/addpackinfo.clu", writeLua(info));
        QVector<Call> registration{Call{{"IncludeScript"}, {"Generated/QuestionCategories"}}};
        QMap<QString, ClassicMedia> media;
        auto introTypes = classic.keys();
        if (!request.includeClassicMedia && request.introVoice.isEmpty()) introTypes.clear();
        if (!request.introVoice.isEmpty()) {
            if (request.includeQuizTvRoundMedia || request.includeClassicMedia)
                fail("Choose either OmniVoice or original round media");
            if (hasAllThatApply) introTypes << "AllThatApply";
            if (!pictureAnswerQuestions.isEmpty()) introTypes << "PointStealer";
        }
        if (!introTypes.isEmpty() && !ffmpeg.isEmpty()) {
            const auto model = movieHeaderSource(archive, language, cancel, false);
            if (!model.isEmpty() && qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
                QMap<QString, QString> voices;
                if (!request.introVoice.isEmpty()) {
                    if (request.introVoice != "omnivoice") fail("Select OmniVoice for round introductions");
                    QStringList lines;
                    for (const auto &type : introTypes)
                        lines << request.hostLines.value(type, hostIntroduction(type, code)).toString().trimmed();
                    const auto files = narrate(lines, 84);
                    for (int i = 0; i < introTypes.size(); ++i) voices.insert(introTypes[i], files[i]);
                }
                auto mediaQuestions = questions;
                if (request.includeClassicMedia && !request.classicSource.isEmpty()) {
                    for (auto &q : mediaQuestions)
                        if (!q.classicRound().isEmpty() && !QFileInfo::exists(q.extra["source_archive"].toString()))
                            q.extra["source_archive"] = request.classicSource;
                }
                for (const auto &type : introTypes) {
                    report(85, classicTitle(type, code));
                    media[type] = exportClassicMedia(writer, mediaQuestions, type, language, code, model, ffmpeg, cancel,
                                                     voices.value(type));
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
                                     request.includeQuizTvRoundMedia, classic, files.size(), musicLimits, media);
            for (const auto &type : modRounds)
                design.insert(design.indexOf("AddGamePlanDesignRound('FinalCountdown', 3)"),
                              "AddGamePlanDesignRound('" + type.toLatin1() + "', 0)\n");
            entries << qMakePair(gen + "/buzzroundtypes.clu", design);
            registration << Call{{"IncludeScript"}, {"Generated/BuzzRoundTypes"}};
        }
        if (!classic.isEmpty()) {
            entries << qMakePair(gen + "/classic.json", QJsonDocument(explanations).toJson(QJsonDocument::Compact));
            // The title can report a different name during transitions. Bind the mode
            // to its start script. The frontend resolves it on the active pack mount.
            for (const auto &type : classic.keys()) {
                const auto scriptName = QString("/SCRIPTS/buzzclassic%1.clu").arg(type.toLower());
                auto notes = type == "FactOrFiction" ? reveal : decks.value(type);
                if (type == "PicturePerfect")
                    for (const auto &f : files)
                        if (f.classic.contains(type))
                            notes.replace("['" + f.ordinary.toLatin1() + "']={", "['" + f.classic[type].toLatin1() + "']={");
                entries << qMakePair(language + scriptName,
                                     builtinStart(type, request.number, files, notes, media.value(type).movie, false, code));
            }
        }
        if (hasAllThatApply)
            entries << qMakePair(language + "/SCRIPTS/buzzallthatapplyroundstart.clu",
                                 builtinStart(AllThatApplyType, request.number, files, {}, media.value(AllThatApplyType).movie, request.includeQuizTvRoundMedia, code));
        if (!pictureAnswerQuestions.isEmpty())
            entries << qMakePair(language + "/SCRIPTS/" + PictureRoundWrapper.toLower() + ".clu",
                                 builtinStart(PictureAnswersType, request.number, files, {}, media.value(PictureAnswersType).movie, request.includeQuizTvRoundMedia, code));
        registration << Call{{"IncludeScript"}, {"Generated/AddPackInfo"}};
        const bool usesClassic = hasAllThatApply || !pictureAnswerQuestions.isEmpty() || !classic.isEmpty();
        const QByteArray guarded = QByteArray(mods::classicGuard) +
            "IncludeScript('Generated/QuestionCategories')\nIncludeScript('Generated/BuzzRoundTypes')\n"
            "IncludeScript('Generated/AddPackInfo')\n";
        entries << qMakePair(language + "/SCRIPTS/register.clu", usesClassic ? guarded : script(registration));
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
        report(85, QCoreApplication::translate("PackBuilder", "Zapisywanie archiwum EDAT…"));
        for (const auto &entry : entries) {
            checkCancelled(cancel);
            writer.add(entry.first, entry.second);
        }
        writer.commit();
        report(90, QCoreApplication::translate("PackBuilder", "Walidacja zapisanej paczki…"));
        validateGenerated(candidate, language, questions, ids, request.number, cancel);
        checkCancelled(cancel);
        if (mixedDesign && (request.includeQuizTvRoundMedia || request.includeClassicMedia || !request.modIds.isEmpty() ||
                            (request.splitMods && request.introVoice.isEmpty())))
            candidate = mods::split(candidate, temporary.filePath("export"), code, request.modIds, !request.introVoice.isEmpty());
        result.sha256 = digestFile(candidate);
        auto pkgCandidate = candidate;
        if (request.savePkg) {
            result.nativePkg = request.nativePkg;
            result.pkgQuestions = int(questions.size() - copyOf.size());
        }
        // A combined export needs two different packs. Stage the native pack
        // before publishing anything, using the same category slots and pack ID.
        if (request.savePkg && request.nativePkg && !native && (mixedDesign || trackHistory)) {
            auto console = request;
            console.outputDirectory = temporary.filePath("console");
            console.saveCopy = true;
            console.savePkg = console.install = console.automaticNumber = console.namedOutput = false;
            console.automaticCategoryBase = false;
            console.categoryBase = categoryBase;
            const auto pkg = buildVariant(console, true, [&](int percent, const QString &message) {
                report(90 + percent * 8 / 100, "PKG · " + message);
            }, cancel);
            for (const auto &entry : pkg.excluded) {
                if (result.excluded.contains(entry)) continue;
                auto issue = entry.toMap();
                issue["reason"] = "PKG · " + issue["reason"].toString();
                result.excluded << issue;
            }
            if (!pkg.ok()) {
                result.error = "PKG · " + pkg.error;
                result.cancelled = pkg.cancelled;
                return result;
            }
            pkgCandidate = pkg.path;
            result.pkgQuestions = pkg.questions;
        }
        if (request.saveCopy || request.savePkg) {
            QLockFile lock(QDir(outputRoot).filePath(".question-studio-build.lock"));
            if (!lock.tryLock(0))
                fail(QCoreApplication::translate("PackBuilder", "Trwa zapisywanie innej paczki w tym katalogu."));
            if (request.automaticNumber) {
                for (const auto &pack : packsInUse(outputRoot, request.runtimeRoot, request.titleId, language))
                    if (pack.number == request.number)
                        fail(QCoreApplication::translate("PackBuilder",
                            "Wybrany numer paczki został zajęty. Otwórz ponownie okno budowania, aby wybrać wolny numer."));
            }
            const auto folder = checkedPath(outputRoot, QDir(outputRoot).filePath(
                request.namedOutput ? namedDirectory(dir, request.document.title) : dir));
            if (!QDir().mkpath(folder))
                fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu paczki."));
            const auto pkg = request.savePkg
                ? checkedPath(outputRoot, QDir(folder).filePath(QFileInfo(fileName).completeBaseName() + ".pkg"))
                : QString();
            if (request.savePkg && QFileInfo::exists(pkg))
                fail(QCoreApplication::translate("PackBuilder", "PKG already exists. Choose another number or move the file first.") + " " + pkg);
            const QDir stagedMods(temporary.filePath("export/mods"));
            for (const auto &mod : stagedMods.entryList({"*.buzzmod"}, QDir::Files)) {
                const auto modDir = checkedPath(outputRoot, QDir(outputRoot).filePath("mods"));
                if (!QDir().mkpath(modDir))
                    fail(QCoreApplication::translate("PackBuilder", "Nie można utworzyć katalogu paczki."));
                atomicCopy(stagedMods.filePath(mod), checkedPath(outputRoot, QDir(modDir).filePath(mod)), {}, cancel);
            }
            if (request.saveCopy) {
                const auto path = checkedPath(outputRoot, QDir(folder).filePath(fileName));
                if (QFileInfo::exists(path) &&
                    QFileInfo(path).canonicalFilePath() == QFileInfo(request.templatePath).canonicalFilePath())
                    fail(QCoreApplication::translate("PackBuilder", "Katalog wyjściowy nadpisałby szablon gry."));
                atomicCopy(candidate, path, result.sha256, cancel);
                result.path = path;
                result.categoryBase = categoryBase;
            }
            if (request.savePkg) {
                QFile built(pkgCandidate);
                if (!built.open(QIODevice::ReadOnly))
                    fail(built.errorString());
                checkCancelled(cancel);
                result.pkgPath = ps3::writePackPkg(
                    pkg,
                    request.titleId, request.number, dir, fileName, built.readAll(), pkgKey);
                result.categoryBase = categoryBase;
            }
        }
        result.questions = int(questions.size() - copyOf.size());
        result.rounds = roundFiles.size();
        result.categories = remap.size();
        result.pictures = images.size();
        result.movies = movies.size();
        if (request.install) {
            const auto installed = installPack(candidate, request.runtimeRoot, request.titleId, progress, cancel,
                                               request.replaceInstalled && !request.automaticNumber,
                                               request.includeQuizTvRoundMedia || request.includeClassicMedia);
            result.installedPath = installed.installedPath;
            result.backupPath = installed.backupPath;
            if (!installed.ok()) {
                result.error = installed.error;
                result.cancelled = installed.cancelled;
                return result;
            }
            result.categoryBase = categoryBase;
        }
        report(100, QCoreApplication::translate("PackBuilder", "Paczka gotowa."));
    } catch (const std::exception &e) {
        result.error = QString::fromUtf8(e.what());
        result.cancelled = cancel->load();
    }
    return result;
}
BuildResult buildPack(const BuildRequest &request, const Progress &progress, std::atomic_bool *cancel) {
    const bool nativeOnly = request.savePkg && request.nativePkg && !request.saveCopy && !request.install;
    return buildVariant(request, nativeOnly, progress, cancel);
}

BuildResult installPack(const QString &source, const QString &runtimeRoot, const QString &titleId,
                        const Progress &progress, std::atomic_bool *cancel, bool replaceInstalled, bool bundledMods) {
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
        QLockFile lock(QDir(root).filePath(installLockName));
        lockInstallDirectory(lock);
        Archive archive(source);
        const auto [language, number, categories] = identifyPack(archive);
        const auto fileName = packFileName(language, number);
        result.language = language;
        result.number = number;
        if (progress)
            progress(94, QCoreApplication::translate("PackBuilder",
                                                     "Sprawdzanie kolizji z zainstalowanymi paczkami…"));
        result.sha256 = digestFile(source);

        QSet<int> categoryIds;
        QSet<QString> categoryNames;
        for (const auto &c : categories) {
            categoryIds.insert(c.id);
            categoryNames.insert(c.name);
        }
        const auto imported = importBuzz(source, languageCode(language), false);
        if (!imported.ok() || imported.document.questions.isEmpty())
            fail(QCoreApplication::translate("PackBuilder", "Niepoprawna paczka pytań: ") + imported.error);
        for (auto it = archive.entries.cbegin(); it != archive.entries.cend(); ++it) {
            checkCancelled(cancel);
            const auto bytes = archive.read(it.key());
            validateFile(archive, it.key(), bytes, language, number);
        }
        const auto destination = checkedPath(root, installPath(root, titleId, number, fileName));
        if (QFileInfo(source).canonicalFilePath().compare(QFileInfo(destination).canonicalFilePath(),
                                                          pathCase()) == 0)
            fail(QCoreApplication::translate("PackBuilder", "Paczka znajduje się już w miejscu instalacji."));
        for (const auto &title : {titleId, sharedTitleId}) {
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
        const auto ensureRounds = [&] {
            for (const auto &key : archive.entries.keys()) {
                if (!key.startsWith(language + "/SCRIPTS/buzz") || !key.endsWith(".clu"))
                    continue;
                const auto bytes = archive.read(key);
                if (bytes.contains("IncludeScript('@buzz-port/rounds','buzz.classic-expansion')") ||
                    bytes.contains("IncludeScript('@buzz-port/rounds')")) {
                    mods::ensureClassicLocked(root);
                    break;
                }
            }
        };
        if (QFileInfo::exists(destination)) {
            if (!replaceInstalled)
                fail(QCoreApplication::translate("PackBuilder",
                    "Paczka jest już zainstalowana. Wybierz inny numer albo potwierdź zastąpienie."));
            const auto oldHash = digestFile(destination);
            if (oldHash == result.sha256) {
                ensureRounds();
                result.installedPath = destination;
                result.questions = imported.document.questions.size();
                result.categories = categories.size();
                return result;
            }
            const auto backups = packBackupDirectory(root, titleId, number);
            const auto backup = checkedPath(
                    root, QDir(backups).filePath(fileName + "." +
                                             QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") +
                                             "-" + oldHash.left(12) + ".bak"));
            atomicCopy(destination, backup, oldHash, cancel);
            result.backupPath = backup;
        }
        if (progress)
            progress(98, QCoreApplication::translate("PackBuilder", "Instalowanie paczki…"));
        ensureRounds();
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
QVariantMap suggestBuildSettings(const QString &language, const QString &applicationDir) {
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
                        {"ffmpeg", settings.value("build/ffmpeg", defaultFfmpeg())},
                        {"savePkg", settings.value("build/savePkg", false)}};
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
    const auto useRuntime = [&](const QDir &runtime) {
        options["runtimeRoot"] = runtime.absolutePath();
        offerTemplates(runtime.filePath("disc/PS3_GAME/USRDIR/PACK0100"), true);
    };
    // An explicit BuzzSetup launch takes precedence over remembered paths.
    const auto game = gameDirectory();
    if (!game.isEmpty() && usableRuntime(QDir(game + "/runtime")))
        useRuntime(QDir(game + "/runtime"));
    else if (!options["runtimeRoot"].toString().isEmpty() && options["templatePath"].toString().isEmpty())
        useRuntime(QDir(options["runtimeRoot"].toString()));

    const auto launcherData = qEnvironmentVariable("RECOMPLAUNCHER_DATA");
    if (options["runtimeRoot"].toString().isEmpty() && QDir::isAbsolutePath(launcherData)) {
        const QDir runtime(QDir(launcherData).filePath("game/runtime"));
        if (preparedRuntime(runtime))
            useRuntime(runtime);
    }
    QDir base(applicationDir.isEmpty() ? QCoreApplication::applicationDirPath() : applicationDir);
    for (int i = 0; i < 4; ++i, base.cdUp()) {
        // Managed and standalone releases, developer checkout and older packages.
        for (const auto &relative : {QStringLiteral("recompdata/game/runtime"), QStringLiteral("game/runtime"),
                                     QStringLiteral("runtime"), QStringLiteral("dist/runtime"),
                                     QStringLiteral("build-files/dist/runtime")}) {
            const QDir runtime(base.filePath(relative));
            if (relative == "runtime" ? !usableRuntime(runtime) : !preparedRuntime(runtime))
                continue;
            if (options["runtimeRoot"].toString().isEmpty())
                useRuntime(runtime);
            else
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
