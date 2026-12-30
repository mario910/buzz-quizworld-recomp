#pragma once
#include "pack_format.h"
#include <QSaveFile>
#include <QSet>
#include <QVariant>
#include <QVector>

namespace studio::pack {
void put(QByteArray &out, quint64 value, int bytes, bool be = false);
void patch(QByteArray &out, int offset, quint64 value, int bytes, bool be = false);
struct Huffman {
    QByteArray header, stream;
};
Huffman encodeHuffman(const QStringList &strings);
bool unsupportedPackCharacter(QChar c);
struct LuaLocal {
    QByteArray name;
    quint32 start = 0, end = 0;
};
struct LuaProto {
    QByteArray source;
    quint32 firstLine = 0, lastLine = 0;
    quint8 upvalues = 0, parameters = 0, vararg = 0, stack = 0;
    QVector<quint32> code, lines;
    QVector<QVariant> constants;
    QVector<LuaProto> children;
    QVector<LuaLocal> locals;
    QVector<QByteArray> names;
};
LuaProto readLua(const QByteArray &bytes);
QByteArray writeLua(const LuaProto &proto);
struct Call {
    QStringList path;
    QVariantList arguments;
};
QByteArray script(const QVector<Call> &calls);
int replaceConstants(LuaProto &proto, const QMap<QString, QString> &strings, int oldPack, int newPack);
struct Category {
    int id = 0, parent = 0, media = 0, text = 0, pack = 0, round = 0;
    QString name, key;
};
QVector<Category> readCategories(const QByteArray &bytes);
inline constexpr int FirstMovieAsset = 20000, LegacyMovieAssetsPerPack = 512, MovieAssetsPerPack = 2048;
inline constexpr int CustomPackSlots = 10000 - 101;
inline constexpr int FirstMusicAsset = FirstMovieAsset + CustomPackSlots * LegacyMovieAssetsPerPack;
inline constexpr int MusicAssetsPerPack = 65536;
// Keep existing movie and music asset IDs stable across installed packs.
inline constexpr int FirstExtendedMovieAsset = FirstMusicAsset + CustomPackSlots * MusicAssetsPerPack;
inline constexpr int movieAssetId(int pack, int index) {
    const int packIndex = pack - 101;
    if (index < LegacyMovieAssetsPerPack)
        return FirstMovieAsset + packIndex * LegacyMovieAssetsPerPack + index;
    return FirstExtendedMovieAsset + packIndex * (MovieAssetsPerPack - LegacyMovieAssetsPerPack) +
           index - LegacyMovieAssetsPerPack;
}
struct RoundQuestion {
    quint32 id = 0, speech = 0;
    QString text, topic;
    QStringList answers; // Correct first.
    int difficulty = 2, root = 0, category = 0, picture = 0, movie = 0, music = 0;
    // Bit i marks answers[i] as correct; 0 means only answers[0] (the usual case).
    int correctMask = 0;
    // Quiz TV picture answers: pics001 slot of each answer, in answers order, plus
    // the sheet number (2 = pics002.sdi) and 1-based group of five frames there
    // (an overview, then the four answer pictures).
    QVector<int> answerPictures;
    int musicReference = 0; // Unique picker key, resolved to the shared stream.
    int answerSheet = 0, answerGroup = 0;
};
struct RoundBytes {
    QByteArray header, stream, little, big;
};
RoundBytes writeRound(const QString &name, const QString &language, int pack, int round, int rounds,
                      const QVector<RoundQuestion> &questions);
QByteArray swapRound(const QByteArray &little);
using Entries = QVector<QPair<QString, QByteArray>>;
class ArchiveWriter {
    QSaveFile file_;
    QByteArray central_;
    QSet<QString> names_;
    void write(const QByteArray &bytes);

  public:
    explicit ArchiveWriter(const QString &path);
    void add(const QString &path, const QByteArray &data);
    void commit();
};
void writeArchive(const QString &path, const Entries &entries);
QByteArray namedIndex(const QStringList &lines);
} // namespace studio::pack
