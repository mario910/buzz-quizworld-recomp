#include "tts.h"
#include "classic_media.h"
#include "disc_image.h"
#include "languages.h"
#include "pack_codec.h"
#include "pack_media.h"
#include "ps2_media.h"
#include "source_movie.h"

#include <QGuiApplication>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>
#include <cmath>

namespace studio::pack {
QString classicTitle(const QString &type, const QString &language) {
    struct Titles { const char *rank, *fact, *higher, *multiple, *steal; };
    static const QMap<QString, Titles> names{
        {"en", {"Top Rank", "Fact or Fiction", "Higher Lower", "All That Apply", "Point Stealer"}},
        {"pl", {"Wysoko notowani", "Fakt czy fikcja", "Przegrany odpada", "Wszystko w temacie", "Łowca punktów"}},
        {"de", {"Rangliste", "Fakt oder Fiktion", "Höher oder tiefer", "Alles, was zutrifft", "Punkteklau"}},
        {"fr", {"Classement", "Vrai ou faux", "Plus ou moins", "Toutes les bonnes réponses", "Voleur de points"}},
        {"es", {"Clasificación", "Verdadero o falso", "Mayor o menor", "Todas las correctas", "Ladrón de puntos"}},
        {"it", {"Classifica", "Vero o falso", "Più o meno", "Tutte le risposte corrette", "Ruba punti"}},
        {"pt", {"Classificação", "Verdadeiro ou falso", "Maior ou menor", "Todas as corretas", "Ladrão de pontos"}},
        {"pt-BR", {"Ranking", "Verdade ou mentira", "Maior ou menor", "Todas as corretas", "Rouba-pontos"}},
        {"nl", {"Ranglijst", "Feit of fictie", "Hoger of lager", "Alle juiste antwoorden", "Puntendief"}},
        {"sv", {"Topplistan", "Sant eller falskt", "Högre eller lägre", "Alla rätta svar", "Poängtjuven"}},
        {"da", {"Toplisten", "Sandt eller falsk", "Højere eller lavere", "Alle rigtige svar", "Pointtyven"}},
        {"no", {"Topplisten", "Sant eller usant", "Høyere eller lavere", "Alle riktige svar", "Poengtyven"}},
        {"fi", {"Kärkisijat", "Totta vai tarua", "Enemmän vai vähemmän", "Kaikki oikeat vastaukset", "Pistevaras"}},
        {"cs", {"Žebříček", "Pravda, nebo lež", "Více, nebo méně", "Všechny správné odpovědi", "Zloděj bodů"}},
        {"hr", {"Poredak", "Istina ili laž", "Više ili manje", "Svi točni odgovori", "Kradljivac bodova"}},
        {"hu", {"Rangsor", "Igaz vagy hamis", "Több vagy kevesebb", "Minden helyes válasz", "Pontrabló"}},
        {"el", {"Κατάταξη", "Σωστό ή λάθος", "Πάνω ή κάτω", "Όλες οι σωστές απαντήσεις", "Κλέφτης πόντων"}},
        {"ru", {"Рейтинг", "Правда или вымысел", "Больше или меньше", "Все верные ответы", "Похититель очков"}},
        {"uk", {"Рейтинг", "Правда чи вигадка", "Більше чи менше", "Усі правильні відповіді", "Викрадач балів"}},
        {"tr", {"Sıralama", "Doğru mu yanlış mı", "Daha çok mu daha az mı", "Tüm doğru cevaplar", "Puan hırsızı"}},
        {"ja", {"ランキング", "ホントかウソか", "多いのはどっち？", "正解をすべて選ぼう", "ポイント争奪戦"}},
        {"zh", {"排行榜", "是真是假", "比大小", "选出所有正确答案", "抢分大战"}},
        {"ko", {"순위 맞히기", "진실 혹은 거짓", "어느 쪽이 더 클까?", "정답 모두 고르기", "점수 빼앗기"}},
    };
    const auto code = languageCode(language);
    const auto title = names.value(code, names.value(code.section('-', 0, 0), names.value("en")));
    if (type == "AllThatApply")
        return QString::fromUtf8(title.multiple);
    if (type == "PointStealer")
        return QString::fromUtf8(title.steal);
    return QString::fromUtf8(type == "TopRank" ? title.rank : type == "HigherLower" ? title.higher : title.fact);
}

namespace {
// Draw into a movie-sized surface. Baking the motion at export time keeps
// the console's fixed 3D lettering and original theme resources untouched.
void drawDisc(QPainter &p, const QString &code, const QColor &tone, double t) {
    const double enter = std::pow(std::max(0., 1. - t / 1.35), 3);
    const double tilt = .75 + .08 * std::sin(1.7 * t) - .45 * enter;
    const double settle = std::clamp((t - 1.8) / 1.1, 0., 1.);
    p.translate(320 + 18 * std::sin(t * .83), 174 + 7 * std::cos(t) - 46 * settle);
    p.rotate(-17 + 6 * std::sin(t * .67));
    p.scale(1.22 + 1.6 * enter, 1.22 + 1.6 * enter);
    p.setPen(Qt::NoPen);
    auto circle = [&](int r, const QBrush &brush) {
        p.setBrush(brush);
        p.drawEllipse(QPoint(), r, r);
    };
    for (int i = 0; i < 180; ++i) {
        const double a = i * 2.4 + t * .38;
        const double pulse = std::fmod(i * .743 + t * 1.33, 1.);
        const double r = 111 + 42 * pulse;
        const QPointF pos(r * std::cos(a), (r - 5) * std::sin(a) * tilt + 9);
        const double size = 5 * (1 - pulse);
        p.setBrush(QColor(255, 225, 182, 75));
        p.drawEllipse(pos, size * 2, size * 2);
        p.setBrush(Qt::white);
        p.drawEllipse(pos, size, size);
        if (i % 5 == 0) {
            p.setPen(QPen(Qt::white, .65));
            p.drawLine(pos - QPointF(size * 3, 0), pos + QPointF(size * 3, 0));
            p.drawLine(pos - QPointF(0, size * 3), pos + QPointF(0, size * 3));
            p.setPen(Qt::NoPen);
        }
    }
    p.scale(1, tilt);
    QConicalGradient metal(0, 0, t * 38);
    for (int i = 0; i <= 8; ++i)
        metal.setColorAt(i / 8., i % 2 ? QColor("#607394") : Qt::white);
    QLinearGradient rim(-109, 0, 109, 0);
    rim.setColorAt(0, QColor("#363847"));
    rim.setColorAt(.16, QColor("#070813"));
    rim.setColorAt(.48, QColor("#272c39"));
    rim.setColorAt(.85, QColor("#040511"));
    rim.setColorAt(1, QColor("#606780"));
    for (int y = 22; y > 0; --y) {
        p.translate(0, y);
        circle(109, rim);
        p.translate(0, -y);
    }
    p.rotate(-340 * enter + 7 * std::sin(t * 1.3));
    circle(109, metal);
    circle(104, QColor("#0b0c15"));
    QRadialGradient enamel(0, 48, 148);
    enamel.setColorAt(0, tone.lighter(145));
    enamel.setColorAt(.5, tone);
    enamel.setColorAt(1, tone.darker(500));
    circle(99, enamel);
    p.setBrush(QColor(0, 0, 20, 90));
    for (int y = -96; y <= 96; y += 4)
        for (int x = -96; x <= 96; x += 4)
            if (x * x + y * y < 9500)
                p.drawEllipse(QPoint(x, y), 1, 1);
    p.scale(1.25, 1.25);
    QPainterPath symbol;
    if (code == "TR") {
        for (int i = -1; i <= 1; ++i) {
            const int h = i == 0 ? 72 : 40 - i * 10;
            symbol.addRoundedRect(i * 35 - 15, 36 - h, 30, h, 4, 4);
        }
    } else if (code == "WSO") {
        for (int side : {-1, 1}) {
            QPolygonF arrow{{0, -50}, {27, -16}, {11, -16}, {11, 42}, {-11, 42}, {-11, -16}, {-27, -16}};
            QTransform tr;
            tr.translate(-side * 30, 0);
            tr.scale(1, side);
            symbol.addPolygon(tr.map(arrow));
        }
    } else {
        QPainterPath strokes;
        strokes.moveTo(-62, -3);
        strokes.lineTo(-42, 19);
        strokes.lineTo(-12, -24);
        for (int side : {-1, 1}) {
            strokes.moveTo(36 - 20 * side, -21);
            strokes.lineTo(36 + 20 * side, 21);
        }
        QPainterPathStroker pen;
        pen.setWidth(13);
        pen.setJoinStyle(Qt::RoundJoin);
        symbol = pen.createStroke(strokes);
    }
    p.fillPath(symbol.translated(0, 5), QColor(0, 0, 50, 160));
    p.fillPath(symbol, Qt::white);
    p.setBrush(QColor(255, 255, 255, 48));
    p.drawEllipse(QRectF(-65, -78, 130, 62));
}

void frames(const QString &path, const QString &code, const QString &name, double length,
            const std::atomic_bool *cancel) {
    QFile raw(path);
    if (!raw.open(QIODevice::WriteOnly))
        fail(raw.errorString());
    const QColor tone(code == "TR" ? "#1476ff" : code == "WSO" ? "#00ba79" : "#b449ef");
    QFont font("DejaVu Sans");
    font.setPixelSize(57);
    font.setWeight(QFont::Black);
    font.setItalic(true);
    QPainterPath title;
    title.addText(0, 0, font, name);
    const auto box = title.boundingRect();
    const double width = std::min(1., 552. / box.width());
    QImage frame(640, 368, QImage::Format_RGB32);
    QRadialGradient bg(320, 133, 375);
    bg.setColorAt(0, tone.darker(110));
    bg.setColorAt(.52, tone.darker(410));
    bg.setColorAt(1, QColor("#060a26"));
    for (int i = 0; i < length * 25; ++i) {
        checkCancelled(cancel);
        const double t = i / 25.;
        QPainter p(&frame);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(frame.rect(), bg);
        // Tiers of stage LEDs moving in parallax behind the spinning disc.
        p.setPen(Qt::NoPen);
        for (int row = 0; row < 7; ++row) {
            const int y = row * 57 + 8;
            const double shift = 25 * std::sin(.6 * t + row * .13);
            for (int x = -48; x < 685; x += 12) {
                const double v = std::sin(x * .037 + row * 1.7 - t * 2);
                p.setBrush(tone.darker(int(310 - 120 * v)));
                p.drawRoundedRect(QRectF(x + shift, y, 9, 4), 2, 2);
                if (row == 0 || row == 6) {
                    p.setBrush(tone.lighter(int(130 + 60 * v)));
                    p.drawRoundedRect(QRectF(x + shift, y + 6, 9, 5), 1, 1);
                }
            }
        }
        p.save();
        drawDisc(p, code, tone, t);
        p.restore();
        const double sweep = std::pow(std::clamp(2.2 - 1.65 * t, 0., 1.), 3);
        const double settle = std::clamp((t - 1.8) / 1.1, 0., 1.);
        p.translate(320 - sweep * 780, 190 + 96 * settle);
        p.rotate(-14 + 11 * settle);
        p.scale(width, 1);
        p.translate(-box.center());
        p.setPen(QPen(QColor("#040712"), 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (int y = 8; y >= 0; y -= 2)
            p.drawPath(title.translated(-y * .35, y));
        QLinearGradient shine(0, box.top(), 0, box.bottom());
        shine.setColorAt(0, Qt::white);
        shine.setColorAt(.55, QColor("#fafaff"));
        shine.setColorAt(.57, QColor("#a4c4ef"));
        shine.setColorAt(1, Qt::white);
        p.fillPath(title, shine);
        p.end();
        if (raw.write(reinterpret_cast<const char *>(frame.constBits()), frame.sizeInBytes()) !=
            frame.sizeInBytes())
            fail(raw.errorString());
    }
}
struct Assets {
    QString film, music, voice;
    QMap<QString, QString> speech;
};

QString writeAsset(const QString &path, const QByteArray &data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.flush())
        fail(f.errorString());
    return path;
}

Assets fromDisc(const QVector<Question> &questions, const QString &path, const QString &sku,
                const QString &code, const QString &language, const QString &ffmpeg, const QTemporaryDir &dir,
                const std::atomic_bool *cancel, bool explanationsOnly) {
    Assets a;
    std::unique_ptr<DiscImage> disc;
    if (DiscImage::isDiscImage(path))
        disc = std::make_unique<DiscImage>(path);
    if (disc && disc->contains("PSP_GAME/PARAM.SFO")) {
        if (explanationsOnly) return a;
        if (code != "TR")
            return {};
        // A numbered SKU can represent different languages on different discs.
        // Match its descriptor, or the importer-selected SKU on older discs.
        QString movie, commentary, music;
        int best = 0;
        for (auto it = disc->files().cbegin(); it != disc->files().cend(); ++it) {
            if (!it.key().endsWith("/BUMPER_TRC.PMF"))
                continue;
            const auto root = it.key().section('/', 0, 2) + '/';
            if (root != "PSP_GAME/USRDIR/DATA/" && root != "PSP_GAME/USRDIR/DATA2/")
                continue;
            const auto folder = it.key().section('/', 3, 3);
            const auto lang = it.key().section('/', 4, 4);
            QString candidate, bank;
            if (folder == "FMV") {
                candidate = legacyLanguageCode(lang);
                bank = root + "COMMENTARY/" + lang;
            } else if (folder.startsWith("SKU_LOCALE") && lang == "FMV") {
                const auto descriptor = root + folder + "/LOCALE.TXT";
                if (disc->contains(descriptor))
                    candidate = legacyLanguageCode(QString::fromUtf8(disc->read(descriptor, 1024)).trimmed());
                else if (folder == sku)
                    candidate = language;
                bank = root + folder + "/COMMENTARY";
            }
            const int rank = mediaLanguageRank(language, candidate);
            if (rank > best) {
                best = rank;
                movie = it.key();
                commentary = bank;
                music = root + "MUSIC/BPSP_BL_TRC.VAG";
            }
        }
        if (!movie.isEmpty()) {
            Question q;
            q.extra["source_media"] =
                QJsonArray{QJsonObject{{"type", "psp-video"}, {"archive", path}, {"entry", movie}}};
            const auto decoded = decodeSourceQuestionMedia(q, ffmpeg, cancel);
            if (!decoded.error.isEmpty())
                fail(decoded.error);
            a.film = decoded.video;
            if (disc->contains(music))
                a.music = writeAsset(dir.filePath("tr.vag"), disc->read(music, 16000000));
            // COMMENTARY.LUA uses 90, a six-digit cue and a three-digit take.
            for (int cue : {150, 750, 760, 1140, 1150, 1160, 1170, 1180, 1200, 1210, 1230, 1240, 1250}) {
                for (int take = 0; take < 10; ++take) {
                    const auto id =
                        QStringLiteral("90%1%2").arg(cue, 6, 10, QChar('0')).arg(take, 3, 10, QChar('0'));
                    const auto file = commentary + "/" + id + ".VAG";
                    if (!disc->contains(file))
                        continue;
                    a.speech[id] = writeAsset(dir.filePath(id + ".vag"), disc->read(file, 4000000));
                    if (cue == 150 && a.voice.isEmpty())
                        a.voice = a.speech[id];
                }
            }
        }
        return a;
    }
    const auto exists = [&](const QString &file) {
        return disc ? disc->contains(file) : !ps2DiscFile(path, file).isEmpty();
    };
    auto locales = mediaLanguageFolders(language);
    if (languageCode(language).startsWith("en"))
        locales << "UK";
    for (QString game : {"BG2", "MEGAUSA", "BHW", "BCN"}) {
        QString pack, locale;
        for (const auto &folder : locales) {
            const auto file = game + "/SK_" + folder + "/V_" + folder + ".PAK";
            if (exists(file)) {
                locale = folder;
                pack = file;
                break;
            }
        }
        if (pack.isEmpty())
            continue;
        const QString prefix = game == "BHW" ? "BHW" : "BQ2";
        const bool interlude = code == "FOF" && (game == "BG2" || game == "MEGAUSA");
        const auto base = game == "BCN" && code == "FOF" ? QString("BZL-RB_") : prefix + "_RB_";
        const auto movie = "Videos/" + base + code + "_" + locale + ".rsv";
        if (!explanationsOnly && !interlude && openPs2Archive(path, pack)->entries.contains(movie)) {
            Question q;
            q.extra["source_archive"] = path;
            q.extra["source_media"] =
                QJsonArray{QJsonObject{{"type", "ps2-video"}, {"container", pack + ":" + movie}}};
            const auto decoded = decodePs2Media(q, ffmpeg, cancel);
            if (!decoded.error.isEmpty())
                fail(decoded.error);
            a.film = decoded.video;
        }
        const auto loop = "Sound/" + prefix + "-BL_" + (interlude ? "MR" : code) + ".vgp";
        if (!explanationsOnly && exists("STREAMED.PAK")) {
            const auto sounds = openPs2Archive(path, "STREAMED.PAK");
            if (sounds->entries.contains(loop))
                a.music = ps2RoundAudio(*sounds, loop);
        }
        // Original RoundStart scripts request Buzz's intro followed by Rose's rules.
        QStringList ids = code == "TR"    ? QStringList{"351700", "352700"}
                          : code == "WSO" ? QStringList{"351600", "352300"}
                          : game == "BHW" ? QStringList{"390600", "394700"}
                                          : QStringList{"352000", "390500"};
        // RoundComments_HigherLower and the FactOrFiction round/interlude.
        if (code == "WSO")
            ids << "364000" << "364100" << "364200" << "364300" << "375700" << "381600"
                << "378300" << "378400" << "390200";
        if (code == "FOF")
            ids << "369300" << "369500" << "369600" << "369800" << "369900" << "370300" << "370400";
        const auto bank = locale + "/" + locale + "SPEAK.PAK";
        if (!exists(bank))
            return a;
        auto voices = openPs2Archive(path, bank);
        if (explanationsOnly) ids.clear();
        if (interlude)
            ids.removeAll("390500");
        for (const auto &id : ids) {
            const auto prefixId = "Sound/902" + id + "_";
            for (auto it = voices->entries.lowerBound(prefixId);
                 it != voices->entries.cend() && it.key().startsWith(prefixId); ++it) {
                checkCancelled(cancel);
                const auto key = QFileInfo(it.key()).completeBaseName();
                if (!it.key().endsWith(".vgp") || key.size() != 13 || !key.right(3).toInt())
                    continue;
                a.speech[key] = ps2RoundAudio(*voices, it.key());
                if (id == ids.first() && a.voice.isEmpty())
                    a.voice = a.speech[key];
            }
        }
        // Fact explanations use the question's speech number in bank 7.
        if (code == "FOF") {
            for (const auto &q : questions) {
                if (q.classicRound() != "FactOrFiction" || q.extra["source_archive"].toString() != path)
                    continue;
                checkCancelled(cancel);
                const auto ref = q.localized()["source_speech"].toObject();
                auto entry = ref["entry"].toString();
                if (!entry.startsWith("Sound/6") || !entry.endsWith(".vgp") || entry.size() != 20 ||
                    !entry.mid(6, 10).toLongLong())
                    continue;
                entry[6] = '7';
                if (voices->entries.contains(entry))
                    a.speech[entry.mid(6, 10)] = ps2RoundAudio(*voices, entry);
            }
        }
        break;
    }
    return a;
}
} // namespace

ClassicMedia exportClassicMedia(ArchiveWriter &writer, const QVector<Question> &questions,
                                const QString &type, const QString &language, const QString &contentCode,
                                const QByteArray &model,
                                const QString &ffmpeg, const std::atomic_bool *cancel, const QString &introVoice) {
    const QString code = type == "AllThatApply" ? "ATA" : type == "PointStealer" ? "PS" :
                         type == "TopRank" ? "TR" : type == "HigherLower" ? "WSO" : "FOF";
    QTemporaryDir temp;
    if (!temp.isValid())
        fail(temp.errorString());
    QStringList sources;
    QMap<QString, QString> skuFolders;
    for (const auto &q : questions) {
        const auto path = q.extra["source_archive"].toString();
        if (q.classicRound() != type)
            continue;
        // Brain of the World numbers its regional folders independently on
        // each disc. Reuse the locale selected by the importer for this take.
        const auto ref = q.localized()["source_speech"].toObject();
        const auto folder = ref["entry"].toString().section('/', -3, -3);
        if (folder.startsWith("SKU_LOCALE") && folder.size() == 11 && folder.back().isDigit())
            skuFolders[path] = folder;
        if (!path.isEmpty() && !sources.contains(path) &&
            (QFileInfo(path).isDir() || (DiscImage::isDiscImage(path) && QFileInfo(path).isFile())))
            sources << path;
    }
    Assets selected;
    if (!introVoice.isEmpty()) {
        if (code != "FOF") sources.clear();
        const auto title = classicTitle(type, contentCode);
        QString line = title + "!";
        if (contentCode == "pl")
            line = "Pora na rundę " + title + "! Przygotujcie buzzery!";
        else if (contentCode == "en")
            line = "Time for " + title + "! Get those buzzers ready!";
        const auto speech = synthesizeSpeech(line, introVoice, 0, temp.filePath("host.wav"));
        if (!speech.ok())
            fail(speech.error);
        selected.voice = speech.path;
    }
    int count = 0;
    for (const auto &source : sources) {
        checkCancelled(cancel);
        QTemporaryDir sourceDir(temp.filePath("disc-XXXXXX"));
        if (!sourceDir.isValid())
            fail(sourceDir.errorString());
        sourceDir.setAutoRemove(false); // The outer directory owns all takes through the mix.
        auto a =
            fromDisc(questions, source, skuFolders.value(source), code, contentCode, ffmpeg, sourceDir, cancel, !introVoice.isEmpty());
        const auto folder = language + "/CLASSIC/" + code + "/" + QString::number(++count) + "/";
        if (!a.music.isEmpty() && sources.size() > 1)
            writer.add(folder + "music.rsf", encodeMusic(a.music, ffmpeg, cancel));
        if (!a.film.isEmpty())
            writer.add(folder + "intro.sdi", encodeMovie(model, a.film, ffmpeg, cancel));
        for (auto it = a.speech.cbegin(); it != a.speech.cend(); ++it)
            writer.add(folder + it.key() + ".rsf", encodeSpeech(it.value(), ffmpeg, 0., cancel));
        // Preserve the dedicated bumper preference over a Mega interlude,
        // keeping a matching take when the preferred source lacks one.
        const bool prefer = selected.film.isEmpty() && !a.film.isEmpty();
        if (prefer)
            selected.film = a.film;
        if ((prefer || selected.voice.isEmpty()) && !a.voice.isEmpty())
            selected.voice = a.voice;
        if ((prefer || selected.music.isEmpty()) && !a.music.isEmpty())
            selected.music = a.music;
    }
    ClassicMedia result;
    if (!selected.music.isEmpty()) {
        result.loop = "BCL-BL_" + code;
        writer.add("Global/AUDIO/MUSIC/STREAMED/" + result.loop + ".rsf",
                   encodeMusic(selected.music, ffmpeg, cancel));
    }
    const auto raw = temp.filePath("frames.bgra"), clip = temp.filePath("intro.mkv");
    const auto voice = selected.voice;
    const auto music = selected.music;
    double duration = 4;
    if (!voice.isEmpty()) {
        // Decode first to size the animation to the actual localized take.
        const auto pcm = temp.filePath("host.pcm");
        runMedia(ffmpeg, {"-v", "error", "-i", voice, "-ac", "1", "-ar", "24000", "-f", "s16le", pcm}, cancel,
                 pcm);
        duration = std::max(duration, 1.15 + QFileInfo(pcm).size() / 48000.);
    }
    if (duration > 29.96)
        fail(QStringLiteral("Classic round introduction exceeds the 30 second movie limit: ") + type);
    frames(raw, code, classicTitle(type, contentCode), duration, cancel);
    QStringList args{
        "-v",         "error", "-f", "rawvideo", "-pixel_format", "bgra", "-video_size", "640x368",
        "-framerate", "25",    "-i", raw};
    if (!music.isEmpty())
        args << "-stream_loop" << "-1" << "-i" << music;
    if (!voice.isEmpty())
        args << "-i" << voice;
    if (!voice.isEmpty() && !music.isEmpty())
        args << "-filter_complex"
             << "[1:a]volume=0.19[bed];[2:a]adelay=550:all=1[v];[bed][v]amix=inputs=2:normalize=0";
    else if (!voice.isEmpty())
        args << "-af" << "adelay=550:all=1,apad";
    args << "-t" << QString::number(duration) << "-c:v" << "ffv1" << "-c:a" << "pcm_s16le" << clip;
    // The movie is bounded by the frame count and -t above. The PCM byte
    // limit passed to runMedia for the voice would truncate longer FFV1 clips.
    runMedia(ffmpeg, args, cancel);
    result.movie = "BCL-MX_" + code + ".sdi";
    writer.add(language + "/VIDEO/" + result.movie, encodeMovie(model, clip, ffmpeg, cancel));
    return result;
}
} // namespace studio::pack
