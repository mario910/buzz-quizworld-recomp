#include "disc.h"
#include "game_patch.h"
#ifndef BUZZ_PREPARE_CLI_ONLY
#include "wizard.h"
#endif
#include "system_keys.h"
#include "windows_child_process.h"
#include "install_folders.h"
#include <QFile>
#include "elf.h"
#include "hle_nids.h"
#include "game_catalog.h"
#include "import.h"
#include "ppu_decode.h"
#include "ppu_functions.h"
#include "ppu_emit.h"
#include "game_generate.h"
#include "game_build.h"
#include "game_optimize.h"
#include <QJsonArray>
#include "ppu_scalar.h"
#include "ppu_vector.h"
#include "session.h"
#include "spu_decode.h"
#include "spu_images.h"
#include "spu_lift.h"
#include "upscaler.h"
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>
#include <atomic>
#include <csignal>
#include <cstdio>

namespace {
static_assert(std::atomic_bool::is_always_lock_free);
std::atomic_bool interrupted{false};
void interrupt(int) {
    interrupted.store(true, std::memory_order_relaxed);
}

QString sharedSystemKeys(const QString &project, const prepare::Log &log, const prepare::Cancel &cancel) {
    const auto path = QDir(project).filePath(prepare::downloadedKeysPath);
    prepare::rejectLinks(project, path);
    if (QFileInfo::exists(path)) {
        try {
            const auto keys = prepare::KeyStore::fromFile(path);
            keys.namedKey("pup_hmac", 64);
            keys.namedKey("np_klic_key", 16);
            keys.namedKey("np_klic_free", 16);
            if (!keys.candidates(3, 0, 0).isEmpty() && !keys.candidates(1, 4, 0).isEmpty() &&
                !keys.candidates(1, 8, 0).isEmpty())
                return path;
        } catch (const std::runtime_error &) {
            // Replace an incomplete or invalid shared key cache.
        }
    }
    prepare::cancelled(cancel);
    log("Downloading and verifying the shared PS3 system keys.");
    QNetworkAccessManager network;
    QEventLoop loop;
    QString error;
    prepare::downloadSystemKeyFile(network, loop, project, [&](const QString &result) {
        error = result;
        loop.quit();
    });
    loop.exec();
    prepare::cancelled(cancel);
    prepare::require(error.isEmpty(), error);
    return path;
}

QString newBuildSession(const QDir &project) {
    return project.filePath("runtime/setup/sessions/native-" + QUuid::createUuid().toString(QUuid::Id128).left(12));
}
} // namespace

#ifdef BUZZ_PREPARE_LIBRARY
// Android: the app runs BuzzPrepare in its own process (Qt for Android needs the
// Java VM), through android_entry.cpp.
extern "C" int buzz_prepare_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
#ifndef BUZZ_PREPARE_CLI_ONLY
    if (argc == 1) return runPreparationWizard(argc, argv);
#endif
    // Set before construction: Qt for Android otherwise reads the version from the
    // Android package through JNI, which a command-line process does not have.
    QCoreApplication::setApplicationName("BuzzPrepare");
    QCoreApplication::setApplicationVersion(BUZZ_PREPARE_VERSION);
    QCoreApplication app(argc, argv);
#ifndef Q_OS_ANDROID
    if (app.arguments().value(1) == "--quiztv-codegen" || app.arguments().value(1) == "--catalog") {
        try {
            if (app.arguments()[1] == "--catalog") {
                const auto output = prepare::catalogCommand(app.arguments().mid(2));
                std::fwrite(output.constData(), 1, size_t(output.size()), stdout);
                std::fputc('\n', stdout);
            } else prepare::quizTvCodegen(app.arguments().mid(2));
            return 0;
        } catch (const std::exception &error) {
            fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    }
#endif
    QCommandLineParser parser;
    parser.setApplicationDescription(
        "Native preparation commands. Start without arguments to open the wizard.");
#ifndef Q_OS_ANDROID
    parser.setApplicationDescription(parser.applicationDescription() +
        "\nUse --catalog list | versions GAME | identify ELF [TITLE] | compare FAMILY FAMILY | "
        "scan LIBRARY [PROJECT] for the embedded game profiles.");
#endif
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions(
        {QCommandLineOption("import-game", "Import a game ISO/dump into a native preparation session.",
                            "path"),
         QCommandLineOption("firmware", "Firmware PUP or installed dev_flash for import.", "path"),
         QCommandLineOption(QStringList{"update", "game-elf"}, "Optional PS3 update or local game ELF.", "path"),
         QCommandLineOption("resume", "Resume the native import session selected with --out."),
         QCommandLineOption("analyze-elf", "Generate PPU load/OPD/import metadata from a decrypted ELF.",
                            "file"),
         QCommandLineOption("extract-spu", "Extract and fingerprint embedded SPU ELF images.", "file"),
         QCommandLineOption("find-ppu-functions", "Discover function bounds in a PPU ELF.", "file"),
         QCommandLineOption("lift-ppu", "Generate native PPU C++ sources from a decrypted ELF.", "file"),
         QCommandLineOption("generate-game", "Generate the native sources for a verified game ELF.", "file"),
         QCommandLineOption("optimize-game", "Generate the reviewed desktop optimization adapters for generated sources.",
                            "directory"),
         QCommandLineOption("build-game", "Prepare a game ISO/dump and publish a standalone native game.", "path"),
         QCommandLineOption("desktop-game", "Require the selected disc to match this game.", "game"),
         QCommandLineOption("rebuild-game", "Rebuild the installed standalone game using this source bundle."),
         QCommandLineOption("install-upscaler", "Install the verified Real-ESRGAN release into a game runtime.", "directory"),
         QCommandLineOption("upscaler-archive", "Use a local copy of the pinned Real-ESRGAN ZIP.", "file"),
         QCommandLineOption("project", "Game source or packaged build-files directory.", "directory"),
         QCommandLineOption("native-tools", "Directory containing native build prerequisites.", "directory"),
         QCommandLineOption("jobs", "Maximum parallel compiler processes.", "count", "6"),
         QCommandLineOption("cancel-file", "Cancel if this file appears.", "path"),
         QCommandLineOption("port-sources", "Directory containing the checked-in host port sources.", "directory"),
         QCommandLineOption("target", "--optimize-game adapter target: desktop or android-arm64.", "target", "desktop"),
         QCommandLineOption("ppu-code-end", "Exclusive end for initial PPU code discovery.", "address", "0x100000000"),
         QCommandLineOption("allow-incomplete-ppu", "Publish diagnostic PPU sources with traps for unresolved code."),
         QCommandLineOption("decode-ppu", "Decode raw big-endian PPU instructions to TSV.", "file"),
         QCommandLineOption("ppu-base", "Base address for raw PPU instructions.", "address", "0"),
         QCommandLineOption("show-lowering", "Add native scalar and vector C statements to --decode-ppu output."),
         QCommandLineOption("decode-spu", "Decode executable instructions from an SPU ELF.", "file"),
         QCommandLineOption("lift-spu", "Discover SPU functions and generate C code from an ELF.", "file"),
         QCommandLineOption("lift-spu-workloads", "Generate SPU C sources and workload registrations.",
                            "directory"),
         QCommandLineOption("lift-spu-raw-jobs", "Generate raw SPURS jobs from a verified game ELF.", "file"),
         QCommandLineOption("lift-multistream", "Generate MultiStream modules from a verified game ELF.",
                            "file"),
         QCommandLineOption("generate-hle-nids", "Generate HLE registrations from SDK library sources.",
                            "sdk"),
         QCommandLineOption("spu-title", "Title label for generated SPU workload registration.", "title",
                            "spu"),
         QCommandLineOption("spu-bounds", "Override discovery with a JSON array of start/end pairs.", "file"),
         QCommandLineOption("symbol-prefix", "Prefix generated SPU symbols.", "prefix"),
         QCommandLineOption("trace-spu", "Add instruction trace probes to generated SPU code."),
         QCommandLineOption("inspect-iso", "Inspect a native ISO9660/Joliet game image.", "file"),
         QCommandLineOption("disc-key-file", "Local disc key file for encrypted ISO import (raw or hex).", "file"),
         QCommandLineOption("extract-iso", "Extract a game ISO to a new directory.", "file"),
         QCommandLineOption("decrypt-elf", "Reconstruct ELF from a SELF/NPDRM input.", "file"),
         QCommandLineOption("extract-firmware", "Import and validate a firmware PUP.", "file"),
         QCommandLineOption("download-update", "Verify disc and fetch its 1.02 package.", "game"),
         QCommandLineOption("extract-update", "Extract a PS3 update package.", "file"),
         QCommandLineOption("validate-firmware", "Validate dev_flash fonts and ATRAC module.", "directory"),
         QCommandLineOption("keys", "Local private key file (values are never logged).", "file"),
         QCommandLineOption("download-shared-keys", "Download and verify the shared PS3 key sources.", "project"),
         QCommandLineOption("out", "Output file/directory.", "path"),
         QCommandLineOption("title-id", "Expected disc title ID.", "id", "BCES00647"),
         QCommandLineOption("prepare-android",
                            "Import --game with --firmware and publish DIR/workspace and DIR/runtime for Android.",
                            "directory")});
#ifdef Q_OS_WIN
    parser.addOptions({
        QCommandLineOption("launcher-play", "Start the prepared Windows game."),
        QCommandLineOption("launcher-prepare", "Prepare or update the game for RecompLauncher."),
        QCommandLineOption("offer-build-tools", "Offer to install the Windows build tools or SDK during first-time Easy Setup."),
    });
#endif
    parser.addOption(QCommandLineOption("game", "Local PS3 disc image or extracted game folder.", "path"));
    parser.process(app);
    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);
#ifdef Q_OS_WIN
    std::signal(SIGBREAK, interrupt);
#endif
    const auto cancelFile = parser.value("cancel-file");
    const prepare::Cancel cancel = [&] {
        if (interrupted.load(std::memory_order_relaxed) || (!cancelFile.isEmpty() && QFileInfo::exists(cancelFile)))
            prepare::fail("Preparation cancelled.");
    };
    if (parser.isSet("download-shared-keys")) {
        const auto root = QFileInfo(parser.value("download-shared-keys")).absoluteFilePath();
        if (!QFileInfo(root).isDir()) {
            std::fprintf(stderr, "Choose an existing Buzz project folder for the key file.\n");
            return 1;
        }
        QNetworkAccessManager network;
        QEventLoop loop;
        QString error;
        prepare::downloadSystemKeyFile(network, loop, root, [&](const QString& result) {
            error = result;
            loop.quit();
        });
        loop.exec();
        if (!error.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return 1;
        }
        return 0;
    }
#ifdef Q_OS_WIN
    if (parser.isSet("launcher-play") || parser.isSet("launcher-prepare")) {
        const auto install = QCoreApplication::applicationDirPath();
        const QDir sources(install + "/build-files");
        const auto tools = qEnvironmentVariable("BUZZ_NATIVE_TOOLS", sources.filePath("native-tools"));
        const auto studio = QDir(install).filePath("BuzzQuestionStudio.exe");
        // Easy Setup bypasses the interactive wizard. Use the same offline
        // installer on a fresh game and only update existing mods on rebuild.
        auto syncMods = [&](const QDir &game, bool fresh) {
            const auto runtime = game.filePath("runtime");
            if (!QFileInfo(studio).isFile() ||
                (!fresh && !QFileInfo::exists(runtime + "/mods/buzz.classic-expansion/info")))
                return true;
            QProcess proc;
            configureWindowsChild(proc);
            proc.setWorkingDirectory(install);
            proc.start(studio, {"--mods", fresh ? "classic" : "update-official", "--runtime", runtime});
            return proc.waitForStarted() && proc.waitForFinished(-1) &&
                   proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
        };
        if (parser.isSet("launcher-prepare")) {
            auto data = prepare::launcherData(sources);
            if (data.isEmpty())
                data = QDir(install).filePath("recompdata");
            qputenv("RECOMPLAUNCHER_DATA", data.toUtf8());
            const QDir logs(QDir(data).filePath("logs"));
            QFile report(logs.filePath("buzz-setup.log"));
            const auto log = [&](const QString &message) {
                const auto line = message.toUtf8() + '\n';
                if (report.isOpen()) report.write(line);
                std::fwrite(line.constData(), 1, line.size(), stdout);
                std::fflush(stdout);
            };
            const auto inputPath = [&](const char *name) {
                return parser.isSet(name) ? QFileInfo(parser.value(name)).absoluteFilePath() : QString();
            };
            try {
                prepare::rejectLinks(data, report.fileName());
                if (QDir().mkpath(logs.absolutePath()))
                    report.open(QIODevice::WriteOnly | QIODevice::Unbuffered);
                prepare::require(prepare::hasNativeBuildTools(tools),
                                 "Extract the complete BuzzSetup Windows ZIP before running Easy Setup.");
                prepare::Inputs inputs{inputPath("game"), inputPath("firmware"), inputPath("keys"), inputPath("update"),
                                      parser.value("jobs").toInt(), false, inputPath("disc-key-file"), true, {}};
                inputs.sharedKeys = [&] { return sharedSystemKeys(sources.absolutePath(), log, cancel); };
                const QString gameName = "BuzzQuizWorldRecomp.exe";
                const QDir game(prepare::gameDirectory(sources, gameName));
                if (QFileInfo(game.filePath(gameName)).isFile() || game.exists(".buzz-update-previous")) {
                    const auto changed = prepare::rebuildGame(sources.absolutePath(), tools, app.applicationFilePath(),
                                                               inputs.jobs, inputs, log, cancel);
                    prepare::require(syncMods(game, false), "Could not update Classic Rounds. Check Mods in BuzzSetup.");
                    log(changed ? "progress 1 Ready" : "progress 1 Already built");
                } else {
                    log("progress 0.02 Checking the Windows C++ build tools and SDK");
                    prepare::checkWindowsBuildTools(sources.absolutePath(), parser.isSet("offer-build-tools"), log, cancel);
                    prepare::require(!inputs.game.isEmpty() && !inputs.firmware.isEmpty(),
                                     "Choose your Buzz! Quiz World disc and PS3 firmware in Easy Setup.");
                    log("progress 0.1 Reading the selected inputs and preparing Buzz");
                    prepare::buildGame(inputs, sources.absolutePath(), tools, app.applicationFilePath(),
                                       newBuildSession(sources), false, log, cancel, "quizworld");
                    prepare::require(syncMods(game, true), "Could not install Classic Rounds. Check Mods in BuzzSetup.");
                    log("progress 1 Ready");
                }
                return 0;
            } catch (const std::exception &error) {
                log("Preparation stopped: " + QString::fromUtf8(error.what()));
                return 1;
            }
        }
        QProcess child;
        configureWindowsChild(child, true);
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        const QString gameName = "BuzzQuizWorldRecomp.exe";
        const QDir game(prepare::gameDirectory(sources, gameName));
        const auto exe = game.filePath(gameName);
        if (!QFileInfo(exe).isFile()) {
            std::fprintf(stderr, "Buzz is not prepared yet. Use Easy Setup in RecompLauncher or open BuzzSetup.exe.\n");
            return 1;
        }
        if (!syncMods(game, false)) {
            std::fprintf(stderr, "Could not update Classic Rounds. Check Mods in BuzzSetup.\n");
            return 1;
        }
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("BUZZ_MOD_STUDIO", studio);
        child.setProcessEnvironment(env);
        child.setProgram(exe);
        child.setArguments(parser.positionalArguments());
        child.setWorkingDirectory(game.absolutePath());
        child.start();
        if (!child.waitForStarted() || !child.waitForFinished(-1)) {
            std::fprintf(stderr, "Could not run Buzz: %s\n", qPrintable(child.errorString()));
            return 1;
        }
        return child.exitStatus() == QProcess::NormalExit ? child.exitCode() : 1;
    }
#endif
    QJsonObject result;
    auto log = [](const QString &message) {
        const auto bytes = message.toUtf8();
        std::fprintf(stderr, "%s\n", bytes.constData());
    };
    try {
        const int modes = int(parser.isSet("download-update")) + int(parser.isSet("decrypt-elf")) + int(parser.isSet("extract-firmware")) +
                          int(parser.isSet("extract-update")) + int(parser.isSet("validate-firmware")) +
                          int(parser.isSet("inspect-iso")) + int(parser.isSet("extract-iso")) +
                          int(parser.isSet("import-game")) + int(parser.isSet("analyze-elf")) +
                          int(parser.isSet("extract-spu")) + int(parser.isSet("decode-spu")) +
                          int(parser.isSet("decode-ppu")) + int(parser.isSet("find-ppu-functions")) +
                          int(parser.isSet("lift-spu")) + int(parser.isSet("lift-spu-workloads")) +
                          int(parser.isSet("lift-spu-raw-jobs")) + int(parser.isSet("lift-multistream")) +
                          int(parser.isSet("generate-hle-nids")) + int(parser.isSet("lift-ppu")) +
                          int(parser.isSet("generate-game")) + int(parser.isSet("optimize-game")) + int(parser.isSet("build-game")) + int(parser.isSet("rebuild-game")) +
                          int(parser.isSet("install-upscaler")) + int(parser.isSet("prepare-android"));
        prepare::require(modes == 1, "Select exactly one native import/validation operation.");
        prepare::require(!parser.isSet("disc-key-file") || parser.isSet("download-update") || parser.isSet("import-game") || parser.isSet("build-game") ||
                             parser.isSet("inspect-iso") || parser.isSet("extract-iso") || parser.isSet("prepare-android"),
                         "--disc-key-file requires a native ISO operation.");
        prepare::require(!parser.isSet("show-lowering") || parser.isSet("decode-ppu"),
                         "--show-lowering requires --decode-ppu.");
        prepare::require((!parser.isSet("allow-incomplete-ppu") && !parser.isSet("ppu-code-end")) ||
                             parser.isSet("lift-ppu"),
                         "--allow-incomplete-ppu and --ppu-code-end require --lift-ppu.");
        const auto out = parser.value("out");
        prepare::require(!parser.isSet("target") || parser.isSet("optimize-game"), "--target requires --optimize-game.");
        prepare::require(!parser.isSet("port-sources") || parser.isSet("generate-game") || parser.isSet("optimize-game") ||
                             parser.isSet("prepare-android"),
                         "--port-sources requires --generate-game or --optimize-game.");
        prepare::require(!parser.isSet("upscaler-archive") || parser.isSet("install-upscaler"),
                         "--upscaler-archive requires --install-upscaler.");
        if (parser.isSet("download-update")) {
            const auto path = prepare::downloadGamePatch(parser.value("download-update"), parser.value("disc-key-file"), out, cancel);
            std::fprintf(stdout, "UPDATE_PKG=%s\n", path.toUtf8().constData());
            return 0;
        } else if (parser.isSet("install-upscaler")) {
            const auto cache = parser.isSet("project")
                ? QDir(parser.value("project")).absoluteFilePath("runtime/setup/downloads")
                : QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath("downloads");
            result["path"] = prepare::installUpscaler(QFileInfo(parser.value("install-upscaler")).absoluteFilePath(),
                                                       cache, parser.value("upscaler-archive"), log, cancel);
        } else if (parser.isSet("rebuild-game")) {
            prepare::require(parser.isSet("project") && parser.isSet("native-tools"),
                             "Select --project and --native-tools for the game rebuild.");
            result["updated"] = prepare::rebuildGame(QFileInfo(parser.value("project")).absoluteFilePath(),
                QFileInfo(parser.value("native-tools")).absoluteFilePath(), app.applicationFilePath(),
                parser.value("jobs").toInt(), {}, log, cancel);
        } else if (parser.isSet("build-game")) {
            prepare::require(parser.isSet("firmware") && parser.isSet("project") && parser.isSet("native-tools"),
                             "Select --firmware, --project and --native-tools.");
            prepare::require(!parser.isSet("resume") || !out.isEmpty(), "Select the session with --out to resume.");
            const QDir project(QFileInfo(parser.value("project")).absoluteFilePath());
            const auto session = out.isEmpty()
                ? newBuildSession(project)
                : QFileInfo(out).absoluteFilePath();
            prepare::Inputs inputs{QFileInfo(parser.value("build-game")).absoluteFilePath(),
                QFileInfo(parser.value("firmware")).absoluteFilePath(), parser.value("keys"), parser.value("update"),
                parser.value("jobs").toInt(), false, parser.value("disc-key-file"), true, {}};
            inputs.sharedKeys = [&] { return sharedSystemKeys(project.absolutePath(), log, cancel); };
            result = prepare::buildGame(inputs, project.absolutePath(),
                QFileInfo(parser.value("native-tools")).absoluteFilePath(), app.applicationFilePath(),
                session, parser.isSet("resume"), log, cancel, parser.value("desktop-game"));
        } else if (parser.isSet("prepare-android")) {
            prepare::require(parser.isSet("game") && parser.isSet("firmware") && parser.isSet("port-sources"),
                             "Select --game, --firmware and --port-sources.");
            prepare::Inputs inputs{QFileInfo(parser.value("game")).absoluteFilePath(),
                QFileInfo(parser.value("firmware")).absoluteFilePath(), parser.value("keys"), parser.value("update"),
                parser.value("jobs").toInt(), false, parser.value("disc-key-file"), true, {}};
            const auto root = QFileInfo(parser.value("prepare-android")).absoluteFilePath();
            // The shared key cache lives next to ROOT, so it survives new preparations.
            const auto keys = QFileInfo(root).absolutePath() + "/prepare-keys";
            if (!parser.isSet("keys"))
                inputs.sharedKeys = [&] {
                    QDir().mkpath(keys);
                    return sharedSystemKeys(keys, log, cancel);
                };
            result = prepare::prepareAndroidGame(inputs, QFileInfo(parser.value("port-sources")).absoluteFilePath(),
                                                 root, log, cancel);
        } else if (parser.isSet("generate-game")) {
            prepare::require(!out.isEmpty() && !parser.value("firmware").isEmpty() && !parser.value("port-sources").isEmpty(),
                             "Select --firmware, --port-sources, and a new --out directory.");
            if (prepare::usesDesktopAdapter(prepare::gameForTitle(parser.value("title-id")))) {
                result["generation"] = prepare::generateDesktopSources(parser.value("generate-game"), out,
                    parser.value("port-sources"), parser.value("firmware"), cancel, parser.value("title-id"));
            } else result["generation"] = prepare::generateGameSources(prepare::readFile(parser.value("generate-game")),
                parser.value("title-id"), parser.value("firmware"), parser.value("port-sources"), out, log, cancel);
            result["path"] = QFileInfo(out).absoluteFilePath();
        } else if (parser.isSet("optimize-game")) {
            prepare::require(parser.isSet("port-sources"), "Select --port-sources.");
            const auto target = parser.value("target");
            prepare::require(target == "desktop" || target == "android-arm64", "--target must be desktop or android-arm64.");
            const auto generated = QFileInfo(parser.value("optimize-game")).absoluteFilePath();
            const auto port = QFileInfo(parser.value("port-sources")).absoluteFilePath();
            if (target == "android-arm64") {
                result["android"] = prepare::optimizeAndroidGame(generated, port, log, cancel);
            } else {
                const auto optimization = prepare::optimizeGame(generated, port, log, cancel);
                result["cmake_options"] = QJsonArray::fromStringList(optimization.cmakeOptions);
                result["manifest"] = optimization.manifest;
                if (!out.isEmpty()) {
                    result["ok"] = true;
                    prepare::atomicWrite(QFileInfo(out).absolutePath(), out, QJsonDocument(result).toJson(), cancel);
                }
            }
        } else if (parser.isSet("generate-hle-nids")) {
            prepare::require(!out.isEmpty(), "Select an HLE table output file.");
            result["handlers"] = prepare::writeHleNids(parser.value("generate-hle-nids"), out, cancel);
            result["path"] = out;
        } else if (parser.isSet("lift-multistream")) {
            prepare::require(!out.isEmpty() && parser.isSet("firmware"),
                             "Select the dev_flash input and MultiStream output directories.");
            result["modules"] =
                prepare::liftMultiStream(prepare::readFile(parser.value("lift-multistream")),
                                         parser.value("title-id"), parser.value("firmware"), out, cancel);
            result["path"] = out;
        } else if (parser.isSet("lift-spu-raw-jobs")) {
            prepare::require(!out.isEmpty(), "Select a raw SPU jobs output directory.");
            result["jobs"] = prepare::liftSpuRawJobs(prepare::readFile(parser.value("lift-spu-raw-jobs")),
                                                     parser.value("title-id"), out, cancel);
            result["path"] = out;
        } else if (parser.isSet("lift-spu-workloads")) {
            prepare::require(!out.isEmpty(), "Select an SPU workload output directory.");
            result["images"] = prepare::liftSpuWorkloads(parser.value("lift-spu-workloads"), out,
                                                         parser.value("spu-title"), cancel);
            result["path"] = out;
        } else if (parser.isSet("lift-spu")) {
            prepare::require(!out.isEmpty(), "Select an SPU output directory.");
            const auto elf = prepare::readFile(parser.value("lift-spu"));
            const auto instructions = prepare::decodeSpuText(elf, cancel);
            QVector<prepare::SpuBound> bounds;
            if (parser.isSet("spu-bounds")) {
                const auto plan = QJsonDocument::fromJson(prepare::readFile(parser.value("spu-bounds")));
                prepare::require(plan.isArray() && !plan.array().isEmpty(),
                                 "Expected an array of SPU bounds.");
                for (const auto &entry : plan.array()) {
                    const auto pair = entry.toArray();
                    prepare::require(pair.size() == 2, "Expected a start/end pair.");
                    bounds.append({pair[0].toInt(-1), pair[1].toInt(-1)});
                }
            } else {
                bounds = prepare::findSpuBounds(elf, instructions, cancel);
            }
            prepare::SpuLiftOptions options;
            options.prefix = parser.value("symbol-prefix");
            options.trace = parser.isSet("trace-spu");
            const auto lifted = prepare::liftSpu(instructions, bounds, options, cancel);
            prepare::atomicWrite(out, out + "/spu_recomp.h", lifted.header, cancel);
            prepare::atomicWrite(out, out + "/spu_recomp.c", lifted.source, cancel);
            result["report"] = lifted.report;
            result["path"] = out;
        } else if (parser.isSet("lift-ppu")) {
            prepare::require(!out.isEmpty(), "Select a new PPU source output directory.");
            bool validEnd = false;
            const auto codeEnd = parser.value("ppu-code-end").toULongLong(&validEnd, 0);
            prepare::require(validEnd, "Invalid PPU code end.");
            const prepare::ElfImage elf(prepare::readFile(parser.value("lift-ppu")));
            result["report"] = prepare::emitPpuProgram(elf, out, parser.isSet("allow-incomplete-ppu"), cancel, codeEnd);
            result["path"] = QFileInfo(out).absoluteFilePath();
        } else if (parser.isSet("find-ppu-functions")) {
            prepare::require(!out.isEmpty(), "Select a PPU function output file.");
            const prepare::ElfImage elf(prepare::readFile(parser.value("find-ppu-functions")));
            const auto bounds =
                prepare::findPpuFunctions(elf, prepare::analyzePpu(elf, cancel).functions, cancel);
            prepare::atomicWrite(QFileInfo(out).absolutePath(), out, QJsonDocument(bounds).toJson(), cancel);
            result["functions"] = bounds.size();
            result["path"] = out;
        } else if (parser.isSet("decode-ppu")) {
            prepare::require(!out.isEmpty(), "Select a PPU instruction output file.");
            bool validBase = false;
            const auto base = parser.value("ppu-base").toUInt(&validBase, 0);
            const auto raw = prepare::readFile(parser.value("decode-ppu"));
            prepare::require(validBase && base % 4 == 0 && raw.size() % 4 == 0 &&
                                 quint64(base) + quint64(raw.size()) <= 0x100000000ULL,
                             "Invalid PPU instruction extent.");
            QByteArray tsv;
            qsizetype lowered = 0;
            const bool showLowering = parser.isSet("show-lowering");
            for (qsizetype offset = 0; offset < raw.size(); offset += 4) {
                if (offset % 4096 == 0)
                    prepare::cancelled(cancel);
                const auto insn = prepare::decodePpu(prepare::be32(raw, offset), base + offset);
                tsv += insn.mnemonic.toUtf8() + '\t' + insn.operands.toUtf8() + '\t' + insn.comment.toUtf8();
                if (showLowering) {
                    auto statement = prepare::lowerPpuVector(insn);
                    if (statement.isEmpty())
                        statement = prepare::lowerPpuScalar(insn);
                    lowered += !statement.isEmpty();
                    tsv += '\t';
                    tsv += statement.toUtf8();
                }
                tsv += '\n';
            }
            prepare::atomicWrite(QFileInfo(out).absolutePath(), out, tsv, cancel);
            result["instructions"] = raw.size() / 4;
            if (showLowering)
                result["lowered"] = lowered;
            result["path"] = out;
        } else if (parser.isSet("decode-spu")) {
            QJsonArray instructions;
            for (const auto &instruction :
                 prepare::decodeSpuImage(prepare::readFile(parser.value("decode-spu")), cancel))
                instructions.append(instruction.json());
            result["instructions"] = instructions;
        } else if (parser.isSet("extract-spu")) {
            prepare::require(!out.isEmpty(), "Select an SPU image output directory.");
            result["images"] =
                prepare::extractSpuImages(prepare::readFile(parser.value("extract-spu")), out, cancel);
            result["path"] = out;
        } else if (parser.isSet("analyze-elf")) {
            prepare::require(!out.isEmpty(), "Select an analysis output directory.");
            const auto input = parser.value("analyze-elf");
            const auto analysis = prepare::analyzePpu(prepare::ElfImage(prepare::readFile(input)), cancel);
            prepare::writePpuAnalysis(analysis, out, QFileInfo(input).completeBaseName(), cancel);
            result["loader"] = analysis.loader;
            result["imports"] = analysis.imports.size();
            result["path"] = out;
        } else if (parser.isSet("import-game")) {
            prepare::require(!out.isEmpty() && parser.isSet("firmware"),
                             "Select --firmware and --out for native import.");
            prepare::Inputs inputs;
            inputs.game = QFileInfo(parser.value("import-game")).absoluteFilePath();
            inputs.firmware = QFileInfo(parser.value("firmware")).absoluteFilePath();
            inputs.discKeyFile = parser.value("disc-key-file");
            if (parser.isSet("keys"))
                inputs.keys = QFileInfo(parser.value("keys")).absoluteFilePath();
            if (parser.isSet("update"))
                inputs.update = QFileInfo(parser.value("update")).absoluteFilePath();
            result["state"] = prepare::importSession(inputs, out, parser.isSet("resume"), log, cancel);
            result["path"] = QFileInfo(out).absoluteFilePath();
        } else if (parser.isSet("inspect-iso") || parser.isSet("extract-iso")) {
            const bool extract = parser.isSet("extract-iso");
            prepare::DiscImage image(parser.value(extract ? "extract-iso" : "inspect-iso"),
                                     prepare::readDiscKey(parser.value("disc-key-file")));
            const auto plan = image.inspect(cancel);
            result["title_id"] = plan.title;
            result["format"] = plan.format;
            result["files"] = plan.files.size();
            result["bytes"] = qint64(plan.bytes);
            if (extract) {
                prepare::require(!out.isEmpty(), "Select an output path.");
                image.extract(plan, out, log, cancel);
                result["path"] = out;
            }
        } else if (parser.isSet("validate-firmware"))
            prepare::validateFirmware(parser.value("validate-firmware"));
        else {
            prepare::require(!out.isEmpty(), "Select an output path.");
            if (parser.isSet("decrypt-elf")) {
                const auto bytes = prepare::decryptElf(
                    parser.value("decrypt-elf"), prepare::KeyStore::fromFile(parser.value("keys")), cancel);
                // Never publish an unrecognized executable into a prepared workspace.
                const auto digest =
                    QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
                result["family"] = prepare::identify(parser.value("title-id"), digest);
                prepare::atomicWrite(QFileInfo(out).absolutePath(), out, bytes, cancel);
                result["sha256"] = digest;
            } else if (parser.isSet("extract-firmware"))
                prepare::extractFirmware(parser.value("extract-firmware"), out,
                                         prepare::KeyStore::fromFile(parser.value("keys")), log, cancel);
            else
                prepare::extractUpdate(parser.value("extract-update"), out, parser.value("title-id"), log,
                                       cancel);
            result["path"] = out;
        }
        result["ok"] = true;
    } catch (const std::exception &error) {
        result["ok"] = false;
        result["error"] = QString::fromUtf8(error.what());
    }
    const auto bytes = QJsonDocument(result).toJson();
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    return result["ok"].toBool() ? 0 : interrupted.load(std::memory_order_relaxed) ? 130 : 1;
}
