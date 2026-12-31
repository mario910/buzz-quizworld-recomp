#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

namespace studio::pack { class Archive; }
namespace studio::mods {
// A project exports its source EDAT and reusable archives side by side.
// Only the deployed game cache has to satisfy the original EBOOT layout.
QString split(const QString &source, const QString &out, const QString &content,
              const QStringList &extra = {}, bool narrated = false);
QJsonArray list(const QString &runtime);
QJsonObject tool(const QString &runtime, const QString &id, QJsonObject inputs = {}, QString out = {});
QJsonObject runStudioTool(const QString &, pack::Archive &, const QJsonObject &, QByteArray, QJsonObject, QString, QString sourceDir = {});
void exportClassic(const QString &path);
QString officialVersion();
inline constexpr char officialRepository[] = "mario910/buzz-mods";
inline constexpr char communityRepository[] = "eftsev/BuzzQWMods";
QJsonArray treeAssets(const QString &repository, const QJsonObject &tree);
QJsonObject packageMetadata(const QJsonObject &asset, const QByteArray &bytes);
QString catalogUrl(const QString &repository, const QJsonObject &release);
QJsonArray catalogAssets(const QString &repository, const QJsonObject &catalog);
QJsonArray catalogAssets(const QJsonObject &catalog);
QString githubRepository(QString input);
QJsonArray releaseAssets(const QString &repository, const QJsonObject &release);
bool verifyDownload(const QJsonObject &asset, const QByteArray &bytes);
QJsonObject inspect(const QString &path);
bool updateOfficial(const QString &runtime);
void installClassic(const QString &runtime);
// Called by the pack installer while holding its runtime lock.
void ensureClassicLocked(const QString &runtime);
inline constexpr char classicGuard[] = "if not IncludeScript('@buzz-port/mod','buzz.classic-expansion') then return end\n";
QString installGlobeAudio(const QString &runtime, const QString &disc);
void install(const QString &runtime, const QString &file);
void uninstall(const QString &runtime, const QString &id);
void rollbackResources(const QString &runtime, const QString &id);
void enable(const QString &runtime, const QString &id, bool enabled);
QStringList rounds(const QString &runtime, const QStringList &ids, const QString &code);
void deploy(const QString &runtime, const QString &source, const QString &destination, bool bundled);
} // namespace studio::mods
