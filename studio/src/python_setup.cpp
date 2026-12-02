#include "python_setup.h"
#include "pack_format.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QSaveFile>
#include <QTimer>

namespace studio::pythonSetup {
namespace {
bool writeFile(const QString &path, const QByteArray &bytes) {
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
}
} // namespace

QString environmentPython(const QDir &environment) {
#ifdef Q_OS_WIN
    return environment.filePath("Scripts/python.exe");
#else
    return environment.filePath("bin/python");
#endif
}

CommandResult run(const QString &program, const QStringList &arguments, const QDir &root,
                             const QProcessEnvironment &environment, const std::atomic_bool &cancel,
                             int timeoutMs) {
    if (cancel.load())
        return {};
    QProcess process;
    process.setWorkingDirectory(root.path());
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, arguments);
    if (!process.waitForStarted(5000))
        return {false, process.errorString().toUtf8()};
    QElapsedTimer elapsed;
    elapsed.start();
    QByteArray output;
    while (process.state() != QProcess::NotRunning && !cancel.load() &&
           (timeoutMs < 0 || !elapsed.hasExpired(timeoutMs))) {
        process.waitForReadyRead(200);
        output = (output + process.readAll()).right(8000);
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(5000);
        return {false, (output + process.readAll() + "\nProcess interrupted or timed out").right(8000)};
    }
    return {!cancel.load() && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
            (output + process.readAll()).right(8000)};
}

CommandResult downloadUv(const QString &destination, const std::atomic_bool &cancel) {
    if (cancel.load())
        return {};
    // Pin the official PyPI wheels and verify the archive before extracting the executable.
#ifdef Q_OS_WIN
    const QString url = "https://files.pythonhosted.org/packages/cf/e4/d0704c116ada58e8450890e2defaaf2f07e8d264cf94669210e0823fbcb2/"
                        "uv-0.13.10-py3-none-win_amd64.whl";
    const QByteArray hash = "d87b9cf8165f2b3cc596e856b5bf794da9cfad6d1b110ca9d87eed42a15b3684";
    const QString member = "uv-0.13.10.data/scripts/uv.exe";
#else
    const QString url = "https://files.pythonhosted.org/packages/8b/99/fad906311e48fce22e4db71ee4c3df29bdb17b29eb36878f52b8dcd79237/"
                        "uv-0.13.10-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl";
    const QByteArray hash = "7cc9c41b43d583e34c781fd3446405b06e9c5fa2db468ce2a534d353db6429e5";
    const QString member = "uv-0.13.10.data/scripts/uv";
#endif
    QNetworkAccessManager network;
    QNetworkRequest request{QUrl(url)};
    request.setTransferTimeout(30000);
    auto *reply = network.get(request);
    QEventLoop loop;
    QTimer timer;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        if (cancel.load() || reply->bytesAvailable() > 32 * 1024 * 1024)
            reply->abort();
    });
    timer.start(100);
    if (!reply->isFinished())
        loop.exec();
    if (reply->error() != QNetworkReply::NoError)
        return {false, reply->errorString().toUtf8()};
    const auto wheel = reply->readAll();
    if (QCryptographicHash::hash(wheel, QCryptographicHash::Sha256).toHex() != hash)
        return {false, "uv wheel SHA-256 mismatch"};
    try {
        pack::Archive archive(wheel);
        if (!writeFile(destination, archive.readDeflated(member)))
            return {false, "Could not write uv"};
#ifndef Q_OS_WIN
        if (!QFile::setPermissions(destination, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                               QFileDevice::ExeOwner))
            return {false, "Could not make uv executable"};
#endif
    } catch (const std::exception &error) {
        return {false, error.what()};
    }
    return {true, {}};
}
} // namespace studio::pythonSetup
