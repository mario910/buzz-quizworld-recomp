#pragma once

#include <QString>
#include <functional>

class QObject;
class QNetworkAccessManager;

namespace prepare {
inline constexpr auto downloadedKeysPath = "runtime/keys/downloaded/ps3.keys";
void downloadSystemKeyFile(QNetworkAccessManager& network, QObject& context,
                           const QString& root, std::function<void(QString)> finished);
}
