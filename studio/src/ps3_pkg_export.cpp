#include <QDirIterator>
#include <QRegularExpression>
#include "ps3_pkg_export.h"
#include "ps3_source.h"
#include "ps4_pkg.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QtEndian>
#include <stdexcept>

namespace studio::ps3 {
namespace {
QString tr(const char *text) { return QCoreApplication::translate("PackPkg", text); }
[[noreturn]] void fail(const QString &message) { throw std::runtime_error(message.toStdString()); }

// Published platform constants (not title or buyer specific), as in ps3_source.cpp.
const QByteArray omacKey2 = QByteArray::fromHex("6ba52976efda16ef3c339fb2971e256b");
const QByteArray omacKey3 = QByteArray::fromHex("9b515feacf75064981aa604d91a54e97");
const QByteArray edatKey0 = QByteArray::fromHex("be959ca8308defa2e5e180c63712a9ae");
const QByteArray edatKey1 = QByteArray::fromHex("4ca9c14b01c95309969bec68aa0bc081");
const QByteArray edataTag("EDATA 3.1.0.W\0\0\0", 16);
constexpr quint32 flagEncryptedKey = 0x8, flag10 = 0x10, flag20 = 0x20, flagCompressed = 0x1,
                  flagDebug = 0x80000000u, flagSdat = 0x01000000u;

quint32 be32(const QByteArray &b, int at) { return qFromBigEndian<quint32>(b.constData() + at); }
quint64 be64(const QByteArray &b, int at) { return qFromBigEndian<quint64>(b.constData() + at); }
QByteArray put32(quint32 v) {
    QByteArray b(4, '\0');
    qToBigEndian(v, b.data());
    return b;
}
QByteArray put64(quint64 v) {
    QByteArray b(8, '\0');
    qToBigEndian(v, b.data());
    return b;
}
QByteArray xorBytes(QByteArray a, const QByteArray &b) {
    for (int i = 0; i < a.size() && i < b.size(); ++i)
        a[i] = char(a[i] ^ b[i]);
    return a;
}
QByteArray ecb(const QByteArray &key, const QByteArray &data, bool encrypt = true) {
    return ps4::aesEcb(data, key, encrypt);
}

struct Npd {
    QByteArray header;
    quint32 version = 0, flags = 0, blockSize = 0;
    quint64 size = 0;
    int metaSize = 0x10;
    quint64 blocks = 0;
    explicit Npd(const QByteArray &data) {
        if (data.size() < 0x100 || !data.startsWith(QByteArray("NPD\0", 4)))
            fail(tr("Not an EDAT file."));
        header = data.left(0x100);
        version = be32(header, 4);
        flags = be32(header, 0x80);
        blockSize = be32(header, 0x84);
        size = be64(header, 0x88);
        if (flags & (flagCompressed | flagDebug) || !blockSize || blockSize % 16 || blockSize > 16u << 20)
            fail(tr("Unsupported EDAT layout."));
        metaSize = (flags & flag20) ? 0x20 : 0x10;
        blocks = (size + blockSize - 1) / blockSize;
    }
    QByteArray erk() const { return version == 4 ? edatKey1 : edatKey0; }
    QByteArray iv() const { return version <= 1 ? QByteArray(16, '\0') : header.mid(0x40, 16); }
    qint64 blockLength(quint64 i) const {
        return (i + 1 < blocks || size % blockSize == 0) ? blockSize : qint64(size % blockSize);
    }
    // Block cipher key and hash key.
    QPair<QByteArray, QByteArray> keys(const QByteArray &key, quint64 i) const {
        const auto seed = (version > 1 ? header.mid(0x60, 12) : QByteArray(12, '\0')) + put32(quint32(i));
        const auto block = ecb(key, seed);
        const auto hashSeed = (flags & flag10) ? ecb(key, block) : block;
        if (flags & flagEncryptedKey)
            return {ecb(erk(), block, false), ecb(erk(), hashSeed, false)};
        return {block, hashSeed};
    }
    QByteArray mac(const QByteArray &hashKey, const QByteArray &data) const {
        if (!(flags & flag10))
            return aesCmac(hashKey, data);
        return QMessageAuthenticationCode::hash(data, (flags & flag20) ? hashKey + QByteArray(4, '\0') : hashKey,
                                                QCryptographicHash::Sha1);
    }
    QByteArray headerKey(const QByteArray &key) const {
        return (flags & flagEncryptedKey) ? ecb(erk(), key, false) : key;
    }
};

QByteArray encryptNpd(QByteArray header, const QByteArray &plain, const QByteArray &key) {
    header.replace(0x88, 8, put64(quint64(plain.size())));
    const Npd n(header);
    QByteArray metas, body;
    QVector<QByteArray> data;
    for (quint64 i = 0; i < n.blocks; ++i) {
        auto chunk = plain.mid(qint64(i * n.blockSize), n.blockSize);
        while (chunk.size() % 16)
            chunk += '\0';
        const auto [cipherKey, hashKey] = n.keys(key, i);
        const auto encrypted = ps4::aesCbc(chunk, cipherKey, n.iv(), true);
        const auto mac = n.mac(hashKey, encrypted);
        QByteArray meta;
        if (n.metaSize == 0x20) {
            // Stored hash = xor of the halves; the second half starts with the rest of the 20-byte HMAC.
            const auto second = mac.mid(16, 4) + QByteArray(12, '\0');
            meta = xorBytes(mac.left(16), second) + second;
        } else {
            meta = mac.left(16);
        }
        metas += meta;
        if (n.flags & flag20)
            body += meta + encrypted;
        else
            data << encrypted;
    }
    if (!(n.flags & flag20)) {
        body = metas;
        for (const auto &d : data)
            body += d;
    }
    const auto headerKey = n.headerKey(key);
    header.replace(0x90, 16, aesCmac(headerKey, metas));
    header.replace(0xA0, 16, aesCmac(headerKey, header.left(0xA0)));
    return header + body;
}

} // namespace

GameKey packageKey() {
    const auto path = qEnvironmentVariable("BUZZ_STUDIO_PKG_KEY_FILE",
                                            QSettings().value("build/packageKeyFile").toString());
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() != 16)
        fail(tr("Select a 16-byte package key file in Studio or set BUZZ_STUDIO_PKG_KEY_FILE."));
    QByteArray layout(0x100, '\0');
    layout.replace(0, 4, QByteArray("NPD\0", 4));
    layout.replace(4, 4, put32(3));
    layout.replace(8, 4, put32(3));
    layout.replace(12, 4, put32(0));
    layout.replace(0x80, 4, put32(0));
    layout.replace(0x84, 4, put32(0x4000));
    return {file.readAll(), layout};
}

QByteArray decryptNpd(const QByteArray &data, const QByteArray &key) {
    const Npd n(data);
    QByteArray out;
    const bool leads = n.flags & flag20;
    for (quint64 i = 0; i < n.blocks; ++i) {
        const qint64 metaAt = leads ? 0x100 + qint64(i) * (n.metaSize + n.blockSize) : 0x100 + qint64(i) * n.metaSize;
        const qint64 dataAt = leads ? metaAt + n.metaSize
                                    : 0x100 + qint64(n.blocks) * n.metaSize + qint64(i) * n.blockSize;
        const auto length = n.blockLength(i), padded = (length + 15) & ~qint64(15);
        const auto meta = data.mid(metaAt, n.metaSize), encrypted = data.mid(dataAt, padded);
        if (meta.size() != n.metaSize || encrypted.size() != padded)
            fail(tr("The EDAT file is cut short."));
        const auto [cipherKey, hashKey] = n.keys(key, i);
        const auto expected = n.metaSize == 0x20 ? xorBytes(meta.left(16), meta.mid(16, 16)) : meta.left(16);
        if (n.mac(hashKey, encrypted).left(16) != expected)
            fail(tr("The EDAT file is damaged or the key is wrong (block %1).").arg(i));
        out += ps4::aesCbc(encrypted, cipherKey, n.iv(), false).left(length);
    }
    return out;
}

QByteArray makeFreeEdat(const QByteArray &plain, const QString &fileName, const QByteArray &contentId,
                        const GameKey &key) {
    if (!key.valid())
        fail(tr("No game key for the PKG."));
    const auto name = fileName.toUtf8();
    QByteArray header(0x100, '\0');
    header.replace(0, 0x10, key.layout.left(0x10)); // "NPD\0", version, license (3 = free), type
    header.replace(0x10, 0x30, contentId.leftJustified(0x30, '\0', true));
    header.replace(0x40, 16, QCryptographicHash::hash("digest" + contentId + name, QCryptographicHash::Sha1).left(16));
    header.replace(0x50, 16, aesCmac(omacKey3, header.mid(0x10, 0x30) + name));
    header.replace(0x60, 16, aesCmac(xorBytes(key.klic, omacKey2), header.left(0x60)));
    header.replace(0x70, 16, key.layout.mid(0x70, 16));
    header.replace(0x80, 8, key.layout.mid(0x80, 8)); // flags, block size
    const auto data = encryptNpd(header, plain, key.klic) + edataTag;
    // Check it the way the game (and RPCS3) will: hashes, then every block.
    if (aesCmac(xorBytes(key.klic, omacKey2), data.left(0x60)) != data.mid(0x60, 16) ||
        aesCmac(omacKey3, data.mid(0x10, 0x30) + name) != data.mid(0x50, 16) || decryptNpd(data, key.klic) != plain)
        fail(tr("The encrypted pack did not verify."));
    return data;
}

void writeDebugPkg(const QString &path, const QByteArray &contentId, const QVector<PkgItem> &items) {
    const qint64 tableSize = 32 * items.size();
    QByteArray names;
    QVector<qint64> nameAt, dataAt;
    for (const auto &item : items) {
        const auto name = item.name.toUtf8();
        nameAt << tableSize + names.size();
        names += name + QByteArray((16 - name.size() % 16) % 16, '\0');
    }
    qint64 cursor = tableSize + names.size();
    QCryptographicHash qaHash(QCryptographicHash::Sha1);
    qaHash.addData(contentId);
    for (const auto &item : items) {
        dataAt << cursor;
        cursor += (item.data.size() + 15) & ~qint64(15);
        qaHash.addData(item.name.toUtf8() + put64(quint64(item.data.size())));
    }
    const qint64 dataSize = cursor;
    QByteArray table;
    for (int i = 0; i < items.size(); ++i) {
        const quint32 kind = 0x80000000u | (items[i].folder ? 4u : 3u); // 3 file, 4 folder; overwrite
        table += put32(quint32(nameAt[i])) + put32(quint32(items[i].name.toUtf8().size())) +
                 put64(items[i].folder ? 0 : quint64(dataAt[i])) + put64(quint64(items[i].data.size())) +
                 put32(kind) + put32(0);
    }
    qaHash.addData(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8());
    const auto qa = qaHash.result().left(16);

    const qint64 metaOffset = 0xC0, dataOffset = 0x140, trailer = 0x60;
    const qint64 total = dataOffset + dataSize + trailer;
    const auto meta = put32(1) + put32(4) + put32(3) + put32(2) + put32(4) + put32(4) + put32(4) + put32(8) +
                      put64(quint64(total));
    QByteArray header(0xC0, '\0');
    header.replace(0, 4, QByteArray("\x7fPKG", 4));
    header.replace(4, 4, QByteArray("\x00\x00\x00\x01", 4)); // debug revision, PS3 type
    header.replace(8, 32, put32(quint32(metaOffset)) + put32(3) + put32(quint32(meta.size())) +
                              put32(quint32(items.size())) + put64(quint64(total)) + put64(quint64(dataOffset)));
    header.replace(0x28, 8, put64(quint64(dataSize)));
    header.replace(0x30, contentId.size(), contentId);
    header.replace(0x60, 16, qa);
    header.replace(0x80, 16, QCryptographicHash::hash(header.left(0x80), QCryptographicHash::Sha1).left(16));

    QCryptographicHash base(QCryptographicHash::Sha1);
    const auto seed = qa.left(8).repeated(2) + qa.mid(8).repeated(2) + QByteArray(24, '\0');
    quint64 block = 0;
    const auto encrypt = [&](QByteArray chunk) {
        while (chunk.size() % 16)
            chunk += '\0';
        for (qint64 i = 0; i < chunk.size(); i += 16, ++block) {
            const auto stream = QCryptographicHash::hash(seed + put64(block), QCryptographicHash::Sha1);
            for (int j = 0; j < 16; ++j)
                chunk[i + j] = char(chunk[i + j] ^ stream[j]);
        }
        return chunk;
    };
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        fail(out.errorString());
    QCryptographicHash fileHash(QCryptographicHash::Sha1);
    const auto put = [&](const QByteArray &bytes) {
        if (out.write(bytes) != bytes.size())
            fail(out.errorString());
        fileHash.addData(bytes);
    };
    put(header);
    put(meta);
    put(QByteArray(dataOffset - metaOffset - meta.size(), '\0'));
    put(encrypt(table + names));
    for (const auto &item : items)
        if (!item.folder)
            put(encrypt(item.data));
    if (out.write(fileHash.result() + QByteArray(trailer - 20, '\0')) != trailer)
        fail(out.errorString());
    if (!out.commit())
        fail(out.errorString());
}

void writeModPackage(const QString &path, const QString &title, const QStringList &folders) {
    if (!QRegularExpression("^(BCES[0-9]{5}|BCUS[0-9]{5})$").match(title).hasMatch())
        fail(tr("Invalid title ID."));
    QVector<PkgItem> items{{"USRDIR", {}, true}};
    QSet<QString> files, dirs;
    qint64 size = 0;
    for (const auto &folder : folders) {
        QDir root(folder);
        const QString usr = root.filePath("USRDIR");
        if (!QDir(usr).exists() || QFileInfo(usr).isSymLink()) fail(usr);
        QDirIterator it(usr, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        const auto count = files.size();
        while (it.hasNext()) {
            QFile f(it.next());
            const QString name = root.relativeFilePath(f.fileName());
            const auto key = name.toCaseFolded();
            if (!name.startsWith("USRDIR/") || name.contains("..") || name.contains(':') ||
                name.contains('\\') || files.contains(key) || dirs.contains(key) ||
                key.endsWith("/eboot.bin") || key.endsWith(".self") || key.endsWith(".sprx"))
                fail(tr("Unsafe or conflicting package entry: ") + name);
            QString dir = "USRDIR";
            const auto parts = name.split('/');
            for (int i = 1; i + 1 < parts.size(); ++i) {
                dir += "/" + parts[i];
                if (files.contains(dir.toCaseFolded())) fail(dir);
                if (!dirs.contains(dir.toCaseFolded())) items.push_back({dir, {}, true});
                dirs.insert(dir.toCaseFolded());
            }
            if (!f.open(QIODevice::ReadOnly) || (size += f.size()) > 512 * 1024 * 1024)
                fail(tr("Cannot read mod data or combined size exceeds 512 MiB.") + name);
            const auto data = f.readAll();
            if (data.size() != f.size()) fail(name);
            items.push_back({name, data, false});
            files.insert(key);
        }
        if (files.size() == count) fail(tr("Empty USRDIR in ") + folder);
    }
    if (files.isEmpty()) fail(tr("Choose at least one mod folder."));
    writeDebugPkg(path, "EP9000-" + title.toLatin1() + "_00-BUZZMODPACK00001", items);
}

QString writePackPkg(const QString &pkgPath, const QString &titleId, int number, const QString &dir,
                     const QString &fileName, const QByteArray &plainPack, const GameKey &key) {
    const auto digits = QString("%1").arg(number, 4, 10, QLatin1Char('0')).right(4).toLatin1();
    const auto title = titleId.toLatin1();
    const auto edat = makeFreeEdat(plainPack, fileName, "EP9000-" + title + "_00-BUZZQPACK" + digits + "000", key);
    writeDebugPkg(pkgPath, "EP9000-" + title + "_00-BUZZQPACK" + digits + "PKG",
                  {{"USRDIR", {}, true},
                   {"USRDIR/" + dir, {}, true},
                   {"USRDIR/" + dir + "/" + fileName, edat, false}});
    return pkgPath;
}

} // namespace studio::ps3
