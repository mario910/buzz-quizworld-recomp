#include "game_build.h"

#include "game_generate.h"
#include "game_catalog.h"
#include "game_optimize.h"
#include "install_folders.h"
#include "windows_child_process.h"
#include <memory>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <cstdio>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace prepare {
namespace {
QJsonObject readJson(const QString &path) {
    const auto doc = QJsonDocument::fromJson(readFile(path, 64 * 1024 * 1024));
    require(doc.isObject(), "Invalid JSON record: " + path);
    return doc.object();
}

bool inside(const QString &path, const QString &root) {
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    return path.compare(root, sensitivity) == 0 ||
           path.startsWith(root.endsWith('/') ? root : root + '/', sensitivity);
}

void checkOutputLocation(const QString &output, const Inputs &inputs) {
    QFileInfo existing(output);
    while (!existing.exists()) {
        const auto parent = existing.absolutePath();
        require(parent != existing.absoluteFilePath(), "The preparation output filesystem is unavailable.");
        existing.setFile(parent);
    }
    const auto parent = existing.canonicalFilePath();
    require(!parent.isEmpty(), "Cannot locate the installation filesystem.");
    for (const auto &input : {inputs.game, inputs.firmware}) {
        const QFileInfo original(input);
        if (original.isDir())
            require(!inside(parent, original.canonicalFilePath()),
                    "The preparation output cannot be placed inside a game or firmware input directory.");
    }
}

QByteArray run(const QString &program, const QStringList &arguments, const QString &directory,
               const Log &log, const Cancel &cancel, bool capture = false) {
    cancelled(cancel);
    QProcess process;
    configureWindowsChild(process);
#ifdef Q_OS_UNIX
    process.setChildProcessModifier([] { if (::setpgid(0, 0) != 0) ::_exit(127); });
#endif
    process.setWorkingDirectory(directory);
    process.setProcessChannelMode(capture ? QProcess::SeparateChannels : QProcess::MergedChannels);
    process.start(program, arguments);
    require(process.waitForStarted(), "Could not start " + program + ": " + process.errorString());
    const auto pid = process.processId();
    QByteArray output, partial;
    auto drain = [&] {
        partial += capture ? process.readAllStandardError() : process.readAllStandardOutput();
        if (capture) {
            output += process.readAllStandardOutput();
            require(output.size() <= 1024 * 1024, "Unexpected output from " + program);
        }
        qsizetype start = 0;
        for (auto end = partial.indexOf('\n'); end >= 0; end = partial.indexOf('\n', start)) {
            if (log)
                log(QString::fromLocal8Bit(partial.mid(start, end - start)).trimmed());
            start = end + 1;
        }
        partial.remove(0, start);
    };
    try {
        while (process.state() != QProcess::NotRunning) {
            process.waitForFinished(200);
            drain();
            cancelled(cancel);
        }
        drain();
    } catch (...) {
#ifdef Q_OS_WIN
        QProcess stop;
        configureWindowsChild(stop);
        stop.start(qEnvironmentVariable("SystemRoot", "C:/Windows") + "/System32/taskkill.exe",
                   {"/PID", QString::number(pid), "/T", "/F"});
        stop.waitForFinished();
#else
        if (pid > 0)
            ::kill(-pid_t(pid), SIGKILL);
#endif
        process.kill();
        process.waitForFinished();
        throw;
    }
    if (log && !partial.isEmpty())
        log(QString::fromLocal8Bit(partial));
    require(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
            QFileInfo(program).fileName() + " failed with exit code " + QString::number(process.exitCode()) + ".");
    return output;
}

void copyFile(const QString &source, const QString &destination, const Cancel &cancel) {
    cancelled(cancel);
    rejectLinks(QFileInfo(source).absolutePath(), source);
    QFile input(source), output(destination);
    require(input.open(QIODevice::ReadOnly), "Cannot read " + source);
    require(QDir().mkpath(QFileInfo(destination).absolutePath()) &&
                output.open(QIODevice::WriteOnly | QIODevice::NewOnly), "Cannot create " + destination);
    QByteArray block(1024 * 1024, '\0');
    for (qint64 count; (count = input.read(block.data(), block.size())) != 0;) {
        cancelled(cancel);
        require(count > 0 && output.write(block.constData(), count) == count,
                "Could not copy " + source + " to " + destination);
    }
    require(output.flush() && output.setPermissions(input.permissions()), "Could not finish copying " + source);
}

void copyTree(const QString &source, const QString &destination, const Cancel &cancel) {
    rejectLinks(QFileInfo(source).absolutePath(), source);
    require(QFileInfo(source).isDir(), "Missing runtime files: " + source);
    const auto root = QFileInfo(source).canonicalFilePath();
    const auto parent = QFileInfo(QFileInfo(destination).absolutePath()).canonicalFilePath();
    require(!parent.isEmpty() && !inside(parent, root),
            "The prepared game cannot be placed inside an input directory.");
    require(QDir().mkpath(destination), "Cannot create " + destination);
    QDirIterator entries(source, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                         QDirIterator::Subdirectories);
    int files = 0;
    while (entries.hasNext()) {
        cancelled(cancel);
        const auto path = entries.next();
        rejectLinks(source, path);
        require(++files <= 200000, "Runtime directory exceeds its file-count limit.");
        const auto target = QDir(destination).filePath(QDir(source).relativeFilePath(path));
        if (entries.fileInfo().isDir())
            require(QDir().mkpath(target), "Cannot create " + target);
        else {
            require(entries.fileInfo().isFile(), "Special file in game data: " + path);
            copyFile(path, target, cancel);
        }
    }
}
#ifdef Q_OS_WIN
const QString exeName = "BuzzQuizWorldRecomp.exe";
const QString narratorName = "BuzzNarrator.exe";
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
const QString packMapName = "BuzzPackMap.exe";
#endif
QString powershell() {
    return qEnvironmentVariable("SystemRoot", "C:/Windows") + "/System32/WindowsPowerShell/v1.0/powershell.exe";
}
#else
const QString exeName = "BuzzQuizWorldRecomp";
const QString narratorName = "BuzzNarrator";
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
const QString packMapName = "BuzzPackMap";
#endif
#endif

struct GameBinary {
    QString executable;
    QJsonObject manifest;
};

GameBinary compileGame(const QDir &sources, const QDir &tools, const QDir &work, const QString &worker,
                       const QJsonObject &paths, const QJsonObject &profile, int jobs,
                       const Log &log, const Cancel &cancel) {
    require(sources.exists("port/CMakeLists.txt") && sources.exists("ps3recomp/CMakeLists.txt"),
            "The native build sources are missing.");
    require(hasNativeBuildTools(tools.absolutePath()), "Install the native build prerequisites in " + tools.absolutePath());
    require(jobs >= 1 && jobs <= 64, "Compiler jobs must be 1-64.");
    const auto path = [&](const char *key) { return paths[key].toString(); };
    const auto elf = path("eboot_elf");
    const auto generated = work.filePath("generated");
    rejectLinks(work.absolutePath(), generated);
    const auto title = profile["title_id"].toString();
    const auto game = gameForTitle(title);
    const bool shared = usesDesktopAdapter(game);
    require(shared || game == "quizworld", "Unsupported desktop game.");
    GameOptimization optimization;
    if (shared) {
#ifndef Q_OS_WIN
        fail("This desktop adapter currently requires Windows.");
#endif
        const auto family = discFamily(title, profile["elf_sha256"].toString());
        require(profile["adapter_family"] == family, "Incorrect desktop profile.");
        if (!QFileInfo::exists(generated))
            generateDesktopSources(elf, generated, sources.filePath("port"), path("dev_flash"), cancel, title);
        const auto info = verifyGeneration(generated, family, sources.absolutePath());
        require(info["title"] == title && info["sha256"] == profile["elf_sha256"],
                "Generated sources do not match this session.");
    } else if (QFileInfo::exists(generated)) {
        const auto generation = readJson(QDir(generated).filePath("analysis/game-generation.json"));
        require(generation["elf_sha256"] == profile["elf_sha256"] && generation["family"] == profile["adapter_family"],
                "Generated sources do not match this session. Start a new session.");
    } else {
        generateGameSources(readFile(elf), profile["title_id"].toString(), path("dev_flash"),
                            sources.filePath("port"), generated, log, cancel);
    }
    // The reviewed adapters are regenerated from the lift on every build.
    if (!shared) optimization = optimizeGame(generated, sources.filePath("port"), log, cancel);
    const QDir build(work.filePath("build"));
    rejectLinks(work.absolutePath(), build.absolutePath());
    QStringList options{
        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_DISABLE_FIND_PACKAGE_Python3=TRUE",
        "-DCMAKE_PREFIX_PATH=" + tools.filePath("shader"),
        "-DPS3RECOMP_DIR=" + sources.filePath("ps3recomp"),
        "-DPS3RECOMP_VULKAN_INCLUDE_DIR=" + tools.filePath("vulkan/include"),
        "-DFETCHCONTENT_SOURCE_DIR_IMGUI=" + tools.filePath("imgui"),
        "-DPORT_PREPARATION_EXECUTABLE=" + worker};
    if (shared) {
        const auto config = desktopGame(game);
        const QString native = game == "quiztv" ? "ON" : "OFF";
        options << "-DPS3RECOMP_RSX_VULKAN=ON" << "-DQUIZTV_NAMED_BINARY=ON" << "-DQUIZTV_STANDALONE=ON"
                << "-DQUIZTV_AVX2=ON" << "-DQUIZTV_NATIVE=" + native << "-DQUIZTV_AUDIO=" + native
                << "-DQUIZTV_PACKETS=" + native << "-DBUZZ_GAME_ID=" + game
                << "-DBUZZ_BINARY=" + config["binary"].toString()
                << "-DBUZZ_FAMILY=" + profile["adapter_family"].toString()
                << "-DBUZZ_MANIFEST=" + config["manifest"].toString()
                << "-DRECOMP_DIR=" + generated + "/port/recompiled" << "-DSPU_DIR=" + generated + "/port/spu"
                << "-DPORT_EXTENSIONS=" + sources.filePath("games/quiztv/port.cmake");
    } else {
        options << "-DBUZZ_STANDALONE=ON" << "-DBUZZ_EXPERIMENTAL_VULKAN=ON" << "-DBUZZ_USE_INSTALLED_VULKAN_DEPS=ON"
                << "-DPORT_SPU_ISA=avx2" << "-DPORT_NATIVE_SPU_FLOAT=ON" << "-DPORT_RTZ_RESULT_GUARD=ON"
                << "-DBUZZ_NATIVE_GENERATION_DIR=" + generated;
        options += optimization.cmakeOptions;
        // A rebuild can reuse a developer CMake cache. Reset every option.
        options << "-DBUZZ_ONLINE_DEVELOPER=OFF";
#ifdef BUZZ_RPCN
        options << "-DBUZZ_RPCN=ON";
#else
        options << "-DBUZZ_RPCN=OFF";
#endif
#ifdef BUZZ_REVIVAL
        options << "-DBUZZ_REVIVAL=ON";
#else
        options << "-DBUZZ_REVIVAL=OFF";
#endif
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
        options << "-DBUZZ_ONLINE_CUSTOM_PACKS=ON";
#else
        options << "-DBUZZ_ONLINE_CUSTOM_PACKS=OFF";
#endif
#ifdef BUZZ_ONLINE_EXPERIMENTAL
        options << "-DBUZZ_ONLINE_EXPERIMENTAL=ON";
#else
        options << "-DBUZZ_ONLINE_EXPERIMENTAL=OFF";
#endif
    }

    if (log)
        log("Building the standalone Vulkan game.");
#ifdef Q_OS_WIN
    const auto optionsPath = work.filePath("cmake-options.json");
    atomicWrite(work.absolutePath(), optionsPath, QJsonDocument(QJsonArray::fromStringList(options)).toJson(), cancel);
    run(powershell(),
        QStringList{"-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                    sources.filePath("scripts/build-native-game.ps1"), "-Port",
                    sources.filePath(shared ? "ps3recomp/templates/project" : "port"),
                    "-Target", shared ? "MyGameRecomp" : "BuzzQuizWorldRecomp",
                    "-Build", build.absolutePath(), "-Tools", tools.absolutePath(),
                    "-Jobs", QString::number(jobs), "-OptionsFile", optionsPath}, sources.absolutePath(), log, cancel);
#else
    run("cmake", QStringList{"-S", sources.filePath("port"), "-B", build.absolutePath(), "-G", "Ninja",
                             "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"} + options,
        sources.absolutePath(), log, cancel);
    run("cmake", {"--build", build.absolutePath(), "--target", "BuzzQuizWorldRecomp",
                  "--parallel", QString::number(jobs)}, sources.absolutePath(), log, cancel);
#endif
    const auto exe = build.filePath(shared ? desktopExe(game) : exeName);
    const auto hash = fileHash(exe, cancel);
    const auto defaultsOutput = run(exe, {"--runtime-defaults"}, build.absolutePath(), log, cancel, true);
    QJsonObject defaults;
    for (const auto &line : defaultsOutput.split('\n')) {
        const auto assignment = line.indexOf('=');
        if (assignment > 0 && !line.startsWith("profile="))
            defaults[QString::fromLatin1(line.first(assignment))] = QString::fromUtf8(line.sliced(assignment + 1).trimmed());
    }
    require(defaults.contains(shared ? "PS3RECOMP_VK_WINDOW" : "BUZZ_STUDIO_DETAIL"), "Could not read runtime defaults from the rebuilt game.");
    QJsonObject manifest{{"family", profile["adapter_family"]}, {"elf_sha256", profile["elf_sha256"]},
                         {"exe_sha256", hash}, {"renderer", "vulkan"}, {"standalone", true},
                         {"game", game}, {"title_id", title}, {"runtime_defaults", defaults}};
    for (auto field = optimization.manifest.begin(); field != optimization.manifest.end(); ++field)
        manifest[field.key()] = field.value();
    const auto inventoryPath = sources.filePath("release-sources.json");
    if (QFileInfo::exists(inventoryPath)) {
        const auto inventory = readJson(inventoryPath);
        const auto revision = inventory["revision"].toString();
        manifest["source_revision"] = revision;
        manifest["source_release"] = inventory["releases"].toObject()[revision];
    }
    return {exe, manifest};
}

class GameLock {
#ifdef Q_OS_WIN
    HANDLE handle;
#else
    int handle;
#endif
public:
    explicit GameLock(const QString &path) {
#ifdef Q_OS_WIN
        const auto native = QDir::toNativeSeparators(path);
        handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), GENERIC_WRITE, 0,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(handle != INVALID_HANDLE_VALUE, "Close the game and check that its runtime folder is writable.");
#else
        handle = ::open(QFile::encodeName(path).constData(), O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_WRONLY, 0600);
        require(handle >= 0, "The game runtime folder is not writable.");
        if (::flock(handle, LOCK_EX | LOCK_NB) != 0) {
            ::close(handle);
            fail("Close the game or other updater and retry.");
        }
#endif
    }
    GameLock(const GameLock &) = delete;
    GameLock &operator=(const GameLock &) = delete;
    ~GameLock() {
#ifdef Q_OS_WIN
        CloseHandle(handle);
#else
        ::close(handle);
#endif
    }
};

void replaceFile(const QString &source, const QString &target) {
#ifdef Q_OS_WIN
    const auto from = QDir::toNativeSeparators(source), to = QDir::toNativeSeparators(target);
    const auto replaced = MoveFileExW(reinterpret_cast<LPCWSTR>(from.utf16()),
                                      reinterpret_cast<LPCWSTR>(to.utf16()),
                                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    const auto replaced = ::rename(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0;
#endif
    require(replaced, "Cannot replace " + target + ". Close the game or other tools using this folder.");
}

QDir recoveryDirectory(const QDir &game) {
    return QDir(game.filePath(".buzz-update-previous"));
}

void recoverGame(const QDir &game, const Cancel &cancel) {
    const auto backup = recoveryDirectory(game);
    rejectLinks(game.absolutePath(), backup.absolutePath());
    if (!backup.exists())
        return;
    const auto ledger = backup.filePath("files.json");
    rejectLinks(game.absolutePath(), ledger);
    const auto record = QJsonDocument::fromJson(readFile(ledger, 1024 * 1024));
    require(record.isArray(), "Invalid recovery ledger for the installed game.");
    QTemporaryDir restore(game.filePath(".restore-XXXXXX"));
    require(restore.isValid(), "Cannot stage recovery of the installed game.");
    const QDir stage(restore.path());
    for (const auto &entry : record.array()) {
        const auto name = entry.toString();
        require(!name.contains('/') && !name.contains('\\') && name == archivePath(name) &&
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
                    (name == exeName || name == narratorName || name == packMapName || name == "game-build.json" || name.endsWith(".dll", Qt::CaseInsensitive)),
#else
                    (name == exeName || name == narratorName || name == "game-build.json" || name.endsWith(".dll", Qt::CaseInsensitive)),
#endif
                "Invalid filename in the game update recovery ledger.");
        const auto target = game.filePath(name), saved = backup.filePath(name);
        rejectLinks(game.absolutePath(), target);
        rejectLinks(backup.absolutePath(), saved);
        if (QFileInfo::exists(saved)) {
            copyFile(saved, stage.filePath(name), cancel);
            replaceFile(stage.filePath(name), target);
        } else if (QFileInfo::exists(target)) {
            require(QFile::remove(target), "Cannot remove an incomplete game update file.");
        }
    }
    require(QDir().rename(backup.absolutePath(), stage.filePath("restored")),
            "Could not finish recovery of the installed game.");
}

void installBuild(const QDir &game, const QDir &tools, const GameBinary &binary, const Cancel &cancel) {
    QTemporaryDir update(game.filePath(".update-XXXXXX"));
    require(update.isValid(), "Cannot stage the game update.");
    const QDir stage(update.path()), build(QFileInfo(binary.executable).absolutePath());
    const QDir backup(stage.filePath("previous")), journal = recoveryDirectory(game);
    require(stage.mkdir("previous"), "Cannot stage the previous game build.");
    auto files = build.entryList({"*.dll"}, QDir::Files);
    if (tools.exists(narratorName))
        files << narratorName;
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
    if (build.exists(packMapName)) files << packMapName;
#endif
    files << exeName << "game-build.json";
    for (const auto &name : files) {
        const auto target = game.filePath(name);
        rejectLinks(game.absolutePath(), target);
        if (QFileInfo::exists(target))
            copyFile(target, backup.filePath(name), cancel);
        if (name != "game-build.json")
            copyFile((name == narratorName ? tools : build).filePath(name), stage.filePath(name), cancel);
    }
    require(fileHash(stage.filePath(exeName), cancel) == binary.manifest["exe_sha256"].toString(),
            "The staged game executable changed during the update.");
    atomicWrite(stage.absolutePath(), stage.filePath("game-build.json"),
                QJsonDocument(binary.manifest).toJson(), cancel);
    atomicWrite(backup.absolutePath(), backup.filePath("files.json"),
                QJsonDocument(QJsonArray::fromStringList(files)).toJson(), cancel);
    cancelled(cancel);
    require(QDir().rename(backup.absolutePath(), journal.absolutePath()), "Cannot publish the game update backup.");
    try {
        for (const auto &name : files)
            replaceFile(stage.filePath(name), game.filePath(name));
        require(QDir().rename(journal.absolutePath(), backup.absolutePath()),
                "Could not finish installing the game update.");
    } catch (...) {
        recoverGame(game, {});
        throw;
    }
}

bool sameFileIdentity(QJsonValue saved, QJsonValue actual) {
    if (!saved.isObject() || !actual.isObject())
        return saved == actual;
    // Older Windows manifests used backslashes in canonical paths.
    const auto savedMap = saved.toObject(), actualMap = actual.toObject();
    for (auto it = actualMap.begin(); it != actualMap.end(); ++it) {
        if (it.key() == "path") {
            if (QDir::fromNativeSeparators(savedMap[it.key()].toString()) != it.value().toString())
                return false;
        } else if (!sameFileIdentity(savedMap[it.key()], it.value())) {
            return false;
        }
    }
    return true;
}

void verifySelection(const QDir &game, const Inputs &selection, const Cancel &cancel) {
    if (selection.game.isEmpty() && selection.firmware.isEmpty() && selection.keys.isEmpty() &&
        selection.update.isEmpty() && selection.discKeyFile.isEmpty())
        return;
    require(!selection.game.isEmpty() && !selection.firmware.isEmpty(),
            "Select the original game and firmware together to verify this installed copy.");
    const auto record = game.filePath("runtime/recomplauncher-inputs.json");
    rejectLinks(game.absolutePath(), record);
    require(QFileInfo::exists(record), "This copy has no input record. Use a separate installation to prepare new inputs.");
    const auto saved = readJson(record);
    const auto equal = [&](const char *name, const QJsonValue &actual) {
        require(sameFileIdentity(saved[name], actual),
                "The chosen inputs differ from this installed copy. Use a separate installation for different files.");
    };
    equal("game", fingerprint(selection.game, cancel));
    equal("firmware", firmwareFingerprint(selection.firmware, cancel));
    equal("keys", selection.keys.isEmpty() ? QJsonValue() : QJsonValue(fingerprint(selection.keys, cancel)));
    equal("update", selection.update.isEmpty() ? QJsonValue() : QJsonValue(fingerprint(selection.update, cancel)));
    if (!selection.discKeyFile.isEmpty())
        equal("disc_key_sha256", QString::fromLatin1(
            QCryptographicHash::hash(readDiscKey(selection.discKeyFile), QCryptographicHash::Sha256).toHex()));
}
} // namespace

QVersionNumber releaseVersion(const QString &tag) {
    // A numeric hotfix follows its base release and precedes the next patch.
    static const QRegularExpression stable("^v[0-9]+[.][0-9]+[.][0-9]+(-[1-9][0-9]*)?$");
    if (!stable.match(tag).hasMatch()) return {};
    return QVersionNumber::fromString(tag.mid(1).replace('-', '.'));
}

bool hasNativeBuildTools(const QString &prefix) {
    const QDir tools(prefix);
    if (!tools.exists("shader") || !tools.exists("vulkan/include/vulkan/vulkan.h") ||
        !tools.exists("imgui/imgui.cpp"))
        return false;
#ifdef Q_OS_WIN
    return tools.exists("cmake/bin/cmake.exe") && tools.exists("ninja/ninja.exe") &&
           tools.exists("llvm/bin/clang-cl.exe");
#else
    return true;
#endif
}

QStringList windowsBuildToolsCheckArguments(const QString &project, bool offerInstall) {
    QStringList args{"-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                     QDir(project).filePath("scripts/build-windows.ps1"), "-CheckTools"};
    if (offerInstall)
        args << "-OfferBuildTools";
    return args;
}

#ifdef Q_OS_WIN
void checkWindowsBuildTools(const QString &project, bool offerInstall, const Log &log, const Cancel &cancel) {
    run(powershell(), windowsBuildToolsCheckArguments(project, offerInstall), project, log, cancel);
}
#endif

QJsonObject buildGame(const Inputs &inputs, const QString &project, const QString &prefix,
                      const QString &worker, const QString &session, bool resume, const Log &log,
                      const Cancel &cancel, const QString &expectedGame) {
    const QDir sources(project), tools(prefix), work(session);
    require(sources.exists("port/CMakeLists.txt") && sources.exists("ps3recomp/CMakeLists.txt"),
            "The native build sources are missing.");
    require(hasNativeBuildTools(prefix), "Install the native build prerequisites in " + prefix);
    require(!inputs.upscaler, "Install the optional upscaler separately after preparing the game.");
    checkOutputLocation(work.absolutePath(), inputs);
    if (log) log("Session: " + work.absolutePath());
    QString destination, executable;
    std::unique_ptr<QLockFile> lock;
    ImportHooks hooks;
    hooks.onGame = [&](const QString &game) {
        require(expectedGame.isEmpty() || game == expectedGame, "The selected game does not match the disc.");
        require(game == "quizworld" || usesDesktopAdapter(game), "Unsupported desktop game.");
#ifndef Q_OS_WIN
        require(game == "quizworld", "This desktop adapter currently requires Windows.");
#endif
        executable = game == "quizworld" ? exeName : desktopExe(game);
        destination = gameDirectory(sources, executable);
        checkOutputLocation(destination, inputs);
        const QDir parent(QFileInfo(destination).absolutePath());
        require(QDir().mkpath(parent.absolutePath()), "Cannot create the game installation directory.");
        rejectLinks(parent.absolutePath(), destination);
        lock = std::make_unique<QLockFile>(parent.filePath(".buzz-native-build.lock"));
        lock->setStaleLockTime(0);
        require(lock->tryLock(0), "Another preparation is using this game installation.");
        require(!QFileInfo::exists(destination), "Move the existing game installation before preparing a new copy.");
    };
    const auto state = importSession(inputs, work.absolutePath(), resume, log, cancel, hooks);
    const auto profile = state["profile"].toObject();
    const bool shared = usesDesktopAdapter(profile["game"].toString());
    const QDir parent(QFileInfo(destination).absolutePath());

    const auto paths = state["paths"].toObject();
    const auto [exe, manifest] = compileGame(sources, tools, work, worker, paths, state["profile"].toObject(),
                                             inputs.jobs, log, cancel);
    const QDir build(QFileInfo(exe).absolutePath());
    const auto hash = manifest["exe_sha256"].toString();
    const auto elf = paths["eboot_elf"].toString();
    if (log)
        log("Assembling the portable game.");
    QTemporaryDir staging(parent.filePath(".buzz-game-XXXXXX"));
    require(staging.isValid(), "Cannot stage the game installation.");
    const QDir output(staging.path()), runtime(output.filePath("runtime"));
    copyFile(exe, output.filePath(executable), cancel);
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
    if (!shared && build.exists(packMapName)) copyFile(build.filePath(packMapName), output.filePath(packMapName), cancel);
#endif
    if (!shared && tools.exists(narratorName))
        copyFile(tools.filePath(narratorName), output.filePath(narratorName), cancel);
    require(fileHash(output.filePath(executable), cancel) == hash, "The staged executable changed during publication.");
    for (const auto &dll : build.entryList({"*.dll"}, QDir::Files))
        copyFile(build.filePath(dll), output.filePath(dll), cancel);
    copyFile(elf, runtime.filePath("EBOOT.elf"), cancel);
    require(fileHash(runtime.filePath("EBOOT.elf"), cancel) == manifest["elf_sha256"].toString(),
            "The staged game ELF changed during publication.");
    copyTree(paths["dev_flash"].toString(), runtime.filePath("dev_flash"), cancel);
    const auto disc = paths["game_root"].toString();
    require(output.mkpath("runtime/disc"), "Cannot stage the disc directory.");
    copyTree(QDir(disc).filePath("PS3_GAME"), runtime.filePath("disc/PS3_GAME"), cancel);
    if (QFileInfo::exists(QDir(disc).filePath("PS3_DISC.SFB")))
        copyFile(QDir(disc).filePath("PS3_DISC.SFB"), runtime.filePath("disc/PS3_DISC.SFB"), cancel);
    if (work.exists("import/dev_hdd0"))
        copyTree(work.filePath("import/dev_hdd0"), runtime.filePath("dev_hdd0"), cancel);
    atomicWrite(output.absolutePath(), output.filePath("game-build.json"), QJsonDocument(manifest).toJson(), cancel);
    if (shared) {
        require(runtime.mkpath("disc/game/" + profile["title_id"].toString() + "/USRDIR") &&
                runtime.mkpath("dev_hdd0") && runtime.mkpath("dev_hdd1"), "Cannot create game runtime folders.");
    } else {
        atomicWrite(output.absolutePath(), runtime.filePath("pc-settings.ini"), "version=2\n", cancel);
    }
    atomicWrite(output.absolutePath(), runtime.filePath("recomplauncher-inputs.json"),
                QJsonDocument(state["identities"].toObject()).toJson(), cancel);
    cancelled(cancel);
    require(!QFileInfo::exists(destination) && QDir().rename(staging.path(), destination),
            "Could not publish the prepared game in " + destination);
    staging.setAutoRemove(false);
    if (log)
        log("Ready: " + QDir(destination).filePath(executable));
    return {{"session", work.absolutePath()}, {"game", destination}, {"build", manifest}};
}

QJsonObject prepareAndroidGame(const Inputs &inputs, const QString &portSources, const QString &root,
                               const Log &log, const Cancel &cancel) {
    const QDir output(root), port(portSources);
    require(port.exists("CMakeLists.txt"), "The port sources are missing.");
    require(QDir().mkpath(output.absolutePath()), "Cannot create " + output.absolutePath());
    require(!output.exists("workspace") && !output.exists("runtime"),
            "Remove the previous workspace and runtime before preparing again.");
    const QString session = output.filePath("session");
    rejectLinks(output.absolutePath(), session);
    ImportHooks hooks;
    hooks.onGame = [](const QString &game) {
        require(game == "quizworld", "Android preparation requires Quiz World.");
    };
    const auto state = importSession(inputs, session, QFileInfo::exists(session), log, cancel, hooks);
    const auto paths = state["paths"].toObject();
    const auto profile = state["profile"].toObject();
    const auto path = [&](const char *key) { return paths[key].toString(); };

    // Sources: the lift, then the reviewed ARM64 adapters (android-adapters.json).
    const auto staging = output.filePath(".workspace");
    if (QFileInfo::exists(staging))
        require(QDir(staging).removeRecursively(), "Cannot remove " + staging);
    QJsonObject result;
    result["generation"] = generateGameSources(readFile(path("eboot_elf")), profile["title_id"].toString(),
                                               path("dev_flash"), port.absolutePath(), staging, log, cancel);
    result["android"] = optimizeAndroidGame(staging, port.absolutePath(), log, cancel);
    cancelled(cancel);

    // Runtime: the layout of a prepared PC game's runtime folder. Session files
    // move (the disc can be several GB); user folders are copied.
    if (log)
        log("Assembling the game data.");
    const auto runtimeStaging = output.filePath(".runtime");
    if (QFileInfo::exists(runtimeStaging))
        require(QDir(runtimeStaging).removeRecursively(), "Cannot remove " + runtimeStaging);
    const QDir runtime(runtimeStaging);
    require(QDir().mkpath(runtime.filePath("disc")), "Cannot create " + runtimeStaging);
    const auto sessionRoot = QFileInfo(session).canonicalFilePath() + "/";
    const auto place = [&](const QString &source, const QString &destination, bool tree) {
        const auto real = QFileInfo(source).canonicalFilePath();
        if (real.startsWith(sessionRoot) && QDir().rename(real, destination))
            return;
        tree ? copyTree(source, destination, cancel) : copyFile(source, destination, cancel);
    };
    place(path("eboot_elf"), runtime.filePath("EBOOT.elf"), false);
    require(fileHash(runtime.filePath("EBOOT.elf"), cancel) == profile["elf_sha256"].toString(),
            "The game ELF changed during preparation.");
    place(path("dev_flash"), runtime.filePath("dev_flash"), true);
    const QDir disc(path("game_root"));
    place(disc.filePath("PS3_GAME"), runtime.filePath("disc/PS3_GAME"), true);
    if (QFileInfo::exists(disc.filePath("PS3_DISC.SFB")))
        place(disc.filePath("PS3_DISC.SFB"), runtime.filePath("disc/PS3_DISC.SFB"), false);
    if (QFileInfo::exists(QDir(session).filePath("import/dev_hdd0")))
        place(QDir(session).filePath("import/dev_hdd0"), runtime.filePath("dev_hdd0"), true);
    atomicWrite(runtime.absolutePath(), runtime.filePath("pc-settings.ini"), "version=2\n", cancel);
    atomicWrite(runtime.absolutePath(), runtime.filePath("recomplauncher-inputs.json"),
                QJsonDocument(state["identities"].toObject()).toJson(), cancel);
    cancelled(cancel);
    const auto workspace = output.filePath("workspace"), published = output.filePath("runtime");
    require(!QFileInfo::exists(workspace) && !QFileInfo::exists(published) && QDir().rename(staging, workspace),
            "Could not publish the prepared game in " + output.absolutePath());
    if (!QDir().rename(runtimeStaging, published)) {
        QDir().rename(workspace, staging);
        fail("Could not publish the prepared game in " + output.absolutePath());
    }
    QDir(session).removeRecursively();
    result["workspace"] = output.filePath("workspace");
    result["runtime"] = output.filePath("runtime");
    if (log)
        log("Ready: " + output.absolutePath());
    return result;
}

bool rebuildGame(const QString &project, const QString &prefix, const QString &worker, int jobs,
                 const Inputs &selection, const Log &log, const Cancel &cancel) {
    const QDir sources(project), game(gameDirectory(sources, exeName));
    const auto gameRoot = game.absolutePath(), exe = game.filePath(exeName);
    const auto data = launcherData(sources);
    const QDir install(data.isEmpty() ? installRoot(sources) : data);
    const auto destination = install.filePath(data.isEmpty() && install.absolutePath() == sources.absolutePath()
                                                 ? "dist" : "game");
    require(QDir().mkpath(install.absolutePath()), "Cannot access the installation directory.");
    rejectLinks(QFileInfo(gameRoot).absolutePath(), gameRoot);
    rejectLinks(install.absolutePath(), destination);
    const bool move = gameRoot != destination;
    require(!move || !QFileInfo::exists(destination), "Move the incomplete game folder before upgrading.");
    QLockFile operation(install.filePath(".buzz-native-build.lock"));
    operation.setStaleLockTime(0);
    require(operation.tryLock(0), "Another preparation is using this game installation.");
    const auto runtime = game.filePath("runtime"), elf = game.filePath("runtime/EBOOT.elf");
    const auto disc = game.filePath("runtime/disc"), flash = game.filePath("runtime/dev_flash");
    const auto sfo = QDir(disc).filePath("PS3_GAME/PARAM.SFO");
    const auto lockfile = QDir(runtime).filePath(".game.lock"), record = game.filePath("game-build.json");
    for (const auto &path : {exe, elf, sfo, lockfile, record, flash})
        rejectLinks(gameRoot, path);
    require(QFileInfo(runtime).isDir(), "The prepared game is missing its runtime folder.");

    bool updated = false;
    {
        GameLock running(lockfile);
        recoverGame(game, cancel);
        verifySelection(game, selection, cancel);
        const auto elfHash = fileHash(elf, cancel);
        const auto installed = readJson(record);
        const auto title = titleId(readFile(sfo, 1024 * 1024));
        const auto family = identify(title, elfHash);
        require(installed["renderer"] == "vulkan" && installed["standalone"].toBool() &&
                    installed["elf_sha256"] == elfHash && installed["exe_sha256"] == fileHash(exe, cancel),
                "The installed executable or ELF does not match the game manifest.");
        validateFirmware(flash);
        const auto inventory = sources.exists("release-sources.json")
            ? readJson(sources.filePath("release-sources.json")) : QJsonObject{};
        const auto revision = inventory["revision"].toString(), previous = installed["source_revision"].toString();
        const auto fingerprints = inventory["game_build_fingerprints"].toObject();
        const auto shared = fingerprints[revision].toString();
        const auto releases = inventory["releases"].toObject();
        const auto from = releaseVersion(installed["source_release"].toString());
        const auto to = releaseVersion(releases[revision].toString());
        const bool newerInstalled = !from.isNull() && !to.isNull() && from > to;
        const bool current = newerInstalled || (!revision.isEmpty() &&
            (revision == previous || (shared.size() == 64 && shared == fingerprints[previous].toString())));
        if (!current) {
            const auto tempParent = sources.filePath("runtime/setup");
            rejectLinks(sources.absolutePath(), tempParent);
            require(QDir().mkpath(tempParent), "Cannot create the native update workspace.");
            QTemporaryDir work(QDir(tempParent).filePath("update-XXXXXX"));
            require(work.isValid(), "Cannot create the native update session.");
            const QJsonObject paths{{"eboot_elf", elf}, {"dev_flash", flash}, {"game_root", disc}};
            const QJsonObject profile{{"title_id", title}, {"elf_sha256", elfHash}, {"adapter_family", family}};
            const auto built = compileGame(sources, QDir(prefix), QDir(work.path()), worker, paths, profile, jobs, log, cancel);
            installBuild(game, QDir(prefix), built, cancel);
            updated = true;
        } else if (newerInstalled && log) {
            log("The installed game is newer than this BuzzSetup source bundle.");
        }
    }

    if (move) {
        require(QDir().rename(gameRoot, destination),
                "Could not move the prepared game. Close Buzz and ensure both locations are on the same drive.");
        if (log)
            log("Moved the prepared game and settings to " + destination);
    }
    if (!data.isEmpty()) {
        const auto legacy = QDir(destination).filePath("runtime/gamedata");
        const auto saves = install.filePath("saves");
        rejectLinks(destination, legacy);
        rejectLinks(install.absolutePath(), saves);
        if (QFileInfo(legacy).isDir() && !QFileInfo::exists(saves))
            require(QDir().rename(legacy, saves), "Could not move the previous game data to the launcher saves folder.");
    }
    if (log)
        log(updated ? "Game updated. Existing saves and settings are ready to use." : "No game update is needed.");
    return updated || move;
}
} // namespace prepare
