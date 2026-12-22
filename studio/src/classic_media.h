#pragma once
#include "document.h"
#include <atomic>

namespace studio::pack {
class ArchiveWriter;
struct ClassicMedia {
    QString loop, movie;
};
QString classicTitle(const QString &type, const QString &language);
QString hostIntroduction(const QString &type, const QString &language);
ClassicMedia exportClassicMedia(ArchiveWriter &writer, const QVector<Question> &questions,
                                const QString &type, const QString &language, const QString &contentCode,
                                const QByteArray &model,
                                const QString &ffmpeg, const std::atomic_bool *cancel, const QString &introVoice = {});
} // namespace studio::pack
