#include <QDataStream>
#include "omnivoice.h"
#include "media_tools.h"
#include <QJsonDocument>
#include "mod_catalog.h"
#include "profile_cast.h"
#include "mod_assets.h"
#include "mod_merge.h"
#include "mods.h"
#include "buzz_import.h"
#include "kip_import.h"
#include "legacy_import.h"
#include "pack_builder.h"
#include "pack_media.h"
#include "ps3_pkg_export.h"
#include <QScopeGuard>
#include "ps3_source.h"
#include "ps2_media.h"
#include "source_movie.h"
#include "project_media.h"
#include "ps4_pkg.h"
#include "languages.h"
#include "classic_media.h"
#include "pack_codec.h"
#include <zlib.h>
#include "question_pack_relocate.h"
#include "question_pack_ids.h"
#include <sstream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtEndian>
#include <QtTest>
#include <cmath>
#include <functional>

using namespace studio::pack;
class BuilderTest final : public QObject {
    Q_OBJECT
    QString fixture(const char *name) const {
        return QTest::qFindTestData(QString("fixtures/") + name, __FILE__, __LINE__);
    }
    QByteArray bytes(const QString &path) const {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return f.readAll();
    }
    bool write(const QString &path, const QByteArray &data) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    }
    QString deployMedia(const QString &source) {
        const auto runtime = QFileInfo(source).dir().absoluteFilePath("../runtime");
        QDir().mkpath(runtime + "/dev_hdd0");
        const auto installed = studio::installPack(source, runtime, "BCES00647", {}, nullptr, true, true);
        if (!installed.ok()) qWarning() << installed.error;
        return installed.installedPath;
    }
    studio::BuildRequest request(const QString &output) const {
        studio::BuildRequest r;
        r.document = studio::loadDocument(fixture("build-source-en.json")).document;
        r.templatePath = fixture("build-template.pak");
        r.outputDirectory = output;
        r.ffmpeg = studio::defaultFfmpeg();
        return r;
    }
    QByteArray riff(const QByteArray &rsf) const {
        QByteArray fmt;
        put(fmt, 0x270, 2);
        put(fmt, 1, 2);
        put(fmt, 48000, 4);
        put(fmt, 152 * 48000 / 1024, 4);
        put(fmt, 152, 2);
        put(fmt, 0, 2);
        put(fmt, 14, 2);
        put(fmt, 1, 2);
        put(fmt, 1024, 4);
        for (int v : {0, 0, 1, 0})
            put(fmt, v, 2);
        auto body = QByteArray("WAVEfmt ");
        put(body, fmt.size(), 4);
        body += fmt;
        body += "data";
        put(body, rsf.size() - 32, 4);
        body += rsf.mid(32);
        auto result = QByteArray("RIFF");
        put(result, body.size(), 4);
        return result + body;
    }
    // Minimal ISO 9660 image holding the given files (nested directories allowed).
    static QByteArray isoImage(const QMap<QString, QByteArray> &files, const QString &splitFile = {}) {
        QVector<QByteArray> sectors(18, QByteArray(2048, '\0'));
        auto record = [](quint32 extent, quint32 size, bool directory, const QByteArray &name, bool more = false) {
            QByteArray r(33, '\0');
            qToLittleEndian<quint32>(extent, r.data() + 2);
            qToBigEndian<quint32>(extent, r.data() + 6);
            qToLittleEndian<quint32>(size, r.data() + 10);
            qToBigEndian<quint32>(size, r.data() + 14);
            r[25] = directory ? 2 : more ? char(0x80) : 0;
            r[28] = 1;
            r[31] = 1;
            r[32] = char(name.size());
            r += name;
            if (r.size() % 2)
                r += '\0';
            r[0] = char(r.size());
            return r;
        };
        std::function<QPair<quint32, quint32>(const QString &)> directory = [&](const QString &prefix) {
            const auto self = quint32(sectors.size());
            sectors << QByteArray(2048, '\0');
            QByteArray body = record(self, 2048, true, QByteArray(1, '\0')) + record(self, 2048, true, QByteArray(1, '\1'));
            QSet<QString> children;
            for (auto it = files.cbegin(); it != files.cend(); ++it) {
                if (!it.key().startsWith(prefix))
                    continue;
                const auto rest = it.key().mid(prefix.size());
                if (rest.contains('/')) {
                    const auto child = rest.section('/', 0, 0);
                    if (!children.contains(child)) {
                        children.insert(child);
                        const auto sub = directory(prefix + child + '/');
                        body += record(sub.first, sub.second, true, child.toLatin1());
                    }
                } else {
                    auto start = quint32(sectors.size());
                    const auto name = (rest + ";1").toLatin1();
                    const bool split = it.key() == splitFile && it->size() > 2048;
                    const int firstExtentSize = split ? 2048 : 0;
                    if (split) {
                        body += record(start, firstExtentSize, false, name, true);
                        sectors << it->left(firstExtentSize) << QByteArray(2048, '\xff');
                        start = quint32(sectors.size());
                    }
                    for (qint64 at = firstExtentSize; at < std::max<qint64>(1, it.value().size()); at += 2048)
                        sectors << it.value().mid(at, 2048).leftJustified(2048, '\0');
                    body += record(start, quint32(it.value().size() - firstExtentSize), false, name);
                }
            }
            sectors[self] = body.leftJustified(2048, '\0');
            return qMakePair(self, quint32(2048));
        };
        const auto root = directory({});
        QByteArray pvd(2048, '\0');
        pvd[0] = 1;
        pvd.replace(1, 5, "CD001");
        pvd[6] = 1;
        pvd.replace(156, 34, record(root.first, root.second, true, QByteArray(1, '\0')));
        sectors[16] = pvd;
        sectors[17][0] = char(255);
        sectors[17].replace(1, 5, "CD001");
        QByteArray out;
        for (const auto &s : sectors)
            out += s;
        return out;
    }
    // CISO v1 with raw-deflate blocks; block 17 is stored to cover both kinds.
    static QByteArray csoImage(const QByteArray &iso) {
        const int blocks = int(iso.size() / 2048);
        QByteArray out("CISO", 4);
        put(out, 0, 4);
        put(out, quint64(iso.size()), 8);
        put(out, 2048, 4);
        out += char(1);
        out += char(0);
        put(out, 0, 2);
        const int indexAt = out.size();
        out += QByteArray((blocks + 1) * 4, '\0');
        for (int i = 0; i < blocks; ++i) {
            const auto block = iso.mid(qint64(i) * 2048, 2048);
            quint32 entry = quint32(out.size());
            if (i == 17) {
                entry |= 0x80000000u;
                out += block;
            } else {
                QByteArray packed(4096, '\0');
                z_stream z{};
                deflateInit2(&z, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
                z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(block.constData()));
                z.avail_in = uInt(block.size());
                z.next_out = reinterpret_cast<Bytef *>(packed.data());
                z.avail_out = uInt(packed.size());
                deflate(&z, Z_FINISH);
                packed.truncate(packed.size() - int(z.avail_out));
                deflateEnd(&z);
                out += packed;
            }
            qToLittleEndian<quint32>(entry, out.data() + indexAt + i * 4);
        }
        qToLittleEndian<quint32>(quint32(out.size()), out.data() + indexAt + blocks * 4);
        return out;
    }
    // PS2 round record: presentation, media, media 2, category byte, 1-based strings.
    static QByteArray ps2Record(int media, int category, int first) {
        QByteArray r;
        for (int w = 0; w < 14; ++w)
            put(r, w == 1 ? media : w == 2 ? 0x7fff : w >= 9 ? first + (w - 9) : 0, 2);
        r[8] = char(category);
        return r;
    }

    // One deflated entry in a ZIP (QuestionImages.bytes may compress its JPEGs).
    static QByteArray deflatedZip(const QString &name, const QByteArray &data) {
        QByteArray packed(int(compressBound(uLong(data.size()))) + 64, '\0');
        z_stream z{};
        deflateInit2(&z, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
        z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
        z.avail_in = uInt(data.size());
        z.next_out = reinterpret_cast<Bytef *>(packed.data());
        z.avail_out = uInt(packed.size());
        deflate(&z, Z_FINISH);
        packed.truncate(packed.size() - int(z.avail_out));
        deflateEnd(&z);
        const auto n = name.toUtf8();
        const quint32 crc = studio::pack::crc32(data);
        QByteArray local("PK\3\4", 4);
        for (auto [v, bytes] : {std::pair<quint64, int>{20, 2}, {0, 2}, {8, 2}, {0, 4}, {crc, 4},
                                {quint64(packed.size()), 4}, {quint64(data.size()), 4}, {quint64(n.size()), 2}, {0, 2}})
            put(local, v, bytes);
        local += n + packed;
        QByteArray central("PK\1\2", 4);
        for (auto [v, bytes] : {std::pair<quint64, int>{20, 2}, {20, 2}, {0, 2}, {8, 2}, {0, 4}, {crc, 4},
                                {quint64(packed.size()), 4}, {quint64(data.size()), 4}, {quint64(n.size()), 2}, {0, 2},
                                {0, 2}, {0, 2}, {0, 2}, {0, 4}, {0, 4}})
            put(central, v, bytes);
        central += n;
        QByteArray end("PK\5\6", 4);
        for (auto [v, bytes] : {std::pair<quint64, int>{0, 2}, {0, 2}, {1, 2}, {1, 2}, {quint64(central.size()), 4},
                                {quint64(local.size()), 4}, {0, 2}})
            put(end, v, bytes);
        return local + central + end;
    }
    // Unity TextAsset as serialized in resources.assets.
    static QByteArray textAsset(const QByteArray &name, const QByteArray &text) {
        QByteArray out;
        put(out, name.size(), 4);
        out += name;
        while (out.size() % 4)
            out += '\0';
        put(out, text.size(), 4);
        out += text;
        while (out.size() % 4) // Unity aligns every field to 4 bytes.
            out += '\0';
        return out + QByteArray(4, '\0');
    }
    static QByteArray utf16Loc(const QStringList &lines) {
        const auto text = QString("String ID\tText\r\n" + lines.join("\r\n") + "\r\n");
        return QByteArray("\xff\xfe", 2) +
               QByteArray(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    }

    QByteArray syntheticMovieTemplate() const {
        QByteArray movieTemplate(5 * 2048, '\0');
        const QVector<int> header = {0, 48000, 2, 0xa00, 640, 368, 640 * 368, 29970, 6000000,
                                     0x50, 2048, 2048, int(movieTemplate.size()), 0, 1601, 12808};
        for (int i = 0; i < header.size(); ++i)
            patch(movieTemplate, i * 4, header[i], 4, true);
        movieTemplate.replace(64, 8, "SDIVIDEO");
        auto checksumInput = movieTemplate.left(0x4c);
        checksumInput.replace(56, 4, movieTemplate.mid(60, 4));
        checksumInput.replace(60, 4, movieTemplate.mid(56, 4));
        patch(movieTemplate, 76, crc32(checksumInput) ^ 0xffffffffu ^ 0xfabcdef7u, 4, true);
        for (int i = 0; i < 4; ++i)
            movieTemplate.replace((i + 1) * 2048, 12, QByteArray::fromHex("000001ba2100010001882705"));
        movieTemplate.replace(2048 + 12, 15, QByteArray::fromHex("000001bb00098827050620ffc0c004"));
        movieTemplate.replace(4096 + 12, 15, QByteArray::fromHex("000001bb00098827050221ffe0e02e"));
        movieTemplate.replace(6144 + 12, 6, QByteArray::fromHex("000001bf07ee"));
        movieTemplate.replace(6144 + 32, 12, "SofdecStream");
        movieTemplate.replace(8192 + 12, 6, QByteArray::fromHex("000001bf07ee"));
        movieTemplate.replace(8192 + 18, 7, "CRITAGS");
        movieTemplate.replace(8192 + 0x5f, 9, QByteArray("0V029970\0", 9));
        movieTemplate.replace(8192 + 0x1a2, 7, "SFV:SRC");
        return movieTemplate;
    }

  private slots:
    // Opt-in acceptance fixture: never fetch or check in game assets. With the
    // keep flag set, the resulting ordinary (not forced-plan) pack is playable.
    void localPolishQuizTvRoundTrip() {
        const auto source = qEnvironmentVariable("BUZZ_TEST_POLISH_QUIZTV_USRDIR");
        if (source.isEmpty())
            QSKIP("Requires the user's local Polish Quiz TV and Quiz World discs");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto imported = studio::importBuzz(source + "/PACK0002/POLPACK0002.PAK", "pl", true);
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        studio::Document doc;
        doc.title = QStringLiteral("Muzyka - Quiz TV");
        doc.language = "pl";
        int counts[3]{}, clips = 0;
        for (auto q : imported.document.questions) {
            const int kind = q.pictureAnswers() ? 2 : q.allThatApply() ? 1 : 0;
            if (counts[kind] >= (kind == 0 ? 48 : 12) || !studio::preflightBuildProblem(q).isEmpty()) continue;
            // The first ordinary records on this disc all require media.
            // Include the text questions required by the pack finale too.
            if (kind == 0 && (!q.image.isEmpty() || !q.video.isEmpty() || !q.music.isEmpty())) {
                if (clips >= 8) continue;
                ++clips;
            }
            if (kind == 2) {
                QCOMPARE(q.answerImages.size(), 4);
                for (const auto &image : q.answerImages) QVERIFY(!QImage(image).isNull());
            }
            q.subjectId = 175; // Music
            q.categoryId = 216; // 80s Music
            doc.questions << q;
            ++counts[kind];
        }
        qInfo() << "Imported and selected ordinary/multiple/picture:" << counts[0] << counts[1] << counts[2];
        QVERIFY(counts[0] == 48 && counts[1] == 12 && counts[2] == 12);
        for (auto q : doc.questions) {
            if (!q.pictureAnswers()) continue;
            const auto expected = QImage(q.answerImages[2]);
            const auto replacement = q.answerImages[1];
            q.answerImages[0] = replacement; // an existing user edit must survive recovery
            q.answerImages[2].clear();
            QVERIFY(q.hasUnresolvedVisualMedia());
            QVector<studio::Question> recover{q};
            QStringList warnings;
            QCOMPARE(studio::recoverBuzzPictures(recover, studio::defaultFfmpeg(), warnings, nullptr), 1);
            QCOMPARE(recover.first().answerImages[0], replacement);
            QCOMPARE(QImage(recover.first().answerImages[2]), expected);
            QVERIFY(!recover.first().hasUnresolvedVisualMedia());
            break;
        }
        doc.questions.first().text.prepend(QStringLiteral("Quiz TV: "));
        const auto project = temp.filePath("music.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(doc, project, &error), qPrintable(error));
        auto reopened = studio::loadDocument(project, "pl");
        QVERIFY2(reopened.ok(), qPrintable(reopened.error));
        QCOMPARE(reopened.document.questions.first().text, doc.questions.first().text);
        studio::BuildRequest req;
        req.document = reopened.document;
        req.templatePath = qEnvironmentVariable("BUZZ_TEST_POLISH_QW_TEMPLATE");
        req.quizTvSource = source + "/GAME/GLOBALSCRIPTS.PAK";
        req.includeQuizTvRoundMedia = true;
        req.outputDirectory = temp.filePath("export");
        req.ffmpeg = studio::defaultFfmpeg();
        req.number = 150;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.questions, 72);
        QCOMPARE(built.quizTvRoundMediaFiles, 18);
        Archive originalMedia(source + "/GAME/POL.PAK");
        Archive exported(deployMedia(built.path));
        int matched = 0;
        for (const auto &name : exported.entries.keys()) {
            if (!name.startsWith("POL/VIDEO/BQC-RB_") && !name.startsWith("Global/Audio/MUSIC/STREAMED/BQC-B") &&
                !name.startsWith("POL/AUDIO/COMMENTARY/ONDEMAND/") && !name.endsWith("/BQC-RoundBumper.rsf"))
                continue;
            QVERIFY(exported.read(name) == originalMedia.read(name));
            ++matched;
        }
        QCOMPARE(matched, 18);
        for (const auto *suffix : {"ATA", "PS"}) {
            const auto intro = exported.read(QString("POL/VIDEO/BQC-MX_music_%1.sdi").arg(suffix));
            validateSdi(intro);
            QCOMPARE(u32(intro, 4, true), 48000u);
            QCOMPARE(u32(intro, 8, true), 2u);
            QCOMPARE(u32(intro, 52, true), 300u);
        }
        QCOMPARE(built.skipped, 0);
        const auto design = exported.read("POL/SCRIPTS/GENERATED/buzzroundtypes.clu");
        QVERIFY(design.contains("'BQC-BL_PS'"));
        QVERIFY(design.contains("'BQC-BL_ATA'"));
        QVERIFY(exported.read("POL/SCRIPTS/buzzpointstealerroundstart.clu").contains("['p150s_music'] = 'music'"));
        QVERIFY(exported.read("POL/SCRIPTS/buzzpointstealerroundstart.clu").contains("BuzzStartRound('PointStealer'"));
        QVERIFY(exported.read("POL/SCRIPTS/buzzallthatapplyroundstart.clu").contains("BuzzStartRound('AllThatApply'"));
        QVERIFY(design.contains("CreateGamePlanDesign('GAMEPLAN_BUZZ_QTV_150')"));
        QVERIFY(design.contains("AddGamePlanDesignRound('AllThatApply', 0)\n"
                                "AddGamePlanDesignRound('TriggerFinger', 0)\n"
                                "AddGamePlanDesignRound('PointStealer', 0)\n"));
        QVERIFY(design.contains("AddGamePlanDesignRound('FinalCountdown', 3)"));
        const auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        const auto installed = studio::installPack(built.path, runtime, "BCES00647");
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        Archive standalone(installed.installedPath);
        QVERIFY(!standalone.entries.contains("POL/VIDEO/BQC-MX_Default_PS.sdi"));
        QVERIFY(standalone.read("POL/SCRIPTS/register.clu").contains("buzz.classic-expansion"));
        QVERIFY(standalone.read("POL/SCRIPTS/buzzpointstealerroundstart.clu").contains("BuzzStartRound"));
        if (qEnvironmentVariableIsSet("BUZZ_TEST_KEEP_LOCAL_PACK")) {
            temp.setAutoRemove(false);
            qInfo() << "Local-only playable pack:" << installed.installedPath;
        }
    }
    void masterQuizLoop() {
        QByteArray vag(48 + 48 + 16, '\0');
        vag.replace(0, 4, "VAGp");
        patch(vag, 12, 48, 4, true);
        patch(vag, 16, 44100, 4, true);
        vag[49] = 6;
        vag[65] = 2;
        vag[81] = 3;
        vag[50] = 1;
        vag[96] = char(255); // trailing data is outside the declared loop
        const auto wav = studio::decodeRoundLoop(vag);
        QCOMPARE(wav.size(), 44 + 3 * 28 * 2);
        QCOMPARE(u32(wav, 24), 44100u);
        QCOMPARE(u16(wav, 22), 1);
        QCOMPARE(u16(wav, 44), 4096);
        QVERIFY_EXCEPTION_THROWN(studio::decodeRoundLoop(vag.left(95)), std::runtime_error);
    }
    void roundLibrary() {
        QTemporaryDir tmp;
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] { QDir::setCurrent(old); buzz_mods::load(); });
        QVERIFY(tmp.isValid() && QDir::setCurrent(tmp.path()) && QDir().mkdir("dev_hdd0"));
        const auto src = tmp.filePath("library.buzzmod");
        const auto write = [&](const QByteArray &code) {
            ArchiveWriter zip(src);
            zip.add("manifest.json", R"({"apiVersion":3,"type":"roundLibrary","id":"example.library",
                "name":"Test","version":"1.0.0","entry":"scripts/test.lua","provides":["Bonus"]})");
            zip.add("scripts/test.lua", code);
            zip.commit();
        };
        write("function Bonus() end");
        studio::mods::install(tmp.path(), src);
        buzz_mods::load();
        QVERIFY(buzz_mods::catalog.at("example.library").library);
        QVERIFY(buzz_mods::query("example.library",""));
        QVERIFY(QFileInfo("mods/example.library/rounds.lua").size()>0);
        write(QByteArray(256*1024+1, 'x'));
        QVERIFY_EXCEPTION_THROWN(studio::mods::install(tmp.path(), src), std::runtime_error);
        studio::mods::enable(tmp.path(), "example.library", false);
        buzz_mods::load();
        QVERIFY(!buzz_mods::query("example.library",""));
        studio::mods::uninstall(tmp.path(), "example.library");
        QVERIFY(!QFileInfo::exists("mods/example.library/rounds.lua"));
    }
    void frontendState() {
        QTemporaryDir tmp;
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] { QDir::setCurrent(old); buzz_mods::load(); });
        QVERIFY(tmp.isValid() && QDir::setCurrent(tmp.path()) && QDir().mkdir("dev_hdd0"));
        const auto src = tmp.filePath("test.buzzmod");
        ArchiveWriter zip(src);
        QJsonObject manifest{{"apiVersion",3},{"name","Front"},{"id","front"},{"version","1.0.0"},
                             {"type","frontend"},{"entry","scripts/init.lua"},
                             {"state",QJsonArray{QJsonObject{{"id","lang"},{"label","Language"}}}}};
        zip.add("manifest.json", QJsonDocument(manifest).toJson());
        zip.add("scripts/init.lua", "Buzz.on('frontend.boot', function() end)");
        zip.commit();
        studio::mods::install(tmp.path(), src);
        buzz_mods::load();
        QVERIFY(QFileInfo("mods/front/frontend.lua").size()>0);
        using namespace buzz_mods;
        QVERIFY(!stateAction("front","other","save","pl"));
        QVERIFY(!stateAction("front","lang","save","../escape"));
        QVERIFY(stateAction("front","lang","choice","pl"));
        QVERIFY(stateAction("front","lang","save","pl"));
        QCOMPARE(stateChoice("front","lang").values.size(),size_t(1));
        load();
        QVERIFY(stateAction("front","lang","choice","pl"));
        QCOMPARE(stateChoice("front","lang").current, std::string("pl"));
        load();
        QVERIFY(stateAction("front","lang","is","pl"));
        QVERIFY(stateChoice("front","lang").values.empty());
        QVERIFY(stateAction("front","lang","save","en"));
        load();
        QVERIFY(stateAction("front","lang","is","en"));
        QVERIFY(stateAction("front","lang","reset",""));
        load();
        QVERIFY(stateChoice("front","lang").current.empty());
        QVERIFY(!stateAction("front","lang","is","en"));
        studio::mods::uninstall(tmp.path(),"front");
        QVERIFY(!QFileInfo::exists("mods/front/frontend.lua"));
    }
    void minimumModVersion() {
        QTemporaryDir tmp;
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] { QDir::setCurrent(old); buzz_mods::load(); });
        QVERIFY(tmp.isValid() && QDir::setCurrent(tmp.path()) && QDir().mkdir("dev_hdd0"));
        const auto src = tmp.filePath("test.buzzmod");
        auto build = [&](QString id, QString version, QJsonArray deps) {
            ArchiveWriter zip(src);
            QJsonObject manifest{{"apiVersion",3},{"name",id},{"id",id},{"version",version},
                                 {"type","gameplay"},{"entry","scripts/init.lua"},
                                 {"event","pie.scoring"},{"requires",deps}};
            zip.add("manifest.json", QJsonDocument(manifest).toJson());
            zip.add("scripts/init.lua", "return function() end");
            zip.commit();
            studio::mods::install(tmp.path(), src);
        };
        auto installBonus = [&](QString min) {
            build("bonus", "1.0.0", {QJsonObject{{"id","pie"},{"minVersion",min}}});
        };
        build("pie","1.0.0",{});
        QVERIFY_EXCEPTION_THROWN(installBonus("1.1.0"), std::exception);
        QVERIFY_EXCEPTION_THROWN(installBonus("1.x"), std::exception);
        build("pie","1.1.0",{});
        installBonus("1.1.0");
        build("child","1.0.0",{"bonus"});
        buzz_mods::load();
        QVERIFY(buzz_mods::query("child",""));
        build("pie","1.0.0",{});
        buzz_mods::load();
        QVERIFY(!buzz_mods::query("bonus","") && !buzz_mods::query("child",""));
        QVERIFY(buzz_mods::catalog.at("bonus").reason.find("1.1.0") != std::string::npos);
        build("pie","1.10.0",{});
        installBonus("1.9.9");
        buzz_mods::load();
        QVERIFY(buzz_mods::query("child",""));
    }
    void installApiThree() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid() && QDir(tmp.path()).mkdir("dev_hdd0"));
        const auto src = tmp.filePath("test.buzzmod");
        auto build = [&](QByteArray fields) {
            ArchiveWriter zip(src);
            zip.add("manifest.json", "{\"apiVersion\":3,\"name\":\"Test\",\"version\":\"1.0.0\",\"id\":\"test\"," +
                fields + "}");
            zip.add("scripts/init.lua", "return function() end");
            zip.commit();
            studio::mods::install(tmp.path(), src);
        };
        build("\"type\":\"gameplay\",\"entry\":\"scripts/init.lua\",\"event\":\"pie.scoring\"");
        build("\"type\":\"gameplay\",\"entry\":\"scripts/init.lua\",\"hooks\":[{\"kind\":\"after\",\"target\":\"A.fn\"}]");
        QFile hook(tmp.filePath("mods/test/gameplay.lua"));
        QVERIFY(hook.open(QIODevice::ReadOnly));
        QVERIFY(hook.readAll().contains("['after:A.fn']=true"));
        hook.close();
        const QByteArray invalid = "\"type\":\"gameplay\",\"entry\":\"scripts/init.lua\",\"hooks\":[{\"kind\":\"after\",\"target\":\"bad'\"}]";
        QVERIFY_EXCEPTION_THROWN(build(invalid), std::exception);
        build("\"type\":\"scriptPatch\",\"patches\":[{\"operation\":\"remove\",\"target\":\"test.lua\",\"find\":\"test\"}]");
        QCOMPARE(QFileInfo(hook).size(), qint64(0));
        QFile index(tmp.filePath("mods/test/info"));
        QVERIFY(index.open(QIODevice::ReadOnly));
        QVERIFY(index.readAll().contains("@patch GLOBALSCRIPTS.PAK"));
    }
    void profileCharacterRoundTrip() {
        using namespace buzz_profiles;
        Profiles session;
        std::vector<Byte> save(196608);
        auto d=save.data(), p=d+35060;
        std::memcpy(d+16,"MAGICSAVESUPPORT",16);
        std::memcpy(d+336,"ProfileManager",14);
        std::memcpy(d+63728,"[SENTINEL-BYTES]",16);
        put(d+352,400); put(d+356,34592); put(d+35008,0xd0d0baba);
        p[1]='A'; put(p+172,13); put(p+176,16);
        const auto original=save;
        QCOMPARE(session.load(d,save.size()-1),0u);
        QCOMPARE(session.load(d,save.size()),1u);
        QCOMPARE(word(p+172),7u);
        QCOMPARE(word(p+176),0u);
        session.preserve(d,save.size());
        QVERIFY(save==original);
        session.cast.ids[12]=13;
        session.cast.size=13;
        QCOMPARE(session.load(d,save.size()),1u);
        QCOMPARE(word(p+176),12u);
        session.cast=Cast{};
        QCOMPARE(session.load(d,save.size()),1u);
        put(p+172,40); put(p+176,1);
        session.preserve(d,save.size());
        QCOMPARE(word(p+172),40u);
        QCOMPARE(word(p+176),1u);
        QVERIFY(!session.cast.parse(d,save.size()));
    }
    void roundLibraryWithResourceContract() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid() && QDir(tmp.path()).mkdir("dev_hdd0"));
        const auto src = tmp.filePath("test.buzzmod");
        ArchiveWriter zip(src);
        zip.add("manifest.json", R"({"apiVersion":5,"type":"roundLibrary","name":"API5","id":"test","version":"1.0.0","entry":"scripts/init.lua","provides":["Demo"],"resources":{"id":"local","schema":1},"bundledResources":[]})");
        zip.add("scripts/init.lua", "function BuzzStartRound() end");
        zip.commit();
        studio::mods::install(tmp.path(),src);
        const auto row=studio::mods::list(tmp.path()).first().toObject();
        QVERIFY(!row["blocked"].toString().isEmpty());
        QVERIFY(!row["enabled"].toBool());
    }
    void installApiFour() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid() && QDir(tmp.path()).mkdir("dev_hdd0"));
        const auto src = tmp.filePath("test.buzzmod");
        auto build = [&](QByteArray entry, QByteArray extra = {}) {
            ArchiveWriter zip(src);
            zip.add("manifest.json", R"({"apiVersion":4,"type":"gameplay","name":"API4","id":"test","version":"1.0.0","entry":"scripts/init.lua")" + extra + "}");
            zip.add("scripts/init.lua", entry);
            zip.add("scripts/sub/a.lua", R"lua(
                -- Buzz.on('fake', ignored)
                --[=[ Buzz.include('not-here.lua') ]=]
                local example = "Buzz.on('fake', ignored)"
                local long = [[Buzz.hook.replace('ignored', fn)]]
                local function points(ctx) return ctx.place end
                Buzz.include('scripts/sub/b.lua')
                Buzz.on('pie.scoring', points)
            )lua");
            zip.add("scripts/sub/b.lua", "Buzz.hook.modifyArgs(\n'Model.SetPosition', function(ctx) end)");
            zip.commit();
            studio::mods::install(tmp.path(), src);
        };
        build("Buzz.include('scripts/sub/a.lua')\nBuzz.on('round.support',function() end)");
        auto read = [&](QString name) {
            QFile f(tmp.filePath("mods/test/" + name));
            if (!f.open(QIODevice::ReadOnly)) return QByteArray();
            return f.readAll();
        };
        const auto script = read("gameplay.lua");
        QVERIFY(script.contains("['pie.scoring']=true") && script.contains("['round.support']=true"));
        QVERIFY(script.contains("['modifyArgs:Model.SetPosition']=true"));
        QVERIFY(!script.contains("Buzz.include('scripts/"));
        const auto info = read("info");
        const auto row = studio::mods::list(tmp.path()).first().toObject();
        QVERIFY(!row.contains("event"));
        QCOMPARE(row.value("events").toArray().size(), 2);
        QCOMPARE(row.value("hooks").toArray().first().toObject().value("target").toString(), QStringLiteral("Model.SetPosition"));
        QCOMPARE(info.count("@event "), 2);
        QCOMPARE(info.count("@hook "), 1);
        for (auto bad : {"Buzz.include('scripts/init.lua')", "Buzz.include('../bad.lua')",
                         "Buzz.include('scripts/sub/a.lua') Buzz.include('scripts/sub/b.lua')",
                         "Buzz.include('absent.lua')", "Buzz.on(name, fn)", "Buzz.on('bad', fn)",
                         "Buzz.on('pie.scoring', f) Buzz.on('pie.scoring', f)",
                         "Buzz.hook.before('_G.IncludeScript', f)", "Buzz.hook.after(target, f)",
                         "Buzz.hook.replace('A', f) Buzz.hook.replace('A', g)"})
            QVERIFY_EXCEPTION_THROWN(build(bad), std::exception);
        QVERIFY_EXCEPTION_THROWN(build("Buzz.on('round.support',f)", ",\"hooks\":[]"), std::exception);
        QCOMPARE(read("gameplay.lua"), script);
        QCOMPARE(read("info"), info);
    }
    void hookSchedule() {
        QTemporaryDir tmp;
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] { QDir::setCurrent(old); buzz_mods::load(); });
        QVERIFY(tmp.isValid() && QDir::setCurrent(tmp.path()));
        auto add = [](QString id, QByteArray body) {
            QVERIFY(QDir().mkpath("mods/" + id));
            QFile file("mods/" + id + "/info");
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("Test\n1.0.0\n" + body + "\n");
        };
        add("a", "z");
        add("b", "");
        add("z", "");
        buzz_mods::load();
        QVERIFY((buzz_mods::order == std::vector<std::string>{"z","a","b"}));
        QVERIFY(QFile::remove("mods/z/info"));
        add("early", "\n@priority -1\n@hook before:Score");
        add("late", "\n@priority -10\n@after early\n@after missing\n@hook after:Score");
        add("base", "\n@hook modifyReturn:Score");
        add("a", "\n@after b");
        add("b", "\n@after a");
        add("x", "\n@hook replace:Score");
        add("y", "\n@hook replace:_G.Score");
        add("child", "x");
        buzz_mods::load();
        QVERIFY((buzz_mods::order == std::vector<std::string>{"early","late","base"}));
        QVERIFY(buzz_mods::catalog.at("a").reason.find("cycle") != std::string::npos);
        QVERIFY(buzz_mods::catalog.at("x").reason.find("Score") != std::string::npos);
        QVERIFY(!buzz_mods::query("child", ""));
        add("four", "\n@api 4\n@event round.support\n@event pie.scoring");
        add("other", "\n@api 4\n@event pie.scoring");
        add("dependent", "four");
        add("listener", "\n@api 4\n@event frontend.boot");
        add("second", "\n@api 4\n@event frontend.boot");
        buzz_mods::load();
        QVERIFY(!buzz_mods::catalog.at("four").active && !buzz_mods::catalog.at("other").active);
        QVERIFY(!buzz_mods::catalog.at("dependent").active);
        QVERIFY(buzz_mods::catalog.at("listener").active && buzz_mods::catalog.at("second").active);
        add("other", "\n@event pie.scoring");
        buzz_mods::load();
        QVERIFY(!buzz_mods::catalog.at("four").active && buzz_mods::catalog.at("other").active);
    }
    void mergeAssetArchives() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] {
            QDir::setCurrent(old);
            buzz_mods::load();
        });
        QVERIFY(QDir::setCurrent(tmp.path()));
        struct TestArchive {
            unzFile zip;
            explicit TestArchive(const std::filesystem::path &path) : zip(unzOpen(path.string().c_str())) {
                if (!zip) throw std::runtime_error("invalid test archive");
            }
            ~TestArchive() { unzClose(zip); }
        };
        auto write = [](QString path, QByteArray script, QByteArray image, QByteArray sound) {
            ArchiveWriter zip(path);
            zip.add("a.lua", script);
            zip.add("m.bin", image);
            zip.add("s.bin", sound);
            zip.commit();
        };
        auto info = [](QString id, QByteArray dep = {}) {
            QVERIFY(QDir().mkpath("mods/" + id + "/assets"));
            QFile file("mods/" + id + "/info");
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("Test\n1.0.0\n" + dep + "\n");
        };
        info("left");
        info("right");
        info("child", "left");
        info("independent");
        const QString left = "mods/left/assets/GLOBAL.PAK", right = "mods/right/assets/GLOBAL.PAK";
        write("original", "a\nb\nc\n", "old", "old");
        {
            ArchiveWriter first("bank1");
            first.add("m.bin","changed");
            first.commit();
            ArchiveWriter second("bank2");
            second.add("s.bin","voice");
            second.commit();
            buzz_mods::merge::combine<TestArchive>("original", {"bank1"}, "with-base", {}, {"bank1"});
            Archive stock(QStringLiteral("with-base"));
            QCOMPARE(stock.read("m.bin"),QByteArray("changed"));
            QCOMPARE(stock.read("s.bin"),QByteArray("old"));
            buzz_mods::merge::combine<TestArchive>({}, {"bank1","bank2"}, "added", {}, {"bank1","bank2"});
            Archive fresh(QStringLiteral("added"));
            QCOMPARE(fresh.read("m.bin"),QByteArray("changed"));
            QCOMPARE(fresh.read("s.bin"),QByteArray("voice"));
        }
        using buzz_mods::Patch;
        const Patch first{"GLOBAL.PAK","a.lua","insertAfter","a","!",1};
        const Patch second{"GLOBAL.PAK","a.lua","replace","b","B",1};
        const Patch third{"GLOBAL.PAK","a.lua","insertBefore","c","?",1};
        buzz_mods::merge::combine<TestArchive>("original", {}, "patched", {first, second, third, second});
        {
            Archive result(QStringLiteral("patched"));
            QCOMPARE(result.read("a.lua"), QByteArray("a!\nB\n?c\n"));
        }
        auto apply = [](std::string text, unsigned count) {
            return buzz_mods::merge::patchText("a.lua", text, {Patch{"","a.lua","remove","a","",count}});
        };
        QVERIFY(apply("aba", 2) == "b");
        QVERIFY_EXCEPTION_THROWN(apply("aba", 1), std::exception);
        QVERIFY_EXCEPTION_THROWN(apply("b", 1), std::exception);
        QVERIFY_EXCEPTION_THROWN(apply("\x1bLua", 1), std::exception);
        QVERIFY_EXCEPTION_THROWN(buzz_mods::merge::patchText("a.lua", "ab",
            {first, Patch{"","a.lua","remove","ab","",1}}), std::exception);
        write(left, "x\nb\nc\n", "new", "old");
        write(right, "a\nb\ny\n", "old", "new");
        write("mods/independent/assets/CHRSND02.PAK", "ok", "m", "s");
        const auto resolve = [](const std::string &, const buzz_mods::Sources &paths) {
            buzz_mods::merge::combine<TestArchive>("original", paths, "output");
            return std::filesystem::path("output");
        };
        buzz_mods::load();
        QCOMPARE(buzz_mods::overlays(resolve).size(), size_t(2));
        QVERIFY(buzz_mods::query("child", ""));
        {
            Archive result(QStringLiteral("output"));
            QCOMPARE(result.read("a.lua"), QByteArray("x\nb\ny\n"));
            QCOMPARE(result.read("m.bin"), QByteArray("new"));
            QCOMPARE(result.read("s.bin"), QByteArray("new"));
        }
        write(right, "y\nb\nc\n", "old", "new");
        buzz_mods::load();
        auto files = buzz_mods::overlays(resolve);
        QCOMPARE(files.size(), size_t(1));
        QVERIFY(files.count("CHRSND02.PAK"));
        QVERIFY(!buzz_mods::query("left", "") && !buzz_mods::query("child", ""));
        QVERIFY(buzz_mods::catalog.at("right").reason.find("line 1") != std::string::npos);
        QCOMPARE(buzz_mods::order.size(), size_t(1));
        write(right, "x\nb\nc\n", "new", "old");
        buzz_mods::load();
        QCOMPARE(buzz_mods::overlays(resolve).size(), size_t(2));
        write(right, "x\nb\nc\n", "other", "old");
        buzz_mods::load();
        QCOMPARE(buzz_mods::overlays(resolve).size(), size_t(1));
        Archive original(QStringLiteral("original"));
        QCOMPARE(original.read("m.bin"), QByteArray("old"));
        using buzz_mods::merge::mergeText;
        QCOMPARE(mergeText("s.txt", "a\nb\nc", {"start\na\nb\nc", "a\nb\nend"}),
                 std::string("start\na\nb\nend"));
        QVERIFY_EXCEPTION_THROWN(mergeText("s.clu", std::string("a\0b", 3), {"x","y"}), std::runtime_error);
    }
    void strictPatchFields() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid() && QDir(tmp.path()).mkdir("dev_hdd0"));
        const auto src = tmp.filePath("test.buzzmod");
        auto build = [&](QString key, QJsonValue value) {
            QJsonObject patch{{"target","a.lua"},{"operation","remove"},{"find","x"}};
            if (!key.isEmpty()) patch.insert(key, value);
            QJsonObject manifest{{"apiVersion",3},{"name","Patch"},{"id","patch"},{"version","1.0.0"},
                                 {"type","scriptPatch"},{"patches",QJsonArray{patch}}};
            ArchiveWriter zip(src);
            zip.add("manifest.json", QJsonDocument(manifest).toJson());
            zip.commit();
            studio::mods::install(tmp.path(), src);
        };
        build("", 0);
        build("expectedMatches", 2);
        QVERIFY_EXCEPTION_THROWN(build("expectedMatches", "2"), std::exception);
        QVERIFY_EXCEPTION_THROWN(build("expectedMatches", 1.5), std::exception);
        QVERIFY_EXCEPTION_THROWN(build("expectedMatches", QJsonValue::Null), std::exception);
        for (auto key : {"archive","target","operation","find","replace"})
            QVERIFY_EXCEPTION_THROWN(build(key, 123), std::exception);
        QFile info(tmp.filePath("mods/patch/info"));
        QVERIFY(info.open(QIODevice::ReadOnly));
        QVERIFY(info.readAll().contains(" remove 2 "));
    }
    void studioWasm() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(QDir(tmp.path()).mkdir("dev_hdd0"));
        const auto mod=tmp.filePath("wasm.buzzmod"), res=tmp.filePath("test.txt");
        const auto prefix=QByteArray::fromHex(
            "0061736d01000000" "01060160017f017e" "03020100" "050401011111"
            "070c010862757a7a5f72756e0000");
        auto build=[&](QByteArray module, int api=6) {
            ArchiveWriter zip(mod);
            zip.add("manifest.json", R"({"apiVersion":)" + QByteArray::number(api)
                + R"(,"id":"wasm","version":"1.0.0","type":"studio","name":"Echo","studio":{"entry":"studio/tool.lua","output":"text"}})");
            zip.add("studio/tool.lua", R"(return Studio.tools.register {
                sources={},build=function()
                    local data=Studio.inflateRaw(Studio.deflateRaw("ok"))
                    Studio.print(Studio.wasm("studio/test.wasm",data))
                    return "done"
                end
            })");
            zip.add("studio/test.wasm",module);
            zip.commit();
            studio::mods::install(tmp.path(),mod);
        };
        // buzz_run(n) returns (1 MiB << 32) | n.
        auto echo=prefix+QByteArray::fromHex("0a10010e00428080c0004220862000ad840b");
        build(echo);
        QCOMPARE(studio::mods::tool(tmp.path(),"wasm",{},res)["report"].toString(),"done");
        QFile f(res);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll().trimmed(),QByteArray("ok"));
        f.close();
        for (auto bad : {QByteArray("invalid"),echo+QByteArray::fromHex("080100"),
                         prefix+QByteArray::fromHex("0a0601040042000b"),
                         prefix+QByteArray::fromHex("0a0a01080003400c000b000b")}) {
            build(bad);
            QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(),"wasm",{},res),std::exception);
        }
        build(echo,5);
        QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(),"wasm",{},res),std::exception);
    }
    void studioResources() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] { QDir::setCurrent(old); buzz_mods::load(); });
        QVERIFY(QDir::setCurrent(tmp.path()));
        QVERIFY(QDir().mkdir("dev_hdd0"));
        const auto mod = tmp.filePath("provider.buzzmod");
        const auto res = tmp.filePath("sample.buzzresources");
        auto build = [&](int version, QByteArray body) {
            ArchiveWriter zip(mod);
            zip.add("manifest.json", R"({"apiVersion":5,"id":"provider","version":"1.0.0","type":"assets",
              "name":"Test","studio":{"entry":"studio/main.lua"},
              "resources":{"id":"files","target":"BCES00647","required":["GLOBAL.PAK"],"schema":)" + QByteArray::number(version) + "}}");
            zip.add("studio/main.lua",body);
            zip.commit();
            studio::mods::install(tmp.path(),mod);
        };
        const QByteArray script = R"(
            assert(not io and not os and not require and not debug and not loadfile and not package)
            return Studio.tools.register {
                sources={{id="text",kind="text",label="Name"}},
                build=function(f)
                    Studio.write("GLOBAL.PAK","Global/test.txt",f.text)
                    return f.text
                end
            })";
        const QByteArray incremental = R"(
            return Studio.tools.register {
                sources={{id="mode",kind="choice",options="Replace|Extend",default="Extend"},
                         {id="flag",kind="check",default="1"},
                         {id="input",kind="file",default="unexpected"}},
                build=function(f)
                    assert(f.flag=="1" and not f.input)
                    if f.mode=="Extend" then Studio.read("previous","GLOBAL.PAK","Global/test.txt") end
                    Studio.write("GLOBAL.PAK","Global/test.txt",f.mode)
                    return f.mode
                end
            })";
        build(1,incremental);
        QCOMPARE(studio::mods::tool(tmp.path(),"provider",{},res)["report"].toString(),"Extend");
        QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(),"provider",{{"mode","Bad"}},res),std::exception);
        QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(),"provider",{{"typo","1"}},res),std::exception);
        build(1,script);
        QCOMPARE(studio::mods::tool(tmp.path(),"provider")["sources"].toArray().size(),1);
        QVERIFY_EXCEPTION_THROWN(studio::mods::enable(tmp.path(),"provider",true), std::exception);
        QVERIFY(QFile::remove("mods/provider/disabled"));
        buzz_mods::load();
        QVERIFY(!buzz_mods::catalog.at("provider").active);
        QCOMPARE(studio::mods::tool(tmp.path(),"provider",{{"text","hello"}},res)["report"].toString(),"hello");
        studio::mods::enable(tmp.path(),"provider",false);
        QVERIFY_EXCEPTION_THROWN(studio::mods::install(tmp.path(),res),std::exception);
        QVERIFY(!QFileInfo::exists("mods/provider/current"));
        QVERIFY(QFileInfo::exists("mods/provider/disabled"));
        QVERIFY(QDir().mkpath("dev_hdd0/game/BCES00647/USRDIR/Patched"));
        studio::mods::install(tmp.path(),res);
        QVERIFY(!QFileInfo::exists("mods/provider/disabled"));
        studio::mods::enable(tmp.path(),"provider",false);
        studio::mods::install(tmp.path(),res);
        QVERIFY(QFileInfo::exists("mods/provider/disabled"));
        studio::mods::enable(tmp.path(),"provider",true);
        buzz_mods::load();
        QVERIFY(buzz_mods::catalog.at("provider").active);
        const auto dir = buzz_mods::catalog.at("provider").resources.dir;
        build(1,script);
        buzz_mods::load();
        QVERIFY(buzz_mods::catalog.at("provider").active);
        std::ofstream(dir/"GLOBAL.PAK",std::ios::binary|std::ios::in).put('X');
        build(1,incremental);
        QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(),"provider",{},res),std::exception);
        QCOMPARE(studio::mods::tool(tmp.path(),"provider",{{"mode","Replace"}},tmp.filePath("new.buzzresources"))["report"].toString(),"Replace");
        build(1,script);
        buzz_mods::load();
        QVERIFY(!buzz_mods::catalog.at("provider").active);
        QVERIFY_EXCEPTION_THROWN(studio::mods::enable(tmp.path(),"provider",true),std::exception);
        studio::mods::install(tmp.path(),res);
        studio::mods::tool(tmp.path(),"provider",{{"text","changed"}},res);
        studio::mods::install(tmp.path(),res);
        studio::mods::rollbackResources(tmp.path(),"provider");
        buzz_mods::load();
        QVERIFY(buzz_mods::catalog.at("provider").active);
        build(2,script);
        QVERIFY_EXCEPTION_THROWN(studio::mods::install(tmp.path(),res),std::exception);
        QVERIFY_EXCEPTION_THROWN(studio::mods::enable(tmp.path(),"provider",true),std::exception);
        build(2,"while true do end");
        QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(),"provider"),std::exception);
    }
    void retargetResources() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QDir root(tmp.path());
        QVERIFY(root.mkdir("dev_hdd0"));
        const QString disc = "disc/PS3_GAME/USRDIR/GAME/";
        QVERIFY(root.mkpath(disc + "BCUS98209"));
        auto file = tmp.filePath("demo.buzzmod");
        auto build = [&](bool convert, bool failConversion = false) {
            ArchiveWriter zip(file);
            zip.add("manifest.json", QByteArray(R"({"apiVersion":6,"id":"demo","version":"1.0.0","type":"assets",
                "name":"Test","resources":{"id":"example","schema":1,"target":"quizworld","required":["GLOBAL.PAK"]},
                "studio":{"entry":"studio/main.lua","retarget":)") + (convert ? "true}}" : "false}}"));
            zip.add("studio/main.lua", failConversion ? R"(return {sources={},build=function() error("unsupported") end})" : R"(
                return Studio.tools.register {
                    sources={{id="label",kind="text",label="Name"}},
                    build=function(f)
                        local id=Studio.game.title
                        if Studio.retarget then
                            assert(Studio.hasPrevious)
                            id=assert(Studio.read("previous","GLOBAL.PAK","region")).."/"..id
                        end
                        Studio.write("GLOBAL.PAK","region",id)
                    end
                })");
            zip.commit();
            studio::mods::install(tmp.path(),file);
        };
        build(false);
        const auto pack = tmp.filePath("us.buzzresources");
        studio::mods::tool(tmp.path(),"demo",{},pack);
        QVERIFY(root.rename(disc + "BCUS98209", disc + "BCES00645"));
        QVERIFY_EXCEPTION_THROWN(studio::mods::install(tmp.path(),pack), std::exception);
        build(true);
        studio::mods::install(tmp.path(),pack);
        buzz_mods::ResourceSet set;
        set.verify(QDir(tmp.filePath("mods/demo")).filesystemAbsolutePath(), "example 1 quizworld GLOBAL.PAK");
        QVERIFY(set.issue.empty());
        const auto generation = set.dir;
        build(true, true);
        QVERIFY_EXCEPTION_THROWN(studio::mods::install(tmp.path(),pack), std::exception);
        set.verify(QDir(tmp.filePath("mods/demo")).filesystemAbsolutePath(), "example 1 quizworld GLOBAL.PAK");
        QVERIFY(set.issue.empty() && set.dir == generation);
        Archive archive(QString::fromStdU16String((set.dir / "GLOBAL.PAK").u16string()));
        QCOMPARE(archive.read("region"), QByteArray("BCUS98209/BCES00645"));
    }
    void regionalResourceContracts() {
        const std::string spec = "cast 1 quizworld GLOBAL.PAK GLOBALSCRIPTS.PAK";
        QCOMPARE(std::size(buzz_mods::editions), size_t(6));
        std::set<std::string> headers;
        for (const auto &edition : buzz_mods::editions) {
            const std::string title = edition.title;
            QTemporaryDir tmp;
            QVERIFY(tmp.isValid());
            const auto root = QDir(tmp.path()).filesystemAbsolutePath();
            QVERIFY(buzz_mods::resolveContract(root, spec).empty());
            std::filesystem::create_directories(root / "disc/PS3_GAME/USRDIR/GAME" / title);
            const auto disc = buzz_mods::resolveContract(root, spec);
            QCOMPARE(disc, "cast 1 " + title + "-disc GLOBAL.PAK GLOBALSCRIPTS.PAK");
            QVERIFY(headers.insert(disc).second);
            const auto patch = root / buzz_mods::updatePath(title);
            std::filesystem::create_directories(patch);
            std::ofstream(patch / "GLOBALSCRIPTS.SDAT") << "pending";
            QVERIFY(buzz_mods::resolveContract(root, spec).empty());
            std::ofstream(patch / "GLOBALSCRIPTS.SDAT.dec") << "ready";
            const auto updated = buzz_mods::resolveContract(root, spec);
            QCOMPARE(updated, "cast 1 " + title + " GLOBAL.PAK GLOBALSCRIPTS.PAK " + title + "_GLOBALSCRIPTS.SDAT");
            QVERIFY(headers.insert(updated).second);
            QVERIFY(buzz_mods::compatibleSource(spec, updated));
            QVERIFY(buzz_mods::compatibleSource(spec, disc));
            QVERIFY(!buzz_mods::compatibleSource("cast 2 quizworld GLOBAL.PAK GLOBALSCRIPTS.PAK", updated));
            for (const auto &lang : edition.languages) {
                QVERIFY(buzz_mods::matchesTarget(spec, disc, lang + ".PAK"));
                QVERIFY(!buzz_mods::matchesTarget(spec, updated, lang + ".PAK"));
                QVERIFY(buzz_mods::matchesTarget(spec, updated, title + "_" + lang + ".EDAT"));
                QVERIFY(!buzz_mods::matchesTarget(spec, disc, title + "_" + lang + ".EDAT"));
                for (const auto &suffix : {".EDAT", "SCRIPTS.SDAT"})
                    QCOMPARE(buzz_mods::archiveKey("/dev_hdd0/game/" + title + "/USRDIR/Patched/" + lang + suffix),
                             title + "_" + lang + suffix);
                for (const auto &suffix : {".PAK", "SCRIPTS.PAK"})
                    QCOMPARE(buzz_mods::archiveKey("/GAME/" + lang + suffix), lang + suffix);
            }
            QVERIFY(!buzz_mods::updateArchive(title + "_XYZ.EDAT"));
        }
        QVERIFY(!buzz_mods::updateArchive("BCUS98209_POL.EDAT"));
        QVERIFY(!buzz_mods::updateArchive("BCES00647_USA.EDAT"));
        QVERIFY(!buzz_mods::archiveName("XYZ.PAK"));
    }
    void assetPackage() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto old = QDir::currentPath();
        auto restore = qScopeGuard([&] {
            QDir::setCurrent(old);
            buzz_mods::load();
        });
        QVERIFY(QDir::setCurrent(tmp.path()));
        QVERIFY(QDir().mkdir("dev_hdd0"));
        const auto src = tmp.filePath("sample.buzzmod");
        auto build = [&](QString id, QString path) {
            ArchiveWriter zip(src);
            QJsonObject manifest{{"apiVersion", 2}, {"name", "Roster"}, {"version", "1.0.0"},
                                 {"id", id}, {"type", "assets"}};
            zip.add("manifest.json", QJsonDocument(manifest).toJson());
            zip.add("assets/" + path, "custom");
            zip.commit();
            studio::mods::install(tmp.path(), src);
            buzz_mods::load();
        };
        build("actors", "GLOBAL.PAK");
        QCOMPARE(buzz_mods::overlays().size(), size_t(1));
        QVERIFY_EXCEPTION_THROWN(build("actors", "EBOOT.BIN"), std::exception);
        QCOMPARE(buzz_mods::archiveKey("/dev_bdvd/PS3_GAME/USRDIR/GAME/global.pak"), std::string("GLOBAL.PAK"));
        QVERIFY(buzz_mods::archiveKey("/GAME/../GLOBAL.PAK").empty());
        build("second", "GLOBAL.PAK");
        QVERIFY(buzz_mods::overlays().empty());
        studio::mods::enable(tmp.path(), "second", false);
        buzz_mods::load();
        QCOMPARE(buzz_mods::overlays().size(), size_t(1));
        build("actors", "BCES00647_GLOBALSCRIPTS.SDAT");
        const auto key = buzz_mods::archiveKey("/dev_hdd0/game/BCES00647/USRDIR/Patched/globalscripts.sdat");
        QVERIFY(buzz_mods::overlays().count(key));
        QVERIFY(buzz_mods::archiveKey("/GAME/BCES00647_GLOBALSCRIPTS.SDAT").empty());
        QVERIFY(buzz_mods::archiveKey("/dev_hdd0/game/OTHER/USRDIR/Patched/POL.EDAT").empty());
        QVERIFY_EXCEPTION_THROWN(build("actors", "BCES00647_EBOOT.BIN"), std::exception);
        build("actors", "BCES00647_POL.EDAT");
        QCOMPARE(buzz_mods::archiveKey("/dev_hdd0/game/BCES00647/USRDIR/Patched/POL.EDAT"),
                 std::string("BCES00647_POL.EDAT"));
        QVERIFY_EXCEPTION_THROWN(studio::mods::tool(tmp.path(), "actors"), std::exception);
        QVERIFY(studio::mods::inspect(src)["id"].toString() == "actors");
        build("actors", "CHRSND02.PAK");
        QVERIFY(!QFileInfo::exists("mods/actors/assets/GLOBAL.PAK"));
        QVERIFY(buzz_mods::overlays().count("CHRSND02.PAK"));
        studio::mods::uninstall(tmp.path(), "actors");
        QVERIFY(!QFileInfo::exists("mods/actors/assets"));
    }
    void gameplayPackage() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(QDir(tmp.path()).mkdir("dev_hdd0"));
        const auto src = tmp.filePath("sample.buzzmod");
        auto build = [&](QByteArray event) {
            ArchiveWriter zip(src);
            QJsonObject manifest{{"apiVersion", 2}, {"name", "Test"}, {"version", "1.0.0"},
                                 {"id", "example"}, {"type", "gameplay"}, {"entry", "scripts/init.lua"},
                                 {"event", QString::fromLatin1(event)}};
            zip.add("manifest.json", QJsonDocument(manifest).toJson());
            zip.add("scripts/init.lua", "return function(ctx) return 100 end");
            zip.commit();
            studio::mods::install(tmp.path(), src);
        };
        QVERIFY_EXCEPTION_THROWN(build("unknown"), std::exception);
        build("pie.scoring");
        QFile hook(tmp.filePath("mods/example/gameplay.lua"));
        QVERIFY(hook.open(QIODevice::ReadOnly));
        const auto code = hook.readAll();
        hook.close();
        QVERIFY(code.indexOf("api.begin('example', 'pie.scoring')") >= 0);
        QVERIFY(code.indexOf("api.begin(") < code.indexOf("local function entry("));
        QVERIFY(code.contains("api.register('example', 'pie.scoring'"));
        QVERIFY(code.contains("return function(ctx) return 100 end"));
        studio::mods::uninstall(tmp.path(), "example");
        QVERIFY(!hook.exists());
    }
    void modLifecycle() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto old = QDir::currentPath();
        const auto env = qgetenv("BUZZ_NO_MODS");
        auto restore = qScopeGuard([&] {
            QDir::setCurrent(old);
            if (env.isNull()) qunsetenv("BUZZ_NO_MODS");
            else qputenv("BUZZ_NO_MODS", env);
            buzz_mods::load();
        });
        qunsetenv("BUZZ_NO_MODS");
        QVERIFY(QDir::setCurrent(tmp.path()));
        QVERIFY(QDir().mkdir("dev_hdd0"));
        using namespace studio::mods;
        auto add = [&](QByteArray id, QByteArray deps, QByteArray extra = {}) {
            ArchiveWriter zip("test.buzzmod");
            zip.add("manifest.json", R"({"apiVersion":1,"name":"Test","version":"1.0.0","id":")" +
                id + R"(","requires":[)" + deps + "]" + extra + "}");
            zip.add("menu.lua", "return true");
            zip.commit();
            install(tmp.path(), "test.buzzmod");
        };
        QVERIFY_EXCEPTION_THROWN(add("../bad", ""), std::exception);
        QVERIFY_EXCEPTION_THROWN(add("child", "\"parent\""), std::exception);
        add("parent", "", R"(,"menu":[{"id":"tips","label":"Tips","default":true}])");
        add("child", "\"parent\"");
        QVERIFY_EXCEPTION_THROWN(add("parent", "\"child\""), std::exception);
        QVERIFY_EXCEPTION_THROWN(add("parent", "", R"(,"menu":[{"id":"bad/option"}])"), std::exception);
        buzz_mods::load();
        QVERIFY(buzz_mods::query("parent", "tips"));
        QVERIFY(buzz_mods::query("child", ""));
        QCOMPARE(buzz_mods::order.front(), std::string("parent"));
        enable(tmp.path(), "parent", false);
        buzz_mods::load();
        QVERIFY(!buzz_mods::query("child", ""));
        enable(tmp.path(), "parent", true);
        qputenv("BUZZ_NO_MODS", "1");
        buzz_mods::load();
        QVERIFY(buzz_mods::order.empty());
        qunsetenv("BUZZ_NO_MODS");
        uninstall(tmp.path(), "parent");
        buzz_mods::load();
        QVERIFY(!buzz_mods::query("child", ""));
        QVERIFY(!QFileInfo::exists("mods/parent/menu.lua"));
        QCOMPARE(studio::mods::list(tmp.path()).size(), 1);
    }

    void xtsMatchesReferenceVectors() {
        // IEEE 1619 vector 2 and a multi-block vector computed with OpenSSL.
        QCOMPARE(studio::ps4::xtsDecrypt(
                     QByteArray::fromHex("c454185e6a16936e39334038acef838bfb186fff7480adc4289382ecd6d394f0"),
                     QByteArray(16, '\x11'), QByteArray(16, '\x22'), 0x3333333333ull),
                 QByteArray(32, '\x44'));
        QByteArray key1, key2, plain;
        for (int i = 0; i < 16; ++i) {
            key1 += char(i);
            key2 += char(16 + i);
        }
        for (int i = 0; i < 128; ++i)
            plain += char(i);
        QCOMPARE(studio::ps4::xtsDecrypt(
                     QByteArray::fromHex("978ed82d1e4d10523642ba6fe755165cf5e55da991a81cdfed812846d9ac06c9004f52ced1f356bd"
                                         "0c7323ff0663379c872544e2fb3a56bfb39b033cddff57ef5f33a824b52686695f2d4da6eca972"
                                         "b058a44ee8555b9b358739b9f4662634b00eecd3b0076944d87cbbd773c9c95a517489459d0190"
                                         "0e2c9b0eedbbb4f66181"),
                     key1, key2, 0x0123456789abcdefull),
                 plain);
    }
    void combineModData() {
        QTemporaryDir tmp;
        QStringList folders;
        for (auto id : {"a", "b"}) {
            auto folder = tmp.filePath(id);
            folders << folder;
            QVERIFY(QDir().mkpath(folder + "/USRDIR/data"));
            QFile file(folder + "/USRDIR/data/" + id + ".bin");
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(id), 1);
        }
        auto out = tmp.filePath("mods.pkg");
        studio::ps3::writeModPackage(out, "BCES00647", folders);
        QVERIFY(QFileInfo(out).size() > 0x200);
        folders << folders.first();
        QVERIFY_EXCEPTION_THROWN(studio::ps3::writeModPackage(out, "BCES00647", folders), std::exception);
    }
    void studioPackageRoundTrip() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto old = qgetenv("BUZZ_STUDIO_PKG_KEY_FILE");
        auto restore = qScopeGuard([&]{
            if (old.isNull()) qunsetenv("BUZZ_STUDIO_PKG_KEY_FILE");
            else qputenv("BUZZ_STUDIO_PKG_KEY_FILE", old);
        });
        auto req = request(tmp.filePath("export"));
        req.savePkg = true;
        QFile key(tmp.filePath("sample.key"));
        qputenv("BUZZ_STUDIO_PKG_KEY_FILE", key.fileName().toUtf8());
        QVERIFY(!studio::buildPack(req).ok());
        QVERIFY(key.open(QIODevice::WriteOnly));
        QCOMPARE(key.write(QByteArray(16, 0x42)), 16);
        key.close();
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.pkgPath.endsWith(".pkg"));
        const auto imported = studio::loadDocument(result.pkgPath, "en");
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QCOMPARE(imported.document.questions.size(), studio::loadDocument(result.path, "en").document.questions.size());
        req.saveCopy = false;
        req.outputDirectory = tmp.filePath("pkg-only");
        const auto only = studio::buildPack(req);
        QVERIFY2(only.ok(), qPrintable(only.error));
        QVERIFY(only.path.isEmpty() && QFileInfo::exists(only.pkgPath));
        const auto lang = QFileInfo(only.pkgPath).fileName().left(3);
        req.automaticNumber = true;
        QVERIFY(!studio::buildPack(req).ok());
        req.number = studio::nextAvailablePackNumber(req.outputDirectory, {}, req.titleId, lang);
        const auto another = studio::buildPack(req);
        QVERIFY2(another.ok(), qPrintable(another.error));
        QVERIFY(another.pkgPath != only.pkgPath);
        QVERIFY(QFileInfo::exists(only.pkgPath));
    }
    void readsPfsDirectoriesAndCompressedFiles() {
        // Unsigned, unencrypted PFS (block size 0x1000): root -> uroot -> plain and PFSC files.
        const qint64 bs = 0x1000;
        const QByteArray plain = QByteArray("plain file contents ").repeated(300);
        QByteArray logical;
        for (int i = 0; i < 2 * 0x1000; ++i)
            logical += char((i * 7) % 251);
        QByteArray pfsc(0x30, '\0');
        qToLittleEndian<qint32>(0x43534650, pfsc.data());
        qToLittleEndian<qint32>(0x1000, pfsc.data() + 12);
        qToLittleEndian<qint64>(0x1000, pfsc.data() + 16);
        qToLittleEndian<qint64>(0x30, pfsc.data() + 24);
        qToLittleEndian<qint64>(logical.size(), pfsc.data() + 40);
        const auto first = qCompress(logical.left(0x1000), 9).mid(4); // zlib stream
        QVector<qint64> map{0x30 + 3 * 8};
        map << map[0] + first.size() << map[0] + first.size() + 0x1000; // second block stored
        for (const auto value : map)
            put(pfsc, quint64(value), 8);
        pfsc += first + logical.mid(0x1000);
        auto blocksFor = [&](qint64 size) { return int((size + bs - 1) / bs); };
        QByteArray image(bs * 4, '\0');
        qToLittleEndian<qint64>(1, image.data());
        qToLittleEndian<qint64>(20130315, image.data() + 8);
        qToLittleEndian<qint32>(qint32(bs), image.data() + 0x20);
        qToLittleEndian<qint64>(4, image.data() + 0x30);
        qToLittleEndian<qint64>(1, image.data() + 0x40);
        const qint64 plainAt = 4, pfscAt = plainAt + blocksFor(plain.size());
        auto inode = [&](int index, quint32 flags, qint64 size, qint64 sizeC, quint32 blocks, qint32 start) {
            char *p = image.data() + bs + index * 0xa8;
            qToLittleEndian<quint32>(flags, p + 4);
            qToLittleEndian<qint64>(size, p + 8);
            qToLittleEndian<qint64>(sizeC, p + 16);
            qToLittleEndian<quint32>(blocks, p + 0x60);
            qToLittleEndian<qint32>(start, p + 0x64);
            for (int k = 1; k < 12; ++k)
                qToLittleEndian<qint32>(-1, p + 0x64 + 4 * k);
        };
        inode(0, 0, bs, bs, 1, 2);
        inode(1, 0, bs, bs, 1, 3);
        inode(2, 0, plain.size(), plain.size(), quint32(blocksFor(plain.size())), qint32(plainAt));
        inode(3, 1, pfsc.size(), logical.size(), quint32(blocksFor(pfsc.size())), qint32(pfscAt));
        auto entry = [](qint32 child, qint32 type, const QByteArray &name) {
            QByteArray e(16, '\0');
            qToLittleEndian<qint32>(child, e.data());
            qToLittleEndian<qint32>(type, e.data() + 4);
            qToLittleEndian<qint32>(qint32(name.size()), e.data() + 8);
            e += name;
            while (e.size() % 8)
                e += '\0';
            qToLittleEndian<qint32>(qint32(e.size()), e.data() + 12);
            return e;
        };
        const auto rootDir = entry(1, 3, "uroot");
        image.replace(2 * bs, rootDir.size(), rootDir);
        const auto dir = entry(2, 2, "plain.txt") + entry(3, 2, "packed.bin");
        image.replace(3 * bs, dir.size(), dir);
        image += plain.leftJustified(blocksFor(plain.size()) * bs, '\0');
        image += pfsc.leftJustified(blocksFor(pfsc.size()) * bs, '\0');
        studio::ps4::Pfs pfs(std::make_shared<studio::ps4::BytesReader>(image));
        QCOMPARE(pfs.files().keys(), QStringList({"uroot/packed.bin", "uroot/plain.txt"}));
        auto file = pfs.open("uroot/plain.txt");
        QCOMPARE(file->read(0, file->size()), plain);
        auto packed = pfs.open("uroot/packed.bin");
        QCOMPARE(packed->size(), logical.size());
        QCOMPARE(packed->read(0, packed->size()), logical);
        QCOMPARE(packed->read(0x0ff0, 0x20), logical.mid(0x0ff0, 0x20)); // Across the two blocks.
        QCOMPARE(pfs.fileSize("uroot/packed.bin"), logical.size());
        // Not a PFS at all.
        bool refused = false;
        try {
            studio::ps4::Pfs empty(std::make_shared<studio::ps4::BytesReader>(QByteArray(0x2000, '\0')));
        } catch (const std::exception &) {
            refused = true;
        }
        QVERIFY(refused);
    }
    void importsKnowledgeIsPowerFromAnExtractedFolder() {
        QTemporaryDir temp;
        const QDir root(temp.path());
        QVERIFY(root.mkpath("Media/StreamingAssets/Localisation"));
        QVERIFY(root.mkpath("Media/StreamingAssets/QuestionImages"));
        QVERIFY(root.mkpath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/Polish"));
        QVERIFY(root.mkpath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/English(UK)"));
        QVERIFY(root.mkpath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/PatchVoice"));
        // 21-column trivia rows: id, text key, 4 answer keys, category path, ..., image, frame, tags, difficulty.
        auto row = [](const QString &id, const QString &key, const QString &image, const QString &difficulty) {
            QStringList r(21);
            r[0] = id;
            r[1] = key;
            for (int a = 0; a < 4; ++a)
                r[2 + a] = key + "_A" + QString::number(a + 1);
            r[6] = "Experience";
            r[7] = "ModernWorld";
            r[8] = "Society";
            r[9] = "Topic" + id;
            r[15] = image;
            r[18] = difficulty;
            return r.join('\t');
        };
        const auto trivia = QStringList{row("TRV00001", "TRV00001", "Pic1", "EASY"),
                                        row("TRV00002", "TRV00002", "", "EXPERT"),
                                        row("TRV00003", "TRV00003", "", "NORMAL")}
                                .join("\r\n");
        const auto local = row("LST00001pl", "LST00001", "", "NORMAL");
        QByteArray assets = QByteArray(64, '\x01');
        assets += textAsset("KIP_Trivia_QuestionText", trivia.toUtf8());
        assets += textAsset("KIP_Trivia_QuestionText_pl", local.toUtf8());
        assets += textAsset("KIP_Trivia_KillList_pl", "TRV00003");
        assets += textAsset("KIP_Finale_QuestionText", QByteArray());
        assets += textAsset("KIP_Sorting_QuestionText", "SRT1\tx\r\nSRT2\ty");
        assets += textAsset("KIP_Sorting_QuestionText_pl", "LSS1pl\tLSS1\tG1\tCat\tG2\tRose|~|Oak|~|Moss");
        assets += textAsset("KIP_Linking_QuestionText_pl", "LSL1pl\tLSL1\tA01|~|A02|~|A03|~|A04\tB01|~|B02|~|B03|~|B04");
        QVERIFY(write(root.filePath("Media/resources.assets"), assets));
        QStringList pl, en;
        for (const auto &key : {"TRV00001", "TRV00002", "TRV00003", "LST00001"}) {
            pl << QString("%1\tPytanie %1?").arg(key);
            en << QString("%1\tQuestion %1?").arg(key);
            for (int a = 1; a <= 4; ++a) {
                pl << QString("%1_A%2\tOdpowiedź %2").arg(key).arg(a);
                en << QString("%1_A%2\tAnswer %2").arg(key).arg(a);
            }
        }
        pl << "LSS1\tZwierzę czy roślina?" << "G1\tZwierzę" << "G2\tRoślina" << "Cat\tKot"
           << "Rose\tRóża" << "Oak\tDąb" << "Moss\tMech" << "LSL1\tPołącz państwo ze stolicą."
           << "A01\tPolska" << "A02\tFrancja" << "A03\tHiszpania" << "A04\tNiemcy"
           << "B01\tWarszawa" << "B02\tParyż" << "B03\tMadryt" << "B04\tBerlin";
        pl << "Experience\tDoświadczenie" << "ModernWorld\tŚwiat współczesny" << "Society\tSpołeczeństwo"
           << "TopicTRV00001\tWydarzenia";
        en << "ModernWorld\tThe Modern World";
        QVERIFY(write(root.filePath("Media/StreamingAssets/Localisation/pl_text.loc"), utf16Loc(pl)));
        QVERIFY(write(root.filePath("Media/StreamingAssets/Localisation/en_text.loc"), utf16Loc(en)));
        QVERIFY(write(root.filePath("Media/StreamingAssets/Localisation/en-GB_text.loc"),
                      utf16Loc({"menu	Play"})));
        auto placeholder = en;
        for (auto &line : placeholder)
            line = line.section('\t', 0, 0) + "\t<Translate: " + line.section('\t', 0, 0) + '>';
        QVERIFY(write(root.filePath("Media/StreamingAssets/Localisation/cs_text.loc"), utf16Loc(placeholder)));
        const auto hu = QStringList{"TRV00001\tMelyik a helyes válasz?", "TRV00001_A1\tEgy", "TRV00001_A2\tKettő",
                                    "TRV00001_A3\tHárom", "TRV00001_A4\tNégy"};
        QVERIFY(write(root.filePath("Media/StreamingAssets/Localisation/hu_text.loc"), utf16Loc(hu)));
        const QByteArray jpeg = QByteArray("\xff\xd8\xff\xe0 fake jpeg ").repeated(40);
        QVERIFY(write(root.filePath("Media/StreamingAssets/QuestionImages/QuestionImages.bytes"),
                      deflatedZip("Pic1.jpg", jpeg)));
        QVERIFY(write(root.filePath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/Polish/pl_TRV00001.wem"),
                      "RIFF voice"));
        QVERIFY(write(root.filePath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/English(UK)/en_TRV00001.wem"),
                      "RIFF English voice"));
        QVERIFY(write(root.filePath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/Polish/pl_LSS1.wem"),
                      "RIFF sorting voice"));
        QVERIFY(write(root.filePath("Media/StreamingAssets/Audio/GeneratedSoundBanks/PS4/PatchVoice/hu_TRV00001.wem"),
                      "RIFF Hungarian voice"));
        const auto assetsPath = root.filePath("Media/resources.assets");
        QVERIFY(studio::isKipSource(assetsPath));
        QCOMPARE(studio::kipLanguages(assetsPath).codes, QStringList({"en", "hu", "pl"}));
        const auto hungarian = studio::importKip(assetsPath, "hu");
        QVERIFY2(hungarian.ok(), qPrintable(hungarian.error));
        QCOMPARE(hungarian.document.questions.size(), 1);
        QCOMPARE(hungarian.document.questions.first().text, QString("Melyik a helyes válasz?"));
        QCOMPARE(bytes(hungarian.document.questions.first().speech), QByteArray("RIFF Hungarian voice"));
        const auto r = studio::importKip(assetsPath, "pl");
        QVERIFY2(r.ok(), qPrintable(r.error));
        // TRV00003 is on the Polish kill list; the local question is Polish only.
        QStringList texts;
        for (const auto &question : r.document.questions)
            texts << question.text;
        QVERIFY2(texts.size() == 5, qPrintable(texts.join(" | ") + " / " + r.warnings.join(" | ")));
        QCOMPARE(texts, QStringList({"Pytanie TRV00001?", "Pytanie TRV00002?", "Pytanie LST00001?",
                                    "Zwierzę czy roślina?\nZwierzę:", "Połącz państwo ze stolicą.\nPolska → …"}));
        const auto &q = r.document.questions[0];
        QCOMPARE(q.text, QString("Pytanie TRV00001?"));
        QCOMPARE(q.answers, QStringList({"Odpowiedź 1", "Odpowiedź 2", "Odpowiedź 3", "Odpowiedź 4"}));
        QCOMPARE(q.correct, 0);
        QCOMPARE(q.difficulty, 1);
        QCOMPARE(q.source, QString("Knowledge Is Power"));
        QCOMPARE(q.sourceCategoryPath(),
                 QStringList({"Doświadczenie", "Świat współczesny", "Społeczeństwo", "Wydarzenia"}));
        QCOMPARE(q.extra["source_category_path"].toArray(),
                 QJsonArray({"Experience", "ModernWorld", "Society", "TopicTRV00001"}));
        QCOMPARE(bytes(q.image), jpeg);
        QCOMPARE(bytes(q.speech), QByteArray("RIFF voice"));
        auto englishVariant = q;
        englishVariant.switchLanguage("en");
        QCOMPARE(bytes(englishVariant.speech), QByteArray("RIFF English voice"));
        QCOMPARE(r.document.questions[1].difficulty, 3);
        QVERIFY(r.document.questions[1].speech.isEmpty());
        QCOMPARE(r.document.questions[2].text, QString("Pytanie LST00001?"));
        QCOMPARE(r.document.questions[3].answers, QStringList({"Kot", "Róża", "Dąb", "Mech"}));
        QCOMPARE(bytes(r.document.questions[3].speech), QByteArray("RIFF sorting voice"));
        QCOMPARE(r.document.questions[4].answers, QStringList({"Warszawa", "Paryż", "Madryt", "Berlin"}));
        QVERIFY(r.document.questions[4].speech.isEmpty());
        QVERIFY(r.warnings.contains(studio::adaptedAnswersWarning(2)));
        QVERIFY(r.warnings.contains(studio::unsupportedAnswersWarning(2)));
        auto mapped = r.document;
        QStringList mappingWarnings;
        QCOMPARE(studio::retainGameCategories(mapped, 0, "pl", mappingWarnings), 5);
        QCOMPARE(mapped.categories.size(), 4);
        QCOMPARE(mapped.questions[0].categoryId, mapped.questions[1].categoryId);
        QCOMPARE(mapped.questions[0].sourceCategoryPath(), q.sourceCategoryPath());
        QCOMPARE(mapped.categoryLabel(mapped.questions[0].subjectId), QString("Doświadczenie"));
        QCOMPARE(mapped.categoryLabel(mapped.questions[0].categoryId), QString("Świat współczesny / Społeczeństwo"));
        mapped.switchLanguage("en");
        QCOMPARE(mapped.categoryLabel(mapped.questions[0].categoryId), QString("The Modern World / Society"));
        QVERIFY(mappingWarnings.isEmpty());
        auto oldImport = r.document;
        for (auto &question : oldImport.questions)
            question.extra.remove("source_category_labels");
        studio::retainGameCategories(oldImport, 0, "pl", mappingWarnings);
        QCOMPARE(oldImport.categoryLabel(oldImport.questions[0].subjectId), QString("Experience"));
        const auto previousId = oldImport.questions[0].categoryId;
        for (auto &category : oldImport.categories)
            if (category.id == previousId)
                category.names["pl"] = "Moja podkategoria";
        for (int i = 0; i < oldImport.questions.size(); ++i)
            oldImport.questions[i].extra["source_category_labels"] = r.document.questions[i].extra["source_category_labels"];
        studio::retainGameCategories(oldImport, oldImport.questions.size(), "pl", mappingWarnings);
        QCOMPARE(oldImport.categoryLabel(oldImport.questions[0].subjectId), QString("Doświadczenie"));
        QCOMPARE(oldImport.categoryLabel(previousId), QString("Moja podkategoria"));
        // English keeps the killed question and has no local Polish one.
        const auto english = studio::importKip(assetsPath, "en");
        QVERIFY2(english.ok(), qPrintable(english.error));
        QCOMPARE(english.document.questions.size(), 3);
        QCOMPARE(english.document.questions[2].text, QString("Question TRV00003?"));
        // A PS3 package is refused with a hint.
        QVERIFY(write(temp.filePath("dlc.pkg"), QByteArray("\x7fPKG", 4) + QByteArray(0x1000, '\0')));
        QVERIFY(!studio::importKip(temp.filePath("dlc.pkg")).ok());
    }
    void decodesHuffmanTablesStoredOutOfWeightOrder() {
        // Quiz TV DLC tables (e.g. Comedy, PACK0022) list symbols unsorted; the
        // game sorts them by weight (stably) before building the tree.
        const QStringList strings{"Ala ma kota", "Kot ma Alę", "Zażółć gęślą jaźń"};
        const auto encoded = encodeHuffman(strings);
        QVector<QByteArray> entries;
        for (int p = 10; p + 6 <= encoded.header.size() - 2; p += 6)
            entries << encoded.header.mid(p, 6);
        const auto weight = [](const QByteArray &e) { return qFromBigEndian<quint32>(e.constData() + 2); };
        // Move the lightest symbols (in their order) behind all others: a stable
        // sort restores the encoder's order, building the tree in file order does not.
        const auto lightest = weight(entries.first());
        std::stable_partition(entries.begin(), entries.end(), [&](const QByteArray &e) { return weight(e) != lightest; });
        auto header = encoded.header.left(10);
        for (const auto &e : entries)
            header += e;
        header += encoded.header.right(2);
        QVERIFY(header != encoded.header);
        QCOMPARE(studio::decodeHuffman(header, encoded.stream), strings);
    }
    void importsClassicPs2KeysAndBothFrames() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        Entries round;
        const auto add = [&](const QString &name, const QStringList &text, int type) {
            const auto encoded = encodeHuffman(text);
            auto record = ps2Record(0x7fff, 22, 1);
            record[7] = char(type);
            record[16] = 2;
            round << qMakePair(name + ".rnd", record) << qMakePair(name + ".hdr", encoded.header)
                  << qMakePair(name + ".hst", encoded.stream);
        };
        add("qcompare", {"Które jest wyższe?"}, 4);
        add("qfactfiction", {"Czy dwa jest większe od trzech?", "Dwa jest mniejsze."}, 6);
        add("qorderaat", {"Od najmniejszej", "1", "2", "3", "4"}, 3);
        writeArchive(temp.filePath("round.pkg"), round);
        QByteArray rri;
        put(rri, 4, 4);
        for (int id = 0; id < 4; ++id) {
            put(rri, id, 2);
            put(rri, 100 + id, 2);
            put(rri, 0, 4);
        }
        const auto pak = temp.filePath("POLROUND.PAK");
        writeArchive(pak, {{"BG2/SK_POL/Rounds/POL/TEST_ROUND.pkg", bytes(temp.filePath("round.pkg"))},
                           {"BG2/SK_POL/Rounds/rri.dat", rri}});
        const auto result = studio::importLegacy(pak);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QMap<QString, studio::Question> found;
        for (const auto &q : result.document.questions)
            found[q.classicRound()] = q;
        QCOMPARE(found["TopRank"].answers, QStringList({"1", "2", "3", "4"}));
        QCOMPARE(found["FactOrFiction"].correct, 1);
        QCOMPARE(found["FactOrFiction"].extra["explanation"].toString(), QString("Dwa jest mniejsze."));
        const auto media = found["HigherLower"].sourceMedia();
        QCOMPARE(media.size(), 1);
        QCOMPARE(media.first().toObject()["frame"].toInt(), 102);
        QCOMPARE(media.first().toObject()["other_frame"].toInt(), 103);
    }
    void legacyCategoriesFollowContentLanguage() {
        QTemporaryDir temp;
        const auto text = encodeHuffman({"Was ist das?", "A", "B", "C", "D"});
        writeArchive(temp.filePath("round.pkg"), {{"qe_Test.rnd", ps2Record(0x7fff, 20, 1)},
                                                  {"qe_Test.hdr", text.header}, {"qe_Test.hst", text.stream}});
        const auto path = temp.filePath("DEUROUND.PAK");
        writeArchive(path, {{"BG2/SK_DEU/Rounds/DEU/TEST_ROUND.pkg", bytes(temp.filePath("round.pkg"))}});
        studio::initializeTranslations();
        QTranslator ui;
        QVERIFY(ui.load(":/i18n/studio_en.qm"));
        QVERIFY(QCoreApplication::installTranslator(&ui));
        auto loaded = studio::importLegacy(path);
        QCoreApplication::removeTranslator(&ui);
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        auto &doc = loaded.document;
        QCOMPARE(doc.questions.size(), 1);
        auto &q = doc.questions.first();
        QCOMPARE(q.category, QString("Kurioses"));
        QCOMPARE(q.sourceCategoryPath(), QStringList{"Kurioses"});
        QCOMPARE(studio::gameCategoryName("Historia", "de-DE"), QString("Geschichte"));
        QCOMPARE(studio::gameCategoryName("Historia", "pl"), QString("Historia"));
        QCOMPARE(studio::gameCategoryName("Historia", "en-US"), QString("History"));
        QStringList warnings;
        studio::retainGameCategories(doc, 0, doc.language, warnings);
        QCOMPARE(doc.categories.size(), 2);
        // Simulate an older project with a manual subcategory name.
        q.extra["source_category_path"] = QJsonArray{"Ciekawostki"};
        for (auto &c : doc.categories) {
            QCOMPARE(c.name("de"), QString("Kurioses"));
            c.sourceName = "Ciekawostki";
            c.names["de"] = c.parent ? "Eigener Name" : "Ciekawostki";
        }
        const auto reopened = studio::parseJson(studio::serialize(doc));
        QVERIFY2(reopened.ok(), qPrintable(reopened.error));
        QCOMPARE(reopened.document.categoryLabel(q.subjectId), QString("Kurioses"));
        QCOMPARE(reopened.document.categoryLabel(q.categoryId), QString("Eigener Name"));
    }
    void importsPs2AndPspDiscsAndFiles() {
        QTemporaryDir temp;
        // PS2 Mega Quiz style round package (.rnd + Huffman text) inside POLROUND.PAK.
        const auto sport = encodeHuffman({"Ile graczy ma drużyna?", "11", "10", "9", "12", "Kto to jest?", "Adam",
                                          "Robert", "Kamil", "Piotr"});
        const auto compare = encodeHuffman({"Co jest większe?", "Słoń", "Mysz", "", ""});
        const auto pictureText = encodeHuffman({"Kto napisał powieść?", "A", "B", "C", "D",
                                                "Kto jest na zdjęciu?", "A", "B", "C", "D"});
        auto noMedia = ps2Record(0x7fff, 22, 1);
        patch(noMedia, 10, 0x0008, 2);
        Entries round{{"qe_Sport.rnd", ps2Record(0x7fff, 22, 1) + ps2Record(5, 22, 6)},
                      {"qe_Sport.hdr", sport.header},
                      {"qe_Sport.hst", sport.stream},
                      {"qm_Sport.rnd", ps2Record(0x7fff, 22, 1)},
                      // Read first: the picture question without its media id must
                      // give way to the copy that keeps the picture reference.
                      {"qa_Sport.rnd", ps2Record(0x7fff, 22, 6)},
                      {"qa_Sport.hdr", sport.header},
                      {"qa_Sport.hst", sport.stream},
                      {"qm_Sport.hdr", sport.header},
                      {"qm_Sport.hst", sport.stream},
                      {"qm_SportText.rnd", noMedia},
                      {"qm_SportText.hdr", pictureText.header},
                      {"qm_SportText.hst", pictureText.stream},
                      {"qppe_Sport_pic.rnd", noMedia + ps2Record(0x7fff, 22, 6)},
                      {"qppe_Sport_pic.hdr", pictureText.header},
                      {"qppe_Sport_pic.hst", pictureText.stream},
                      {"qcompare.rnd", ps2Record(0x7fff, 29, 1)},
                      {"qcompare.hdr", compare.header},
                      {"qcompare.hst", compare.stream}};
        writeArchive(temp.filePath("round.pkg"), round);
        QByteArray rri;
        put(rri, 10, 4);
        for (int id = 0; id < 10; ++id)
            for (int v = 0; v < 4; ++v)
                put(rri, v == 1 ? (id == 5 ? 9 : 0) : 0, 2);
        const QByteArray adt = "Id\tResource \tQuestion\tRight Answer\tWrong Answer\tWrong Answer\tWrong Answer\r\n"
                               "7\tnon-asset \tKto wyreżyserował film?\tA1\tB1\tC1\tD1\r\n";
        const QByteArray order = "Id\tResource\tQuestion\tFirst\tSecond\tThird\tFourth\n"
                                 "8\tnon-asset\tUstaw w kolejności\tA\tB\tC\tD\n";
        const QByteArray unknownOrder = "Id\tResource\tQuestion\tItem\tItem\tItem\tItem\n"
                                        "9\tnon-asset\tUłóż po kolei\tA\tB\tC\tD\n";
        // QAK v1000 marks image answers in its answer rows, even when the ADT presents numbers.
        QByteArray answerQak(152, '\0');
        patch(answerQak, 0, 0xfffe, 2);
        patch(answerQak, 4, 1000, 4);
        patch(answerQak, 8, 5, 4);
        patch(answerQak, 12, 16, 4);
        patch(answerQak, 24, 56, 4);
        patch(answerQak, 28, 2, 2);
        patch(answerQak, 30, 1, 2);
        patch(answerQak, 48, 128, 4);
        patch(answerQak, 52, 6, 2);
        patch(answerQak, 54, 4, 2);
        patch(answerQak, 56, 10, 4);
        patch(answerQak, 91, 2, 1);
        patch(answerQak, 92, 11, 4);
        patch(answerQak, 114, 2, 2);
        patch(answerQak, 127, 4, 1);
        patch(answerQak, 130, 6, 1);
        patch(answerQak, 134, 2, 1);
        patch(answerQak, 138, 5, 1);
        patch(answerQak, 142, 1, 1);
        patch(answerQak, 146, 1, 1);
        patch(answerQak, 150, 1, 1);
        const QByteArray numeric = "Id\tResource\tQuestion\tRight Answer\tWrong Answer\tWrong Answer\tWrong Answer\n"
                                   "10\t2\tKtóry obrazek pasuje?\t494\t479\n"
                                   "11\tnon-asset\tIle jest planet?\t8\t9\t10\t11\n";
        writeArchive(temp.filePath("POLROUND.PAK"),
                     {{"BG2/SK_POL/Rounds/POL/TEST_ROUND.pkg", bytes(temp.filePath("round.pkg"))},
                      {"BG2/SK_POL/Rounds/rri.dat", rri},
                      {"BHW/SK_POL/Rounds/POL/quickfire_hard.adt", adt},
                      {"BHW/SK_POL/Rounds/POL/toprank_easy.adt", order},
                      {"BHW/SK_POL/Rounds/POL/toprank_medium.adt", unknownOrder},
                      {"BHW/SK_POL/Rounds/POL/qcompare_media.adt", numeric},
                      {"BHW/SK_POL/Rounds/POL/qcompare_media.qak", answerQak}});
        const auto checkPs2 = [](const studio::LoadResult &r) {
            QVERIFY2(r.ok(), qPrintable(r.error));
            QCOMPARE(r.document.language, QString("pl"));
            QCOMPARE(r.document.questions.size(), 8);
            QCOMPARE(r.duplicates, 3);
            // The ordered question now retains its native Top Rank answers.
            QVERIFY2(r.warnings.contains(studio::adaptedAnswersWarning(2)), qPrintable(r.warnings.join(", ")));
            QVERIFY(r.warnings.contains(studio::unsupportedAnswersWarning(1)));
            QMap<QString, studio::Question> byText;
            for (const auto &q : r.document.questions)
                byText[q.text] = q;
            const auto text = byText["Ile graczy ma drużyna?"];
            QCOMPARE(text.answers, QStringList({"11", "10", "9", "12"}));
            QCOMPARE(text.correct, 0);
            QCOMPARE(text.difficulty, 1);
            QCOMPARE(text.subjectId, 174);
            QCOMPARE(text.categoryId, 247);
            QVERIFY(!text.extra.contains("source_media"));
            QVERIFY(text.problems().isEmpty());
            const auto media = byText["Kto to jest?"].extra["source_media"].toArray()[0].toObject();
            QCOMPARE(media["asset"].toInt(), 5);
            QCOMPARE(media["frame"].toInt(), 9); // Not the Polish retail table: no correction.
            QVERIFY(!media.contains("frame_corrected"));
            QVERIFY(!byText.contains("Który obrazek pasuje?"));
            QCOMPARE(byText["Ile jest planet?"].answers, QStringList({"8", "9", "10", "11"}));
            QVERIFY(r.warnings.join('\n').contains("Odpowiedzi obrazkowe: 1."));
            const auto plain = byText["Kto napisał powieść?"];
            QVERIFY(plain.id.contains(":qppe_Sport_pic:"));
            QVERIFY(plain.sourceMedia().isEmpty());
            QVERIFY(plain.problems().isEmpty());
            const auto missing = byText["Kto jest na zdjęciu?"];
            QVERIFY(missing.hasUnresolvedVisualMedia());
            QCOMPARE(missing.sourceMedia().first().toObject().value("type").toString(), QString("ps2-picture"));
            const auto film = byText["Kto wyreżyserował film?"];
            QCOMPARE(film.difficulty, 3);
            QCOMPARE(film.subjectId, 199);
            const auto comparison = byText["Co jest większe?"];
            QCOMPARE(comparison.answers.size(), 4);
            QCOMPARE(comparison.answers[comparison.correct], QString("Słoń"));
            QVERIFY(comparison.problems().isEmpty());
            const auto ordered = byText["Ustaw w kolejności"];
            QCOMPARE(ordered.classicRound(), QString("TopRank"));
            QCOMPARE(ordered.answers.value(ordered.correct), QString("A"));
        };
        checkPs2(studio::importLegacy(temp.filePath("POLROUND.PAK")));
        QCOMPARE(studio::legacyLanguages(temp.filePath("POLROUND.PAK")).codes, QStringList{"pl"});
        // The same archive on PS2 discs: plain ISO and compressed CSO.
        const QByteArray discConfig = "BOOT2 = cdrom0:\\SCES_546.90;1\n";
        const auto iso = isoImage({{"SYSTEM.CNF", discConfig},
                                   {"POL/POLROUND.PAK", bytes(temp.filePath("POLROUND.PAK"))}});
        QVERIFY(write(temp.filePath("ps2.iso"), iso));
        QVERIFY(write(temp.filePath("ps2.cso"), csoImage(iso)));
        for (const auto &image : {temp.filePath("ps2.iso"), temp.filePath("ps2.cso")}) {
            const auto r = studio::importLegacy(image, "pl");
            checkPs2(r);
            QCOMPARE(r.document.questions[0].source, QString("Buzz! Mega Quiz"));
        }
        const auto extracted = temp.filePath("ps2-folder");
        QVERIFY(QDir().mkpath(extracted + "/PoL"));
        QVERIFY(write(extracted + "/system.cnf", discConfig));
        QVERIFY(write(extracted + "/PoL/polround.pak", bytes(temp.filePath("POLROUND.PAK"))));
        QVERIFY(studio::isLegacySource(extracted));
        QCOMPARE(studio::legacyLanguages(extracted).codes, QStringList{"pl"});
        const auto folderImport = studio::importLegacy(extracted, "pl");
        checkPs2(folderImport);
        QCOMPARE(folderImport.document.questions[0].source, QString("Buzz! Mega Quiz"));

        // PSP Master Quiz: MERGED.QDB (24-byte records) + MERGED.TXT lines.
        QVERIFY(QDir().mkpath(temp.filePath("psp/POLISH")));
        QVERIFY(write(temp.filePath("psp/POLISH/MERGED.TXT"),
                      QString("Który klub wygrał?\r\nLegia\r\nLech\r\nWisła\r\nGórnik\r\nJaki to film?\r\nRejs\r\n"
                              "Miś\r\nPotop\r\nKler")
                          .toUtf8()));
        QByteArray qdb("\0BDQ", 4);
        put(qdb, 0, 4);
        put(qdb, 4, 4);
        put(qdb, 0, 4);
        const auto pspRecord = [&](quint32 id, int category, int first, int flags, int level, int mode = 0) {
            put(qdb, id, 4);
            put(qdb, 0, 2);
            put(qdb, category, 2);
            for (int k = 0; k < 5; ++k)
                put(qdb, first + k, 2);
            put(qdb, 0, 2);
            put(qdb, flags, 2);
            qdb += char(level);
            qdb += char(mode);
        };
        pspRecord(100, 340, 0, 0, 0x21);
        pspRecord(101, 345, 0, 0, 0x11); // Missing ordering mode: skipped.
        pspRecord(102, 335, 5, 0x3000, 0x31);
        pspRecord(103, 345, 0, 0, 0x11, 3);
        QVERIFY(write(temp.filePath("psp/POLISH/MERGED.QDB"), qdb));
        QVERIFY(QDir().mkpath(temp.filePath("QUIZASSETS")));
        QByteArray texture("TEX\0", 4);
        put(texture, 2, 4);
        put(texture, 1, 4);
        put(texture, 0x4005, 4);
        QByteArray pixels(1026, '\0');
        pixels.replace(4, 4, QByteArray::fromHex("4080ffff"));
        pixels[1024] = 1;
        texture += qCompress(pixels).mid(4);
        QVERIFY(write(temp.filePath("QUIZASSETS/00000000.TEX"), texture));
        const auto psp = studio::importLegacy(temp.filePath("psp/POLISH/MERGED.QDB"));
        QVERIFY2(psp.ok(), qPrintable(psp.error));
        QCOMPARE(psp.document.questions.size(), 3);
        QCOMPARE(psp.document.questions[0].difficulty, 2);
        QCOMPARE(psp.document.questions[0].subjectId, 174);
        QCOMPARE(psp.document.questions[0].answers[0], QString("Legia"));
        QCOMPARE(psp.document.questions[1].subjectId, 199);
        QCOMPARE(psp.document.questions[1].extra["source_media"].toArray()[0].toObject()["type"].toString(),
                 QString("psp-picture"));
        const QImage pspPicture(psp.document.questions[1].image);
        QCOMPARE(pspPicture.size(), QSize(2, 1));
        QCOMPARE(pspPicture.pixel(0, 0), qRgba(64, 128, 255, 255));
        QCOMPARE(pspPicture.pixel(1, 0), qRgba(0, 0, 0, 0));
        QCOMPARE(psp.document.questions[2].text, QString("Który klub wygrał?"));
        QCOMPARE(psp.document.questions[2].classicRound(), QString("TopRank"));

        // PSP Quiz World: per-language 1 MB bundle in a numbered .FLZ file.
        QByteArray bundle(0x100000, 'U');
        QByteArray table("\0BDQ", 4);
        put(table, 0, 4);
        put(table, 2, 4);
        put(table, 0, 4);
        for (const auto category : {0xc372a3bcu, 0x539151f3u}) {
            put(table, 1001, 4);
            put(table, 0xffffffffu, 4);
            put(table, 0, 4);
            put(table, category, 4);
            for (int k = 0; k < 5; ++k)
                put(table, k, 2);
            put(table, 0, 2);
            put(table, 0, 2);
            table += char(0x11);
            table += char(0);
        }
        bundle.replace(0x18000, table.size(), table);
        const auto lines = QString("Który żółw płynął najszybciej?\r\nŻółw błotny\r\nŻółw grecki\r\nŻółw "
                                   "stepowy\r\nŻółw olbrzymi")
                               .toUtf8();
        bundle.replace(0x60000, lines.size(), lines);
        const auto pspIso = isoImage({{"PSP_GAME/USRDIR/00000004.FLZ", bundle}});
        QVERIFY(write(temp.filePath("quizworld.cso"), csoImage(pspIso)));
        const auto world = studio::importLegacy(temp.filePath("quizworld.cso"), "pl");
        QVERIFY2(world.ok(), qPrintable(world.error));
        QCOMPARE(world.document.questions.size(), 1);
        QCOMPARE(world.document.questions[0].text, QString("Który żółw płynął najszybciej?"));
        QCOMPARE(world.document.questions[0].difficulty, 2);
        QCOMPARE(world.document.questions[0].subjectId, 174);

        // Not a quiz source.
        QVERIFY(!studio::importLegacy(temp.filePath("missing.iso")).ok());
    }
    // ---- PS3 writers (mirror the documented formats; the reader was checked on retail DLC).
    static QByteArray be32(quint32 v) {
        QByteArray b(4, '\0');
        qToBigEndian<quint32>(v, b.data());
        return b;
    }
    static QByteArray be64(quint64 v) {
        QByteArray b(8, '\0');
        qToBigEndian<quint64>(v, b.data());
        return b;
    }
    static QByteArray paramSfo(const QString &text, const QByteArray &field = "TITLE") {
        const auto key = (field + '\0').leftJustified(12, '\0');
        const auto value = text.toUtf8() + '\0';
        const quint32 keys = 20 + 16, data = keys + quint32(key.size());
        QByteArray sfo("\0PSF", 4);
        for (quint32 v : {0x101u, keys, data, 1u})
            sfo += QByteArray(reinterpret_cast<const char *>(&v), 4); // little-endian hosts
        QByteArray entry(16, '\0');
        qToLittleEndian<quint16>(0x0204, entry.data() + 2);
        qToLittleEndian<quint32>(quint32(value.size()), entry.data() + 4);
        qToLittleEndian<quint32>(quint32(value.size()), entry.data() + 8);
        return sfo + entry + key + value;
    }
    // NPD EDAT, version 2. flags 0x0c: CMAC block hash + wrapped block keys (Quiz TV
    // DLC); 0x3c: HMAC-SHA1 with per-block metadata (Quiz World EDATs).
    static QByteArray npd(const QByteArray &plain, const QByteArray &key, quint32 license, const QByteArray &contentId,
                          quint32 flags, quint32 blockSize = 0x400) {
        using studio::ps4::aesCbc;
        using studio::ps4::aesEcb;
        QByteArray header("NPD\0", 4);
        header += be32(2) + be32(license) + be32(0) + contentId.leftJustified(0x30, '\0');
        header += QByteArray::fromHex("00112233445566778899aabbccddeeff");  // digest = CBC IV
        header += QByteArray(16, '\x5a');                                      // title hash
        header += QByteArray::fromHex("0f1e2d3c4b5a69788796a5b4c3d2e1f0"); // dev hash
        header += QByteArray(16, '\0');
        header += be32(flags) + be32(blockSize) + be64(quint64(plain.size()));
        header = header.leftJustified(0x100, '\0');
        const auto digest = header.mid(0x40, 16), devHash = header.mid(0x60, 16);
        const auto erk = QByteArray::fromHex("be959ca8308defa2e5e180c63712a9ae");
        const int blocks = int((plain.size() + blockSize - 1) / blockSize);
        const bool leads = flags & 0x20;
        QByteArray table, body;
        for (int i = 0; i < blocks; ++i) {
            auto chunk = plain.mid(qint64(i) * blockSize, blockSize);
            while (chunk.size() % 16)
                chunk += '\0';
            auto seed = devHash.left(12) + be32(quint32(i));
            const auto blockKey = aesEcb(seed, key, true);
            const auto hashSeed = (flags & 0x10) ? aesEcb(blockKey, key, true) : blockKey;
            auto cipherKey = blockKey, hashKey = hashSeed;
            if (flags & 0x8) {
                cipherKey = aesEcb(blockKey, erk, false);
                hashKey = aesEcb(hashSeed, erk, false);
            }
            const auto encrypted = aesCbc(chunk, cipherKey, digest, true);
            const auto mac = (flags & 0x10) ? QMessageAuthenticationCode::hash(
                                                  encrypted, leads ? hashKey + QByteArray(4, '\0') : hashKey,
                                                  QCryptographicHash::Sha1)
                                            : studio::ps3::aesCmac(hashKey, encrypted);
            if (leads)
                body += mac.left(16) + QByteArray(16, '\0') + encrypted.leftJustified(i + 1 < blocks ? blockSize : 0, '\0');
            else {
                table += mac.left(16);
                body += encrypted.leftJustified(i + 1 < blocks ? blockSize : 0, '\0');
            }
        }
        return header + table + body;
    }
    // Retail PS3 package: AES-CTR over the item table, names and data.
    static QByteArray ps3Package(const QByteArray &contentId, const QList<QPair<QByteArray, QByteArray>> &files) {
        QByteArray table, names, data;
        const qint64 tableSize = qint64(files.size()) * 32;
        QList<QByteArray> padded;
        for (const auto &file : files)
            names += file.first.leftJustified(int((file.first.size() + 15) / 16 * 16), '\0');
        qint64 nameAt = tableSize, dataAt = tableSize + names.size();
        for (const auto &file : files) {
            const bool directory = file.second.isNull();
            table += be32(quint32(nameAt)) + be32(quint32(file.first.size())) + be64(quint64(dataAt)) +
                     be64(quint64(directory ? 0 : file.second.size())) + be32(directory ? 4 : 3) + be32(0);
            nameAt += (file.first.size() + 15) / 16 * 16;
            const auto content = file.second.leftJustified(int((file.second.size() + 15) / 16 * 16), '\0');
            data += content;
            dataAt += content.size();
        }
        auto plain = table + names + data;
        const auto iv = QByteArray::fromHex("a0a1a2a3a4a5a6a7a8a9aaabacadaeaf");
        QByteArray stream;
        for (qint64 i = 0; i < plain.size() / 16; ++i) {
            auto counter = iv;
            qToBigEndian<quint64>(qFromBigEndian<quint64>(iv.constData() + 8) + quint64(i), counter.data() + 8);
            stream += counter;
        }
        stream = studio::ps4::aesEcb(stream, QByteArray::fromHex("2e7b71d7c9c9a14ea3221f188828b8f8"), true);
        for (qint64 i = 0; i < plain.size(); ++i)
            plain[i] = char(plain[i] ^ stream[i]);
        QByteArray header("\x7fPKG", 4);
        header += QByteArray::fromHex("80000001") + be32(0xc0) + be32(0) + be32(0) + be32(quint32(files.size())) +
                  be64(quint64(0xc0 + plain.size())) + be64(0xc0) + be64(quint64(plain.size()));
        header += contentId.leftJustified(0x30, '\0');
        header = header.leftJustified(0x70, '\0') + iv;
        return header.leftJustified(0xc0, '\0') + plain;
    }
    void projectKeepsItsMediaAndTravelsAsOneArchive() {
        QTemporaryDir temp;
        QVERIFY(QDir().mkpath(temp.filePath("outside/cache")));
        QImage picture(32, 18, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(temp.filePath("outside/Paryż wieża.png")));
        QVERIFY(write(temp.filePath("outside/voice.wav"), QByteArray("RIFF-pl")));
        QVERIFY(write(temp.filePath("outside/cache/6000098975.rsf"), QByteArray("RSF-en")));
        QVERIFY(write(temp.filePath("outside/clip.mp4"), QByteArray("video")));
        studio::Document doc;
        auto first = studio::newQuestion();
        first.text = "Co to za miasto?";
        first.answers = QStringList{"Paryż", "Rzym", "Oslo", "Lima"};
        first.image = temp.filePath("outside/Paryż wieża.png");
        first.speech = temp.filePath("outside/voice.wav");
        first.video = temp.filePath("outside/clip.mp4");
        // Another language with its own speech (e.g. imported into the app cache).
        first.translations["en"] = QJsonObject{{"question", "Which city?"},
                                               {"answers", QJsonArray{"Paris", "Rome", "Oslo", "Lima"}},
                                               {"correct_index", 0},
                                               {"image", first.image},
                                               {"speech", temp.filePath("outside/cache/6000098975.rsf")}};
        auto second = first; // Same picture: stored once.
        second.id = "second";
        second.video.clear();
        second.translations = {};
        second.answerImages = QStringList{first.image, first.image, first.image, first.image};
        second.image.clear();
        auto enAnswers = first.translations["en"].toObject();
        enAnswers["answer_images"] = QJsonArray::fromStringList(second.answerImages);
        enAnswers.remove("image");
        enAnswers.remove("speech");
        second.translations["en"] = enAnswers;
        auto lost = studio::newQuestion();
        lost.image = temp.filePath("outside/gone.png");
        doc.questions = {first, second, lost};

        const auto project = temp.filePath("Moja paczka");
        const auto report = studio::collectMedia(doc, project);
        QVERIFY2(report.ok(), qPrintable(report.error));
        QCOMPARE(report.copied, 4);
        QCOMPARE(report.missing, 1);
        const auto &q = doc.questions[0];
        QVERIFY(q.image.startsWith(QDir(project).filePath("media/images/")));
        QVERIFY(q.speech.startsWith(QDir(project).filePath("media/audio/pl/")));
        QVERIFY(q.video.startsWith(QDir(project).filePath("media/video/")));
        QCOMPARE(doc.questions[1].answerImages.first(), q.image);
        QVERIFY(QFileInfo(q.image).fileName().startsWith("Pary_wie_a-"));
        const auto enSpeech = q.translations["en"].toObject()["speech"].toString();
        QVERIFY(enSpeech.startsWith(QDir(project).filePath("media/audio/en/")));
        // Saving again copies nothing; the JSON only holds relative links.
        QCOMPARE(studio::collectMedia(doc, project).copied, 0);
        const auto json = QDir(project).filePath("Moja paczka.buzz.json");
        QString error;
        QVERIFY2(studio::saveDocument(doc, json, &error), qPrintable(error));
        QVERIFY(!bytes(json).contains(temp.path().toUtf8()));
        QVERIFY(bytes(json).contains("\"media/video/clip-"));

        // Without the original files the project still opens complete.
        QVERIFY(QDir(temp.filePath("outside")).removeRecursively());
        const auto reopened = studio::loadDocument(json);
        QVERIFY2(reopened.ok(), qPrintable(reopened.error));
        QCOMPARE(bytes(reopened.document.questions[0].speech), QByteArray("RIFF-pl"));
        QCOMPARE(bytes(reopened.document.questions[0].video), QByteArray("video"));
        auto en = reopened.document.questions[0];
        en.switchLanguage("en");
        QCOMPARE(bytes(en.speech), QByteArray("RSF-en"));

        // One file for another computer.
        const auto archive = temp.filePath("transfer/Paczka.buzzproject");
        QVERIFY(QDir().mkpath(temp.filePath("transfer")));
        const auto exported = studio::exportProjectArchive(reopened.document, archive);
        QVERIFY2(exported.ok(), qPrintable(exported.error));
        QCOMPARE(exported.copied, 4);
        QCOMPARE(exported.missing, 1);
        QVERIFY(QDir(project).removeRecursively());
        QVERIFY(studio::isProjectArchive(archive));
        const auto opened = studio::loadDocument(archive);
        QVERIFY2(opened.ok(), qPrintable(opened.error));
        QCOMPARE(opened.projectPath, temp.filePath("transfer/Paczka/Paczka.buzz.json"));
        QCOMPARE(opened.document.questions.size(), 3);
        QCOMPARE(bytes(opened.document.questions[0].video), QByteArray("video"));
        auto portable = opened.document.questions[1];
        for (const auto *lang : {"pl", "en"}) {
            portable.switchLanguage(lang);
            QCOMPARE(portable.answerImages.size(), 4);
            for (const auto &path : portable.answerImages)
                QCOMPARE(QImage(path).size(), QSize(32, 18));
        }
        // Opening it again never overwrites the first copy.
        QCOMPARE(studio::loadDocument(archive).projectPath, temp.filePath("transfer/Paczka (2)/Paczka.buzz.json"));
    }
    void rapLicenseMatchesReference() {
        QCOMPARE(studio::ps3::rapToKey(QByteArray::fromHex("000102030405060708090a0b0c0d0e0f")).toHex(),
                 QByteArray("56b28b74268d9326cf733a522ea280b4"));
        QCOMPARE(studio::ps3::rapToKey(QByteArray(16, '\x11')).toHex(), QByteArray("228f4d28b1bd7823fa1d93abda3b4837"));
        // RFC 4493 example 2 (one block).
        QCOMPARE(studio::ps3::aesCmac(QByteArray::fromHex("2b7e151628aed2a6abf7158809cf4f3c"),
                                      QByteArray::fromHex("6bc1bee22e409f96e93d7e117393172a"))
                     .toHex(),
                 QByteArray("070a16b46b4d4144f79bdd9dd04a287c"));
    }
    void importsPs3DlcPackagesLicensesAndDiscImages() {
        QSettings().remove("ps3Licenses");
        QTemporaryDir temp;
        const auto plainPack = bytes(fixture("build-reference.pak"));
        const auto expected = studio::importBuzz(fixture("build-reference.pak"), "en", false);
        QVERIFY2(expected.ok(), qPrintable(expected.error));
        const QByteArray cid = "EP9000-BCES00647_00-BQWTESTPACK0103";
        const auto rap = QByteArray(16, '\x11');
        const auto key = studio::ps3::rapToKey(rap);
        const auto sameQuestions = [&](const studio::LoadResult &r) {
            QVERIFY2(r.ok(), qPrintable(r.error));
            QCOMPARE(r.document.questions.size(), expected.document.questions.size());
            QCOMPARE(r.document.questions[0].text, expected.document.questions[0].text);
            QCOMPARE(r.document.questions[0].answers, expected.document.questions[0].answers);
        };

        // Installed paid DLC: dev_hdd0/game/<title>/USRDIR/PACKnnnn/<LANG>PACKnnnn.EDAT,
        // license in dev_hdd0/home/00000001/exdata.
        for (const quint32 flags : {0x0cu, 0x3cu}) {
            QTemporaryDir hdd;
            const auto pack = hdd.filePath("game/BCES00647/USRDIR/PACK0103/ENGPACK0103.EDAT");
            QVERIFY(QDir().mkpath(QFileInfo(pack).absolutePath()));
            QVERIFY(write(pack, npd(plainPack, key, 2, cid, flags)));
            QVERIFY(studio::ps3::isPs3Source(pack));
            const auto missing = studio::loadDocument(pack, "en");
            QVERIFY(!missing.ok());
            QCOMPARE(missing.license, QString::fromLatin1(cid));
            QCOMPARE(studio::inspectLanguages(pack).license, QString::fromLatin1(cid));
            QVERIFY(QDir().mkpath(hdd.filePath("home/00000001/exdata")));
            QVERIFY(write(hdd.filePath("home/00000001/exdata/" + cid + ".rap"), rap));
            sameQuestions(studio::loadDocument(pack, "en"));
            // A whole installed DLC folder through its PARAM.SFO.
            QVERIFY(write(hdd.filePath("game/BCES00647/PARAM.SFO"), paramSfo("Test Pack")));
            const auto folder = studio::loadDocument(hdd.filePath("game/BCES00647/PARAM.SFO"), "en");
            sameQuestions(folder);
            QCOMPARE(folder.document.title, QString("Test Pack"));
        }

        // A wrong license is detected by the block hash, never decrypted to noise.
        const auto wrong = temp.filePath("wrong/ENGPACK0103.EDAT");
        QVERIFY(QDir().mkpath(QFileInfo(wrong).absolutePath()));
        QVERIFY(write(wrong, npd(plainPack, key, 2, cid, 0x0c)));
        QVERIFY(write(temp.filePath("wrong/" + cid + ".rap"), QByteArray(16, '\x22')));
        const auto mismatch = studio::loadDocument(wrong, "en");
        QVERIFY(!mismatch.ok());
        QCOMPARE(mismatch.license, QString::fromLatin1(cid));
        // Choosing the correct license works even while the bad RAP is still next to the EDAT.
        QVERIFY(write(temp.filePath("chosen.rap"), rap));
        QString error;
        QVERIFY(studio::ps3::rememberLicense(cid, temp.filePath("chosen.rap"), &error));
        const auto retried = studio::inspectLanguages(wrong);
        QVERIFY2(retried.ok(), qPrintable(retried.error));
        sameQuestions(studio::loadDocument(wrong, "en"));

        // A bad remembered RAP must not hide a good RAP next to a PSN package.
        const auto pkg = temp.filePath("dlc/random-name.pkg");
        QVERIFY(QDir().mkpath(QFileInfo(pkg).absolutePath()));
        QVERIFY(write(pkg, ps3Package(cid, {{"PARAM.SFO", paramSfo("Buzz! DLC")},
                                            {"USRDIR", QByteArray()},
                                            {"USRDIR/PACK0103", QByteArray()},
                                            {"USRDIR/PACK0103/ENGPACK0103.EDAT", npd(plainPack, key, 2, cid, 0x0c)}})));
        QVERIFY(studio::ps3::isPs3Source(pkg));
        QVERIFY(write(temp.filePath("dlc/" + cid + ".rap"), rap));
        QVERIFY(studio::ps3::rememberLicense(cid, temp.filePath("wrong/" + cid + ".rap"), &error));
        const auto languages = studio::inspectLanguages(pkg);
        QVERIFY2(languages.ok(), qPrintable(languages.error));
        QCOMPARE(languages.codes, QStringList{"en"});
        const auto fromPkg = studio::loadDocument(pkg, "en");
        sameQuestions(fromPkg);
        QCOMPARE(fromPkg.document.title, QString("Buzz! DLC"));
        QVERIFY(fromPkg.document.questions[0].extra["source_archive"].toString().endsWith(
            ":USRDIR/PACK0103/ENGPACK0103.EDAT"));

        // A game update package holds no question packs.
        const auto update = temp.filePath("update.pkg");
        QVERIFY(write(update, ps3Package("EP9000-BCES00647_00-UPDATE", {{"PARAM.SFO", paramSfo("Update")},
                                                                        {"USRDIR/EBOOT.BIN", QByteArray(64, 'x')}})));
        const auto noPacks = studio::loadDocument(update);
        QVERIFY(!noPacks.ok());
        QVERIFY(noPacks.license.isEmpty());

        // Decrypted PS3 disc image: every pack of the chosen language.
        const auto iso = temp.filePath("ps3.iso");
        QVERIFY(write(iso, isoImage({{"PS3_GAME/PARAM.SFO", paramSfo("Buzz! Disc")},
                                     {"PS3_GAME/USRDIR/PACK0103/ENGPACK0103.PAK", plainPack},
                                     {"PS3_GAME/USRDIR/PACK0104/FRAPACK0104.PAK", plainPack}})));
        QVERIFY(studio::ps3::isPs3Source(iso));
        const auto detected = studio::inspectLanguages(iso);
        QVERIFY2(detected.ok(), qPrintable(detected.error));
        QCOMPARE(detected.codes, QStringList{"en"});
        const auto disc = studio::loadDocument(iso, "en");
        sameQuestions(disc);
        QCOMPARE(disc.document.title, QString("Buzz! Disc"));
        QCOMPARE(disc.duplicates, disc.document.questions.size());
        QCOMPARE(disc.document.questions[0].localized()["source_rounds"].toArray().size(), 2);
        // An image whose files are still encrypted says so.
        auto scrambled = plainPack;
        for (auto &c : scrambled)
            c = char(c ^ 0x5a);
        QVERIFY(write(iso, isoImage({{"PS3_GAME/PARAM.SFO", paramSfo("Buzz! Disc")},
                                     {"PS3_GAME/USRDIR/PACK0103/ENGPACK0103.PAK", scrambled}})));
        QVERIFY(!studio::loadDocument(iso, "en").ok());
    }
    void importsSharedMediaFromTheDefaultLanguageOfTheSamePs3Pack() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QStringList answers{"Un", "Deux", "Trois", "Quatre"};
        const auto french = writeRound("music", "FRA", 111, 1, 1,
            {{1, 42, "Klip wspólny?", {}, answers, 2, 235, 237, 0, FirstMovieAsset},
             {2, 43, "Klip lokalny?", {}, answers, 2, 235, 237, 0, FirstMovieAsset + 1},
             {3, 0, "Klip z innej paczki?", {}, answers, 2, 235, 237, 0, FirstMovieAsset + 2},
             {4, 0, "Który utwór?", {}, answers, 2, 235, 237, 0, 0, FirstMusicAsset},
             {5, 0, "Które zdjęcie?", {}, answers, 2, 235, 237, 2}});
        auto english = writeRound("music", "INE", 111, 1, 1,
            {{5, 0, "Which picture?", {}, {"A", "B", "C", "D"}, 2, 235, 237, 1}});
        patch(english.little, u32(english.little, u32(english.little, 12)) + 4, 2, 4);

        const auto header = QByteArray::fromHex("06000200bb800006000001800000030000000180000003000102000000000000");
        const auto music = (header + QByteArray(384, 'a')).leftJustified(65536, '\0') +
                           (header + QByteArray(384, 'b')).leftJustified(65536, '\0');
        const auto ffmpeg = studio::defaultFfmpeg();
        QByteArray sheet = "sheet";
        if (!ffmpeg.isEmpty()) {
            QImage image(128, 128, QImage::Format_RGB32);
            image.fill(Qt::red);
            const auto path = temp.filePath("red.png");
            QVERIFY(image.save(path));
            sheet = pictureSheet(bytes(fixture("build-sheet-template.sdi")), {path}, ffmpeg, nullptr);
        }
        const auto frPack = temp.filePath("FRAPACK0111.PAK");
        const auto enPack = temp.filePath("INEPACK0111.PAK");
        const auto otherPack = temp.filePath("INEPACK0112.PAK");
        writeArchive(frPack, {{"FRA/ROUNDS/music.qak", french.little}, {"FRA/ROUNDS/music.hdr", french.header},
                              {"FRA/ROUNDS/music.hst", french.stream}, {movieEntry("FRA", FirstMovieAsset + 1), "local"},
                              {"FRA/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/6000000043.rsf",
                               bytes(fixture("atrac-reference.rsf"))}});
        writeArchive(enPack, {{"INE/ROUNDS/music.qak", english.little}, {"INE/ROUNDS/music.hdr", english.header},
                              {"INE/ROUNDS/music.hst", english.stream}, {movieEntry("INE", FirstMovieAsset), "shared"},
                              {movieEntry("INE", FirstMovieAsset + 1), "unused"},
                              {"INE/QUESTIONASSETS/VIDEO/pics001.sdi", sheet}, {musicEntry("INE", FirstMusicAsset), music},
                              {"INE/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/6000000042.rsf",
                               bytes(fixture("atrac-reference.rsf"))}});
        writeArchive(otherPack, {{movieEntry("INE", FirstMovieAsset + 2), "different pack"}});
        const auto iso = temp.filePath("disc.iso");
        QVERIFY(write(iso, isoImage({{"PS3_GAME/USRDIR/PACK0111/FRAPACK0111.PAK", bytes(frPack)},
                                     {"PS3_GAME/USRDIR/PACK0111/INEPACK0111.PAK", bytes(enPack)},
                                     {"PS3_GAME/USRDIR/PACK0112/INEPACK0112.PAK", bytes(otherPack)}})));
        auto imported = studio::ps3::importPs3(iso, "fr", false);
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QCOMPARE(imported.sourcePacks, 1);
        auto &questions = imported.document.questions;
        QCOMPARE(questions.size(), 5);
        QCOMPARE(questions[0].text, QString("Klip wspólny?"));
        QCOMPARE(questions[0].answers, answers);
        QVERIFY(questions[0].localized()["source_archive"].toString().endsWith("FRAPACK0111.PAK"));
        const auto shared = questions[0].sourceMedia().first().toObject();
        QVERIFY(shared["archive"].toString().endsWith("INEPACK0111.PAK"));
        QCOMPARE(shared["entry"].toString(), movieEntry("INE", FirstMovieAsset));
        QCOMPARE(studio::ps3::readQuestionMedia(iso, shared["archive"].toString(), shared["entry"].toString()),
                 QByteArray("shared"));
        QCOMPARE(questions[1].sourceMedia().first().toObject()["entry"].toString(), movieEntry("FRA", FirstMovieAsset + 1));
        QVERIFY(studio::sourceQuestionClipKey(questions[2]).isEmpty());
        QCOMPARE(questions[4].sourceMedia().first().toObject()["slot"].toInt(), 1);
        QVERIFY(questions[4].sourceMedia().first().toObject()["archive"].toString().endsWith("INEPACK0111.PAK"));

        QStringList warnings;
        studio::recoverBuzzMusic(questions, warnings);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCOMPARE(bytes(questions[3].music), music);
        if (!ffmpeg.isEmpty()) {
            QCOMPARE(studio::recoverBuzzPictures(questions, ffmpeg, warnings, nullptr), 1);
            const auto image = QImage(questions[4].image);
            QVERIFY(!image.isNull());
            const auto pixel = image.pixelColor(image.width() / 2, image.height() / 2);
            QVERIFY(pixel.red() > 200 && pixel.green() < 50 && pixel.blue() < 50);
        }
        const auto eager = studio::ps3::importPs3(iso, "fr");
        QVERIFY2(eager.ok(), qPrintable(eager.error));
        QCOMPARE(bytes(eager.document.questions[3].music), music);
        QVERIFY(eager.document.questions[0].speech.isEmpty());

        const auto narration = studio::ps3::importPs3(iso, "fr", false, true);
        QVERIFY2(narration.ok(), qPrintable(narration.error));
        QCOMPARE(narration.document.questions.size(), 1);
        QCOMPARE(narration.document.questions.first().text, QString("Klip lokalny?"));
        QCOMPARE(bytes(narration.document.questions.first().speech), bytes(fixture("atrac-reference.rsf")));
    }
    void initTestCase() {
        QCoreApplication::setOrganizationName("BuzzStudioTests");
        QCoreApplication::setApplicationName("BuilderTests");
        QStandardPaths::setTestModeEnabled(true);
    }
    void restoresQuizTvCategoriesFromRoundSetupAndSharedNamedText() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto named = [](const QString &key, const QString &label) {
            const auto hash = qint32(crc32(key.toUtf8()) ^ 0xffffffffu ^ 0xfabcdef7u);
            const auto code = encodeHuffman({label});
            const QString base = "POL/NAMEDTEXT/default";
            return Entries{{base + ".hdr", code.header}, {base + ".hst", code.stream},
                           {base + ".ndx", namedIndex({QString::number(hash) + " 1"})}};
        };
        auto questions = named("PackTitleTest", "Music quiz");
        questions << qMakePair(QString("POL/SCRIPTS/questioncategories.clu"),
                               script({Call{{"AddQuestionCategoryItem"}, {115, "UNCATEGORISED", "QC_UNCATEGORISED", 67}}}));
        questions << qMakePair(QString("POL/SCRIPTS/GENERATED/addpackinfo.clu"),
                               script({Call{{"AddPackInfo"}, {1000, 2, 1, "PackTitleTest", "PACK0002", "Music"}}}));
        questions << qMakePair(QString("POL/SCRIPTS/GENERATED/roundsetup.clu"),
                               script({Call{{"AddRound"}, {1, "Quiz", 0, "First", "SUBJECT_RECENTMUSIC", "PACK0002", "recent_first"}},
                                       Call{{"AddRound"}, {2, "Quiz", 0, "Final", "SUBJECT_RECENTMUSIC", "PACK0002", "recent_final"}}}));
        for (const QString &name : {QString("recent_first"), QString("recent_final")}) {
            const auto base = "POL/ROUNDS/" + name;
            auto round = writeRound(name, "POL", 2, 1, 1, {{21, 0, "Question?", {}, {"A", "B", "C", "D"}, 2, 115, 115}});
            patch(round.little, 4, name == "recent_first" ? 1001 : 1002, 2);
            questions << qMakePair(base + ".hdr", round.header) << qMakePair(base + ".hst", round.stream);
            if (name == "recent_first") {
                questions << qMakePair(base + ".kaq", swapRound(round.little));
                patch(round.little, 4, 1000, 2);
            }
            questions << qMakePair(base + ".qak", round.little);
            if (name == "recent_first")
                questions << qMakePair(QString("POL/ROUNDS/unsupported.qak"), round.little);
        }
        const auto questionsPath = temp.filePath("POLPACK0002.PAK");
        const auto gamePath = temp.filePath("POL.PAK");
        writeArchive(questionsPath, questions);
        writeArchive(gamePath, named("SUBJECT_RECENTMUSIC", "Recent music"));
        const auto iso = temp.filePath("quiz-tv.iso");
        const auto questionPack = QStringLiteral("PS3_GAME/USRDIR/PACK0002/POLPACK0002.PAK");
        QVERIFY(QFileInfo(questionsPath).size() > 2048);
        QVERIFY(write(iso, isoImage({{"PS3_GAME/PARAM.SFO", paramSfo("Quiz TV")},
                                     {questionPack, bytes(questionsPath)},
                                     {"PS3_GAME/USRDIR/GAME/POL.PAK", bytes(gamePath)}}, questionPack)));
        auto imported = studio::ps3::importPs3(iso, "pl", false);
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QCOMPARE(imported.document.questions.size(), 1);
        auto &question = imported.document.questions.first();
        QCOMPARE(question.sourceCategoryPath(), (QStringList{"Music quiz", "Recent music"}));
        QCOMPARE(question.localized()["source_rounds"].toArray().size(), 2);
        QVERIFY(imported.warnings.join('\n').contains("unsupported.qak (QAK 1000"));
        QCOMPARE(studio::retainGameCategories(imported.document, 0, "pl", imported.warnings), 1);
        QCOMPARE(imported.document.categoryLabel(question.subjectId), QString("Music quiz"));
        QCOMPARE(imported.document.categoryLabel(question.categoryId), QString("Recent music"));
        const auto unsupported = temp.filePath("unsupported.pak");
        writeArchive(unsupported, {{"POL/ROUNDS/unsupported.qak", questions.last().second.left(4)}});
        const auto failure = studio::importBuzz(unsupported, "pl", false);
        QVERIFY(!failure.ok());
        QVERIFY(failure.error.contains("unsupported.pak / POL/ROUNDS/unsupported.qak"));
    }
    void previewsLegacyRsfNarrationAndConvertsItForQuizWorld() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto music = encodeStreamedMusicPcm(QByteArray(4096, '\0'), nullptr);
        const auto legacy = QByteArray::fromHex("06000101bb800001000000c0000000c0000000c0000000c00000000000000000")
                            + music.mid(32, 192);
        const auto path = temp.filePath("brain-narration.rsf");
        QVERIFY(write(path, legacy));
        const auto wave = previewAudioWave(path);
        QCOMPARE(u16(wave, 22), 1u);
        QCOMPARE(u16(wave, 32), 192u);
        QVERIFY(wave.endsWith(legacy.mid(32)));
        const auto ffmpeg = studio::defaultFfmpeg();
        if (!ffmpeg.isEmpty()) {
            const auto encoded = encodeSpeech(path, ffmpeg, 0, nullptr);
            validateRsfSpeech(encoded);
            QCOMPARE(u32(encoded, 16, true), 152u);
        }
        QVERIFY(write(path, legacy.chopped(1)));
        QVERIFY_EXCEPTION_THROWN(previewAudioWave(path), std::runtime_error);
    }
    void matchesReferencePackEveryEntryAndByte() {
        QTemporaryDir temp;
        const auto r = studio::buildPack(request(temp.path()));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.questions, 2);
        QCOMPARE(r.categories, 4);
        QCOMPARE(r.rounds, 2);
        QVERIFY(r.path.endsWith("PACK0103/ENGPACK0103.edat"));
        Archive actual(r.path), expected(fixture("build-reference.pak"));
        QCOMPARE(actual.entries.keys(), expected.entries.keys());
        for (const auto &name : actual.entries.keys())
            QCOMPARE(actual.read(name), expected.read(name));
        QCOMPARE(bytes(r.path), bytes(fixture("build-reference.pak")));
    }
    void writesEditedRoundPlansAndRegistersTheirTypes() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        auto plans = studio::defaultRoundPlans();
        plans["1p"][0].questionCount = 2;
        plans["1p"][1] = {"StopTheClockChallenge", 4};
        plans["1p"].append({"TriggerFinger", 7});
        plans["4p"].swapItemsAt(0, 1);
        plans["4p"].removeAt(2);
        plans["4p"].last().questionCount = 5;
        plans["8p"][0] = {"PieFight", 6};
        plans["8p"].insert(2, {"BetIt"});
        req.document.setRoundPlans(plans);
        QCOMPARE(req.document.roundPlans(), plans);
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Archive archive(result.path);
        const auto setup = readLua(archive.read("ENG/SCRIPTS/GENERATED/roundsetup.clu"));
        studio::RoundPlans generated;
        QMap<QString, QSet<QString>> registered;
        const auto constant = [&](qsizetype at) { return setup.constants.at(setup.code.at(at) >> 14); };
        const auto mode = [](const QVariant &game) { return game.toString().right(2); };
        for (qsizetype i = 0; i < setup.code.size(); ++i) {
            if ((setup.code[i] & 63) != 5) // GETGLOBAL begins a generated call.
                continue;
            const auto function = constant(i).toString();
            if (function == "AddGamePlanRounds") {
                generated[mode(constant(i + 1))].append({constant(i + 2).toString(), constant(i + 3).toInt()});
            } else if (function == "AddRoundNew") {
                registered[mode(constant(i + 2))].insert(constant(i + 4).toString());
            }
        }
        auto expected = plans;
        expected["8p"].last().questionCount = 8; // Keep the pack's default finale count.
        QCOMPARE(generated, expected);
        for (auto it = plans.cbegin(); it != plans.cend(); ++it) {
            QSet<QString> types;
            for (const auto &round : it.value())
                types.insert(round.type);
            QCOMPARE(registered.value(it.key()), types);
        }
        QVERIFY_EXCEPTION_THROWN(studio::serialize(req.document, {}, true), std::runtime_error);
    }
    void mixedPlanUsesOnlyItsOwnPackAndRetainsSixMultiplayerSlots() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.filePath("ordinary"));
        const auto ordinary = req.document.questions.first();
        req.document.questions = {ordinary};
        const auto stock = studio::buildPack(req);
        QVERIFY2(stock.ok(), qPrintable(stock.error));
        Archive stockPack(stock.path);
        const QString gen = "ENG/SCRIPTS/GENERATED/";
        QVERIFY(!stockPack.entries.contains(gen + "buzzroundtypes.clu"));
        QVERIFY(readLua(stockPack.read(gen + "addpackinfo.clu")).constants
                    .contains(QVariant(QString("p103PackGame4p"))));

        auto multi = ordinary;
        multi.id = "multiple";
        multi.setCorrectAnswers(5);
        req.document.questions << multi;
        req.number = 151;
        req.outputDirectory = temp.filePath("mixed");
        const auto mixed = studio::buildPack(req);
        QVERIFY2(mixed.ok(), qPrintable(mixed.error));
        Archive mixedPack(mixed.path);
        const auto types = mixedPack.read(gen + "buzzroundtypes.clu");
        const auto setup = readLua(mixedPack.read(gen + "roundsetup.clu"));
        const auto arg = [&](qsizetype pos) { return setup.constants.at(setup.code.at(pos) >> 14).toString(); };
        QMap<QString, QSet<QString>> tickets, wideTickets;
        for (qsizetype i = 0; i < setup.code.size(); ++i) {
            if ((setup.code[i] & 63) == 5 && arg(i) == "AddRoundNew" && arg(i + 2)=="p151QtvWideGame8p")
                wideTickets[arg(i + 5)].insert(arg(i + 4));
            if ((setup.code[i] & 63) == 5 && arg(i) == "AddRoundNew" && arg(i + 2).endsWith("4p"))
                tickets[arg(i + 5)].insert(arg(i + 4)); // subject -> round type
        }
        QVERIFY(!tickets.isEmpty());
        QCOMPARE(tickets.keys(), wideTickets.keys());
        for (auto it=tickets.cbegin(); it!=tickets.cend(); ++it) {
            const auto group = wideTickets.value(it.key());
            QVERIFY(group.contains("PointBuilder") && group.contains("FinalCountdown"));
            QVERIFY(!group.contains("PassTheBomb"));
            QCOMPARE(group.contains("AllThatApply"),it.value().contains("AllThatApply"));
        }
        for (const auto &subject : tickets)
            for (const char *type : {"PointBuilder", "FinalCountdown", "Eliminator", "BoilingPoint", "PieFight",
                                     "FastestFingerFirst", "PassTheBomb", "PointStealerMix", "TriggerFinger"})
                QVERIFY2(subject.contains(type), type);
        QVERIFY(types.contains("CreateGamePlanDesign('GAMEPLAN_BUZZ_QTV_151')"));
        QVERIFY(!types.contains("GAMEPLAN_PACK_4P"));
        const auto first = types.indexOf("AddGamePlanDesignRound('PointBuilder'");
        QVERIFY(first >= 0);
        const auto wide = types.indexOf("CreateGamePlanDesign('GAMEPLAN_BUZZ_QTV_151_8P')");
        QVERIFY(wide > first);
        QVERIFY(!types.mid(wide).contains("PassTheBomb"));
        QCOMPARE(types.mid(first, wide-first), QByteArray(
            "AddGamePlanDesignRound('PointBuilder', 0)\nAddGamePlanDesignPhase(1, 0)\n"
            "AddGamePlanDesignRound('AllThatApply', 0)\nAddGamePlanDesignRound('TriggerFinger', 0)\n"
            "AddGamePlanDesignPhase(2, 0)\nAddGamePlanDesignRound('FinalCountdown', 3)\nSaveGamePlanDesign()\n"));
        QVERIFY(readLua(mixedPack.read(gen + "addpackinfo.clu")).constants
                    .contains(QVariant(QString("p151QtvWideGame4p"))));
    }
    void localPolishGlobetrotterAudio() {
        const auto disc = qEnvironmentVariable("BUZZ_TEST_POLISH_MEGA_ISO");
        if (disc.isEmpty()) QSKIP("Requires the user's Polish Mega Quiz ISO");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir().mkpath(temp.filePath("dev_hdd0")));
        const QString id = "buzz.globetrotter.audio";
        const auto path = temp.filePath("mods/" + id + "/travel.bin");
        studio::mods::installGlobeAudio(temp.path(), disc);
        {
            QFile bank(path);
            QVERIFY(bank.open(QIODevice::ReadOnly));
            QCOMPARE(bank.read(4), QByteArray("BGT1"));
            QSet<QByteArray> keys;
            while (!bank.atEnd()) {
                auto name = bank.read(32);
                QCOMPARE(name.size(), 32);
                keys.insert(name.constData());
                QDataStream input(&bank);
                input.setByteOrder(QDataStream::LittleEndian);
                quint32 length = 0;
                input >> length;
                QVERIFY(length > 44 && length <= bank.bytesAvailable());
                QCOMPARE(bank.read(4), QByteArray("RIFF"));
                QVERIFY(bank.seek(bank.pos() + length - 4));
            }
            QCOMPARE(keys.size(), 95);
            QVERIFY(keys.contains("PL") && keys.contains("JP") && keys.contains("pl/358600/001"));
        }
        studio::mods::enable(temp.path(), id, false);
        QVERIFY(!studio::mods::list(temp.path()).first().toObject()["enabled"].toBool());
        studio::mods::uninstall(temp.path(), id);
        QVERIFY(!QFileInfo::exists(path));
    }
    void localPolishMegaQuizRoundTrip() {
        const auto disc = qEnvironmentVariable("BUZZ_TEST_POLISH_MEGA_ISO");
        const auto model = qEnvironmentVariable("BUZZ_TEST_POLISH_QW_TEMPLATE");
        if (disc.isEmpty() || model.isEmpty())
            QSKIP("Requires the user's Polish Mega Quiz ISO and Quiz World template");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        req.templatePath = model;
        req.document = {};
        req.document.title = "Mega Quiz";
        req.document.language = "pl";
        const auto imported = studio::importLegacy(disc, "pl");
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        int ordinary = 0;
        QMap<QString, int> counts;
        for (auto q : imported.document.questions) {
            if (!q.problems().isEmpty())
                continue;
            if (q.classicRound().isEmpty()) {
                if (!q.sourceMedia().isEmpty() || ordinary >= 48)
                    continue;
                ++ordinary;
            }
            q.subjectId = 175;
            q.categoryId = 216;
            req.document.questions << q;
            ++counts[q.classicRound()];
        }
        QVERIFY(counts["TopRank"] > 400);
        QVERIFY(counts["Globetrotter"] > 500);
        QVERIFY(counts["FactOrFiction"] > 40);
        QVERIFY(counts["HigherLower"] > 700);
        int comparisonVoices = 0;
        for (const auto &q : req.document.questions)
            if (q.classicRound() == "HigherLower" && q.localized().contains("source_speech"))
                ++comparisonVoices;
        QVERIFY(comparisonVoices > 700);
        req.includeClassicMedia = true;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.pictures > 427);
        Archive pack(deployMedia(result.path));
        for (QString code : {"TR", "FOF", "WSO"}) {
            validateSdi(pack.read("POL/VIDEO/BCL-MX_" + code + ".sdi"));
            QVERIFY(pack.entries.contains("Global/AUDIO/MUSIC/STREAMED/BCL-BL_" + code + ".rsf"));
        }
        validateSdi(pack.read("POL/CLASSIC/TR/1/intro.sdi"));
        validateSdi(pack.read("POL/CLASSIC/WSO/1/intro.sdi"));
        validateRsfSpeech(pack.read("POL/CLASSIC/TR/1/902351700_001.rsf"));
        validateRsfSpeech(pack.read("POL/CLASSIC/FOF/1/7900074682.rsf"));
        validateRsfSpeech(pack.read("POL/CLASSIC/WSO/1/902351600_001.rsf"));
        const auto sheet = pack.read("POL/QUESTIONASSETS/VIDEO/pics001.sdi");
        validateSdi(sheet);
        QVERIFY(qFromBigEndian<quint32>(sheet.constData() + 40) > 2048);
        const auto decoded = studio::importBuzz(result.path, "pl", true);
        QVERIFY2(decoded.ok(), qPrintable(decoded.error));
        for (const auto &q : decoded.document.questions) {
            if (q.classicRound() == "HigherLower")
                QVERIFY(!q.image.isEmpty() && !QImage(q.image).isNull());
            --counts[q.classicRound()];
        }
        for (const auto count : counts)
            QCOMPARE(count, 0);
    }
    void localPolishMasterQuizPresentation() {
        const auto disc = qEnvironmentVariable("BUZZ_TEST_POLISH_MASTER_ISO");
        const auto model = qEnvironmentVariable("BUZZ_TEST_POLISH_QW_TEMPLATE");
        if (disc.isEmpty() || model.isEmpty())
            QSKIP("Requires the user's Polish Master Quiz ISO and Quiz World template");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        req.templatePath = model;
        req.document = {};
        req.document.title = "Master Quiz";
        req.document.language = "pl";
        const auto imported = studio::importLegacy(disc, "pl");
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        int ordinary = 0, ranked = 0;
        QMap<QString, int> modes;
        for (const auto &q : imported.document.questions)
            ++modes[q.classicRound()];
        QVERIFY(modes["PicturePerfect"] > 200);
        QVERIFY(modes["Virus"] > 200);
        const auto image = temp.filePath("reveal.png");
        QImage tile(256, 144, QImage::Format_RGB32);
        tile.fill(Qt::cyan);
        QVERIFY(tile.save(image));
        for (const auto *mode : {"Virus", "PicturePerfect"}) {
            auto q = imported.document.questions.front();
            q.id = mode;
            q.image = image;
            q.subjectId = 175;
            q.categoryId = 216;
            q.extra["round_type"] = mode;
            q.extra["source_archive"] = disc;
            q.translations["pl"] = q.localized();
            req.document.questions << q;
        }
        for (auto q : imported.document.questions) {
            if (!q.problems().isEmpty() || !q.sourceMedia().isEmpty())
                continue;
            if (q.classicRound() == "TopRank" ? ++ranked > 6 : ++ordinary > 48)
                continue;
            q.subjectId = 175;
            q.categoryId = 216;
            req.document.questions << q;
        }
        req.includeClassicMedia = true;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Archive pack(deployMedia(result.path));
        validateSdi(pack.read("POL/VIDEO/BCL-MX_TR.sdi"));
        validateSdi(pack.read("POL/CLASSIC/TR/1/intro.sdi"));
        for (const auto *name : {"VI", "PP", "RO"}) {
            validateSdi(pack.read(QString("POL/CLASSIC/%1/1/intro.sdi").arg(name)));
            validateSdi(pack.read(QString("POL/VIDEO/BCL-MX_%1.sdi").arg(name)));
        }
        QVERIFY(pack.read("POL/SCRIPTS/buzzclassicrollover.clu").contains("']={"));
        validateRsfSpeech(pack.read("POL/CLASSIC/TR/1/90000150000.rsf"));
        validateRsfSpeech(pack.read("POL/CLASSIC/TR/1/90000150001.rsf"));
        QVERIFY(!pack.entries.contains("POL/CLASSIC/TR/1/90001500000.rsf"));
    }

    void omniVoiceDevices() {
        const auto device = qEnvironmentVariable("BUZZ_TEST_OMNIVOICE");
        std::atomic_bool cancel{false};
        const auto progress = [](int) {};
        QVERIFY(!studio::installOmniVoice("invalid", cancel, progress).ok());
        if (device.isEmpty()) return; // Real downloads and inference are opt-in.
        const auto installed = studio::installOmniVoice(device, cancel, progress);
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        QCOMPARE(installed.path, studio::managedOmniVoicePython());
        const auto backend = studio::managedOmniVoiceBackend();
        QVERIFY(device == "gpu" ? backend == "cuda" || backend == "rocm" : backend == "cpu");
        const auto host = studio::omniVoiceInstalledProfile("pl", qEnvironmentVariable("BUZZ_TEST_POLISH_QW_TEMPLATE"));
        QVERIFY(host.ready());
        QTemporaryDir tmp;
        const auto file = tmp.filePath("test.wav");
        const auto batch = studio::generateOmniVoice(installed.path, studio::managedMediaFfmpeg(), "pl", host,
            {{"Zaczynamy kolejną rundę!", file}}, &cancel, [](int, int) {});
        QVERIFY2(batch.written.size() == 1, qPrintable(batch.errors.join("\n")));
        const auto wav = bytes(file);
        QVERIFY(wav.startsWith("RIFF") && wav.size() > 24000);
        QVERIFY(std::any_of(wav.begin() + 100, wav.end(), [](char b) { return b != 0; }));
        qInfo() << backend << installed.path << wav.size();
    }
    void hostScriptsFollowContentLanguage() {
        QStringList codes{"hr", "en-US", "en-IE", "en-AU"};
        for (const auto &item : studio::languageChoices())
            codes << item.toMap().value("code").toString();
        for (const auto &code : codes) {
            QSet<QString> scripts;
            for (const auto *mode : {"TopRank", "HigherLower", "FactOrFiction", "PointStealer", "AllThatApply",
                                     "Globetrotter", "Rollover", "Virus", "PicturePerfect",
                                     "TuneWarp", "WatchIt", "NameThatTune", "NameThatArtist"}) {
                const auto line = hostIntroduction(mode, code);
                const auto title = classicTitle(mode, code);
                QVERIFY2(line.startsWith(title) && line.size() > title.size() + 6, qPrintable(code));
                if (!code.startsWith("en")) QVERIFY(line != hostIntroduction(mode, "en"));
                scripts.insert(line);
            }
            QCOMPARE(scripts.size(), 13);
        }
        QCOMPARE(hostIntroduction("PointStealer", "CZE"), hostIntroduction("PointStealer", "cs"));
        QVERIFY(hostIntroduction("TopRank", "pt-BR") != hostIntroduction("TopRank", "pt"));
        QVERIFY(hostIntroduction("UnknownMode", "pl").isEmpty());
        QVERIFY(hostIntroduction("TopRank", "xx").isEmpty());
    }
    void musicRoundMediaAndNativeConversion() {
        const auto ffmpeg = studio::defaultFfmpeg();
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.filePath("out"));
        req.number = 150;
        Archive stock(req.templatePath);
        Entries files;
        for (const auto &path : stock.entries.keys())
            files << qMakePair(path, stock.read(path));
        files << qMakePair(QString("ENG/QUESTIONASSETS/VIDEO/1000001.sdi"), syntheticMovieTemplate());
        req.templatePath = temp.filePath("template.pak");
        writeArchive(req.templatePath, files);
        const auto clip = temp.filePath("clip.mp4");
        runMedia(ffmpeg, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=160x120:rate=25",
                          "-f", "lavfi", "-i", "sine=frequency=880:sample_rate=48000",
                          "-t", "2", "-c:v", "mpeg4", "-c:a", "aac", clip}, nullptr);
        req.document.questions.resize(1);
        const QStringList modes{"TuneWarp", "WatchIt", "NameThatTune", "NameThatArtist"};
        for (const auto &type : modes) {
            auto q = req.document.questions.first();
            q.id = type;
            q.text = type;
            q.answers = {"A", "B", "C", "D"};
            q.correct = 3;
            q.extra["round_type"] = type;
            QVERIFY(!q.problems().isEmpty());
            if (type == "WatchIt") q.video = clip;
            else q.music = clip;
            QVERIFY2(q.problems().isEmpty(), qPrintable(q.problems().join(", ")));
            req.document.questions << q;
            QVERIFY(studio::convertActiveForQuizWorld(q));
            QVERIFY(q.classicRound().isEmpty());
            QCOMPARE(q.correct, 3);
            QCOMPARE(type == "WatchIt" ? q.video : q.music, clip);
        }
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Archive pack(result.path);
        const auto plan = pack.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu");
        QCOMPARE(plan.count("'802442208', 1, 0, 2, 0, 2, 1, 2)"), 4);
        QCOMPARE(plan.count("AddGamePlanDesignRound('WatchIt', 0)"), 2);
        QCOMPARE(plan.count("AddGamePlanDesignRound('PointBuilder', 0)"), 2);
        QVERIFY(plan.indexOf("AddGamePlanDesignRound('WatchIt'") < plan.indexOf("AddGamePlanDesignRound('PointBuilder'"));
        for (const auto &type : modes) {
            QVERIFY(plan.contains("AddGamePlanDesignRound('" + type.toLatin1() + "'"));
            auto script = pack.read("ENG/SCRIPTS/buzzclassic" + type.toLower() + ".clu");
            QVERIFY(script.contains("'D',4,0,"));
            QVERIFY(script.contains(type == "WatchIt" ? ",nil,history=" : ",nil,'"));
        }
        const auto clean = encodeMusic(clip, ffmpeg, nullptr);
        const auto warped = encodeMusic(clip, ffmpeg, nullptr, true);
        QVERIFY(warped != clean);
        int songs = 0;
        for (const auto &key : pack.entries.keys())
            if (key.contains("/QUESTIONASSETS/MUSIC/STREAMED/")) {
                const auto data = pack.read(key);
                QVERIFY(data == clean || data == warped);
                ++songs;
            }
        QCOMPARE(songs, 2);

        // A normal four-answer music question is still present in its original
        // bank. Its optional second route uses a separate distorted asset.
        req.document.questions.resize(1);
        auto song = req.document.questions.first();
        song.id = "ordinary-track";
        song.text = "Which decade?";
        song.music = clip;
        req.document.questions << song;
        req.number = 151;
        req.addTuneWarp = true;
        const auto mixed = studio::buildPack(req);
        QVERIFY2(mixed.ok(), qPrintable(mixed.error));
        QCOMPARE(mixed.questions, 3);
        QVERIFY(req.document.questions.last().classicRound().isEmpty());
        Archive extra(mixed.path);
        QVERIFY(extra.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu").contains("AddGamePlanDesignRound('TuneWarp'"));
        QSet<QByteArray> tracks;
        for (const auto &key : extra.entries.keys())
            if (key.contains("/QUESTIONASSETS/MUSIC/STREAMED/")) tracks.insert(extra.read(key));
        QVERIFY(tracks.size() == 2 && tracks.contains(clean) && tracks.contains(warped));
        req.addTuneWarp = false;
        req.number = 152;
        const auto ordinary = studio::buildPack(req);
        QVERIFY2(ordinary.ok(), qPrintable(ordinary.error));
        QCOMPARE(ordinary.questions, 2);

        // No filler trivia: the normal multiplayer plans must allow music
        // even in the stock text-only rounds, preserving gradual answers.
        req.document.questions = {song};
        const auto plans = req.document.roundPlans();
        const auto musicOnly = studio::buildPack(req);
        QVERIFY2(musicOnly.ok(), qPrintable(musicOnly.error));
        QCOMPARE(req.document.roundPlans(), plans);
        {
            Archive musicPack(musicOnly.path);
            const auto flags = readLua(musicPack.read("ENG/SCRIPTS/GENERATED/roundfix.clu"));
            const auto reloaded = studio::importBuzz(musicOnly.path, "en", false);
            QVERIFY2(reloaded.ok(), qPrintable(reloaded.error));
            QCOMPARE(reloaded.document.questions.size(), 1);
            QCOMPARE(reloaded.duplicates, 0);
            bool hasSlots = false;
            for (const auto &name : musicPack.entries.keys())
                if (name.endsWith(".slots")) {
                    QCOMPARE(musicPack.read(name), QByteArray("1"));
                    const auto data = musicPack.read(name.chopped(6) + ".qak");
                    const auto media = u32(data, u32(data, 12));
                    const int count = u16(data, u32(data, 12) + 8 + 4);
                    QVERIFY(count >= 64);
                    QCOMPARE(u16(data, u32(data, 12) + 4), count);
                    QSet<quint32> references;
                    for (int i = 0; i < count; ++i) {
                        references.insert(u32(data, media + i * 16));
                        QCOMPARE(u32(data, media + i * 16 + 4), u32(data, media + 4));
                    }
                    QCOMPARE(references.size(), count);
                    hasSlots = true;
                }
            QVERIFY(hasSlots);
            for (int i : {0, 2})
                QVERIFY(flags.constants.at(i).toString().contains("FinalCountdown=4"));
            QVERIFY(flags.constants.first().toString().contains("PieFight=20"));
        }

        // The native opening and finale share a playable bank with Classic
        // Rounds even if there are no ordinary questions in the project.
        for (const auto &type : modes) {
            if (type == "WatchIt") continue;
            req.document.questions.first().extra["round_type"] = type;
            auto music = req;
            if (type != "TuneWarp") music.addTuneWarp = true;
            const auto built = studio::buildPack(music);
            QVERIFY2(built.ok(), qPrintable(built.error));
            QCOMPARE(built.questions, music.addTuneWarp ? 2 : 1);
            const auto setup = readLua(Archive(built.path).read("ENG/SCRIPTS/GENERATED/roundsetup.clu"));
            auto arg = [&](int pos) { return setup.constants.at(setup.code.at(pos) >> 14).toString(); };
            QMap<QString, QMap<QString, QString>> banks;
            QSet<QString> poolIds;
            for (int i = 0; i < setup.code.size(); ++i) {
                if ((setup.code[i] & 63) == 5 && arg(i) == "IncludeScript" && arg(i+1).startsWith("@buzz/pool/")) {
                    QVERIFY(arg(i+1).endsWith("/1"));
                    poolIds.insert(arg(i+2));
                }
            }
            QCOMPARE(poolIds, QSet<QString>{"6015200001"});
            for (int i = 0; i < setup.code.size(); ++i)
                if ((setup.code[i] & 63) == 5 && arg(i) == "AddRoundNew")
                    banks[arg(i + 2)][arg(i + 4)] = arg(i + 7);
            for (const auto &mode : {"4p", "8p"}) {
                const auto bank = banks.value(QString("p152QtvWideGame") + mode);
                QVERIFY(!bank.value(type).isEmpty());
                QCOMPARE(bank.value("FinalCountdown"), bank.value(type));
                QCOMPARE(bank.value("PointBuilder"), bank.value(type));
                if (music.addTuneWarp) QVERIFY(bank.value(type) != bank.value("TuneWarp"));
            }
        }
    }
    void choiceMediaFollowsTheSelectedCard() {
        const auto ffmpeg = studio::defaultFfmpeg();
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.filePath("out"));
        req.number = 150;
        Archive stock(req.templatePath);
        Entries files;
        for (const auto &path : stock.entries.keys())
            files << qMakePair(path, stock.read(path));
        files << qMakePair(QString("ENG/QUESTIONASSETS/VIDEO/1000001.sdi"), syntheticMovieTemplate());
        req.templatePath = temp.filePath("template.pak");
        writeArchive(req.templatePath, files);
        const auto clip = temp.filePath("clip.mp4");
        runMedia(ffmpeg, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=160x120:rate=25",
                          "-f", "lavfi", "-i", "sine=frequency=880:sample_rate=48000",
                          "-t", "2", "-c:v", "mpeg4", "-c:a", "aac", clip}, nullptr);
        const auto song = temp.filePath("song.rsf");
        QVERIFY(write(song, encodeStreamedMusicPcm(QByteArray(48000, '\0'), nullptr)));
        const auto image = temp.filePath("image.png");
        QImage picture(320,180,QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(image));
        req.document.questions.resize(1);
        for (const QString type : {QString("Globetrotter"), QString("Rollover")}) {
            for (const QString topic : {QString("PL"), QString("IT"), QString("US")}) {
                auto q = req.document.questions.first();
                q.id = type + topic;
                q.text = q.id;
                q.topic = topic;
                q.extra["round_type"] = type;
                if (topic == "PL") q.image = image;
                if (topic == "IT") q.video = clip;
                if (topic == "US") q.music = song;
                req.document.questions << q;
            }
        }
        auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Archive pack(result.path);
        for (const QString type : {QString("Globetrotter"), QString("Rollover")}) {
            auto script = pack.read("ENG/SCRIPTS/buzzclassic" + type.toLower() + ".clu");
            int checked = 0;
            for (const auto &line : script.split('\n')) {
                if (line.startsWith("{'PL',")) { QVERIFY(line.contains(",1,nil,nil,history=")); ++checked; }
                if (line.startsWith("{'IT',")) { QVERIFY(line.contains(",0,'1045088',nil,history=")); ++checked; }
                if (line.startsWith("{'US',")) { QVERIFY(line.contains(",0,nil,'18299552',history=")); ++checked; }
            }
            QCOMPARE(checked, 3);
        }
    }
    void choiceAndRevealRounds() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        req.document.questions.resize(1);
        auto q = req.document.questions.first();
        q.answers = {"One", "Two", "Three", "Four"};
        q.correct = 3;
        QImage picture(320, 180, QImage::Format_RGB32);
        picture.fill(Qt::green);
        const auto path = temp.filePath("test.png");
        QVERIFY(picture.save(path));
        for (const auto *type : {"Globetrotter", "Rollover", "Virus", "PicturePerfect"}) {
            q.id = type;
            q.extra["round_type"] = type;
            q.image.clear();
            q.topic.clear();
            if (q.revealRound()) {
                QVERIFY(!q.problems().isEmpty());
                q.image = path;
            } else {
                if (q.id == "Globetrotter") QVERIFY(!q.problems().isEmpty());
                q.topic = "L'Aquila";
            }
            QVERIFY2(q.problems().isEmpty(), qPrintable(q.problems().join(", ")));
            req.document.questions << q;
        }
        req.splitMods = true;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Archive output(result.path);
        const auto prefix = result.language + "/SCRIPTS/";
        for (const auto *type : {"Globetrotter", "Rollover", "Virus", "PicturePerfect"}) {
            const auto code = output.read(prefix + "buzzclassic" + QString(type).toLower() + ".clu");
            QVERIFY(code.contains("BuzzStartRound('" + QByteArray(type) + "'"));
            if (QString(type) == "Globetrotter" || QString(type) == "Rollover") {
                QVERIFY(code.contains("L\\039Aquila"));
                QVERIFY(code.contains("'Four',4,history="));
            }
            if (QString(type) == "PicturePerfect") QVERIFY(code.contains("']={"));
        }
    }
    void classicLanguagesUseContentInsteadOfTemplateSlot() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QStringList codes{"hr", "en-US", "en-IE", "en-AU"};
        for (const auto &item : studio::languageChoices())
            codes << item.toMap().value("code").toString();
        for (const auto &code : codes) {
            QVERIFY2(!code.isEmpty(), "missing language choice");
            const auto folders = studio::mediaLanguageFolders(code);
            QVERIFY2(!folders.isEmpty(), qPrintable(code));
            for (const auto &folder : folders)
                QVERIFY(studio::mediaLanguageRank(code, folder) > 0);
            auto req = request(temp.path());
            req.document.questions.resize(1);
            auto q = req.document.questions.first();
            req.document.language = q.language = code;
            req.document.questions[0] = q;
            QStringList expected;
            for (const auto &type : {"TopRank", "FactOrFiction"}) {
                q.id = type;
                q.correct = 0;
                q.answers = {"One", "Two", "Three", "Four"};
                q.extra["round_type"] = type;
                if (q.id == "FactOrFiction") {
                    q.answers = {"True", "False", "—", "···"};
                    q.correct = 0;
                }
                req.document.questions << q;
                expected << classicTitle(type, code);
            }
            if (!code.startsWith("en"))
                for (const auto &type : {"TopRank", "FactOrFiction", "HigherLower", "AllThatApply", "PointStealer"})
                    QVERIFY2(classicTitle(type, code) != classicTitle(type, "en"), qPrintable(code));
            const auto result = studio::buildPack(req);
            QVERIFY2(result.ok(), qPrintable(code + " " + result.error));
            Archive output(result.path);
            const auto name = result.language + "/NAMEDTEXT/default";
            const auto texts = studio::decodeHuffman(output.read(name + ".hdr"), output.read(name + ".hst"));
            for (const auto &title : expected)
                QVERIFY2(texts.contains(title), qPrintable(code + " " + title));
        }
        QCOMPARE(studio::mediaLanguageFolders("en-US").first(), QString("USA"));
        QCOMPARE(studio::legacyLanguageCode("norwegian"), QString("no"));
        QCOMPARE(studio::mediaLanguageRank("fr", "POL"), 0);
        QCOMPARE(classicTitle("TopRank", "BRA"), classicTitle("TopRank", "pt-BR"));
    }
    void manifestDiscovery() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto path = tmp.filePath("renamed.buzzmod");
        auto metadata = [&](int api, bool external) {
            QJsonObject manifest{{"apiVersion", api},
                                 {"id", "sample.mod"},
                                 {"version", "1.2.3"},
                                 {"type", "gameplay"},
                                 {"name", "Example"},
                                 {"entry", "scripts/main.lua"},
                                 {"browser_download_url", "https://example.org/ignored"}};
            if (external)
                manifest["configure"] = QJsonObject{{"script", "tool.py"}};
            ArchiveWriter zip(path);
            zip.add("manifest.json", QJsonDocument(manifest).toJson());
            zip.add("scripts/main.lua", "Buzz.on('pie.scoring',function() end)");
            zip.commit();
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                throw std::runtime_error("fixture");
            auto bytes = file.readAll();
            QJsonObject asset{
                {"name", "renamed.buzzmod"},
                {"size", bytes.size()},
                {"browser_download_url", "https://github.com/x/y/releases/download/stable/renamed.buzzmod"}};
            auto release = QJsonObject{{"assets", QJsonArray{asset}}};
            return studio::mods::packageMetadata(
                studio::mods::releaseAssets("x/y", release).first().toObject(), bytes);
        };
        auto mod = metadata(4, false);
        QCOMPARE(mod["name"].toString(), "Example");
        QCOMPARE(mod["language"].toString(), "all");
        QVERIFY(mod["browser_download_url"].toString().startsWith("https://github.com/x/y/"));
        QVERIFY_EXCEPTION_THROWN(metadata(4, true), std::exception);
        QVERIFY_EXCEPTION_THROWN(metadata(99, false), std::exception);
    }
    void communityCatalog() {
        QJsonObject entry{{"type", "blob"},
                          {"mode", "100644"},
                          {"size", 3},
                          {"path", "Example Mod/Example.buzzmod"},
                          {"sha", "f2ba8f84ab5c1bce84a7b441cb1959cfc7093b7f"}};
        QJsonObject tree{{"truncated", false}, {"tree", QJsonArray{entry}}};
        auto files = studio::mods::treeAssets("Example/Mods", tree);
        QCOMPARE(files.size(), 1);
        auto asset = files.first().toObject();
        QCOMPARE(
            asset["browser_download_url"].toString(),
            QString("https://raw.githubusercontent.com/Example/Mods/HEAD/Example%20Mod/Example.buzzmod"));
        QVERIFY(studio::mods::verifyDownload(asset, "abc"));
        QVERIFY(!studio::mods::verifyDownload(asset, "abd"));
        for (auto path : {"/A.buzzmod", "../A.buzzmod", "Example/../A.buzzmod", "Example/setup.cmd",
                          "Example/A.buzzmod?extra", "Example/A.zip"}) {
            auto bad = entry;
            bad["path"] = path;
            tree["tree"] = QJsonArray{bad};
            QVERIFY(studio::mods::treeAssets("Example/Mods", tree).isEmpty());
        }
        tree["tree"] = QJsonArray{entry, QJsonObject{{"path", "Example Mod/source/builder"}}};
        QCOMPARE(studio::mods::treeAssets("Example/Mods", tree).size(), 1);
        tree["tree"] = QJsonArray{entry};
        tree["truncated"] = true;
        QVERIFY(studio::mods::treeAssets("Example/Mods", tree).isEmpty());
    }
    void officialCatalog() {
        QJsonObject entry{{"file", "Test.buzzmod"},
                          {"id", "example.test"},
                          {"version", "1.0.0"},
                          {"sha256", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
                          {"size", 3}};
        QJsonObject catalog{{"schema", 1}, {"tag", "v1.0.1"}, {"mods", QJsonArray{entry}}};
        QJsonObject release{{"tag_name", "v1.0.1"},
                            {"assets", QJsonArray{QJsonObject{{"name", "catalog.json"}}}}};
        QCOMPARE(studio::mods::catalogUrl("other/collection", release),
                 QString("https://github.com/other/collection/releases/download/v1.0.1/catalog.json"));
        auto other = studio::mods::catalogAssets("other/collection", catalog);
        QCOMPARE(other.first().toObject()["browser_download_url"].toString(),
                 QString("https://github.com/other/collection/releases/download/v1.0.1/Test.buzzmod"));
        const auto files = studio::mods::catalogAssets(catalog);
        QCOMPARE(files.size(), 1);
        auto asset = files.first().toObject();
        QCOMPARE(asset["browser_download_url"].toString(),
                 QString("https://github.com/mario910/buzz-mods/releases/download/v1.0.1/Test.buzzmod"));
        QVERIFY(studio::mods::verifyDownload(asset, "abc"));
        QVERIFY(!studio::mods::verifyDownload(asset, "bad"));
        catalog["mods"] = QJsonArray{entry, entry};
        QVERIFY(studio::mods::catalogAssets(catalog).isEmpty());
        for (auto key : {"file", "sha256", "size"}) {
            auto broken = entry;
            broken[key] = "../other.buzzmod";
            catalog["mods"] = QJsonArray{broken};
            QVERIFY(studio::mods::catalogAssets(catalog).isEmpty());
        }
        catalog["mods"] = QJsonArray{entry};
        catalog["tag"] = "v1/../../other";
        QVERIFY(studio::mods::catalogAssets(catalog).isEmpty());
    }

    void modReleaseSources() {
        using studio::mods::githubRepository;
        QCOMPARE(githubRepository("https://github.com/Test/rounds/releases/latest"), "Test/rounds");
        QCOMPARE(githubRepository("user/repo.git"), "user/repo");
        QVERIFY(githubRepository("https://github.com.example.org/user/repo").isEmpty());
        QVERIFY(githubRepository("https://github.com/user/repo?file=x").isEmpty());
        QVERIFY(githubRepository("../repo").isEmpty());
        QJsonObject asset{{"name", "rounds.buzzmod"}, {"size", 3},
                          {"browser_download_url", "https://github.com/test/mod/releases/download/v1/rounds.buzzmod"}};
        const QJsonObject release{{"assets", QJsonArray{asset, QJsonObject{{"name", "source.zip"}}}}};
        QCOMPARE(studio::mods::releaseAssets("test/mod", release).size(), 1);
        QVERIFY(studio::mods::releaseAssets("other/mod", release).isEmpty());
        QVERIFY(studio::mods::verifyDownload(asset, "abc"));
        QVERIFY(!studio::mods::verifyDownload(asset, "ab"));
        asset["digest"] = "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        QVERIFY(studio::mods::verifyDownload(asset, "abc"));
        QVERIFY(!studio::mods::verifyDownload(asset, "bad"));
    }

    void independentMods() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        auto q = req.document.questions.first();
        req.document.questions = {q};
        q.id = "rank";
        q.extra["round_type"] = "TopRank";
        q.text = "Sort these numbers";
        q.answers = {"One", "Two", "Three", "Four"};
        q.correct = 0;
        req.document.questions << q;
        req.splitMods = true;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Archive source(result.path);
        const auto script = QString("ENG/SCRIPTS/buzzclassictoprank.clu");
        QVERIFY(source.read(script).contains("@buzz-port/rounds"));
        QVERIFY(source.entries.contains("BUZZ/dependencies.json"));
        auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        QVERIFY(studio::installPack(result.path, runtime, "BCES00647").ok());
        auto installed = studio::installPack(result.path, runtime, "BCES00647", {}, nullptr, true, true);
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        { // Release the archive before replacing this pack on Windows.
            Archive deployed(installed.installedPath);
            QVERIFY(deployed.read(script).contains("BuzzStartRound('TopRank'"));
            QVERIFY(deployed.read("ENG/SCRIPTS/register.clu").startsWith(studio::mods::classicGuard));
        }
        const auto expansion = QStringLiteral("buzz.classic-expansion");
        const auto installedMods = studio::mods::list(runtime);
        QCOMPARE(installedMods.size(), 1);
        QCOMPARE(installedMods.first().toObject()["provides"].toArray().size(), 13);
        QVERIFY(QFileInfo(runtime + "/mods/" + expansion + "/scene.txt").size() > 0);
        QVERIFY(QFileInfo(runtime + "/mods/" + expansion + "/effects.bin").size() > 0);
        studio::mods::enable(runtime, expansion, false);
        QVERIFY(!studio::mods::list(runtime).first().toObject()["enabled"].toBool());
        const auto folderPath = runtime + "/mods/" + expansion;
        QFile prefs(folderPath + "/setting-voice");
        QVERIFY(prefs.open(QIODevice::WriteOnly));
        prefs.write("0");
        prefs.close();
        QFile info(folderPath + "/info");
        auto setVersion = [&](const QByteArray &v) {
            QVERIFY(info.open(QIODevice::WriteOnly));
            info.write("Classic Rounds\n" + v + "\n\n");
            info.close();
        };
        setVersion("99.0.0");
        QVERIFY(!studio::mods::updateOfficial(runtime));
        setVersion("1.0.0");
        QVERIFY(studio::mods::updateOfficial(runtime));
        QVERIFY(!studio::mods::updateOfficial(runtime));
        QVERIFY(prefs.open(QIODevice::ReadOnly));
        QCOMPARE(prefs.readAll(), QByteArray("0"));
        prefs.close();
        QVERIFY(!studio::mods::list(runtime).first().toObject()["enabled"].toBool());
        studio::mods::installClassic(runtime);
        QVERIFY(!studio::mods::list(runtime).first().toObject()["enabled"].toBool());
        studio::mods::enable(runtime, expansion, true);
        studio::mods::uninstall(runtime, expansion);
        QVERIFY(!studio::mods::updateOfficial(runtime));
        QVERIFY(!QFileInfo::exists(runtime + "/mods/" + expansion + "/rounds.lua"));
        QVERIFY(!QFileInfo::exists(runtime + "/mods/" + expansion + "/rounds.adpcm"));
        QVERIFY(!QFileInfo::exists(runtime + "/mods/" + expansion + "/scene.txt"));
        QVERIFY(!QFileInfo::exists(runtime + "/mods/" + expansion + "/effects.bin"));
        QVERIFY(studio::mods::list(runtime).isEmpty());

        QVERIFY_EXCEPTION_THROWN(studio::mods::enable(runtime, "../escape", true), std::runtime_error);
        const auto folder = temp.filePath("example");
        QVERIFY(QDir().mkpath(folder));
        QFile f(folder + "/manifest.json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"apiVersion":1,"id":"example","name":"Example","version":"1.0.0","requires":["example"]})");
        f.close();
        QVERIFY_EXCEPTION_THROWN(studio::mods::install(runtime, folder), std::runtime_error);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"apiVersion":1,"id":"example","name":"Example","version":"1.0.0"})");
        f.close();
        studio::mods::install(runtime, folder);
        QCOMPARE(studio::mods::list(runtime).size(), 1);
        studio::mods::enable(runtime, "example", false);
        QVERIFY(!studio::mods::list(runtime).first().toObject()["enabled"].toBool());
        studio::mods::enable(runtime, "example", true);
        auto custom = temp.filePath("custom");
        QVERIFY(QDir().mkpath(custom + "/rounds/Bonus/local/SCRIPTS"));
        const auto write = [](QString path, QByteArray data) {
            QFile dest(path);
            QVERIFY(dest.open(QIODevice::WriteOnly));
            QCOMPARE(dest.write(data), data.size());
        };
        write(custom + "/manifest.json",
              R"({"apiVersion":1,"id":"bonus","name":"Bonus","version":"1.0.0","requires":["example"],"rounds":["Bonus"]})");
        write(custom + "/rounds/Bonus/register.lua",
              "AddRoundType(25, 'Bonus', 'RoundNamePointBuilder', 17, 'BuzzMod_Bonus', "
              "'RoundPlanNonAsset', 'AnswerOrderRANDOM', 'PointsBased', 'Normal', 'Normal', "
              "RoundThemeTuneNames.PointBuilder, 'Music-Loop-PB', '802442208', 6, 0, 2, 0, 2, 1, 2)");
        write(custom + "/rounds/Bonus/local/SCRIPTS/buzzmod_bonus.clu", "local pack = @PACK@");
        studio::mods::install(runtime, custom);
        auto only = request(temp.filePath("custom-out"));
        only.runtimeRoot = runtime;
        only.modIds = {"bonus"};
        const auto built = studio::buildPack(only);
        QVERIFY2(built.ok(), qPrintable(built.error));
        auto game = studio::installPack(built.path, runtime, "BCES00647");
        QVERIFY2(game.ok(), qPrintable(game.error));
        Archive thirdParty(game.installedPath);
        const auto design = thirdParty.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu");
        QVERIFY(design.contains("AddGamePlanDesignRound('Bonus', 0)"));
        QVERIFY(design.contains("AddRoundType(25, 'Bonus'"));
        QVERIFY(thirdParty.read("ENG/SCRIPTS/register.clu").contains("'example'"));
        QCOMPARE(thirdParty.read("ENG/SCRIPTS/buzzmod_bonus.clu"),
                 "local pack = " + QByteArray::number(only.number));
        studio::mods::uninstall(runtime, "bonus");
        studio::mods::uninstall(runtime, "example");
        QVERIFY(studio::mods::list(runtime).isEmpty());
    }

    void nativeImportBuildsWithoutRoundLibrary() {
        QTemporaryDir tmp;
        auto req = request(tmp.path());
        studio::LoadResult source;
        const QStringList types{"AllThatApply", "PointStealer", "TopRank", "FactOrFiction",
                                "HigherLower", "Globetrotter", "Rollover", "Virus", "PicturePerfect"};
        QStringList images;
        for (int i = 0; i < 4; ++i) {
            QImage frame(160, 90, QImage::Format_RGB32);
            frame.fill(QColor::fromHsv(i * 80, 255, 255));
            images << tmp.filePath(QString::number(i) + ".png");
            QVERIFY(frame.save(images.last()));
        }
        for (const auto &type : types) {
            auto q = req.document.questions.first();
            q.id = type;
            q.language = "en";
            q.text = "Question " + type;
            q.answers = {"A", "B", "C", "D"};
            q.extra["round_type"] = type;
            q.correct = 1;
            if (type == "AllThatApply") {
                q.extra["source_round"] = "test_allthatapply";
                q.setCorrectAnswers(5);
            }
            if (type == "PointStealer") q.answerImages = images;
            if (type == "FactOrFiction") q.answers = {"True", "False", "—", "···"};
            if (type == "HigherLower" || q.revealRound()) q.image = images[0];
            source.document.questions << q;
        }
        auto shared = req.document.questions.first();
        shared.extra["shared_rollover"] = true;
        source.document.questions << shared;
        source.document.language = "en";
        QCOMPARE(studio::modQuestionCount(source.document), 10);
        const auto native = studio::convertToQuizWorld(source);
        QVERIFY2(native.ok(), qPrintable(native.error));
        QCOMPARE(native.document.questions.size(), 10);
        QCOMPARE(studio::modQuestionCount(native.document), 0);
        const auto &qs = native.document.questions;
        QCOMPARE(qs[0].answers.first(), QString("A + C"));
        QCOMPARE(qs[1].answers[qs[1].correct], QString("2"));
        QVERIFY(!QImage(qs[1].image).isNull());
        QVERIFY(qs[2].text.endsWith("Which comes first in this order?"));
        QCOMPARE(qs[3].answers[qs[3].correct], QString("False"));
        QCOMPARE(qs[4].answers[qs[4].correct], QString("Right"));
        QCOMPARE(qs[8].image, images[0]);
        auto saved = studio::parseJson(studio::serialize(native.document));
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        QCOMPARE(studio::modQuestionCount(saved.document), 0);
        req.document.questions = saved.document.questions;
        const auto old = qgetenv("BUZZ_STUDIO_PKG_KEY_FILE");
        auto restore = qScopeGuard([&] {
            if (old.isNull()) qunsetenv("BUZZ_STUDIO_PKG_KEY_FILE");
            else qputenv("BUZZ_STUDIO_PKG_KEY_FILE", old);
        });
        QFile key(tmp.filePath("sample.key"));
        QVERIFY(key.open(QIODevice::WriteOnly));
        QCOMPARE(key.write(QByteArray(16, 0x42)), 16);
        key.close();
        qputenv("BUZZ_STUDIO_PKG_KEY_FILE", key.fileName().toUtf8());
        req.savePkg = true;
        const auto pack = studio::buildPack(req);
        QVERIFY2(pack.ok(), qPrintable(pack.error));
        Archive archive(pack.path);
        QVERIFY(!archive.read("ENG/SCRIPTS/register.clu").contains("@buzz-port"));
        QVERIFY(!archive.entries.contains("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu"));
        const auto readBack = studio::importBuzz(pack.path, "en", false);
        QVERIFY2(readBack.ok(), qPrintable(readBack.error));
        QCOMPARE(studio::modQuestionCount(readBack.document), 0);
        QCOMPARE(readBack.document.questions.size(), 10);
        QVERIFY(!archive.entries.contains("BUZZ/dependencies.json"));
        const auto pkg = studio::loadDocument(pack.pkgPath, "en");
        QVERIFY2(pkg.ok(), qPrintable(pkg.error));
        QCOMPARE(pkg.document.questions.size(), 10);
        QCOMPARE(studio::modQuestionCount(pkg.document), 0);
        // Export an existing modded project, including its shared PSP deck.
        req.document.questions = source.document.questions;
        req.document.questions[2].correct = 0;
        req.document.questions[5].topic = "Poland";
        req.number = 104;
        req.saveCopy = false;
        req.modIds = {"example.uninstalled"};
        req.introVoice = "omnivoice";
        req.includeClassicMedia = req.includeQuizTvRoundMedia = req.splitMods = true;
        const auto snapshot = studio::serialize(req.document);
        const auto only = studio::buildPack(req);
        QVERIFY2(only.ok(), qPrintable(only.error));
        QVERIFY(only.nativePkg && only.path.isEmpty() && only.installedPath.isEmpty());
        QCOMPARE(only.pkgQuestions, 10);
        const auto console = studio::loadDocument(only.pkgPath, "en");
        QVERIFY2(console.ok(), qPrintable(console.error));
        QCOMPARE(console.document.questions.size(), 10);
        QCOMPARE(studio::modQuestionCount(console.document), 0);
        QCOMPARE(studio::serialize(req.document), snapshot);

        req.number = 105;
        req.automaticNumber = true;
        req.modIds.clear();
        req.introVoice.clear();
        req.includeClassicMedia = req.includeQuizTvRoundMedia = false;
        req.saveCopy = req.install = true;
        req.runtimeRoot = tmp.filePath("runtime");
        QVERIFY(QDir().mkpath(req.runtimeRoot + "/dev_hdd0"));
        const auto combined = studio::buildPack(req);
        QVERIFY2(combined.ok(), qPrintable(combined.error));
        QVERIFY(Archive(combined.path).entries.contains("BUZZ/dependencies.json"));
        QVERIFY(Archive(combined.installedPath).read("ENG/SCRIPTS/register.clu").contains("@buzz-port"));
        const auto separate = studio::loadDocument(combined.pkgPath, "en");
        QVERIFY2(separate.ok(), qPrintable(separate.error));
        QCOMPARE(separate.document.questions.size(), 10);
        QCOMPARE(studio::modQuestionCount(separate.document), 0);
        QCOMPARE(studio::serialize(req.document), snapshot);

        req.number = 106;
        req.nativePkg = req.install = req.saveCopy = req.splitMods = false;
        const auto original = studio::buildPack(req);
        QVERIFY2(original.ok(), qPrintable(original.error));
        const auto retained = studio::loadDocument(original.pkgPath, "en");
        QVERIFY2(retained.ok(), qPrintable(retained.error));
        QVERIFY(studio::modQuestionCount(retained.document) > 0);
        source.document.questions[1].answerImages[2].clear();
        const auto partial = studio::convertToQuizWorld(source);
        QCOMPARE(partial.document.questions.size(), 9);
        QVERIFY(partial.warnings.contains(studio::unsupportedAnswersWarning(1)));
    }

    void classicRoundsSurviveBuildAndImport() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        auto q = req.document.questions.first();
        req.document.questions = {q};
        q.id = "rank";
        q.extra["round_type"] = "TopRank";
        q.text = "Sort these numbers";
        q.answers = {"One", "Two", "Three", "Four"};
        q.correct = 0;
        req.document.questions << q;
        q.id = "fact";
        q.extra["round_type"] = "FactOrFiction";
        q.text = "The sun is a planet";
        q.extra["explanation"] = "It's a star.";
        q.answers = {"True", "False", "—", "···"};
        q.correct = 1;
        req.document.questions << q;
        q.id = "compare";
        q.extra["round_type"] = "HigherLower";
        q.extra.remove("explanation");
        q.text = "Which is taller?";
        q.answers = {"A", "B", "—", "···"};
        q.image = temp.filePath("pair.png");
        QImage board(640, 368, QImage::Format_RGB32);
        board.fill(Qt::white);
        QVERIFY(board.save(q.image));
        req.document.questions << q;
        q.id = "compare2";
        q.text = "Which is wider?";
        req.document.questions << q;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.rounds, 4);
        Archive archive(result.path);
        const auto types = archive.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu");
        const auto sheet = archive.read("ENG/QUESTIONASSETS/VIDEO/pics001.sdi");
        QCOMPARE(u32(sheet, 52, true), quint32(3 + PictureTailFrames)); // blank, two uses of the same board, decoder flush
        const auto imported = studio::importBuzz(result.path, "en", true);
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QMap<QString, studio::Question> found;
        for (const auto &item : imported.document.questions)
            found[item.classicRound()] = item;
        for (const auto &item : req.document.questions) {
            const auto type = item.classicRound();
            if (type.isEmpty()) continue;
            QVERIFY(types.contains("AddGamePlanDesignRound('" + type.toUtf8() + "', 0)"));
            const auto start = "BuzzClassic" + type;
            QVERIFY(types.contains(start.toUtf8()));
            const auto script = archive.read("ENG/SCRIPTS/" + start.toLower() + ".clu");
            QVERIFY(script.contains("BuzzStartRound('" + type.toUtf8() + "'"));
            const auto key = "BC" + QByteArray::number(req.number) + "_" + type.toUtf8();
            QVERIFY(types.contains("'" + key + "'"));
            QVERIFY(script.contains("'" + key + "'"));
            QVERIFY(script.contains("IncludeScript('@buzz-port/rounds','buzz.classic-expansion')"));
            QVERIFY(!script.contains("RoundBumpers.Initialise"));

            QCOMPARE(found.value(type).answers, item.answers);
            QCOMPARE(found.value(type).correct, item.correct);
        }
        QCOMPARE(found["FactOrFiction"].extra["explanation"].toString(), QString("It's a star."));
        const QImage comparison(found["HigherLower"].image);
        QVERIFY(!comparison.isNull());
        const auto decoded = comparison.scaled(640, 360);
        const auto left = decoded.pixelColor(9, 180);
        const auto right = decoded.pixelColor(630, 180);
        QVERIFY(left.blue() > left.red() + 100);
        QVERIFY(right.red() > right.blue() + 100);
        QCOMPARE(QImage(q.image).pixelColor(9, 180), QColor(Qt::white));
    }
    void buildsAllThatApplyQuestionsIntoTheirOwnRound() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        auto multiple = req.document.questions.first();
        multiple.id = "all-that-apply";
        multiple.text = "Which are vowels?";
        multiple.answers = QStringList{"A", "B", "E", "K"};
        multiple.setCorrectAnswers(0b0101);
        req.document.questions << multiple;
        auto single = multiple;
        single.id = "single-in-all-that-apply";
        single.text = "Which vowel comes after A?";
        single.setCorrectAnswers(4);
        single.extra["source_round"] = "POL/ROUNDS/80smusic_allthatapply";
        QVERIFY(!single.multipleCorrect());
        QVERIFY(single.allThatApply());
        req.document.questions << single;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.rounds, 3);
        Archive archive(result.path);
        QStringList special;
        for (const auto &name : archive.entries.keys())
            if (name.startsWith("ENG/ROUNDS/p103a_") && name.endsWith(".qak"))
                special << name;
        QCOMPARE(special.size(), 1);
        const auto types = archive.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu");
        QVERIFY(!types.startsWith("\x1bLua")); // Lua source, compiled by the title.
        QVERIFY(types.contains("AddRoundType(20, 'AllThatApply', 'BC103_AllThatApply'"));
        const auto routes = archive.read("ENG/SCRIPTS/GENERATED/buzzroutes0103.clu");
        QVERIFY(routes.contains("BuzzPackRoundFiles['pack0103/"));
        QVERIFY(routes.contains("AllThatApply='" + special.first().section('/', -1).chopped(4).toUtf8() + "'"));
        QVERIFY(types.contains("CreateGamePlanDesign('GAMEPLAN_BUZZ_QTV_103')"));
        QVERIFY(!types.contains("GAMEPLAN_PACK_4P"));
        QVERIFY(types.contains("AddGamePlanDesignPhasedRound('AllThatApply')"));
        QVERIFY(readLua(archive.read("ENG/SCRIPTS/GENERATED/addpackinfo.clu")).constants
                    .contains(QVariant(QString("p103QtvWideGame4p"))));
        const auto start = archive.read("ENG/SCRIPTS/buzzallthatapplyroundstart.clu");
        QVERIFY(start.contains("IncludeScript('@buzz-port/rounds','buzz.classic-expansion')"));
        QVERIFY(start.contains("BuzzStartRound('AllThatApply'"));

        const auto registration = archive.read("ENG/SCRIPTS/register.clu");
        QVERIFY(registration.startsWith(studio::mods::classicGuard));
        QVERIFY(registration.contains("IncludeScript('Generated/BuzzRoundTypes')"));
        const auto setup = readLua(archive.read("ENG/SCRIPTS/GENERATED/roundsetup.clu"));
        QVERIFY(setup.constants.contains(QVariant(QString("AllThatApply"))));
        QVERIFY(setup.constants.contains(QVariant(special.first().section('/', -1).chopped(4))));
        const auto imported = studio::importBuzz(result.path, "en", false);
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        const auto found = std::find_if(imported.document.questions.cbegin(), imported.document.questions.cend(),
                                        [](const studio::Question &q) { return q.text == "Which are vowels?"; });
        QVERIFY(found != imported.document.questions.cend());
        QCOMPARE(found->answers, (QStringList{"A", "B", "E", "K"}));
        QCOMPARE(found->correctMask, 0b0101);
        const auto one = std::find_if(imported.document.questions.cbegin(), imported.document.questions.cend(),
                                      [&](const studio::Question &q) { return q.text == single.text; });
        QVERIFY(one != imported.document.questions.cend());
        QVERIFY(!one->multipleCorrect());
        QVERIFY(one->allThatApply());
        QCOMPARE(one->correct, 2);
        QCOMPARE(one->answers, single.answers);
        QCOMPARE(one->extra["source_round"].toString(), special.first().chopped(4));

        // Round presentation is opt-in. A streamed ISO language PAK must not
        // leak ordinary game assets or the other round's media into the EDAT.
        QCOMPARE(result.quizTvRoundMediaFiles, 0);
        if (!req.ffmpeg.isEmpty()) {
            auto noFinal = req;
            noFinal.outputDirectory = temp.filePath("no-final");
            const auto still = temp.filePath("ordinary.png");
            QImage canvas(64, 64, QImage::Format_RGB32);
            canvas.fill(Qt::blue);
            QVERIFY(canvas.save(still));
            for (auto &q : noFinal.document.questions)
                if (!q.allThatApply())
                    q.image = still;
            const auto rejected = studio::buildPack(noFinal);
            QVERIFY2(rejected.error.contains("Do finału"), qPrintable(rejected.error));

            Entries media;
            media << qMakePair(QString("Global/Audio/MUSIC/STREAMED/BQC-RoundBumper.rsf"),
                               encodeStreamedMusicPcm(QByteArray(48000, '\0')))
                  << qMakePair(QString("ENG/AUDIO/COMMENTARY/ONDEMAND/90239450000.rsf"), silentSpeech());
            const auto model = syntheticMovieTemplate();
            Archive stock(req.templatePath);
            Entries files;
            for (const auto &path : stock.entries.keys())
                files << qMakePair(path, stock.read(path));
            files << qMakePair(QString("ENG/QUESTIONASSETS/VIDEO/1000001.sdi"), model);
            req.templatePath = temp.filePath("with-video.pak");
            writeArchive(req.templatePath, files);
            const auto syntheticClip = temp.filePath("wall.mpg");
            runMedia(req.ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "color=white:s=1280x368:r=30000/1001",
                                  "-frames:v", "300", "-c:v", "mpeg1video", "-f", "mpeg", syntheticClip}, nullptr);
            auto syntheticSdi = model.left(2048);
            syntheticSdi += bytes(syntheticClip);
            patch(syntheticSdi, 16, 1280, 4, true);
            patch(syntheticSdi, 48, syntheticSdi.size(), 4, true);
            patch(syntheticSdi, 52, 300, 4, true);
            syntheticSdi.replace(56, 8, QByteArray(8, 0));
            for (int i = 0; i < 300; ++i)
                patch(syntheticSdi, 80 + 4 * i, 2048, 4, true);
            patch(syntheticSdi, 76, crc32(syntheticSdi.left(76)) ^ 0xffffffffu ^ 0xfabcdef7u, 4, true);
            for (const auto *theme : {"Default", "Knowledge", "Lifestyle", "music", "sports", "TVCinema"})
                media << qMakePair(QString("ENG/VIDEO/BQC-RB_%1_ATA.sdi").arg(theme), syntheticSdi);
            media << qMakePair(QString("Global/Audio/MUSIC/STREAMED/BQC-BL_ATA.rsf"), QByteArray("music"))
                  << qMakePair(QString("Global/Audio/MUSIC/STREAMED/BQC-BL_ATA_Clock.rsf"), QByteArray("clock"));
            const auto other = QStringLiteral("ENG/VIDEO/BQC-RB_Default_PS.sdi");
            const auto langPak = temp.filePath("ENG.PAK");
            auto allMedia = media;
            allMedia << qMakePair(other, QByteArray("other"));
            writeArchive(langPak, allMedia);
            req.quizTvSource = temp.filePath("quiztv.iso");
            QVERIFY(write(req.quizTvSource, isoImage({{"PS3_GAME/USRDIR/GAME/ENG.PAK", bytes(langPak)}})));
            req.includeQuizTvRoundMedia = true;
            req.outputDirectory = temp.filePath("with-media");
            const auto withMedia = studio::buildPack(req);
            QVERIFY2(withMedia.ok(), qPrintable(withMedia.error));
            QCOMPARE(withMedia.quizTvRoundMediaFiles, 10);
            QVERIFY(!Archive(withMedia.path).entries.contains("ENG/VIDEO/BQC-MX_Default_ATA.sdi"));
            Archive dlc(deployMedia(withMedia.path));
            QVERIFY(!dlc.entries.contains(other));
            const auto intro = dlc.read("ENG/VIDEO/BQC-MX_Default_ATA.sdi");
            validateSdi(intro);
            QCOMPARE(u32(intro, 8, true), 2u);
            QVERIFY(isMovieTemplate(intro));
            const auto movie = temp.filePath("intro.sdi");
            const auto gray = temp.filePath("frame.gray");
            QVERIFY(write(movie, intro));
            runMedia(req.ffmpeg, {"-v", "error", "-i", movie, "-frames:v", "1", "-pix_fmt", "gray",
                                  "-f", "rawvideo", gray}, nullptr);
            const auto frame = bytes(gray);
            QCOMPARE(frame.size(), 640 * 368);
            for (int y : {0, 90, 94, 274, 278, 367})
                QCOMPARE(quint8(frame.at(y * 640 + 320)) > 128, y >= 92 && y < 276);
            QVERIFY(!dlc.entries.contains("ENG/VIDEO/BQC-MX_Default_PS.sdi"));
            const QString wrapper = "ENG/SCRIPTS/buzzallthatapplyroundstart.clu";
            QVERIFY(!archive.read(wrapper).contains("buzz.quiz-tv.media"));
            QVERIFY(dlc.read(wrapper).contains("IncludeScript('@buzz-port/mod','buzz.quiz-tv.media')"));

            QVERIFY(dlc.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu").contains("'BQC-BL_ATA'"));
            for (const auto &entry : media)
                QCOMPARE(dlc.read(entry.first), entry.second);

            // US English disc recordings go into the template's ENG slot.
            auto regional = req;
            regional.document.language = "en-US";
            for (auto &q : regional.document.questions)
                q.language = "en-US";
            auto usMedia = media;
            for (auto &entry : usMedia)
                if (entry.first.startsWith("ENG/"))
                    entry.first.replace(0, 3, "USA");
            const auto usPak = temp.filePath("USA.PAK");
            writeArchive(usPak, usMedia);
            regional.quizTvSource = temp.filePath("regional.iso");
            QVERIFY(write(regional.quizTvSource, isoImage({{"PS3_GAME/USRDIR/GAME/USA.PAK", bytes(usPak)}})));
            regional.outputDirectory = temp.filePath("us-media");
            const auto built = studio::buildPack(regional);
            QVERIFY2(built.ok(), qPrintable(built.error));
            Archive us(deployMedia(built.path));
            for (const auto &entry : media)
                QCOMPARE(us.read(entry.first), entry.second);
            regional.document.language = "fr";
            for (auto &q : regional.document.questions)
                q.language = "fr";
            QVERIFY(studio::buildPack(regional).error.contains("no Quiz TV recording for fr"));
        }

        // Only a Quiz World template is needed for picture answers.
        auto pictures = request(temp.path());
        auto picture = pictures.document.questions.first();
        picture.id = "picture-answers";
        QImage canvas(64, 64, QImage::Format_RGB32);
        const QList<QColor> palette{Qt::red, Qt::green, Qt::blue, Qt::yellow};
        picture.setCorrectAnswers(1 << 3); // Test reordering as well as encoding.
        for (const auto &colour : palette) {
            const auto path = temp.filePath(colour.name().mid(1) + ".png");
            canvas.fill(colour);
            QVERIFY(canvas.save(path));
            picture.answerImages << path;
        }
        pictures.document.questions << picture;
        if (!pictures.ffmpeg.isEmpty()) {

            pictures.outputDirectory = temp.filePath("pictures");
            const auto ok = studio::buildPack(pictures);
            QVERIFY2(ok.ok(), qPrintable(ok.error));
            Archive pack(ok.path);
            const auto pictureType = pack.read("ENG/SCRIPTS/GENERATED/buzzroundtypes.clu");
            QVERIFY(pictureType.contains("'802442209', 8, 0, 2, 0, 2, 1, 3)"));
            const auto sheet = pack.read("ENG/QUESTIONASSETS/VIDEO/pics002.sdi");
            QCOMPARE(u32(sheet, 52, true), quint32(6 + PictureTailFrames)); // placeholder, overview, answers A-D, decoder flush
            const auto mpeg = temp.filePath("answer-sheet.mpg"), rgb = temp.filePath("answer-sheet.rgb");
            QVERIFY(write(mpeg, sheet.mid(2048))); // SDI header followed by the MPEG program stream
            try {
                const QStringList input{"-v", "error", "-y", "-f", "mpeg", "-i", mpeg, "-map", "0:v:0"};
                const QStringList output{"-pix_fmt", "rgb24", "-f", "rawvideo", rgb};
                try {
                    runMedia(pictures.ffmpeg, input + QStringList{"-fps_mode", "passthrough"} + output, nullptr);
                } catch (const std::exception &e) {
                    if (!QByteArray(e.what()).contains("Unrecognized option 'fps_mode'"))
                        throw;
                    runMedia(pictures.ffmpeg, input + QStringList{"-vsync", "0"} + output, nullptr);
                }
            } catch (const std::exception &e) {
                QFAIL(e.what());
            }
            const auto decoded = bytes(rgb);
            constexpr int width = 640, height = 368;
            QCOMPARE(decoded.size(), (6 + PictureTailFrames) * width * height * 3);
            const auto matches = [&](int frame, int x, int y, const QColor &colour) {
                const int off = ((frame * height + y) * width + x) * 3;
                return std::abs(int(quint8(decoded[off])) - colour.red()) < 24 &&
                       std::abs(int(quint8(decoded[off+1])) - colour.green()) < 24 &&
                       std::abs(int(quint8(decoded[off+2])) - colour.blue()) < 24;
            };
            const auto order = picture.writtenAnswerOrder();
            for (int i = 0; i < 4; ++i) {
                QVERIFY(matches(1, 160 + 320*(i%2), 92 + 184*(i/2), palette[order[i]]));
                QVERIFY(matches(2+i, width/2, height/2, palette[order[i]]));
            }
            QVERIFY(!pack.entries.contains("ENG/SCRIPTS/buzzqtvpointstealerround.clu"));
            QVERIFY(pack.read("ENG/SCRIPTS/buzzpointstealerroundstart.clu").contains("BuzzStartRound('PointStealer'"));
            const auto metadata = studio::importBuzz(ok.path, "en", false);
            QVERIFY2(metadata.ok(), qPrintable(metadata.error));
            auto qs = metadata.document.questions;
            const auto pic = std::find_if(qs.begin(), qs.end(), [](const auto &q) { return q.pictureAnswers(); });
            QVERIFY(pic != qs.end());
            QVERIFY(pic->hasUnresolvedVisualMedia());
            QVector<studio::Question> pending{*pic};
            QStringList recoveryWarnings;
            QCOMPARE(studio::recoverBuzzPictures(pending, pictures.ffmpeg, recoveryWarnings, nullptr), 1);
            QVERIFY(!pending.first().hasUnresolvedVisualMedia());
            for (int a = 0; a < 4; ++a) {
                const QImage recovered(pending.first().answerImages[a]);
                QVERIFY(!recovered.isNull());
                const auto actual = recovered.pixelColor(recovered.width()/2, recovered.height()/2);
                const auto expected = palette[order[a]];
                QVERIFY(std::abs(actual.red()-expected.red()) < 24 && std::abs(actual.green()-expected.green()) < 24 &&
                        std::abs(actual.blue()-expected.blue()) < 24);
            }

        }
    }
    void recoversMusicFromQuizWorldIsoAndBuildsItSeparatelyFromNarration() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto header = QByteArray::fromHex("06000200bb800006000001800000030000000180000003000102000000000000");
        const auto first = QByteArray(384, 'a'), second = QByteArray(384, 'b');
        const auto clip = (header + first).leftJustified(65536, '\0') +
                          (header + second).leftJustified(65536, '\0');
        const auto speech = bytes(fixture("atrac-reference.rsf"));
        QVERIFY(!speech.isEmpty());
        const QStringList answers{"One", "Two", "Three", "Four"};
        const auto round = writeRound("q_music", "ENG", 100, 1, 1,
            {{1, 42, "Which song is this?", {}, answers, 2, 235, 237, 0, 0, FirstMusicAsset},
             {2, 42, "Which record is this?", {}, answers, 2, 235, 237, 0, 0, FirstMusicAsset},
             {3, 42, "Which band is this?", {}, answers, 2, 235, 237, 0, 0, FirstMusicAsset + 1}});
        const auto pack = temp.filePath("ENGPACK0100.PAK");
        writeArchive(pack, {{"ENG/ROUNDS/q_music.qak", round.little}, {"ENG/ROUNDS/q_music.hdr", round.header},
                            {"ENG/ROUNDS/q_music.hst", round.stream},
                            {"ENG/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/6000000042.rsf", speech},
                            {musicEntry("ENG", FirstMusicAsset), clip}});
        const auto iso = temp.filePath("Quiz World.iso");
        QVERIFY(write(iso, isoImage({{"PS3_GAME/USRDIR/PACK0100/ENGPACK0100.PAK", bytes(pack)}})));
        auto imported = studio::ps3::importPs3(iso, "en");
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QCOMPARE(imported.document.questions.size(), 3);
        QCOMPARE(bytes(imported.document.questions[0].music), clip);
        QCOMPARE(imported.document.questions[1].music, imported.document.questions[0].music);
        QVERIFY(imported.document.questions[2].hasUnresolvedMusic());
        const auto metadataOnly = studio::ps3::importPs3(iso, "en", false);
        QVERIFY2(metadataOnly.ok(), qPrintable(metadataOnly.error));
        QVERIFY(metadataOnly.document.questions[0].hasUnresolvedMusic());
        for (auto &q : imported.document.questions) {
            q.music.clear();
            q.translations["en"] = q.localized();
        }
        auto oldVariant = imported.document.questions[1].localized();
        oldVariant["source_media"] = QJsonArray{QJsonObject{{"type", 1}, {"asset", FirstMusicAsset}}};
        imported.document.questions[1].translations["en"] = oldVariant;
        for (const auto &q : imported.document.questions) {
            QVERIFY(q.hasUnresolvedMusic());
            QVERIFY(!q.hasUnresolvedVisualMedia());
            QVERIFY(studio::hasBuzzSourceMusic(q));
        }

        QStringList warnings;
        studio::recoverBuzzMusic(imported.document.questions, warnings);
        QCOMPARE(warnings.size(), 1);
        const auto &questions = imported.document.questions;
        QCOMPARE(bytes(questions[0].music), clip);
        const auto musicWave = previewAudioWave(questions[0].music);
        QCOMPARE(u16(musicWave, 22), 2);
        QCOMPARE(musicWave.mid(60), first + second);
        QCOMPARE(questions[0].music, questions[1].music);
        QCOMPARE(bytes(questions[0].speech), speech);
        QCOMPARE(previewAudioWave(questions[0].speech).mid(60), speech.mid(32));
        QVERIFY(questions[0].problems().isEmpty());
        QVERIFY(questions[2].hasUnresolvedMusic());
        QCOMPARE(questions[2].problems(), QStringList{QString::fromUtf8("Brakuje klipu muzycznego do pytania.")});

        const auto project = temp.filePath("Music.buzzproject");
        QVERIFY(studio::exportProjectArchive(imported.document, project).ok());
        const auto reopened = studio::openProjectArchive(project);
        QVERIFY2(reopened.ok(), qPrintable(reopened.error));
        QCOMPARE(bytes(reopened.document.questions[0].music), clip);

        auto req = request(temp.path());
        req.document = reopened.document;
        req.skipInvalid = true;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.questions, 2);
        QCOMPARE(built.excluded.size(), 1);
        QCOMPARE(built.excluded[0].toMap()["reason"].toString(), questions[2].problems().first());
        const auto builtPack = studio::importBuzz(built.path, "en");
        QVERIFY2(builtPack.ok(), qPrintable(builtPack.error));
        Archive archive(built.path);
        const QJsonValue asset = builtPack.document.questions[0].sourceMusic()["asset"];
        QVERIFY(asset.isDouble());
        QCOMPARE(archive.read(QString("ENG/QUESTIONASSETS/MUSIC/STREAMED/1%1.rsf").arg(asset.toInteger(), 6, 10, QLatin1Char('0'))),
                 clip);
        QCOMPARE(builtPack.document.questions[1].sourceMusic()["asset"], asset);
        QCOMPARE(bytes(builtPack.document.questions[0].speech), speech);
    }
    void encodesStereoMusicForQuizWorld() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        constexpr int samples = 48000 * 4;
        QByteArray pcm(samples * 4, '\0');
        for (int i = 0; i < samples; ++i) {
            const auto left = qint16(i % 100 < 50 ? 5000 : -5000);
            const auto right = qint16(i % 60 < 30 ? 3500 : -3500);
            qToLittleEndian(left, pcm.data() + i * 4);
            qToLittleEndian(right, pcm.data() + i * 4 + 2);
        }
        const auto clip = encodeStreamedMusicPcm(pcm);
        QCOMPARE(clip.size(), 2 * 65536);
        QVERIFY(isStreamedMusic(clip));
        QCOMPARE(u16(clip, 6, true), 2);
        const auto name = temp.filePath("music.rsf");
        QVERIFY(write(name, clip));
        const auto wave = previewAudioWave(name);
        QCOMPARE(u16(wave, 22), 2);
        QCOMPARE(u32(wave, 24), 48000u);
        QCOMPARE(wave.size(), 60 + u32(clip, 20, true));
    }
    void selectedLanguageControlsPrefixAndSkipsMissingTranslations() {
        QTemporaryDir temp;
        auto req = request(temp.path());
        req.document.switchLanguage("pl");
        auto &q = req.document.questions[0];
        q.text = QString::fromUtf8("Która litera jest pierwsza?");
        q.answers = QStringList{"B", "C", "D", "A"};
        q.correct = 3;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.questions, 1);
        QCOMPARE(built.skipped, 1);
        QCOMPARE(built.language, QString("POL"));
        QVERIFY(built.path.endsWith("POLPACK0103.edat"));
        const auto parsed = studio::importBuzz(built.path, "pl", false);
        QVERIFY(parsed.ok());
        QCOMPARE(parsed.document.questions[0].text, q.text);
        QCOMPARE(parsed.document.questions[0].answers[0], QString("A"));
        req.document.switchLanguage("fr");
        const auto missing = studio::buildPack(req);
        QVERIFY(!missing.ok());
        QVERIFY(missing.path.isEmpty());
    }
    void roundTripsNarrationForTheRightQuestionAndLanguage() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        const auto pcm = bytes(fixture("atrac-input.pcm"));
        QVERIFY(!pcm.isEmpty());
        int recording = 0;
        for (const QString &language : {QString("en"), QString("pl"), QString("hu")}) {
            req.document.switchLanguage(language);
            QMap<QString, QByteArray> expected;
            for (auto &q : req.document.questions) {
                q.text = (language == "hu" ? QString("Melyik az első? ") : language + ' ') + q.id;
                q.answers = language == "hu" ? QStringList{"Tűz", "Víz", "Föld", "Levegő"}
                                             : QStringList{"A", "B", "C", "D"};
                q.correct = 0;
                q.speech = temp.filePath(QString::number(++recording) + ".rsf");
                const auto audio = encodeAtracPcm(pcm.repeated(recording));
                QVERIFY(write(q.speech, audio));
                expected.insert(q.text, audio);
            }
            const auto built = studio::buildPack(req);
            QVERIFY2(built.ok(), qPrintable(built.error));
            const auto slot = language == "hu" ? QString("en") : language;
            QCOMPARE(studio::templateLanguageSlot(req.templatePath, language), slot == "pl" ? "POL" : "ENG");
            if (language == "hu")
                QVERIFY(built.path.endsWith("ENGPACK0103.edat"));
            const auto imported = studio::importBuzz(built.path, slot);
            QVERIFY2(imported.ok(), qPrintable(imported.error));
            QCOMPARE(imported.document.questions.size(), expected.size());
            for (const auto &q : imported.document.questions) {
                QVERIFY(expected.contains(q.text));
                if (language == "hu")
                    QCOMPARE(q.answers, QStringList({"Tűz", "Víz", "Föld", "Levegő"}));
                QVERIFY(!q.speech.isEmpty());
                QCOMPARE(bytes(q.speech), expected.value(q.text));
            }
        }
    }
    void customCategoriesAreNamedPerLanguageAndTravelWithTheProject() {
        QTemporaryDir temp;
        auto req = request(temp.path());
        auto &doc = req.document;
        doc.categories = {{10001, 0, QJsonObject{{"en", "Harry Potter"}, {"pl", "Harry Potter"}}},
                          {10002, 10001, QJsonObject{{"en", "Spells"}, {"pl", QString::fromUtf8("Zaklęcia")}}}};
        doc.questions[0].subjectId = 10001;
        doc.questions[0].categoryId = 10002;
        doc.title = "Wizarding quiz";
        doc.refreshCategoryNames();
        QCOMPARE(doc.questions[0].category, QString("Harry Potter"));
        // The project keeps the categories and one title per language.
        auto saved = studio::parseJson(studio::serialize(doc));
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        QVERIFY(saved.document.categories == doc.categories);
        saved.document.switchLanguage("pl");
        QCOMPARE(saved.document.title, QString("Wizarding quiz"));
        saved.document.title = QString::fromUtf8("Quiz czarodziejów");
        QCOMPARE(saved.document.questions[0].category, QString("Harry Potter"));
        auto reloaded = studio::parseJson(studio::serialize(saved.document), {}, "en").document;
        QCOMPARE(reloaded.title, QString("Wizarding quiz"));
        reloaded.switchLanguage("pl");
        QCOMPARE(reloaded.title, QString::fromUtf8("Quiz czarodziejów"));
        QVERIFY_EXCEPTION_THROWN(studio::serialize(doc, {}, true), std::runtime_error);

        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.rounds, 2);
        QCOMPARE(built.categories, 4);
        Archive archive(built.path);
        QMap<QString, studio::pack::Category> byKey;
        for (const auto &c : studio::pack::readCategories(
                 archive.read("ENG/SCRIPTS/GENERATED/questioncategories.clu")))
            byKey[c.key] = c;
        QVERIFY(byKey.contains("CAT_PK103_OWN1"));
        QVERIFY(byKey.contains("CAT_PK103_OWN2"));
        QCOMPARE(byKey["CAT_PK103_OWN1"].name, QString("p103_OwnA"));
        QCOMPARE(byKey["CAT_PK103_OWN2"].parent, byKey["CAT_PK103_OWN1"].id);
        QVERIFY(archive.entries.contains("ENG/ROUNDS/p103_owna.qak"));
        // The game shows the names from NAMEDTEXT; reading the pack back resolves them too.
        const auto imported = studio::importBuzz(built.path, "en", false);
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        bool found = false;
        for (const auto &q : imported.document.questions)
            if (q.text == doc.questions[0].text) {
                found = true;
                QCOMPARE(q.category, QString("Harry Potter"));
            }
        QVERIFY(found);

        // A language without a category name stops that language's build.
        req.document.categories[1].names.remove("pl");
        req.document.switchLanguage("pl");
        req.document.questions[0].text = QString::fromUtf8("Które zaklęcie otwiera zamki?");
        req.document.questions[0].answers = QStringList{"Alohomora", "Lumos", "Accio", "Nox"};
        const auto missing = studio::buildPack(req);
        QVERIFY(!missing.ok());
        QVERIFY2(missing.error.contains(studio::languageName("pl")), qPrintable(missing.error));
    }
    void buildsAnImportedCategoryWithoutManualMappingOrTranslation() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        req.document.questions.resize(1);
        auto &question = req.document.questions.first();
        question.source = "Knowledge Is Power";
        question.subjectId = question.categoryId = 0;
        question.extra["source_category_path"] = QJsonArray{"Experience", "Science", "General Science"};
        QStringList warnings;
        QCOMPARE(studio::retainGameCategories(req.document, 0, "pl", warnings), 1);
        QVERIFY(warnings.isEmpty());
        QCOMPARE(req.document.categories.size(), 2);
        const int subject = question.subjectId;
        QCOMPARE(question.category, QString("Experience"));
        QCOMPARE(req.document.customCategory(question.categoryId)->name("en"), QString("Science / General Science"));
        const auto saved = studio::parseJson(studio::serialize(req.document));
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        QVERIFY(saved.document.categories == req.document.categories);
        req.document = saved.document;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto reopened = studio::importBuzz(built.path, "en", false);
        QVERIFY2(reopened.ok(), qPrintable(reopened.error));
        QCOMPARE(reopened.document.questions.first().sourceCategoryPath(),
                 QStringList({"Experience", "Science / General Science"}));

        auto other = req.document.questions.first();
        other.id = "another";
        other.extra.remove("category_override");
        req.document.questions << other;
        QCOMPARE(studio::retainGameCategories(req.document, 1, "en", warnings), 1);
        QCOMPARE(req.document.categories.size(), 2);
        QCOMPARE(req.document.questions.last().subjectId, subject);
    }
    void largePackRespectsRegistryBoundary() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        const auto model = req.document.questions.first();
        req.document.questions.clear();
        for (int s = 0; s < 10; ++s)
            for (int c = 0; c < (s == 0 ? 48 : 49); ++c) { // 10 subjects and 489 subcategories
                auto q = model;
                q.id = QString("q%1_%2").arg(s).arg(c);
                q.text = QString("Question %1 %2?").arg(s).arg(c);
                q.source = "Knowledge Is Power";
                q.subjectId = q.categoryId = 0;
                q.extra["source_category_path"] =
                    QJsonArray{QString("Subject %1").arg(QChar('A' + s)), QString("Topic %1").arg(c)};
                req.document.questions << q;
            }
        QStringList warnings;
        studio::retainGameCategories(req.document, 0, "en", warnings);
        QCOMPARE(req.document.categories.size(), 499);
        studio::RoundPlans plans;
        int perCategory = 0;
        for (const auto &mode : {QString("1p"), QString("4p"), QString("8p")}) {
            for (const auto &type : studio::roundTypesForMode(mode)) {
                plans[mode].append({type});
                ++perCategory;
            }
        }
        req.document.setRoundPlans(plans);
        req.categoryBase = 500;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto saved = studio::parseJson(studio::serialize(req.document));
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        Archive archive(built.path);
        relocation::Mapping mapping{103, 104, {}, {}};
        for (unsigned i = 500; i < 999; ++i)
            mapping.cats[i] = i + 1;
        const auto script = archive.read("ENG/SCRIPTS/GENERATED/roundsetup.clu");
        const auto moved = mapping.script(script.toStdString());
        const auto roundIds = [](const std::string &data) {
            QVector<int> ids;
            relocation::Chunk(data).arguments([&](std::string_view fn, unsigned arg, float value) {
                if (fn == "AddRoundNew" && arg == 1)
                    ids.append(int(value));
                return value;
            });
            return ids;
        };
        const auto before = roundIds(script.toStdString());
        const auto after = roundIds(moved);
        QCOMPARE(before.size(), 499 * perCategory);
        QCOMPARE(after.size(), before.size());
        QCOMPARE(QSet<int>(after.begin(), after.end()).size(), after.size());
        for (int i = 0; i < before.size(); ++i) {
            // First 700 slots move with the pack. Other slots move with the category.
            QCOMPARE(after[i], before[i] + (i < 700 ? 1000 : 32));
        }
        req.categoryBase = 502;
        QVERIFY(!studio::buildPack(req).ok());
        req.document.categories.append({50000, 0, QJsonObject{{"en", "Extra"}}});
        QVERIFY(!studio::parseJson(studio::serialize(req.document)).ok());
    }
    void mergingProjectsReusesCategoriesWithTheSameNames() {
        studio::Document into;
        into.categories = {{10001, 0, QJsonObject{{"pl", "Święta"}}}, {10002, 10001, QJsonObject{{"pl", "Kolędy"}}}};
        const QVector<studio::CustomCategory> incoming{{10001, 0, QJsonObject{{"pl", "Święta"}}},
                                                       {10005, 10001, QJsonObject{{"pl", "Potrawy"}}},
                                                       {10002, 0, QJsonObject{{"pl", "Harry Potter"}}}};
        const auto remap = studio::mergeCustomCategories(into, incoming);
        QCOMPARE(remap[10001], 10001);
        QCOMPARE(into.categories.size(), 4);
        QCOMPARE(into.customCategory(remap[10005])->parent, 10001);
        QVERIFY(remap[10002] != 10002);
        QCOMPARE(into.customCategory(remap[10002])->name("pl"), QString("Harry Potter"));
    }
    void failedOrCancelledBuildPreservesPreviousOutput() {
        QTemporaryDir temp;
        auto req = request(temp.path());
        const auto first = studio::buildPack(req);
        QVERIFY(first.ok());
        const auto original = bytes(first.path);
        req.document.questions[0].image = temp.filePath("missing.png");
        QVERIFY(!studio::buildPack(req).ok());
        QCOMPARE(bytes(first.path), original);
        req.document.questions[0].image.clear();
        req.document.questions[0].text = "Changed question";
        std::atomic_bool cancel{false};
        const auto cancelled = studio::buildPack(
            req,
            [&](int percent, const QString &) {
                if (percent >= 75)
                    cancel.store(true);
            },
            &cancel);
        QVERIFY(cancelled.cancelled);
        QCOMPARE(bytes(first.path), original);
        req.categoryBase = 999;
        QVERIFY(!studio::buildPack(req).ok());
        QCOMPARE(bytes(first.path), original);
    }
    void partialBuildReportsBadQuestionsAndPreservesTheLastPackWhenNoneAreReady() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        req.skipInvalid = true;
        const auto valid = req.document.questions[0];
        req.document.questions = {valid};
        auto append = [&](const QString &id) -> studio::Question & {
            auto bad = valid;
            bad.id = id;
            req.document.questions << bad;
            return req.document.questions.last();
        };
        append("incomplete").answers[0].clear();
        append("unsupported-text").text += QString::fromUcs4(U"\U0001F642");
        append("missing-category").categoryId = 0;
        append("missing-image").image = temp.filePath("missing.png");
        const auto badSpeech = temp.filePath("invalid.rsf");
        QVERIFY(write(badSpeech, "invalid RSF"));
        append("broken-recording").speech = badSpeech;
        auto &missingTranslation = append("no-language");
        missingTranslation.switchLanguage("fr");
        missingTranslation.translations.remove("en");
        missingTranslation.sharedMedia["image"] = temp.filePath("shared.png");
        auto &regional = append("not-for-this-language");
        regional.includedLanguages = {"pl"};
        regional.image = temp.filePath("also-missing.png");

        const auto readiness = studio::checkBuildReadiness(req.document);
        QCOMPARE(readiness.ready, 2); // The invalid RSF is detected when build reads the file.
        QCOMPARE(readiness.issues.size(), 4);
        for (const auto &issue : readiness.issues)
            QVERIFY(!issue.id.isEmpty() && !issue.reason.isEmpty());
        QCOMPARE(readiness.missingLanguage, 1);
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.questions, 1);
        QCOMPARE(built.skipped, 1);
        QCOMPARE(built.excluded.size(), 5);
        for (const auto &entry : built.excluded) {
            const auto row = entry.toMap();
            QVERIFY(!row["id"].toString().isEmpty());
            QVERIFY(!row["reason"].toString().isEmpty());
        }
        QCOMPARE(built.excluded.last().toMap()["id"].toString(), QString("broken-recording"));
        const auto reopened = studio::importBuzz(built.path, "en", false);
        QVERIFY2(reopened.ok(), qPrintable(reopened.error));
        QCOMPARE(reopened.document.questions.size(), 1);
        QCOMPARE(reopened.document.questions[0].text, valid.text);
        const auto previous = bytes(built.path);

        req.document.questions.removeFirst();
        const auto empty = studio::buildPack(req);
        QVERIFY(!empty.ok());
        QVERIFY(empty.path.isEmpty());
        QCOMPARE(empty.excluded.size(), 5);
        QCOMPARE(bytes(built.path), previous);

        req.document.questions = {valid};
        const auto wave = temp.filePath("voice.wav");
        QVERIFY(write(wave, "invalid WAV"));
        append("requires-ffmpeg").speech = wave;
        req.ffmpeg = temp.filePath("missing-ffmpeg");
        const auto missingTool = studio::buildPack(req);
        QVERIFY(!missingTool.ok());
        QVERIFY(missingTool.excluded.isEmpty());
        QCOMPARE(bytes(built.path), previous);
    }
    void installationMakesBackupAndRejectsCategoryCollisions() {
        QTemporaryDir temp;
        auto req = request(temp.filePath("out"));
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        auto installed = studio::installPack(built.path, runtime, "BCES00647");
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        QCOMPARE(bytes(installed.installedPath), bytes(built.path));
        QVERIFY(installed.backupPath.isEmpty());
        QVERIFY(write(installed.installedPath, "previous version"));
        const auto occupied = studio::installPack(built.path, runtime, "BCES00647", {}, nullptr, false);
        QVERIFY(!occupied.ok());
        QVERIFY(occupied.backupPath.isEmpty());
        QCOMPARE(bytes(installed.installedPath), QByteArray("previous version"));
        installed = studio::installPack(built.path, runtime, "BCES00647");
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        QCOMPARE(bytes(installed.backupPath), QByteArray("previous version"));
        QCOMPARE(bytes(installed.installedPath), bytes(built.path));
        req.number = 104;
        const auto other = studio::buildPack(req);
        QVERIFY(other.ok());
        const auto collision = studio::installPack(other.path, runtime, "BCES00647");
        QVERIFY(!collision.ok());
        QVERIFY(!QFileInfo::exists(runtime + "/dev_hdd0/game/BCES00647/USRDIR/PACK0104"));
        req.categoryBase = 800;
        req.runtimeRoot = runtime;
        req.install = true;
        const auto combined = studio::buildPack(req);
        QVERIFY2(combined.ok(), qPrintable(combined.error));
        QVERIFY(!combined.installedPath.isEmpty());
        QVERIFY(combined.backupPath.isEmpty());
        QCOMPARE(bytes(installed.installedPath), bytes(built.path));
        QVERIFY(!studio::installPack(built.path, runtime, "../../escape").ok());
    }
    void removesOneLanguageAndRestoresItFromItsBackup() {
        QTemporaryDir temp;
        auto req = request(temp.filePath("out"));
        req.runtimeRoot = temp.filePath("runtime");
        req.install = true;
        QVERIFY(QDir().mkpath(req.runtimeRoot + "/dev_hdd0"));
        const auto english = studio::buildPack(req);
        QVERIFY2(english.ok(), qPrintable(english.error));
        const auto otherLanguage = QFileInfo(english.installedPath).dir().filePath("POLPACK0103.edat");
        QVERIFY(write(otherLanguage, "other language data"));
        const auto packs = studio::installedPacks(req.runtimeRoot, req.titleId);
        QVERIFY2(packs.error.isEmpty(), qPrintable(packs.error));
        QCOMPARE(packs.packs.size(), 2);
        QCOMPARE(packs.packs[0].title, req.document.title);
        QCOMPARE(packs.packs[0].language, QString("ENG"));
        QVERIFY(packs.packs[0].removalError.isEmpty());
        QVERIFY(packs.packs[0].verificationIssues.isEmpty());
        QVERIFY(!packs.packs[1].removalError.isEmpty());
        QVERIFY(!packs.packs[1].verificationIssues.isEmpty());

        QString error;
        QVERIFY(studio::removeInstalledPack(req.runtimeRoot, req.titleId, "POLPACK0103.edat", &error).isEmpty());
        QVERIFY(!error.isEmpty());
        error.clear();
        const auto backup = studio::removeInstalledPack(req.runtimeRoot, req.titleId, "ENGPACK0103.edat", &error);
        QVERIFY2(!backup.isEmpty(), qPrintable(error));
        QVERIFY(backup.contains("/pack-backups/BCES00647/PACK0103/removed-"));
        QCOMPARE(QFileInfo(backup).fileName(), QString("ENGPACK0103.edat"));
        QVERIFY(!QFileInfo::exists(english.installedPath));
        QCOMPARE(bytes(backup), bytes(english.path));
        QCOMPARE(bytes(otherLanguage), QByteArray("other language data"));
        QCOMPARE(studio::installedPacks(req.runtimeRoot, req.titleId).packs.size(), 1);
        const auto restored = studio::installPack(backup, req.runtimeRoot, req.titleId);
        QVERIFY2(restored.ok(), qPrintable(restored.error));
        QCOMPARE(bytes(restored.installedPath), bytes(backup));
    }
    void verifiesInstalledPackPathsAndDuplicateInternalNumbers() {
        QTemporaryDir temp;
        auto req = request(temp.filePath("out"));
        req.runtimeRoot = temp.filePath("runtime");
        req.install = true;
        QVERIFY(QDir().mkpath(req.runtimeRoot + "/dev_hdd0"));
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto shared = req.runtimeRoot + "/dev_hdd0/game/BCES00195/USRDIR/PACK0104";
        QVERIFY(QDir().mkpath(shared));
        const auto misplaced = shared + "/POLPACK0105.edat";
        QVERIFY(QFile::copy(built.path, misplaced));
        const auto result = studio::installedPacks(req.runtimeRoot, req.titleId);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.packs.size(), 2);
        for (const auto &pack : result.packs) {
            QCOMPARE(pack.number, 103);
            QCOMPARE(pack.language, QString("ENG"));
            QVERIFY(!pack.verificationIssues.isEmpty());
            QVERIFY(pack.verificationIssues.last().contains("103"));
            if (pack.titleId == "BCES00195") {
                QCOMPARE(pack.verificationIssues.size(), 2);
                QVERIFY(pack.verificationIssues.first().contains("PACK0103/ENGPACK0103.edat"));
                QVERIFY(!pack.removalError.isEmpty());
            } else {
                QCOMPARE(pack.verificationIssues.size(), 1);
                QVERIFY(pack.removalError.isEmpty());
            }
        }

        QVERIFY(QFile::remove(misplaced));
        Entries entries;
        {
            Archive archive(built.installedPath);
            for (const auto &entry : archive.entries.keys()) {
                const auto data = entry.endsWith("/addpackinfo.clu")
                    ? script({Call{{"AddPackInfo"}, {104, "PACK0104", "Title", "Description", "1p", "4p", "8p"}}})
                    : archive.read(entry);
                entries << qMakePair(entry, data);
            }
        }
        writeArchive(built.installedPath, entries);
        const auto inconsistent = studio::installedPacks(req.runtimeRoot, req.titleId);
        QCOMPARE(inconsistent.packs.size(), 1);
        QCOMPARE(inconsistent.packs.first().number, 103);
        QCOMPARE(inconsistent.packs.first().verificationIssues.size(), 1);
        QVERIFY(inconsistent.packs.first().verificationIssues.first().contains("103"));
    }
    void automaticBaseKeepsExplicitPackNumber() {
        QTemporaryDir temp;
        auto req = request(temp.path());
        req.automaticCategoryBase = true;
        req.categoryBase = 0;
        QSet<int> used;
        for (int number : {101, 105, 106, 150, 9999}) {
            req.number = number;
            const auto result = studio::buildPack(req);
            QVERIFY2(result.ok(), qPrintable(result.error));
            QCOMPARE(result.number, number);
            QVERIFY(result.categoryBase >= 500 && result.categoryBase <= 999);
            QVERIFY(!used.contains(result.categoryBase));
            used.insert(result.categoryBase);
        }
        req.automaticCategoryBase = false;
        QVERIFY(!studio::buildPack(req).ok());
    }
    void automaticNumberChecksSavedAndSharedGamePacks() {
        QTemporaryDir temp;
        const auto output = temp.filePath("out");
        const auto runtime = temp.filePath("runtime");
        auto req = request(output);
        req.number = 101;
        req.categoryBase = 600;
        req.namedOutput = true;
        const auto saved = studio::buildPack(req);
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        const auto shared = runtime + "/dev_hdd0/game/BCES00195/USRDIR/PACK0102";
        QVERIFY(QDir().mkpath(shared));
        QVERIFY(write(shared + "/ENGPACK0102.edat", "occupies the shared game slot"));
        QCOMPARE(studio::nextAvailablePackNumber(output, runtime, "BCUS98209", "ENG"), 103);
        QCOMPARE(studio::nextAvailablePackNumber(output, runtime, "BCUS98209", "POL"), 101);
        req.automaticNumber = true;
        QVERIFY(!studio::buildPack(req).ok());
        req.number = studio::nextAvailablePackNumber(output, {}, "BCUS98209", "ENG");
        QCOMPARE(req.number, 102);
        const auto next = studio::buildPack(req);
        QVERIFY2(next.ok(), qPrintable(next.error));
        QVERIFY(next.categoryBase != saved.categoryBase);
        QVERIFY(QFileInfo::exists(saved.path));
    }
    void standaloneStudioFindsPreparedGame_data() {
        QTest::addColumn<QString>("location");
        QTest::newRow("portable") << QStringLiteral("game");
        QTest::newRow("managed") << QStringLiteral("recompdata/game");
        QTest::newRow("launcher override") << QStringLiteral("custom/game");
        QTest::newRow("legacy") << QStringLiteral("build-files/dist");
        QTest::newRow("remembered runtime") << QStringLiteral("elsewhere");
    }
    void standaloneStudioFindsPreparedGame() {
        QFETCH(QString, location);
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto previous = qgetenv("RECOMPLAUNCHER_DATA");
        const auto cleanup = qScopeGuard([previous] {
            if (previous.isNull())
                qunsetenv("RECOMPLAUNCHER_DATA");
            else
                qputenv("RECOMPLAUNCHER_DATA", previous);
            QSettings().remove("build");
        });
        qunsetenv("RECOMPLAUNCHER_DATA");
        QSettings().remove("build");
        const auto bin = temp.filePath("BuzzPrepare/bin");
        QVERIFY(QDir().mkpath(bin));
        const auto runtime = temp.filePath(location + "/runtime");
        const auto disc = runtime + "/disc/PS3_GAME";
        const auto packs = disc + "/USRDIR/PACK0100";
        QVERIFY(QDir().mkpath(packs));
        QVERIFY(write(runtime + "/EBOOT.elf", "elf"));
        QVERIFY(write(disc + "/PARAM.SFO", paramSfo("BCUS98209", "TITLE_ID")));
        QVERIFY(write(packs + "/ENGPACK0100.PAK", "english"));
        QVERIFY(write(packs + "/POLPACK0100.PAK", "polish"));
        if (location == "custom/game")
            qputenv("RECOMPLAUNCHER_DATA", temp.filePath("custom").toLocal8Bit());
        if (location == "elsewhere")
            QSettings().setValue("build/runtimeRoot", runtime);
        const auto values = studio::suggestBuildSettings("pl", bin);
        QCOMPARE(values["runtimeRoot"].toString(), runtime);
        QCOMPARE(values["templatePath"].toString(), packs + "/POLPACK0100.PAK");
        QCOMPARE(values["titleId"].toString(), QString("BCUS98209"));
    }
    void gameFolderFromBuzzSetupSuggestsRuntimeAndInstallsBeforeFirstStart_data() {
        QTest::addColumn<QString>("titleId");
        QTest::newRow("USA") << QStringLiteral("BCUS98209");
        QTest::newRow("Australia") << QStringLiteral("BCES00440");
    }
    void gameFolderFromBuzzSetupSuggestsRuntimeAndInstallsBeforeFirstStart() {
        QFETCH(QString, titleId);
        QTemporaryDir temp;
        // BuzzSetup's dist/runtime before the game's first start: no dev_hdd0 yet.
        const auto game = temp.filePath("dist");
        const auto runtime = game + "/runtime";
        const auto packs = runtime + "/disc/PS3_GAME/USRDIR/PACK0100";
        QVERIFY(QDir().mkpath(packs));
        QVERIFY(write(runtime + "/EBOOT.elf", "elf"));
        QVERIFY(QFile::copy(fixture("build-template.pak"), packs + "/ENGPACK0100.PAK"));
        QVERIFY(QFile::copy(fixture("build-template.pak"), packs + "/POLPACK0100.PAK"));
        QSettings().setValue("build/runtimeRoot", temp.filePath("moved-away"));
        QSettings().setValue("build/templatePath", temp.filePath("moved-away/POLPACK0100.PAK"));
        QSettings().setValue("build/titleId", "BCES00647");
        studio::setGameDirectory(game);
        QCOMPARE(studio::suggestBuildSettings("en")["titleId"].toString(), QString("BCES00647"));
        const auto sfo = runtime + "/disc/PS3_GAME/PARAM.SFO";
        QVERIFY(write(sfo, paramSfo("BLUS00000", "TITLE_ID")));
        QCOMPARE(studio::suggestBuildSettings("en")["titleId"].toString(), QString("BCES00647"));
        QVERIFY(write(sfo, paramSfo(titleId, "TITLE_ID")));
        const auto english = studio::suggestBuildSettings("en");
        QCOMPARE(english["titleId"].toString(), titleId);
        QCOMPARE(QFileInfo(english["runtimeRoot"].toString()).canonicalFilePath(),
                 QFileInfo(runtime).canonicalFilePath());
        QCOMPARE(QFileInfo(english["templatePath"].toString()).fileName(), QString("ENGPACK0100.PAK"));
        QCOMPARE(QFileInfo(studio::suggestBuildSettings("pl")["templatePath"].toString()).fileName(),
                 QString("POLPACK0100.PAK"));
        QCOMPARE(studio::suggestBuildSettings("hu")["templatePath"], english["templatePath"]);
        QVERIFY(QFile::remove(packs + "/ENGPACK0100.PAK"));
        QCOMPARE(QFileInfo(studio::suggestBuildSettings("hu")["templatePath"].toString()).fileName(),
                 QString("POLPACK0100.PAK"));
        studio::setGameDirectory({});
        QSettings().remove("build");
        const auto built = studio::buildPack(request(temp.filePath("out")));
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto installed = studio::installPack(built.path, english["runtimeRoot"].toString(),
                                                   english["titleId"].toString());
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        QVERIFY(installed.installedPath.contains(QStringLiteral("/dev_hdd0/game/%1/USRDIR/PACK0103/").arg(titleId)));
        QVERIFY(!QDir(runtime + "/dev_hdd0/game/BCES00647").exists());
        // A folder that is neither a runtime nor a prepared copy is still refused.
        QVERIFY(QDir().mkpath(temp.filePath("empty")));
        QVERIFY(!studio::installPack(built.path, temp.filePath("empty"), "BCES00647").ok());
        QVERIFY(!QFileInfo::exists(temp.filePath("empty/dev_hdd0")));
    }
    void packNumbersFollowContentAcrossRestarts() {
        using namespace pack_ids;
        const Identity special{"DEU", std::string(64, 'a')}, regular{"DEU", std::string(64, 'b')};
        const Identity other{"DEU", std::string(64, 'c')}, added{"DEU", std::string(64, 'd')};
        const Identity english{"ENG", std::string(64, 'e')};
        std::vector<Request> first{{special, 101}, {regular, 101}, {other, 102}};
        assign(first, {}, {});
        History history;
        for (const auto &req : first)
            remember(history, req.key, req.assigned);
        QCOMPARE(history.at(regular), 103u);
        std::stringstream file;
        file << "broken row\nDEU\t" << added.sha256 << "\t100\n";
        pack_ids::write(file, history);
        const auto saved = read(file);
        QVERIFY(saved == history);
        // A new pack sorts first, and the original pair swap order.
        std::vector<Request> second{{added, 103}, {regular, 101}, {special, 101}, {other, 102}, {english, 103}};
        assign(second, {}, saved);
        QCOMPARE(second[0].assigned, 104u);
        QCOMPARE(second[1].assigned, 103u);
        QCOMPARE(second[2].assigned, 101u);
        QCOMPARE(second[3].assigned, 102u);
        QCOMPARE(second[4].assigned, 103u);
        std::vector<Request> alone{{regular, 101}};
        assign(alone, {}, saved);
        QCOMPARE(alone[0].assigned, 103u);
        std::vector<Request> installed{{regular, 101}, {special, 101}, {other, 102}};
        assign(installed, {{"DEU", {103}}}, saved);
        QCOMPARE(installed[0].assigned, 104u);
        remember(history, added, 103);
        QVERIFY(!history.count(regular));
        QCOMPARE(history.at(added), 103u);
    }
    void relocatePackPreservesQuestionsAndResolvesCategories() {
        QTemporaryDir temp;
        auto req = request(temp.filePath("out"));
        auto plans = studio::defaultRoundPlans();
        plans["4p"][0].settings = studio::RoundMusic;
        req.document.setRoundPlans(plans);
        auto extra = req.document.questions.first();
        extra.id = "extra";
        extra.text = "A second question in this bank?";
        req.document.questions << extra;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto original = bytes(built.path);
        const auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        QVERIFY(studio::installPack(built.path, runtime, "BCES00647").ok());

        // Exercise both changes in ID width and the big/little endian databases.
        QString input = built.path;
        unsigned old = 103;
        unsigned category = 500;
        for (unsigned number : {1001u, 101u}) {
            relocation::Mapping mapping{old, number, {}, {}};
            Archive archive(input);
            const auto script = archive.read("ENG/SCRIPTS/GENERATED/questioncategories.clu");
            for (auto id : relocation::Chunk(script.toStdString()).categories(old))
                mapping.cats[id] = category++;
            const auto output = temp.filePath(QString("Copy %1.edat").arg(number));
            auto zip = unzOpen(QFile::encodeName(input).constData());
            QVERIFY(zip);
            relocation::copyArchive(zip, mapping, output.toStdU16String());
            unzClose(zip);
            const auto setup = Archive(output).read("ENG/SCRIPTS/GENERATED/roundsetup.clu");
            QVERIFY(setup.contains("@buzz/pool/p" + QByteArray::number(number) + "_"));
            const auto prefix = QByteArray("6") + QByteArray::number(number).rightJustified(4, '0');
            QVERIFY(setup.contains(prefix + "00001" + prefix + "00003"));
            const auto settings = readLua(Archive(output).read("ENG/SCRIPTS/GENERATED/roundfix.clu"));
            QVERIFY(settings.constants.contains(QVariant(QString("BuzzRoundFix_p%1PackGame4p").arg(number))));
            const auto result = studio::installPack(output, runtime, "BCES00647");
            QVERIFY2(result.ok(), qPrintable(result.error));
            QCOMPARE(result.number, int(number));
            QCOMPARE(result.questions, built.questions);
            QCOMPARE(result.categories, built.categories);
            input = output;
            old = number;
        }
        const auto installed = studio::installedPacks(runtime, "BCES00647");
        QCOMPARE(installed.packs.size(), 3);
        for (const auto &pack : installed.packs) {
            QVERIFY(pack.verificationIssues.isEmpty());
            QCOMPARE(pack.title, QString("Owned fixture"));
        }
        QCOMPARE(bytes(built.path), original);
    }
    void installRenamedPackUsesArchiveIdentity() {
        QTemporaryDir temp;
        const auto built = studio::buildPack(request(temp.filePath("out")));
        QVERIFY2(built.ok(), qPrintable(built.error));
        const auto renamed = temp.filePath("My quiz 2026.edat");
        QVERIFY(QFile::copy(built.path, renamed));
        const auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        QCOMPARE(studio::installFileName(renamed), QFileInfo(built.path).fileName());
        const auto installed = studio::installPack(renamed, runtime, "BCES00647");
        QVERIFY2(installed.ok(), qPrintable(installed.error));
        QCOMPARE(QFileInfo(installed.installedPath).fileName(), QFileInfo(built.path).fileName());
        QCOMPARE(bytes(installed.installedPath), bytes(renamed));
        const auto duplicate = studio::installPack(built.path, runtime, "BCES00647");
        QVERIFY(duplicate.ok() && duplicate.backupPath.isEmpty());
    }
    void installerRejectsCorruptSourceAndSymlinkTargets() {
        QTemporaryDir temp;
        auto req = request(temp.filePath("out"));
        const auto built = studio::buildPack(req);
        QVERIFY(built.ok());
        const auto runtime = temp.filePath("runtime");
        QVERIFY(QDir().mkpath(runtime + "/dev_hdd0"));
        auto corrupt = bytes(built.path);
        Archive archive(built.path);
        const auto entry = archive.entries.cbegin().value();
        const int pos = entry.offset + 30 + u16(corrupt, entry.offset + 26) + u16(corrupt, entry.offset + 28);
        corrupt[pos] = char(quint8(corrupt[pos]) ^ 1);
        const auto path = temp.filePath("ENGPACK0103.edat");
        QVERIFY(write(path, corrupt));
        QVERIFY(!studio::installPack(path, runtime, "BCES00647").ok());
        QVERIFY(!QFileInfo::exists(runtime + "/dev_hdd0/game"));
#ifndef Q_OS_WIN
        const auto outside = temp.filePath("outside");
        QVERIFY(QDir().mkpath(outside));
        QVERIFY(QFile::link(outside, runtime + "/dev_hdd0/game"));
        QVERIFY(!studio::installPack(built.path, runtime, "BCES00647").ok());
        QVERIFY(QDir(outside).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());
#endif
    }
    void nativeAtracMatchesFrozenNonSilentReference() {
        const auto pcm = bytes(fixture("atrac-input.pcm"));
        QVERIFY(!pcm.isEmpty());
        QCOMPARE(encodeAtracPcm(pcm), bytes(fixture("atrac-reference.rsf")));
    }
    void rewrapsWemExactlyLikeReference() {
        QCOMPARE(unwrapWem(bytes(fixture("wem-input.riff"))), bytes(fixture("wem-at9-reference.riff")));
        QVERIFY_EXCEPTION_THROWN(unwrapWem("not a wave file"), std::runtime_error);
    }
    void writesExtendedMovieIdsAlongsideExistingAssets() {
        QCOMPARE(movieAssetId(103, 0), 21024);
        QCOMPARE(movieAssetId(101, 511), 20511);
        QCOMPARE(movieAssetId(101, 512), FirstExtendedMovieAsset);
        QCOMPARE(movieEntry("ENG", movieAssetId(103, 512)), QString("ENG/QUESTIONASSETS/VIDEO/1653832224.sdi"));
        QVERIFY(movieAssetId(101, 2047) < movieAssetId(102, 512));
        QVERIFY(movieAssetId(9999, 511) < FirstMusicAsset);
        const QStringList answers{"A", "B", "C", "D"};
        QVector<RoundQuestion> questions;
        for (int i = 0; i < MovieAssetsPerPack; ++i)
            questions << RoundQuestion{quint32(i + 1), 42, "Question?", {}, answers, 2, 235, 237,
                                       0, movieAssetId(103, i), 0};
        questions.first().music = FirstMusicAsset;
        const auto round = writeRound("movies", "ENG", 103, 1, 1, questions);
        const auto table = u32(round.little, 12);
        const auto media = u32(round.little, table);
        QCOMPARE(u16(round.little, table + 4), MovieAssetsPerPack + 1);
        QCOMPARE(quint8(round.little[media + 512 * 16 + 12]), quint8(1));
        const auto firstExtended = media + 513 * 16;
        QCOMPARE(u32(round.little, firstExtended + 4), quint32(movieAssetId(103, 512)));
        QCOMPARE(quint8(round.little[firstExtended + 12]), quint8(2));
        QCOMPARE(u32(round.little, media + MovieAssetsPerPack * 16 + 4),
                 quint32(movieAssetId(103, MovieAssetsPerPack - 1)));
    }
    void buildsAQuestionMovieWithAudio_data() {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<int>("packNumber");
        QTest::addColumn<QString>("entry");
        QTest::newRow("short") << 1 << 103 << QString("ENG/QUESTIONASSETS/VIDEO/1021024.sdi");
        QTest::newRow("two-minutes") << 120 << 2048 << QString("ENG/QUESTIONASSETS/VIDEO/11016864.sdi");
    }
    void buildsAQuestionMovieWithAudio() {
        QFETCH(int, seconds);
        QFETCH(int, packNumber);
        QFETCH(QString, entry);
        const auto ffmpeg = studio::defaultFfmpeg();
        if (ffmpeg.isEmpty())
            QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.filePath("out"));
        req.number = packNumber;
        // Synthetic SDI metadata and a generated clip: no game media in this test.
        const auto movieTemplate = syntheticMovieTemplate();
        QVERIFY(isMovieTemplate(movieTemplate));
        Archive stock(req.templatePath);
        Entries files;
        for (const auto &path : stock.entries.keys())
            files << qMakePair(path, stock.read(path));
        files << qMakePair(QString("ENG/QUESTIONASSETS/VIDEO/1000001.sdi"), movieTemplate);
        req.templatePath = temp.filePath("template.pak");
        writeArchive(req.templatePath, files);
        const auto clip = temp.filePath("clip.mp4");
        runMedia(ffmpeg, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=160x120:rate=25",
                          "-itsoffset", "0.25", "-f", "lavfi", "-i", "sine=frequency=880:sample_rate=48000",
                          "-t", QString::number(seconds),
                          "-c:v", "mpeg4", "-c:a", "aac", clip}, nullptr);
        auto &q = req.document.questions[0];
        q.video = clip;
        q.image = temp.filePath("unused-poster.png"); // A movie supersedes the still.
        q.extra["source_media"] = QJsonArray{QJsonObject{{"type", "ps2-video"}}};
        auto broken = q;
        broken.id = "broken-video";
        broken.video = temp.filePath("broken.mp4");
        QVERIFY(write(broken.video, "not a video"));
        req.document.questions.prepend(broken);
        req.skipInvalid = true;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.movies, 1);
        QCOMPARE(built.pictures, 0);
        QCOMPARE(built.excluded.size(), 1);
        QCOMPARE(built.excluded.first().toMap()["id"].toString(), broken.id);
        Archive output(built.path);
        const auto movie = output.read(entry);
        QVERIFY(isMovieTemplate(movie));
        const auto frames = quint32((seconds * 30000 + 1000) / 1001);
        QCOMPARE(u32(movie, 52, true), frames);
        const auto tags = u32(movie, 40, true) + 3 * 2048;
        QCOMPARE(movie.mid(tags + 0x68, QByteArray::number(frames).size() + 1), QByteArray::number(frames) + '\0');
        // FFmpeg reads the MPEG program stream, starting after the variable-length SDI index.
        const auto program = temp.filePath("movie.mpg"), audio = temp.filePath("decoded.pcm");
        QVERIFY(write(program, movie.mid(u32(movie, 40, true))));
        runMedia(ffmpeg, {"-v", "error", "-xerror", "-y", "-f", "mpeg", "-i", program, "-map", "0:a:0", "-f", "s16le",
                          audio, "-map", "0:v:0", "-f", "null", "-"}, nullptr);
        const auto verifyAudioTiming = [&](const QByteArray &samples) {
            QVERIFY(samples.size() > 180000);
            constexpr int stereoFrameBytes = 4, sampleRate = 48000;
            qsizetype offset = 0;
            for (; offset + stereoFrameBytes <= samples.size(); offset += stereoFrameBytes)
                if (std::abs(int(qFromLittleEndian<qint16>(samples.constData() + offset))) > 1000)
                    break;
            const double onset = double(offset) / (stereoFrameBytes * sampleRate);
            QVERIFY2(onset >= 0.215 && onset <= 0.285, qPrintable(QString::number(onset)));
        };
        verifyAudioTiming(bytes(audio));
        const auto imported = studio::importBuzz(built.path, "en", false);
        QVERIFY(imported.ok());
        const auto &questions = imported.document.questions;
        const auto importedMovie = std::find_if(questions.cbegin(), questions.cend(), [&](const auto &item) {
            return item.text == req.document.questions[1].text;
        });
        QVERIFY(importedMovie != questions.cend());
        const auto reference = importedMovie->extra["source_media"].toArray();
        QVERIFY(!reference.isEmpty());
        QCOMPARE(reference[0].toObject()["type"].toInt(), 2);
        QCOMPARE(reference[0].toObject()["slot"].toInt(), 0);
        QCOMPARE(reference[0].toObject()["asset"].toInt(), movieAssetId(packNumber, 0));
        QCOMPARE(reference[0].toObject()["entry"].toString(), entry);
        QVERIFY(studio::hasSourceQuestionMedia(*importedMovie));
        QVERIFY(!studio::sourceQuestionClipKey(*importedMovie).isEmpty());
        const auto decoded = studio::decodeSourceQuestionMedia(*importedMovie, ffmpeg);
        QVERIFY2(decoded.error.isEmpty(), qPrintable(decoded.error));
        const QImage poster(decoded.image);
        QCOMPARE(poster.size(), QSize(640, 360));
        const auto converted = temp.filePath("converted.pcm");
        runMedia(ffmpeg, {"-v", "error", "-xerror", "-y", "-i", decoded.video, "-map", "0:a:0",
                          "-f", "s16le", converted, "-map", "0:v:0", "-f", "null", "-"}, nullptr);
        verifyAudioTiming(bytes(converted));
    }
    void hollywoodMapsPicturesByQuestion() {
        QTemporaryDir temp;
        const auto path = temp.filePath("POLROUND.PAK");
        const QByteArray adt = "Id\tResource\tQuestion\tRight Answer\tWrong Answer\tWrong Answer\tWrong Answer\n"
                               "71\t123\tCo jest na obrazku?\tA\tB\tC\tD\n"
                               "72\t123\tCo jest na obrazku?\tA\tB\tC\tD\n"
                               "73\t456\tTrzecie pytanie?\tA\tB\tC\tD\n";
        constexpr int table = 0x17c, media = table + 24, questions = media + 60, links = questions + 108;
        QByteArray qak(links + 12, '\0');
        patch(qak, 0, 0xfffe, 2);
        patch(qak, 4, 1000, 4);
        patch(qak, 8, 3, 4);
        patch(qak, 12, table, 4);
        for (int i = 0; i < 3; ++i) {
            patch(qak, table + i * 8, i == 0 ? media : i == 1 ? questions : links, 4);
            patch(qak, table + i * 8 + 4, (i << 16) | 3, 4);
            patch(qak, media + i * 20 + 4, i == 2 ? 456 : 123, 4);
            patch(qak, media + i * 20 + 14, i == 2 ? 0 : i + 7, 2);
            qak[media + i * 20 + 16] = i == 2 ? 2 : 3;
            patch(qak, questions + i * 36, 71 + i, 4);
            patch(qak, questions + i * 36 + 12, 2 - i, 2);
            patch(qak, links + (2 - i) * 4, i, 2);
        }
        writeArchive(path, {{"BHW/SK_POL/Rounds/POL/quickfire.adt", adt},
                            {"BHW/SK_POL/Rounds/POL/quickfire.qak", qak}});
        const auto result = studio::importLegacy(path, "pl");
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.document.questions.size(), 3);
        for (int i = 0; i < 3; ++i) {
            const auto ref = result.document.questions[i].extra["source_media"].toArray()[0].toObject();
            if (i < 2) {
                QCOMPARE(ref["type"].toString(), QString("ps2-picture"));
                QCOMPARE(ref["frame"].toInt(), i + 7);
                QCOMPARE(ref["container"].toString(), QString("BHW/SK_POL/VIDEOS.PAK:Videos/pics001.rsv"));
            } else {
                QCOMPARE(ref["type"].toString(), QString("ps2-video"));
                QCOMPARE(ref["container"].toString(), QString("BHW/SK_POL/VIDEOS.PAK:Videos/1000456.rsv"));
                QVERIFY(!ref.contains("frame"));
            }
        }
    }
    void buildsAndReimportsPicturesAcrossSdiIndexSectors() {
        const auto ffmpeg = studio::defaultFfmpeg();
        if (ffmpeg.isEmpty())
            QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.filePath("out"));
        const auto question = req.document.questions.first();
        req.document.questions.clear();
        constexpr int pictures = 1024;
        for (int i = 0; i < pictures; ++i) {
            auto q = question;
            q.id = QString::number(i);
            q.text = QString("Picture %1?").arg(i);
            q.image = temp.filePath(q.id + ".png");
            QImage image(16, 16, QImage::Format_RGB32);
            image.fill(i == pictures - 1 ? QColor(16, 240, 64) : QColor(192, i % 256, i / 256));
            QVERIFY(image.save(q.image));
            req.document.questions << q;
        }
        auto invalid = question;
        invalid.id = "invalid";
        invalid.image = temp.filePath("invalid.png");
        QVERIFY(write(invalid.image, "not an image"));
        req.document.questions.insert(480, invalid);
        req.skipInvalid = true;
        const auto result = studio::buildPack(req);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.pictures, pictures);
        QCOMPARE(result.questions, pictures);
        QCOMPARE(result.excluded.size(), 1);
        Archive archive(result.path);
        const auto sheet = archive.read("ENG/QUESTIONASSETS/VIDEO/pics001.sdi");
        const auto index = u32(sheet, 36, true);
        QCOMPARE(u32(sheet, 40, true), 6144u);
        QCOMPARE(u32(sheet, 44, true), 6144u);
        QCOMPARE(u32(sheet, 52, true), quint32(pictures + 1 + PictureTailFrames));
        QCOMPARE(u32(sheet, index, true), 6144u + 3 * 2048u);
        QCOMPARE(sheet.mid(6144 + 2 * 2048 + 0x68, 5), QByteArray("1030\0", 5));
        QVERIFY(u32(sheet, index + pictures * 4, true) < quint32(sheet.size()));

        const auto imported = studio::importBuzz(result.path, "en");
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QCOMPARE(imported.document.questions.size(), pictures);
        for (const auto &q : imported.document.questions)
            QVERIFY2(QFileInfo(q.image).isFile(), qPrintable(imported.warnings.join('\n')));
        const auto last = std::find_if(imported.document.questions.cbegin(), imported.document.questions.cend(),
                                       [](const auto &q) { return q.text == "Picture 1023?"; });
        QVERIFY(last != imported.document.questions.cend());
        const QImage image(last->image);
        QVERIFY(!image.isNull());
        const auto center = image.pixelColor(image.width() / 2, image.height() / 2);
        QVERIFY(center.green() > 200 && center.red() < 50);
    }
    void buildsAndDecodesPicturesAndSpeech() {
        const auto ffmpeg = studio::defaultFfmpeg();
        if (ffmpeg.isEmpty())
            QSKIP("FFmpeg not installed.");
        QTemporaryDir temp;
        auto req = request(temp.filePath("out"));
        req.document.questions.resize(1);
        const auto pcm = bytes(fixture("atrac-input.pcm"));
        QByteArray wav("RIFF");
        put(wav, 36 + pcm.size(), 4);
        wav += "WAVEfmt ";
        put(wav, 16, 4);
        put(wav, 1, 2);
        put(wav, 1, 2);
        put(wav, 48000, 4);
        put(wav, 96000, 4);
        put(wav, 2, 2);
        put(wav, 16, 2);
        wav += "data";
        put(wav, pcm.size(), 4);
        wav += pcm;
        const auto audioPath = temp.filePath("voice.wav");
        QVERIFY(write(audioPath, wav));
        QImage portrait(90, 120, QImage::Format_RGB32);
        portrait.fill(Qt::white);
        const auto imagePath = temp.filePath("portrait.png");
        QVERIFY(portrait.save(imagePath));
        req.document.questions[0].sharedMedia = {{"speech", audioPath}, {"image", imagePath}};
        auto broken = req.document.questions[0];
        broken.id = "broken-image";
        broken.image = temp.filePath("broken.png");
        QVERIFY(write(broken.image, "not an image"));
        req.document.questions.prepend(broken);
        req.skipInvalid = true;
        const auto built = studio::buildPack(req);
        QVERIFY2(built.ok(), qPrintable(built.error));
        QCOMPARE(built.pictures, 1);
        QCOMPARE(built.excluded.size(), 1);
        QCOMPARE(built.excluded.first().toMap()["id"].toString(), broken.id);
        Archive archive(built.path);
        const auto speech = archive.read("ENG/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/6010300001.rsf");
        QCOMPARE(speech, bytes(fixture("atrac-reference.rsf")));
        const auto riffPath = temp.filePath("atrac.wav");
        QVERIFY(write(riffPath, riff(speech)));
        const auto decoded = temp.filePath("decoded.pcm");
        runMedia(ffmpeg, {"-v", "error", "-y", "-i", riffPath, "-f", "s16le", decoded}, nullptr);
        const auto output = bytes(decoded);
        double best = -1;
        int delay = 0;
        for (int d = 0; d <= 2048 && (d + pcm.size() / 2) * 2 <= output.size(); ++d) {
            double correlation = 0;
            for (int i = 0; i < pcm.size() / 2; ++i)
                correlation += double(qFromLittleEndian<qint16>(pcm.constData() + i * 2)) *
                               qFromLittleEndian<qint16>(output.constData() + (i + d) * 2);
            if (correlation > best) {
                best = correlation;
                delay = d;
            }
        }
        double energy = 0, error = 0;
        for (int i = 0; i < pcm.size() / 2; ++i) {
            const double x = qFromLittleEndian<qint16>(pcm.constData() + i * 2),
                         y = qFromLittleEndian<qint16>(output.constData() + (i + delay) * 2);
            energy += x * x;
            error += (x - y) * (x - y);
        }
        QVERIFY2(10 * std::log10(energy / error) > 15,
                 qPrintable(QString("SNR %1 dB").arg(10 * std::log10(energy / error))));
        const auto sheet = temp.filePath("sheet.sdi");
        const auto sheetBytes = archive.read("ENG/QUESTIONASSETS/VIDEO/pics001.sdi");
        QCOMPARE(u32(sheetBytes, 52, true), quint32(2 + PictureTailFrames)); // placeholder, one picture, five trailing frames
        QVERIFY(write(sheet, sheetBytes));
        const auto framePath = temp.filePath("frame.png");
        runMedia(ffmpeg,
                 {"-v", "error", "-y", "-skip_initial_bytes", "2048", "-i", sheet, "-vf",
                  "select=eq(n\\,1),scale=640:360", "-frames:v", "1", framePath},
                 nullptr);
        const QImage frame(framePath);
        QVERIFY(!frame.isNull());
        int minX = 640, maxX = -1, minY = 360, maxY = -1;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x)
                if (qRed(frame.pixel(x, y)) > 200) {
                    minX = std::min(minX, x);
                    maxX = std::max(maxX, x);
                    minY = std::min(minY, y);
                    maxY = std::max(maxY, y);
                }
        QVERIFY(maxX >= minX);
        QVERIFY(std::abs(double(maxX - minX + 1) / (maxY - minY + 1) - .75) < .02);
        const auto imported = studio::importBuzz(built.path, "en", false);
        QVERIFY(imported.ok());
        QCOMPARE(
            imported.document.questions[0].extra["source_media"].toArray()[0].toObject()["aspect"].toInt(),
            4);
        QVERIFY(imported.document.questions[0].image.isEmpty());
        const auto withMedia = studio::importBuzz(built.path, "en");
        const auto warnings = withMedia.warnings.join('\n');
        QVERIFY2(withMedia.ok(), qPrintable(withMedia.error));
        QCOMPARE(withMedia.document.questions.size(), 1);
        const auto &question = withMedia.document.questions[0];
        QVERIFY2(!question.image.isEmpty(), qPrintable(warnings));
        QCOMPARE(question.translations["en"].toObject()["image"].toString(), question.image);
        QCOMPARE(question.extra["source_media"], imported.document.questions[0].extra["source_media"]);
        QCOMPARE(QImage(question.image), frame);
    }
    void rejectsInvalidAdditionalCategories() {
        QTemporaryDir temp;
        auto req = request(temp.path());
        for (const auto &pair : {qMakePair(199, 237), qMakePair(199, 10999), qMakePair(10999, 208)}) {
            req.document.questions.first().alsoIn = {{199, 208}, pair};
            req.skipInvalid = false;
            const auto failed = studio::buildPack(req);
            QVERIFY(!failed.ok());
            QVERIFY(failed.error.contains("letters"));
            req.skipInvalid = true;
            const auto skipped = studio::buildPack(req);
            QVERIFY2(skipped.ok(), qPrintable(skipped.error));
            QCOMPARE(skipped.questions, 1);
            QCOMPARE(skipped.excluded.size(), 1);
            QCOMPARE(skipped.excluded.first().toMap()["id"].toString(), QString("letters"));
        }
    }
    void rejectsExpandedQuestionLimitBeforeMediaProcessing() {
        QTemporaryDir temp;
        auto req = request(temp.path());
        auto q = req.document.questions.first();
        q.subjectId = 10001;
        q.categoryId = 10002;
        req.document.categories.append({10001, 0, QJsonObject{{"en", "Root"}}});
        for (int id = 10002; id <= 10499; ++id) {
            req.document.categories.append({id, 10001, QJsonObject{{"en", QString::number(id)}}});
            if (id != q.categoryId)
                q.alsoIn.append({10001, id});
        }
        req.document.questions.clear();
        // 200 * 498 + 399 = 99,999 entries including copies.
        for (int i = 0; i <= 200; ++i) {
            q.id = QString::number(i);
            if (i == 200)
                q.alsoIn.resize(398);
            req.document.questions.append(q);
        }
        std::atomic_bool cancel{false};
        const auto stopAtMedia = [&](int progress, const QString &) {
            if (progress >= 5)
                cancel = true;
        };
        const auto result = studio::buildPack(req, stopAtMedia, &cancel);
        QVERIFY(!cancel.load());
        QVERIFY(!result.ok());
        QCOMPARE(result.error, QCoreApplication::translate("PackBuilder", "Paczka zawiera za dużo pytań."));
        req.skipInvalid = true;
        QCOMPARE(studio::buildPack(req).error, result.error);

        // 99,998 physical entries still fit. Redundant assignments do not cost slots.
        req.skipInvalid = false;
        auto &extra = req.document.questions.last().alsoIn;
        extra.removeLast();
        extra.append({10001, 10002});
        extra.append({10001, 10003});
        studio::buildPack(req, stopAtMedia, &cancel);
        QVERIFY(cancel.load());
    }
    // a copy per further category, sharing the narration number.
    void writesACopyForEachFurtherCategory() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        // Its own pair and a repeated pair are ignored: one copy, in Movies.
        req.document.questions[0].alsoIn = {{199, 208}, {235, 237}, {199, 208}};
        const auto json = req.document.questions[0].json();
        QCOMPARE(studio::alsoInFromJson(json["also_in"]).size(), 3);
        const auto r = studio::buildPack(req);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.questions, 2);
        QCOMPARE(r.rounds, 2);
        Archive archive(r.path);
        // A shared question without narration gets its own silent clip number.
        QVERIFY(archive.entries.contains("ENG/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/6010300001.rsf"));
        const auto imported = studio::importBuzz(r.path, "en");
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        QCOMPARE(imported.document.questions.size(), 3);
        QStringList letters;
        QString movies;
        for (const auto &q : imported.document.questions)
            if (q.text == "Which letter comes first?")
                letters << q.speech;
            else
                movies = q.speech;
        QCOMPARE(letters.size(), 2);
        QVERIFY(!letters[0].isEmpty());
        QCOMPARE(letters[0], letters[1]);
        QVERIFY(letters[0] != movies);
    }
    // Generated/RoundFix holds each multiplayer round's settings, in order.
    void writesMultiplayerRoundSettings() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        auto req = request(temp.path());
        auto plans = studio::defaultRoundPlans();
        plans["4p"] = {{"PassTheBomb", 0, studio::RoundText | studio::RoundVideo}, {"Eliminator"}, {"PointBuilder", 3}};
        plans["8p"] = {{"PieFight", 0, studio::RoundPicture}};
        req.document.setRoundPlans(plans);
        QCOMPARE(req.document.roundPlans(), plans);
        const auto r = studio::buildPack(req);
        QVERIFY2(r.ok(), qPrintable(r.error));
        Archive archive(r.path);
        const auto setup = readLua(archive.read("ENG/SCRIPTS/GENERATED/roundsetup.clu"));
        QCOMPARE(setup.constants.value(setup.code.value(0) >> 14).toString(), QString("IncludeScript"));
        QCOMPARE(setup.constants.value(setup.code.value(1) >> 14).toString(), QString("Generated/RoundFix"));
        const auto data = readLua(archive.read("ENG/SCRIPTS/GENERATED/roundfix.clu"));
        QMap<QString, QString> globals;
        for (qsizetype i = 0; i + 1 < data.code.size(); i += 2) {
            QCOMPARE(int(data.code[i] & 63), 1);     // LOADK
            QCOMPARE(int(data.code[i + 1] & 63), 7); // SETGLOBAL
            globals[data.constants[data.code[i + 1] >> 14].toString()] = data.constants[data.code[i] >> 14].toString();
        }
        QCOMPARE(globals.size(), 2);
        QCOMPARE(globals.first(), QString("PassTheBomb=9,Eliminator=17,PointBuilder=15"));
        QVERIFY(globals.firstKey().startsWith("BuzzRoundFix_p") && globals.firstKey().endsWith("PackGame4p"));
        QCOMPARE(globals.last(), QString("PieFight=2"));
    }
};
QTEST_MAIN(BuilderTest)
#include "builder_test.moc"
