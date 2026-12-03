#include "wizard.h"
#include "windows_child_process.h"

#include <QCoreApplication>
#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    if (argc > 1 && (std::strcmp(argv[1], "--launcher-play") == 0 ||
                     std::strcmp(argv[1], "--launcher-prepare") == 0)) {
        // Keep the shipped GUI entry point alive until the console worker exits,
        // with its output and status available to RecompLauncher.
        QCoreApplication app(argc, argv);
        const auto install = QCoreApplication::applicationDirPath();
        QProcess worker;
        configureWindowsChild(worker);
        worker.setProcessChannelMode(QProcess::ForwardedChannels);
        worker.setProgram(install + "/BuzzPrepare.exe");
        worker.setArguments(QCoreApplication::arguments().mid(1));
        worker.setWorkingDirectory(install);
        worker.start();
        if (!worker.waitForStarted() || !worker.waitForFinished(-1)) {
            std::fprintf(stderr, "Could not run Buzz: %s\n", qPrintable(worker.errorString()));
            return 1;
        }
        return worker.exitStatus() == QProcess::NormalExit ? worker.exitCode() : 1;
    }
    return runPreparationWizard(argc, argv);
}
