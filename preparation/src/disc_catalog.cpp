#include "disc_catalog.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#ifdef Q_OS_ANDROID
#include "android_fetch.h"
#endif
#include <QTimer>

namespace prepare {
namespace {
// Redump disc records 76597, 32130, 58234, 33376, 60151 and 102429.
constexpr DiscCatalogEntry discs[] = {
    {8191868928, "888beae930fbf70ae3d832c90a3b5462ee248c2f", "BCES00647",
     "9fde816637018a695933544bfadf6210101ffbdc169994cd08860595b7cfdd17"},
    {8910471168, "9f7f544ab6f856f05fd36647f6096ac13c50cfce", "BCES00644",
     "509c815fabb7bd051f27d968f7f4524d0810b90c968d6935ea2f65e6c384cb01"},
    {5513150464, "bd129c379915c649d10fe7728f15bce9fc4c0733", "BCES00645",
     "27c6e4e500b7f57f2dbee4ba09a35d8daecc7084b4a6446de9208305dee684d8"},
    {2112487424, "2e9814388f3bf1816d07d2792f8c390b9d51dc8a", "BCUS98209",
     "6152fba83463a23c847d2af3795da8e5f6da47466eff652e8fc31349acc004c9"},
    {5764218880, "a257d1cd1526b62336c7208f1435a7d3ceeda418", "BCES00440",
     "e7eeb591ccbb1307ba9544af9435dc9338d7d8fe5e373f544cefeb69ea55ba55"},
    {8504475648, "59d5b2fffe5ad738ed892a8473e1c3dd3cfc48df", "BCES00646",
     "8c64af61c460c781b201dd53e168f4817fbab26020b4d69d9fcad5eabaa70617"},
};
constexpr auto catalogUrl = "https://raw.githubusercontent.com/DevYukine/rom-converto/"
                            "ea653069a79a643c588bd0ef11a67ca890990d70/resources/ps3_disc_keys.tsv";
constexpr qsizetype maxCatalogBytes = 256 * 1024;
} // namespace

const DiscCatalogEntry *discCatalogEntry(qint64 size) {
    for (const auto &disc : discs)
        if (disc.size == size)
            return &disc;
    return nullptr;
}

QByteArray verifiedCatalogKey(const QByteArray &catalog, const DiscCatalogEntry &disc) {
    require(catalog.size() <= maxCatalogBytes, "The PS3 disc key catalog exceeds the size limit.");
    for (const auto &line : catalog.split('\n')) {
        const auto row = line.endsWith('\r') ? line.chopped(1) : line;
        const auto separator = row.indexOf('\t');
        if (separator <= 0 || row.first(separator) != disc.title)
            continue;
        const auto encoded = row.sliced(separator + 1);
        const auto key = QByteArray::fromHex(encoded);
        if (encoded.size() == 32 && key.toHex() == encoded.toLower() &&
            QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex() == disc.keySha256)
            return key;
    }
    fail("No verified disc key for " + QString::fromLatin1(disc.title) +
         ". Select a local disc key or use a decrypted copy of your disc.");
}

QByteArray downloadCatalogKey(const DiscCatalogEntry &disc, const Cancel &cancel) {
    cancelled(cancel);
#ifdef Q_OS_ANDROID
    const auto catalog = androidFetch(catalogUrl, maxCatalogBytes);
    cancelled(cancel);
    require(!catalog.isEmpty(), "Could not read the PS3 disc key catalog. Retry or select a local disc key.");
    return verifiedCatalogKey(catalog, disc);
#endif
    QNetworkAccessManager network;
    QNetworkRequest request{QUrl(catalogUrl)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Accept-Encoding", "identity");
    auto *reply = network.get(request);
    reply->setReadBufferSize(maxCatalogBytes + 1);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > maxCatalogBytes)
            reply->abort();
    });
    QTimer::singleShot(10000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    QTimer cancellation;
    QObject::connect(&cancellation, &QTimer::timeout, &loop, [&] {
        try {
            cancelled(cancel);
        } catch (...) {
            reply->abort();
        }
    });
    cancellation.start(200);
    if (!reply->isFinished())
        loop.exec();
    cancelled(cancel);
    require(reply->error() == QNetworkReply::NoError &&
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200,
            "Could not read the PS3 disc key catalog. Retry or select a local disc key.");
    return verifiedCatalogKey(reply->readAll(), disc);
}
} // namespace prepare
