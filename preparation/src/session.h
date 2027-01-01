#pragma once
#include "disc.h"
#include "game_catalog.h"
#include "import.h"
#include <QJsonObject>

namespace prepare {
struct Inputs {
    QString game, firmware, keys, update;
    int jobs = 6;
    bool upscaler = false;
    QString discKeyFile;
    bool useDiscCatalog = false;
    std::function<QString()> sharedKeys;
    QJsonObject json() const;
    void validate() const;
};
struct ImportHooks {
    std::function<void(const QString &)> firmware = validateFirmware;
    std::function<QString(const QString &, const QString &)> profile = discFamily;
    std::function<void(const QString &)> onGame;
};
// Imported data stays separate from source inputs. This stage never registers
// a playable build: generation/build must finish before last-ready is published.
QJsonObject importSession(const Inputs &inputs, const QString &session, bool resume = false,
                          const Log &log = {}, const Cancel &cancel = {}, const ImportHooks &hooks = {});
QJsonObject fingerprint(const QString &path, const Cancel &cancel = {});
QJsonObject firmwareFingerprint(const QString &path, const Cancel &cancel = {});
QJsonObject treeFingerprint(const QString &path, const Cancel &cancel = {});
} // namespace prepare
