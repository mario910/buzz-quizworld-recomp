#include "game_patch.h"
#include "disc.h"
#include "disc_catalog.h"
#include <QDir>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>

namespace prepare {
namespace {
// Keep in sync with launcher/game_updates.py. The official endpoints are HTTP,
// so match the full payload against a pinned digest before publishing anything.
struct Patch {
    const char *title, *path;
    int size;
    const char *sha256;
};
constexpr Patch patches[] = {
    {"BCES00440", "BCES00440_T3/29912baedef000c0/EP9000-BCES00440_00-BQWGBRAUSPATCH02-A0102-V0100-PE.pkg",
     22396048, "320923b6bd8324b83c8c8cefa4a58c2113655f95bb95b272f6e0096aedc4258b"},
    {"BCES00646", "BCES00646_T1/f6c4a3a56fb0bbe6/EP9000-BCES00646_00-BQWESCANDPATCH02-A0102-V0100-PE.pkg",
     23205936, "918c54de2ee0c11d31a6f4ecb3f8d92134d444f5c94fd2ad1daa8ce7f2b25255"},
    {"BCES00647", "BCES00647_T1/d9b1f343162dd046/EP9000-BCES00647_00-BQWINTERNPATCH02-A0102-V0100-PE.pkg",
     23197936, "ea6951f9bc075ef45608d3f6c3db21d81e7370c311398e79910028bee6fb4241"},
    {"BCES00644", "BCES00644_T1/a2d3b2ca88c14424/EP9000-BCES00644_00-BQW12IFIGPATCH02-A0102-V0100-PE.pkg",
     23212864, "9c0bf098456675963f72011183a82d55d62d82d2581506ca199aa65a253a70b8"},
    {"BCES00645", "BCES00645_T1/1ba11c75c4d4a7a5/EP9000-BCES00645_00-BQW123ESPPATCH02-A0102-V0100-PE.pkg",
     22379568, "a89b333a38eccc547caa13d02d53be84d20b42e48bca24ac6e1b3d50102a11c4"},
    {"BCUS98209", "BCUS98209_T2/9053c78bc58bdf97/UP9000-BCUS98209_00-BQW123USAPATCH02-A0102-V0100-PE.pkg",
     21551872, "f4bec3b1959d9d2a8851c0eaec1c9957b525075f375cec1c33e932370b4ac72c"},
};

QString discTitle(const QString &path, const QString &keyFile, const Cancel &cancel) {
    const QFileInfo file(path);
    if (file.isDir()) {
        QDir root(path);
        require(QFileInfo(root.filePath("PS3_GAME/USRDIR/EBOOT.BIN")).isFile(), "Missing game executable.");
        return titleId(readFile(root.filePath("PS3_GAME/PARAM.SFO"), 1024 * 1024));
    }
    require(file.isFile(), "Select a game folder or ISO.");
    if (const auto *entry = discCatalogEntry(file.size())) {
        QCryptographicHash sha1(QCryptographicHash::Sha1);
        fileHash(path, cancel, &sha1);
        if (sha1.result().toHex() == entry->sha1)
            return QString::fromLatin1(entry->title);
    }
    return DiscImage(path, readDiscKey(keyFile)).inspect(cancel).title;
}
} // namespace

QString downloadGamePatch(const QString &game, const QString &keyFile, const QString &out, const Cancel &cancel) {
    require(!out.isEmpty() && QDir().mkpath(out), "Select a writable update directory.");
    const auto title = discTitle(game, keyFile, cancel);
    for (const auto &patch : patches) {
        if (title != QString::fromLatin1(patch.title))
            continue;
        const QString path = QString::fromLatin1(patch.path);
        const auto dest = QDir(out).absoluteFilePath(path.section('/', -1));
        rejectLinks(out, dest);
        if (QFileInfo(dest).isFile() && QFileInfo(dest).size() == patch.size &&
            fileHash(dest, cancel) == QString::fromLatin1(patch.sha256))
            return dest;
        QNetworkAccessManager network;
        QNetworkRequest request{QUrl("http://b0.ww.np.dl.playstation.net/tppkg/np/" + title + "/" + path)};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        auto *reply = network.get(request);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QIODevice::readyRead, reply, [reply, &patch] {
            if (reply->bytesAvailable() > patch.size) reply->abort();
        });
        QTimer::singleShot(120000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
        QTimer polling;
        QObject::connect(&polling, &QTimer::timeout, &loop, [&] {
            try { cancelled(cancel); } catch (...) { reply->abort(); }
        });
        polling.start(200);
        if (!reply->isFinished()) loop.exec();
        cancelled(cancel);
        require(reply->error() == QNetworkReply::NoError &&
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
                reply->bytesAvailable() == patch.size, "Could not download the complete 1.02 patch.");
        const auto data = reply->readAll();
        require(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() == patch.sha256,
                "Update checksum mismatch.");
        atomicWrite(out, dest, data, cancel);
        return dest;
    }
    require(false, "No verified update for this game.");
    return {};
}
} // namespace prepare
