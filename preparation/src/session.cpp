#include "session.h"
#include "disc_catalog.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSet>

namespace prepare {
namespace {
// Validate the same input trees that will be copied after compilation. Keep
// copy-time checks too, since the source can change while the build runs.
void checkInputTree(const QString &path, const Cancel &cancel) {
    auto check = [](const QString &entry) {
        require(!isLinkOrReparsePoint(entry),
                "Select the original folder instead of a symlink or junction: " + entry);
    };
    check(path);
    QDirIterator entries(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        cancelled(cancel);
        check(entries.next());
    }
}

QStringList updateAssetNames(const QString &title) {
    const auto languages = updateLanguages(title);
    require(!languages.isEmpty(), "No 1.02 language bank profile for this disc.");
    QStringList names;
    for (const auto &language : QStringList{"GLOBAL"} + languages)
        names << language + ".EDAT" << language + "SCRIPTS.SDAT";
    return names;
}

QJsonObject updateAssetFingerprints(const QDir &bank, const QStringList &names, const Cancel &cancel) {
    QJsonObject result;
    for (const auto &name : names) {
        const auto path = bank.filePath(name);
        const QFileInfo file(path);
        rejectLinks(bank.absolutePath(), path);
        require(file.isFile() && file.size() > 0 && file.size() <= 128 * 1024 * 1024,
                "The 1.02 update requires a complete Patched folder beside EBOOT or in the update PKG. Missing or invalid: " + name);
        result[name] = fileHash(path, cancel);
    }
    return result;
}
} // namespace

QJsonObject Inputs::json() const {
    return {{"game", game},     {"firmware", firmware}, {"keys", keys},
            {"update", update}, {"jobs", jobs},         {"upscaler", upscaler}};
}
void Inputs::validate() const {
    require(jobs >= 1 && jobs <= 64, "Compiler jobs must be 1-64.");
    for (const auto &path : {game, firmware})
        require(!path.isEmpty() && QFileInfo(path).isAbsolute() && QFileInfo::exists(path),
                "Choose absolute paths to a game ISO/dump and firmware PUP/dev_flash.");
    require(QFileInfo(game).isDir() || isInputDescriptor(game) ||
                QFileInfo(game).suffix().compare("iso", Qt::CaseInsensitive) == 0,
            "Game input must be an ISO or a dump directory.");
    if (!discKeyFile.isEmpty())
        require(QFileInfo(game).isFile(), "A disc key file requires a game ISO.");
    require(QFileInfo(firmware).isDir() || isInputDescriptor(firmware) ||
                QFileInfo(firmware).suffix().compare("pup", Qt::CaseInsensitive) == 0,
            "Firmware input must be a PUP or dev_flash directory.");
    if (!keys.isEmpty())
        require(QFileInfo(keys).isAbsolute() && QFileInfo(keys).isFile(),
                "Select an absolute path to a local key file.");
    const auto store = KeyStore::fromFile(keys);
    if (QFileInfo(firmware).isFile() && (!keys.isEmpty() || !sharedKeys)) {
        store.namedKey("pup_hmac", 64);
        require(!store.candidates(3, 0, 0).isEmpty(), "Private key file is missing a firmware package root.");
    }
    if (!update.isEmpty())
        require(QFileInfo(update).isAbsolute() && QFileInfo(update).isFile() &&
                    QStringList{"pkg", "bin", "elf"}.contains(QFileInfo(update).suffix().toLower()),
                "Update input must be a local PKG, EBOOT.BIN or EBOOT.elf.");
}
QJsonObject fingerprint(const QString &path, const Cancel &cancel) {
    const QFileInfo info(path);
    require(info.exists(), "Preparation input is missing: " + path);
    if (info.isDir())
        return {{"path", info.canonicalFilePath()},
                {"sfo", fingerprint(QDir(path).filePath("PS3_GAME/PARAM.SFO"), cancel)},
                {"eboot", fingerprint(QDir(path).filePath("PS3_GAME/USRDIR/EBOOT.BIN"), cancel)}};
    return {{"path", info.canonicalFilePath()}, {"size", info.size()}, {"sha256", fileHash(path, cancel)}};
}
QJsonObject firmwareFingerprint(const QString &path, const Cancel &cancel) {
    if (QFileInfo(path).isFile())
        return fingerprint(path, cancel);
    return {{"path", QFileInfo(path).canonicalFilePath()},
            {"atrac", fingerprint(QDir(path).filePath("sys/external/flashATRAC.pic"), cancel)}};
}
QJsonObject treeFingerprint(const QString &path, const Cancel &cancel) {
    require(QFileInfo(path).isDir(), "Prepared directory is missing.");
    QJsonObject files;
    int count = 0;
    quint64 total = 0;
    QDirIterator iterator(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        cancelled(cancel);
        const auto file = iterator.next();
        rejectLinks(path, file);
        require(++count <= 200000, "Prepared directory exceeds its file-count limit.");
        if (iterator.fileInfo().isFile()) {
            total += quint64(iterator.fileInfo().size());
            require(total <= 64ull * 1024 * 1024 * 1024, "Prepared directory exceeds its size limit.");
            files[QDir(path).relativeFilePath(file)] = fingerprint(file, cancel);
        } else
            require(iterator.fileInfo().isDir(), "Special file in prepared output.");
    }
    return files;
}
QJsonObject importSession(const Inputs &inputs, const QString &requestedSession, bool resume, const Log &log,
                          const Cancel &cancel, const ImportHooks &hooks) {
    inputs.validate();
    if (QFileInfo(inputs.game).isDir()) {
        const QDir disc(inputs.game);
        if (isLinkOrReparsePoint(disc.absolutePath()) || isLinkOrReparsePoint(disc.filePath("PS3_DISC.SFB")))
            fail("Select the original disc folder without symlinks or junctions: " + disc.absolutePath());
        checkInputTree(disc.filePath("PS3_GAME"), cancel);
    }
    if (QFileInfo(inputs.firmware).isDir())
        checkInputTree(inputs.firmware, cancel);
    auto discKey = readDiscKey(inputs.discKeyFile);
    cancelled(cancel);
    const auto session = QDir::cleanPath(QFileInfo(requestedSession).absoluteFilePath());
    rejectLinks(QFileInfo(session).absolutePath(), session);
    require(!QFileInfo::exists(session) || resume,
            "Preparation destination already exists. Resume explicitly or choose a new session.");
    require(QDir().mkpath(session), "Cannot create preparation session.");
    QLockFile lock(QDir(session).filePath(".prepare.lock"));
    lock.setStaleLockTime(0);
    require(lock.tryLock(0), "Preparation session is locked or not writable.");
    if (log)
        log("Checking input fingerprints.");
    const QFileInfo gameInfo(inputs.game);
    auto catalogDisc = inputs.useDiscCatalog && discKey.isEmpty() && gameInfo.isFile()
        ? discCatalogEntry(gameInfo.size()) : nullptr;
    QJsonObject gameIdentity;
    if (catalogDisc) {
        QCryptographicHash sha1(QCryptographicHash::Sha1);
        gameIdentity = {{"path", gameInfo.canonicalFilePath()}, {"size", gameInfo.size()},
                        {"sha256", fileHash(inputs.game, cancel, &sha1)}};
        if (sha1.result().toHex() == catalogDisc->sha1) {
            if (log)
                log("Matched encrypted disc " + QString::fromLatin1(catalogDisc->title) + ". Fetching its disc key.");
            discKey = downloadCatalogKey(*catalogDisc, cancel);
        } else {
            catalogDisc = nullptr;
        }
    } else {
        gameIdentity = fingerprint(inputs.game, cancel);
    }
    QJsonObject identities{
        {"game", gameIdentity},
        {"keys", inputs.keys.isEmpty() ? QJsonValue() : QJsonValue(fingerprint(inputs.keys, cancel))},
        {"firmware", firmwareFingerprint(inputs.firmware, cancel)},
        {"update", inputs.update.isEmpty() ? QJsonValue() : QJsonValue(fingerprint(inputs.update, cancel))}};
    if (!discKey.isEmpty())
        identities["disc_key_sha256"] =
            QString::fromLatin1(QCryptographicHash::hash(discKey, QCryptographicHash::Sha256).toHex());
    const auto ledger = QDir(session).filePath("state.json");
    rejectLinks(session, ledger);
    QJsonObject state;
    if (QFileInfo::exists(ledger)) {
        require(resume, "Resume this session explicitly.");
        QJsonParseError error;
        const auto doc = QJsonDocument::fromJson(readFile(ledger, 64 * 1024 * 1024), &error);
        require(error.error == QJsonParseError::NoError && doc.isObject(),
                "Invalid native preparation ledger.");
        state = doc.object();
        require(state["format"] == "buzz-native-preparation" && state["version"].toInt() == 1 &&
                    state["identities"].toObject() == identities,
                "Preparation inputs changed or the session format is incompatible. Start a new session.");
        require(state["done"].isArray() && state["outputs"].isObject(),
                "Invalid native preparation stage records.");
    } else {
        require(!resume, "No native preparation ledger to resume.");
        state = {{"format", "buzz-native-preparation"},
                 {"version", 1},
                 {"inputs", inputs.json()},
                 {"identities", identities},
                 {"done", QJsonArray()},
                 {"outputs", QJsonObject()}};
    }
    auto save = [&] { atomicWrite(session, ledger, QJsonDocument(state).toJson(), cancel); };
    save();
    auto stage = [&](const QString &name, const std::function<void()> &work,
                     const std::function<QJsonObject()> &identity) {
        cancelled(cancel);
        auto done = state["done"].toArray();
        auto outputs = state["outputs"].toObject();
        if (done.contains(name)) {
            require(outputs[name].isObject() && outputs[name].toObject() == identity(),
                    "Prepared stage changed: " + name + ". Start a new session.");
            if (log)
                log("Verified completed stage: " + name);
            return;
        }
        if (log)
            log("Preparing: " + name);
        work();
        cancelled(cancel);
        outputs[name] = identity();
        done.append(name);
        state["outputs"] = outputs;
        state["done"] = done;
        save();
    };
    QString game = inputs.game;
    QString inspectedTitle;
    if (QFileInfo(game).isFile()) {
        DiscImage image(game, discKey);
        const auto plan = image.inspect(cancel);
        inspectedTitle = plan.title;
        if (hooks.onGame) hooks.onGame(gameForTitle(inspectedTitle));
        require(!catalogDisc || plan.title == QString::fromLatin1(catalogDisc->title),
                "The decrypted disc title does not match the catalog.");
        game = QDir(session).filePath("game");
        rejectLinks(session, game);
        stage(
            "extract ISO",
            [&] {
                if (QFileInfo::exists(game))
                    image.verifyExtraction(plan, game, cancel);
                else
                    image.extract(plan, game, log, cancel);
            },
            [&] { return treeFingerprint(game, cancel); });
    }
    const auto title = titleId(readFile(QDir(game).filePath("PS3_GAME/PARAM.SFO"), 1024 * 1024));
    const auto gameId = gameForTitle(title);
    require(!gameId.isEmpty() && (inspectedTitle.isEmpty() || title == inspectedTitle),
            "Unsupported or inconsistent disc title ID.");
    if (inspectedTitle.isEmpty() && hooks.onGame) hooks.onGame(gameId);
    const auto home = QDir(session).filePath("import");
    rejectLinks(session, home);
    auto executable = QDir(game).filePath("PS3_GAME/USRDIR/EBOOT.BIN");
    bool packagedUpdate = false;
    if (!inputs.update.isEmpty()) {
        executable = inputs.update;
        QFile updateFile(inputs.update);
        require(updateFile.open(QIODevice::ReadOnly), "Cannot open the selected game update.");
        const auto magic = updateFile.read(Ps3PackageMagic.size());
        require(updateFile.error() == QFileDevice::NoError, "Cannot read the selected game update.");
        updateFile.close();
        if (magic == Ps3PackageMagic) {
            packagedUpdate = true;
            const auto update = QDir(home).filePath("dev_hdd0/game/" + title);
            rejectLinks(session, update);
            stage(
                "install game update", [&] { extractUpdate(inputs.update, update, title, log, cancel); },
                [&] { return treeFingerprint(update, cancel); });
            executable = QDir(update).filePath("USRDIR/EBOOT.BIN");
        }
    }
    const auto elf = QDir(session).filePath("executable/EBOOT.elf");
    rejectLinks(session, elf);
    auto keyPath = inputs.keys;
    const auto keyFile = [&]() {
        if (keyPath.isEmpty() && inputs.sharedKeys)
            keyPath = inputs.sharedKeys();
        return keyPath;
    };
    stage(
        "prepare executable",
        [&] {
            // An already supplied plain ELF can sit beside its ISO. Never use
            // an unrelated executable from a shared disc library.
            if (usesDesktopAdapter(gameId) && inputs.update.isEmpty() && gameInfo.isFile()) {
                const auto folder = gameInfo.absoluteDir();
                for (const auto &name : QStringList{gameInfo.completeBaseName() + ".elf", "EBOOT.elf"}) {
                    const QFileInfo candidate(folder.filePath(name));
                    if (!candidate.isFile() || !candidate.isReadable() || candidate.size() <= 0 ||
                        quint64(candidate.size()) > MaxBinary || isLinkOrReparsePoint(candidate.filePath())) continue;
                    cancelled(cancel);
                    const auto bytes = readFile(candidate.filePath());
                    const auto hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
                    if (!matchesDesktopProfile(title, hash)) continue;
                    hooks.profile(title, QString::fromLatin1(hash));
                    if (log) log("Using verified local ELF: " + candidate.filePath());
                    atomicWrite(session, elf, bytes, cancel);
                    state["local_elf"] = QJsonObject{{"path", candidate.filePath()},
                                                     {"sha256", QString::fromLatin1(hash)}};
                    return;
                }
            }
            if (keyPath.isEmpty() && inputs.sharedKeys) {
                QFile source(executable);
                require(source.open(QIODevice::ReadOnly), "Cannot read the selected game executable.");
                const auto header = source.read(12);
                if (header.size() == 12 && header.startsWith(QByteArrayView("SCE\0\0\0\0\x02", 8)) &&
                    be16(header, 10) == 1 && !(be16(header, 8) & 0x8000))
                    keyFile();
            }
            const auto bytes = decryptElf(executable, KeyStore::fromFile(keyPath), cancel);
            const auto digest =
                QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
            hooks.profile(title, digest);
            atomicWrite(session, elf, bytes, cancel);
        },
        [&] { return fingerprint(elf, cancel); });
    const auto digest = fileHash(elf, cancel), family = hooks.profile(title, digest);
    if (family == "quizworld-102-verified") {
        const auto names = updateAssetNames(title);
        const QDir origin(QDir(QFileInfo(executable).absolutePath()).filePath("Patched"));
        if (packagedUpdate) {
            updateAssetFingerprints(origin, names, cancel);
        } else {
            const QDir target(QDir(home).filePath("dev_hdd0/game/" + title + "/USRDIR/Patched"));
            const auto expectedBanks = updateAssetFingerprints(origin, names, cancel);
            stage(
                "stage game update banks",
                [&] {
                    for (const auto &name : names) {
                        const auto file = target.filePath(name);
                        rejectLinks(session, file);
                        if (!QFileInfo::exists(file))
                            atomicWrite(session, file, readFile(origin.filePath(name), 128 * 1024 * 1024), cancel);
                        require(fileHash(file, cancel) == expectedBanks[name].toString(),
                                "Prepared 1.02 assets changed. Start a new session.");
                    }
                },
                [&] {
                    rejectLinks(session, target.absolutePath());
                    const auto installed = updateAssetFingerprints(target, names, cancel);
                    require(installed == expectedBanks, "The selected 1.02 update banks changed. Start a new session.");
                    return installed;
                });
        }
    }
    auto flash = inputs.firmware;
    if (QFileInfo(flash).isFile()) {
        flash = QDir(home).filePath("dev_flash");
        stage(
            "install firmware",
            [&] {
                extractFirmware(inputs.firmware, home, KeyStore::fromFile(keyFile()), log, cancel,
                                hooks.firmware);
            },
            [&] { return treeFingerprint(flash, cancel); });
    }
    hooks.firmware(flash);
    state["profile"] = QJsonObject{{"game", gameId}, {"title_id", title},
                                    {"elf_sha256", digest}, {"adapter_family", family}};
    state["paths"] = QJsonObject{{"game_root", QFileInfo(game).canonicalFilePath()},
                                 {"dev_flash", QFileInfo(flash).canonicalFilePath()},
                                 {"eboot_elf", QFileInfo(elf).canonicalFilePath()}};
    state["import_complete"] = true;
    save();
    if (log)
        log("Native import complete. Code generation and build are separate stages.");
    return state;
}
} // namespace prepare
