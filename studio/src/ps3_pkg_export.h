#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace studio::ps3 {
struct GameKey {
    QByteArray klic, layout;
    bool valid() const { return klic.size() == 16 && layout.size() == 0x100; }
};

GameKey packageKey();

// `plain` (the pack archive) as a free-license EDAT named `fileName`, checked by decrypting it again.
QByteArray makeFreeEdat(const QByteArray &plain, const QString &fileName, const QByteArray &contentId,
                        const GameKey &key);
// Decrypts an NPD file with `key` (every block's hash checked). Throws on a wrong key or damage.
QByteArray decryptNpd(const QByteArray &data, const QByteArray &key);

struct PkgItem {
    QString name;    // e.g. "USRDIR/PACK0110/GRCPACK0110.edat"
    QByteArray data; // empty with folder = true
    bool folder = false;
};
// A debug-type PS3 package (SHA-1 keystream from the header's QA digest). Written through a temporary file.
void writeModPackage(const QString &path, const QString &title, const QStringList &folders);
void writeDebugPkg(const QString &path, const QByteArray &contentId, const QVector<PkgItem> &items);

// One built pack: <dir>/<fileName> in a package with its own content ID. Returns the PKG's path.
QString writePackPkg(const QString &pkgPath, const QString &titleId, int number, const QString &dir,
                     const QString &fileName, const QByteArray &plainPack, const GameKey &key);

} // namespace studio::ps3
