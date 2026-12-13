#include "media_upscale_runtime.h"
#include "media_upscale.h"
#include "media_tools.h"
#include "omnivoice.h"
#include "pack_format.h"
#include "python_setup.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QTemporaryDir>

namespace studio {
namespace {
using Backend = omnivoice::Backend;
using Origin = UpscaleRuntime::Origin;
constexpr auto estimateUnit = 1000000;

QString runtimeManifest() { return upscaleEngineDirectory().filePath("runtime/runtime.json"); }

QProcessEnvironment pythonEnvironment() {
    auto env = QProcessEnvironment::systemEnvironment();
    if (env.contains("APPIMAGE"))
        env.remove("LD_LIBRARY_PATH");
    return env;
}

UpscaleRuntime probe(const QString &python, Origin origin, const std::atomic_bool &cancel) {
    if (cancel.load() || !QFileInfo(python).isExecutable() ||
        QDir::fromNativeSeparators(python).contains("/WindowsApps/", Qt::CaseInsensitive))
        return {};
    static const QString code =
        "import torch, numpy, PIL, inspect\n"
        "assert 'weights_only' in inspect.signature(torch.load).parameters\n"
        "with torch.inference_mode():\n"
        "    device = 'cuda' if torch.cuda.is_available() else 'cpu'\n"
        "    assert (torch.ones(1, device=device) + 1).item() == 2\n"
        "    print('rocm' if device == 'cuda' and torch.version.hip else device)\n";
    const auto checked = pythonSetup::run(python, {"-B", "-c", code}, QDir::temp(), pythonEnvironment(),
                                          cancel, 30000);
    if (!checked.ok)
        return {};
    const auto device = checked.output.trimmed().split('\n').last().trimmed();
    const auto backend = device == "rocm" ? Backend::Rocm : device == "cuda" ? Backend::Cuda : Backend::Cpu;
    return {python, origin, backend};
}

QString installedPython() {
    QFile file(runtimeManifest());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.read(8192)).object().value("python").toString();
}

[[noreturn]] void setupFailed(const QByteArray &details = {}) {
    pack::fail(upscaleText("Nie udało się przygotować środowiska RealBasicVSR.") +
               (details.isEmpty() ? QString() : "\n" + QString::fromUtf8(details).trimmed().right(1500)));
}
} // namespace

QDir upscaleEngineDirectory() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/media-upscale");
}

bool canInstallUpscaleRuntime() { return canInstallOmniVoice(); }

qint64 upscaleAvailableMb() {
    auto path = upscaleEngineDirectory().absolutePath();
    while (!QFileInfo::exists(path)) {
        const auto parent = QFileInfo(path).absolutePath();
        if (parent == path)
            return -1;
        path = parent;
    }
    const auto bytes = QStorageInfo(path).bytesAvailable();
    return bytes < 0 ? -1 : bytes / estimateUnit;
}

UpscaleFootprint upscaleRuntimeFootprint(Backend backend) {
    // Estimates cover the pinned wheels, managed Python and its dependencies. The model
    // and any other engine are accounted for separately. The last number includes temporary files.
#ifdef Q_OS_WIN
    switch (backend) {
    case Backend::Cpu: return {195, 650, 1250};
    case Backend::Cuda: return {3700, 7650, 12000};
    case Backend::Rocm: return {2400, 6300, 9500};
    }
#else
    switch (backend) {
    case Backend::Cpu: return {300, 925, 1600};
    case Backend::Cuda: return {4400, 7800, 13500};
    case Backend::Rocm: return {3900, 9500, 15500};
    }
#endif
    return {};
}

UpscaleRuntime findUpscaleRuntime(const std::atomic_bool &cancel, const QString &custom) {
    if (!custom.isEmpty())
        return probe(custom, Origin::Custom, cancel);
    QSet<QString> tried;
    for (const auto &[python, origin] : {qMakePair(QSettings().value("upscale/python").toString(), Origin::Custom),
        qMakePair(installedPython(), Origin::Studio), qMakePair(omniVoicePython(), Origin::OmniVoice),
        qMakePair(QStandardPaths::findExecutable("python3"), Origin::System),
        qMakePair(QStandardPaths::findExecutable("python"), Origin::System)}) {
        if (cancel.load())
            break;
        if (python.isEmpty() || tried.contains(python))
            continue;
        tried.insert(python);
        const auto candidate = probe(python, origin, cancel);
        if (!candidate.python.isEmpty())
            return candidate;
    }
    return {};
}

UpscaleRuntime installUpscaleRuntime(Backend backend, const std::atomic_bool &cancel,
                                    const std::function<void(UpscaleStage)> &stage) {
    pack::checkCancelled(&cancel);
    const QDir root(upscaleEngineDirectory().filePath("runtime"));
    if (!canInstallUpscaleRuntime() || !QDir().mkpath(root.absolutePath()))
        setupFailed();
    QLockFile lock(root.filePath("install.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        pack::fail(upscaleText("Inne okno Studio już instaluje środowisko RealBasicVSR."));
    const auto existing = probe(installedPython(), Origin::Studio, cancel);
    if (!existing.python.isEmpty() && existing.backend == backend)
        return existing;
    const auto free = upscaleAvailableMb();
    if (free >= 0 && free < upscaleRuntimeFootprint(backend).required)
        pack::fail(upscaleText("Za mało wolnego miejsca na instalację środowiska."));

    QTemporaryDir installation(root.filePath("environment-XXXXXX"));
    QTemporaryDir scratch(root.filePath("setup-XXXXXX"));
    if (!installation.isValid() || !scratch.isValid())
        setupFailed();
    const QDir finalDir(installation.path());
    auto env = pythonEnvironment();
    env.insert("UV_PYTHON_INSTALL_DIR", finalDir.filePath("python"));
    env.insert("UV_CACHE_DIR", scratch.filePath("cache"));
    env.insert("TMPDIR", scratch.path());
    env.insert("TEMP", scratch.path());
    env.insert("TMP", scratch.path());
    // Do not install tools into the user's PATH or write to a global pip environment.
    env.insert("UV_PYTHON_BIN_DIR", scratch.filePath("bin"));
    const auto uv = scratch.filePath("uv.exe");
    stage(UpscaleStage::InstallingPython);
    const auto bootstrap = pythonSetup::downloadUv(uv, cancel);
    if (!bootstrap.ok)
        setupFailed(bootstrap.output);
    const auto runUv = [&](const QStringList &args) {
        return pythonSetup::run(uv, QStringList{"--no-config", "--no-progress"} + args, finalDir, env, cancel);
    };
    const QDir venv(finalDir.filePath("venv"));
    const auto created = runUv({"venv", "--managed-python", "--python", "3.12", venv.path()});
    if (!created.ok)
        setupFailed(created.output);
    stage(UpscaleStage::InstallingPackages);
    const auto executable = pythonSetup::environmentPython(venv);
    // The Windows 2.8 CPU wheel includes large static development libraries.
    const auto packages = backend == Backend::Cpu ? QStringList{"--torch-backend", "cpu", "torch==2.9.1+cpu"}
                                                   : omnivoice::torchPackages(backend, false);
    const auto installed = runUv(QStringList{"pip", "install", "--link-mode", "hardlink", "--python", executable} +
        packages + QStringList{"numpy==2.2.6", "pillow==12.2.0"});
    if (!installed.ok)
        setupFailed(installed.output);
    const auto ready = probe(executable, Origin::Studio, cancel);
    if (ready.python.isEmpty() || ready.backend != backend)
        pack::fail(upscaleText("Nie udało się uruchomić RealBasicVSR na wybranym urządzeniu."));
    pack::checkCancelled(&cancel);
    QSaveFile manifest(runtimeManifest());
    const auto json = QJsonDocument(QJsonObject{{"python", executable}}).toJson();
    if (!manifest.open(QIODevice::WriteOnly) || manifest.write(json) != json.size() || !manifest.commit())
        setupFailed();
    installation.setAutoRemove(false);
    return ready;
}
} // namespace studio
