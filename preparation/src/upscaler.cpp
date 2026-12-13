#include "upscaler.h"
#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <exception>
#include <memory>
#include <unzip.h>

namespace prepare {
namespace {
#ifdef Q_OS_WIN
constexpr auto ArchiveName = "realesrgan-ncnn-vulkan-20220424-windows.zip";
constexpr auto ArchiveHash = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
constexpr qsizetype ArchiveSize = 45474481;
constexpr auto Executable = "realesrgan-ncnn-vulkan.exe";
#else
constexpr auto ArchiveName = "realesrgan-ncnn-vulkan-20220424-ubuntu.zip";
constexpr auto ArchiveHash = "e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96";
constexpr qsizetype ArchiveSize = 46931474;
constexpr auto Executable = "realesrgan-ncnn-vulkan";
#endif

bool verified(const QByteArray &data) {
    return data.size() == ArchiveSize && QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() == ArchiveHash;
}

QByteArray download(const Cancel &cancel) {
    QNetworkAccessManager network;
    QNetworkRequest request(QUrl(QStringLiteral("https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/") + ArchiveName));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60000);
    auto *reply = network.get(request);
    reply->setReadBufferSize(256 * 1024);
    QEventLoop loop;
    QTimer poll;
    QByteArray data;
    data.reserve(ArchiveSize);
    bool oversized = false;
    std::exception_ptr stop;
    const auto drain = [&] {
        if (oversized || stop) return;
        const auto remaining = ArchiveSize - data.size();
        if (reply->bytesAvailable() > remaining) {
            oversized = true;
            reply->abort();
            return;
        }
        data.append(reply->readAll());
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, drain);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        try {
            cancelled(cancel);
        } catch (...) {
            stop = std::current_exception();
            reply->abort();
        }
    });
    poll.start(100);
    if (!reply->isFinished()) loop.exec();
    if (stop) std::rethrow_exception(stop);
    drain();
    require(!oversized, "The Real-ESRGAN download exceeds the pinned archive size.");
    require(reply->error() == QNetworkReply::NoError &&
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200,
            "Could not download Real-ESRGAN: " + reply->errorString());
    require(verified(data), "The Real-ESRGAN download does not match the pinned size and SHA-256.");
    return data;
}

// Read the verified bytes directly, including when the cache path uses Unicode.
unzFile openZip(QBuffer &buffer) {
    zlib_filefunc64_def io{};
    io.opaque = &buffer;
    io.zopen64_file = [](voidpf opaque, const void *, int) -> voidpf { return opaque; };
    io.zread_file = [](voidpf, voidpf stream, void *out, uLong size) -> uLong {
        return static_cast<uLong>(qMax<qint64>(0, static_cast<QBuffer *>(stream)->read(static_cast<char *>(out), size)));
    };
    io.ztell64_file = [](voidpf, voidpf stream) -> ZPOS64_T { return static_cast<QBuffer *>(stream)->pos(); };
    io.zseek64_file = [](voidpf, voidpf stream, ZPOS64_T offset, int origin) -> long {
        auto &input = *static_cast<QBuffer *>(stream);
        const qint64 base = origin == ZLIB_FILEFUNC_SEEK_END ? input.size() :
            origin == ZLIB_FILEFUNC_SEEK_CUR ? input.pos() : 0;
        return offset <= static_cast<ZPOS64_T>(input.size() - base) && input.seek(base + qint64(offset)) ? 0 : -1;
    };
    io.zclose_file = [](voidpf, voidpf) { return 0; };
    io.zerror_file = [](voidpf, voidpf) { return 0; };
    return unzOpen2_64(&buffer, &io);
}

void extract(const QByteArray &data, const QDir &staging, const Cancel &cancel) {
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    std::unique_ptr<void, decltype(&unzClose)> zip(openZip(buffer), unzClose);
    require(bool(zip), "Cannot read the verified Real-ESRGAN ZIP.");
    QStringList members{Executable};
#ifdef Q_OS_WIN
    members << "vcomp140.dll" << "vcomp140d.dll" << "README_windows.md";
#else
    members << "README_ubuntu.md";
#endif
    for (const auto *model : {"realesrgan-x4plus", "realesrgan-x4plus-anime", "realesr-animevideov3-x2",
                              "realesr-animevideov3-x3", "realesr-animevideov3-x4"}) {
        const auto base = QStringLiteral("models/") + model;
        members << base + ".bin" << base + ".param";
    }
    require(staging.mkpath("models"), "Cannot create the Real-ESRGAN model directory.");
    QByteArray chunk(128 * 1024, Qt::Uninitialized);
    for (const auto &name : members) {
        cancelled(cancel);
        const auto error = "Cannot extract Real-ESRGAN archive member: " + name;
        require(unzLocateFile(zip.get(), name.toLatin1().constData(), 1) == UNZ_OK &&
                    unzOpenCurrentFile(zip.get()) == UNZ_OK, error);
        QFile output(staging.filePath(name));
        require(output.open(QIODevice::WriteOnly), error);
        for (;;) {
            cancelled(cancel);
            const auto count = unzReadCurrentFile(zip.get(), chunk.data(), unsigned(chunk.size()));
            require(count >= 0, error);
            if (!count) break;
            require(output.write(chunk.constData(), count) == count, error);
        }
        require(unzCloseCurrentFile(zip.get()) == UNZ_OK && output.flush(), error);
    }
#ifndef Q_OS_WIN
    require(QFile::setPermissions(staging.filePath(Executable), QFile::ReadOwner | QFile::WriteOwner |
                 QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther),
            "Cannot make the Real-ESRGAN executable runnable.");
#endif
}
} // namespace

QString installUpscaler(const QString &runtime, const QString &cache, const QString &archive,
                        const Log &log, const Cancel &cancel) {
    cancelled(cancel);
    require(QFileInfo(runtime).isDir(), "Select the prepared game's runtime folder.");
    QDir textures(QDir(runtime).filePath("textures"));
    const auto destination = textures.filePath("upscaler");
    const auto lockPath = textures.filePath(".upscaler.lock");
    const auto previous = textures.filePath(".upscaler-previous");
    for (const auto &path : {destination, lockPath, previous}) rejectLinks(runtime, path);
    require(QDir().mkpath(textures.absolutePath()), "Cannot create the game's textures directory.");
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    require(lock.tryLock(), "Another Real-ESRGAN installation is in progress, or the textures directory is not writable.");
    if (QFileInfo::exists(previous)) {
        require(QFileInfo(previous).isDir(), "Cannot recover the previous Real-ESRGAN installation.");
        if (!QFileInfo::exists(destination))
            require(textures.rename(previous, destination), "Cannot restore the previous Real-ESRGAN installation.");
        else
            require(QDir(previous).removeRecursively(), "Cannot clear the previous Real-ESRGAN installation.");
    }

    QByteArray data;
    if (!archive.isEmpty()) {
        data = readFile(archive, ArchiveSize);
        require(verified(data), "The local Real-ESRGAN archive does not match the pinned size and SHA-256.");
    } else {
        const auto cached = QDir(cache).filePath(ArchiveName);
        rejectLinks(cache, cached);
        if (QFileInfo(cached).size() == ArchiveSize) data = readFile(cached, ArchiveSize);
        if (verified(data)) {
            if (log) log("Using the verified Real-ESRGAN download.");
        } else {
            if (log) log("Downloading and verifying the Real-ESRGAN release.");
            data = download(cancel);
            require(QDir().mkpath(cache), "Cannot create the Real-ESRGAN download cache.");
            QSaveFile file(cached);
            require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit(),
                    "Cannot save the verified Real-ESRGAN archive to the download cache.");
        }
    }

    if (log) log("Installing the Real-ESRGAN executable and models.");
    QTemporaryDir staging(textures.filePath(".upscaler-XXXXXX"));
    require(staging.isValid(), "Cannot stage the Real-ESRGAN installation.");
    extract(data, QDir(staging.path()), cancel);
    cancelled(cancel);
    const bool replacing = QFileInfo::exists(destination);
    if (replacing) {
        require(QFileInfo(destination).isDir(), "The Real-ESRGAN destination is not a directory.");
        require(textures.rename(destination, previous), "Cannot move the current Real-ESRGAN installation. Close the game and retry.");
    }
    if (!textures.rename(staging.path(), destination)) {
        if (replacing)
            require(textures.rename(previous, destination), "Publication failed. The previous installation remains at " + previous);
        fail("Cannot publish the Real-ESRGAN installation.");
    }
    staging.setAutoRemove(false);
    if (replacing) QDir(previous).removeRecursively();
    if (log) log("Texture upscaler installed. Enable 'Auto texture upscaling' in the in-game PC settings.");
    return destination;
}
} // namespace prepare
