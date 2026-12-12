#include "wizard.h"
#include "game_build.h"
#include "windows_child_process.h"
#include "install_folders.h"
#include "release_update.h"
#include "common.h"
#include "system_keys.h"
#include "steam_shortcut.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QIcon>
#include <QLibrary>
#include <QLocale>
#include <QMessageBox>
#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#endif
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QSysInfo>
#include <QSet>
#include <QSettings>
#include <QTextCursor>
#include <QTranslator>
#include <QLibraryInfo>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVersionNumber>
#include <algorithm>
#include <functional>
#include <utility>
#include <QWidget>

// The catalogs are a resource of the static wizard library.
static void initializeSetupTranslations() { Q_INIT_RESOURCE(setup_translations); }

namespace {
// Interface strings; the catalogs live in preparation/i18n (context "BuzzSetup").
QString T(const char* text) { return QCoreApplication::translate("BuzzSetup", text); }

// Interface languages of the Buzz! games, in their own names. English is the source.
struct InterfaceLanguage {
    const char* code;
    const char* name;
};
constexpr InterfaceLanguage interfaceLanguages[] = {
    {"en", "English"}, {"pl", "Polski"}, {"de", "Deutsch"}, {"fr", "Français"}, {"it", "Italiano"},
    {"es", "Español"}, {"nl", "Nederlands"}, {"pt", "Português"}, {"sv", "Svenska"}, {"da", "Dansk"},
    {"no", "Norsk"}, {"fi", "Suomi"}, {"ru", "Русский"}, {"cs", "Čeština"}, {"el", "Ελληνικά"},
    {"hr", "Hrvatski"}};

bool supportedLanguage(const QString& code) {
    for (const auto& language : interfaceLanguages)
        if (code == QLatin1String(language.code)) return true;
    return false;
}

// Without a saved choice BuzzSetup follows the system language, or English.
QString systemLanguage() {
    const auto language = QLocale::system().language();
    if (language == QLocale::NorwegianBokmal || language == QLocale::NorwegianNynorsk) return "no";
    const auto code = QLocale::languageToCode(language);
    return supportedLanguage(code) ? code : QStringLiteral("en");
}

QSettings setupSettings() { return QSettings("BuzzRecomp", "BuzzSetup"); }

QString savedLanguage() {
    const auto saved = setupSettings().value("interfaceLanguage").toString();
    return supportedLanguage(saved) ? saved : systemLanguage();
}

void applyLanguage(const QString& code) {
    initializeSetupTranslations();
    static QTranslator application, qt;
    QCoreApplication::removeTranslator(&application);
    QCoreApplication::removeTranslator(&qt);
    QLocale::setDefault(QLocale(code));
    if (code != "en" && application.load(":/setup/i18n/buzzsetup_" + code + ".qm"))
        QCoreApplication::installTranslator(&application);
    const QLocale locale(code);
    if (code != "en" && (qt.load(locale, "qtbase", "_", QCoreApplication::applicationDirPath() + "/translations") ||
                         qt.load(locale, "qtbase", "_", QLibraryInfo::path(QLibraryInfo::TranslationsPath))))
        QCoreApplication::installTranslator(&qt);
}


bool hasSources(const QDir& dir) {
    return dir.exists("port/CMakeLists.txt") && dir.exists("preparation/src/main.cpp");
}

QString findCheckout() {
    for (const auto& start : {QCoreApplication::applicationDirPath(), QDir::currentPath()}) {
        QDir dir(start);
        do {
            const QDir bundled(dir.filePath("build-files"));
            if (bundled.exists("release-sources.json") && hasSources(bundled))
                return bundled.absolutePath();
            if (hasSources(dir))
                return dir.absolutePath();
        } while (dir.cdUp());
    }
    return {};
}

QLabel* label(const QString& text, const QString& role) {
    auto* widget = new QLabel(text);
    widget->setObjectName(role);
    widget->setTextFormat(Qt::PlainText);
    widget->setWordWrap(true);
    return widget;
}

QVBoxLayout* card(QVBoxLayout& parent, const QString& role) {
    auto* frame = new QFrame;
    frame->setObjectName(role);
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(18, 13, 18, 13);
    layout->setSpacing(7);
    parent.addWidget(frame);
    return layout;
}

class Wizard final : public QWidget {
    QLabel status;
    QLabel *guidance{}, *prepareTitle{}, *heroDescription{}, *gameVersion{};
    QWidget* discKeyLabel{};
    QString startupRoot;
    bool attemptedUpgrade = false;
    QWidget* inputs{};
    QCheckBox showGameFiles{T("Show game files")};
    QProgressBar progress;
    QPlainTextEdit log;
    QFile reportLog;
    QCheckBox details{T("Show activity log")};
    QNetworkAccessManager keyDownloads;
    ReleaseUpdate releases{this};
    QPushButton* updateGame{};
    QProcess process;
    QTimer recheck;
    QTemporaryDir controlFiles;
    QSpinBox jobs;
    QCheckBox upscaler{T("Download the optional Real-ESRGAN texture upscaler")};
    QPushButton* installUpscalerButton{};
    QLineEdit *project{}, *game{}, *firmware{}, *keys{}, *discKey{}, *update{}, *resume{};
    QPushButton *check{}, *setup{}, *submodules{}, *prepare{}, *play{}, *openGame{}, *addToSteam{}, *pythonInstall{}, *gitInstall{}, *vsInstall{}, *linuxInstall{}, *cancel{};
    QPushButton *vsDownload{}, *recheckSystem{}, *containerSetup{};
    QPushButton* questionStudio{};
    QPushButton* downloadKeysButton{};
    QComboBox language;
    std::function<void(const QRect&)> reopen;
    QString powershell, python, git, winget, vsInstaller;
    QString packageManager;
    QStringList packageArgs;
    // Linux hosts without a compiler toolchain (SteamOS and other image-based
    // systems) build inside a distrobox container; the game still runs here.
    QString distrobox;
    const QString containerName = qEnvironmentVariable("BUZZ_BUILD_CONTAINER", "buzz-prepare");
    bool containerMode = false;
    std::function<void()> afterSuccess;
    const bool linuxHost = QSysInfo::kernelType() == "linux";
    const bool windowsHost = QSysInfo::kernelType() == "winnt";
    bool supported = false;
    bool busy = false;
    bool localToolsReady = false;
    bool nativeToolsReady = false;
    bool canInstallWindowsTools = false;
    bool installingWindowsTools = false;
    QByteArray windowsToolsOutput;
    bool prepareAfterSetup = false;

    bool verifyPython(const QString& program, const QString& code) const {
        if (program.isEmpty()) return false;
        QProcess probe;
        configureWindowsChild(probe);
        probe.setProcessEnvironment(process.processEnvironment());
        if (QFileInfo(root()).isDir()) probe.setWorkingDirectory(root());
        probe.start(program, {"-c", code});
        return probe.waitForFinished(3000) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0;
    }

    QLineEdit* pathRow(QFormLayout& form, const QString& name, const QString& filter, bool folders,
                       const QString& placeholder = {}, QString fileLabel = {}) {
        if (fileLabel.isEmpty()) fileLabel = T("Browse…");
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* path = new QLineEdit;
        path->setPlaceholderText(placeholder);
        path->setAccessibleName(name);
        layout->addWidget(path, 1);
        if (!filter.isEmpty()) {
            auto* file = new QPushButton(fileLabel);
            file->setAccessibleName(T("Choose file for %1").arg(name));
            layout->addWidget(file);
            connect(file, &QPushButton::clicked, this, [this, path, name, filter] {
                const auto start = path->text().isEmpty()
                    ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : path->text();
                const auto selected = QFileDialog::getOpenFileName(this, name, start, filter);
                if (!selected.isEmpty()) path->setText(selected);
            });
        }
        if (folders) {
            auto* folder = new QPushButton(T("Folder…"));
            folder->setAccessibleName(T("Choose folder for %1").arg(name));
            layout->addWidget(folder);
            connect(folder, &QPushButton::clicked, this, [this, path, name] {
                const auto selected = QFileDialog::getExistingDirectory(this, name, path->text());
                if (!selected.isEmpty()) path->setText(selected);
            });
        }
        form.addRow(name, row);
        return path;
    }

    QPushButton* button(QLayout& layout, const QString& text, const std::function<void()>& action) {
        auto* result = new QPushButton(text);
        layout.addWidget(result);
        connect(result, &QPushButton::clicked, this, action);
        return result;
    }

    void openPage(const QUrl& url) {
        if (!QDesktopServices::openUrl(url)) {
            log.appendPlainText(T("Could not open the page in your browser. Open this address manually:\n%1").arg(url.toString()));
            details.setChecked(true);
        }
    }

    QString root() const {
        if (project->text().isEmpty()) return {};
        const QDir dir(QFileInfo(project->text()).absoluteFilePath());
        const QDir bundled(dir.filePath("build-files"));
        return bundled.exists("release-sources.json") && hasSources(bundled)
            ? bundled.absolutePath() : dir.absolutePath();
    }
    QString cancelFile() const { return controlFiles.filePath("cancel"); }
    QString toolHome() const { return qEnvironmentVariable("BUZZ_TOOL_ENV", root() + "/toolenv"); }
    QString toolPython() const { return toolHome() + (linuxHost ? "/bin/python" : "/Scripts/python.exe"); }
    QString nativeToolHome() const {
        return QFileInfo(qEnvironmentVariable("BUZZ_NATIVE_TOOLS", root() + "/native-tools")).absoluteFilePath();
    }
    QString nativeWorker() const {
        return QDir(QCoreApplication::applicationDirPath()).filePath(linuxHost ? "BuzzPrepare" : "BuzzPrepare.exe");
    }
    bool configuredContainer() const {
        return QFileInfo::exists(containerMarker()) || qEnvironmentVariableIsSet("BUZZ_BUILD_CONTAINER");
    }
    QString gameName() const { return linuxHost ? "BuzzQuizWorldRecomp" : "BuzzQuizWorldRecomp.exe"; }
    QString gameDir() const { return prepare::gameDirectory(QDir(root()), gameName()); }
    QString gameExe() const { return root().isEmpty() ? QString() : QDir(gameDir()).filePath(gameName()); }
    QString containerMarker() const {
        return root() + (nativeToolsReady ? "/runtime/setup/native-build-container-ready"
                                          : "/runtime/setup/build-container-ready");
    }
    // Buzz! Question Studio: bundled next to BuzzSetup in release packages
    // (same folder on Windows, bin/ on Linux) or built in a checkout.
    QString questionStudioExe() const {
        const QDir app(QCoreApplication::applicationDirPath());
        const QStringList candidates = windowsHost
            ? QStringList{app.filePath("BuzzQuestionStudio.exe"),
                          root() + "/dist-studio/bin/BuzzQuestionStudio.exe"}
            : QStringList{app.filePath("BuzzQuestionStudio"), root() + "/dist-studio/bin/BuzzQuestionStudio",
                          root() + "/build-studio/linux/BuzzQuestionStudio"};
        for (const auto& candidate : candidates)
            if (!root().isEmpty() || candidate.startsWith(app.absolutePath()))
                if (QFileInfo(candidate).isFile() && QFileInfo(candidate).isExecutable())
                    return QFileInfo(candidate).absoluteFilePath();
        return {};
    }
    void openQuestionStudio() {
        const auto program = questionStudioExe();
        if (program.isEmpty()) return;
        QProcess studio;
        // Inside the AppImage, start the image again (AppRun --studio): it stays
        // mounted for Question Studio even after BuzzSetup closes.
        const auto appImage = qEnvironmentVariable("APPIMAGE");
        const bool viaAppImage = linuxHost && !appImage.isEmpty() && QFileInfo(appImage).isExecutable() &&
                                 program.startsWith(QCoreApplication::applicationDirPath());
        studio.setProgram(viaAppImage ? appImage : program);
        QStringList args;
        if (viaAppImage)
            args << "--studio";
        else if (QFileInfo(gameExe()).isFile())
            args << "--game-dir" << QDir::toNativeSeparators(gameDir());
        studio.setArguments(args);
        studio.setWorkingDirectory(QFileInfo(program).absolutePath());
        if (!studio.startDetached()) {
            guidance->setText(T("Could not start Question Studio."));
            log.appendPlainText(T("Could not start %1.").arg(QDir::toNativeSeparators(program)));
            details.setChecked(true);
        }
    }
    // Run a build step on the host, or inside the build container.
    void startBuild(const QString& program, const QStringList& args, const QString& activity, bool appendLog = false) {
        if (busy) return;
        if (appendLog) log.appendPlainText(QString());
        if (!root().isEmpty()) {
            const auto logs = prepare::logsDirectory(QDir(root()));
            if (QDir().mkpath(logs)) {
                reportLog.setFileName(QDir(logs).filePath("buzz-setup.log"));
                reportLog.open(QIODevice::WriteOnly | QIODevice::Unbuffered |
                               (appendLog ? QIODevice::Append : QIODevice::Truncate));
            }
        }
        if (containerMode)
            start(distrobox, QStringList{"enter", containerName, "--", program} + args, activity);
        else
            start(program, args, activity);
    }

    static bool succeeds(const QString& program, const QStringList& args) {
        if (program.isEmpty()) return false;
        QProcess probe;
        configureWindowsChild(probe);
        probe.start(program, args);
        return probe.waitForFinished(2500) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0;
    }

    bool hasInputs() const {
        return !game->text().isEmpty() && QFileInfo::exists(game->text()) &&
               !firmware->text().isEmpty() && QFileInfo::exists(firmware->text());
    }

    void startGameUpdate(bool bundledOnly) {
        details.setChecked(true);
        QStringList args = nativeToolsReady
            ? QStringList{"--rebuild-game", "--project", root(), "--native-tools", nativeToolHome()}
            : QStringList{root() + "/tools/update-game.py"};
        args << "--jobs" << QString::number(jobs.value());
        if (bundledOnly && !nativeToolsReady) args << "--bundled-only";
        startBuild(nativeToolsReady ? nativeWorker() : toolPython(), args,
                   T("Updating the installed game. Keep this window open while it builds…"));
    }

    void refreshGameVersion(bool ready) {
        if (!ready) {
            gameVersion->setText(T("Installed game: not found"));
            return;
        }
        const QDir dir(root());
        const auto manifest = [](const QString& name) {
            QFile file(name);
            return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
        };
        const auto gameBuild = manifest(QDir(gameDir()).filePath("game-build.json"));
        const auto bundle = manifest(dir.filePath("release-sources.json"));
        const auto releases = bundle.value("releases").toObject();
        const auto revision = gameBuild.value("source_revision").toString();
        const auto tag = releases.value(revision).toString(gameBuild.value("source_release").toString());
        QString description = tag;
        if (description.isEmpty())
            description = revision.isEmpty() ? T("unknown version") : T("revision %1").arg(revision.left(12));
        gameVersion->setText(T("Installed game: %1").arg(description));
        const auto targetRevision = bundle.value("revision").toString();
        const auto target = releases.value(targetRevision).toString();
        const auto fingerprints = bundle.value("game_build_fingerprints").toObject();
        const auto gameFingerprint = fingerprints.value(revision).toString();
        if (QDir(gameDir()).dirName() == "game" && gameFingerprint.size() == 64 &&
                gameFingerprint == fingerprints.value(targetRevision).toString()) return;
        if (attemptedUpgrade || startupRoot != root() || dir.exists(".git") || tag.isEmpty() ||
            target != QStringLiteral("v" BUZZ_PREPARE_VERSION) ||
            QVersionNumber::fromString(tag.mid(1)) >= QVersionNumber::fromString(target.mid(1))) return;
        if (!updateGame->isEnabled()) {
            guidance->setText(T("Game update to %1 pending. Set up the build tools in Advanced options.").arg(target));
            return;
        }
        QTimer::singleShot(0, this, [this] {
            if (!busy && !attemptedUpgrade && root() == startupRoot && updateGame->isEnabled()) {
                attemptedUpgrade = true;
                startGameUpdate(true);
            }
        });
    }

    void showState(bool ready, const QString& problem) {
        showGameFiles.setVisible(ready);
        discKey->parentWidget()->setVisible(nativeToolsReady);
        discKeyLabel->setVisible(nativeToolsReady);
        if (!ready) showGameFiles.setChecked(false);
        inputs->setVisible(!ready || showGameFiles.isChecked());
        heroDescription->setText(ready ? T("Your copy is ready to play on this PC.")
                                       : T("Set up and play your own copy on this PC."));
        prepareTitle->setText(ready ? T("Ready to play") : T("2   Prepare to play"));
        play->setVisible(ready);
        openGame->setVisible(ready);
        updateGame->setVisible(ready && qEnvironmentVariable("RECOMPLAUNCHER") != "1");
        updateGame->setEnabled(ready && localToolsReady && (!containerMode || configuredContainer()) &&
                               (nativeToolsReady || QFileInfo::exists(root() + "/tools/update-game.py")));
        updateGame->setToolTip(updateGame->isEnabled() ? QString() :
            T("Set up the build tools and local build dependencies in Advanced options."));
        addToSteam->setVisible(ready && linuxHost && !steam::accountConfigDirs().isEmpty());
        questionStudio->setVisible(!questionStudioExe().isEmpty());
        prepare->setVisible(!ready);
        upscaler.setVisible(!ready);
        installUpscalerButton->setVisible(ready && QFileInfo(nativeWorker()).isExecutable());
        cancel->hide();
        progress.hide();
        downloadKeysButton->setEnabled(!root().isEmpty() && hasSources(QDir(root())));
        guidance->setText(ready ? T("Play Buzz! or open the game folder to find your local copy.")
            : !problem.isEmpty() ? problem
            : !hasInputs() ? T("Choose your game disc and firmware above to continue.")
            : !localToolsReady ? T("Prepare game will install the local build dependencies first.")
                               : T("Ready to prepare your game. Keep this window open while it builds."));
        refreshGameVersion(ready);
    }

    void refreshLinux(QProcessEnvironment environment) {
        const auto homeBin = QDir::homePath() + "/.local/bin";
        const auto search = (environment.value("PATH") + ':' + homeBin).split(':', Qt::SkipEmptyParts);
        const auto locate = [&search](const QString& name) { return QStandardPaths::findExecutable(name, search); };
        environment.insert("PATH", search.join(':'));
        environment.insert("PYTHONIOENCODING", "utf-8");
        environment.insert("BUZZ_BUILD_ACTIVITY_LOG", "1");
        process.setProcessEnvironment(environment);
        python = locate("python3");
        git = locate("git");
        distrobox = locate("distrobox");
        const QDir dir(root());
        const bool gitCheckout = !root().isEmpty() && dir.exists(".git");
        const bool bundled = !root().isEmpty() && !gitCheckout && dir.exists("release-sources.json");
        const bool checkout = (gitCheckout || bundled) && hasSources(dir);
        const bool sources = checkout && dir.exists("ps3recomp/CMakeLists.txt") && dir.exists("third_party/zlib/CMakeLists.txt");
        nativeToolsReady = sources && prepare::hasNativeBuildTools(nativeToolHome()) &&
                           QFileInfo(nativeWorker()).isExecutable();
        const bool basePython = gitCheckout && !nativeToolsReady &&
            verifyPython(python, "import sys, venv, ensurepip; assert sys.version_info >= (3, 10)");
        const bool compiler = !locate("clang").isEmpty() && !locate("clang++").isEmpty() && !locate("c++").isEmpty();
        const bool buildTools = nativeToolsReady ? !locate("cmake").isEmpty() && !locate("ninja").isEmpty()
                                                 : !locate("patch").isEmpty();
        const bool sdl = succeeds(locate("pkg-config"), {"--exists", "sdl2 >= 2.0.18"});
        const bool hostTools = compiler && buildTools && sdl && (nativeToolsReady || basePython);
        containerMode = (!hostTools || qEnvironmentVariableIsSet("BUZZ_BUILD_CONTAINER")) && !distrobox.isEmpty();
        const bool containerReady = containerMode && sources && configuredContainer();
        // A container-made venv points at the container's Python: check its files only.
        const bool tools = nativeToolsReady || (gitCheckout && sources && QFileInfo::exists(toolHome() + "/bin/cmake") && QFileInfo::exists(toolHome() + "/bin/ninja") &&
            (containerMode ? QFileInfo::exists(toolPython()) : verifyPython(toolPython(),
            "import sys, capstone, construct, pycdlib, tabulate, tqdm; from Crypto.Cipher import AES; "
            "from importlib.metadata import version; from pathlib import Path; assert sys.version_info >= (3, 10); "
            "assert all(version(name.strip()) == pin.split(';', 1)[0].strip() for name, pin in "
            "(line.split('==', 1) for line in Path('requirements.txt').read_text().splitlines() "
            "if '==' in line and ';' not in line and not line.lstrip().startswith('#')))")));
        localToolsReady = tools;
        QLibrary vulkan("vulkan", 1);
        const bool loader = vulkan.load();
        bool cpu = false;
#if defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
        __builtin_cpu_init();
        cpu = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#endif
        const QStringList systemPaths{"/usr/bin", "/bin"};
        packageManager = QStandardPaths::findExecutable("apt-get", systemPaths);
        if (!packageManager.isEmpty()) {
            packageArgs = QStringList{"install", "-y", "build-essential", "clang",
                "patch", "git", "pkg-config", "libsdl2-dev", "libvulkan1", "mesa-vulkan-drivers", "vulkan-tools"};
            packageArgs << (nativeToolsReady ? QStringList{"cmake", "ninja-build"} : QStringList{"python3-venv"});
        } else if (!(packageManager = QStandardPaths::findExecutable("dnf", systemPaths)).isEmpty()) {
            packageArgs = QStringList{"install", "-y", "gcc-c++", "clang",
                "patch", "git", "pkgconf-pkg-config", "pkgconfig(sdl2)", "vulkan-loader", "mesa-vulkan-drivers", "vulkan-tools"};
            packageArgs << (nativeToolsReady ? QStringList{"cmake", "ninja-build"} : QStringList{"python3"});
        } else if (!(packageManager = QStandardPaths::findExecutable("pacman", systemPaths)).isEmpty()) {
            packageArgs = QStringList{"-S", "--needed", "--noconfirm", "base-devel", "clang",
                "git", "sdl2-compat", "vulkan-icd-loader", "vulkan-tools"};
            packageArgs << (nativeToolsReady ? QStringList{"cmake", "ninja"} : QStringList{"python"});
        }
        const auto mark = [](bool ok) { return ok ? T("OK") : T("missing"); };
        const bool existingDist = checkout && QFileInfo::exists(gameDir());
        status.setText(T("%1 | AVX2/FMA %2 | Git %3 | Python/venv %4 | Clang %5 | patch %6\n"
                         "Build sources %7 | submodules %8 | local Python environment %9")
                           .arg(QSysInfo::prettyProductName(), mark(cpu), mark(!git.isEmpty()), mark(basePython),
                                mark(compiler), mark(buildTools),
                                bundled && sources ? T("included in this package") : mark(checkout), mark(sources), mark(tools)) +
                       T("\nSDL2 %1 | Vulkan loader %2").arg(mark(sdl), mark(loader)));
        if (nativeToolsReady || bundled)
            status.setText(T("%1 | AVX2/FMA %2 | Clang %3 | CMake and Ninja %4\n"
                             "Native build sources %5 | SDL2 %6 | Vulkan loader %7")
                               .arg(QSysInfo::prettyProductName(), mark(cpu), mark(compiler), mark(buildTools),
                                    mark(sources), mark(sdl), mark(loader)));
        if (containerMode)
            status.setText(status.text() + T("\nThis system has no compiler toolchain: the game is built in the "
                "distrobox container \"%1\" (%2). The prepared game runs directly on this system.")
                .arg(containerName, containerReady ? T("ready") : T("not set up yet")));
        if (!supported) status.setText(status.text() + T("\nThe game build requires Linux x86-64."));
        if (!loader) status.setText(status.text() + T("\nInstall the Vulkan loader and a compatible driver for your GPU."));
        if (existingDist) status.setText(status.text() + T("\nMove the existing game folder to prepare another copy."));
        linuxInstall->setEnabled(supported && !packageManager.isEmpty());
        submodules->setVisible(!bundled);
        submodules->setEnabled(supported && gitCheckout && !sources && !git.isEmpty());
        setup->setEnabled(gitCheckout && !nativeToolsReady && supported && sources && (containerMode ? containerReady : basePython));
        const bool buildReady = containerMode ? containerReady : hostTools;
        prepare->setEnabled(supported && checkout && sources && (tools || setup->isEnabled()) &&
                            cpu && buildReady && loader && (bundled || !git.isEmpty()) &&
                            !existingDist && controlFiles.isValid() && hasInputs());
        const bool ready = supported && checkout && QFileInfo(gameExe()).isExecutable();
        containerSetup->setVisible(containerMode && (nativeToolsReady || gitCheckout) && (!ready || !containerReady));
        containerSetup->setEnabled(supported && containerMode && sources);
        containerSetup->setText(containerReady ? T("Repair the build container") : T("Set up the build container"));
        linuxInstall->setVisible(!ready && !containerMode && (nativeToolsReady || gitCheckout) &&
                                 !(hostTools && loader && (bundled || !git.isEmpty())));
        QString problem;
        if (!supported || !cpu)
            problem = T("Preparation requires a Linux x64 PC with AVX2 and FMA.");
        else if (bundled && !nativeToolsReady)
            problem = T("Extract the entire BuzzPrepare archive or reopen the complete AppImage.");
        else if (!checkout || !sources)
            problem = T("Choose your checkout and initialize its submodules in Advanced options.");
        else if (existingDist && !ready)
            problem = T("Move the incomplete game folder aside before preparing another copy.");
        else if (!controlFiles.isValid())
            problem = T("BuzzSetup needs a writable temporary folder.");
        else if (containerMode && !containerReady)
            problem = T("Set up the build container below. It downloads the compiler and libraries once, without changing your system.");
        else if (!loader)
            problem = T("Install the Vulkan loader and a driver for your GPU, then recheck in Advanced options.");
        else if (!containerMode && !(hostTools && (bundled || !git.isEmpty())))
            problem = T("Install the missing system tools below, then recheck in Advanced options.");
        showState(ready, problem);
    }

    void refresh() {
        if (busy) return;
        auto environment = QProcessEnvironment::systemEnvironment();
        if (linuxHost) {
            refreshLinux(environment);
            return;
        }
        auto search = environment.value("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
        for (const auto& scope : {QStringLiteral("User"), QStringLiteral("Machine")}) {
            const auto key = scope == "User"
                ? "HKEY_CURRENT_USER\\Environment"
                : "HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";
            QSettings settings(key, QSettings::NativeFormat);
            search.append(settings.value("Path").toString().split(QDir::listSeparator(), Qt::SkipEmptyParts));
        }
        search.append(environment.value("LOCALAPPDATA") + "/Programs/Python/Python312");
        search.append(environment.value("ProgramFiles") + "/Git/cmd");
        auto locate = [&search](const QString& name) { return QStandardPaths::findExecutable(name, search); };
        powershell = locate("powershell.exe");
        git = locate("git.exe");
        winget = locate("winget.exe");
        python = locate("python.exe");
        const QString installedPython = environment.value("LOCALAPPDATA") + "/Programs/Python/Python312/python.exe";
        if (QFileInfo(installedPython).isFile()) python = installedPython;
        if (python.contains("/WindowsApps/", Qt::CaseInsensitive)) python.clear();
        // The process PATH already holds the registry entries; without de-duplication the
        // doubled PATH overflows cmd.exe's 8191-character line in VsDevCmd.bat (issue #9).
        QStringList uniqueSearch;
        QSet<QString> seen;
        // Registry Path values are REG_EXPAND_SZ, so expand %VAR% before comparing.
        auto expand = [&environment](QString value) {
            for (qsizetype start = value.indexOf('%'); start >= 0; start = value.indexOf('%', start)) {
                const auto end = value.indexOf('%', start + 1);
                if (end < 0) break;
                const auto name = value.mid(start + 1, end - start - 1);
                if (name.isEmpty() || !environment.contains(name)) { start = end; continue; }
                const auto replacement = environment.value(name);
                value.replace(start, end - start + 1, replacement);
                start += replacement.size();
            }
            return value.trimmed();
        };
        for (const auto& raw : search) {
            const auto entry = expand(raw);
            auto key = QDir::cleanPath(QDir::fromNativeSeparators(entry)).toLower();
            while (key.size() > 3 && key.endsWith('/')) key.chop(1);
            if (key.isEmpty() || seen.contains(key)) continue;
            seen.insert(key);
            uniqueSearch.append(entry);
        }
        environment.insert("PATH", uniqueSearch.join(QDir::listSeparator()));
        // A stale certificate override breaks Python's TLS and with it the compiler download.
        for (const auto& name : {QStringLiteral("SSL_CERT_FILE"), QStringLiteral("SSL_CERT_DIR"),
                                 QStringLiteral("REQUESTS_CA_BUNDLE"), QStringLiteral("CURL_CA_BUNDLE")}) {
            const auto value = environment.value(name);
            if (!value.isEmpty() && !QFileInfo::exists(value)) environment.remove(name);
        }
        environment.remove("BUZZ_TOOL_ENV");
        environment.insert("PYTHONIOENCODING", "utf-8");
        environment.insert("BUZZ_BUILD_ACTIVITY_LOG", "1");
        process.setProcessEnvironment(environment);

        const QDir dir(root());
        const bool checkout = !root().isEmpty() && hasSources(dir);
        const bool sources = checkout && dir.exists("ps3recomp/CMakeLists.txt") && dir.exists("third_party/zlib/CMakeLists.txt");
        nativeToolsReady = sources && dir.exists("scripts/build-native-game.ps1") &&
                           prepare::hasNativeBuildTools(nativeToolHome()) && QFileInfo(nativeWorker()).isFile();
        const bool gitCheckout = checkout && QFileInfo::exists(dir.filePath(".git"));
        const bool bundled = !root().isEmpty() && !gitCheckout && dir.exists("release-sources.json");
        const bool basePython = gitCheckout && !nativeToolsReady && supported && verifyPython(python, "import sys, venv; assert sys.version_info >= (3, 11) and sys.maxsize > 2**32");
        const bool tools = nativeToolsReady || (gitCheckout && supported && sources && dir.exists("toolenv/Scripts/python.exe") &&
            dir.exists("toolenv/Scripts/cmake.exe") && dir.exists("toolenv/Scripts/ninja.exe") &&
            verifyPython(toolPython(), "import sys, capstone, clang_tool_chain, construct, pycdlib, tabulate, tqdm; "
                                       "from Crypto.Cipher import AES; from importlib.metadata import version; "
                                       "from pathlib import Path; assert sys.version_info >= (3, 11) and sys.maxsize > 2**32; "
                                       "assert all(version(name.strip()) == pin.split(';', 1)[0].strip() for name, pin in "
                                       "(line.split('==', 1) for line in Path('requirements.txt').read_text().splitlines() "
                                       "if '==' in line and not line.lstrip().startswith('#')))"));
        localToolsReady = tools;
        const auto vsDirectory = environment.value("ProgramFiles(x86)") + "/Microsoft Visual Studio/Installer/";
        const auto vswhere = vsDirectory + "vswhere.exe";
        const bool hasVswhere = QFileInfo(vswhere).isFile();
        vsInstaller = QFileInfo(vsDirectory + "setup.exe").isFile() ? vsDirectory + "setup.exe" : QString{};
        bool compiler = false;
        if (supported && hasVswhere) {
            const auto hasToolset = [&](const QString& range, const QString& component) {
                QProcess probe;
                configureWindowsChild(probe);
                probe.start(vswhere, {"-latest", "-products", "*", "-version", range,
                                      "-requires", component, "-property", "installationPath"});
                return probe.waitForFinished(2000) && probe.exitCode() == 0 &&
                       !probe.readAllStandardOutput().trimmed().isEmpty();
            };
            compiler = hasToolset("[17.0,18.0)", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64") ||
                       hasToolset("[18.0,19.0)", "Microsoft.VisualStudio.Component.VC.14.44.17.14.x86.x64");
        }
        bool windowsSdkReady = false;
        QString kitsRoot;
#if defined(Q_OS_WIN)
        const QSettings installedKits(R"(HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows Kits\Installed Roots)",
                                      QSettings::Registry32Format);
        kitsRoot = installedKits.value("KitsRoot10").toString();
#endif
        if (kitsRoot.isEmpty())
            kitsRoot = environment.value("ProgramFiles(x86)") + "/Windows Kits/10";
        const QDir kits(QDir::fromNativeSeparators(kitsRoot));
        QStringList versions;
        for (const auto* directory : {"Include", "Lib", "bin"}) {
            for (const auto& entry : QDir(kits.filePath(directory)).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                const auto version = QVersionNumber::fromString(entry);
                if (version.segmentCount() == 4 && version.toString() == entry && !versions.contains(entry))
                    versions.append(entry);
            }
        }
        std::sort(versions.begin(), versions.end(), [](const QString& left, const QString& right) {
            return QVersionNumber::fromString(left) > QVersionNumber::fromString(right);
        });
        QStringList detectedSdks;
        const auto hasSdkFile = [&kits](const QString& file) { return QFileInfo(kits.filePath(file)).isFile(); };
        const auto hasSdkTools = [&hasSdkFile](const QString& bin) {
            return hasSdkFile(bin + "/rc.exe") && hasSdkFile(bin + "/mt.exe");
        };
        for (const auto& version : versions) {
            const auto include = "Include/" + version;
            const auto lib = "Lib/" + version;
            const bool complete = hasSdkFile(include + "/um/Windows.h") && hasSdkFile(include + "/ucrt/stdio.h") &&
                hasSdkFile(lib + "/um/x64/kernel32.lib") && hasSdkFile(lib + "/ucrt/x64/ucrt.lib") &&
                (hasSdkTools("bin/" + version + "/x64") || hasSdkTools("bin/x64"));
            windowsSdkReady = windowsSdkReady || complete;
            detectedSdks.append(complete ? version : T("%1 (incomplete)").arg(version));
        }
        const bool vulkan = QFileInfo(environment.value("SystemRoot") + "/System32/vulkan-1.dll").isFile();
        bool cpu = false;
#if defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
        int registers[4];
        __cpuid(registers, 1);
        cpu = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) && (registers[2] & (1 << 12));
#endif
        const bool existingDist = checkout && QFileInfo::exists(gameDir());
        const auto mark = [](bool ok) { return ok ? T("OK") : T("missing"); };
        status.setText(supported
            ? T("Windows x64 | PowerShell %1 | Python %2 | C++ %3 | Windows SDK %4\n"
                "Build sources %5 | local Python environment %6 | Vulkan loader %7")
                  .arg(mark(!powershell.isEmpty()), mark(basePython), mark(compiler),
                       detectedSdks.isEmpty() ? mark(false) : detectedSdks.join(", "),
                       bundled && sources ? T("included in this package") : mark(sources && gitCheckout),
                       mark(tools), mark(vulkan))
            : T("%1 (%2). Full game preparation requires Windows or Linux x64.")
                  .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()));
        if ((nativeToolsReady || bundled) && supported)
            status.setText(T("Windows x64 | PowerShell %1 | C++ %2 | Windows SDK %3\n"
                             "Native build sources %4 | Vulkan loader %5")
                               .arg(mark(!powershell.isEmpty()), mark(compiler),
                                    detectedSdks.isEmpty() ? mark(false) : detectedSdks.join(", "),
                                    mark(sources), mark(vulkan)));
        if (supported && !vulkan) status.setText(status.text() + T("\nInstall your GPU vendor’s Vulkan-capable driver, then recheck."));
        const bool needsBuildTools = supported && !(compiler && windowsSdkReady);
        canInstallWindowsTools = needsBuildTools && !hasVswhere && vsInstaller.isEmpty() &&
            !winget.isEmpty() && !powershell.isEmpty() && dir.exists("scripts/build-windows.ps1");
        const auto componentHelp = T("In Visual Studio 2022 Installer, open Individual components and select the MSVC v143 "
                                     "x64/x86 build tools and one Windows 10 or 11 SDK.");
        if (needsBuildTools) status.setText(status.text() + '\n' + componentHelp + '\n' +
            T("For Visual Studio 2026, install MSVC v143 - VS 2022 C++ x64/x86 build tools (v14.44-17.14) under Individual components."));
        if (supported && !cpu) status.setText(status.text() + T("\nThe game requires AVX2 and FMA."));
        if (supported && winget.isEmpty()) status.setText(status.text() + T("\nUse the download pages for any missing tools."));
        if (!bundled && git.isEmpty()) status.setText(status.text() + T("\nGit is required for source checkouts."));
        if (bundled && !sources) status.setText(status.text() + T("\nExtract the complete BuzzPrepare ZIP before running it."));
        if (existingDist) status.setText(status.text() + T("\nMove the existing game folder to prepare another copy."));
        const bool needsPython = gitCheckout && supported && !basePython && !tools;
        pythonInstall->setText(winget.isEmpty() ? T("Download 64-bit Python") : T("Install 64-bit Python"));
        pythonInstall->setEnabled(needsPython);
        submodules->setVisible(!bundled);
        gitInstall->setEnabled(supported && !winget.isEmpty() && git.isEmpty());
        vsInstall->setText(vsInstaller.isEmpty() ? T("Install C++ Build Tools and Windows SDK")
                                                 : T("Open Visual Studio Installer"));
        vsInstall->setEnabled(needsBuildTools && (canInstallWindowsTools || !vsInstaller.isEmpty()));
        submodules->setEnabled(supported && gitCheckout && !sources && !git.isEmpty());
        setup->setEnabled(!nativeToolsReady && supported && sources && basePython && !powershell.isEmpty());
        prepare->setEnabled(supported && (bundled || (gitCheckout && !git.isEmpty())) && sources &&
                            (tools || setup->isEnabled()) && ((compiler && windowsSdkReady) || canInstallWindowsTools) &&
                            cpu && vulkan && !existingDist &&
                            controlFiles.isValid() && !powershell.isEmpty() && hasInputs());
        const bool ready = supported && checkout && QFileInfo(gameExe()).isFile();
        pythonInstall->setVisible(!ready && needsPython);
        gitInstall->setVisible(!ready && !bundled && gitInstall->isEnabled());
        vsInstall->setVisible(!ready && vsInstall->isEnabled());
        vsDownload->setVisible(!ready && needsBuildTools);
        recheckSystem->setVisible(!ready && (needsPython || needsBuildTools));
        QString problem;
        if (!supported || !cpu)
            problem = T("Preparation requires a Windows x64 PC with AVX2 and FMA.");
        else if (!checkout || (bundled && !nativeToolsReady))
            problem = T("Extract the entire BuzzPrepare ZIP to a writable folder and reopen BuzzSetup.");
        else if (!sources || (!bundled && !gitCheckout))
            problem = T("Choose your checkout and initialize its submodules in Advanced options.");
        else if (existingDist && !ready)
            problem = T("Move the incomplete game folder aside before preparing another copy.");
        else if (!controlFiles.isValid())
            problem = T("BuzzSetup needs a writable temporary folder.");
        else if (needsBuildTools && !canInstallWindowsTools)
            problem = componentHelp;
        else if (needsPython)
            problem = T("Install 64-bit Python 3.11 or later. If installing manually, add Python to PATH.");
        else if (!vulkan)
            problem = T("Install a Vulkan-capable driver for your graphics card.");
        else if (powershell.isEmpty() || (!bundled && git.isEmpty()))
            problem = T("A required system tool is missing. See the checklist in Advanced options.");
        showState(ready, problem);
    }

    void begin(const QString& activity) {
        busy = true;
        for (auto* control : findChildren<QPushButton*>()) control->setEnabled(false);
        for (auto* field : {project, game, firmware, keys, discKey, update, resume}) field->setEnabled(false);
        upscaler.setEnabled(false);
        jobs.setEnabled(false);
        language.setEnabled(false);
        guidance->setText(activity);
        progress.setRange(0, 0);
        progress.show();
    }

    void start(const QString& program, const QStringList& args, QString activity = {}) {
        if (busy) return;
        if (activity.isEmpty()) activity = T("Installing dependencies…");
        begin(activity);
        process.setWorkingDirectory(QFileInfo(root()).isDir() ? root() : QDir::homePath());
        process.start(program, args);
    }

    void downloadKeys() {
        if (busy || root().isEmpty() || !hasSources(QDir(root()))) return;
        const auto projectRoot = root();
        begin(T("Downloading shared PS3 keys…"));
        prepare::downloadSystemKeyFile(keyDownloads, *this, projectRoot, [this, projectRoot](const QString& error) {
            if (!error.isEmpty()) {
                done(error);
                return;
            }
            const auto output = QDir(projectRoot).filePath(prepare::downloadedKeysPath);
            keys->setText(QDir::toNativeSeparators(output));
            done(T("PS3 key file downloaded and selected."), true);
        });
    }

    void done(const QString& result, bool success = false) {
        const bool finishedWindowsTools = std::exchange(installingWindowsTools, false);
        log.appendPlainText(result);
        if (reportLog.isOpen()) {
            reportLog.write("\n" + result.toUtf8() + "\n");
            reportLog.close();
        }
        if (auto next = std::exchange(afterSuccess, nullptr); next && success) next();
        busy = false;
        for (auto* control : findChildren<QPushButton*>()) control->setEnabled(true);
        for (auto* field : {project, game, firmware, keys, discKey, update, resume}) field->setEnabled(true);
        upscaler.setEnabled(true);
        jobs.setEnabled(true);
        language.setEnabled(true);
        refresh();
        const bool continuePreparation = prepareAfterSetup;
        prepareAfterSetup = false;
        if (continuePreparation && success) {
            if (prepare->isEnabled() && !canInstallWindowsTools && localToolsReady) {
                startPreparation(true);
            } else if (prepare->isEnabled() && !canInstallWindowsTools && finishedWindowsTools) {
                prepareAfterSetup = true;
                startSetup(true);
            } else {
                guidance->setText(T("Review the dependency checklist in Advanced options before trying again."));
                log.appendPlainText(T("Preparation could not start. Check the dependencies and input paths above."));
            }
        } else if (!success) {
            guidance->setText(T("This step stopped. See the activity log for details, then try again."));
            details.setChecked(true);
        } else if (play->isVisible()) {
            play->setFocus();
        }
    }

    void startWindowsBuildTools() {
        installingWindowsTools = true;
        windowsToolsOutput.clear();
        startBuild(powershell, prepare::windowsBuildToolsCheckArguments(root(), true), T("Installing dependencies…"));
    }

    void startSetup(bool appendLog = false) {
        if (linuxHost) {
            startBuild(containerMode ? "python3" : python, {root() + "/tools/setup-linux.py"},
                       T("Installing the local build dependencies…"), appendLog);
            return;
        }
        startBuild(powershell, {"-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                                root() + "/scripts/Setup-Buzz.ps1", "-Python", python, "-BuildOnly"},
                   T("Installing dependencies…"), appendLog);
    }

    void startPreparation(bool appendLog = false) {
        const auto gamePath = QFileInfo(game->text()).absoluteFilePath();
        const auto firmwarePath = QFileInfo(firmware->text()).absoluteFilePath();
        QStringList args = nativeToolsReady
            ? QStringList{"--build-game", gamePath, "--project", root(), "--native-tools", nativeToolHome()}
            : QStringList{root() + "/tools/prepare-game.py", "--dist", "--game", gamePath};
        args << "--firmware" << firmwarePath;
        if (!keys->text().isEmpty()) args << "--keys" << QFileInfo(keys->text()).absoluteFilePath();
        if (nativeToolsReady && !discKey->text().isEmpty())
            args << "--disc-key-file" << QFileInfo(discKey->text()).absoluteFilePath();
        if (!update->text().isEmpty()) args << "--update" << QFileInfo(update->text()).absoluteFilePath();
        if (!resume->text().isEmpty()) {
            args << "--resume";
            if (nativeToolsReady) args << "--out";
            args << QFileInfo(resume->text()).absoluteFilePath();
        }
        args << "--jobs" << QString::number(jobs.value()) << "--cancel-file" << cancelFile();
        if (QFile::exists(cancelFile()) && !QFile::remove(cancelFile())) {
            log.appendPlainText(T("Could not reset the cancellation marker."));
            return;
        }
        if (upscaler.isChecked())
            afterSuccess = [this] { QTimer::singleShot(0, this, [this] { startUpscaler(); }); };
        startBuild(nativeToolsReady ? nativeWorker() : toolPython(), args,
                   T("Preparing your game. Keep this window open while the build finishes…"), appendLog);
        cancel->setVisible(busy);
        cancel->setEnabled(busy);
    }

    void startUpscaler() {
        if (busy) return;
        if (!QFile::remove(cancelFile()) && QFileInfo::exists(cancelFile())) {
            done(T("Could not reset the cancellation marker."));
            return;
        }
        start(nativeWorker(), {"--install-upscaler", QDir(gameDir()).filePath("runtime"),
                               "--project", root(), "--cancel-file", cancelFile()},
              T("Installing the optional Real-ESRGAN texture upscaler…"));
        cancel->setVisible(busy);
        cancel->setEnabled(busy);
    }

    void install(const QString& id, const QStringList& extra = {}) {
        start(winget, QStringList{"install", "--exact", "--source", "winget", "--disable-interactivity", "--id", id} + extra);
    }

    // Steam rewrites shortcuts.vdf from memory when it exits, so the client is
    // closed first and started again afterwards.
    void addSteamShortcut() {
        if (busy) return;
        const bool running = steam::clientRunning();
        if (running && QMessageBox::question(this, T("Add to Steam"),
                T("Steam will close for a moment to add Buzz! Quiz World to your library, then open again."))
                != QMessageBox::Yes)
            return;
        begin(T("Adding Buzz! Quiz World to Steam…"));
        if (running && !QProcess::startDetached("steam", {"-shutdown"})) {
            done(T("Close Steam, then select Add to Steam again."));
            return;
        }
        waitForSteam(running, 0);
    }

    void waitForSteam(bool restart, int attempt) {
        if (steam::clientRunning()) {
            if (attempt < 120) {
                QTimer::singleShot(500, this, [this, restart, attempt] { waitForSteam(restart, attempt + 1); });
                return;
            }
            done(T("Steam did not close. Close it, then select Add to Steam again."));
            return;
        }
        try {
            const auto icon = root() + "/runtime/steam/buzz-quiz-world.png";
            QDir().mkpath(QFileInfo(icon).absolutePath());
            QIcon(":/setup/buzz-setup.ico").pixmap(256, 256).save(icon, "PNG");
            const steam::Shortcut shortcut{"Buzz! Quiz World", gameExe(), gameDir(), icon, {}};
            int accounts = 0;
            for (const auto& config : steam::accountConfigDirs()) {
                steam::install(config, shortcut);
                ++accounts;
            }
            if (restart) QProcess::startDetached("steam", {});
            done(T("Added Buzz! Quiz World to the Steam library (Steam accounts: %1). On the Steam Deck it is "
                   "under Non-Steam in Game Mode.").arg(accounts), true);
        } catch (const std::exception& error) {
            if (restart) QProcess::startDetached("steam", {});
            done(QString::fromUtf8(error.what()));
        }
    }

    void closeEvent(QCloseEvent* event) override {
        if (busy) {
            log.appendPlainText(T("Wait for the current operation to finish, or cancel preparation first."));
            event->ignore();
        } else {
            QWidget::closeEvent(event);
        }
    }

public:
    explicit Wizard(std::function<void(const QRect&)> reopenWindow) : reopen(std::move(reopenWindow)) {
        setObjectName("wizard");
        setWindowTitle("Buzz! Quiz World");
        resize(760, 620);
        setMinimumSize(470, 460);
        supported = (windowsHost || linuxHost) && QSysInfo::currentCpuArchitecture() == "x86_64";

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        outer->addWidget(scroll);
        auto* body = new QWidget;
        body->setObjectName("body");
        auto* page = new QVBoxLayout(body);
        page->setContentsMargins(20, 18, 20, 18);
        page->setSpacing(12);
        scroll->setWidget(body);

        auto* hero = card(*page, "hero");
        auto* header = new QHBoxLayout;
        auto* emblem = new QLabel;
        emblem->setPixmap(windowIcon().pixmap(72, 72));
        header->addWidget(emblem, 0, Qt::AlignVCenter);
        header->setSpacing(15);
        auto* copy = new QVBoxLayout;
        copy->setSpacing(2);
        copy->addWidget(label("BuzzSetup " BUZZ_PREPARE_VERSION, "brand"));
        copy->addWidget(label("Buzz! Quiz World", "title"));
        heroDescription = label({}, "muted");
        copy->addWidget(heroDescription);
        gameVersion = label({}, "muted");
        copy->addWidget(gameVersion);
        header->addLayout(copy, 1);
        connect(&releases, &ReleaseUpdate::downloadProgress, this, [this](qint64 received, qint64 total) {
            guidance->setText(T("Downloading and verifying the Buzz Prepare update…"));
            progress.setRange(0, 100);
            progress.setValue(static_cast<int>(100 * received / total));
        });
        // The window is rebuilt in the new language; BuzzSetup keeps the choice.
        for (const auto& entry : interfaceLanguages)
            language.addItem(QString::fromUtf8(entry.name), QString::fromLatin1(entry.code));
        language.setCurrentIndex(language.findData(savedLanguage()));
        language.setAccessibleName(T("Interface language"));
        language.setToolTip(T("Interface language"));
        header->addWidget(&language, 0, Qt::AlignTop);
        connect(&language, &QComboBox::activated, this, [this] {
            const auto code = language.currentData().toString();
            if (busy || code == savedLanguage()) return;
            auto settings = setupSettings();
            settings.setValue("interfaceLanguage", code);
            settings.sync();
            applyLanguage(code);
            reopen(geometry());
            hide();
            deleteLater();
        });
        auto* checkUpdate = button(*header, T("Check for updates"), [this] {
            if (busy) return;
            begin(T("Checking for a Buzz Prepare update…"));
            releases.check([this](const QString& message, bool success) {
                done(message, success);
                guidance->setText(message);
            });
        });
        checkUpdate->setVisible(qEnvironmentVariable("RECOMPLAUNCHER") != "1");
        hero->addLayout(header);
        play = button(*hero, T("Play Buzz!"), [this] {
            QProcess gameProcess;
            configureWindowsChild(gameProcess, true);
            gameProcess.setProgram(gameExe());
            gameProcess.setWorkingDirectory(gameDir());
            if (gameProcess.startDetached()) {
                play->setEnabled(false);
                close();
                return;
            }
            guidance->setText(T("Could not start the game. Open the game folder to check your copy."));
            log.appendPlainText(T("Could not start the prepared game."));
            details.setChecked(true);
        });
        play->setObjectName("playGame");

        showGameFiles.setObjectName("showGameFiles");
        page->addWidget(&showGameFiles);
        auto* inputCard = card(*page, "card");
        inputs = inputCard->parentWidget();
        connect(&showGameFiles, &QCheckBox::toggled, inputs, &QWidget::setVisible);
        inputCard->addWidget(label(T("1   Choose your game files"), "section"));
        inputCard->addWidget(label(T("Use your own PS3 disc image or game folder and PS3 firmware."), "muted"));
        auto* inputForm = new QFormLayout;
        inputForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
        inputForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        inputForm->setVerticalSpacing(8);
        inputCard->addLayout(inputForm);
        game = pathRow(*inputForm, T("Game disc"), T("Disc images (*.iso)"), true, T("ISO or folder containing PS3_GAME"), T("ISO…"));
        game->setToolTip(T("BuzzSetup fetches the public disc key for a matching encrypted ISO during preparation."));
        firmware = pathRow(*inputForm, T("Firmware"), T("PS3 firmware (*.pup)"), true, T("PS3UPDAT.PUP or dev_flash folder"), T("PUP…"));
        keys = pathRow(*inputForm, T("Decryption keys"), T("All files (*)"), false, T("For encrypted EBOOT or firmware"));
        auto* inputHelp = new QHBoxLayout;
        inputCard->addLayout(inputHelp);
        button(*inputHelp, T("Download PS3 firmware"), [this] {
            const auto locale = QLocale::system().language() == QLocale::Polish ? "pl-pl" : "en-us";
            openPage(QUrl(QString("https://www.playstation.com/%1/support/hardware/ps3/system-software/").arg(locale)));
        });
        downloadKeysButton = button(*inputHelp, T("Download key file"), [this] { downloadKeys(); });
        inputHelp->addStretch();

        auto* prepareCard = card(*page, "card");
        prepareTitle = label({}, "section");
        guidance = label({}, "status");
        prepareCard->addWidget(prepareTitle);
        prepareCard->addWidget(guidance);
        progress.setRange(0, 0);
        progress.setTextVisible(false);
        progress.setAccessibleName(T("Preparation in progress"));
        prepareCard->addWidget(&progress);
        auto* dependencies = new QVBoxLayout;
        prepareCard->addLayout(dependencies);
        auto* actions = new QHBoxLayout;
        prepareCard->addLayout(actions);

        auto* advanced = new QCheckBox(T("Advanced options"));
        page->addWidget(advanced);
        auto* advancedForm = card(*page, "card");
        auto* options = new QFormLayout;
        options->setRowWrapPolicy(QFormLayout::WrapLongRows);
        options->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        advancedForm->addLayout(options);
        project = pathRow(*options, T("Build sources"), {}, true);
        project->setText(findCheckout());
        startupRoot = root();
        if (!root().isEmpty()) {
            const QDir source(root());
            const auto manual = source.filePath("runtime/keys/ps3.keys");
            const auto downloaded = source.filePath(prepare::downloadedKeysPath);
            if (QFileInfo(manual).isFile())
                keys->setText(manual);
            else if (QFileInfo(downloaded).isFile())
                keys->setText(downloaded);
        }
        update = pathRow(*options, T("Game update"), T("PS3 updates (*.pkg *.bin *.elf)"), false,
                         T("Leave empty for the original 1.00 disc"));
        resume = pathRow(*options, T("Resume session"), {}, true, T("Folder from runtime/setup/sessions"));
        discKey = pathRow(*options, T("ISO disc key"), T("All files (*)"), false, T("For encrypted ISO files"));
        discKeyLabel = options->labelForField(discKey->parentWidget());
        jobs.setRange(1, 64);
        jobs.setValue(6);
        jobs.setAccessibleName(T("Parallel build jobs"));
        options->addRow(T("Parallel build jobs"), &jobs);
        options->addRow(&upscaler);
        installUpscalerButton = new QPushButton(T("Install texture upscaler"));
        connect(installUpscalerButton, &QPushButton::clicked, this, [this] { startUpscaler(); });
        options->addRow(installUpscalerButton);
        status.setWordWrap(true);
        status.setTextFormat(Qt::PlainText);
        status.setObjectName("muted");
        advancedForm->addWidget(&status);
        check = button(*advancedForm, T("Recheck system tools"), [this] { refresh(); });
        submodules = button(*advancedForm, T("Download source submodules"), [this] {
            start(git, {"submodule", "update", "--init", "--recursive"});
        });
        setup = button(*advancedForm, T("Install or repair local build dependencies"), [this] { startSetup(); });
        advancedForm->parentWidget()->hide();
        connect(advanced, &QCheckBox::toggled, advancedForm->parentWidget(), &QWidget::setVisible);

        pythonInstall = button(*dependencies, T("Install 64-bit Python"), [this] {
            if (winget.isEmpty())
                openPage(QUrl("https://www.python.org/downloads/windows/"));
            else
                install("Python.Python.3.12");
        });
        gitInstall = button(*dependencies, T("Install Git"), [this] { install("Git.Git"); });
        vsInstall = button(*dependencies, T("Install Visual Studio C++ Build Tools and Windows SDK"), [this] {
            if (canInstallWindowsTools) {
                startWindowsBuildTools();
            } else if (!QProcess::startDetached(vsInstaller, {})) {
                log.appendPlainText(T("Could not open Visual Studio Installer."));
                details.setChecked(true);
            }
        });
        linuxInstall = button(*dependencies, T("Install Linux system tools"), [this] {
            const auto pkexec = QStandardPaths::findExecutable("pkexec", {"/usr/bin", "/bin"});
            auto shellArgs = packageArgs;
            shellArgs.replaceInStrings("pkgconfig(sdl2)", "'pkgconfig(sdl2)'");
            const QString command = QStringList{"sudo", packageManager}.join(' ') + ' ' + shellArgs.join(' ');
            if (pkexec.isEmpty()) {
                QApplication::clipboard()->setText(command);
                log.appendPlainText(T("Run the copied command in a terminal, then recheck:\n%1").arg(command));
                details.setChecked(true);
            } else {
                log.appendPlainText(T("If the graphical installer is unavailable, run in a terminal:\n%1").arg(command));
                start(pkexec, QStringList{packageManager} + packageArgs);
            }
        });
        containerSetup = button(*dependencies, T("Set up the build container"), [this] {
            afterSuccess = [this] {
                try {
                    prepare::atomicWrite(root(), containerMarker(), QByteArray("ubuntu:24.04\n"));
                } catch (const std::exception& error) {
                    log.appendPlainText(QString::fromUtf8(error.what()));
                }
            };
            QStringList args{root() + "/scripts/linux-build-container.sh", containerName};
            if (nativeToolsReady) args << "--native";
            start("bash", args,
                  T("Setting up the build container. The first run downloads the compiler and libraries…"));
        });
        containerSetup->hide();
        auto* systemHelp = new QHBoxLayout;
        dependencies->addLayout(systemHelp);
        vsDownload = button(*systemHelp, T("Download Build Tools from Microsoft"), [this] {
            openPage(QUrl("https://aka.ms/vs/17/release/vs_buildtools.exe"));
        });
        recheckSystem = button(*systemHelp, T("Recheck tools"), [this] { refresh(); });
        systemHelp->addStretch();
        for (auto* control : {pythonInstall, gitInstall, vsInstall, vsDownload, recheckSystem})
            control->setVisible(windowsHost);
        linuxInstall->setVisible(linuxHost);

        prepare = button(*actions, T("Prepare game"), [this] {
            refresh();
            if (!prepare->isEnabled()) return;
            if (canInstallWindowsTools) {
                prepareAfterSetup = true;
                startWindowsBuildTools();
            } else if (localToolsReady) {
                startPreparation();
            } else {
                prepareAfterSetup = true;
                log.appendPlainText(T("Installing local build dependencies before preparation…"));
                startSetup();
            }
        });
        prepare->setObjectName("primary");
        cancel = button(*actions, T("Cancel preparation"), [this] {
            QFile marker(cancelFile());
            if (marker.open(QIODevice::WriteOnly)) {
                cancel->setEnabled(false);
                guidance->setText(T("Cancelling preparation…"));
                log.appendPlainText(T("Cancellation requested. Waiting for preparation to stop."));
            } else {
                log.appendPlainText(T("Could not request cancellation."));
            }
        });
        updateGame = button(*prepareCard, T("Update installed game"), [this] {
            if (QMessageBox::question(this, T("Update installed game"),
                    nativeToolsReady ? T("Rebuild the installed game using this copy of BuzzSetup? Your saves and settings will be kept.")
                    : QDir(root()).exists(".git")
                        ? T("Check the tracked branch and update your game? Local edits or a diverged branch take priority.")
                        : T("Check the latest stable release and rebuild your game if needed? Your profiles and settings will be kept.")) != QMessageBox::Yes) return;
            startGameUpdate(false);
        });
        questionStudio = button(*actions, T("Question Studio"), [this] { openQuestionStudio(); });
        questionStudio->setToolTip(T("Write your own questions and install them as a quiz pack for this game."));
        questionStudio->hide();
        addToSteam = button(*actions, T("Add to Steam"), [this] { addSteamShortcut(); });
        addToSteam->hide();
        openGame = button(*actions, T("Open game folder"), [this] {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(gameDir())))
                guidance->setText(T("Could not open the game folder."));
        });
        actions->addStretch();

        auto* activityActions = new QHBoxLayout;
        activityActions->addWidget(&details);
        activityActions->addStretch();
        button(*activityActions, T("Open logs folder"), [this] {
            if (root().isEmpty()) return;
            const auto logs = prepare::logsDirectory(QDir(root()));
            if (!QDir().mkpath(logs) || !QDesktopServices::openUrl(QUrl::fromLocalFile(logs)))
                guidance->setText(T("Could not open the logs folder."));
        });
        page->addLayout(activityActions);
        log.setReadOnly(true);
        log.setAccessibleName(T("Activity log"));
        log.setMaximumBlockCount(3000);
        log.setMinimumHeight(135);
        log.hide();
        page->addWidget(&log);
        connect(&details, &QCheckBox::toggled, &log, &QWidget::setVisible);
        page->addStretch();
        recheck.setSingleShot(true);
        recheck.setInterval(250);
        connect(&recheck, &QTimer::timeout, this, [this] { refresh(); });
        connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && recheckSystem->isVisible() && !busy)
                recheck.start();
        });
        for (auto* field : {project, game, firmware})
            connect(field, &QLineEdit::textChanged, this, [this] { recheck.start(); });
        configureWindowsChild(process);
        process.setProcessChannelMode(QProcess::MergedChannels);
        connect(&process, &QProcess::readyRead, this, [this] {
            log.moveCursor(QTextCursor::End);
            const auto output = process.readAll();
            log.insertPlainText(QString::fromUtf8(output));
            if (reportLog.isOpen()) reportLog.write(output);
            if (installingWindowsTools) {
                windowsToolsOutput += output;
                auto lines = windowsToolsOutput.split('\n');
                windowsToolsOutput = lines.takeLast();
                for (const auto& line : lines) {
                    if (line.startsWith("progress ")) {
                        const auto end = line.indexOf(' ', 9);
                        if (end != -1) guidance->setText(QString::fromUtf8(line.mid(end + 1).trimmed()));
                    }
                }
            }
        });
        connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            const bool success = exit == QProcess::NormalExit && code == 0;
            done(success ? T("Completed.") : T("Operation failed (%1).").arg(code), success);
        });
        connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) done(process.errorString());
        });
        if (const auto installed = ReleaseUpdate::takeInstallResult(); !installed.isEmpty()) {
            log.appendPlainText(installed);
            details.setChecked(true);
        }
        refresh();
    }
};
} // namespace

int runPreparationWizard(int argc, char** argv) {
#ifdef Q_OS_WIN
    DWORD consoleProcesses[2];
    if (GetConsoleProcessList(consoleProcesses, 2) == 1) FreeConsole();
#endif
    QApplication app(argc, argv);
    app.setApplicationDisplayName("BuzzSetup");
    app.setWindowIcon(QIcon(":/setup/buzz-setup.ico"));
    applyLanguage(savedLanguage());
    QFile stylesheet(":/setup/wizard.qss");
    const auto style = stylesheet.open(QIODevice::ReadOnly) ? QString::fromUtf8(stylesheet.readAll()) : QString();
    std::function<void(const QRect&)> open = [&](const QRect& geometry) {
        auto* wizard = new Wizard(open);
        wizard->setAttribute(Qt::WA_DeleteOnClose);
        wizard->setStyleSheet(style);
        if (geometry.isValid()) wizard->setGeometry(geometry);
        wizard->show();
    };
    open({});
    return app.exec();
}
