#include "wizard.h"
#include "windows_child_process.h"
#include "install_folders.h"

#include <QCoreApplication>
#include <cstdio>
#include <cstring>

namespace {
int runWorker(const QString& install, const QStringList& arguments) {
    QProcess worker;
    configureWindowsChild(worker);
    worker.setProcessChannelMode(QProcess::ForwardedChannels);
    worker.setProgram(install + "/BuzzPrepare.exe");
    worker.setArguments(arguments);
    worker.setWorkingDirectory(install);
    worker.start();
    if (!worker.waitForStarted() || !worker.waitForFinished(-1)) {
        std::fprintf(stderr, "Could not run Buzz: %s\n", qPrintable(worker.errorString()));
        return 1;
    }
    return worker.exitStatus() == QProcess::NormalExit ? worker.exitCode() : 1;
}
}

int main(int argc, char** argv) {
    const bool prepareRequested = argc > 1 && std::strcmp(argv[1], "--launcher-prepare") == 0;
    const bool playRequested = argc > 1 && std::strcmp(argv[1], "--launcher-play") == 0;
    const auto mode = qgetenv("RECOMPLAUNCHER_MODE");
    const bool launcherPlay = qgetenv("RECOMPLAUNCHER") == "1" && (mode == "desktop" || mode == "bigpicture");
    if (prepareRequested || playRequested || launcherPlay) {
        QCoreApplication app(argc, argv);
        const auto install = QCoreApplication::applicationDirPath();
        auto args = QCoreApplication::arguments().mid(1);
        if (prepareRequested) return runWorker(install, args);

        const QString gameName = "BuzzQuizWorldRecomp.exe";
        const QDir game(prepare::gameDirectory(QDir(install + "/build-files"), gameName));
        if (playRequested || QFileInfo(game.filePath(gameName)).isFile()) {
            if (playRequested) args.removeFirst();
            // Older runners interpret this launcher switch as the path to an ELF.
            while (!args.isEmpty() && args.first() == "--no-gui") args.removeFirst();
            return runWorker(install, QStringList{"--launcher-play", "--"} + args);
        }
    }
    return runPreparationWizard(argc, argv);
}
