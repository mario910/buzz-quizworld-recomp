#pragma once
// Reviewed desktop optimization adapters for a natively generated game.
// Native counterpart of the legacy optimized build (scripts/Build-Buzz.ps1 ->
// build-windows.ps1 -DesktopOptimizations with the profile's native switches).
#include "common.h"
#include <QJsonObject>
#include <QStringList>

namespace prepare {
struct GameOptimization {
    QStringList cmakeOptions;
    QJsonObject manifest;
};

// Generates the adapters below <generated>/analysis and returns the CMake
// options that select them. portSources is the checkout's port/ directory.
GameOptimization optimizeGame(const QString &generated, const QString &portSources, const Log &log = {},
                              const Cancel &cancel = {});

namespace opt {
struct Workspace {
    QString root;
    QString port;
};
struct AudioSources {
    QString compressor, mixer, atrac;
};
struct PpuAdapters {
    QString completion;
    QString kernelDir;
    QStringList regionalSources;
    QString regionalStudio = "OFF";
};

void portHeader(const Workspace &w, const QString &name);
void image7(const Workspace &w);
void image36(const Workspace &w);
void image39(const Workspace &w);
QString image40(const Workspace &w);
QString videoIdct(const Workspace &w);
QString spuRecords(const Workspace &w);
QString animationRuntime(const Workspace &w, const QString &fallback);
AudioSources audioKernels(const Workspace &w, bool update102, bool x86Rtz, bool arm64Local = false);
QString stagef(const Workspace &w, bool updateHost);
QString geometryPhase2(const Workspace &w);
QString geometryPhase3(const Workspace &w);
// Native completion, slot selector and slot join, then the regional kernels.
PpuAdapters ppuAdapters(const Workspace &w, bool scene, bool studio);
// Regional PPU scene, job and studio kernels bound by reviewed native
// signatures; completion is the completion adapter replacing its chunk.
void regionalKernels(const Workspace &w, const QString &completion, PpuAdapters &adapters);
} // namespace opt
} // namespace prepare
