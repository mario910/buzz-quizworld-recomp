#pragma once

#include "omnivoice_runtime.h"
#include <QDir>

namespace studio {
struct UpscaleRuntime {
    enum class Origin { None, Studio, OmniVoice, System, Custom };
    QString python;
    Origin origin = Origin::None;
    omnivoice::Backend backend = omnivoice::Backend::Cpu;
};

struct UpscaleFootprint {
    qint64 download = 0, installed = 0, required = 0; // Decimal MB
    void add(UpscaleFootprint other) {
        download += other.download;
        installed += other.installed;
        required += other.required;
    }
};

QDir upscaleEngineDirectory();
bool canInstallUpscaleRuntime();
qint64 upscaleAvailableMb();
UpscaleFootprint upscaleRuntimeFootprint(omnivoice::Backend backend);
UpscaleRuntime findUpscaleRuntime(const std::atomic_bool &cancel, const QString &custom = {});
enum class UpscaleStage { InstallingPython, InstallingPackages, DownloadingModels, Processing };
UpscaleRuntime installUpscaleRuntime(omnivoice::Backend backend, const std::atomic_bool &cancel,
                                    const std::function<void(UpscaleStage)> &stage);
} // namespace studio
