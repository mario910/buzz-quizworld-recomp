#include "system_keys.h"
#include "crypto.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <utility>
#ifdef Q_OS_ANDROID
#include "android_fetch.h"
#endif

namespace prepare {
namespace {
struct KeySource {
    const char* url;
    qsizetype size;
    const char* sha256;
};

constexpr KeySource systemKeys{
    "https://raw.githubusercontent.com/bucanero/ArtemisPS3/d79b41e525e20251bd0d919100039ac0a6433956/ArtemisPS3-PRX/data/keys",
    24549, "61ad6e1fb93504886b6e490fef749eed7eb409adc79089311d9a41dec67bf484"};
constexpr KeySource firmwareHmac{
    "https://raw.githubusercontent.com/Sonyk/ps3keys/52b76dbc2f4a45d7898e68ec6ff5b512b67d658f/pup-hmac",
    64, "0ac9eb5ba3b1aa9ea2fbe9578552dd537b4ed20b348a3d6d4f612413426f4727"};

QString keyMessage(const char* text) {
    return QCoreApplication::translate("BuzzSetup", text);
}

using KeySourceResult = std::function<void(QByteArray, QString)>;

void fetchKeySource(QNetworkAccessManager& network, QObject& context,
                    KeySource source, KeySourceResult finished) {
#ifdef Q_OS_ANDROID
    (void)network;
    auto bytes = androidFetch(source.url, source.size);
    QString error;
    if (bytes.isEmpty())
        error = keyMessage("Could not download the PS3 key sources. Retry or browse for a local key file.");
    else if (bytes.size() != source.size ||
             QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != source.sha256)
        error = keyMessage("The PS3 key source did not match the verified download. Browse for a local key file.");
    if (!error.isEmpty())
        bytes.clear();
    // Deliver from the caller's event loop, as the asynchronous request does.
    QTimer::singleShot(0, &context, [bytes = std::move(bytes), error, finished = std::move(finished)] {
        finished(bytes, error);
    });
    return;
#endif
    QNetworkRequest request{QUrl(source.url)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Accept-Encoding", "identity");
    auto* reply = network.get(request);
    reply->setReadBufferSize(source.size + 1);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, source] {
        if (reply->bytesAvailable() > source.size) reply->abort();
    });
    QTimer::singleShot(15000, reply, [reply] {
        if (!reply->isFinished()) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &context, [reply, source, finished = std::move(finished)] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            finished({}, keyMessage("Could not download the PS3 key sources. Retry or browse for a local key file."));
            return;
        }
        auto bytes = reply->readAll();
        if (bytes.size() != source.size ||
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != source.sha256) {
            finished({}, keyMessage("The PS3 key source did not match the verified download. Browse for a local key file."));
            return;
        }
        finished(std::move(bytes), {});
    });
}
} // namespace

void downloadSystemKeyFile(QNetworkAccessManager& network, QObject& context,
                           const QString& root, std::function<void(QString)> finished) {
    fetchKeySource(network, context, systemKeys,
        [&network, &context, root, finished = std::move(finished)](QByteArray database, QString error) {
            if (!error.isEmpty()) {
                finished(std::move(error));
                return;
            }
            fetchKeySource(network, context, firmwareHmac,
                [root, database = std::move(database), finished](const QByteArray& hmac, QString failure) {
                    if (failure.isEmpty()) {
                        try {
                            atomicWrite(root, QDir(root).filePath(downloadedKeysPath), systemKeyFile(database, hmac));
                        } catch (const std::exception& error) {
                            failure = QString::fromUtf8(error.what());
                        }
                    }
                    finished(std::move(failure));
                });
        });
}
} // namespace prepare
