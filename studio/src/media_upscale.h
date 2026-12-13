#pragma once

#include "media_upscale_runtime.h"
#include <QMap>
#include <QSize>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

namespace studio {
QString upscaleText(const char *text);
enum class VideoUpscaler { RealBasicVsr, RealEsrgan };
enum class UpscaleScope { Current, LastImport, Project };

struct UpscaleInput {
    QString path;
    bool video = false;
};
struct UpscaleOptions {
    bool images = true;
    bool videos = true;
    bool lowResolutionOnly = true;
    bool installEsrgan = false;
    bool downloadBasicVsr = false;
    VideoUpscaler videoModel = VideoUpscaler::RealBasicVsr;
    QString python;
    std::optional<omnivoice::Backend> installBasicRuntime;
};
struct UpscaleResult {
    QMap<QString, QString> images, videos;
    QStringList errors;
    int failed = 0, skipped = 0;
    bool cancelled = false;
};
QString realEsrganExecutable();
bool realBasicVsrDownloaded();
UpscaleFootprint upscaleInstallFootprint(const UpscaleOptions &options);
QString mediaProbeExecutable(const QString &ffmpeg);
QSize mediaResolution(const UpscaleInput &input, const QString &ffprobe, const std::atomic_bool *cancel = nullptr);
bool isLowResolution(const QSize &size);
UpscaleResult upscaleMedia(const QVector<UpscaleInput> &files, const UpscaleOptions &options,
                           const QString &ffmpeg, const std::atomic_bool &cancel,
                           const std::function<void(int, int)> &progress, const std::function<void(UpscaleStage)> &stage);
} // namespace studio
